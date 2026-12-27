// source/parser/parser_literal.c
// Implementation of Parser literals for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// parses a number literal token
ASTNode* parse_number(Parser* parser) {
    Token* token = advance(parser);                // consume number token
    double value = atof(token->value);             // convert to double
    return ast_create_literal_number(value, token->line, token->column);  // create node
}

static const char* find_closing_brace(const char* str) {
    int brace_count = 0;                           // nested brace counter
    bool in_double_quotes = false;                 // inside double quotes
    bool in_single_quotes = false;                 // inside single quotes
    
    while (*str) {
        if (in_double_quotes) {
            if (*str == '\\' && *(str + 1)) {
                str += 2;                           // skip escaped char
                continue;
            }
            if (*str == '"') {
                in_double_quotes = false;           // exit double quotes
            }
        } else if (in_single_quotes) {
            if (*str == '\\' && *(str + 1)) {
                str += 2;                           // skip escaped char
                continue;
            }
            if (*str == '\'') {
                in_single_quotes = false;           // exit single quotes
            }
        } else {
            if (*str == '"') {
                in_double_quotes = true;            // enter double quotes
            } else if (*str == '\'') {
                in_single_quotes = true;            // enter single quotes
            } else if (*str == '{') {
                brace_count++;                       // nested opening
            } else if (*str == '}') {
                if (brace_count == 0) {
                    return str;                      // found matching closing brace
                }
                brace_count--;                       // nested closing
            }
        }
        str++;
    }
    return NULL;                                     // no matching brace found
}
// parses a string expression with interpolation support
static ASTNode* parse_string_expression(Parser* parser, const char* expr_str, int line, int column) {
    if (parser->expr_depth >= MAX_EXPR_DEPTH) {     // dos guard: nested string interpolation
        parser_error_at(parser, line, column, 1,
                        "Expression nesting too deep (max %d)", MAX_EXPR_DEPTH);
        return NULL;
    }
    Tokenizer* temp_tokenizer = tokenizer_create(expr_str, "<interpolation>");  // create temp tokenizer

    int temp_count = 0;
    Token* temp_tokens = tokenizer_tokenize(temp_tokenizer, &temp_count);  // tokenize interpolated expr

    if (!temp_tokens || tokenizer_has_error(temp_tokenizer)) {
        parser->error_count++;                     // signal outer parser to stop
        tokenizer_destroy(temp_tokenizer);         // clean up temp tokenizer
        return NULL;                               // abort interpolation parse
    }

    int base_column = column;                      // base column offset

    for (int i = 0; i < temp_count; i++) {
        int token_line = temp_tokens[i].line;
        int token_col = temp_tokens[i].column;

        if (token_line == 1) {
            temp_tokens[i].line = line;            // same line as string start
            temp_tokens[i].column = base_column + token_col;  // adjust column
        } else {
            temp_tokens[i].line = line + (token_line - 1);  // relative line offset
        }
    }

    Parser* temp_parser = parser_create(temp_tokens, temp_count, "<interpolation>", parser->source);
    temp_parser->semantic_checks = false;          // disable type checking
    temp_parser->expr_depth = parser->expr_depth;  // inherit parent depth: caps total nesting
    temp_parser->chain_depth = parser->chain_depth;// inherit parent chain budget

    free(temp_parser->source_dir);
    temp_parser->source_dir = strdup(parser->source_dir);  // inherit source dir

    for (int i = 0; i < parser->symbols.count; i++) {  // copy symbols from parent
        if (parser->symbols.scope_levels[i] <= parser->symbols.current_scope) {
            parser_declare_symbol(temp_parser,
                                  parser->symbols.names[i],
                                  parser->symbols.kinds[i],
                                  parser->symbols.types[i],
                                  parser->symbols.param_counts[i],
                                  0, 0);

            int new_idx = temp_parser->symbols.count - 1;
            temp_parser->symbols.const_known[new_idx] = parser->symbols.const_known[i];
            temp_parser->symbols.const_values[new_idx] = parser->symbols.const_values[i];
            temp_parser->symbols.is_constant[new_idx] = parser->symbols.is_constant[i];
            temp_parser->symbols.is_async[new_idx] = parser->symbols.is_async[i];
        }
    }
    temp_parser->symbols.current_scope = parser->symbols.current_scope;  // match scope

    ASTNode* expr = parse_expression(temp_parser);  // parse the expression

    if (parser_had_errors(temp_parser)) {
        parser->error_count += temp_parser->error_count;  // bubble up error count
        if (expr) ast_free_node(expr);             // discard partial ast
        parser_destroy(temp_parser);               // clean up temp parser
        tokenizer_destroy(temp_tokenizer);         // clean up temp tokenizer
        return NULL;                               // abort interpolation parse
    }

    if (expr) {                                    // mark all nodes as in interpolation
        ASTNodeList* work = ast_list_create();
        ast_list_add(work, expr);

        while (work->count > 0) {
            ASTNode* node = work->nodes[--work->count];
            if (!node) continue;

            node->in_interpolation = true;         // mark for error context

            switch (node->type) {
                case AST_BINARY:
                    ast_list_add(work, node->binary.right);
                    ast_list_add(work, node->binary.left);
                    break;
                case AST_UNARY:
                    ast_list_add(work, node->unary.operand);
                    break;
                case AST_CALL:
                    for (int i = 0; i < node->call.arguments->count; i++) {
                        ast_list_add(work, node->call.arguments->nodes[i]);
                    }
                    ast_list_add(work, node->call.callee);
                    break;
                case AST_INDEX_ACCESS:
                    ast_list_add(work, node->access.member);
                    ast_list_add(work, node->access.object);
                    break;
                case AST_TERNARY:
                    ast_list_add(work, node->ternary.false_expr);
                    ast_list_add(work, node->ternary.true_expr);
                    ast_list_add(work, node->ternary.condition);
                    break;
                case AST_TABLE_LITERAL:
                    for (int i = 0; i < node->table_literal.items->count; i++) {
                        ast_list_add(work, node->table_literal.items->nodes[i]);
                    }
                    for (int i = 0; i < node->table_literal.key_values->count; i++) {
                        ASTNode* kv = node->table_literal.key_values->nodes[i];
                        ast_list_add(work, kv->binary.right);
                        ast_list_add(work, kv->binary.left);
                    }
                    break;
                default:
                    break;
            }
        }

        ast_list_free(work);
    }
    
    parser_destroy(temp_parser);                   // clean up temp parser
    tokenizer_destroy(temp_tokenizer);             // clean up tokenizer
    return expr;                                   // return parsed expression
}

