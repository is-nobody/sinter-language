// source/parser/parser_errors.c
// Implementation of Parser errors for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// helper for counting utf-8 characters in a string
size_t utf8_char_len(const char* s) {
    if (!s) return 0;                              // null string, zero length
    size_t len = 0;                                // character counter
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x80) s += 1;                      // ascii: 1 byte
        else if ((c & 0xE0) == 0xC0) s += 2;       // 2-byte utf-8
        else if ((c & 0xF0) == 0xE0) s += 3;       // 3-byte utf-8
        else if ((c & 0xF8) == 0xF0) s += 4;       // 4-byte utf-8
        else s += 1;                               // invalid, skip one
        len++;
    }
    return len;                                    // return character count
}

// estimates the source length of a node for error reporting (in characters)
int get_node_len(ASTNode* node) {
    if (!node) return 1;                           // null node, default length
    switch (node->type) {
        case AST_LITERAL_STRING:
            if (node->literal_string.string_value) {
                return (int)strlen(node->literal_string.string_value) + 2;  // quotes + content
            }
            return 2;                               // empty string
        case AST_LITERAL_NONE:
            return 4;                               // "none"
        case AST_IDENTIFIER:
            return (int)utf8_char_len(node->identifier.name);  // identifier length
        case AST_LITERAL_BOOL:
            return node->literal_bool.bool_value ? 4 : 5;  // "true" or "false"
        case AST_LITERAL_NUMBER: {
            char buf[64];
            snprintf(buf, sizeof(buf), "%g", node->literal_number.number_value);
            return (int)utf8_char_len(buf);        // formatted number length
        }
        case AST_BINARY: {
            int left_len = get_node_len(node->binary.left);
            int right_len = get_node_len(node->binary.right);
            const char* op_str = binary_op_name(node->binary.op);
            return left_len + (int)utf8_char_len(op_str) + right_len + 2;  // left + op + right + spaces
        }
        case AST_UNARY:
            return get_node_len(node->unary.operand) + 1;  // minus + operand
        case AST_AWAIT:
            return get_node_len(node->await_expr.expression) + 6;  // "await " + operand
        case AST_CALL:
            return get_node_len(node->call.callee);  // function name length
        case AST_INDEX_ACCESS: {
            if (node->access.member->type == AST_IDENTIFIER) {
                return get_node_len(node->access.object) + 1 + get_node_len(node->access.member);  // obj + . + member
            }
            return get_node_len(node->access.object) + get_node_len(node->access.member) + 2;  // obj + [ + member + ]
        }
        case AST_TABLE_LITERAL: {
            int len = 2;                           // '[' and ']'
            for (int i = 0; i < node->table_literal.items->count; i++) {
                if (i > 0) len += 2;               // comma and space
                len += get_node_len(node->table_literal.items->nodes[i]);
            }
            for (int i = 0; i < node->table_literal.key_values->count; i++) {
                if (i > 0 || node->table_literal.items->count > 0) len += 2;  // comma and space
                ASTNode* kv = node->table_literal.key_values->nodes[i];
                len += get_node_len(kv->binary.left) + 3 + get_node_len(kv->binary.right);  // key + " = " + value
            }
            return len;
        }
        case AST_STRING_INTERP: {
            int len = 2;                           // quotes
            for (int i = 0; i < node->string_interp.parts->count; i++) {
                len += get_node_len(node->string_interp.parts->nodes[i]);
            }
            return len;
        }
        default:
            return 1;                              // unknown type, default
    }
}

// reports a parse error at a specific source position with formatting
void parser_error_at(Parser* parser, int line, int column, int len,
                     const char* format, ...) {
    for (int i = 0; i < ERROR_HISTORY_SIZE; i++) {  // check for duplicate errors
        if (parser->last_error_lines[i] == line && 
            parser->last_error_columns[i] == column) {
            return;                                 // already reported this error
        }
    }
    
    parser->last_error_lines[parser->last_error_idx] = line;     // store error line
    parser->last_error_columns[parser->last_error_idx] = column; // store error column
    parser->last_error_idx = (parser->last_error_idx + 1) % ERROR_HISTORY_SIZE;  // advance ring buffer

    char buffer[1024];                             // format buffer
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    parser->error_count++;                         // increment error counter
    print_error_with_context(parser->filename, parser->source,
                             line, column, len, "Parse Error", buffer);  // print with context
}

// reports a parse error at the current token position
void parser_error(Parser* parser, const char* message) {
    Token* token = current_token(parser);          // get current token
    int len = token->value ? (int)utf8_char_len(token->value) : 1;  // token length
    parser_error_at(parser, token->line, token->column, len, "%s", message);  // delegate
}

// returns true if any error was encountered during parsing
bool parser_had_errors(const Parser* parser) {
    return parser->error_count > 0;                // return error flag
}

// returns the length of a source line for error reporting
int get_line_length(const char* source, int line_num) {
    if (!source) return 0;                         // no source
    int current_line = 1;                          // line counter
    int i = 0;                                     // position in source
    while (source[i] != '\0') {
        if (current_line == line_num) {            // found target line
            int start = i;
            while (source[i] != '\0' && source[i] != '\n' && source[i] != '\r') {
                i++;                               // skip to end of line
            }
            return i - start;                      // return line length
        }
        if (source[i] == '\n') {
            current_line++;                        // next line
        }
        i++;
    }
    return 0;                                      // line not found
}
