// source/parser/parser_decl.c
// Implementation of Parser declarations for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

ASTNode* parse_constant_declaration(Parser* parser) {
    Token* const_kw = advance(parser);             // consume 'constant'
    
    if (!check(parser, TOKEN_IDENTIFIER)) {
        parser_error_at(parser, const_kw->line, const_kw->column + 9, 1,
                       "Expected variable name after 'constant'");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);                        // skip to line end
        }
        return NULL;
    }
    
    Token* name = advance(parser);                 // consume name
    
    if (!match(parser, TOKEN_EQUAL)) {
        parser_error_at(parser, name->line, name->column, 
                       (int)utf8_char_len(name->value),
                       "Constant must be initialized with '='");  // error
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);                        // skip to line end
        }
        return NULL;
    }
    
    if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF)) {
        parser_error_at(parser, name->line, 
                       name->column + (int)utf8_char_len(name->value) + 1, 
                       1,
                       "Expected expression after '='");  // error
        
        parser_declare_symbol(parser, name->value, PARSER_SYM_CONSTANT,
                            TYPE_ANY, 0, name->line, name->column);  // declare anyway
        
        return NULL;
    }
    
    if (!is_valid_expr_start(current_token(parser)->type)) {
        Token* bad_token = current_token(parser);
        
        if (bad_token->type == TOKEN_CONSTANT) {
            parser_error_at(parser, bad_token->line, 
                        bad_token->column + (int)utf8_char_len(bad_token->value) + 1, 
                        1,
                        "Expected variable name after 'constant'");  // error
        }
        
        parser_declare_symbol(parser, name->value, PARSER_SYM_CONSTANT,
                            TYPE_ANY, 0, name->line, name->column);  // declare anyway
        
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) {
            advance(parser);                        // skip to line end
        }
        return NULL;
    }
    
    ASTNode* value = parse_expression(parser);     // parse constant value
    if (!value) {
        parser_declare_symbol(parser, name->value, PARSER_SYM_CONSTANT,
                            TYPE_ANY, 0, name->line, name->column);  // declare anyway
        return NULL;
    }
    
    ValueType value_type = parser->semantic_checks ? infer_expression_type(parser, value) : TYPE_ANY;
    if (value_type == TYPE_ERROR) value_type = TYPE_ANY;
    
    parser_declare_symbol(parser, name->value, PARSER_SYM_CONSTANT,
                         value_type, 0, name->line, name->column);  // declare constant
    
    if (value->type == AST_LITERAL_NUMBER) {       // store known constant value
        int idx = symbol_index_in_scope(parser, name->value, parser->symbols.current_scope);
        if (idx >= 0) {
            parser_symbol_set_const(parser, idx, true, value->literal_number.number_value);
        }
    }
    
    return ast_create_var_assign(name->value, value, true, NULL, 
                                name->line, name->column);
}
