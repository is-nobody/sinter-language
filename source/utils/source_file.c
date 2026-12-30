// source/utils/source_file.c
// Implementation of source file reading for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license
//
// the native build reads files directly; the language server's wasm build has no
// file system, so the host reads the file and hands the bytes over (see lsp/)

#include "source_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SINTER_LSP

// host import: returns 0 when the file is missing, otherwise a pointer to
// [u32 little-endian length][length bytes], allocated with the host's sinter_alloc
__attribute__((import_module("sinter_host"), import_name("read_file")))
unsigned int sinter_host_read_file(const char* path);

char* source_file_read(const char* path, size_t* out_length) {
    unsigned int handle = sinter_host_read_file(path);       // ask the host for the bytes
    if (!handle) return NULL;                                // host has no such file
    unsigned char* block = (unsigned char*)(uintptr_t)handle; // host block in wasm memory
    size_t length = (size_t)block[0] | ((size_t)block[1] << 8) |
                    ((size_t)block[2] << 16) | ((size_t)block[3] << 24);  // read the length
    char* text = (char*)malloc(length + 1);                  // room for the terminator
    if (!text) { free(block); return NULL; }                 // out of memory
    memcpy(text, block + 4, length);                         // copy the file bytes
    text[length] = '\0';                                     // null terminate
    free(block);                                             // release the host block
    if (out_length) *out_length = length;                    // report the length
    return text;
}

#else

char* source_file_read(const char* path, size_t* out_length) {
    FILE* f = fopen(path, "rb");                             // open in binary mode
    if (!f) return NULL;                                     // missing or unreadable
    fseek(f, 0, SEEK_END);                                   // seek to the end
    long size = ftell(f);                                    // total size in bytes
    fseek(f, 0, SEEK_SET);                                   // back to the start
    if (size < 0) { fclose(f); return NULL; }                // size is unknown
    char* text = (char*)malloc((size_t)size + 1);            // room for the terminator
    if (!text) { fclose(f); return NULL; }                   // out of memory
    size_t read = fread(text, 1, (size_t)size, f);           // read the whole file
    fclose(f);
    text[read] = '\0';                                       // null terminate what was read
    if (out_length) *out_length = read;                      // report the length
    return text;
}

#endif