// parses a string literal with interpolation detection
ASTNode* parse_string(Parser* parser) {
    Token* token = advance(parser);                // consume string token
    const char* value = token->value;              // string content
    
    if (!strchr(value, '{')) {                     // no interpolation
        return ast_create_literal_string(value, token->line, token->column);  // simple string
    }

    ASTNodeList* parts = ast_list_create();        // list of string parts
    const char* p = value;                          // current position
    const char* start = value;                      // start of current segment

    while (*p) {
        if (*p == '\\' && *(p + 1) != '\0') {      // skip escaped chars
            p += 2;
            continue;
        }

        if (*p == '{') {                            // start of interpolation
            if (p > start) {                        // literal text before interpolation
                size_t len = p - start;
                char* text = (char*)malloc(len + 1);
                memcpy(text, start, len);
                text[len] = '\0';
                
                char* processed = (char*)malloc(len + 1);  // process escapes
                size_t j = 0;
                for (size_t i = 0; i < len; i++) {
                    if (text[i] == '\\' && i + 1 < len) {
                        char next = text[i + 1];
                        if (next == '{' || next == '}') {
                            processed[j++] = next;   // unescape
                            i++;
                        } else {
                            processed[j++] = text[i];
                        }
                    } else {
                        processed[j++] = text[i];
                    }
                }
                processed[j] = '\0';
                
                ASTNode* str_node = ast_create_literal_string(
                    processed, token->line, token->column + (int)(start - value));
                ast_list_add(parts, str_node);      // add literal part
                free(processed);
                free(text);
            }

            const char* expr_start = p + 1;         // start of expression
            const char* expr_end = find_closing_brace(expr_start);  // find matching '}'
            
            if (expr_end) {
                size_t expr_len = expr_end - expr_start;
                char* expr_str = (char*)malloc(expr_len + 1);
                memcpy(expr_str, expr_start, expr_len);
                expr_str[expr_len] = '\0';
                
                int expr_column = token->column;    // compute column position
                for (const char* p = value; p < expr_start; p++) {
                    if ((*p & 0xC0) != 0x80) expr_column++;
                }
                
                ASTNode* expr_node = parse_string_expression(   // parse interpolated expr
                    parser, expr_str,
                    token->line,
                    expr_column);
                
                if (expr_node) {
                    ast_list_add(parts, expr_node);  // add expression part
                }
                
                free(expr_str);
                p = expr_end + 1;                   // skip past '}'
                start = p;                           // start new segment
            } else {
                p++;
            }
        } else {
            p++;
        }
    }
    
    if (p > start) {                                // trailing literal text
        size_t len = p - start;
        char* text = (char*)malloc(len + 1);
        memcpy(text, start, len);
        text[len] = '\0';
        
        char* processed = (char*)malloc(len + 1);  // process escapes
        size_t j = 0;
        for (size_t i = 0; i < len; i++) {
            if (text[i] == '\\' && i + 1 < len) {
                char next = text[i + 1];
                if (next == '{' || next == '}') {
                    processed[j++] = next;           // unescape
                    i++;
                } else {
                    processed[j++] = text[i];
                }
            } else {
                processed[j++] = text[i];
            }
        }
        processed[j] = '\0';
        
        ASTNode* str_node = ast_create_literal_string(
            processed, token->line, token->column + (int)(start - value));
        ast_list_add(parts, str_node);              // add trailing literal
        free(processed);
        free(text);
    }
    
    return ast_create_string_interp(parts);         // create interpolation node
}

