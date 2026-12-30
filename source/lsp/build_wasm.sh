#!/usr/bin/env bash
# source/lsp/build_wasm.sh
# Builds the Sinter tokenizer and parser into source/vscode/server/sinter_check.wasm
# https://github.com/is-nobody/sinter-language
# MIT license

set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"          # repository root
cd "$root"                                          # all paths below are relative to it
out="$root/source/vscode/server/sinter_check.wasm"  # output next to the server script

# front end only: no vm, codegen, jit or libraries are needed to check source
# the module has no file system: imports are read by the host (source_file.c, SINTER_LSP)
sources=(
    source/tokenizer/tokenizer.c
    source/ast/ast.c
    source/utils/error.c
    source/utils/source_file.c
    source/lsp/lsp_check.c
)
for f in source/parser/*.c; do sources+=("$f"); done

includes=(
    -I"$root/source"
    -I"$root/source/tokenizer" -I"$root/source/parser" -I"$root/source/ast"
    -I"$root/source/utils" -I"$root/source/vm" -I"$root/source/bytecode"
    -I"$root/source/compiler" -I"$root/source/jit" -I"$root/source/libraries"
)

# headers for the wasi-libc gaps, written to a temp folder so they never
# become part of the repository include path used by the native build
shim="$(mktemp -d)"
trap 'rm -rf "$shim"' EXIT
cat > "$shim/pthread.h" <<'SHIM_EOF'
// source/lsp/wasi_shim/pthread.h
// Single-threaded stand-in for pthread.h, used only by the wasm build
// https://github.com/is-nobody/sinter-language
// MIT license

#ifndef SINTER_WASI_SHIM_PTHREAD_H
#define SINTER_WASI_SHIM_PTHREAD_H

typedef struct { int done; } pthread_once_t;     // one-time flag
#define PTHREAD_ONCE_INIT { 0 }                  // initial, not yet run

// runs init_routine the first time, does nothing afterwards
static inline int pthread_once(pthread_once_t* once, void (*init_routine)(void)) {
    if (!once->done) {                           // first call for this flag
        once->done = 1;                          // mark before running, like pthread
        init_routine();                          // build the table
    }
    return 0;                                    // always success on one thread
}

#endif // SINTER_WASI_SHIM_PTHREAD_H
SHIM_EOF
cat > "$shim/wasi_compat.h" <<'SHIM_EOF'
// source/lsp/wasi_shim/wasi_compat.h
// Declarations missing from the wasi-libc build used by the wasm checker
// https://github.com/is-nobody/sinter-language
// MIT license

#ifndef SINTER_WASI_COMPAT_H
#define SINTER_WASI_COMPAT_H

#include <stddef.h>

// resolves a path to an absolute form; this libc does not provide it
char* realpath(const char* path, char* resolved);

#endif // SINTER_WASI_COMPAT_H
SHIM_EOF

clang --target=wasm32-wasi \
    -isystem "$shim" \
    -include "$shim/wasi_compat.h" \
    -isystem /usr/include/wasm32-wasi \
    -mexec-model=reactor -O2 -std=gnu11 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
    -DSINTER_LSP=1 -DSINTER_ASM_VM=0 -DSINTER_JIT_ENABLED=0 \
    -Wall -Wextra -Wno-unknown-attributes \
    "${includes[@]}" \
    "${sources[@]/#/$root/}" \
    -Wl,--gc-sections \
    -o "$out"

echo "built $out ($(stat -c %s "$out") bytes)"