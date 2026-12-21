#define _POSIX_C_SOURCE 200809L

#include <bred/bred_editor.h>
#include <bred/bred_project.h>
#include <bred/bred_xref.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    BRED_XREF_MAX_FILES      = 4096u,
    BRED_XREF_MAX_FILE_BYTES = 2u * 1024u * 1024u,
    BRED_XREF_CAND_LIMIT     = 256u,
};

const char* bred_sym_kind_label(BredSymKind kind) {
    switch (kind) {
    case BRED_SYM_FUNC:
        return "fn";
    case BRED_SYM_STRUCT:
        return "struct";
    case BRED_SYM_ENUM:
        return "enum";
    case BRED_SYM_TYPEDEF:
        return "typedef";
    case BRED_SYM_MACRO:
        return "macro";
    case BRED_SYM_SCHEME_DEF:
        return "define";
    case BRED_SYM_SCHEME_SYNTAX:
        return "syntax";
    case BRED_SYM_SCHEME_LIB:
        return "library";
    case BRED_SYM_SCHEME_CMD:
        return "defcmd";
    case BRED_SYM_DAYBREAK_FUN:
        return "fun";
    case BRED_SYM_DAYBREAK_TYPE:
        return "type";
    case BRED_SYM_HEADING:
        return "heading";
    default:
        return "sym";
    }
}

static bool bred_xref_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0)
        return false;
    if (!src) {
        dst[0] = '\0';
        return true;
    }
    size_t slen = strlen(src);
    if (slen >= cap) {
        memcpy(dst, src, cap - 1u);
        dst[cap - 1u] = '\0';
        return false;
    }
    memcpy(dst, src, slen + 1u);
    return true;
}

static bool bred_xref_is_c_ident_start(unsigned char ch) {
    return isalpha(ch) || ch == '_';
}

static bool bred_xref_is_c_ident_cont(unsigned char ch) {
    return isalnum(ch) || ch == '_';
}

static bool bred_xref_is_scm_delim(unsigned char ch) {
    return ch <= ' ' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}' || ch == '"' ||
           ch == ';' || ch == '\'' || ch == '`' || ch == ',';
}

static bool bred_xref_push_def(BredSymbolDef** defs,
                               size_t*         count,
                               size_t*         cap,
                               const char*     name,
                               size_t          name_len,
                               const char*     file,
                               const char*     buf_name,
                               size_t          line,
                               size_t          col,
                               BredSymKind     kind) {
    if (!defs || !count || !cap || !name || name_len == 0 || line == 0)
        return false;
    if (*count == *cap) {
        size_t next = *cap ? (*cap * 2u) : 32u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredSymbolDef))
            return false;
        BredSymbolDef* grown = realloc(*defs, next * sizeof(BredSymbolDef));
        if (!grown)
            return false;
        *defs = grown;
        *cap  = next;
    }
    BredSymbolDef* slot = &(*defs)[(*count)++];
    memset(slot, 0, sizeof(*slot));
    size_t ncopy = name_len < sizeof(slot->name) ? name_len : sizeof(slot->name) - 1u;
    memcpy(slot->name, name, ncopy);
    slot->name[ncopy] = '\0';
    bred_xref_copy(slot->file, sizeof(slot->file), file);
    bred_xref_copy(slot->buf_name, sizeof(slot->buf_name), buf_name);
    slot->line = line;
    slot->col  = col > 0 ? col : 1u;
    slot->kind = kind;
    return true;
}

bool bred_xref_symbol_at_point(const BredBuffer* buf, size_t line, size_t col, char* out, size_t cap) {
    if (!out || cap == 0)
        return false;
    out[0] = '\0';
    if (!buf || line >= buf->line_count)
        return false;
    const BredLine* ln = &buf->lines[line];
    if (ln->len == 0)
        return false;

    bool   is_scm = (bred_buffer_language(buf) == BRED_MODE_SCHEME);
    size_t c      = col < ln->len ? col : ln->len - 1u;

    if (is_scm) {
        if (bred_xref_is_scm_delim((unsigned char)ln->text[c])) {
            if (col > 0 && col <= ln->len && !bred_xref_is_scm_delim((unsigned char)ln->text[col - 1u])) {
                c = col - 1u;
            } else {
                return false;
            }
        }
        size_t s = c;
        size_t e = c + 1u;
        while (s > 0 && !bred_xref_is_scm_delim((unsigned char)ln->text[s - 1u]))
            s--;
        while (e < ln->len && !bred_xref_is_scm_delim((unsigned char)ln->text[e]))
            e++;
        size_t n = e - s;
        if (n == 0 || n >= cap)
            return false;
        memcpy(out, ln->text + s, n);
        out[n] = '\0';
        return true;
    }

    if (!bred_xref_is_c_ident_cont((unsigned char)ln->text[c])) {
        if (col > 0 && col <= ln->len && bred_xref_is_c_ident_cont((unsigned char)ln->text[col - 1u])) {
            c = col - 1u;
        } else {
            return false;
        }
    }
    size_t s = c;
    size_t e = c + 1u;
    while (s > 0 && bred_xref_is_c_ident_cont((unsigned char)ln->text[s - 1u]))
        s--;
    while (e < ln->len && bred_xref_is_c_ident_cont((unsigned char)ln->text[e]))
        e++;
    size_t n = e - s;
    if (n == 0 || n >= cap)
        return false;
    memcpy(out, ln->text + s, n);
    out[n] = '\0';
    return true;
}

/* ── C/C23 Indexer ─────────────────────────────────────────────────────────── */

static bool bred_c_is_control_or_kw(const char* s, size_t len) {
    static const char* const SKIP[] = {
        "if",
        "else",
        "for",
        "while",
        "switch",
        "return",
        "sizeof",
        "typeof",
        "alignas",
        "alignof",
        "static_assert",
        "do",
        "case",
        "goto",
        "struct",
        "enum",
        "union",
        "typedef",
    };
    for (size_t i = 0; i < sizeof(SKIP) / sizeof(SKIP[0]); ++i) {
        if (strlen(SKIP[i]) == len && memcmp(s, SKIP[i], len) == 0)
            return true;
    }
    return false;
}

static void bred_c_advance_pos(char ch, size_t* line, size_t* col) {
    if (ch == '\n') {
        (*line)++;
        *col = 1;
    } else {
        (*col)++;
    }
}

static size_t bred_c_skip_ws_and_comments(const char* text, size_t len, size_t i, size_t* line, size_t* col) {
    while (i < len) {
        char ch = text[i];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            bred_c_advance_pos(ch, line, col);
            i++;
        } else if (i + 1u < len && ch == '/' && text[i + 1u] == '/') {
            while (i < len && text[i] != '\n') {
                bred_c_advance_pos(text[i], line, col);
                i++;
            }
        } else if (i + 1u < len && ch == '/' && text[i + 1u] == '*') {
            bred_c_advance_pos('/', line, col);
            bred_c_advance_pos('*', line, col);
            i += 2u;
            while (i < len) {
                if (i + 1u < len && text[i] == '*' && text[i + 1u] == '/') {
                    bred_c_advance_pos('*', line, col);
                    bred_c_advance_pos('/', line, col);
                    i += 2u;
                    break;
                }
                bred_c_advance_pos(text[i], line, col);
                i++;
            }
        } else {
            break;
        }
    }
    return i;
}

