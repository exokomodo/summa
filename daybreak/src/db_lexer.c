#include <ctype.h>
#include <daybreak/db_lexer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool db_tok_push(DbTokenList* out, DbToken tok) {
    if (out->count == out->capacity) {
        size_t   next  = out->capacity ? out->capacity * 2u : 64u;
        DbToken* grown = realloc(out->tokens, next * sizeof(DbToken));
        if (!grown)
            return false;
        out->tokens   = grown;
        out->capacity = next;
    }
    out->tokens[out->count++] = tok;
    return true;
}

static DbTokenKind db_keyword_or_ident(const char* s, size_t len) {
    struct Kw {
        const char* name;
        DbTokenKind kind;
    };
    static const struct Kw KWS[] = {
        {"fun", DB_TOK_KW_FUN},
        {"do", DB_TOK_KW_DO},
        {"end", DB_TOK_KW_END},
        {"let", DB_TOK_KW_LET},
        {"mut", DB_TOK_KW_MUT},
        {"set", DB_TOK_KW_SET},
        {"type", DB_TOK_KW_TYPE},
        {"struct", DB_TOK_KW_STRUCT},
        {"union", DB_TOK_KW_UNION},
        {"enum", DB_TOK_KW_ENUM},
        {"is", DB_TOK_KW_IS},
        {"match", DB_TOK_KW_MATCH},
        {"new", DB_TOK_KW_NEW},
        {"import", DB_TOK_KW_IMPORT},
        {"importc", DB_TOK_KW_IMPORTC},
        {"return", DB_TOK_KW_RETURN},
        {"true", DB_TOK_KW_TRUE},
        {"false", DB_TOK_KW_FALSE},
    };
    for (size_t i = 0; i < sizeof(KWS) / sizeof(KWS[0]); ++i) {
        if (strlen(KWS[i].name) == len && memcmp(s, KWS[i].name, len) == 0) {
            return KWS[i].kind;
        }
    }
    return DB_TOK_IDENT;
}

bool db_lex(const char* src, DbTokenList* out, char* err_buf, size_t err_cap) {
    if (!src || !out)
        return false;
    memset(out, 0, sizeof(*out));
    const char* p    = src;
    size_t      line = 1;
    size_t      col  = 1;

    /* Optional Unix shebang on first line */
    if (p[0] == '#' && p[1] == '!') {
        while (*p && *p != '\n')
            p++;
    }

    while (*p) {
        char ch = *p;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == ',') {
            p++;
            col++;
            continue;
        }
        if (ch == '\n') {
            p++;
            line++;
            col = 1;
            continue;
        }
        if (ch == '?') {
            while (*p && *p != '\n')
                p++;
            continue;
        }

        size_t      tline = line;
        size_t      tcol  = col;
        const char* start = p;

        if (ch == '<' && p[1] == '-') {
            p += 2;
            col += 2;
            db_tok_push(out, (DbToken){.kind = DB_TOK_LARROW, .lexeme = start, .len = 2, .line = tline, .col = tcol});
            continue;
        }
        if (ch == '=' && p[1] == '>') {
            p += 2;
            col += 2;
            db_tok_push(out,
                        (DbToken){.kind = DB_TOK_FATARROW, .lexeme = start, .len = 2, .line = tline, .col = tcol});
            continue;
        }

        DbTokenKind single = DB_TOK_ERROR;
        switch (ch) {
        case '(':
            single = DB_TOK_LPAREN;
            break;
        case ')':
            single = DB_TOK_RPAREN;
            break;
        case '{':
            single = DB_TOK_LBRACE;
            break;
        case '}':
            single = DB_TOK_RBRACE;
            break;
        case '[':
            single = DB_TOK_LBRACKET;
            break;
        case ']':
            single = DB_TOK_RBRACKET;
            break;
        case ':':
            single = DB_TOK_COLON;
            break;
        case '.':
            single = DB_TOK_DOT;
            break;
        case '#':
            single = DB_TOK_HASH;
            break;
        case '<':
            single = DB_TOK_LT;
            break;
        case '>':
            single = DB_TOK_GT;
            break;
        default:
            break;
        }
        if (single != DB_TOK_ERROR) {
            p++;
            col++;
            db_tok_push(out, (DbToken){.kind = single, .lexeme = start, .len = 1, .line = tline, .col = tcol});
            continue;
        }

        if (ch == '"') {
            p++;
            col++;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) {
                    if (p[1] == '\n') {
                        line++;
                        col = 1;
                    } else {
                        col += 2;
                    }
                    p += 2;
                } else {
                    if (*p == '\n') {
                        line++;
                        col = 1;
                    } else {
                        col++;
                    }
                    p++;
                }
            }
            if (*p != '"') {
                if (err_buf && err_cap > 0) {
                    snprintf(err_buf, err_cap, "line %zu:%zu: unterminated string literal", tline, tcol);
                }
                db_token_list_free(out);
                return false;
            }
            p++;
            col++;
            db_tok_push(
                out,
                (DbToken){
                    .kind = DB_TOK_STRING, .lexeme = start, .len = (size_t)(p - start), .line = tline, .col = tcol});
            continue;
        }

        bool neg_num = (ch == '-' && isdigit((unsigned char)p[1]));
        if (isdigit((unsigned char)ch) || neg_num) {
            bool is_float = false;
            if (neg_num) {
                p++;
                col++;
            }
            while (isdigit((unsigned char)*p)) {
                p++;
                col++;
            }
            if (*p == '.') {
                is_float = true;
                p++;
                col++;
                while (isdigit((unsigned char)*p)) {
                    p++;
                    col++;
                }
            }
            db_tok_push(out,
                        (DbToken){.kind   = is_float ? DB_TOK_FLOAT : DB_TOK_INT,
                                  .lexeme = start,
                                  .len    = (size_t)(p - start),
                                  .line   = tline,
                                  .col    = tcol});
            continue;
        }

        if (isalpha((unsigned char)ch) || ch == '_') {
            while (isalnum((unsigned char)*p) || *p == '_') {
                p++;
                col++;
            }
            size_t      len = (size_t)(p - start);
            DbTokenKind kw  = db_keyword_or_ident(start, len);
            db_tok_push(out, (DbToken){.kind = kw, .lexeme = start, .len = len, .line = tline, .col = tcol});
            continue;
        }

        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "line %zu:%zu: unexpected character '%c'", tline, tcol, ch);
        }
        db_token_list_free(out);
        return false;
    }

    db_tok_push(out, (DbToken){.kind = DB_TOK_EOF, .lexeme = p, .len = 0, .line = line, .col = col});
    return true;
}

