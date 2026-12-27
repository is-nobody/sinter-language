// source/parser/parser_expr.c
// Implementation of Parser expressions for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// forward declarations
static ASTNode* parse_infix(Parser* parser, ASTNode* left);

// returns the precedence of a token type for Pratt parsing
static Precedence get_precedence(SinterTokenType type) {
    switch (type) {
        case TOKEN_EQUAL: return PREC_ASSIGNMENT;    // lowest precedence
        case TOKEN_OR: return PREC_OR;               // logical or
        case TOKEN_AND: return PREC_AND;             // logical and
        case TOKEN_IF: return PREC_OR;               // ternary
        case TOKEN_EQUAL_EQUAL:
        case TOKEN_NOT_EQUAL: return PREC_EQUALITY;  // equality
        case TOKEN_LESS:
        case TOKEN_GREATER:
        case TOKEN_LESS_EQUAL:
        case TOKEN_GREATER_EQUAL: return PREC_COMPARISON;  // comparison
        case TOKEN_PLUS:
        case TOKEN_MINUS: return PREC_TERM;          // addition/subtraction
        case TOKEN_STAR:
        case TOKEN_SLASH:
        case TOKEN_PERCENT: return PREC_FACTOR;      // multiplication/division
        default: return PREC_NONE;                   // no precedence
    }
}

// parses a parenthesized expression
static ASTNode* parse_group(Parser* parser) {
    advance(parser);                               // consume '('
    skip_newlines(parser);
    ASTNode* expr = parse_expression(parser);      // parse inner expression
    skip_newlines(parser);
    consume(parser, TOKEN_RPAREN, "Expected ')' after expression");  // closing paren
    return expr;                                   // return inner expression
}

// parses a prefix expression (primary or unary)
ASTNode* parse_prefix(Parser* parser) {
    Token* token = current_token(parser);
    switch (token->type) {
        case TOKEN_NUMBER:     return parse_number(parser);
        case TOKEN_STRING:     return parse_string(parser);
        case TOKEN_NONE:       return parse_none(parser);
        case TOKEN_TRUE:
        case TOKEN_FALSE:      return parse_bool(parser);
        case TOKEN_IDENTIFIER: return parse_identifier(parser);
        case TOKEN_LBRACKET:   return parse_table_literal(parser);
        case TOKEN_LPAREN:     return parse_group(parser);
        case TOKEN_MINUS: {
            advance(parser);                           // consume '-'
            ASTNode* operand = parse_precedence(parser, PREC_UNARY);  // parse operand
            if (!operand) {
                parser_error(parser, "Expected expression after unary minus");
                return NULL;
            }
            return ast_create_unary(TOKEN_MINUS, operand);
        }
        case TOKEN_AWAIT: {
            Token* await_kw = advance(parser);                          // consume 'await'
            if (parser->semantic_checks && parser->async_depth == 0 &&
                parser->top_level_depth == 0) {
                parser_error_at(parser, await_kw->line, await_kw->column, 5,
                    "'await' outside of async function");               // error
            }
            ASTNode* operand = parse_precedence(parser, PREC_UNARY);    // parse the awaited expression
            if (!operand) {
                parser_error_at(parser, await_kw->line, await_kw->column + 5, 1,
                    "Expected expression after 'await'");               // error
                return NULL;
            }
            if (parser->semantic_checks) {                              // validate await target
                bool awaitable = false;                                 // whether operand may produce a future
                if (operand->type == AST_CALL) {
                    char full_name[256] = "";                           // resolved call name buffer
                    const char* func_name = resolve_call_name(operand->call.callee,
                                                              full_name, sizeof(full_name));
                    if (func_name) {
                        if (lookup_builtin(func_name)) {
                            awaitable = true;                           // any builtin returns a future
                        } else {
                            int sym_idx = symbol_index_recursive(parser, func_name);
                            if (sym_idx >= 0 && parser->symbols.is_async[sym_idx]) {
                                awaitable = true;                       // user async function
                            }
                        }
                    }
                }
                if (!awaitable) {
                    int err_len = get_node_len(operand);
                    if (err_len < 1) err_len = 1;
                    parser_error_at(parser, operand->line, operand->column, err_len,
                        "'await' requires a call to an async function or builtin");  // error
                }
            }
            return ast_create_await(operand);                           // wrap in await node
        }
        case TOKEN_EOF:
        case TOKEN_NEWLINE:
            return NULL;                             // no expression
        default:
            parser_error(parser, "Expected expression");
            return NULL;
    }
}