static bool bred_c_extract_typedef_name(
    const char* text, size_t start, size_t end, const char** out_name, size_t* out_len, size_t* out_offset) {
    if (end <= start)
        return false;
    /* Prefer function pointer typedef: typedef ret (*Name)(args); */
    for (size_t p = start; p + 1u < end; ++p) {
        if (text[p] == '(' && text[p + 1u] == '*') {
            size_t q = p + 2u;
            while (q < end && (text[q] == ' ' || text[q] == '\t' || text[q] == '*'))
                q++;
            if (q < end && bred_xref_is_c_ident_start((unsigned char)text[q])) {
                size_t s = q;
                while (q < end && bred_xref_is_c_ident_cont((unsigned char)text[q]))
                    q++;
                *out_name   = text + s;
                *out_len    = q - s;
                *out_offset = s;
                return true;
            }
        }
    }
    /* Otherwise take the last identifier before ';' (skipping trailing [N] array dims) */
    size_t p = end;
    while (p > start && (text[p - 1u] <= ' ' || text[p - 1u] == ']')) {
        if (text[p - 1u] == ']') {
            int bd = 1;
            p--;
            while (p > start && bd > 0) {
                p--;
                if (text[p] == ']')
                    bd++;
                else if (text[p] == '[')
                    bd--;
            }
        } else {
            p--;
        }
    }
    if (p <= start || !bred_xref_is_c_ident_cont((unsigned char)text[p - 1u]))
        return false;
    size_t e = p;
    while (p > start && bred_xref_is_c_ident_cont((unsigned char)text[p - 1u]))
        p--;
    if (!bred_xref_is_c_ident_start((unsigned char)text[p]))
        return false;
    *out_name   = text + p;
    *out_len    = e - p;
    *out_offset = p;
    return true;
}

static void bred_xref_index_c(const char*     text,
                              size_t          len,
                              const char*     file,
                              const char*     buf_name,
                              BredSymbolDef** out_defs,
                              size_t*         out_count,
                              size_t*         out_cap) {
    size_t line           = 1;
    size_t col            = 1;
    int    brace_depth    = 0;
    int    paren_depth    = 0;
    bool   in_typedef     = false;
    size_t typedef_start  = 0;
    bool   typedef_brace  = false;
    int    typedef_depth  = 0;
    bool   await_close_td = false;
    size_t close_td_start = 0;
    bool   at_line_start  = true;

    size_t i = 0;
    while (i < len) {
        char ch = text[i];

        if (ch == ' ' || ch == '\t' || ch == '\r') {
            bred_c_advance_pos(ch, &line, &col);
            i++;
            continue;
        }
        if (ch == '\n') {
            bred_c_advance_pos(ch, &line, &col);
            i++;
            at_line_start = true;
            continue;
        }
        if (i + 1u < len && ch == '/' && text[i + 1u] == '/') {
            while (i < len && text[i] != '\n') {
                bred_c_advance_pos(text[i], &line, &col);
                i++;
            }
            continue;
        }
        if (i + 1u < len && ch == '/' && text[i + 1u] == '*') {
            bred_c_advance_pos('/', &line, &col);
            bred_c_advance_pos('*', &line, &col);
            i += 2u;
            while (i < len) {
                if (i + 1u < len && text[i] == '*' && text[i + 1u] == '/') {
                    bred_c_advance_pos('*', &line, &col);
                    bred_c_advance_pos('/', &line, &col);
                    i += 2u;
                    break;
                }
                bred_c_advance_pos(text[i], &line, &col);
                i++;
            }
            continue;
        }
        if (ch == '"' || ch == '\'') {
            char delim = ch;
            bred_c_advance_pos(ch, &line, &col);
            i++;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len) {
                    bred_c_advance_pos(text[i], &line, &col);
                    i++;
                    bred_c_advance_pos(text[i], &line, &col);
                    i++;
                } else if (text[i] == delim) {
                    bred_c_advance_pos(text[i], &line, &col);
                    i++;
                    break;
                } else {
                    bred_c_advance_pos(text[i], &line, &col);
                    i++;
                }
            }
            at_line_start = false;
            continue;
        }

        if (at_line_start && ch == '#') {
            bred_c_advance_pos('#', &line, &col);
            i++;
            while (i < len && (text[i] == ' ' || text[i] == '\t')) {
                bred_c_advance_pos(text[i], &line, &col);
                i++;
            }
            size_t kw_s = i;
            while (i < len && bred_xref_is_c_ident_cont((unsigned char)text[i])) {
                bred_c_advance_pos(text[i], &line, &col);
                i++;
            }
            if (i - kw_s == 6u && memcmp(text + kw_s, "define", 6u) == 0) {
                while (i < len && (text[i] == ' ' || text[i] == '\t')) {
                    bred_c_advance_pos(text[i], &line, &col);
                    i++;
                }
                if (i < len && bred_xref_is_c_ident_start((unsigned char)text[i])) {
                    size_t m_s   = i;
                    size_t m_l   = line;
                    size_t m_col = col;
                    while (i < len && bred_xref_is_c_ident_cont((unsigned char)text[i])) {
                        bred_c_advance_pos(text[i], &line, &col);
                        i++;
                    }
                    bred_xref_push_def(
                        out_defs, out_count, out_cap, text + m_s, i - m_s, file, buf_name, m_l, m_col, BRED_SYM_MACRO);
                }
            }
            /* Skip remainder of preprocessor directive (including \ line continuations) */
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len && text[i + 1u] == '\n') {
                    bred_c_advance_pos('\\', &line, &col);
                    bred_c_advance_pos('\n', &line, &col);
                    i += 2u;
                    continue;
                }
                if (text[i] == '\n')
                    break;
                bred_c_advance_pos(text[i], &line, &col);
                i++;
            }
            at_line_start = false;
            continue;
        }

        at_line_start = false;

        if (ch == '{') {
            if (in_typedef && !typedef_brace && brace_depth == 0) {
                typedef_brace = true;
                typedef_depth = brace_depth;
            }
            brace_depth++;
            bred_c_advance_pos(ch, &line, &col);
            i++;
            continue;
        }
        if (ch == '}') {
            if (brace_depth > 0)
                brace_depth--;
            bred_c_advance_pos(ch, &line, &col);
            i++;
            if (in_typedef && typedef_brace && brace_depth == typedef_depth) {
                typedef_brace  = false;
                await_close_td = true;
                close_td_start = i;
            }
            continue;
        }
        if (ch == '(') {
            paren_depth++;
            bred_c_advance_pos(ch, &line, &col);
            i++;
            continue;
        }
        if (ch == ')') {
            if (paren_depth > 0)
                paren_depth--;
            bred_c_advance_pos(ch, &line, &col);
            i++;
            continue;
        }
        if (ch == ';') {
            if (in_typedef && brace_depth == 0) {
                const char* tname  = nullptr;
                size_t      tlen   = 0;
                size_t      toff   = 0;
                size_t      span_s = await_close_td ? close_td_start : typedef_start;
                if (bred_c_extract_typedef_name(text, span_s, i, &tname, &tlen, &toff)) {
                    size_t tl = 1;
                    size_t tc = 1;
                    for (size_t k = 0; k < toff; ++k)
                        bred_c_advance_pos(text[k], &tl, &tc);
                    bred_xref_push_def(
                        out_defs, out_count, out_cap, tname, tlen, file, buf_name, tl, tc, BRED_SYM_TYPEDEF);
                }
                in_typedef     = false;
                typedef_brace  = false;
                await_close_td = false;
            }
            bred_c_advance_pos(ch, &line, &col);
            i++;
            continue;
        }

        if (bred_xref_is_c_ident_start((unsigned char)ch)) {
            size_t id_s   = i;
            size_t id_l   = line;
            size_t id_col = col;
            while (i < len && bred_xref_is_c_ident_cont((unsigned char)text[i])) {
                bred_c_advance_pos(text[i], &line, &col);
                i++;
            }
            size_t id_len = i - id_s;

            if (brace_depth == 0 && paren_depth == 0) {
                if (id_len == 7u && memcmp(text + id_s, "typedef", 7u) == 0 && !in_typedef) {
                    in_typedef     = true;
                    typedef_start  = i;
                    typedef_brace  = false;
                    await_close_td = false;
                    continue;
                }

                bool is_struct = (id_len == 6u && memcmp(text + id_s, "struct", 6u) == 0);
                bool is_enum   = (id_len == 4u && memcmp(text + id_s, "enum", 4u) == 0);
                bool is_union  = (id_len == 5u && memcmp(text + id_s, "union", 5u) == 0);
                if (is_struct || is_enum || is_union) {
                    size_t l2 = line;
                    size_t c2 = col;
                    size_t j  = bred_c_skip_ws_and_comments(text, len, i, &l2, &c2);
                    if (j < len && bred_xref_is_c_ident_start((unsigned char)text[j])) {
                        size_t tag_s = j;
                        size_t tag_l = l2;
                        size_t tag_c = c2;
                        while (j < len && bred_xref_is_c_ident_cont((unsigned char)text[j])) {
                            bred_c_advance_pos(text[j], &l2, &c2);
                            j++;
                        }
                        size_t tag_len = j - tag_s;
                        size_t l3      = l2;
                        size_t c3      = c2;
                        size_t k       = bred_c_skip_ws_and_comments(text, len, j, &l3, &c3);
                        if (k < len && text[k] == '{') {
                            bred_xref_push_def(out_defs,
                                               out_count,
                                               out_cap,
                                               text + tag_s,
                                               tag_len,
                                               file,
                                               buf_name,
                                               tag_l,
                                               tag_c,
                                               is_enum ? BRED_SYM_ENUM : BRED_SYM_STRUCT);
                        }
                    }
                    continue;
                }

                if (!in_typedef && !bred_c_is_control_or_kw(text + id_s, id_len)) {
                    size_t l2 = line;
                    size_t c2 = col;
                    size_t j  = bred_c_skip_ws_and_comments(text, len, i, &l2, &c2);
                    if (j < len && text[j] == '(') {
                        int    pd = 1;
                        size_t k  = j + 1u;
                        while (k < len && pd > 0) {
                            if (text[k] == '(')
                                pd++;
                            else if (text[k] == ')')
                                pd--;
                            else if (text[k] == '"' || text[k] == '\'') {
                                char q = text[k++];
                                while (k < len) {
                                    if (text[k] == '\\' && k + 1u < len)
                                        k += 2u;
                                    else if (text[k] == q) {
                                        k++;
                                        break;
                                    } else
                                        k++;
                                }
                                continue;
                            } else if (k + 1u < len && text[k] == '/' && text[k + 1u] == '/') {
                                while (k < len && text[k] != '\n')
                                    k++;
                                continue;
                            } else if (k + 1u < len && text[k] == '/' && text[k + 1u] == '*') {
                                k += 2u;
                                while (k + 1u < len && !(text[k] == '*' && text[k + 1u] == '/'))
                                    k++;
                                if (k + 1u < len)
                                    k += 2u;
                                continue;
                            }
                            k++;
                        }
                        if (pd == 0) {
                            size_t dummy_l = 1, dummy_c = 1;
                            size_t after = bred_c_skip_ws_and_comments(text, len, k, &dummy_l, &dummy_c);
                            if (after < len && text[after] == '{') {
                                bred_xref_push_def(out_defs,
                                                   out_count,
                                                   out_cap,
                                                   text + id_s,
                                                   id_len,
                                                   file,
                                                   buf_name,
                                                   id_l,
                                                   id_col,
                                                   BRED_SYM_FUNC);
                            }
                        }
                    }
                }
            }
            continue;
        }

        bred_c_advance_pos(ch, &line, &col);
        i++;
    }
}

