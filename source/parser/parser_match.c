// source/parser/parser_match.c
// Implementation of Parser match for Sinter language
// https://github.com/is-nobody/sinter-language
// MIT license

#include "parser_internal.h"

// checks if a node is a valid constant case pattern
static bool is_valid_case_pattern(ASTNode* node) {
    if (!node) return false;                                        // null is invalid
    if (node->type == AST_LITERAL_NUMBER ||
        node->type == AST_LITERAL_STRING ||
        node->type == AST_LITERAL_BOOL ||
        node->type == AST_LITERAL_NONE) return true;                // direct literal
    if (node->type == AST_UNARY && node->unary.op == TOKEN_MINUS &&
        node->unary.operand->type == AST_LITERAL_NUMBER) return true;  // negative number
    return false;                                                   // tables/functions/etc are invalid
}

// checks if a token type is a valid import segment
bool is_valid_import_segment(SinterTokenType type) {
    if (type == TOKEN_IDENTIFIER) return true;
    if (type >= TOKEN_FUNCTION && type <= TOKEN_FALSE) return true;
    if (type == TOKEN_NUMBER || type == TOKEN_STRING) return true;
    return false;
}

// parses match variable with indented case branches
ASTNode* parse_match_statement(Parser* parser) {
    Token* match_kw = advance(parser);                              // consume 'match'
    if (check(parser, TOKEN_NEWLINE) || check(parser, TOKEN_EOF) ||
        check(parser, TOKEN_INDENT)) {
        parser_error_at(parser, match_kw->line, match_kw->column + 5, 1,
                        "Expected expression after 'match'");       // missing subject
        while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF)) advance(parser);
        return NULL;
    }

    ASTNode* subject = parse_expression(parser);                    // parse subject expression
    if (!subject) {
        parser_error_at(parser, match_kw->line, match_kw->column + 5, 1,
                        "Expected expression after 'match'");       // invalid subject
        return NULL;
    }

    ValueType subject_type = TYPE_ANY;                              // inferred subject type
    bool subject_type_ok = true;                                    // whether subject passed check
    if (parser->semantic_checks) {
        subject_type = infer_expression_type(parser, subject);      // infer subject type
        if (subject_type == TYPE_TABLE || subject_type == TYPE_FUNCTION) {
            parser_error_at(parser, subject->line, subject->column,
                            get_node_len(subject),
                            "Match subject must be a number, string, boolean, or none, got %s",
                            type_name(subject_type));               // unsupported subject type
            subject_type_ok = false;                                // suppress per-case checks
        } else if (subject_type == TYPE_ERROR) {
            subject_type_ok = false;                                // suppress per-case checks
        }
    }

    skip_newlines(parser);
    if (!match(parser, TOKEN_INDENT)) {
        parser_error_at(parser, match_kw->line, match_kw->column, 1,
                        "Expected indented block after 'match'");   // missing match block
        return NULL;
    }

    ASTNodeList* cases = ast_list_create();                         // non-default cases
    ASTNode* default_case = NULL;                                   // optional default case

    while (!check(parser, TOKEN_EOF) && !check(parser, TOKEN_DEDENT)) {
        skip_newlines(parser);
        if (check(parser, TOKEN_DEDENT) || check(parser, TOKEN_EOF)) break;

        if (!check(parser, TOKEN_CASE)) {
            Token* tok = current_token(parser);
            parser_error_at(parser, tok->line, tok->column,
                            tok->value ? (int)utf8_char_len(tok->value) : 1,
                            "Expected 'case' in match block");      // not a case
            while (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF) &&
                   !check(parser, TOKEN_DEDENT)) advance(parser);
            continue;
        }

        Token* case_kw = advance(parser);                           // consume 'case'
        ASTNodeList* patterns = ast_list_create();                  // empty list means default

        if (!check(parser, TOKEN_NEWLINE) && !check(parser, TOKEN_EOF) &&
            !check(parser, TOKEN_INDENT)) {
            while (true) {
                ASTNode* pattern = parse_precedence(parser, PREC_OR);  // parse one constant pattern
                if (!pattern) break;                                   // no pattern on this line

                if (!is_valid_case_pattern(pattern)) {
                    parser_error_at(parser, pattern->line, pattern->column, get_node_len(pattern),
                                    "Match case pattern must be a number, string, boolean, or none constant");
                } else if (subject_type_ok && parser->semantic_checks &&
                           subject_type != TYPE_ANY && subject_type != TYPE_UNKNOWN) {
                    ValueType pat_type = infer_expression_type(parser, pattern);  // infer pattern type
                    if (pat_type != TYPE_ANY && pat_type != TYPE_UNKNOWN &&
                        pat_type != TYPE_ERROR && pat_type != subject_type) {
                        parser_error_at(parser, pattern->line, pattern->column,
                                        get_node_len(pattern),
                                        "Match case pattern type %s can never match subject type %s",
                                        type_name(pat_type), type_name(subject_type));  // unreachable case
                    }
                }
                ast_list_add(patterns, pattern);                      // store this alternative

                if (!match(parser, TOKEN_OR)) break;                  // no 'or' separator, list done
                Token* or_kw = &parser->tokens[parser->current - 1];  // the 'or' just consumed

                if (patterns->count >= MAX_CASE_PATTERNS) {           // 'or' chain too long
                    parser_error_at(parser, or_kw->line, or_kw->column, 2,
                                    "Too many 'or' patterns in a case (max %d)",
                                    MAX_CASE_PATTERNS);
                    while (!check(parser, TOKEN_NEWLINE) &&           // skip leftover alternatives
                           !check(parser, TOKEN_EOF)) advance(parser);
                    break;
                }

                skip_newlines(parser);                                // allow 'or' to start a new line
                if (!is_valid_expr_start(current_token(parser)->type)) {
                    parser_error_at(parser, or_kw->line, or_kw->column, 2,
                                    "Expected constant pattern after 'or'");  // dangling 'or'
                    break;
                }
            }
        }

        parser->symbols.current_scope++;                            // new scope for case body
        ASTNode* body = parse_block(parser, true, "case");          // parse indented case body
        parser_exit_scope(parser);                                  // exit case body scope
        ASTNode* case_node = ast_create_case(patterns, body,
                                             case_kw->line, case_kw->column);

        if (patterns->count == 0) {                                 // default case
            if (default_case) {
                parser_error_at(parser, case_kw->line, case_kw->column, 4,
                                "Only one default 'case' allowed");  // duplicate default
            } else {
                default_case = case_node;                           // store default case

                skip_newlines(parser);                              // look past blank lines
                if (check(parser, TOKEN_CASE)) {                    // another case follows default
                    Token* next_case = current_token(parser);
                    parser_error_at(parser, next_case->line, next_case->column, 4,
                                    "Default 'case' must be the last case");  // default not last

                    int depth = 0;                                  // indent nesting for recovery
                    while (!check(parser, TOKEN_EOF)) {
                        if (check(parser, TOKEN_INDENT)) {
                            depth++;                                // enter nested block
                        } else if (check(parser, TOKEN_DEDENT)) {
                            if (depth == 0) break;                  // match-level DEDENT reached
                            depth--;                                // exit nested block
                        }
                        advance(parser);                            // skip this token
                    }
                    ast_free_node(case_node);                       // discard orphaned default
                    default_case = NULL;                            // reset, nothing stored
                    break;                                          // exit match loop
                }
            }
        } else {
            ast_list_add(cases, case_node);                         // add non-default case
        }

        skip_newlines(parser);
    }

    match(parser, TOKEN_DEDENT);                                    // consume match block dedent
    return ast_create_match(subject, cases, default_case,
                            match_kw->line, match_kw->column);
}
