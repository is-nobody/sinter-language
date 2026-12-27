// source/parser/parser_infer.c
// Implementation of Parser type inference for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// infers the type of a binary operation with type checking
ValueType infer_binary_type(Parser* parser, ASTNode* node) {
    ValueType left_type = infer_expression_type(parser, node->binary.left);
    ValueType right_type = infer_expression_type(parser, node->binary.right);

    if (left_type == TYPE_ERROR || right_type == TYPE_ERROR) {
        return TYPE_ANY;                           // error already reported
    }

    if (node->binary.op == TOKEN_PLUS) {
        if (left_type == TYPE_STRING || right_type == TYPE_STRING) {
            parser_error_at(parser, node->line, node->column, get_node_len(node),
                "Arithmetic '+' requires numbers. For strings, use interpolation.");
            return TYPE_ERROR;                     // string addition not allowed
        }
    }

    if (left_type == TYPE_ANY || right_type == TYPE_ANY) {
        switch (node->binary.op) {
            case TOKEN_PLUS:
            case TOKEN_MINUS:
            case TOKEN_STAR:
            case TOKEN_SLASH:
            case TOKEN_PERCENT:
                return TYPE_NUMBER;                // arithmetic with any -> number
            case TOKEN_EQUAL_EQUAL:
            case TOKEN_NOT_EQUAL:
            case TOKEN_LESS:
            case TOKEN_GREATER:
            case TOKEN_LESS_EQUAL:
            case TOKEN_GREATER_EQUAL:
                return TYPE_BOOLEAN;               // comparison -> boolean
            case TOKEN_AND:
            case TOKEN_OR:
                return TYPE_BOOLEAN;               // logical ops -> boolean
            default:
                return TYPE_ANY;                   // unknown -> any
        }
    }

    if (left_type == TYPE_UNKNOWN || right_type == TYPE_UNKNOWN) return TYPE_UNKNOWN;  // unknown

    switch (node->binary.op) {
        case TOKEN_PLUS:
            if (left_type == TYPE_STRING || right_type == TYPE_STRING) {
                parser_error_at(parser, node->line, node->column, get_node_len(node),
                    "Arithmetic '+' requires numbers. For strings, use interpolation.");
                return TYPE_ERROR;                 // string addition not allowed
            }
            if (!is_numeric_type(left_type) || !is_numeric_type(right_type)) {
                parser_error_at(parser, node->line, node->column, get_node_len(node),
                    "Arithmetic operator '+' requires number operands, got %s and %s",
                    type_name(left_type), type_name(right_type));
                return TYPE_ERROR;                 // non-number operands
            }
            return TYPE_NUMBER;                    // number + number
        case TOKEN_MINUS: case TOKEN_STAR: case TOKEN_SLASH: case TOKEN_PERCENT:
            if (!is_numeric_type(left_type) || !is_numeric_type(right_type)) {
                parser_error_at(parser, node->line, node->column, get_node_len(node),
                    "Arithmetic operator '%s' requires number operands, got %s and %s",
                    binary_op_name(node->binary.op), type_name(left_type), type_name(right_type));
                return TYPE_ERROR;                 // non-number operands
            }
            return TYPE_NUMBER;                    // arithmetic result

        case TOKEN_EQUAL_EQUAL: case TOKEN_NOT_EQUAL:
            if (left_type == TYPE_NONE || right_type == TYPE_NONE) {
                return TYPE_BOOLEAN;               // none comparison always works
            }
            if (left_type == TYPE_TABLE && right_type == TYPE_TABLE) {
                return TYPE_BOOLEAN;               // table comparison allowed
            }
            if (!is_comparable_type(left_type) || !is_comparable_type(right_type)) {
                parser_error_at(parser, node->binary.left->line, node->binary.left->column, get_node_len(node->binary.left),
                                "Cannot compare types %s and %s", type_name(left_type), type_name(right_type));
                return TYPE_ERROR;                 // non-comparable types
            }
            if (left_type != right_type) {
                parser_error_at(parser, node->binary.left->line, node->binary.left->column, get_node_len(node->binary.left),
                                "Cannot compare %s with %s", type_name(left_type), type_name(right_type));
                return TYPE_ERROR;                 // type mismatch
            }
            return TYPE_BOOLEAN;                   // comparison result

        case TOKEN_LESS: case TOKEN_GREATER: case TOKEN_LESS_EQUAL: case TOKEN_GREATER_EQUAL:
            if (!is_numeric_type(left_type) || !is_numeric_type(right_type)) {
                parser_error_at(parser, node->line, node->column, get_node_len(node),
                    "Comparison operator '%s' requires number operands, got %s and %s",
                    binary_op_name(node->binary.op), type_name(left_type), type_name(right_type));
                return TYPE_ERROR;                 // non-number operands
            }
            return TYPE_BOOLEAN;                   // comparison result
        case TOKEN_AND: case TOKEN_OR:
            if (left_type != TYPE_BOOLEAN && left_type != TYPE_ANY && left_type != TYPE_UNKNOWN) {
                parser_error_at(parser, node->binary.left->line, node->binary.left->column, 
                            get_node_len(node->binary.left),
                            "Logical operator '%s' requires boolean operands, got %s",
                            binary_op_name(node->binary.op), type_name(left_type));
                return TYPE_ERROR;                 // non-boolean operand
            }
            if (right_type != TYPE_BOOLEAN && right_type != TYPE_ANY && right_type != TYPE_UNKNOWN) {
                parser_error_at(parser, node->binary.right->line, node->binary.right->column,
                            get_node_len(node->binary.right),
                            "Logical operator '%s' requires boolean operands, got %s",
                            binary_op_name(node->binary.op), type_name(right_type));
                return TYPE_ERROR;                 // non-boolean operand
            }
            return TYPE_BOOLEAN;                   // logical operation result
        default:
            return TYPE_ERROR;                     // unknown operator
    }
}