/* ── Scheme Indexer ────────────────────────────────────────────────────────── */

typedef struct {
    int    depth;
    int    elem_idx;
    bool   top_container;
    char   head[32];
    size_t head_line;
    size_t head_col;
} BredScmFrame;

static size_t bred_scm_skip_ws(const char* text, size_t len, size_t i, size_t* line, size_t* col) {
    while (i < len) {
        char ch = text[i];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            bred_c_advance_pos(ch, line, col);
            i++;
        } else if (ch == ';') {
            while (i < len && text[i] != '\n') {
                bred_c_advance_pos(text[i], line, col);
                i++;
            }
        } else if (i + 1u < len && ch == '#' && text[i + 1u] == '|') {
            int depth = 1;
            bred_c_advance_pos('#', line, col);
            bred_c_advance_pos('|', line, col);
            i += 2u;
            while (i < len && depth > 0) {
                if (i + 1u < len && text[i] == '#' && text[i + 1u] == '|') {
                    depth++;
                    bred_c_advance_pos('#', line, col);
                    bred_c_advance_pos('|', line, col);
                    i += 2u;
                } else if (i + 1u < len && text[i] == '|' && text[i + 1u] == '#') {
                    depth--;
                    bred_c_advance_pos('|', line, col);
                    bred_c_advance_pos('#', line, col);
                    i += 2u;
                } else {
                    bred_c_advance_pos(text[i], line, col);
                    i++;
                }
            }
        } else {
            break;
        }
    }
    return i;
}

static void
bred_scm_read_atom(const char* text, size_t len, size_t* io_i, size_t* line, size_t* col, char* out, size_t cap) {
    size_t i = *io_i;
    size_t n = 0;
    if (i < len && text[i] == '"') {
        bred_c_advance_pos('"', line, col);
        i++;
        while (i < len) {
            if (text[i] == '\\' && i + 1u < len) {
                bred_c_advance_pos(text[i], line, col);
                i++;
                if (n + 1u < cap)
                    out[n++] = text[i];
                bred_c_advance_pos(text[i], line, col);
                i++;
            } else if (text[i] == '"') {
                bred_c_advance_pos('"', line, col);
                i++;
                break;
            } else {
                if (n + 1u < cap)
                    out[n++] = text[i];
                bred_c_advance_pos(text[i], line, col);
                i++;
            }
        }
    } else {
        while (i < len && !bred_xref_is_scm_delim((unsigned char)text[i])) {
            if (n + 1u < cap)
                out[n++] = text[i];
            bred_c_advance_pos(text[i], line, col);
            i++;
        }
    }
    out[n] = '\0';
    *io_i  = i;
}

