#include <bred/bred_buffer.h>
#include <bred/bred_syntax.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static bool bred_streq_ci_syn(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool bred_has_suffix(const char* s, const char* suf) {
    if (!s || !suf)
        return false;
    size_t sl = strlen(s);
    size_t fl = strlen(suf);
    if (sl < fl)
        return false;
    return strcmp(s + (sl - fl), suf) == 0;
}

static const char* bred_basename(const char* s) {
    if (!s)
        return "";
    const char* slash = strrchr(s, '/');
    return slash ? slash + 1 : s;
}

BredMajorMode bred_mode_detect(const char* name, const char* path) {
    const char* target = (path && *path) ? path : (name ? name : "");
    const char* base   = bred_basename(target);
    if (name && (strcmp(name, "*scratch*") == 0 || strcmp(name, "*repl*") == 0 || strcmp(name, "*scheme-repl*") == 0))
        return BRED_MODE_SCHEME;
    if (strcmp(base, "BUILD") == 0 || strcmp(base, "BUILD.bazel") == 0 || strcmp(base, "MODULE.bazel") == 0 ||
        bred_has_suffix(target, ".bzl")) {
        return BRED_MODE_BAZEL;
    }
    if (bred_has_suffix(target, ".scm") || bred_has_suffix(target, ".ss") || bred_has_suffix(target, ".sld"))
        return BRED_MODE_SCHEME;
    if (bred_has_suffix(target, ".c") || bred_has_suffix(target, ".h"))
        return BRED_MODE_C;
    if (bred_has_suffix(target, ".day"))
        return BRED_MODE_DAYBREAK;
    if (bred_has_suffix(target, ".dron"))
        return BRED_MODE_DRON;
    if (bred_has_suffix(target, ".md") || bred_has_suffix(target, ".markdown"))
        return BRED_MODE_MARKDOWN;
    return BRED_MODE_FUNDAMENTAL;
}

const char* bred_mode_name(BredMajorMode mode) {
    switch (mode) {
    case BRED_MODE_SCHEME:
        return "Scheme";
    case BRED_MODE_C:
        return "C";
    case BRED_MODE_DAYBREAK:
        return "Daybreak";
    case BRED_MODE_DRON:
        return "DRON";
    case BRED_MODE_MARKDOWN:
        return "Markdown";
    case BRED_MODE_BAZEL:
        return "Bazel";
    default:
        return "Fundamental";
    }
}

bool bred_mode_from_name(const char* name, BredMajorMode* out) {
    if (!name || !out)
        return false;
    if (bred_streq_ci_syn(name, "scheme") || bred_streq_ci_syn(name, "lisp")) {
        *out = BRED_MODE_SCHEME;
        return true;
    }
    if (bred_streq_ci_syn(name, "c") || bred_streq_ci_syn(name, "c23")) {
        *out = BRED_MODE_C;
        return true;
    }
    if (bred_streq_ci_syn(name, "daybreak")) {
        *out = BRED_MODE_DAYBREAK;
        return true;
    }
    if (bred_streq_ci_syn(name, "dron")) {
        *out = BRED_MODE_DRON;
        return true;
    }
    if (bred_streq_ci_syn(name, "markdown") || bred_streq_ci_syn(name, "md")) {
        *out = BRED_MODE_MARKDOWN;
        return true;
    }
    if (bred_streq_ci_syn(name, "bazel") || bred_streq_ci_syn(name, "starlark")) {
        *out = BRED_MODE_BAZEL;
        return true;
    }
    if (bred_streq_ci_syn(name, "fundamental") || bred_streq_ci_syn(name, "text")) {
        *out = BRED_MODE_FUNDAMENTAL;
        return true;
    }
    return false;
}

const char* bred_mode_line_comment(BredMajorMode mode) {
    switch (mode) {
    case BRED_MODE_C:
        return "// ";
    case BRED_MODE_DAYBREAK:
        return "? ";
    case BRED_MODE_BAZEL:
        return "# ";
    case BRED_MODE_SCHEME:
    case BRED_MODE_DRON:
    default:
        return "; ";
    }
}

void bred_span_list_free(BredSpanList* list) {
    if (!list)
        return;
    free(list->items);
    list->items = nullptr;
    list->count = 0;
    list->cap   = 0;
}

static void bred_emit_span(BredSpanList* out, size_t start, size_t len, BredTokKind kind) {
    if (!out || len == 0)
        return;
    if (out->count > 0) {
        BredTokenSpan* prev = &out->items[out->count - 1u];
        if (prev->kind == kind && prev->start + prev->len == start) {
            prev->len += len;
            return;
        }
    }
    if (out->count == out->cap) {
        size_t         next  = out->cap ? out->cap * 2u : 32u;
        BredTokenSpan* grown = realloc(out->items, next * sizeof(BredTokenSpan));
        if (!grown)
            return;
        out->items = grown;
        out->cap   = next;
    }
    out->items[out->count++] = (BredTokenSpan){.start = start, .len = len, .kind = kind};
}

static bool bred_word_in_list(const char* s, size_t len, const char* const* words, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (strlen(words[i]) == len && memcmp(s, words[i], len) == 0)
            return true;
    }
    return false;
}

static bool bred_is_c_ident_start(unsigned char ch) {
    return isalpha(ch) || ch == '_';
}
static bool bred_is_c_ident_cont(unsigned char ch) {
    return isalnum(ch) || ch == '_';
}
static bool bred_is_scheme_delim(unsigned char ch) {
    return ch <= ' ' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '"' || ch == ';' || ch == '\'' ||
           ch == '`' || ch == ',';
}