// infers the type of a unary operation with type checking
static ValueType infer_unary_type(Parser* parser, ASTNode* node) {
    ValueType operand_type = infer_expression_type(parser, node->unary.operand);
    if (operand_type == TYPE_ANY) {
        if (node->unary.op == TOKEN_MINUS) return TYPE_NUMBER;  // minus any -> number
    }
    if (operand_type == TYPE_UNKNOWN) return TYPE_UNKNOWN;  // unknown

    switch (node->unary.op) {
        case TOKEN_MINUS:
            if (!is_numeric_type(operand_type)) {
                parser_error_at(parser, node->unary.operand->line, node->unary.operand->column, get_node_len(node->unary.operand),
                                "Unary minus requires number operand, got %s", type_name(operand_type));
                return TYPE_ERROR;                 // non-number operand
            }
            return TYPE_NUMBER;                    // -number -> number
        default:
            return TYPE_ERROR;                     // unknown operator
    }
}

// resolves the name of a callable expression
const char* resolve_call_name(ASTNode* callee, char* buffer, size_t buflen) {
    if (callee->type == AST_IDENTIFIER) {
        return callee->identifier.name;            // simple identifier
    }
    if (callee->type == AST_INDEX_ACCESS) {
        ASTNode* parts[32];
        int count = 0;
        ASTNode* current = callee;
        
        while (current->type == AST_INDEX_ACCESS) {
            if (count >= 31) return NULL;                        // too deep: reserve slot for root
            if (current->access.member->type == AST_IDENTIFIER) {
                parts[count++] = current->access.member;
            } else {
                return NULL;
            }
            current = current->access.object;
        }
        
        if (current->type == AST_IDENTIFIER) {
            parts[count++] = current;                            // safe: count <= 31 after loop
        } else {
            return NULL;
        }
        
        buffer[0] = '\0';                          // clear buffer
        for (int i = count - 1; i >= 0; i--) {     // build dotted name
            if (strlen(buffer) > 0) {
                strncat(buffer, ".", buflen - strlen(buffer) - 1);
            }
            strncat(buffer, parts[i]->identifier.name, buflen - strlen(buffer) - 1);
        }
        
        return buffer;                             // return dotted name
    }
    return NULL;                                   // not callable
}