static size_t bred_scm_skip_datum(const char* text, size_t len, size_t i, size_t* line, size_t* col) {
    i = bred_scm_skip_ws(text, len, i, line, col);
    if (i >= len)
        return i;
    if (text[i] == '(' || text[i] == '[') {
        int depth = 1;
        bred_c_advance_pos(text[i], line, col);
        i++;
        while (i < len && depth > 0) {
            i = bred_scm_skip_ws(text, len, i, line, col);
            if (i >= len)
                break;
            if (text[i] == '(' || text[i] == '[') {
                depth++;
                bred_c_advance_pos(text[i], line, col);
                i++;
            } else if (text[i] == ')' || text[i] == ']') {
                depth--;
                bred_c_advance_pos(text[i], line, col);
                i++;
            } else if (text[i] == '"') {
                char tmp[8];
                bred_scm_read_atom(text, len, &i, line, col, tmp, sizeof(tmp));
            } else {
                bred_c_advance_pos(text[i], line, col);
                i++;
            }
        }
        return i;
    }
    if (text[i] == '"' || !bred_xref_is_scm_delim((unsigned char)text[i])) {
        char tmp[8];
        bred_scm_read_atom(text, len, &i, line, col, tmp, sizeof(tmp));
        return i;
    }
    bred_c_advance_pos(text[i], line, col);
    return i + 1u;
}

static void bred_xref_index_scheme(const char*     text,
                                   size_t          len,
                                   const char*     file,
                                   const char*     buf_name,
                                   BredSymbolDef** out_defs,
                                   size_t*         out_count,
                                   size_t*         out_cap) {
    size_t       line      = 1;
    size_t       col       = 1;
    BredScmFrame stack[64] = {};
    int          sp        = 0;

    size_t i = 0;
    while (i < len) {
        i = bred_scm_skip_ws(text, len, i, &line, &col);
        if (i >= len)
            break;

        char ch = text[i];
        if (ch == '\'' || ch == '`' || ch == ',') {
            bred_c_advance_pos(ch, &line, &col);
            i++;
            if (ch == ',' && i < len && text[i] == '@') {
                bred_c_advance_pos('@', &line, &col);
                i++;
            }
            continue;
        }
        if (i + 1u < len && ch == '#' && text[i + 1u] == '\\') {
            bred_c_advance_pos('#', &line, &col);
            bred_c_advance_pos('\\', &line, &col);
            i += 2u;
            if (i < len) {
                bred_c_advance_pos(text[i], &line, &col);
                i++;
                while (i < len && isalpha((unsigned char)text[i])) {
                    bred_c_advance_pos(text[i], &line, &col);
                    i++;
                }
            }
            continue;
        }
        if (ch == '(' || ch == '[') {
            bool container_here =
                (sp == 0) || (stack[sp - 1].top_container && (strcmp(stack[sp - 1].head, "define-library") == 0 ||
                                                              strcmp(stack[sp - 1].head, "begin") == 0 ||
                                                              strcmp(stack[sp - 1].head, "cond-expand") == 0));
            if (sp < 64) {
                int depth_val = sp;
                stack[sp++]   = (BredScmFrame){
                    .depth         = depth_val,
                    .elem_idx      = 0,
                    .top_container = container_here,
                };
            }
            bred_c_advance_pos(ch, &line, &col);
            i++;

            if (container_here) {
                i = bred_scm_skip_ws(text, len, i, &line, &col);
                if (i < len && text[i] != '(' && text[i] != ')' && text[i] != '[' && text[i] != ']') {
                    char head[64] = {};
                    bred_scm_read_atom(text, len, &i, &line, &col, head, sizeof(head));
                    if (sp > 0) {
                        bred_xref_copy(stack[sp - 1].head, sizeof(stack[sp - 1].head), head);
                        stack[sp - 1].elem_idx = 1;
                    }

                    bool is_def    = (strcmp(head, "define") == 0);
                    bool is_syntax = (strcmp(head, "define-syntax") == 0);
                    bool is_lib    = (strcmp(head, "define-library") == 0);
                    bool is_defcmd = (strcmp(head, "defcmd") == 0 || strcmp(head, "bred/define-command!") == 0);

                    if (is_def || is_syntax || is_defcmd) {
                        i = bred_scm_skip_ws(text, len, i, &line, &col);
                        while (i < len && (text[i] == '(' || text[i] == '[')) {
                            if (sp < 64) {
                                int depth_val = sp;
                                stack[sp++] =
                                    (BredScmFrame){.depth = depth_val, .elem_idx = 0, .top_container = false};
                            }
                            bred_c_advance_pos(text[i], &line, &col);
                            i++;
                            i = bred_scm_skip_ws(text, len, i, &line, &col);
                        }
                        if (i < len && text[i] != ')' && text[i] != ']') {
                            size_t sl        = line;
                            size_t sc        = col;
                            char   name[128] = {};
                            bred_scm_read_atom(text, len, &i, &line, &col, name, sizeof(name));
                            if (name[0]) {
                                BredSymKind k = is_syntax ? BRED_SYM_SCHEME_SYNTAX
                                                          : (is_defcmd ? BRED_SYM_SCHEME_CMD : BRED_SYM_SCHEME_DEF);
                                bred_xref_push_def(
                                    out_defs, out_count, out_cap, name, strlen(name), file, buf_name, sl, sc, k);
                            }
                        }
                    } else if (is_lib) {
                        i = bred_scm_skip_ws(text, len, i, &line, &col);
                        if (i < len && text[i] == '(') {
                            size_t sl       = line;
                            size_t sc       = col;
                            char   lib[128] = "(";
                            size_t lpos     = 1u;
                            bred_c_advance_pos('(', &line, &col);
                            i++;
                            bool first_part = true;
                            while (i < len) {
                                i = bred_scm_skip_ws(text, len, i, &line, &col);
                                if (i >= len)
                                    break;
                                if (text[i] == ')') {
                                    bred_c_advance_pos(')', &line, &col);
                                    i++;
                                    break;
                                }
                                char part[48] = {};
                                bred_scm_read_atom(text, len, &i, &line, &col, part, sizeof(part));
                                if (!part[0])
                                    break;
                                int w = snprintf(lib + lpos, sizeof(lib) - lpos, "%s%s", first_part ? "" : " ", part);
                                if (w > 0 && lpos + (size_t)w < sizeof(lib))
                                    lpos += (size_t)w;
                                first_part = false;
                            }
                            if (lpos + 1u < sizeof(lib)) {
                                lib[lpos++] = ')';
                                lib[lpos]   = '\0';
                            }
                            bred_xref_push_def(out_defs,
                                               out_count,
                                               out_cap,
                                               lib,
                                               strlen(lib),
                                               file,
                                               buf_name,
                                               sl,
                                               sc,
                                               BRED_SYM_SCHEME_LIB);
                        }
                    }
                }
            }
            continue;
        }
        if (ch == ')' || ch == ']') {
            if (sp > 0)
                sp--;
            bred_c_advance_pos(ch, &line, &col);
            i++;
            continue;
        }
        i = bred_scm_skip_datum(text, len, i, &line, &col);
    }
}