// parses an infix expression (binary, call, or access)
static ASTNode* parse_infix(Parser* parser, ASTNode* left) {
    Token* token = current_token(parser);

    switch (token->type) {
        case TOKEN_LPAREN:
            return parse_call(parser, left);         // function call
        case TOKEN_LBRACKET:
            return parse_index_access(parser, left); // index access
        case TOKEN_DOT: {
            int pos_before = parser->current;
            ASTNode* result = parse_member_access(parser, left);  // member access
            if (!result || parser->current == pos_before) {
                return left;                         // not a member access
            }
            return result;
        }
        
        case TOKEN_IF: {
            Token* if_token = advance(parser);       // consume 'if'
            
            ASTNode* condition = parse_expression(parser);  // parse condition
            
            if (!condition) {
                parser_error_at(parser, if_token->line, if_token->column, 2,
                                "Expected condition after 'if'");
                return left;
            }

            parser_check_condition(parser, condition, "Ternary");  // validate condition
            
            consume(parser, TOKEN_ELSE, "Expected 'else' in ternary expression");  // 'else'
            
            ASTNode* false_expr = parse_precedence(parser, PREC_OR);  // false branch
            
            if (check(parser, TOKEN_ELSE) || check(parser, TOKEN_IF)) {
                Token* next_token = current_token(parser);
                int remaining_len = get_line_length(parser->source, next_token->line) - (next_token->column - 1);
                if (remaining_len < 1) remaining_len = 1;
                parser_error_at(parser, next_token->line, next_token->column, remaining_len,
                    "Only one 'else' allowed in ternary expression. Use if/else if/else for multiple conditions");
                while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) advance(parser);
                return ast_create_ternary(condition, left, false_expr, if_token->line, if_token->column);
            }
            return ast_create_ternary(condition, left, false_expr, if_token->line, if_token->column);
        }

        case TOKEN_PLUS:
        case TOKEN_MINUS:
        case TOKEN_STAR:
        case TOKEN_SLASH:
        case TOKEN_PERCENT:
        case TOKEN_EQUAL_EQUAL:
        case TOKEN_NOT_EQUAL:
        case TOKEN_LESS:
        case TOKEN_GREATER:
        case TOKEN_LESS_EQUAL:
        case TOKEN_GREATER_EQUAL:
        case TOKEN_AND:
        case TOKEN_OR: {
            advance(parser);                           // consume operator
            Precedence prec = get_precedence(token->type);
            ASTNode* right = parse_precedence(parser, prec);  // parse right operand
            
            if (!right) {
                return left;
            }
            
            if (parser->semantic_checks && 
                (token->type == TOKEN_AND || token->type == TOKEN_OR)) {
                if (!is_explicit_condition(left)) {
                    parser_error_at(parser, left->line, left->column, get_node_len(left),
                        "Logical operator '%s' requires explicit condition",
                        binary_op_name(token->type));  // error
                }
                if (!is_explicit_condition(right)) {
                    parser_error_at(parser, right->line, right->column, get_node_len(right),
                        "Logical operator '%s' requires explicit condition",
                        binary_op_name(token->type));  // error
                }
            }
            
            return ast_create_binary(token->type, left, right);
        }
        case TOKEN_EQUAL: {
            advance(parser);                           // consume '='
            ASTNode* right = parse_precedence(parser, PREC_ASSIGNMENT - 1);  // parse value
            if (left->type == AST_IDENTIFIER) {
                int idx = symbol_index_recursive(parser, left->identifier.name);
                if (idx >= 0 && parser->symbols.is_constant[idx]) {
                    parser_error_at(parser, left->line, left->column, 
                                (int)utf8_char_len(left->identifier.name),
                                "Cannot reassign constant '%s'", left->identifier.name);  // error
                }
                return ast_create_var_assign(
                    left->identifier.name, right, false, NULL,
                    token->line, token->column);
            } else if (left->type == AST_INDEX_ACCESS) {
                // walk the entire access chain down to the root node
                ASTNode* root = left;
                while (root->type == AST_INDEX_ACCESS) {
                    root = root->access.object;
                }

                char* name = NULL;
                if (root->type == AST_IDENTIFIER) {
                    name = root->identifier.name;
                    int idx = symbol_index_recursive(parser, name);
                    if (idx >= 0 && parser->symbols.is_constant[idx]) {
                        parser_error_at(parser, root->line, root->column,
                                    (int)utf8_char_len(name),
                                    "Cannot modify element of constant '%s'", name);  // error
                    }
                }
                return ast_create_var_assign(
                    name, right, false, left,
                    token->line, token->column);
            }
            parser_error_at(parser, left->line, left->column, get_node_len(left),
                            "Invalid assignment target");
            return NULL;
        }
        default:
            return NULL;                             // not an infix operator
    }
}

