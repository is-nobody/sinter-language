// source/parser/parser_internal.h
// Implementation of Parser internal for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#ifndef PARSER_INTERNAL_H
#define PARSER_INTERNAL_H

#include "parser.h"
#include "execute.h"
#include "error.h"
#include "tokenizer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <limits.h>

#ifdef _WIN32
    #include <io.h>
    #include <windows.h>   // InitOnceExecuteOnce for the builtin-hash init
    #ifndef F_OK
        #define F_OK 0
    #endif
    #ifndef PATH_MAX
        #define PATH_MAX 4096
    #endif
#else
    #include <unistd.h>
    #include <pthread.h>   // pthread_once for the builtin-hash init
    #ifndef PATH_MAX
        #define PATH_MAX 4096
    #endif
#endif

#define MAX_EXPR_DEPTH 256   // cap on expression nesting to prevent stack exhaustion
#define MAX_CHAIN_DEPTH 512  // cap on single-level operator and else-if chains
#define MAX_CASE_PATTERNS 64 // cap on 'or' alternatives in a single match case

// built-in function signatures for argument count and type validation
typedef struct {
    const char* name;                              // function name
    int min_args;                                  // minimum required arguments
    int max_args;                                  // maximum allowed arguments
    ValueType arg_type;                            // expected argument type
} BuiltinSig;

// builtin hash table size (power of 2 for fast modulo)
#define BUILTIN_HASH_SIZE 256
#define BUILTIN_HASH_MASK (BUILTIN_HASH_SIZE - 1)

// hash table entry for builtin function lookup
typedef struct BuiltinHashEntry {
    const char* name;              // builtin function name
    const BuiltinSig* sig;         // pointer to builtin signature
    struct BuiltinHashEntry* next; // for collision chaining
} BuiltinHashEntry;

// Pratt parser precedence levels
typedef enum {
    PREC_NONE,
    PREC_ASSIGNMENT,
    PREC_OR,
    PREC_AND,
    PREC_EQUALITY,
    PREC_COMPARISON,
    PREC_TERM,
    PREC_FACTOR,
    PREC_UNARY,
    PREC_CALL,
    PREC_PRIMARY
} Precedence;

// cross-file parser functions
ASTNode* parse_block(Parser* parser, bool require_indent, const char* after_keyword);
ASTNode* parse_bool(Parser* parser);
ASTNode* parse_break_statement(Parser* parser);
ASTNode* parse_call(Parser* parser, ASTNode* callee);
ASTNode* parse_constant_declaration(Parser* parser);
ASTNode* parse_continue_statement(Parser* parser);
ASTNode* parse_expression(Parser* parser);
ASTNode* parse_for_statement(Parser* parser);
ASTNode* parse_function(Parser* parser);
ASTNode* parse_identifier(Parser* parser);
ASTNode* parse_if_statement(Parser* parser);
ASTNode* parse_import_statement(Parser* parser);
ASTNode* parse_index_access(Parser* parser, ASTNode* object);
ASTNode* parse_match_statement(Parser* parser);
ASTNode* parse_member_access(Parser* parser, ASTNode* object);
ASTNode* parse_none(Parser* parser);
ASTNode* parse_number(Parser* parser);
ASTNode* parse_precedence(Parser* parser, Precedence precedence);
ASTNode* parse_prefix(Parser* parser);
ASTNode* parse_return_statement(Parser* parser);
ASTNode* parse_string(Parser* parser);
ASTNode* parse_table_literal(Parser* parser);
ASTNode* parse_var_decl_or_assign(Parser* parser);
CachedModule* module_cache_find(ModuleCache* cache, const char* canonical);
CachedModule* module_cache_insert(ModuleCache* cache, const char* canonical);
Token* advance(Parser* parser);
Token* consume(Parser* parser, SinterTokenType type, const char* message);
Token* current_token(Parser* parser);
Token* peek(Parser* parser, int offset);
ValueType infer_binary_type(Parser* parser, ASTNode* node);
ValueType infer_expression_type(Parser* parser, ASTNode* node);
bool check(Parser* parser, SinterTokenType type);
bool check_next(Parser* parser, SinterTokenType type);
bool evaluate_numeric_constant(Parser* parser, ASTNode* node, double* out_value);
bool expr_has_side_effect(ASTNode* node);
bool is_comparable_type(ValueType type);
bool is_explicit_condition(ASTNode* node);
bool parser_is_known_builtin_module(const char* name);
bool is_numeric_type(ValueType type);
bool is_valid_expr_start(SinterTokenType type);
bool is_valid_import_segment(SinterTokenType type);
bool match(Parser* parser, SinterTokenType type);
const BuiltinSig* lookup_builtin(const char* name);
const char* binary_op_name(SinterTokenType op);
const char* resolve_call_name(ASTNode* callee, char* buffer, size_t buflen);
const char* type_name(ValueType type);
int get_line_length(const char* source, int line_num);
int get_node_len(ASTNode* node);
int symbol_index_in_scope(Parser* parser, const char* name, int scope);
int symbol_index_recursive(Parser* parser, const char* name);
size_t utf8_char_len(const char* s);
void arena_destroy(StringArena* arena);
void arena_init(StringArena* arena);
void canonicalize_module_path(const char* in, char* out, size_t out_size);
void module_cache_destroy(ModuleCache* cache);
void parser_check_condition(Parser* parser, ASTNode* condition, const char* context);
void parser_check_number_expr(Parser* parser, ASTNode* expr, const char* context);
void parser_set_source_dir(Parser* parser, const char* filename);
void parser_symbol_clear_const(Parser* parser, int idx);
void parser_symbol_set_async(Parser* parser, int idx, bool is_async);
void parser_symbol_set_const(Parser* parser, int idx, bool known, double value);
void pool_destroy(HashEntryPool* pool);
void skip_newlines(Parser* parser);

#endif // PARSER_INTERNAL_H