/* ── Daybreak Indexer ──────────────────────────────────────────────────────── */

static void bred_xref_index_daybreak(const char*     text,
                                     size_t          len,
                                     const char*     file,
                                     const char*     buf_name,
                                     BredSymbolDef** out_defs,
                                     size_t*         out_count,
                                     size_t*         out_cap) {
    size_t line = 1;
    size_t p    = 0;
    while (p < len) {
        const char* nl   = memchr(text + p, '\n', len - p);
        size_t      llen = nl ? (size_t)(nl - (text + p)) : (len - p);
        const char* ln   = text + p;
        size_t      c    = 0;
        while (c < llen && (ln[c] == ' ' || ln[c] == '\t'))
            c++;
        if (c < llen && ln[c] != '?') {
            bool is_fun =
                (c + 3u < llen && memcmp(ln + c, "fun", 3u) == 0 && (ln[c + 3u] == ' ' || ln[c + 3u] == '\t'));
            bool is_type =
                (c + 4u < llen && memcmp(ln + c, "type", 4u) == 0 && (ln[c + 4u] == ' ' || ln[c + 4u] == '\t'));
            if (is_fun || is_type) {
                size_t k = c + (is_fun ? 3u : 4u);
                while (k < llen && (ln[k] == ' ' || ln[k] == '\t'))
                    k++;
                if (k < llen && bred_xref_is_c_ident_start((unsigned char)ln[k])) {
                    size_t ns = k;
                    while (k < llen && bred_xref_is_c_ident_cont((unsigned char)ln[k]))
                        k++;
                    bred_xref_push_def(out_defs,
                                       out_count,
                                       out_cap,
                                       ln + ns,
                                       k - ns,
                                       file,
                                       buf_name,
                                       line,
                                       ns + 1u,
                                       is_fun ? BRED_SYM_DAYBREAK_FUN : BRED_SYM_DAYBREAK_TYPE);
                }
            }
        }
        if (!nl)
            break;
        p = (size_t)((nl - text) + 1);
        line++;
    }
}

/* ── Markdown Indexer ──────────────────────────────────────────────────────── */

static void bred_xref_index_markdown(const char*     text,
                                     size_t          len,
                                     const char*     file,
                                     const char*     buf_name,
                                     BredSymbolDef** out_defs,
                                     size_t*         out_count,
                                     size_t*         out_cap) {
    size_t line     = 1;
    bool   in_fence = false;
    bool   in_fm    = false;
    char   fm_char  = 0;
    size_t p        = 0;
    while (p < len) {
        const char* nl   = memchr(text + p, '\n', len - p);
        size_t      llen = nl ? (size_t)(nl - (text + p)) : (len - p);
        if (llen > 0 && text[p + llen - 1u] == '\r')
            llen--;
        const char* ln = text + p;
        size_t      c  = 0;
        while (c < llen && (ln[c] == ' ' || ln[c] == '\t'))
            c++;
        size_t te = llen;
        while (te > c && (ln[te - 1u] == ' ' || ln[te - 1u] == '\t'))
            te--;
        size_t tlen = te - c;

        if (line == 1u && tlen == 3u && (memcmp(ln + c, "---", 3u) == 0 || memcmp(ln + c, "+++", 3u) == 0)) {
            in_fm   = true;
            fm_char = ln[c];
        } else if (in_fm) {
            if (tlen == 3u &&
                ((fm_char == '-' && (memcmp(ln + c, "---", 3u) == 0 || memcmp(ln + c, "...", 3u) == 0)) ||
                 (fm_char == '+' && memcmp(ln + c, "+++", 3u) == 0))) {
                in_fm = false;
            }
        } else if (llen - c >= 3u && memcmp(ln + c, "```", 3u) == 0) {
            in_fence = !in_fence;
        } else if (!in_fence && c < llen && ln[c] == '#') {
            size_t hashes = 0;
            while (c + hashes < llen && ln[c + hashes] == '#')
                hashes++;
            if (hashes >= 1u && hashes <= 6u && c + hashes < llen &&
                (ln[c + hashes] == ' ' || ln[c + hashes] == '\t')) {
                size_t hs = c + hashes;
                while (hs < llen && (ln[hs] == ' ' || ln[hs] == '\t'))
                    hs++;
                size_t he = llen;
                while (he > hs && (ln[he - 1u] == ' ' || ln[he - 1u] == '\t' || ln[he - 1u] == '#'))
                    he--;
                while (he > hs && (ln[he - 1u] == ' ' || ln[he - 1u] == '\t'))
                    he--;
                if (he > hs) {
                    bred_xref_push_def(out_defs,
                                       out_count,
                                       out_cap,
                                       ln + hs,
                                       he - hs,
                                       file,
                                       buf_name,
                                       line,
                                       hs + 1u,
                                       BRED_SYM_HEADING);
                }
            }
        }
        if (!nl)
            break;
        p = (size_t)((nl - text) + 1);
        line++;
    }
}

bool bred_xref_index_text(BredMajorMode   mode,
                          const char*     text,
                          size_t          len,
                          const char*     file,
                          const char*     buf_name,
                          BredSymbolDef** out_defs,
                          size_t*         out_count,
                          size_t*         out_cap) {
    if (!text || !out_defs || !out_count || !out_cap)
        return false;
    switch (mode) {
    case BRED_MODE_C:
        bred_xref_index_c(text, len, file, buf_name, out_defs, out_count, out_cap);
        return true;
    case BRED_MODE_SCHEME:
        bred_xref_index_scheme(text, len, file, buf_name, out_defs, out_count, out_cap);
        return true;
    case BRED_MODE_DAYBREAK:
        bred_xref_index_daybreak(text, len, file, buf_name, out_defs, out_count, out_cap);
        return true;
    case BRED_MODE_MARKDOWN:
        bred_xref_index_markdown(text, len, file, buf_name, out_defs, out_count, out_cap);
        return true;
    default:
        return false;
    }
}

bool bred_xref_index_buffer(const BredBuffer* buf, BredSymbolDef** out_defs, size_t* out_count, size_t* out_cap) {
    if (!buf || !out_defs || !out_count || !out_cap)
        return false;
    size_t len  = 0;
    char*  text = bred_buffer_to_string(buf, &len);
    if (!text)
        return false;
    bool ok =
        bred_xref_index_text(bred_buffer_language(buf), text, len, buf->path, buf->name, out_defs, out_count, out_cap);
    free(text);
    return ok;
}

/* ── Navigation, Marker Stack & Selectors ──────────────────────────────────── */

static bool bred_xref_push_marker(BredEditor* ed, const BredBuffer* buf, const BredPane* ap) {
    if (!ed || !buf || !ap)
        return false;
    if (ed->xref_stack_len == ed->xref_stack_cap) {
        size_t next = ed->xref_stack_cap ? (ed->xref_stack_cap * 2u) : 16u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredXrefMarker))
            return false;
        BredXrefMarker* grown = realloc(ed->xref_stack, next * sizeof(BredXrefMarker));
        if (!grown)
            return false;
        ed->xref_stack     = grown;
        ed->xref_stack_cap = next;
    }
    BredXrefMarker* m = &ed->xref_stack[ed->xref_stack_len++];
    memset(m, 0, sizeof(*m));
    if (buf->path[0]) {
        if (!bred_project_normalize_path(buf->path, m->path, sizeof(m->path))) {
            bred_xref_copy(m->path, sizeof(m->path), buf->path);
        }
    }
    bred_xref_copy(m->buf_name, sizeof(m->buf_name), buf->name);
    m->line = ap->cursor_line;
    m->col  = ap->cursor_col;
    return true;
}

