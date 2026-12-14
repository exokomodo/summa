#ifndef DAYBREAK_DB_PARSER_H
#define DAYBREAK_DB_PARSER_H

/*
 * daybreak/db_parser.h — recursive-descent parser for Daybreak AST.
 */

#include <daybreak/db_ast.h>
#include <daybreak/db_lexer.h>
#include <stdbool.h>
#include <stddef.h>

bool db_parse_tokens(const DbTokenList* tokens, DbProgram* out, char* err_buf, size_t err_cap);
bool db_parse_cstr(const char* src, DbProgram* out, char* err_buf, size_t err_cap);

#endif /* DAYBREAK_DB_PARSER_H */