static size_t bred_scan_number_c(const char* text, size_t len, size_t pos) {
    size_t i = pos;
    if (i + 1u < len && text[i] == '0' && (text[i + 1u] == 'x' || text[i + 1u] == 'X')) {
        i += 2u;
        while (i < len && isxdigit((unsigned char)text[i]))
            i++;
    } else if (i + 1u < len && text[i] == '0' && (text[i + 1u] == 'b' || text[i + 1u] == 'B')) {
        i += 2u;
        while (i < len && (text[i] == '0' || text[i] == '1'))
            i++;
    } else {
        while (i < len && (isdigit((unsigned char)text[i]) || text[i] == '.'))
            i++;
        if (i < len && (text[i] == 'e' || text[i] == 'E')) {
            i++;
            if (i < len && (text[i] == '+' || text[i] == '-'))
                i++;
            while (i < len && isdigit((unsigned char)text[i]))
                i++;
        }
    }
    while (i < len && (text[i] == 'u' || text[i] == 'U' || text[i] == 'l' || text[i] == 'L' || text[i] == 'f' ||
                       text[i] == 'F')) {
        i++;
    }
    return i - pos;
}

static void bred_tok_scheme(const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    static const char* const KWS[] = {
        "define", "lambda", "if",   "cond",   "else",          "let",          "let*",
        "letrec", "begin",  "set!", "quote",  "quasiquote",    "unquote",      "unquote-splicing",
        "and",    "or",     "when", "unless", "define-syntax", "syntax-rules",
    };
    static const char* const BUILTINS[] = {
        "+",
        "-",
        "*",
        "/",
        "=",
        "<",
        ">",
        "<=",
        ">=",
        "not",
        "zero?",
        "null?",
        "pair?",
        "procedure?",
        "equal?",
        "eq?",
        "eqv?",
        "cons",
        "car",
        "cdr",
        "list",
        "length",
        "list-ref",
        "quotient",
        "remainder",
        "modulo",
        "sin",
        "cos",
        "sqrt",
        "abs",
        "floor",
        "min",
        "max",
        "number->string",
        "string-length",
        "string-ref",
        "string-append",
        "char->integer",
    };

    size_t i = 0;
    while (i < len) {
        if (st->block_comment_depth > 0) {
            size_t start = i;
            while (i < len) {
                if (i + 1u < len && text[i] == '#' && text[i + 1u] == '|') {
                    st->block_comment_depth++;
                    i += 2u;
                } else if (i + 1u < len && text[i] == '|' && text[i + 1u] == '#') {
                    st->block_comment_depth--;
                    i += 2u;
                    if (st->block_comment_depth == 0)
                        break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_COMMENT);
            continue;
        }
        if (st->in_string) {
            size_t start = i;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len) {
                    i += 2u;
                } else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == ';') {
            bred_emit_span(out, i, len - i, BRED_TOK_COMMENT);
            break;
        }
        if (i + 1u < len && text[i] == '#' && text[i + 1u] == '|') {
            st->block_comment_depth = 1;
            size_t start            = i;
            i += 2u;
            while (i < len && st->block_comment_depth > 0) {
                if (i + 1u < len && text[i] == '#' && text[i + 1u] == '|') {
                    st->block_comment_depth++;
                    i += 2u;
                } else if (i + 1u < len && text[i] == '|' && text[i + 1u] == '#') {
                    st->block_comment_depth--;
                    i += 2u;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_COMMENT);
            continue;
        }
        if (text[i] == '"') {
            st->in_string = true;
            size_t start  = i++;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len) {
                    i += 2u;
                } else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (i + 1u < len && text[i] == '#' && text[i + 1u] == '\\') {
            size_t start = i;
            i += 2u;
            if (i < len) {
                i++;
                while (i < len && isalpha((unsigned char)text[i]))
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (i + 1u < len && text[i] == '#' && (text[i + 1u] == 't' || text[i + 1u] == 'f') &&
            (i + 2u == len || bred_is_scheme_delim((unsigned char)text[i + 2u]))) {
            bred_emit_span(out, i, 2u, BRED_TOK_CONSTANT);
            i += 2u;
            continue;
        }
        if (i + 1u < len && text[i] == '#' && text[i + 1u] == '(') {
            bred_emit_span(out, i, 2u, BRED_TOK_OPERATOR);
            i += 2u;
            continue;
        }
        if (text[i] == '(' || text[i] == ')' || text[i] == '[' || text[i] == ']' || text[i] == '\'' ||
            text[i] == '`' || text[i] == ',') {
            size_t n = (text[i] == ',' && i + 1u < len && text[i + 1u] == '@') ? 2u : 1u;
            bred_emit_span(out, i, n, BRED_TOK_OPERATOR);
            i += n;
            continue;
        }
        if (text[i] <= ' ') {
            size_t start = i;
            while (i < len && text[i] <= ' ')
                i++;
            bred_emit_span(out, start, i - start, BRED_TOK_DEFAULT);
            continue;
        }

        size_t start = i;
        while (i < len && !bred_is_scheme_delim((unsigned char)text[i]))
            i++;
        size_t wlen = i - start;

        bool is_num = false;
        if (wlen > 0) {
            size_t dpos = (text[start] == '-' || text[start] == '+') ? start + 1u : start;
            if (dpos < i && isdigit((unsigned char)text[dpos])) {
                is_num = true;
                for (size_t k = dpos; k < i; ++k) {
                    if (!isdigit((unsigned char)text[k]) && text[k] != '.') {
                        is_num = false;
                        break;
                    }
                }
            }
        }
        if (is_num) {
            bred_emit_span(out, start, wlen, BRED_TOK_NUMBER);
        } else if (bred_word_in_list(text + start, wlen, KWS, sizeof(KWS) / sizeof(KWS[0]))) {
            bred_emit_span(out, start, wlen, BRED_TOK_KEYWORD);
        } else if (bred_word_in_list(text + start, wlen, BUILTINS, sizeof(BUILTINS) / sizeof(BUILTINS[0])) ||
                   (wlen >= 3 && memcmp(text + start, "km/", 3) == 0) ||
                   (wlen >= 5 && memcmp(text + start, "bred/", 5) == 0)) {
            bred_emit_span(out, start, wlen, BRED_TOK_BUILTIN);
        } else if (text[start] == ':') {
            bred_emit_span(out, start, wlen, BRED_TOK_CONSTANT);
        } else {
            bred_emit_span(out, start, wlen, BRED_TOK_DEFAULT);
        }
    }
}

static void bred_tok_c(const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    static const char* const KWS[] = {
        "auto",     "break",  "case",      "const",   "continue", "default",       "do",       "else",
        "enum",     "extern", "for",       "goto",    "if",       "inline",        "register", "restrict",
        "return",   "sizeof", "static",    "struct",  "switch",   "typedef",       "typeof",   "union",
        "volatile", "while",  "constexpr", "alignas", "alignof",  "static_assert",
    };
    static const char* const TYPES[] = {
        "void",     "char",     "short",      "int",      "long",      "float",  "double",     "signed",
        "unsigned", "bool",     "size_t",     "ssize_t",  "ptrdiff_t", "int8_t", "int16_t",    "int32_t",
        "int64_t",  "uint8_t",  "uint16_t",   "uint32_t", "uint64_t",  "FILE",   "BredBuffer", "BredEditor",
        "BredPane", "KmEngine", "KmDrawList", "KmRect",   "KmColor",
    };
    static const char* const CONSTS[] = {"true", "false", "nullptr", "NULL", "EOF"};

    size_t i = 0;
    while (i < len) {
        if (st->in_preproc_cont) {
            bred_emit_span(out, i, len - i, BRED_TOK_PREPROC);
            size_t t = len;
            while (t > 0 && text[t - 1u] == '\r')
                t--;
            st->in_preproc_cont = (t > 0 && text[t - 1u] == '\\');
            break;
        }
        if (st->block_comment_depth > 0) {
            size_t start = i;
            while (i < len) {
                if (i + 1u < len && text[i] == '/' && text[i + 1u] == '*') {
                    st->block_comment_depth++;
                    i += 2u;
                } else if (i + 1u < len && text[i] == '*' && text[i + 1u] == '/') {
                    st->block_comment_depth--;
                    i += 2u;
                    if (st->block_comment_depth == 0)
                        break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_COMMENT);
            continue;
        }
        if (st->in_string) {
            size_t start = i;
            char   delim = st->string_delim ? st->string_delim : '"';
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len) {
                    i += 2u;
                } else if (text[i] == delim) {
                    i++;
                    st->in_string = false;
                    break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (i == 0 || (out->count == 1 && out->items[0].kind == BRED_TOK_DEFAULT)) {
            if (text[i] == '#') {
                bred_emit_span(out, i, len - i, BRED_TOK_PREPROC);
                size_t t = len;
                while (t > 0 && text[t - 1u] == '\r')
                    t--;
                st->in_preproc_cont = (t > 0 && text[t - 1u] == '\\');
                break;
            }
        }
        if (i + 1u < len && text[i] == '/' && text[i + 1u] == '/') {
            bred_emit_span(out, i, len - i, BRED_TOK_COMMENT);
            break;
        }
        if (i + 1u < len && text[i] == '/' && text[i + 1u] == '*') {
            size_t start            = i;
            st->block_comment_depth = 1;
            i += 2u;
            while (i < len && st->block_comment_depth > 0) {
                if (i + 1u < len && text[i] == '/' && text[i + 1u] == '*') {
                    st->block_comment_depth++;
                    i += 2u;
                } else if (i + 1u < len && text[i] == '*' && text[i + 1u] == '/') {
                    st->block_comment_depth--;
                    i += 2u;
                    if (st->block_comment_depth == 0)
                        break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_COMMENT);
            continue;
        }
        if (text[i] == '"' || text[i] == '\'') {
            char   delim     = text[i];
            size_t start     = i++;
            st->in_string    = true;
            st->string_delim = delim;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len) {
                    i += 2u;
                } else if (text[i] == delim) {
                    i++;
                    st->in_string = false;
                    break;
                } else {
                    i++;
                }
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (isdigit((unsigned char)text[i])) {
            size_t n = bred_scan_number_c(text, len, i);
            bred_emit_span(out, i, n, BRED_TOK_NUMBER);
            i += n;
            continue;
        }
        if (bred_is_c_ident_start((unsigned char)text[i])) {
            size_t start = i;
            while (i < len && bred_is_c_ident_cont((unsigned char)text[i]))
                i++;
            size_t wlen = i - start;
            if (bred_word_in_list(text + start, wlen, KWS, sizeof(KWS) / sizeof(KWS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_KEYWORD);
            } else if (bred_word_in_list(text + start, wlen, TYPES, sizeof(TYPES) / sizeof(TYPES[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_TYPE);
            } else if (bred_word_in_list(text + start, wlen, CONSTS, sizeof(CONSTS) / sizeof(CONSTS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_CONSTANT);
            } else {
                bred_emit_span(out, start, wlen, BRED_TOK_DEFAULT);
            }
            continue;
        }
        if (text[i] <= ' ') {
            size_t start = i;
            while (i < len && text[i] <= ' ')
                i++;
            bred_emit_span(out, start, i - start, BRED_TOK_DEFAULT);
            continue;
        }
        bred_emit_span(out, i, 1u, BRED_TOK_OPERATOR);
        i++;
    }
}

static void bred_tok_daybreak(const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    static const char* const KWS[] = {
        "fun",
        "do",
        "end",
        "let",
        "mut",
        "set",
        "type",
        "struct",
        "union",
        "enum",
        "is",
        "match",
        "new",
        "import",
        "importc",
        "return",
    };
    static const char* const TYPES[] = {
        "int",
        "i8",
        "i16",
        "i32",
        "i64",
        "u8",
        "u16",
        "u32",
        "u64",
        "f32",
        "f64",
        "bool",
        "str",
        "void",
    };
    static const char* const CONSTS[]   = {"true", "false"};
    static const char* const BUILTINS[] = {"print", "println", "len", "push"};

    size_t i = 0;
    while (i < len) {
        if (st->in_string) {
            size_t start = i;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len)
                    i += 2u;
                else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == '?' || (i == 0 && len >= 2 && text[0] == '#' && text[1] == '!')) {
            bred_emit_span(out, i, len - i, BRED_TOK_COMMENT);
            break;
        }
        if (text[i] == '"') {
            st->in_string = true;
            size_t start  = i++;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len)
                    i += 2u;
                else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (isdigit((unsigned char)text[i])) {
            size_t n = bred_scan_number_c(text, len, i);
            bred_emit_span(out, i, n, BRED_TOK_NUMBER);
            i += n;
            continue;
        }
        if (bred_is_c_ident_start((unsigned char)text[i])) {
            size_t start = i;
            while (i < len && bred_is_c_ident_cont((unsigned char)text[i]))
                i++;
            size_t wlen = i - start;
            if (bred_word_in_list(text + start, wlen, KWS, sizeof(KWS) / sizeof(KWS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_KEYWORD);
            } else if (bred_word_in_list(text + start, wlen, TYPES, sizeof(TYPES) / sizeof(TYPES[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_TYPE);
            } else if (bred_word_in_list(text + start, wlen, CONSTS, sizeof(CONSTS) / sizeof(CONSTS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_CONSTANT);
            } else if (bred_word_in_list(text + start, wlen, BUILTINS, sizeof(BUILTINS) / sizeof(BUILTINS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_BUILTIN);
            } else {
                bred_emit_span(out, start, wlen, BRED_TOK_DEFAULT);
            }
            continue;
        }
        if (i + 1u < len && ((text[i] == '<' && text[i + 1u] == '-') || (text[i] == '=' && text[i + 1u] == '>'))) {
            bred_emit_span(out, i, 2u, BRED_TOK_OPERATOR);
            i += 2u;
            continue;
        }
        if (text[i] <= ' ') {
            size_t start = i;
            while (i < len && text[i] <= ' ')
                i++;
            bred_emit_span(out, start, i - start, BRED_TOK_DEFAULT);
            continue;
        }
        bred_emit_span(out, i, 1u, BRED_TOK_OPERATOR);
        i++;
    }
}

static void bred_tok_dron(const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    size_t i = 0;
    while (i < len) {
        if (st->in_string) {
            size_t start = i;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len)
                    i += 2u;
                else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == ';') {
            bred_emit_span(out, i, len - i, BRED_TOK_COMMENT);
            break;
        }
        if (i + 2u < len && text[i] == '#' && text[i + 1u] == 'x' && text[i + 2u] == '"') {
            size_t start  = i;
            st->in_string = true;
            i += 3u;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len)
                    i += 2u;
                else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == '"') {
            st->in_string = true;
            size_t start  = i++;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len)
                    i += 2u;
                else if (text[i] == '"') {
                    i++;
                    st->in_string = false;
                    break;
                } else
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == ':' || text[i] == '@' || text[i] == '^') {
            BredTokKind kind =
                (text[i] == ':') ? BRED_TOK_KEYWORD : ((text[i] == '@') ? BRED_TOK_BUILTIN : BRED_TOK_TYPE);
            size_t start = i++;
            while (i < len && text[i] > ' ' && text[i] != '(' && text[i] != ')' && text[i] != '{' && text[i] != '}')
                i++;
            bred_emit_span(out, start, i - start, kind);
            continue;
        }
        if (text[i] == '(' || text[i] == ')' || text[i] == '{' || text[i] == '}') {
            bred_emit_span(out, i, 1u, BRED_TOK_OPERATOR);
            i++;
            continue;
        }
        if (text[i] <= ' ') {
            size_t start = i;
            while (i < len && text[i] <= ' ')
                i++;
            bred_emit_span(out, start, i - start, BRED_TOK_DEFAULT);
            continue;
        }
        size_t start = i;
        while (i < len && text[i] > ' ' && text[i] != '(' && text[i] != ')' && text[i] != '{' && text[i] != '}' &&
               text[i] != ';' && text[i] != '"') {
            i++;
        }
        size_t wlen = i - start;
        if ((wlen == 3 && memcmp(text + start, "nil", 3) == 0) ||
            (wlen == 2 && (memcmp(text + start, "#t", 2) == 0 || memcmp(text + start, "#f", 2) == 0))) {
            bred_emit_span(out, start, wlen, BRED_TOK_CONSTANT);
        } else if (isdigit((unsigned char)text[start]) || ((text[start] == '-' || text[start] == '+') && wlen > 1 &&
                                                           isdigit((unsigned char)text[start + 1u]))) {
            bred_emit_span(out, start, wlen, BRED_TOK_NUMBER);
        } else {
            bred_emit_span(out, start, wlen, BRED_TOK_DEFAULT);
        }
    }
}

static void bred_tok_markdown(const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    if (len >= 3 && strncmp(text, "```", 3) == 0) {
        st->in_code_fence = !st->in_code_fence;
        bred_emit_span(out, 0, len, BRED_TOK_COMMENT);
        return;
    }
    if (st->in_code_fence) {
        bred_emit_span(out, 0, len, BRED_TOK_STRING);
        return;
    }
    if (len > 0 && text[0] == '#') {
        bred_emit_span(out, 0, len, BRED_TOK_KEYWORD);
        return;
    }
    if (len > 0 && text[0] == '>') {
        bred_emit_span(out, 0, len, BRED_TOK_COMMENT);
        return;
    }
    size_t i = 0;
    if (len >= 2 && (text[0] == '-' || text[0] == '*' || text[0] == '+') && text[1] == ' ') {
        bred_emit_span(out, 0, 2u, BRED_TOK_OPERATOR);
        i = 2u;
    }
    while (i < len) {
        if (text[i] == '`') {
            size_t start = i++;
            while (i < len && text[i] != '`')
                i++;
            if (i < len)
                i++;
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (i + 1u < len && text[i] == '*' && text[i + 1u] == '*') {
            size_t start = i;
            i += 2u;
            while (i + 1u < len && !(text[i] == '*' && text[i + 1u] == '*'))
                i++;
            if (i + 1u < len)
                i += 2u;
            bred_emit_span(out, start, i - start, BRED_TOK_BUILTIN);
            continue;
        }
        size_t start = i++;
        while (i < len && text[i] != '`' && !(i + 1u < len && text[i] == '*' && text[i + 1u] == '*'))
            i++;
        bred_emit_span(out, start, i - start, BRED_TOK_DEFAULT);
    }
}

static void bred_tok_bazel(const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    static const char* const KWS[] = {
        "def",
        "if",
        "elif",
        "else",
        "for",
        "in",
        "return",
        "and",
        "or",
        "not",
        "load",
        "pass",
        "break",
        "continue",
    };
    static const char* const BUILTINS[] = {
        "cc_library",
        "cc_binary",
        "cc_test",
        "genrule",
        "glob",
        "select",
        "exports_files",
        "package",
        "module",
        "bazel_dep",
        "len",
        "range",
        "str",
    };
    static const char* const CONSTS[] = {"True", "False", "None"};

    size_t i = 0;
    while (i < len) {
        if (st->in_triple_quote) {
            size_t start = i;
            char   d     = st->string_delim ? st->string_delim : '"';
            while (i < len) {
                if (i + 2u < len && text[i] == d && text[i + 1u] == d && text[i + 2u] == d) {
                    i += 3u;
                    st->in_triple_quote = false;
                    break;
                }
                i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == '#') {
            bred_emit_span(out, i, len - i, BRED_TOK_COMMENT);
            break;
        }
        if (i + 2u < len && ((text[i] == '"' && text[i + 1u] == '"' && text[i + 2u] == '"') ||
                             (text[i] == '\'' && text[i + 1u] == '\'' && text[i + 2u] == '\''))) {
            char   d            = text[i];
            size_t start        = i;
            st->in_triple_quote = true;
            st->string_delim    = d;
            i += 3u;
            while (i < len) {
                if (i + 2u < len && text[i] == d && text[i + 1u] == d && text[i + 2u] == d) {
                    i += 3u;
                    st->in_triple_quote = false;
                    break;
                }
                i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (text[i] == '"' || text[i] == '\'') {
            char   d     = text[i];
            size_t start = i++;
            while (i < len) {
                if (text[i] == '\\' && i + 1u < len)
                    i += 2u;
                else if (text[i] == d) {
                    i++;
                    break;
                } else
                    i++;
            }
            bred_emit_span(out, start, i - start, BRED_TOK_STRING);
            continue;
        }
        if (isdigit((unsigned char)text[i])) {
            size_t n = bred_scan_number_c(text, len, i);
            bred_emit_span(out, i, n, BRED_TOK_NUMBER);
            i += n;
            continue;
        }
        if (bred_is_c_ident_start((unsigned char)text[i])) {
            size_t start = i;
            while (i < len && bred_is_c_ident_cont((unsigned char)text[i]))
                i++;
            size_t wlen = i - start;
            if (bred_word_in_list(text + start, wlen, KWS, sizeof(KWS) / sizeof(KWS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_KEYWORD);
            } else if (bred_word_in_list(text + start, wlen, BUILTINS, sizeof(BUILTINS) / sizeof(BUILTINS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_BUILTIN);
            } else if (bred_word_in_list(text + start, wlen, CONSTS, sizeof(CONSTS) / sizeof(CONSTS[0]))) {
                bred_emit_span(out, start, wlen, BRED_TOK_CONSTANT);
            } else {
                bred_emit_span(out, start, wlen, BRED_TOK_DEFAULT);
            }
            continue;
        }
        if (text[i] <= ' ') {
            size_t start = i;
            while (i < len && text[i] <= ' ')
                i++;
            bred_emit_span(out, start, i - start, BRED_TOK_DEFAULT);
            continue;
        }
        bred_emit_span(out, i, 1u, BRED_TOK_OPERATOR);
        i++;
    }
}

void bred_syntax_tokenize_line(
    BredMajorMode mode, const char* text, size_t len, BredLexState* state, BredSpanList* out) {
    if (out)
        out->count = 0;
    if (!text || len == 0 || !state)
        return;
    BredSpanList  dummy = {0};
    BredSpanList* dst   = out ? out : &dummy;

    switch (mode) {
    case BRED_MODE_SCHEME:
        bred_tok_scheme(text, len, state, dst);
        break;
    case BRED_MODE_C:
        bred_tok_c(text, len, state, dst);
        break;
    case BRED_MODE_DAYBREAK:
        bred_tok_daybreak(text, len, state, dst);
        break;
    case BRED_MODE_DRON:
        bred_tok_dron(text, len, state, dst);
        break;
    case BRED_MODE_MARKDOWN:
        bred_tok_markdown(text, len, state, dst);
        break;
    case BRED_MODE_BAZEL:
        bred_tok_bazel(text, len, state, dst);
        break;
    default:
        bred_emit_span(dst, 0, len, BRED_TOK_DEFAULT);
        break;
    }
    if (!out)
        bred_span_list_free(&dummy);
}

static bool bred_lex_state_eq(BredLexState a, BredLexState b) {
    return a.block_comment_depth == b.block_comment_depth && a.in_string == b.in_string &&
           a.string_delim == b.string_delim && a.in_triple_quote == b.in_triple_quote &&
           a.in_code_fence == b.in_code_fence && a.in_preproc_cont == b.in_preproc_cont;
}

void bred_syntax_cache_free(BredSyntaxCache* cache) {
    if (!cache)
        return;
    for (size_t i = 0; i < cache->count; ++i) {
        bred_span_list_free(&cache->lines[i].spans);
    }
    free(cache->lines);
    memset(cache, 0, sizeof(*cache));
}

static bool bred_syntax_cache_ensure_cap(BredSyntaxCache* cache, size_t need) {
    if (need <= cache->cap)
        return true;
    size_t next = cache->cap ? cache->cap : 64u;
    while (next < need)
        next *= 2u;
    BredCachedLine* grown = realloc(cache->lines, next * sizeof(BredCachedLine));
    if (!grown)
        return false;
    memset(&grown[cache->cap], 0, (next - cache->cap) * sizeof(BredCachedLine));
    cache->lines = grown;
    cache->cap   = next;
    return true;
}

void bred_syntax_cache_invalidate(BredBuffer* buf, size_t from_line, size_t to_line, ptrdiff_t line_delta) {
    if (!buf)
        return;
    BredSyntaxCache* c = &buf->syntax_cache;
    if (c->count == 0 || c->cached_mode != buf->mode) {
        bred_syntax_cache_free(c);
        return;
    }

    size_t old_count = c->count;
    size_t new_count = buf->line_count;
    if (line_delta < 0) {
        size_t del_cnt = (size_t)(-line_delta);
        size_t rem_s   = from_line + 1u;
        size_t rem_e   = rem_s + del_cnt;
        if (rem_e > old_count)
            rem_e = old_count;
        for (size_t i = rem_s; i < rem_e; ++i) {
            bred_span_list_free(&c->lines[i].spans);
            memset(&c->lines[i], 0, sizeof(c->lines[i]));
        }
        if (rem_e < old_count && rem_s < old_count) {
            memmove(&c->lines[rem_s], &c->lines[rem_e], (old_count - rem_e) * sizeof(BredCachedLine));
            size_t cleared = old_count - (rem_s + (old_count - rem_e));
            if (cleared > 0)
                memset(&c->lines[old_count - cleared], 0, cleared * sizeof(BredCachedLine));
        }
        c->count = new_count;
        if (c->lexed_end > from_line + 1u) {
            c->lexed_end = (c->lexed_end > del_cnt) ? (c->lexed_end - del_cnt) : 0u;
        }
    } else if (line_delta > 0) {
        size_t ins_cnt = (size_t)line_delta;
        if (!bred_syntax_cache_ensure_cap(c, new_count)) {
            bred_syntax_cache_free(c);
            return;
        }
        size_t ins_at = from_line + 1u;
        if (ins_at < old_count) {
            memmove(&c->lines[ins_at + ins_cnt], &c->lines[ins_at], (old_count - ins_at) * sizeof(BredCachedLine));
        }
        for (size_t i = ins_at; i < ins_at + ins_cnt && i < new_count; ++i) {
            memset(&c->lines[i], 0, sizeof(c->lines[i]));
        }
        c->count = new_count;
        if (c->lexed_end > ins_at) {
            c->lexed_end += ins_cnt;
        }
    } else if (new_count != old_count) {
        bred_syntax_cache_free(c);
        return;
    }

    size_t new_to = (line_delta >= 0) ? (to_line + (size_t)line_delta) : from_line;
    if (new_to >= new_count && new_count > 0)
        new_to = new_count - 1u;

    if (from_line < c->lexed_end) {
        if (!c->has_dirty) {
            c->dirty_from = from_line;
            c->dirty_to   = new_to;
            c->has_dirty  = true;
        } else {
            if (from_line < c->dirty_from)
                c->dirty_from = from_line;
            if (c->dirty_to < from_line)
                c->dirty_to = from_line;
            if (line_delta != 0 && c->dirty_to >= from_line) {
                ptrdiff_t shifted = (ptrdiff_t)c->dirty_to + line_delta;
                c->dirty_to       = shifted > 0 ? (size_t)shifted : 0u;
            }
            if (new_to > c->dirty_to)
                c->dirty_to = new_to;
        }
        if (c->dirty_to >= new_count && new_count > 0)
            c->dirty_to = new_count - 1u;
    }
    if (c->lexed_end > new_count)
        c->lexed_end = new_count;
}

void bred_syntax_cache_prepare(BredBuffer* buf, size_t up_to_line) {
    if (!buf || buf->line_count == 0)
        return;
    BredSyntaxCache* c = &buf->syntax_cache;
    if (c->cached_mode != buf->mode || c->count != buf->line_count) {
        bred_syntax_cache_free(c);
        if (!bred_syntax_cache_ensure_cap(c, buf->line_count))
            return;
        c->count       = buf->line_count;
        c->cached_mode = buf->mode;
        c->lexed_end   = 0;
        c->has_dirty   = false;
    }

    size_t target = up_to_line < buf->line_count ? up_to_line : (buf->line_count - 1u);
    if (!c->has_dirty && target < c->lexed_end)
        return;

    c->last_relexed_count = 0;
    size_t li             = c->has_dirty ? c->dirty_from : c->lexed_end;
    if (li > c->lexed_end)
        li = c->lexed_end;

    BredLexState st = {0};
    if (li > 0 && c->lines[li - 1u].valid)
        st = c->lines[li - 1u].end_state;

    while (li < buf->line_count) {
        if (!c->has_dirty && li > target)
            break;

        BredCachedLine* entry   = &c->lines[li];
        BredLexState    old_end = entry->end_state;
        bool            had_old = entry->has_prev_end;

        bred_syntax_tokenize_line(buf->mode, buf->lines[li].text, buf->lines[li].len, &st, &entry->spans);
        entry->end_state    = st;
        entry->valid        = true;
        entry->has_prev_end = true;
        c->last_relexed_count++;
        if (li + 1u > c->lexed_end)
            c->lexed_end = li + 1u;

        if (c->has_dirty && li >= c->dirty_to && had_old && bred_lex_state_eq(old_end, st)) {
            c->has_dirty = false;
            if (target < c->lexed_end)
                break;
            li = c->lexed_end;
            if (li > 0 && li <= buf->line_count && c->lines[li - 1u].valid)
                st = c->lines[li - 1u].end_state;
            continue;
        }
        li++;
    }
    if (c->has_dirty && li >= c->lexed_end) {
        c->has_dirty = false;
    }
}

const BredSpanList* bred_syntax_cache_get_line(BredBuffer* buf, size_t line_idx) {
    if (!buf || line_idx >= buf->line_count)
        return nullptr;
    bred_syntax_cache_prepare(buf, line_idx);
    if (line_idx < buf->syntax_cache.count && buf->syntax_cache.lines[line_idx].valid) {
        return &buf->syntax_cache.lines[line_idx].spans;
    }
    return nullptr;
}

BredTheme bred_theme_default(bool dark) {
    if (dark) {
        return (BredTheme){
            .bg                   = km_color_rgb(18, 20, 28),
            .bg_inactive          = km_color_rgb(15, 17, 24),
            .gutter_bg            = km_color_rgb(24, 27, 37),
            .gutter_fg            = km_color_rgb(98, 108, 130),
            .fg                   = km_color_rgb(228, 234, 244),
            .accent               = km_color_rgb(92, 184, 255),
            .cursor_bg            = km_color_rgb(255, 198, 92),
            .cursor_fg            = km_color_rgb(18, 20, 28),
            .modeline_active_bg   = km_color_rgb(44, 58, 84),
            .modeline_inactive_bg = km_color_rgb(30, 34, 46),
            .modeline_fg          = km_color_rgb(235, 240, 248),
            .border               = km_color_rgb(66, 76, 98),
            .comment_fg           = km_color_rgb(116, 152, 132),
            .keyword_fg           = km_color_rgb(198, 138, 255),
            .builtin_fg           = km_color_rgb(98, 184, 255),
            .type_fg              = km_color_rgb(110, 220, 198),
            .string_fg            = km_color_rgb(162, 214, 132),
            .number_fg            = km_color_rgb(245, 178, 112),
            .constant_fg          = km_color_rgb(255, 148, 168),
            .preproc_fg           = km_color_rgb(236, 156, 104),
            .operator_fg          = km_color_rgb(168, 182, 206),
            .paren_match_bg       = km_color_rgba(92, 184, 255, 96),
            .paren_mismatch_bg    = km_color_rgba(240, 78, 96, 140),
            .current_line_bg      = km_color_rgba(255, 255, 255, 14),
            .region_bg            = km_color_rgba(74, 128, 212, 115),
            .search_match_bg      = km_color_rgba(128, 168, 92, 110),
            .search_cur_bg        = km_color_rgba(255, 198, 92, 150),
            .scrollbar_bg         = km_color_rgb(24, 27, 37),
            .scrollbar_fg         = km_color_rgb(76, 88, 116),
            .diag_error_fg        = km_color_rgb(245, 92, 108),
            .diag_error_bg        = km_color_rgba(245, 92, 108, 34),
            .diag_warn_fg         = km_color_rgb(248, 196, 84),
            .diag_warn_bg         = km_color_rgba(248, 196, 84, 28),
            .diag_info_fg         = km_color_rgb(96, 192, 255),
            .diag_info_bg         = km_color_rgba(96, 192, 255, 24),
            .dbg_bp_fg            = km_color_rgb(236, 78, 88),
            .dbg_bp_disabled_fg   = km_color_rgb(122, 130, 148),
            .dbg_bp_cond_fg       = km_color_rgb(245, 184, 72),
            .dbg_pc_bg            = km_color_rgba(72, 136, 78, 72),
            .dbg_pc_fg            = km_color_rgb(112, 224, 128),
            .dbg_frame_bg         = km_color_rgba(92, 148, 220, 48),
            .dbg_changed_fg       = km_color_rgb(255, 196, 92),
        };
    }
    return (BredTheme){
        .bg                   = km_color_rgb(246, 247, 250),
        .bg_inactive          = km_color_rgb(236, 238, 243),
        .gutter_bg            = km_color_rgb(228, 232, 239),
        .gutter_fg            = km_color_rgb(120, 130, 148),
        .fg                   = km_color_rgb(28, 32, 42),
        .accent               = km_color_rgb(32, 108, 204),
        .cursor_bg            = km_color_rgb(224, 92, 64),
        .cursor_fg            = km_color_rgb(255, 255, 255),
        .modeline_active_bg   = km_color_rgb(64, 104, 164),
        .modeline_inactive_bg = km_color_rgb(198, 205, 218),
        .modeline_fg          = km_color_rgb(250, 252, 255),
        .border               = km_color_rgb(172, 180, 196),
        .comment_fg           = km_color_rgb(76, 128, 86),
        .keyword_fg           = km_color_rgb(138, 44, 178),
        .builtin_fg           = km_color_rgb(28, 102, 196),
        .type_fg              = km_color_rgb(16, 128, 128),
        .string_fg            = km_color_rgb(44, 132, 62),
        .number_fg            = km_color_rgb(184, 94, 24),
        .constant_fg          = km_color_rgb(188, 42, 74),
        .preproc_fg           = km_color_rgb(164, 82, 28),
        .operator_fg          = km_color_rgb(84, 94, 116),
        .paren_match_bg       = km_color_rgba(32, 108, 204, 72),
        .paren_mismatch_bg    = km_color_rgba(220, 56, 72, 110),
        .current_line_bg      = km_color_rgba(0, 0, 0, 12),
        .region_bg            = km_color_rgba(64, 128, 224, 80),
        .search_match_bg      = km_color_rgba(92, 172, 92, 85),
        .search_cur_bg        = km_color_rgba(240, 164, 48, 140),
        .scrollbar_bg         = km_color_rgb(228, 232, 239),
        .scrollbar_fg         = km_color_rgb(156, 168, 188),
        .diag_error_fg        = km_color_rgb(208, 42, 58),
        .diag_error_bg        = km_color_rgba(220, 56, 72, 26),
        .diag_warn_fg         = km_color_rgb(196, 128, 16),
        .diag_warn_bg         = km_color_rgba(214, 152, 24, 26),
        .diag_info_fg         = km_color_rgb(32, 118, 212),
        .diag_info_bg         = km_color_rgba(48, 128, 224, 22),
        .dbg_bp_fg            = km_color_rgb(212, 48, 56),
        .dbg_bp_disabled_fg   = km_color_rgb(138, 146, 160),
        .dbg_bp_cond_fg       = km_color_rgb(196, 124, 12),
        .dbg_pc_bg            = km_color_rgba(88, 188, 98, 60),
        .dbg_pc_fg            = km_color_rgb(32, 132, 48),
        .dbg_frame_bg         = km_color_rgba(52, 112, 198, 40),
        .dbg_changed_fg       = km_color_rgb(192, 108, 12),
    };
}

KmColor bred_theme_tok_color(const BredTheme* th, BredTokKind kind) {
    switch (kind) {
    case BRED_TOK_COMMENT:
        return th->comment_fg;
    case BRED_TOK_KEYWORD:
        return th->keyword_fg;
    case BRED_TOK_BUILTIN:
        return th->builtin_fg;
    case BRED_TOK_TYPE:
        return th->type_fg;
    case BRED_TOK_STRING:
        return th->string_fg;
    case BRED_TOK_NUMBER:
        return th->number_fg;
    case BRED_TOK_CONSTANT:
        return th->constant_fg;
    case BRED_TOK_PREPROC:
        return th->preproc_fg;
    case BRED_TOK_OPERATOR:
        return th->operator_fg;
    default:
        return th->fg;
    }
}

static bool bred_is_open_delim(char ch) {
    return ch == '(' || ch == '[' || ch == '{';
}
static bool bred_is_close_delim(char ch) {
    return ch == ')' || ch == ']' || ch == '}';
}
static char bred_matching_delim(char ch) {
    switch (ch) {
    case '(':
        return ')';
    case ')':
        return '(';
    case '[':
        return ']';
    case ']':
        return '[';
    case '{':
        return '}';
    case '}':
        return '{';
    default:
        return '\0';
    }
}

typedef struct {
    char   ch;
    size_t line;
    size_t col;
} BredParenEntry;

bool bred_syntax_find_matching_paren(const BredBuffer* buf,
                                     size_t            line,
                                     size_t            col,
                                     size_t*           out_src_line,
                                     size_t*           out_src_col,
                                     size_t*           out_dst_line,
                                     size_t*           out_dst_col,
                                     bool*             out_mismatch) {
    if (!buf || buf->line_count == 0 || line >= buf->line_count)
        return false;
    const BredLine* ln = &buf->lines[line];

    size_t sl   = line;
    size_t sc   = col;
    char   ch   = (col < ln->len) ? ln->text[col] : '\0';
    bool   have = bred_is_open_delim(ch) || bred_is_close_delim(ch);
    if (!have && col > 0 && col <= ln->len && bred_is_close_delim(ln->text[col - 1u])) {
        sc   = col - 1u;
        ch   = ln->text[sc];
        have = true;
    }
    if (!have)
        return false;

    BredParenEntry* stack = nullptr;
    size_t          sp    = 0;
    size_t          scap  = 0;

    bool   src_is_delim  = false;
    bool   found         = false;
    size_t dst_line      = sl;
    size_t dst_col       = sc;
    bool   tracking_open = false;
    size_t open_depth    = 0;

    for (size_t li = 0; li < buf->line_count && !found; ++li) {
        const BredLine*     cur       = &buf->lines[li];
        const BredSpanList* cached_sp = bred_syntax_cache_get_line((BredBuffer*)buf, li);
        if (!cached_sp)
            continue;
        for (size_t s = 0; s < cached_sp->count && !found; ++s) {
            BredTokenSpan span = cached_sp->items[s];
            if (span.kind != BRED_TOK_OPERATOR)
                continue;
            for (size_t c = span.start; c < span.start + span.len; ++c) {
                char d = cur->text[c];
                if (!bred_is_open_delim(d) && !bred_is_close_delim(d))
                    continue;
                if (li == sl && c == sc) {
                    src_is_delim = true;
                    if (bred_is_open_delim(d)) {
                        tracking_open = true;
                        open_depth    = 1;
                        continue;
                    }
                    char want = bred_matching_delim(d);
                    for (size_t k = sp; k > 0; --k) {
                        if (stack[k - 1u].ch == want) {
                            dst_line = stack[k - 1u].line;
                            dst_col  = stack[k - 1u].col;
                            found    = true;
                            break;
                        }
                    }
                    goto done;
                }
                if (tracking_open) {
                    if (d == ch) {
                        open_depth++;
                    } else if (d == bred_matching_delim(ch)) {
                        open_depth--;
                        if (open_depth == 0) {
                            dst_line = li;
                            dst_col  = c;
                            found    = true;
                            break;
                        }
                    }
                } else if (bred_is_open_delim(d)) {
                    if (sp == scap) {
                        size_t          next  = scap ? scap * 2u : 64u;
                        BredParenEntry* grown = realloc(stack, next * sizeof(BredParenEntry));
                        if (!grown)
                            goto done;
                        stack = grown;
                        scap  = next;
                    }
                    stack[sp++] = (BredParenEntry){.ch = d, .line = li, .col = c};
                } else if (sp > 0 && stack[sp - 1u].ch == bred_matching_delim(d)) {
                    sp--;
                }
            }
        }
    }

done:
    free(stack);
    if (!src_is_delim)
        return false;
    if (out_src_line)
        *out_src_line = sl;
    if (out_src_col)
        *out_src_col = sc;
    if (out_dst_line)
        *out_dst_line = dst_line;
    if (out_dst_col)
        *out_dst_col = dst_col;
    if (out_mismatch)
        *out_mismatch = !found;
    return true;
}