static size_t bred_xref_find_buf_by_path_or_name(const BredEditor* ed, const char* file, const char* buf_name) {
    if (!ed)
        return BRED_INVALID_IDX;
    if (file && *file) {
        char norm[BRED_PATH_CAP] = {};
        if (!bred_project_normalize_path(file, norm, sizeof(norm)))
            bred_xref_copy(norm, sizeof(norm), file);
        for (size_t i = 0; i < ed->buffer_count; ++i) {
            if (ed->buffers[i].path[0]) {
                char bnorm[BRED_PATH_CAP] = {};
                if (!bred_project_normalize_path(ed->buffers[i].path, bnorm, sizeof(bnorm)))
                    bred_xref_copy(bnorm, sizeof(bnorm), ed->buffers[i].path);
                if (strcmp(norm, bnorm) == 0)
                    return i;
            }
        }
    }
    if (buf_name && *buf_name) {
        return bred_editor_find_buffer(ed, buf_name);
    }
    return BRED_INVALID_IDX;
}

static bool bred_xref_jump_to_def(BredEditor* ed, const BredSymbolDef* def) {
    if (!ed || !def)
        return false;
    BredPane*   cur_ap  = bred_editor_active_pane(ed);
    BredBuffer* cur_buf = bred_editor_active_buffer(ed);
    bred_xref_push_marker(ed, cur_buf, cur_ap);

    size_t idx = bred_xref_find_buf_by_path_or_name(ed, def->file, def->buf_name);
    if (idx != BRED_INVALID_IDX) {
        bred_editor_switch_to_buffer_idx(ed, idx);
    } else if (def->file[0]) {
        idx = bred_editor_open_file(ed, def->file);
        if (idx == BRED_INVALID_IDX) {
            snprintf(ed->echo, sizeof(ed->echo), "Failed to open %.180s", def->file);
            ed->bell_triggered = true;
            return false;
        }
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Target buffer not found");
        ed->bell_triggered = true;
        return false;
    }

    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (buf && ap && buf->line_count > 0) {
        size_t l = def->line > 0 ? def->line - 1u : 0u;
        if (l >= buf->line_count)
            l = buf->line_count - 1u;
        size_t c = def->col > 0 ? def->col - 1u : 0u;
        if (c > buf->lines[l].len)
            c = buf->lines[l].len;
        buf->cursor_line          = l;
        buf->cursor_col           = c;
        buf->goal_col             = c;
        ap->cursor_line           = l;
        ap->cursor_col            = c;
        ap->goal_col              = c;
        ap->ensure_cursor_visible = true;
        bred_editor_load_pane_cursor(ed);
    }
    snprintf(ed->echo, sizeof(ed->echo), "%s -> %s:%zu", def->name, buf ? buf->name : "", def->line);
    return true;
}

typedef struct {
    const char* cur_file;
    const char* cur_buf;
} BredXrefSortCtx;

static BredXrefSortCtx g_xref_sort_ctx = {};

static int bred_xref_def_cmp(const void* a, const void* b) {
    const BredSymbolDef* da     = (const BredSymbolDef*)a;
    const BredSymbolDef* db     = (const BredSymbolDef*)b;
    bool                 a_here = (g_xref_sort_ctx.cur_file[0] && strcmp(da->file, g_xref_sort_ctx.cur_file) == 0) ||
                                  (!da->file[0] && strcmp(da->buf_name, g_xref_sort_ctx.cur_buf) == 0);
    bool                 b_here = (g_xref_sort_ctx.cur_file[0] && strcmp(db->file, g_xref_sort_ctx.cur_file) == 0) ||
                                  (!db->file[0] && strcmp(db->buf_name, g_xref_sort_ctx.cur_buf) == 0);
    if (a_here != b_here)
        return a_here ? -1 : 1;
    int fc = strcmp(da->file, db->file);
    if (fc != 0)
        return fc;
    int bc = strcmp(da->buf_name, db->buf_name);
    if (bc != 0)
        return bc;
    if (da->line != db->line)
        return da->line < db->line ? -1 : 1;
    return da->col < db->col ? -1 : (da->col > db->col ? 1 : 0);
}

static bool bred_xref_seen_path(char** seen, size_t count, const char* norm) {
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(seen[i], norm) == 0)
            return true;
    }
    return false;
}

static bool bred_xref_is_indexable_mode(BredMajorMode m) {
    return m == BRED_MODE_C || m == BRED_MODE_SCHEME || m == BRED_MODE_DAYBREAK || m == BRED_MODE_MARKDOWN;
}

static bool bred_xref_matches_symbol(const BredSymbolDef* d, const char* sym) {
    if (strcmp(d->name, sym) == 0)
        return true;
    if (d->kind == BRED_SYM_SCHEME_LIB) {
        size_t slen = strlen(sym);
        size_t dlen = strlen(d->name);
        if (dlen > slen + 2u && d->name[0] == '(' && d->name[dlen - 1u] == ')') {
            if (memcmp(d->name + 1u, sym, slen) == 0 && d->name[1u + slen] == ')')
                return true;
        }
    }
    return false;
}

void bred_xref_clear_selection(BredEditor* ed) {
    if (!ed)
        return;
    ed->xref_match_count     = 0;
    ed->xref_filtered_count  = 0;
    ed->imenu_count          = 0;
    ed->imenu_filtered_count = 0;
}

