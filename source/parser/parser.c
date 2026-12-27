// source/parser/parser.c
// Implementation of Parser for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// warns about expression statements that have no effect
static void parser_check_expr_statement(Parser* parser, ASTNode* expr) {
    if (!parser->semantic_checks || !expr) return;
    
    if (!expr_has_side_effect(expr)) {             // expression has no effect
        int line_len = get_line_length(parser->source, expr->line);
        int len = line_len - (expr->column - 1);
        if (len < 1) len = 1;
        
        parser_error_at(parser, expr->line, expr->column, len,
                        "Expression statement has no effect");  // warning
    }
}

// parses a single statement, dispatching by token type
static ASTNode* parse_statement(Parser* parser) {
    skip_newlines(parser);                         // skip whitespace

    if (check(parser, TOKEN_EOF)) {
        return NULL;                                // no more tokens
    }
    
    Token* token = current_token(parser);
    
    switch (token->type) {
        case TOKEN_EOF:
            return NULL;
            
        case TOKEN_NEWLINE:
            advance(parser);
            return NULL;                             // empty line
            
        case TOKEN_IMPORT:
            return parse_import_statement(parser);
            
        case TOKEN_CONSTANT:
            return parse_constant_declaration(parser);
            
        case TOKEN_FUNCTION:
            return parse_function(parser);
            
        case TOKEN_ASYNC: {
            Token* async_kw = advance(parser);         // consume 'async'
            if (!check(parser, TOKEN_FUNCTION)) {
                parser_error_at(parser, async_kw->line, async_kw->column, 5,
                    "Expected 'function' after 'async'");  // error
                return NULL;
            }
            parser->pending_async = true;              // mark next function as async
            ASTNode* fn = parse_function(parser);      // parse the function normally
            parser->pending_async = false;             // clear flag
            if (fn) fn->function_decl.is_async = true; // mark it async
            return fn;                                 // return async function node
        }

        case TOKEN_IF:
            return parse_if_statement(parser);
            
        case TOKEN_ELSE: {
            advance(parser);
            parser->expecting_indented_block = true;
            return parse_block(parser, true, "else");  // else block
        }

        case TOKEN_FOR:
            return parse_for_statement(parser);
            
        case TOKEN_RETURN:
            return parse_return_statement(parser);
            
        case TOKEN_BREAK:
            return parse_break_statement(parser);
            
        case TOKEN_CONTINUE:
            return parse_continue_statement(parser);
            
        case TOKEN_MATCH:
            return parse_match_statement(parser);

        case TOKEN_IDENTIFIER: {
            if (peek(parser, 1)->type == TOKEN_EQUAL || peek(parser, 1)->type == TOKEN_COMMA) {
                ASTNode* node = parse_var_decl_or_assign(parser);  // variable declaration or assignment
                if (node) return node;
                return NULL;
            }
            
            ASTNode* expr = parse_expression(parser);
            if (expr) {
                if (check(parser, TOKEN_DOT)) {    // dot access in statement - error
                    Token* dot = current_token(parser);
                    int dot_line = dot->line;
                    int dot_col = dot->column;
                    advance(parser);
                    
                    Token* member = current_token(parser);
                    if (member->type == TOKEN_IDENTIFIER || member->type == TOKEN_NUMBER || 
                        (member->type >= TOKEN_FUNCTION && member->type <= TOKEN_FALSE)) {
                        parser_error_at(parser, member->line, member->column,
                                    member->value ? (int)utf8_char_len(member->value) : 1,
                            "Dot access is restricted to imported modules. Use bracket notation '[]' for table access.");  // error
                        advance(parser);
                    } else {
                        parser_error_at(parser, dot_line, dot_col, 1,
                            "Dot access is restricted to imported modules. Use bracket notation '[]' for table access.");  // error
                    }
                    
                    while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                        advance(parser);
                    }
                }
                
                parser_check_expr_statement(parser, expr);  // check for side effects
                return ast_create_expr_stmt(expr);
            }
            return NULL;
        }
        
        case TOKEN_INDENT:
        case TOKEN_DEDENT:
            advance(parser);
            return NULL;                             // indentation tokens

        default: {
            ASTNode* expr = parse_expression(parser);
            if (expr) {
                if (check(parser, TOKEN_DOT)) {    // dot access in statement - error
                    Token* dot = current_token(parser);
                    int dot_line = dot->line;
                    int dot_col = dot->column;
                    advance(parser);
                    
                    Token* member = current_token(parser);
                    if (member->type == TOKEN_IDENTIFIER || member->type == TOKEN_NUMBER || 
                        (member->type >= TOKEN_FUNCTION && member->type <= TOKEN_FALSE)) {
                        parser_error_at(parser, member->line, member->column,
                                    member->value ? (int)utf8_char_len(member->value) : 1,
                            "Dot access is restricted to imported modules. Use bracket notation '[]' for table access.");  // error
                        advance(parser);
                    } else {
                        parser_error_at(parser, dot_line, dot_col, 1,
                            "Dot access is restricted to imported modules. Use bracket notation '[]' for table access.");  // error
                    }
                    
                    while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                        advance(parser);
                    }
                }
                
                parser_check_expr_statement(parser, expr);  // check for side effects
                return ast_create_expr_stmt(expr);
            }
            advance(parser);
            return NULL;
        }
    }
}

