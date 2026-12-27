// source/parser/parser_types.c
// Implementation of Parser types for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// returns a string name for a value type
const char* type_name(ValueType type) {
    switch (type) {
        case TYPE_NUMBER: return "number";
        case TYPE_STRING: return "string";
        case TYPE_NONE: return "none";
        case TYPE_BOOLEAN: return "boolean";
        case TYPE_TABLE: return "table";
        case TYPE_FUNCTION: return "function";
        case TYPE_UNKNOWN: return "unknown";
        case TYPE_ERROR: return "error";
        case TYPE_ANY: return "any";
        default: return "???";
    }
}

// checks if a type is numeric (for arithmetic operations)
bool is_numeric_type(ValueType type) {
    return type == TYPE_NUMBER;                    // only numbers support arithmetic
}

// checks if a type supports comparison operations
bool is_comparable_type(ValueType type) {
    return type == TYPE_NUMBER || type == TYPE_STRING || 
           type == TYPE_BOOLEAN || type == TYPE_NONE || 
           type == TYPE_TABLE;                     // types that can be compared
}

// returns the string representation of a binary operator token
const char* binary_op_name(SinterTokenType op) {
    switch (op) {
        case TOKEN_PLUS: return "+";
        case TOKEN_MINUS: return "-";
        case TOKEN_STAR: return "*";
        case TOKEN_SLASH: return "/";
        case TOKEN_PERCENT: return "%";
        case TOKEN_EQUAL_EQUAL: return "==";
        case TOKEN_NOT_EQUAL: return "!=";
        case TOKEN_LESS: return "<";
        case TOKEN_GREATER: return ">";
        case TOKEN_LESS_EQUAL: return "<=";
        case TOKEN_GREATER_EQUAL: return ">=";
        case TOKEN_AND: return "and";
        case TOKEN_OR: return "or";
        default: return token_type_name(op);
    }
}

// evaluates a numeric constant expression, returns true if successful
bool evaluate_numeric_constant(Parser* parser, ASTNode* node, double* out_value) {
    if (!node) return false;                       // null node, fail
    switch (node->type) {
        case AST_LITERAL_NUMBER:
            *out_value = node->literal_number.number_value;  // direct value
            return true;
        case AST_IDENTIFIER: {
            int idx = symbol_index_recursive(parser, node->identifier.name);  // find constant
            if (idx >= 0 && parser->symbols.const_known[idx]) {
                *out_value = parser->symbols.const_values[idx];  // known constant value
                return true;
            }
            return false;
        }
        case AST_UNARY:
            if (node->unary.op == TOKEN_MINUS) {   // unary minus
                double val;
                if (evaluate_numeric_constant(parser, node->unary.operand, &val)) {
                    *out_value = -val;             // negate value
                    return true;
                }
            }
            return false;
        case AST_BINARY: {
            double lval, rval;
            if (evaluate_numeric_constant(parser, node->binary.left, &lval) &&
                evaluate_numeric_constant(parser, node->binary.right, &rval)) {
                switch (node->binary.op) {
                    case TOKEN_PLUS: *out_value = lval + rval; return true;  // addition
                    case TOKEN_MINUS: *out_value = lval - rval; return true;  // subtraction
                    case TOKEN_STAR: *out_value = lval * rval; return true;  // multiplication
                    case TOKEN_SLASH: 
                        if (rval == 0.0) { *out_value = 0.0; }  // division by zero
                        else { *out_value = lval / rval; }
                        return true;
                    case TOKEN_PERCENT:
                        if (rval == 0.0) { *out_value = 0.0; }  // modulo by zero
                        else { *out_value = fmod(lval, rval); }
                        return true;
                    default: return false;
                }
            }
            return false;
        }
        default:
            return false;                           // unsupported node type
    }
}

// checks if an expression has side effects (calls, assignments)
bool expr_has_side_effect(ASTNode* node) {
    if (!node) return false;                       // null node, no effect
    switch (node->type) {
        case AST_CALL:
        case AST_ASSIGN:
        case AST_VAR_DECL:
            return true;                            // these always have side effects
        case AST_BINARY:
            return expr_has_side_effect(node->binary.left) ||
                   expr_has_side_effect(node->binary.right);  // check both sides
        case AST_UNARY:
            return expr_has_side_effect(node->unary.operand);  // check operand
        case AST_AWAIT:
            return true;
        case AST_INDEX_ACCESS:
            return expr_has_side_effect(node->access.object) ||
                expr_has_side_effect(node->access.member);   // key may call/await
        case AST_STRING_INTERP: {
            for (int i = 0; i < node->string_interp.parts->count; i++) {
                if (expr_has_side_effect(node->string_interp.parts->nodes[i])) {
                    return true;                    // any part has effect
                }
            }
            return false;
        }
        case AST_TABLE_LITERAL: {
            for (int i = 0; i < node->table_literal.items->count; i++) {
                if (expr_has_side_effect(node->table_literal.items->nodes[i])) {
                    return true;                    // any item has effect
                }
            }
            for (int i = 0; i < node->table_literal.key_values->count; i++) {
                ASTNode* kv = node->table_literal.key_values->nodes[i];
                if (expr_has_side_effect(kv->binary.left) || expr_has_side_effect(kv->binary.right)) {
                    return true;                    // key or value has effect
                }
            }
            return false;
        }
        default:
            return false;                           // no side effects
    }
}

// checks if an expression is an explicit boolean condition
bool is_explicit_condition(ASTNode* node) {
    if (!node) return false;                       // null node, not explicit
    
    if (node->type == AST_BINARY) {
        SinterTokenType op = node->binary.op;
        if (op == TOKEN_EQUAL_EQUAL || op == TOKEN_NOT_EQUAL || 
            op == TOKEN_LESS || op == TOKEN_GREATER || 
            op == TOKEN_LESS_EQUAL || op == TOKEN_GREATER_EQUAL) {
            return true;                           // comparison operators are explicit
        }
        if (op == TOKEN_AND || op == TOKEN_OR) {
            return is_explicit_condition(node->binary.left) && 
                   is_explicit_condition(node->binary.right);  // both sides explicit
        }
        return false;                              // other binary ops not conditions
    }
    
    return false;                                  // not a condition
}

// validates that a condition expression is boolean and explicit
void parser_check_condition(Parser* parser, ASTNode* condition, const char* context) {
    if (!parser->semantic_checks) return;          // no checks
    if (!condition) return;                        // no condition
    
    if (condition->type == AST_BINARY && 
        (condition->binary.op == TOKEN_AND || condition->binary.op == TOKEN_OR)) {
        return;                                    // errors already reported by infer_binary_type
    }
    
    if (!is_explicit_condition(condition)) {
        ValueType cond_type = infer_expression_type(parser, condition);
        parser_error_at(parser, condition->line, condition->column, get_node_len(condition),
            "%s requires a comparison, got %s",
            context, type_name(cond_type));        // error
    }
}

// validates that an expression is a number
void parser_check_number_expr(Parser* parser, ASTNode* expr, const char* context) {
    if (!parser->semantic_checks) return;          // no checks
    ValueType t = infer_expression_type(parser, expr);
    if (t != TYPE_NUMBER && t != TYPE_ANY && t != TYPE_UNKNOWN) {
        parser_error_at(parser, expr->line, expr->column, get_node_len(expr),
                        "%s must be a number, got %s", context, type_name(t));  // error
    }
}