// parses a none/null literal
ASTNode* parse_none(Parser* parser) {
    Token* token = advance(parser);                // consume 'none' token
    return ast_create_literal_none(token->line, token->column);
}

// parses a boolean literal
ASTNode* parse_bool(Parser* parser) {
    Token* token = advance(parser);                // consume 'true' or 'false'
    return ast_create_literal_bool(
        token->type == TOKEN_TRUE, token->line, token->column);
}

// parses an identifier
ASTNode* parse_identifier(Parser* parser) {
    Token* token = advance(parser);                // consume identifier token
    return ast_create_identifier(token->value, token->line, token->column);
}

// parses a table literal with positional items and key-value pairs
ASTNode* parse_table_literal(Parser* parser) {
    Token* open_bracket = advance(parser);         // consume '['
    int line = open_bracket->line;
    int column = open_bracket->column;

    ASTNodeList* items = ast_list_create();        // positional items list
    ASTNodeList* key_values = ast_list_create();   // key-value pairs list

    skip_newlines(parser);                         // skip whitespace

    if (!check(parser, TOKEN_RBRACKET)) {          // not empty table
        while (true) {
            skip_newlines(parser);

            bool is_key = (check(parser, TOKEN_STRING) || check(parser, TOKEN_NUMBER)) &&
                          check_next(parser, TOKEN_EQUAL);  // detect key-value

            if (is_key) {
                Token* key_token = advance(parser);
                advance(parser);                    // '='

                ASTNode* key_node;
                if (key_token->type == TOKEN_NUMBER) {
                    key_node = ast_create_literal_number(
                        atof(key_token->value),     // numeric key stays numeric
                        key_token->line, key_token->column);
                } else {
                    key_node = ast_create_literal_string(
                        key_token->value,           // string key stays string
                        key_token->line, key_token->column);
                }

                ASTNode* value = parse_expression(parser);
                ASTNode* kv_node = ast_create_binary(TOKEN_EQUAL, key_node, value);
                ast_list_add(key_values, kv_node);  // add key-value pair
            } else {
                if (check(parser, TOKEN_IDENTIFIER) && check_next(parser, TOKEN_EQUAL)) {
                    Token* id_token = advance(parser);
                    advance(parser);
                    
                    int len = id_token->value ? (int)utf8_char_len(id_token->value) : 1;
                    parser_error_at(parser, id_token->line, id_token->column, len,
                                    "Table keys must be strings, got identifier '%s'. Use \"%s\" instead",
                                    id_token->value, id_token->value);  // error
                    
                    parse_expression(parser);      // skip value
                } else {
                    ASTNode* item = parse_expression(parser);
                    ast_list_add(items, item);      // add positional item
                }
            }

            skip_newlines(parser);
            
            if (check(parser, TOKEN_COMMA)) {      // comma separator
                Token* comma_token = current_token(parser);
                advance(parser);
                
                skip_newlines(parser);
                
                if (check(parser, TOKEN_RBRACKET)) {  // trailing comma
                    parser_error_at(parser, comma_token->line, comma_token->column, 1,
                                    "Extra comma at the end of the table");
                    break;
                }
            } else {
                break;                              // end of table
            }
        }
    }

    skip_newlines(parser);
    consume(parser, TOKEN_RBRACKET, "Expected ']' after table literal");  // closing bracket

    return ast_create_table_literal(items, key_values, line, column);
}