// parses a block of statements with indentation
ASTNode* parse_block(Parser* parser, bool require_indent, const char* after_keyword) {
    ASTNodeList* statements = ast_list_create();   // statement list
    
    if (require_indent) {
        skip_newlines(parser);
        if (!match(parser, TOKEN_INDENT)) {        // missing indent
            Token* tok = current_token(parser);
            int line_len = get_line_length(parser->source, tok->line);
            if (line_len == 0) {
                line_len = get_line_length(parser->source, tok->line - 1);
            }
            int len = line_len - tok->column + 1;
            if (len < 1) len = 1;
            
            parser_error_at(parser, tok->line, tok->column, len,
                            "Expected indented block after '%s'", after_keyword ? after_keyword : "block");  // error
            
            while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                advance(parser);
            }
            
            return ast_create_block(statements);
        }
        parser->expecting_indented_block = false;
    }

    while (!check(parser, TOKEN_EOF) && !check(parser, TOKEN_DEDENT)) {
        if (check(parser, TOKEN_INDENT)) {         // unexpected indent
            if (!parser->expecting_indented_block) {
                Token* indent = current_token(parser);
                
                int line_len = get_line_length(parser->source, indent->line) - indent->column + 1;
                if (line_len < 1) line_len = 1;
                
                parser_error_at(parser, indent->line, indent->column,
                              line_len,
                              "Unexpected indentation");  // error
                
                advance(parser);
                ASTNode* stmt = parse_statement(parser);
                if (stmt) {
                    ast_free_node(stmt);            // free skipped statement
                }
                continue;
            }
            advance(parser);
            continue;
        }

        if (statements->count > 0) {               // check for unreachable code
            ASTNode* last = statements->nodes[statements->count - 1];
            bool is_unreachable = (last->type == AST_BREAK_STMT) ||
                                (last->type == AST_CONTINUE_STMT) ||
                                (last->type == AST_RETURN_STMT && last->return_stmt.value != NULL);
            if (is_unreachable) {
                Token* tok = current_token(parser);
                parser_error_at(parser, tok->line, tok->column, 
                            tok->value ? (int)utf8_char_len(tok->value) : 1,
                            "Unreachable code after control flow statement");  // warning
            }
        }

        ASTNode* stmt = parse_statement(parser);    // parse next statement
        if (stmt) {
            ast_list_add(statements, stmt);         // add to block
            parser->expecting_indented_block = false;
        }
        skip_newlines(parser);
    }
    match(parser, TOKEN_DEDENT);                   // consume dedent
    return ast_create_block(statements);           // return block node
}