// core pratt parser that handles precedence climbing
ASTNode* parse_precedence(Parser* parser, Precedence precedence) {
    if (parser->expr_depth >= MAX_EXPR_DEPTH) {     // dos guard: nested parens/tables/unary
        Token* tok = current_token(parser);
        parser_error_at(parser, tok->line, tok->column,
                        tok->value ? (int)utf8_char_len(tok->value) : 1,
                        "Expression nesting too deep (max %d)", MAX_EXPR_DEPTH);
        return NULL;
    }
    parser->expr_depth++;                           // enter one Pratt level

    ASTNode* left = parse_prefix(parser);           // parse prefix expression
    
    if (!left) {
        parser->expr_depth--;                       // unwind before early return
        return NULL;                                // no expression
    }
    
    int prev_pos = -1;                              // prevent infinite loops
    
    while (true) {
        if (parser->current == prev_pos) {
            break;                                  // stuck, exit
        }
        prev_pos = parser->current;

        if (++parser->chain_depth > MAX_CHAIN_DEPTH) {   // DoS guard: 1+1+1+... or a.b.c...
            Token* tk = current_token(parser);
            parser_error_at(parser, tk->line, tk->column,
                            tk->value ? (int)utf8_char_len(tk->value) : 1,
                            "Operator chain too long (max %d)", MAX_CHAIN_DEPTH);
            parser->chain_depth = 0;
            parser->expr_depth--;
            return left;                            // keep partial tree linked in
        }

        Token* token = current_token(parser);
        Precedence current_prec = get_precedence(token->type);
        if (token->type == TOKEN_LPAREN || token->type == TOKEN_LBRACKET || token->type == TOKEN_DOT) {
            current_prec = PREC_CALL;               // call precedence
        }
        if (current_prec <= precedence) break;      // stop if lower precedence
        
        ASTNode* new_left = parse_infix(parser, left);  // parse infix
        
        if (!new_left) {
            parser->expr_depth--;                   // unwind before early return
            return left;                            // no more infix
        }
        
        left = new_left;                            // continue with new left
    }
    parser->chain_depth = 0;                        // reset for sibling expressions
    parser->expr_depth--;                           // leave Pratt level
    return left;
}

// checks if a token type can start an expression
bool is_valid_expr_start(SinterTokenType type) {
    return type == TOKEN_IDENTIFIER ||
           type == TOKEN_NUMBER ||
           type == TOKEN_STRING ||
           type == TOKEN_NONE ||
           type == TOKEN_TRUE ||
           type == TOKEN_FALSE ||
           type == TOKEN_LPAREN ||
           type == TOKEN_LBRACKET ||
           type == TOKEN_MINUS ||
           type == TOKEN_AWAIT;
}

// parses an expression using Pratt parser
ASTNode* parse_expression(Parser* parser) {
    skip_newlines(parser);                         // skip whitespace
    if (check(parser, TOKEN_EOF)) {
        return NULL;                                // no expression
    }
    ASTNode* expr = parse_precedence(parser, PREC_NONE);  // parse with lowest precedence
    if (expr && parser->semantic_checks) {
        infer_expression_type(parser, expr);       // type-check expression
    }
    return expr;
}

