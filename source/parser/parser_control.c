// source/parser/parser_control.c
// Implementation of Parser control flow for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// parses an if statement with else if and else clauses
ASTNode* parse_if_statement(Parser* parser) {
    Token* kw_token = advance(parser);              // consume if
    
    if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF) || 
        check(parser, TOKEN_INDENT)) {
        parser_error_at(parser, kw_token->line, kw_token->column + 2,
                      1, "Expected condition after 'if'");  // error
        
        skip_newlines(parser);
        if (match(parser, TOKEN_INDENT)) {         // skip indented block if any
            int depth = 1;
            while (depth > 0 && !check(parser, TOKEN_EOF)) {
                if (check(parser, TOKEN_INDENT)) depth++;
                if (check(parser, TOKEN_DEDENT)) depth--;
                advance(parser);
            }
        }
        return NULL;
    }
    
    ASTNode* condition = parse_expression(parser); // parse condition
    if (!condition) {
        int remaining_len = get_line_length(parser->source, kw_token->line) - (kw_token->column - 1);
        if (remaining_len < 1) remaining_len = 1;
        parser_error_at(parser, kw_token->line, kw_token->column + 2,
                     remaining_len, "Expected condition after 'if'");  // error
        return NULL;
    }

    parser_check_condition(parser, condition, "If");  // validate condition

    parser->expecting_indented_block = true;
    parser->symbols.current_scope++;                // new scope for then branch
    ASTNode* then_branch = parse_block(parser, true, "if");  // parse then branch
    parser_exit_scope(parser);                      // exit then branch scope
    
    ASTNode* elif_chain = NULL;                    // chain of else if clauses
    ASTNode* else_branch = NULL;                   // else clause
    
    skip_newlines(parser);
    
    ASTNode* elif_tail = NULL;
    
    while (match(parser, TOKEN_ELSE)) {            // check for else
        Token* else_kw_token = &parser->tokens[parser->current - 1];  // the 'else' token
        if (++parser->chain_depth > MAX_CHAIN_DEPTH) {   // DoS guard: if/else if/else if/...
            parser_error_at(parser, else_kw_token->line, else_kw_token->column, 4,
                            "Else-if chain too long (max %d)", MAX_CHAIN_DEPTH);
            parser->chain_depth = 0;
            break;
        }
        if (match(parser, TOKEN_IF)) {             // this is else if on same line
            Token* else_if_token = &parser->tokens[parser->current - 1];  // the if token
            
            if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF) || 
                check(parser, TOKEN_INDENT)) {
                parser_error_at(parser, else_if_token->line, else_if_token->column + 2,
                              1, "Expected condition after 'if'");  // error
                
                skip_newlines(parser);
                if (match(parser, TOKEN_INDENT)) {  // skip indented block if any
                    int depth = 1;
                    while (depth > 0 && !check(parser, TOKEN_EOF)) {
                        if (check(parser, TOKEN_INDENT)) depth++;
                        if (check(parser, TOKEN_DEDENT)) depth--;
                        advance(parser);
                    }
                }
                break;
            }
            
            ASTNode* elif_condition = parse_expression(parser);  // parse else if condition
            if (!elif_condition) {
                int remaining_len = get_line_length(parser->source, else_if_token->line) - (else_if_token->column - 1);
                if (remaining_len < 1) remaining_len = 1;
                parser_error_at(parser, else_if_token->line, else_if_token->column + 2,
                             remaining_len, "Expected condition after 'if'");  // error
                break;
            }
            
            parser_check_condition(parser, elif_condition, "If");  // validate condition
            
            parser->expecting_indented_block = true;
            parser->symbols.current_scope++;        // new scope for else if branch
            ASTNode* elif_then = parse_block(parser, true, "if");  // parse else if then branch
            parser_exit_scope(parser);              // exit else if branch scope
            
            ASTNode* elif_node = ast_create_if(elif_condition, elif_then, NULL, NULL);  // use ast_create_if instead of manual malloc
            
            if (!elif_chain) {                     // first else if
                elif_chain = elif_node;
                elif_tail = elif_node;
            } else {                               // append to chain
                elif_tail->if_stmt.elif_chain = elif_node;
                elif_tail = elif_node;
            }
            
            skip_newlines(parser);
        } else {
            skip_newlines(parser);                 // allow newline before indented block
            parser->expecting_indented_block = true;
            parser->symbols.current_scope++;        // new scope for else branch
            else_branch = parse_block(parser, true, "else");  // parse else block
            parser_exit_scope(parser);              // exit else branch scope
            if (elif_tail) {
                elif_tail->if_stmt.else_branch = else_branch;  // only on last elif
            }
            break;                                 // else must be last
        }
    }
    
    parser->chain_depth = 0;                       // reset for sibling statements

    if (elif_chain) {
        return ast_create_if(condition, then_branch, elif_chain, NULL);  // else branch on last elif
    } else {
        return ast_create_if(condition, then_branch, NULL, else_branch);  // else branch directly on if
    }
}