// pre-scan pass that registers top-level function and constant names before the main parse
static void prescan_declarations(Parser* parser) {
    int saved_pos = parser->current;               // save parse position to restore afterward
    int depth = 0;                                 // indent depth tracked via INDENT/DEDENT tokens

    while (parser->current < parser->count) {
        Token* token = &parser->tokens[parser->current];

        if (token->type == TOKEN_EOF) break;       // end of token stream

        if (token->type == TOKEN_INDENT) {         // entering nested block
            depth++;
            parser->current++;
            continue;
        }
        if (token->type == TOKEN_DEDENT) {         // leaving nested block
            if (depth > 0) depth--;
            parser->current++;
            continue;
        }

        if (depth == 0 && token->type == TOKEN_FUNCTION) {  // top-level function declaration
            int j = parser->current + 1;
            if (j < parser->count && parser->tokens[j].type == TOKEN_IDENTIFIER) {
                Token* name_tok = &parser->tokens[j];        // function name token
                int param_count = 0;                          // parameter counter
                j++;
                if (j < parser->count && parser->tokens[j].type == TOKEN_LPAREN) {
                    j++;
                    bool expect_param = true;                 // expecting a parameter name next
                    while (j < parser->count &&
                           parser->tokens[j].type != TOKEN_RPAREN &&
                           parser->tokens[j].type != TOKEN_EOF) {
                        if (parser->tokens[j].type == TOKEN_IDENTIFIER && expect_param) {
                            param_count++;                    // count parameter name
                            expect_param = false;
                        } else if (parser->tokens[j].type == TOKEN_COMMA) {
                            expect_param = true;              // next identifier is a parameter
                        }
                        j++;
                    }
                }

                if (symbol_index_in_scope(parser, name_tok->value, 0) < 0) {
                    parser_declare_symbol(parser, name_tok->value, PARSER_SYM_FUNCTION,
                                          TYPE_FUNCTION, param_count,
                                          name_tok->line, name_tok->column);  // pre-register function
                }
            }
        } else if (depth == 0 && token->type == TOKEN_CONSTANT) {  // top-level constant declaration
            int j = parser->current + 1;
            if (j < parser->count && parser->tokens[j].type == TOKEN_IDENTIFIER) {
                Token* name_tok = &parser->tokens[j];  // constant name token
                if (symbol_index_in_scope(parser, name_tok->value, 0) < 0) {
                    parser_declare_symbol(parser, name_tok->value, PARSER_SYM_CONSTANT,
                                          TYPE_ANY, 0,
                                          name_tok->line, name_tok->column);  // pre-register constant
                }
            }
        }

        parser->current++;
    }

    parser->current = saved_pos;                   // restore parse position
}

// parses the entire program as a sequence of statements
ASTNode* parse_program(Parser* parser) {
    // the outermost parse_program owns the shared import cache
    if (!parser->module_cache) {
        parser->module_cache = (ModuleCache*)calloc(1, sizeof(ModuleCache));
        parser->owns_module_cache = true;
    }

    // a top-level parse (no current_module yet)
    if (!parser->current_module && parser->filename && parser->filename[0] != '\0' &&
        parser->filename[0] != '<') {
        char canonical[PATH_MAX];
        canonicalize_module_path(parser->filename, canonical, sizeof(canonical));
        parser->current_module = module_cache_insert(parser->module_cache, canonical);
    }

    prescan_declarations(parser);  // first pass: register forward declarations

    // publish pre-scan declarations into the cache
    if (parser->current_module) {
        for (int i = 0; i < parser->symbols.count; i++) {
            if (parser->symbols.scope_levels[i] != 0) continue;
            CachedModuleSymbol* s = (CachedModuleSymbol*)calloc(1, sizeof(CachedModuleSymbol));
            if (!s) continue;
            s->name = strdup(parser->symbols.names[i]);
            s->kind = parser->symbols.kinds[i];
            s->type = parser->symbols.types[i];
            s->param_count = parser->symbols.param_counts[i];
            s->is_async = parser->symbols.is_async[i];
            s->next = parser->current_module->symbols;
            parser->current_module->symbols = s;
        }
    }

    ASTNodeList* statements = ast_list_create();   // program statements
    
    int prev_pos = -1;                              // prevent infinite loops
    
    while (!check(parser, TOKEN_EOF)) {
        if (parser->current == prev_pos) {
            break;                                  // stuck, exit
        }
        prev_pos = parser->current;
        
        ASTNode* stmt = parse_statement(parser);    // parse each statement
        if (stmt) {
            ast_list_add(statements, stmt);         // add to program
        }
        
        skip_newlines(parser);
    }

    // mark fully parsed so future imports replay symbols instead of reparsing
    if (parser->current_module) {
        parser->current_module->state = 1;
    }

    ASTNode* program = ast_create_block(statements);
    program->type = AST_PROGRAM;                    // mark as program root
    return program;
}
