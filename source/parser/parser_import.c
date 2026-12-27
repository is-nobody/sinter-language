// source/parser/parser_import.c
// Implementation of Parser imports for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// parses an import statement with module file loading and optional alias
ASTNode* parse_import_statement(Parser* parser) {
    Token* import_kw = advance(parser);             // consume 'import'
    char* module_path = (char*)malloc(128);         // module path buffer
    int path_len = 0, path_cap = 128;
    module_path[0] = '\0';

#define APPEND_PATH(s) do { \
    int slen = (int)strlen(s); \
    if (path_len + slen + 2 >= path_cap) { \
        path_cap = (path_len + slen + 2) * 2; \
        module_path = (char*)realloc(module_path, path_cap); \
    } \
    strcat(module_path, s); \
    path_len += slen; \
} while(0)

    Token* first = current_token(parser);
    
    if (first->type == TOKEN_NEWLINE || first->type == TOKEN_EOF) {
        parser_error_at(parser, import_kw->line, import_kw->column + 7, 1,
                       "Expected module name");      // error
        free(module_path);
        return NULL;
    }
    
    if (!is_valid_import_segment(first->type)) {
        int len = first->value ? (int)utf8_char_len(first->value) : 1;
        const char* token_str = first->value ? first->value : token_type_name(first->type);
        parser_error_at(parser, first->line, first->column, len,
                       "Unexpected token '%s' after import", token_str);  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);
        }
        free(module_path);
        return NULL;
    }
    APPEND_PATH(first->value);                      // add first segment
    advance(parser);

    bool is_builtin = parser_is_known_builtin_module(first->value) && 
                      !check(parser, TOKEN_SLASH) && !check(parser, TOKEN_DOT);

    if (!is_builtin) {
        while (match(parser, TOKEN_SLASH)) {        // handle path separators
            Token* sep = &parser->tokens[parser->current - 1];
            APPEND_PATH("/");
            Token* next = current_token(parser);
            if (is_valid_import_segment(next->type)) {
                APPEND_PATH(next->value);
                advance(parser);
            } else {
                parser_error_at(parser, sep->line, sep->column + 1, 1,
                              "Expected module name after '/'");  // error
                while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                    advance(parser);
                }
                free(module_path);
                return NULL;
            }
        }

        if (check(parser, TOKEN_DOT)) {            // '.sinter' extension
            Token* dot_token = current_token(parser);
            advance(parser);
            APPEND_PATH(".");
            Token* next = current_token(parser);
            if (next->type != TOKEN_EOF && next->type == TOKEN_IDENTIFIER && strcmp(next->value, "sinter") == 0) {
                APPEND_PATH("sinter");
                advance(parser);
            } else {
                parser_error_at(parser, dot_token->line, dot_token->column, 1,
                              "Import path must end with '.sinter'");  // error
                while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                    advance(parser);
                }
                free(module_path);
                return NULL;
            }
        } else {
            parser_error_at(parser, first->line, first->column, (int)utf8_char_len(module_path),
                            "Import path must end with '.sinter'");  // error
            while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                advance(parser);
            }
            free(module_path);
            return NULL;
        }
    }

    char* alias_name = NULL;
    if (match(parser, TOKEN_AS)) {
        if (is_builtin) {
            Token* as_token = &parser->tokens[parser->current - 1];  // the 'as' token
            parser_error_at(parser, as_token->line, as_token->column, 2,
                          "Cannot use 'as' alias with built-in module '%s'", first->value);  // error
            // skip the rest of the line
            while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                advance(parser);
            }
            free(module_path);
            return NULL;
        }
        
        Token* alias_token = current_token(parser);
        if (!is_valid_import_segment(alias_token->type)) {
            int len = alias_token->value ? (int)utf8_char_len(alias_token->value) : 1;
            if (alias_token->type == TOKEN_STRING) {
                len += 2;
            }
            parser_error_at(parser, alias_token->line, alias_token->column, len,
                           "Expected alias name after 'as'");  // error
            free(module_path);
            return NULL;
        }
        
        if (alias_token->type == TOKEN_IDENTIFIER || 
            (alias_token->type >= TOKEN_FUNCTION && alias_token->type <= TOKEN_FALSE)) {
            alias_name = strdup(alias_token->value);
            advance(parser);
        } else {
            int len = alias_token->value ? (int)utf8_char_len(alias_token->value) : 1;
            if (alias_token->type == TOKEN_STRING) {
                len += 2;
            }
            parser_error_at(parser, alias_token->line, alias_token->column, 
                          len,
                          "Invalid alias name");  // error
            free(module_path);
            return NULL;
        }
    }

    if (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
        Token* extra = current_token(parser);
        int len = extra->value ? (int)utf8_char_len(extra->value) : 1;
        parser_error_at(parser, extra->line, extra->column, len,
                       "Unexpected token after import");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);
        }
        free(module_path);
        if (alias_name) free(alias_name);
        return NULL;
    }

    char* dot_name;
    if (alias_name) {
        dot_name = strdup(alias_name);
        free(alias_name);
    } else {
        dot_name = (char*)malloc(strlen(module_path) + 1);
        strcpy(dot_name, module_path);
        if (!is_builtin) {
            dot_name[strlen(dot_name) - strlen(".sinter")] = '\0';  // remove '.sinter'
        }
    }

    for (char* p = dot_name; *p; p++) {
        if (*p == '/') *p = '.';                    // convert '/' to '.'
    }

    ASTNode* import_node = ast_create_import(dot_name, import_kw->line, import_kw->column);

    {
        char path_copy[1024];
        strncpy(path_copy, dot_name, sizeof(path_copy) - 1);
        path_copy[sizeof(path_copy) - 1] = '\0';
        
        char* segment = strtok(path_copy, ".");     // split by '.'
        char accumulated[1024] = "";
        
        while (segment) {
            if (strlen(accumulated) > 0) {
                strcat(accumulated, ".");
            }
            strcat(accumulated, segment);
            
            if (symbol_index_recursive(parser, accumulated) < 0) {
                parser_declare_symbol(parser, accumulated, PARSER_SYM_MODULE, 
                                    TYPE_TABLE, 0, import_kw->line, import_kw->column);  // declare module
            }
            
            segment = strtok(NULL, ".");
        }
    }

    if (is_builtin) {                               // builtin module, no file to load
        free(module_path);
        free(dot_name);
        return import_node;
    }

    char full_path[PATH_MAX];
    snprintf(full_path, sizeof(full_path), "%s/%s", parser->source_dir, module_path);  // build full path

    // dedupe by canonical path: a file already parsed earlier is reused
    char canonical[PATH_MAX];
    canonicalize_module_path(full_path, canonical, sizeof(canonical));
    CachedModule* cached = module_cache_find(parser->module_cache, canonical);
    if (cached) {                                    // hit: state 0 (cycle) or 1 (done)
        for (CachedModuleSymbol* s = cached->symbols; s; s = s->next) {
            char full_name[1024];
            snprintf(full_name, sizeof(full_name), "%s.%s", dot_name, s->name);
            if (symbol_index_recursive(parser, full_name) < 0) {
                parser_declare_symbol(parser, full_name, s->kind, s->type,
                                      s->param_count, import_kw->line, import_kw->column);
                if (s->is_async) {
                    int idx = symbol_index_recursive(parser, full_name);
                    if (idx >= 0) parser_symbol_set_async(parser, idx, true);
                }
            }
        }
        free(module_path);
        free(dot_name);
        return import_node;                          // placeholder; body already emitted elsewhere
    }

    FILE* f = fopen(full_path, "rb");               // try to open file
    if (!f) {
        parser_error_at(parser, first->line, first->column, (int)utf8_char_len(module_path),
                        "Module '%s' not found (expected '%s')", dot_name, full_path);  // error
        free(module_path);
        free(dot_name);
        return import_node;
    }
    fseek(f, 0, SEEK_END);                         // seek to end
    long size = ftell(f);                           // get file size
    fseek(f, 0, SEEK_SET);                         // seek to start
    char* source = (char*)malloc(size + 1);         // allocate buffer
    size_t bytes_read = fread(source, 1, size, f);  // read file
    (void)bytes_read;
    source[size] = '\0';                            // null terminate
    fclose(f);

    Tokenizer* mod_tok = tokenizer_create(source, full_path);  // tokenize module
    int mod_count;
    Token* mod_tokens = tokenizer_tokenize(mod_tok, &mod_count);

    // register this file as in-progress before parsing its body
    CachedModule* new_entry = module_cache_insert(parser->module_cache, canonical);

    Parser* mod_parser = parser_create(mod_tokens, mod_count, full_path, source);
    mod_parser->semantic_checks = parser->semantic_checks;  // inherit semantic checks
    mod_parser->module_cache = parser->module_cache;         // share the import cache
    mod_parser->current_module = new_entry;                  // publish exports into this entry
    mod_parser->owns_module_cache = false;                   // borrowed, not owned
    free(mod_parser->source_dir);
    mod_parser->source_dir = strdup(parser->source_dir);  // inherit source dir

    ASTNode* mod_ast = parse_program(mod_parser);   // parse module

    if (parser_had_errors(mod_parser)) {
        parser->error_count += mod_parser->error_count;  // accumulate errors
    }

    for (int i = 0; i < mod_parser->symbols.count; i++) {  // import symbols
        if (mod_parser->symbols.scope_levels[i] == 0) {
            char full_name[1024];
            snprintf(full_name, sizeof(full_name), "%s.%s", 
                     dot_name, mod_parser->symbols.names[i]);  // prefix with alias/module name
            
            if (symbol_index_recursive(parser, full_name) < 0) {
                parser_declare_symbol(parser, full_name, 
                                    mod_parser->symbols.kinds[i],
                                    mod_parser->symbols.types[i],
                                    mod_parser->symbols.param_counts[i],
                                    import_kw->line, import_kw->column);  // declare imported symbol
                if (mod_parser->symbols.is_async[i]) {
                    int idx = symbol_index_recursive(parser, full_name);
                    if (idx >= 0) parser_symbol_set_async(parser, idx, true);
                }
            }
            
            if (mod_parser->symbols.kinds[i] == PARSER_SYM_MODULE) {  // nested modules
                char module_prefix[1024];
                snprintf(module_prefix, sizeof(module_prefix), "%s.", 
                         mod_parser->symbols.names[i]);
                
                for (int j = 0; j < mod_parser->symbols.count; j++) {
                    if (j != i && mod_parser->symbols.scope_levels[j] == 0) {
                        if (strncmp(mod_parser->symbols.names[j], module_prefix, 
                                   strlen(module_prefix)) == 0) {
                            char sub_full_name[1024];
                            snprintf(sub_full_name, sizeof(sub_full_name), "%s.%s", 
                                     dot_name, mod_parser->symbols.names[j]);
                            
                            if (symbol_index_recursive(parser, sub_full_name) < 0) {
                                parser_declare_symbol(parser, sub_full_name, 
                                                    mod_parser->symbols.kinds[j],
                                                    mod_parser->symbols.types[j],
                                                    mod_parser->symbols.param_counts[j],
                                                    import_kw->line, import_kw->column);  // declare nested symbol
                            }
                        }
                    }
                }
            }
        }
    }

    parser_destroy(mod_parser);                    // clean up module parser
    tokenizer_destroy(mod_tok);                    // clean up tokenizer
    free(source);                                  // free source buffer
    
    char* saved_dot_name = strdup(dot_name);
    free(module_path);
    free(dot_name);
#undef APPEND_PATH

    if (!mod_ast) {
        free(saved_dot_name);
        return import_node;
    }

    ast_free_node(import_node);                    // free placeholder import
    ASTNode* result = ast_create_module_block(saved_dot_name, mod_ast, import_kw->line, import_kw->column);
    free(saved_dot_name);
    return result;
}
