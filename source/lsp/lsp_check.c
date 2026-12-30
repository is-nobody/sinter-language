// source/lsp/lsp_check.c
// Language server check entry points for Sinter, compiled to WebAssembly
// https://github.com/is-nobody/sinter-language
// MIT license

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "tokenizer.h"
#include "parser.h"
#include "ast.h"
#include "error.h"

// wasi preopened paths are already absolute and have no symlinks to resolve here,
// so the canonical form is the path itself; the parser uses this as its cache key
char* realpath(const char* path, char* resolved) {
    if (!path) return NULL;                                             // nothing to resolve
    size_t length = strlen(path);                                       // length of the path
    char* out = resolved ? resolved : (char*)malloc(length + 1);        // caller buffer or new one
    if (!out) return NULL;                                              // out of memory
    if (resolved && length >= 4096) return NULL;                        // caller buffer is PATH_MAX
    memcpy(out, path, length + 1);                                      // copy including terminator
    return out;                                                         // canonical (same) path
}

// growable json text collected while the parser reports errors
typedef struct {
    char* text;          // json text, always null terminated
    size_t length;       // bytes used, excluding the terminator
    size_t capacity;     // allocated bytes
    int count;           // number of diagnostics stored so far
} DiagnosticList;

// appends raw bytes to the list, growing the buffer as needed
static void list_append(DiagnosticList* list, const char* data, size_t len) {
    if (list->length + len + 1 > list->capacity) {                       // need more room
        size_t want = list->capacity ? list->capacity : 1024;            // start size
        while (want < list->length + len + 1) want *= 2;                 // double until it fits
        char* grown = (char*)realloc(list->text, want);                  // grow the buffer
        if (!grown) return;                                              // out of memory: drop text
        list->text = grown;                                              // keep the new buffer
        list->capacity = want;                                           // and its size
    }
    memcpy(list->text + list->length, data, len);                        // copy the bytes
    list->length += len;                                                 // advance the length
    list->text[list->length] = '\0';                                     // keep it terminated
}

// appends a string literal, its length comes from sizeof so it can never be off by one
#define LIST_LITERAL(list, literal) list_append((list), (literal), sizeof(literal) - 1)

// appends a json string literal, escaping quotes, backslashes and control characters
static void list_append_json_string(DiagnosticList* list, const char* s) {
    LIST_LITERAL(list, "\"");                                          // opening quote
    for (const unsigned char* p = (const unsigned char*)(s ? s : ""); *p; p++) {
        unsigned char c = *p;                                            // current byte
        if (c == '"' || c == '\\') {                                     // escape quote and backslash
            char esc[2] = { '\\', (char)c };
            list_append(list, esc, 2);
        } else if (c == '\n') {
            LIST_LITERAL(list, "\\n");                                 // newline escape
        } else if (c == '\r') {
            LIST_LITERAL(list, "\\r");                                 // carriage return escape
        } else if (c == '\t') {
            LIST_LITERAL(list, "\\t");                                 // tab escape
        } else if (c < 0x20) {
            char buf[8];
            snprintf(buf, sizeof(buf), "\\u%04x", c);                    // other control characters
            list_append(list, buf, strlen(buf));
        } else {
            list_append(list, (const char*)&c, 1);                       // utf-8 bytes pass through
        }
    }
    LIST_LITERAL(list, "\"");                                          // closing quote
}

// stores one reported error as a json object, called for every error the parser reports
static void collect_diagnostic(void* context, const char* filename, int line, int col,
                               int len, const char* type, const char* message) {
    DiagnosticList* list = (DiagnosticList*)context;                     // recover the list
    if (list->count > 0) LIST_LITERAL(list, ",");                       // separator
    LIST_LITERAL(list, "{\"file\":");
    list_append_json_string(list, filename);
    char numbers[96];
    snprintf(numbers, sizeof(numbers), ",\"line\":%d,\"column\":%d,\"length\":%d",
             line, col, len);                                            // positions, 1-based
    list_append(list, numbers, strlen(numbers));
    LIST_LITERAL(list, ",\"kind\":");
    list_append_json_string(list, type);
    LIST_LITERAL(list, ",\"message\":");
    list_append_json_string(list, message);
    LIST_LITERAL(list, "}");
    list->count++;                                                       // one more diagnostic
}

// exported allocator so the host can place the source text in wasm memory
__attribute__((export_name("sinter_alloc")))
void* sinter_alloc(size_t size) {
    return malloc(size);                                                 // plain allocation
}

// exported release for buffers the host received from sinter_check
__attribute__((export_name("sinter_free")))
void sinter_free(void* pointer) {
    free(pointer);                                                       // plain release
}

// runs the real tokenizer and parser over the source and returns every diagnostic
// the returned json is {"diagnostics":[...]} and must be released with sinter_free
__attribute__((export_name("sinter_check")))
char* sinter_check(const char* source, const char* filename) {
    DiagnosticList list = {0};                                           // collected diagnostics
    LIST_LITERAL(&list, "{\"diagnostics\":[");                        // json prefix

    errors_set_sink(collect_diagnostic, &list);                          // route errors to the list

    Tokenizer* tokenizer = tokenizer_create(source, filename);           // same steps as execute_source
    if (tokenizer) {
        int token_count = 0;                                             // number of tokens produced
        Token* tokens = tokenizer_tokenize(tokenizer, &token_count);     // tokenize the source
        // like execute_source: a broken token stream is not parsed, because the
        // parser errors that follow would only repeat the tokenizer error
        if (tokens && !tokenizer_has_error(tokenizer)) {
            Parser* parser = parser_create(tokens, token_count, filename, source);  // parse the tokens
            ASTNode* ast = parse_program(parser);                        // build the syntax tree
            (void)ast;                                                   // tree is not needed here
            if (ast) ast_free_node(ast);                                 // release the tree
            parser_destroy(parser);                                      // release the parser
        }
        tokenizer_destroy(tokenizer);                                    // tokens are freed here
    }

    errors_set_sink(NULL, NULL);                                         // restore printing

    LIST_LITERAL(&list, "]}");                                         // json suffix
    return list.text;                                                    // caller releases it
}