// parses a for loop with range, table, or condition-based iteration
ASTNode* parse_for_statement(Parser* parser) {
    Token* for_kw = advance(parser);               // consume 'for'
    skip_newlines(parser);

    ASTNode* condition = NULL;
    char* var_name = NULL;
    ASTNode* start = NULL, *end = NULL, *step = NULL;
    int var_line = for_kw->line;
    int var_col = for_kw->column;
    bool is_table_iter = false;
    ASTNode* var_expr = NULL;

    if (!check(parser, TOKEN_IDENTIFIER) && !check(parser, TOKEN_LBRACKET)) {        // not an identifier or bracket
        Token* bad_token = current_token(parser);
        int len = bad_token->value ? (int)utf8_char_len(bad_token->value) : 1;
        if (bad_token->type == TOKEN_STRING) {
            len += 2;
        }
        const char* got = NULL;
        switch (bad_token->type) {
            case TOKEN_NUMBER: got = "number"; break;
            case TOKEN_STRING: got = "string"; break;
            case TOKEN_TRUE:
            case TOKEN_FALSE: got = "boolean"; break;
            default: got = token_type_name(bad_token->type); break;
        }
        parser_error_at(parser, bad_token->line, bad_token->column, len,
                        "Expected variable name or condition, got %s", got);  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);
        }
        return NULL;
    }

    bool is_range_loop = false;
    bool is_table_loop = false;
    char* key_name = NULL;                          // optional "for k, v in table" key variable
    int key_line = var_line, key_col = var_col;    // key variable source position
    if (check_next(parser, TOKEN_COMMA)) {          // "for k, v in table" key-value form
        if (peek(parser, 2)->type != TOKEN_IDENTIFIER ||
            peek(parser, 3)->type != TOKEN_IN) {   // shape must be ident , ident in
            Token* bad = peek(parser, 1);
            parser_error_at(parser, bad->line, bad->column, bad->value ? (int)utf8_char_len(bad->value) : 1,
                            "Expected 'variable, in' after 'for' key variable");
            while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
                advance(parser);
            }
            return NULL;
        }
        is_table_loop = true;
        Token* key_tok = advance(parser);            // consume key variable name
        key_line = key_tok->line;
        key_col = key_tok->column;
        key_name = strdup(key_tok->value);
        advance(parser);                            // consume ','
        Token* id_tok = advance(parser);            // consume value variable name
        var_line = id_tok->line;
        var_col = id_tok->column;
        var_name = strdup(id_tok->value);
        advance(parser);                            // consume 'in'
    } else if (check_next(parser, TOKEN_EQUAL)) {
        is_range_loop = true;
        Token* id_tok = advance(parser);            // consume variable name
        var_line = id_tok->line;
        var_col = id_tok->column;
        var_name = strdup(id_tok->value);
        advance(parser);                            // consume '='
    } else if (check_next(parser, TOKEN_IN)) {
        is_table_loop = true;
        Token* id_tok = advance(parser);            // consume variable name
        var_line = id_tok->line;
        var_col = id_tok->column;
        var_name = strdup(id_tok->value);
        advance(parser);                            // consume 'in'
    } else if (check_next(parser, TOKEN_LBRACKET)) {
        int saved_pos = parser->current;
        ASTNode* target = parse_prefix(parser);
        while (check(parser, TOKEN_LBRACKET)) {
            target = parse_index_access(parser, target);
        }
        if (check(parser, TOKEN_EQUAL)) {
            is_range_loop = true;
            var_expr = target;
            var_line = target->line;
            var_col = target->column;
            advance(parser); // consume '='
        } else if (check(parser, TOKEN_IN)) {
            is_table_loop = true;
            var_expr = target;
            var_line = target->line;
            var_col = target->column;
            advance(parser); // consume 'in'
        } else {
            parser->current = saved_pos;
            if (target) ast_free_node(target);
        }
    }
    if (is_range_loop || is_table_loop) {
        if (is_table_loop) {
            start = parse_expression(parser);       // parse table expression
            is_table_iter = true;                   // table iteration
            if (start && parser->semantic_checks) {
                ValueType start_type = infer_expression_type(parser, start);
                if (start_type != TYPE_TABLE && start_type != TYPE_ANY && start_type != TYPE_UNKNOWN) {
                    parser_error_at(parser, start->line, start->column, get_node_len(start),
                                "For loop table must be a table, got %s", type_name(start_type));  // error
                }
            }
        } else {
            start = parse_expression(parser);       // parse start value
            if (start) {
                parser_check_number_expr(parser, start, "For loop start");  // validate number
            }
            if (check(parser, TOKEN_COMMA)) {
                Token* comma_token = advance(parser);    // consume comma
                if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF) || 
                    check(parser, TOKEN_INDENT)) {
                    parser_error_at(parser, comma_token->line, comma_token->column + 2, 1,
                                "Expected end value after ','");  // error
                    if (var_name) free(var_name);
                    if (var_expr) ast_free_node(var_expr);
                    var_name = NULL;
                    var_expr = NULL;
                } else {
                    end = parse_expression(parser);     // parse end value
                    if (end) {
                        parser_check_number_expr(parser, end, "For loop end");  // validate number
                    }
                    if ((var_name || var_expr) && match(parser, TOKEN_COMMA)) {  // optional step
                        Token* comma2_token = &parser->tokens[parser->current - 1];
                        if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF) || 
                            check(parser, TOKEN_INDENT)) {
                            parser_error_at(parser, comma2_token->line, comma2_token->column + 2, 1,
                                        "Expected step value after ','");  // error
                        } else {
                            step = parse_expression(parser);  // parse step
                            if (step) {
                                parser_check_number_expr(parser, step, "For loop step");  // validate number
                                double step_val;
                                if (step && evaluate_numeric_constant(parser, step, &step_val) && step_val == 0.0) {
                                    parser_error_at(parser, step->line, step->column, 0, "For loop step cannot be zero");  // error
                                }
                            }
                        }
                    }
                }
            } else {
                parser_error_at(parser, start->line, start->column + get_node_len(start), 1,
                                "Expected comma after start value");  // error
                if (var_name) free(var_name);
                if (var_expr) ast_free_node(var_expr);
                var_name = NULL;
                var_expr = NULL;
            }
        }
    } else {
        condition = parse_expression(parser);       // parse condition
        if (condition) {
            parser_check_condition(parser, condition, "For");  // validate condition
        }
    }

    parser->loop_depth++;                           // enter loop

    parser->symbols.current_scope++;                // new scope for loop variable
    if (var_name) {
        ValueType vtype = is_table_iter ? TYPE_ANY : TYPE_NUMBER;
        parser_declare_symbol(parser, var_name, PARSER_SYM_VARIABLE, vtype, 0, var_line, var_col);  // declare variable
    }
    if (key_name) {                                // "for k, v in table": key declared alongside value
        parser_declare_symbol(parser, key_name, PARSER_SYM_VARIABLE, TYPE_ANY, 0, key_line, key_col);  // declare key
    }
    parser->expecting_indented_block = true;
    ASTNode* body = parse_block(parser, true, "for");  // parse loop body
    parser_exit_scope(parser);                     // exit loop scope
    parser->loop_depth--;                           // exit loop

    ASTNode* result = ast_create_for(var_name, key_name, var_expr, condition, start, end, step, body, for_kw->line, for_kw->column);
    if (var_name) free(var_name);                   // free variable name
    if (key_name) free(key_name);                   // free key variable name
    return result;
}