bool bred_xref_find_definitions(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf)
        return false;

    char sym[128] = {};
    if (!bred_xref_symbol_at_point(buf, ap->cursor_line, ap->cursor_col, sym, sizeof(sym))) {
        snprintf(ed->echo, sizeof(ed->echo), "No symbol at point");
        ed->bell_triggered = true;
        return false;
    }

    BredSymbolDef* all_defs  = nullptr;
    size_t         all_count = 0;
    size_t         all_cap   = 0;

    char** seen_paths = calloc(ed->buffer_count + 1u, sizeof(char*));
    size_t seen_count = 0;

    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const BredBuffer* b = &ed->buffers[i];
        if (b->kind != BRED_BUF_NORMAL || !bred_xref_is_indexable_mode(bred_buffer_language(b)))
            continue;
        char norm[BRED_PATH_CAP] = {};
        if (b->path[0]) {
            if (!bred_project_normalize_path(b->path, norm, sizeof(norm)))
                bred_xref_copy(norm, sizeof(norm), b->path);
            if (seen_paths) {
                char* dup = malloc(strlen(norm) + 1u);
                if (dup) {
                    memcpy(dup, norm, strlen(norm) + 1u);
                    seen_paths[seen_count++] = dup;
                }
            }
        }
        size_t blen = 0;
        char*  btxt = bred_buffer_to_string(b, &blen);
        if (btxt) {
            bred_xref_index_text(
                bred_buffer_language(b), btxt, blen, norm[0] ? norm : "", b->name, &all_defs, &all_count, &all_cap);
            free(btxt);
        }
    }

    char root[BRED_PATH_CAP] = {};
    if (bred_project_detect_root(ed, root, sizeof(root))) {
        char** files      = nullptr;
        size_t file_count = 0;
        if (bred_project_collect_files(root, &files, &file_count, BRED_XREF_MAX_FILES)) {
            for (size_t fi = 0; fi < file_count; ++fi) {
                BredMajorMode fm =
                    bred_mode_language(&ed->modes, bred_modes_detect(&ed->modes, files[fi], files[fi], nullptr, 0u));
                if (!bred_xref_is_indexable_mode(fm))
                    continue;
                char full[BRED_PATH_CAP] = {};
                char norm[BRED_PATH_CAP] = {};
                if (!bred_project_path_join(root, files[fi], full, sizeof(full)))
                    continue;
                if (!bred_project_normalize_path(full, norm, sizeof(norm)))
                    bred_xref_copy(norm, sizeof(norm), full);
                if (seen_paths && bred_xref_seen_path(seen_paths, seen_count, norm))
                    continue;

                struct stat st = {};
                if (stat(norm, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
                    st.st_size > (off_t)BRED_XREF_MAX_FILE_BYTES)
                    continue;

                size_t sz = (size_t)st.st_size;
                FILE*  fp = fopen(norm, "rb");
                if (!fp)
                    continue;
                char* data = malloc(sz + 1u);
                if (!data) {
                    fclose(fp);
                    continue;
                }
                size_t n = fread(data, 1u, sz, fp);
                fclose(fp);
                data[n] = '\0';
                if (n > 0 && memchr(data, '\0', n) == nullptr) {
                    const char* slash = strrchr(norm, '/');
                    bred_xref_index_text(
                        fm, data, n, norm, slash ? slash + 1 : files[fi], &all_defs, &all_count, &all_cap);
                }
                free(data);
            }
            bred_project_files_free(files, file_count);
        }
    }

    if (seen_paths) {
        for (size_t i = 0; i < seen_count; ++i)
            free(seen_paths[i]);
        free(seen_paths);
    }

    ed->xref_match_count = 0;
    for (size_t i = 0; i < all_count; ++i) {
        if (!bred_xref_matches_symbol(&all_defs[i], sym))
            continue;
        bool dup = false;
        for (size_t j = 0; j < ed->xref_match_count; ++j) {
            const BredSymbolDef* ex = &ed->xref_matches[j];
            if (ex->line == all_defs[i].line && strcmp(ex->file, all_defs[i].file) == 0 &&
                strcmp(ex->buf_name, all_defs[i].buf_name) == 0 && strcmp(ex->name, all_defs[i].name) == 0) {
                dup = true;
                break;
            }
        }
        if (dup)
            continue;
        if (ed->xref_match_count == ed->xref_match_cap) {
            size_t next = ed->xref_match_cap ? (ed->xref_match_cap * 2u) : 16u;
            if (next > (size_t)PTRDIFF_MAX / sizeof(BredSymbolDef))
                break;
            BredSymbolDef* grown = realloc(ed->xref_matches, next * sizeof(BredSymbolDef));
            if (!grown)
                break;
            ed->xref_matches   = grown;
            ed->xref_match_cap = next;
        }
        ed->xref_matches[ed->xref_match_count++] = all_defs[i];
    }
    free(all_defs);

    if (ed->xref_match_count == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No definition found for '%.120s'", sym);
        ed->bell_triggered = true;
        return false;
    }

    char cur_norm[BRED_PATH_CAP] = {};
    if (buf->path[0])
        bred_project_normalize_path(buf->path, cur_norm, sizeof(cur_norm));
    g_xref_sort_ctx.cur_file = cur_norm;
    g_xref_sort_ctx.cur_buf  = buf->name;
    if (ed->xref_match_count > 1u) {
        qsort(ed->xref_matches, ed->xref_match_count, sizeof(BredSymbolDef), bred_xref_def_cmp);
    }

    if (ed->xref_match_count == 1u) {
        BredSymbolDef sole = ed->xref_matches[0];
        bred_xref_clear_selection(ed);
        return bred_xref_jump_to_def(ed, &sole);
    }

    bred_minibuffer_open(ed, BRED_MINI_XREF_SELECT, "");
    bred_xref_update_candidates(ed);
    return true;
}

bool bred_xref_pop_marker(BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->xref_stack_len == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "Marker stack is empty");
        ed->bell_triggered = true;
        return false;
    }
    BredXrefMarker m   = ed->xref_stack[--ed->xref_stack_len];
    size_t         idx = bred_xref_find_buf_by_path_or_name(ed, m.path, m.buf_name);
    if (idx != BRED_INVALID_IDX) {
        bred_editor_switch_to_buffer_idx(ed, idx);
    } else if (m.path[0]) {
        idx = bred_editor_open_file(ed, m.path);
        if (idx == BRED_INVALID_IDX) {
            snprintf(ed->echo, sizeof(ed->echo), "Cannot reopen %.180s", m.path);
            ed->bell_triggered = true;
            return false;
        }
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Previous buffer no longer exists");
        ed->bell_triggered = true;
        return false;
    }

    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (buf && ap && buf->line_count > 0) {
        size_t l                  = m.line < buf->line_count ? m.line : (buf->line_count - 1u);
        size_t c                  = m.col <= buf->lines[l].len ? m.col : buf->lines[l].len;
        buf->cursor_line          = l;
        buf->cursor_col           = c;
        buf->goal_col             = c;
        ap->cursor_line           = l;
        ap->cursor_col            = c;
        ap->goal_col              = c;
        ap->ensure_cursor_visible = true;
        bred_editor_load_pane_cursor(ed);
    }
    snprintf(ed->echo, sizeof(ed->echo), "Returned to %.64s:%zu", buf ? buf->name : m.buf_name, m.line + 1u);
    return true;
}

typedef struct {
    size_t      idx;
    int         score;
    const char* label;
} BredPopupEntry;

static int bred_popup_cmp(const void* a, const void* b) {
    const BredPopupEntry* ea = (const BredPopupEntry*)a;
    const BredPopupEntry* eb = (const BredPopupEntry*)b;
    if (ea->score != eb->score)
        return eb->score > ea->score ? 1 : -1;
    return ea->idx < eb->idx ? -1 : (ea->idx > eb->idx ? 1 : 0);
}

static bool bred_ensure_size_t_cap(size_t** arr, size_t* cap, size_t need) {
    if (need <= *cap)
        return true;
    size_t next = *cap ? (*cap * 2u) : 32u;
    while (next < need)
        next *= 2u;
    if (next > (size_t)PTRDIFF_MAX / sizeof(size_t))
        return false;
    size_t* grown = realloc(*arr, next * sizeof(size_t));
    if (!grown)
        return false;
    *arr = grown;
    *cap = next;
    return true;
}