static bool check_builtin_module_imported(Parser* parser, ASTNode* callee, const char* module_name) {
    if (parser_is_known_builtin_module(module_name) && symbol_index_recursive(parser, module_name) < 0) {
        int mod_line = callee->line;
        int mod_column = callee->column;
        int mod_len = (int)utf8_char_len(module_name);
        
        if (callee->type == AST_INDEX_ACCESS) {    // find root module
            ASTNode* current = callee;
            while (current->type == AST_INDEX_ACCESS) {
                current = current->access.object;
            }
            if (current->type == AST_IDENTIFIER) {
                mod_line = current->line;
                mod_column = current->column;
                mod_len = (int)utf8_char_len(current->identifier.name);
            }
        }
        
        parser_error_at(parser, mod_line, mod_column, mod_len,
            "Built-in module '%s' must be imported with 'import %s'", module_name, module_name);  // error
        return true;                               // module not imported
    }
    return false;                                  // module imported or not builtin
}

// infers the return type of a function call with signature validation
static ValueType infer_call_type(Parser* parser, ASTNode* node) {
    ValueType callee_type = infer_expression_type(parser, node->call.callee);
    
    if (callee_type == TYPE_ERROR) {
        return TYPE_ANY;                           // error already reported
    }

    char full_name[256] = "";                      // buffer for full name
    const char* func_name = resolve_call_name(node->call.callee, full_name, sizeof(full_name));  // resolve name

    if (func_name && (strcmp(func_name, "number") == 0 || 
                      strcmp(func_name, "string") == 0 || 
                      strcmp(func_name, "type") == 0)) {  // type conversion builtins
        if (strcmp(func_name, "number") == 0) return TYPE_NUMBER;  // number() -> number
        if (strcmp(func_name, "string") == 0) return TYPE_STRING;  // string() -> string
        if (strcmp(func_name, "type") == 0) return TYPE_STRING;    // type() -> string
    }

    if (callee_type != TYPE_FUNCTION && callee_type != TYPE_ANY && 
        callee_type != TYPE_UNKNOWN) {
        int err_len = get_node_len(node->call.callee);
        parser_error_at(parser, node->call.callee->line, node->call.callee->column,
            err_len > 0 ? err_len : 1,
            "Cannot call non-function (type: %s)", type_name(callee_type));  // error
        return TYPE_ANY;
    }

    if (func_name) {
        char root[64];
        const char* dot = strchr(func_name, '.');
        if (dot) {
            size_t root_len = dot - func_name;
            if (root_len < sizeof(root)) {
                strncpy(root, func_name, root_len);
                root[root_len] = '\0';
                
                if (check_builtin_module_imported(parser, node->call.callee, root)) {  // check import
                    return TYPE_ANY;
                }
            }
        }
        
        const BuiltinSig* builtin = lookup_builtin(func_name);  // lookup builtin
        if (builtin) {
            int actual = node->call.arguments->count;
            if (actual < builtin->min_args || actual > builtin->max_args) {  // validate arg count
                int err_len = get_node_len(node->call.callee);
                parser_error_at(parser, node->call.callee->line, node->call.callee->column, err_len > 0 ? err_len : 1,
                    "Function '%s' expected %d to %d arguments, got %d",
                    func_name, builtin->min_args, builtin->max_args, actual);
            }
            if (actual >= 1 && builtin->arg_type != TYPE_ANY) {  // validate arg type
                ASTNode* arg = node->call.arguments->nodes[0];
                ValueType arg_t = infer_expression_type(parser, arg);
                if (arg_t != builtin->arg_type && arg_t != TYPE_ANY && arg_t != TYPE_UNKNOWN) {
                    int arg_len;
                    if (arg->type == AST_LITERAL_STRING) {
                        arg_len = arg->literal_string.string_value ? 
                                (int)strlen(arg->literal_string.string_value) + 2 : 2;
                    } else {
                        arg_len = get_node_len(arg);
                    }
                    parser_error_at(parser, arg->line, arg->column, arg_len,
                        "%s argument must be %s, got %s", func_name, type_name(builtin->arg_type), type_name(arg_t));
                }
            }
            return TYPE_ANY;                       // builtin return type any
        }

        // check if this is a dotted name on a known builtin module
        char root_module[64] = {0};
        const char* dot_pos = strchr(func_name, '.');
        if (dot_pos) {
            size_t root_len = dot_pos - func_name;
            if (root_len < sizeof(root_module)) {
                strncpy(root_module, func_name, root_len);
                root_module[root_len] = '\0';
                
                if (parser_is_known_builtin_module(root_module)) {  // unknown function on builtin module
                    int err_len = get_node_len(node->call.callee);
                    parser_error_at(parser, node->call.callee->line, node->call.callee->column,
                        err_len > 0 ? err_len : 1,
                        "Unknown function '%s' in module '%s'", func_name, root_module);  // error
                    return TYPE_ANY;
                }
            }
        }

        int sym_idx = symbol_index_recursive(parser, func_name);  // find user function
        if (sym_idx >= 0 && parser->symbols.kinds[sym_idx] == PARSER_SYM_FUNCTION) {
            int expected = parser->symbols.param_counts[sym_idx];
            int actual = node->call.arguments->count;
            if (expected >= 0 && expected != actual) {  // validate arg count
                int err_len = get_node_len(node->call.callee);
                parser_error_at(parser, node->call.callee->line, node->call.callee->column, err_len > 0 ? err_len : 1,
                    "Function '%s' expected %d arguments, got %d", func_name, expected, actual);
            }
            return TYPE_ANY;                       // user function return type any
        }

        // check for variable being called as function
        if (sym_idx >= 0 && parser->symbols.kinds[sym_idx] != PARSER_SYM_FUNCTION) {
            int err_len = get_node_len(node->call.callee);
            parser_error_at(parser, node->call.callee->line, node->call.callee->column,
                err_len > 0 ? err_len : 1,
                "'%s' is not a function", func_name);  // error
            return TYPE_ANY;
        }
    }

    for (int i = 0; i < node->call.arguments->count; i++) {  // type-check each argument
        infer_expression_type(parser, node->call.arguments->nodes[i]);
    }
    
    return TYPE_UNKNOWN;                           // unknown return type
}

