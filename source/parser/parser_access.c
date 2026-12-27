// source/parser/parser_access.c
// Implementation of Parser access for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// parses index access using brackets
ASTNode* parse_index_access(Parser* parser, ASTNode* object) {
    advance(parser);                               // consume '['
    skip_newlines(parser);
    ASTNode* index = parse_expression(parser);     // parse index expression
    skip_newlines(parser);
    consume(parser, TOKEN_RBRACKET, "Expected ']' after index");  // closing bracket
    return ast_create_index_access(object, index); // create access node
}

// parses dot member access with module validation
ASTNode* parse_member_access(Parser* parser, ASTNode* object) {
    advance(parser);                               // consume '.'
    Token* token = current_token(parser);
    
    // Check if object is a module
    if (object->type == AST_IDENTIFIER) {
        int idx = symbol_index_recursive(parser, object->identifier.name);
        if (!((idx >= 0 && parser->symbols.kinds[idx] == PARSER_SYM_MODULE) ||
              parser_is_known_builtin_module(object->identifier.name))) {
            parser->current--;                      // not a module, backtrack
            return NULL;
        }
    } else if (object->type == AST_INDEX_ACCESS) {
        ASTNode* current = object;
        while (current->type == AST_INDEX_ACCESS) { // traverse to root
            current = current->access.object;
        }
        
        if (current->type == AST_IDENTIFIER) {
            int idx = symbol_index_recursive(parser, current->identifier.name);
            if (!((idx >= 0 && parser->symbols.kinds[idx] == PARSER_SYM_MODULE) ||
                  parser_is_known_builtin_module(current->identifier.name))) {
                parser->current--;                  // not a module, backtrack
                return NULL;
            }
        } else {
            parser->current--;                      // not a module, backtrack
            return NULL;
        }
    } else {
        parser->current--;                          // not a module, backtrack
        return NULL;
    }

    if (token->type == TOKEN_IDENTIFIER || token->type == TOKEN_NUMBER || 
        (token->type >= TOKEN_FUNCTION && token->type <= TOKEN_FALSE)) {
        
        int member_line = token->line;
        int member_col = token->column;
        char* member_name = strdup(token->value);
        
        advance(parser);                           // consume member token
        ASTNode* member_node = ast_create_identifier(member_name, member_line, member_col);
        ASTNode* access_node = ast_create_index_access(object, member_node);
        
        char full_name[512] = "";
        
        ASTNode* temp = access_node;
        char* parts[32];
        int part_count = 0;
        
        while (temp->type == AST_INDEX_ACCESS) {    // collect path parts
            if (part_count >= 31) {                 // too deep: reserve slot for root
                part_count = 0;                     // invalid
                break;                              // exit loop
            }
            if (temp->access.member->type == AST_IDENTIFIER) {
                parts[part_count++] = temp->access.member->identifier.name;
            }
            temp = temp->access.object;
        }
        if (part_count > 0 && temp->type == AST_IDENTIFIER) {
            parts[part_count++] = temp->identifier.name;   // safe: count <= 31
        }
        
        size_t used = 0;                                          // bytes written so far
        for (int i = part_count - 1; i >= 0; i--) {               // build dotted name
            const char* piece = parts[i];                         // next path segment
            size_t piece_len = strlen(piece);                     // its length
            size_t need = piece_len + (used > 0 ? 1 : 0);         // + dot if not first
            if (used + need + 1 >= sizeof(full_name)) break;      // no room: truncate safely
            if (used > 0) full_name[used++] = '.';                // add dot separator
            memcpy(full_name + used, piece, piece_len);           // append segment
            used += piece_len;                                    // advance write cursor
            full_name[used] = '\0';                               // null terminate
        }
        
        const BuiltinSig* builtin = lookup_builtin(full_name);
        int sym_idx = symbol_index_recursive(parser, full_name);
        
        bool is_function = (builtin != NULL) || 
                          (sym_idx >= 0 && parser->symbols.kinds[sym_idx] == PARSER_SYM_FUNCTION);
        bool is_variable = (sym_idx >= 0 && 
                           (parser->symbols.kinds[sym_idx] == PARSER_SYM_VARIABLE ||
                            parser->symbols.kinds[sym_idx] == PARSER_SYM_PARAMETER));
        
        if (is_function) {
            if (check(parser, TOKEN_LPAREN)) {
                free(member_name);
                return parse_call(parser, access_node);  // function call
            } else if (builtin != NULL && check(parser, TOKEN_LBRACKET)) {
                // allow `builtin[index]` as sugar for `builtin()[index]`
                free(member_name);
                return ast_create_call(access_node, NULL);
            } else {
                parser_error_at(parser, member_line, member_col, 
                              (int)utf8_char_len(member_name),
                              "Function '%s' must be called with parentheses '()'",
                              full_name);          // error
                free(member_name);
                return access_node;
            }
        } else if (is_variable) {
            if (check(parser, TOKEN_LPAREN)) {
                parser_error_at(parser, member_line, member_col, 
                              (int)utf8_char_len(member_name),
                              "Variable '%s' cannot be called with parentheses",
                              full_name);          // error
                free(member_name);
                return access_node;
            }
            free(member_name);
            return access_node;                      // variable access
        } else {
            if (check(parser, TOKEN_LPAREN)) {
                free(member_name);
                return parse_call(parser, access_node);  // unknown call
            }
            free(member_name);
            return access_node;                      // unknown access
        }
    }
    
    Token* dot_token = &parser->tokens[parser->current - 1];
    parser_error_at(parser, dot_token->line, dot_token->column, 1,
                    "Expected member name after '.'");  // error
    return object;
}

// parses a function call
ASTNode* parse_call(Parser* parser, ASTNode* callee) {
    advance(parser);                               // consume '('
    ASTNodeList* arguments = ast_list_create();     // argument list
    
    skip_newlines(parser);
    if (!check(parser, TOKEN_RPAREN)) {
        while (true) {
            skip_newlines(parser);
            ast_list_add(arguments, parse_expression(parser));  // parse argument
            
            skip_newlines(parser);
            if (!match(parser, TOKEN_COMMA)) break;  // no more args
            
            skip_newlines(parser);
            if (check(parser, TOKEN_RPAREN)) {       // check for trailing comma
                Token* comma_token = &parser->tokens[parser->current - 1];  // the comma we just consumed
                parser_error_at(parser, comma_token->line, comma_token->column, 1,
                               "Extra comma at the end of the arguments");
                break;
            }
        }
    }
    skip_newlines(parser);
    consume(parser, TOKEN_RPAREN, "Expected ')' after arguments");  // closing paren
    return ast_create_call(callee, arguments);      // create call node
}
