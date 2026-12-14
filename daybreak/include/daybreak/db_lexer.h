#ifndef DAYBREAK_DB_LEXER_H
#define DAYBREAK_DB_LEXER_H

/*
 * daybreak/db_lexer.h — tokenizer for Daybreak source files.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    DB_TOK_EOF = 0,
    DB_TOK_ERROR,
    DB_TOK_IDENT,
    DB_TOK_INT,
    DB_TOK_FLOAT,
    DB_TOK_STRING,

    /* Keywords */
    DB_TOK_KW_FUN,
    DB_TOK_KW_DO,
    DB_TOK_KW_END,
    DB_TOK_KW_LET,
    DB_TOK_KW_MUT,
    DB_TOK_KW_SET,
    DB_TOK_KW_TYPE,
    DB_TOK_KW_STRUCT,
    DB_TOK_KW_UNION,
    DB_TOK_KW_ENUM,
    DB_TOK_KW_IS,
    DB_TOK_KW_MATCH,
    DB_TOK_KW_NEW,
    DB_TOK_KW_IMPORT,
    DB_TOK_KW_IMPORTC,
    DB_TOK_KW_RETURN,
    DB_TOK_KW_TRUE,
    DB_TOK_KW_FALSE,

    /* Punctuation & operators */
    DB_TOK_LPAREN,
    DB_TOK_RPAREN,
    DB_TOK_LBRACE,
    DB_TOK_RBRACE,
    DB_TOK_LBRACKET,
    DB_TOK_RBRACKET,
    DB_TOK_COLON,
    DB_TOK_DOT,
    DB_TOK_HASH,
    DB_TOK_LT,
    DB_TOK_GT,
    DB_TOK_LARROW,   /* <- */
    DB_TOK_FATARROW, /* => */
} DbTokenKind;

typedef struct {
    DbTokenKind kind;
    const char* lexeme;
    size_t      len;
    size_t      line;
    size_t      col;
    char        error[128];
} DbToken;

typedef struct {
    DbToken* tokens;
    size_t   count;
    size_t   capacity;
} DbTokenList;

bool        db_lex(const char* src, DbTokenList* out, char* err_buf, size_t err_cap);
void        db_token_list_free(DbTokenList* list);
const char* db_token_kind_name(DbTokenKind kind);

#endif /* DAYBREAK_DB_LEXER_H */