// infers the type of an index access expression
static ValueType infer_index_access_type(Parser* parser, ASTNode* node) {
    if (node->access.object->type == AST_IDENTIFIER && 
        node->access.member->type == AST_IDENTIFIER) {
        const char* mod_name = node->access.object->identifier.name;
        
        if (check_builtin_module_imported(parser, node, mod_name)) {  // check module import
            return TYPE_ANY;
        }
        return TYPE_ANY;                           // module access
    }
    
    ValueType object_type = infer_expression_type(parser, node->access.object);
    if (object_type == TYPE_ERROR) return TYPE_ANY;  // error already reported
    if (object_type != TYPE_TABLE && object_type != TYPE_UNKNOWN && object_type != TYPE_ANY) {
        int obj_len = (node->access.object->type == AST_IDENTIFIER) ? 
                      (int)utf8_char_len(node->access.object->identifier.name) : 0;
        parser_error_at(parser, node->line, node->column, obj_len,
            "Cannot access element of non-table type %s", type_name(object_type));  // error
        return TYPE_ANY;
    }
    infer_expression_type(parser, node->access.member);  // type-check member
    return TYPE_UNKNOWN;                           // table access type unknown
}

// main type inference dispatcher for all expression types
ValueType infer_expression_type(Parser* parser, ASTNode* node) {
    if (!node) return TYPE_UNKNOWN;                // null node
    switch (node->type) {
        case AST_LITERAL_NUMBER: return TYPE_NUMBER;  // number literal
        case AST_LITERAL_STRING: return TYPE_STRING;  // string literal
        case AST_LITERAL_NONE: return TYPE_NONE;      // none literal
        case AST_LITERAL_BOOL: return TYPE_BOOLEAN;   // boolean literal
        case AST_ASSIGN:
        case AST_VAR_DECL:
            return infer_expression_type(parser, node->var_assign.value);  // value type
        case AST_IDENTIFIER: {
            const char* name = node->identifier.name;
            int idx = symbol_index_recursive(parser, name);  // find symbol
            if (idx >= 0) {
                return parser->symbols.types[idx];   // return symbol type
            }
            if (lookup_builtin(name)) {
                return TYPE_FUNCTION;                // builtin function
            }
            if (parser_is_known_builtin_module(name)) {
                return TYPE_UNKNOWN;                 // builtin module
            }
            int len = (int)utf8_char_len(name);
            parser_error_at(parser, node->line, node->column, len,
                            "Undefined variable or function '%s'", name);  // error
            return TYPE_ERROR;
        }
        case AST_BINARY: return infer_binary_type(parser, node);
        case AST_UNARY: return infer_unary_type(parser, node);
        case AST_CALL: return infer_call_type(parser, node);
        case AST_INDEX_ACCESS: {
            char full_name[512];
            const char* resolved = resolve_call_name(node, full_name, sizeof(full_name));
            if (resolved) {
                int idx = symbol_index_recursive(parser, resolved);
                if (idx >= 0) {
                    return parser->symbols.types[idx];  // symbol type
                }
                const BuiltinSig* builtin = lookup_builtin(resolved);
                if (builtin) {
                    return TYPE_FUNCTION;            // builtin function
                }
            }
            return infer_index_access_type(parser, node);
        }
        case AST_TABLE_LITERAL: {
            for (int i = 0; i < node->table_literal.items->count; i++) {
                infer_expression_type(parser, node->table_literal.items->nodes[i]);  // type-check items
            }
            for (int i = 0; i < node->table_literal.key_values->count; i++) {
                ASTNode* kv = node->table_literal.key_values->nodes[i];
                infer_expression_type(parser, kv->binary.right);  // type-check values
            }
            return TYPE_TABLE;                       // table literal type
        }
        case AST_STRING_INTERP: {
            for (int i = 0; i < node->string_interp.parts->count; i++) {
                ASTNode* part = node->string_interp.parts->nodes[i];
                if (part->type != AST_LITERAL_STRING) {
                    infer_expression_type(parser, part);  // type-check interpolated exprs
                }
            }
            return TYPE_STRING;                      // interpolation result is string
        }
        case AST_TERNARY: {
            ValueType true_type = infer_expression_type(parser, node->ternary.true_expr);
            ValueType false_type = infer_expression_type(parser, node->ternary.false_expr);
            
            parser_check_condition(parser, node->ternary.condition, "Ternary");  // validate condition
            
            if (true_type == false_type) {
                return true_type;                    // both branches same type
            }
            if (true_type == TYPE_ANY || false_type == TYPE_ANY) {
                return TYPE_ANY;                     // any type
            }
            return TYPE_UNKNOWN;                     // different types
        }
        case AST_AWAIT:
            infer_expression_type(parser, node->await_expr.expression); // type-check inner expression
            return TYPE_ANY;                                             // await result type is opaque
        case AST_FUNCTION_DECL: return TYPE_FUNCTION;  // function declaration
        default:
            return TYPE_ERROR;                       // unknown node type
    }
}