static void bred_format_xref_label(const BredEditor* ed, const BredSymbolDef* d, char* out, size_t cap) {
    const char* disp                = d->file[0] ? d->file : d->buf_name;
    char        root[BRED_PATH_CAP] = {};
    if (d->file[0] && bred_project_detect_root(ed, root, sizeof(root))) {
        size_t rlen = strlen(root);
        if (rlen > 0 && strncmp(d->file, root, rlen) == 0 && d->file[rlen] == '/') {
            disp = d->file + rlen + 1u;
        }
    }
    snprintf(out, cap, "%.140s:%zu [%s] %.80s", disp, d->line, bred_sym_kind_label(d->kind), d->name);
}

void bred_xref_update_candidates(BredEditor* ed) {
    if (!ed || ed->mini_mode != BRED_MINI_XREF_SELECT)
        return;
    bred_minibuffer_clear_candidates(ed);
    ed->xref_filtered_count = 0;
    if (ed->xref_match_count == 0)
        return;

    size_t          n       = ed->xref_match_count;
    BredPopupEntry* entries = calloc(n, sizeof(BredPopupEntry));
    char (*labels)[256]     = calloc(n, sizeof(*labels));
    if (!entries || !labels) {
        free(entries);
        free(labels);
        return;
    }

    size_t mcount = 0;
    for (size_t i = 0; i < n; ++i) {
        bred_format_xref_label(ed, &ed->xref_matches[i], labels[i], sizeof(labels[i]));
        int score = 0;
        if (!ed->mini_input[0] || bred_fuzzy_score(ed->mini_input, labels[i], &score)) {
            entries[mcount++] = (BredPopupEntry){.idx = i, .score = score, .label = labels[i]};
        }
    }
    if (ed->mini_input[0] && mcount > 1u)
        qsort(entries, mcount, sizeof(BredPopupEntry), bred_popup_cmp);

    size_t limit = mcount < BRED_XREF_CAND_LIMIT ? mcount : BRED_XREF_CAND_LIMIT;
    if (bred_ensure_size_t_cap(&ed->xref_filtered, &ed->xref_filtered_cap, limit)) {
        for (size_t i = 0; i < limit; ++i) {
            ed->xref_filtered[ed->xref_filtered_count++] = entries[i].idx;
            bred_minibuffer_push_candidate(ed, entries[i].label);
        }
    }
    free(entries);
    free(labels);
    ed->mini_cand_index  = 0;
    ed->mini_cand_cycled = false;
}

bool bred_xref_select_current(BredEditor* ed) {
    if (!ed || ed->xref_filtered_count == 0)
        return false;
    size_t ci  = ed->mini_cand_index < ed->xref_filtered_count ? ed->mini_cand_index : 0u;
    size_t idx = ed->xref_filtered[ci];
    if (idx >= ed->xref_match_count)
        return false;
    BredSymbolDef chosen = ed->xref_matches[idx];
    bred_xref_clear_selection(ed);
    return bred_xref_jump_to_def(ed, &chosen);
}

bool bred_imenu_open(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;

    ed->imenu_count = 0;
    bred_xref_index_buffer(buf, &ed->imenu_items, &ed->imenu_count, &ed->imenu_cap);
    if (ed->imenu_count == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No symbols found in %.64s", buf->name);
        ed->bell_triggered = true;
        return false;
    }

    bred_minibuffer_open(ed, BRED_MINI_IMENU, "");
    bred_imenu_update_candidates(ed);
    return true;
}

void bred_imenu_update_candidates(BredEditor* ed) {
    if (!ed || ed->mini_mode != BRED_MINI_IMENU)
        return;
    bred_minibuffer_clear_candidates(ed);
    ed->imenu_filtered_count = 0;
    if (ed->imenu_count == 0)
        return;

    size_t          n       = ed->imenu_count;
    BredPopupEntry* entries = calloc(n, sizeof(BredPopupEntry));
    char (*labels)[192]     = calloc(n, sizeof(*labels));
    if (!entries || !labels) {
        free(entries);
        free(labels);
        return;
    }

    size_t mcount = 0;
    for (size_t i = 0; i < n; ++i) {
        const BredSymbolDef* d = &ed->imenu_items[i];
        snprintf(labels[i], sizeof(labels[i]), "%.110s [%s] L%zu", d->name, bred_sym_kind_label(d->kind), d->line);
        int score = 0;
        if (!ed->mini_input[0] || bred_fuzzy_score(ed->mini_input, labels[i], &score)) {
            entries[mcount++] = (BredPopupEntry){.idx = i, .score = score, .label = labels[i]};
        }
    }
    if (ed->mini_input[0] && mcount > 1u)
        qsort(entries, mcount, sizeof(BredPopupEntry), bred_popup_cmp);

    size_t limit = mcount < BRED_XREF_CAND_LIMIT ? mcount : BRED_XREF_CAND_LIMIT;
    if (bred_ensure_size_t_cap(&ed->imenu_filtered, &ed->imenu_filtered_cap, limit)) {
        for (size_t i = 0; i < limit; ++i) {
            ed->imenu_filtered[ed->imenu_filtered_count++] = entries[i].idx;
            bred_minibuffer_push_candidate(ed, entries[i].label);
        }
    }
    free(entries);
    free(labels);
    ed->mini_cand_index  = 0;
    ed->mini_cand_cycled = false;
}

bool bred_imenu_select_current(BredEditor* ed) {
    if (!ed || ed->imenu_filtered_count == 0)
        return false;
    size_t ci  = ed->mini_cand_index < ed->imenu_filtered_count ? ed->mini_cand_index : 0u;
    size_t idx = ed->imenu_filtered[ci];
    if (idx >= ed->imenu_count)
        return false;
    BredSymbolDef chosen = ed->imenu_items[idx];
    bred_xref_clear_selection(ed);

    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || !ap || buf->line_count == 0)
        return false;
    size_t l = chosen.line > 0 ? chosen.line - 1u : 0u;
    if (l >= buf->line_count)
        l = buf->line_count - 1u;
    size_t c = chosen.col > 0 ? chosen.col - 1u : 0u;
    if (c > buf->lines[l].len)
        c = buf->lines[l].len;
    buf->cursor_line          = l;
    buf->cursor_col           = c;
    buf->goal_col             = c;
    ap->cursor_line           = l;
    ap->cursor_col            = c;
    ap->goal_col              = c;
    ap->ensure_cursor_visible = true;
    bred_editor_load_pane_cursor(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Imenu: %.96s (L%zu)", chosen.name, chosen.line);
    return true;
}

void bred_xref_free(BredEditor* ed) {
    if (!ed)
        return;
    free(ed->xref_stack);
    ed->xref_stack     = nullptr;
    ed->xref_stack_len = 0;
    ed->xref_stack_cap = 0;
    free(ed->xref_matches);
    ed->xref_matches     = nullptr;
    ed->xref_match_count = 0;
    ed->xref_match_cap   = 0;
    free(ed->xref_filtered);
    ed->xref_filtered       = nullptr;
    ed->xref_filtered_count = 0;
    ed->xref_filtered_cap   = 0;
    free(ed->imenu_items);
    ed->imenu_items = nullptr;
    ed->imenu_count = 0;
    ed->imenu_cap   = 0;
    free(ed->imenu_filtered);
    ed->imenu_filtered       = nullptr;
    ed->imenu_filtered_count = 0;
    ed->imenu_filtered_cap   = 0;
}
