// source/vscode/server/checker.ts
// Runs the Sinter tokenizer and parser, compiled to WebAssembly, on one document
// https://github.com/is-nobody/sinter-language
// MIT license
//
// the wasm sandbox has no file system: when the parser needs an imported file it
// calls back into this host, which reads the file and returns its bytes

import { readFile } from 'fs/promises';
import { readFileSync } from 'fs';
import * as path from 'path';

// one error or warning reported by the native tokenizer or parser
export interface SinterDiagnostic {
    file: string;     // path the error belongs to, as the checker saw it
    line: number;     // 1-based line
    column: number;   // 1-based column
    length: number;   // length in characters
    kind: string;     // "Tokenizer Error" or "Parse Error"
    message: string;  // human readable text
}

// functions exported by the wasm module (see source/lsp/lsp_check.c)
interface CheckerExports {
    memory: WebAssembly.Memory;                                  // linear memory shared with the host
    _initialize(): void;                                         // reactor start-up, run once per instance
    sinter_alloc(size: number): number;                          // allocate bytes in wasm memory
    sinter_free(pointer: number): void;                          // release bytes in wasm memory
    sinter_check(source: number, filename: number): number;      // returns json text pointer
}

// wasi error numbers reported by the stubs below
const WASI_EBADF = 8;      // bad file descriptor: no preopened directories exist
const WASI_ENOSYS = 52;    // function not supported: the sandbox has no file system

// compiled module, shared by every check, compiled on first use
let compiled: Promise<WebAssembly.Module> | undefined;

// reads and compiles the checker once
function loadModule(): Promise<WebAssembly.Module> {
    if (!compiled) {
        const wasmPath = path.join(__dirname, 'sinter_check.wasm');   // sits next to this script
        compiled = readFile(wasmPath).then((bytes) => WebAssembly.compile(bytes));
    }
    return compiled;
}

// reads a null terminated utf-8 string out of wasm memory
function readCString(memory: WebAssembly.Memory, pointer: number): string {
    const bytes = new Uint8Array(memory.buffer);                // fresh view, memory may have grown
    let end = pointer;
    while (bytes[end] !== 0) end++;                             // find the terminator
    return new TextDecoder().decode(bytes.subarray(pointer, end));
}

// copies a string into wasm memory as a null terminated utf-8 buffer
function writeString(exports: CheckerExports, text: string): number {
    const bytes = new TextEncoder().encode(text + '\0');        // include the terminator
    const pointer = exports.sinter_alloc(bytes.length);         // reserve space in wasm memory
    new Uint8Array(exports.memory.buffer, pointer, bytes.length).set(bytes);  // copy the bytes
    return pointer;
}

// host import: the parser asks for an imported file, the host returns its bytes
// the block is [u32 little-endian length][bytes], allocated inside wasm memory, or 0
function readHostFile(getExports: () => CheckerExports, pathPointer: number): number {
    const host = getExports();
    const filePath = readCString(host.memory, pathPointer);
    let bytes: Buffer;
    try {
        bytes = readFileSync(filePath);                          // the host reads the file
    } catch {
        return 0;                                                // missing or unreadable
    }
    const block = host.sinter_alloc(4 + bytes.length);           // room for length and bytes
    const view = new DataView(host.memory.buffer);               // view taken after the allocation
    view.setUint32(block, bytes.length, true);                   // little-endian length
    new Uint8Array(host.memory.buffer, block + 4, bytes.length).set(bytes);
    return block;
}

// stubs for the wasi calls the libc start-up references: the sandbox has nothing to
// give them, so every call reports failure, and no directory is ever preopened
function sandboxStubs(module: WebAssembly.Module): Record<string, Function> {
    const stubs: Record<string, Function> = {};
    for (const entry of WebAssembly.Module.imports(module)) {
        if (entry.module !== 'wasi_snapshot_preview1' || entry.kind !== 'function') continue;
        if (entry.name === 'proc_exit') {
            stubs[entry.name] = () => { throw new Error('sinter checker requested exit'); };
        } else if (entry.name === 'fd_prestat_get') {
            stubs[entry.name] = () => WASI_EBADF;                // no preopens: the list is empty
        } else {
            stubs[entry.name] = () => WASI_ENOSYS;               // not available in the sandbox
        }
    }
    return stubs;
}

// checks the source text as if it were the file at filePath
// imports are resolved by the host, relative to the file's folder, exactly like the native tool
export async function checkSource(source: string, filePath: string): Promise<SinterDiagnostic[]> {
    const module = await loadModule();

    // the parser splits the folder at either separator, so forward slashes are safe everywhere
    const fileName = filePath.split(path.sep).join('/');

    // a fresh instance per check gives the parser clean global state
    let current: CheckerExports | undefined;                     // set once the instance exists
    const instance = new WebAssembly.Instance(module, {
        sinter_host: {
            read_file: (pathPointer: number) => readHostFile(() => current as CheckerExports, pathPointer),
        },
        wasi_snapshot_preview1: sandboxStubs(module),
    } as WebAssembly.Imports);
    const exports = instance.exports as unknown as CheckerExports;
    current = exports;
    exports._initialize();

    const sourcePointer = writeString(exports, source);
    const filePointer = writeString(exports, fileName);
    const resultPointer = exports.sinter_check(sourcePointer, filePointer);
    try {
        const json = readCString(exports.memory, resultPointer);
        const parsed = JSON.parse(json) as { diagnostics: SinterDiagnostic[] };
        // only errors that belong to this document; errors inside imported
        // files are shown when those files are opened themselves
        return parsed.diagnostics.filter((d) => d.file === fileName);
    } finally {
        exports.sinter_free(sourcePointer);                     // release every buffer we own
        exports.sinter_free(filePointer);
        exports.sinter_free(resultPointer);
    }
}
