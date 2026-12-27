// source/parser/parser_core.c
// Implementation of Parser core for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// creates a new parser instance for a token stream
Parser* parser_create(Token* tokens, int count, const char* filename, const char* source) {
    Parser* parser = (Parser*)malloc(sizeof(Parser));  // allocate parser struct
    parser->tokens = tokens;                       // store token array
    parser->count = count;                         // token count
    parser->current = 0;                           // start at first token
    parser->filename = strdup(filename);           // copy filename
    
    parser->symbols.names = NULL;                  // symbol name array
    parser->symbols.scope_levels = NULL;           // scope level array
    parser->symbols.kinds = NULL;                  // symbol kind array
    parser->symbols.types = NULL;                  // type array
    parser->symbols.param_counts = NULL;           // param count array
    parser->symbols.const_known = NULL;            // const known flags
    parser->symbols.const_values = NULL;           // const values
    parser->symbols.count = 0;                     // no symbols yet
    parser->symbols.capacity = 0;                  // no capacity yet
    parser->symbols.current_scope = 0;             // global scope
    parser->symbols.is_constant = NULL;            // is_constant flags
    parser->symbols.is_async = NULL;               // is_async flags
    parser->symbols.decl_lines = NULL;             // decl_lines array
    parser->symbols.hash_size = 64;                // hash table size
    parser->symbols.hash_table = (SymbolHashEntry**)calloc(parser->symbols.hash_size, sizeof(SymbolHashEntry*));  // allocate hash table
    arena_init(&parser->symbols.name_arena);       // initialize name arena
    parser->symbols.entry_pool = NULL;             // no hash entry pools yet
    parser->error_count = 0;                       // no errors yet
    parser->loop_depth = 0;                        // not in any loop
    parser->function_depth = 0;                    // not in any function
    parser->async_depth = 0;                       // not in any async function
    parser->top_level_depth = 1;                   // top-level starts as async context
    parser->pending_async = false;                 // no pending async marker
    parser->semantic_checks = true;                // perform semantic checks by default
    parser->expecting_indented_block = false;      // not expecting indent
    parser->expr_depth = 0;                        // no expression nesting yet
    parser->chain_depth = 0;                       // no operator/else-if chain yet
    parser->source = source;                       // store source pointer
    parser->source_dir = NULL;                     // will be set below
    parser_set_source_dir(parser, filename);       // set source directory

    for (int i = 0; i < ERROR_HISTORY_SIZE; i++) {  // init error history
        parser->last_error_lines[i] = -1;
        parser->last_error_columns[i] = -1;
    }
    parser->last_error_idx = 0;                    // start at beginning
    parser->last_error_line = -1;                  // no last error
    parser->last_error_column = -1;                // no last error

    parser->module_cache = NULL;                   // created lazily by parse_program
    parser->current_module = NULL;                 // set by caller for nested parsers
    parser->owns_module_cache = false;

    return parser;                                 // return new parser
}

// destroys a parser and frees all associated resources
void parser_destroy(Parser* parser) {
    if (parser) {
        free(parser->filename);                    // free filename
        free(parser->source_dir);                  // free source directory

        arena_destroy(&parser->symbols.name_arena);  // free name arena (frees all names)
        free(parser->symbols.names);               // free names array
        free(parser->symbols.scope_levels);        // free scope levels array
        free(parser->symbols.kinds);               // free kinds array
        free(parser->symbols.types);               // free types array
        free(parser->symbols.param_counts);        // free param counts
        free(parser->symbols.const_known);         // free const flags
        free(parser->symbols.const_values);        // free const values
        free(parser->symbols.is_constant);         // free is_constant flags
        free(parser->symbols.is_async);            // free is_async flags
        free(parser->symbols.decl_lines);          // free decl_lines array

        pool_destroy(parser->symbols.entry_pool);  // free all hash entry pools
        free(parser->symbols.hash_table);          // free hash table buckets

        if (parser->owns_module_cache && parser->module_cache) {
            module_cache_destroy(parser->module_cache);   // free shared import registry
        }
        parser->module_cache = NULL;
        parser->current_module = NULL;

        free(parser);                              // free parser itself
    }
}

// peeks at a token ahead without consuming it
Token* peek(Parser* parser, int offset) {
    int idx = parser->current + offset;            // compute token index
    if (idx >= parser->count) return &parser->tokens[parser->count - 1];  // EOF
    return &parser->tokens[idx];                   // return token
}

// returns the current token without consuming it
Token* current_token(Parser* parser) {
    return peek(parser, 0);                        // peek at offset 0
}

// advances to the next token and returns the previous one
Token* advance(Parser* parser) {
    if (parser->current >= parser->count) return &parser->tokens[parser->count - 1];  // EOF
    return &parser->tokens[parser->current++];     // return current and advance
}

// checks if the current token is of the given type
bool check(Parser* parser, SinterTokenType type) {
    if (current_token(parser)->type == TOKEN_EOF) {
        return type == TOKEN_EOF;                  // EOF matches EOF only
    }
    return current_token(parser)->type == type;    // compare types
}

// checks if the next token is of the given type
bool check_next(Parser* parser, SinterTokenType type) {
    if (peek(parser, 1)->type == TOKEN_EOF) return false;  // next is EOF
    return peek(parser, 1)->type == type;                  // compare next token type
}

// consumes a token if it matches the expected type
bool match(Parser* parser, SinterTokenType type) {
    if (check(parser, type)) {  // current token matches
        advance(parser);        // consume it
        return true;            // matched
    }
    return false;               // no match
}

// consumes a token or reports an error if the type doesn't match
Token* consume(Parser* parser, SinterTokenType type, const char* message) {
    if (check(parser, type)) {                     // current token matches
        return advance(parser);                    // consume and return
    }
    parser_error(parser, message);                 // report error
    return NULL;                                   // error
}

// skips over newline tokens
void skip_newlines(Parser* parser) {
    while (check(parser, TOKEN_NEWLINE)) {         // while newline token
        advance(parser);                           // skip it
    }
}