// parses a variable declaration or assignment
ASTNode* parse_var_decl_or_assign(Parser* parser) {
    Token* idents[32];                             // identifiers for multi-assignment
    int ident_count = 0;
    
    idents[ident_count++] = current_token(parser);  // first identifier
    advance(parser);
    
    bool had_comma = false;
    while (match(parser, TOKEN_COMMA)) {           // check for comma
        had_comma = true;
        if (check(parser, TOKEN_IDENTIFIER)) {
            idents[ident_count++] = current_token(parser);
            advance(parser);
        } else {
            break;
        }
    }
    
    if (ident_count > 1) {
        for (int i = 0; i < ident_count; i++) {    // declare all variables
            if (!parser_is_declared(parser, idents[i]->value)) {
                parser_declare_symbol(parser, idents[i]->value, PARSER_SYM_VARIABLE,
                                    TYPE_ANY, 0, idents[i]->line, idents[i]->column);
            }
        }
        parser_error_at(parser, idents[1]->line, idents[1]->column,
                      (int)utf8_char_len(idents[1]->value),
                      "Multiple assignment is restricted");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) advance(parser);
        return NULL;
    }
    
    if (had_comma) {
        if (!parser_is_declared(parser, idents[0]->value)) {
            parser_declare_symbol(parser, idents[0]->value, PARSER_SYM_VARIABLE,
                                TYPE_ANY, 0, idents[0]->line, idents[0]->column);
        }
        parser_error_at(parser, idents[0]->line, 
                      idents[0]->column + (int)utf8_char_len(idents[0]->value), 1,
                       "Extra comma at the end of assignment");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) advance(parser);
        return NULL;
    }
    
    Token* name = idents[0];
    consume(parser, TOKEN_EQUAL, "Expected '=' in assignment");  // '='
    
    if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF)) {
        parser_error_at(parser, name->line, name->column + (int)utf8_char_len(name->value) + 1, 1,
                       "Expected expression after '='");  // error
        return ast_create_var_assign(name->value, NULL, !parser_is_declared(parser, name->value), NULL,
                                    name->line, name->column);
    }
    
    ASTNode* value = parse_expression(parser);
    bool is_declaration = !parser_is_declared(parser, name->value);
    
    if (!is_declaration) {
        int idx = symbol_index_recursive(parser, name->value);
        if (idx >= 0 && parser->symbols.is_constant[idx]) {
            parser_error_at(parser, name->line, name->column, 
                          (int)utf8_char_len(name->value),
                          "Cannot reassign constant '%s'", name->value);  // error
        }
    }
    
    if (match(parser, TOKEN_COMMA)) {              // trailing comma
        if (check(parser, TOKEN_NEWLINE)) {
            if (is_declaration) {
                parser_declare_symbol(parser, name->value, PARSER_SYM_VARIABLE,
                                    TYPE_ANY, 0, name->line, name->column);
            }
            Token* comma = &parser->tokens[parser->current - 1];
            parser_error_at(parser, comma->line, comma->column, 1,
                           "Extra comma at the end of the statement");  // error
            return ast_create_var_assign(name->value, value, false, NULL, name->line, name->column);
        }
        
        if (is_declaration) {
            parser_declare_symbol(parser, name->value, PARSER_SYM_VARIABLE,
                                TYPE_ANY, 0, name->line, name->column);
            is_declaration = false;
        }
        ASTNode* second = parse_expression(parser);
        int len = second ? get_node_len(second) : 1;
        parser_error_at(parser, second->line, second->column, len,
                       "Multiple return values are restricted");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) advance(parser);
        return ast_create_var_assign(name->value, value, false, NULL, name->line, name->column);
    }
    
    if (!parser->semantic_checks) {
        return ast_create_var_assign(name->value, value, is_declaration, NULL,
                                    name->line, name->column);
    }

    if (is_declaration) {
        if (value) {
            ValueType value_type = infer_expression_type(parser, value);
            if (value_type != TYPE_ERROR) {
                parser_declare_symbol(parser, name->value, PARSER_SYM_VARIABLE,
                                    value_type, 0, name->line, name->column);  // declare with inferred type
                int idx = symbol_index_recursive(parser, name->value);
                if (idx >= 0 && value->type == AST_LITERAL_NUMBER) {
                    parser_symbol_set_const(parser, idx, true, value->literal_number.number_value);
                }
            }
        }
    } else {
        int idx = symbol_index_recursive(parser, name->value);
        if (parser->symbols.kinds[idx] != PARSER_SYM_VARIABLE &&
            parser->symbols.kinds[idx] != PARSER_SYM_PARAMETER) {
            parser_error_at(parser, name->line, name->column, (int)utf8_char_len(name->value),
                "Cannot assign to '%s' (not a variable)", name->value);  // error
        } else if (value) {
            ValueType new_type = infer_expression_type(parser, value);
            parser->symbols.types[idx] = (new_type != TYPE_ERROR && new_type != TYPE_UNKNOWN) 
                                        ? new_type : parser->symbols.types[idx];  // update type
            parser_symbol_clear_const(parser, idx);
            if (value->type == AST_LITERAL_NUMBER) {
                parser_symbol_set_const(parser, idx, true, value->literal_number.number_value);
            }
        }
    }

    return ast_create_var_assign(name->value, value, is_declaration, NULL,
                                 name->line, name->column);
}