// parses a return statement
ASTNode* parse_return_statement(Parser* parser) {
    Token* return_kw = advance(parser);            // consume 'return'

    if (parser->semantic_checks && parser->function_depth == 0) {
        parser_error_at(parser, return_kw->line, return_kw->column, 6,
            "'return' outside of function");        // error
    }

    if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF) || 
        check(parser, TOKEN_DEDENT)) {
        parser_error_at(parser, return_kw->line, return_kw->column + 7, 1,
                       "Expected return value");    // error
        return ast_create_return(NULL, return_kw->line, return_kw->column);
    }

    if (!is_valid_expr_start(current_token(parser)->type)) {
        Token* token = current_token(parser);
        int len = token->value ? (int)utf8_char_len(token->value) : 1;
        parser_error_at(parser, token->line, token->column, len,
                       "Unexpected token after return");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);
        }
        return ast_create_return(NULL, return_kw->line, return_kw->column);
    }

    ASTNode* value = parse_expression(parser);     // parse return value

    if (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF) && 
        !check(parser, TOKEN_DEDENT)) {
        
        Token* extra = current_token(parser);
        int len = extra->value ? (int)utf8_char_len(extra->value) : 1;
        
        if (extra->type == TOKEN_COMMA && is_valid_expr_start(peek(parser, 1)->type)) {
            parser_error_at(parser, extra->line, extra->column, len,
                           "Multiple return values are restricted");  // error
        } else {
            parser_error_at(parser, extra->line, extra->column, len,
                           "Unexpected token after return");  // error
        }
        
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);
        }
    }
    
    return ast_create_return(value, return_kw->line, return_kw->column);
}

// parses a break statement
ASTNode* parse_break_statement(Parser* parser) {
    Token* break_kw = advance(parser);             // consume 'break'
    if (parser->semantic_checks && parser->loop_depth == 0) {
        parser_error_at(parser, break_kw->line, break_kw->column, 5,
            "'break' outside of loop");            // error
    }
    return ast_create_node(AST_BREAK_STMT, break_kw->line, break_kw->column);
}

// parses a continue statement
ASTNode* parse_continue_statement(Parser* parser) {
    Token* cont_kw = advance(parser);              // consume 'continue'
    if (parser->semantic_checks && parser->loop_depth == 0) {
        parser_error_at(parser, cont_kw->line, cont_kw->column, 8,
            "'continue' outside of loop");         // error
    }
    return ast_create_node(AST_CONTINUE_STMT, cont_kw->line, cont_kw->column);
}