void db_token_list_free(DbTokenList* list) {
    if (!list)
        return;
    free(list->tokens);
    list->tokens   = nullptr;
    list->count    = 0;
    list->capacity = 0;
}

const char* db_token_kind_name(DbTokenKind kind) {
    switch (kind) {
    case DB_TOK_EOF:
        return "EOF";
    case DB_TOK_ERROR:
        return "ERROR";
    case DB_TOK_IDENT:
        return "IDENT";
    case DB_TOK_INT:
        return "INT";
    case DB_TOK_FLOAT:
        return "FLOAT";
    case DB_TOK_STRING:
        return "STRING";
    case DB_TOK_KW_FUN:
        return "fun";
    case DB_TOK_KW_DO:
        return "do";
    case DB_TOK_KW_END:
        return "end";
    case DB_TOK_KW_LET:
        return "let";
    case DB_TOK_KW_MUT:
        return "mut";
    case DB_TOK_KW_SET:
        return "set";
    case DB_TOK_KW_TYPE:
        return "type";
    case DB_TOK_KW_STRUCT:
        return "struct";
    case DB_TOK_KW_UNION:
        return "union";
    case DB_TOK_KW_ENUM:
        return "enum";
    case DB_TOK_KW_IS:
        return "is";
    case DB_TOK_KW_MATCH:
        return "match";
    case DB_TOK_KW_NEW:
        return "new";
    case DB_TOK_KW_IMPORT:
        return "import";
    case DB_TOK_KW_IMPORTC:
        return "importc";
    case DB_TOK_KW_RETURN:
        return "return";
    case DB_TOK_KW_TRUE:
        return "true";
    case DB_TOK_KW_FALSE:
        return "false";
    case DB_TOK_LPAREN:
        return "(";
    case DB_TOK_RPAREN:
        return ")";
    case DB_TOK_LBRACE:
        return "{";
    case DB_TOK_RBRACE:
        return "}";
    case DB_TOK_LBRACKET:
        return "[";
    case DB_TOK_RBRACKET:
        return "]";
    case DB_TOK_COLON:
        return ":";
    case DB_TOK_DOT:
        return ".";
    case DB_TOK_HASH:
        return "#";
    case DB_TOK_LT:
        return "<";
    case DB_TOK_GT:
        return ">";
    case DB_TOK_LARROW:
        return "<-";
    case DB_TOK_FATARROW:
        return "=>";
    }
    return "?";
}