// parses a function declaration with parameters and body
ASTNode* parse_function(Parser* parser) {
    advance(parser);                               // consume 'function'
    Token* name = consume(parser, TOKEN_IDENTIFIER, "Expected function name");
    if (!name) return NULL;

    consume(parser, TOKEN_LPAREN, "Expected '(' after function name");  // '('
    ASTNodeList* params = ast_list_create();        // parameter list
    if (!check(parser, TOKEN_RPAREN)) {
        while (true) {
            if (check(parser, TOKEN_RPAREN) || check(parser, TOKEN_EOF)) {
                break;                              // end of params
            }
            
            Token* param_name = consume(parser, TOKEN_IDENTIFIER, "Expected parameter name");
            if (!param_name) {
                break;                              // error
            }
            
            ASTNode* param = ast_create_param(param_name->value, param_name->line, param_name->column);
            ast_list_add(params, param);            // add parameter
            
            if (!match(parser, TOKEN_COMMA)) break;  // no more params
        }
    }
    consume(parser, TOKEN_RPAREN, "Expected ')' after parameters");  // ')'

    // reject duplicate function declarations in the same scope
    int existing = symbol_index_in_scope(parser, name->value, parser->symbols.current_scope);
    if (existing >= 0 &&
        parser->symbols.kinds[existing] == PARSER_SYM_FUNCTION &&
        parser->symbols.decl_lines[existing] != name->line) {
        parser_error_at(parser, name->line, name->column,
                       (int)utf8_char_len(name->value),
                       "Duplicate function '%s'", name->value);    // report duplicate
    }

    parser_declare_symbol(parser, name->value, PARSER_SYM_FUNCTION,
                          TYPE_FUNCTION, params->count, name->line, name->column);  // declare function (no-op on duplicate)

    int func_sym_idx = symbol_index_in_scope(parser, name->value, parser->symbols.current_scope);  // resolve just-declared symbol in current scope
    if (func_sym_idx >= 0) parser_symbol_set_async(parser, func_sym_idx, parser->pending_async);  // mark async

    parser->function_depth++;                       // enter function
    parser->top_level_depth--;                      // no longer top-level
    if (parser->pending_async) parser->async_depth++;  // enter async context
    parser->symbols.current_scope++;                // new scope for params

    for (int i = 0; i < params->count; i++) {
        ASTNode* param = params->nodes[i];
        parser_declare_symbol(parser, param->param.name, PARSER_SYM_PARAMETER,
                              TYPE_ANY, 0, param->line, param->column);  // declare parameter
    }

    parser->expecting_indented_block = true;
    ASTNode* body = parse_block(parser, true, "function");  // parse function body

    parser_exit_scope(parser);                     // exit parameter scope
    if (parser->pending_async) parser->async_depth--;  // exit async context
    parser->top_level_depth++;                      // back to top-level
    parser->function_depth--;                       // exit function

    return ast_create_function(name->value, params, body, name->line, name->column);
}
