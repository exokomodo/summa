#ifndef SUMMA_TEMPLATE_H
#define SUMMA_TEMPLATE_H

/*
 * summa/template/template.h — Mustache/Handlebars-lite HTML-safe template
 * engine with compiled AST, sections, partials, custom delimiters, and filters.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_TEMPLATE_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_TPL_OK = 0,
    SUMMA_TPL_ERR_INVALID_ARG,
    SUMMA_TPL_ERR_OOM,
    SUMMA_TPL_ERR_SYNTAX,
    SUMMA_TPL_ERR_UNCLOSED_SECTION,
    SUMMA_TPL_ERR_MISMATCHED_SECTION,
    SUMMA_TPL_ERR_UNKNOWN_FILTER,
    SUMMA_TPL_ERR_MISSING_VAR,
    SUMMA_TPL_ERR_DEPTH_LIMIT,
} SummaTplError;

typedef struct {
    size_t line;
    size_t col;
    char   message[128];
} SummaTplErrorInfo;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaTplBuffer;

typedef enum {
    SUMMA_TPL_NULL = 0,
    SUMMA_TPL_BOOL,
    SUMMA_TPL_INT,
    SUMMA_TPL_FLOAT,
    SUMMA_TPL_STRING,
    SUMMA_TPL_LIST,
    SUMMA_TPL_MAP,
} SummaTplValueType;

typedef struct SummaTplValue    SummaTplValue;
typedef struct SummaTplMapEntry SummaTplMapEntry;

struct SummaTplValue {
    SummaTplValueType type;
    union {
        bool    b;
        int64_t i;
        double  f;
        struct {
            char*  data;
            size_t len;
        } str;
        struct {
            SummaTplValue* items;
            size_t         len;
            size_t         cap;
        } list;
        struct {
            SummaTplMapEntry* entries;
            size_t            len;
            size_t            cap;
        } map;
    } as;
};

struct SummaTplMapEntry {
    char*         key;
    size_t        key_len;
    SummaTplValue val;
};

typedef struct SummaTpl SummaTpl;

typedef struct {
    const char* open_delim;
    const char* close_delim;
    bool        strip_standalone;
    size_t      max_depth;
} SummaTplCompileOptions;

typedef bool (*SummaTplFilterFn)(
    const char* in, size_t in_len, const char* arg, size_t arg_len, SummaTplBuffer* out, void* userdata);

typedef struct {
    const char*      name;
    SummaTplFilterFn fn;
    void*            userdata;
} SummaTplFilter;

typedef struct {
    char*     name;
    size_t    name_len;
    SummaTpl* tpl;
} SummaTplPartialEntry;

typedef struct {
    SummaTplPartialEntry* entries;
    size_t                len;
    size_t                cap;
} SummaTplPartials;

typedef struct {
    bool                    auto_escape;
    bool                    strict_vars;
    size_t                  max_depth;
    const SummaTplPartials* partials;
    const SummaTplFilter*   filters;
    size_t                  filter_count;
} SummaTplRenderOptions;

/* ── API ──────────────────────────────────────────────────────────────────── */

#define SUMMA_TPL_DEFAULT_MAX_DEPTH 64u

SummaTplCompileOptions summa_tpl_compile_options_default(void);
SummaTplRenderOptions  summa_tpl_render_options_default(void);

const char* summa_tpl_error_str(SummaTplError err);

void summa_tpl_buffer_free(SummaTplBuffer* buf);

SummaTplValue summa_tpl_null(void);
SummaTplValue summa_tpl_bool(bool b);
SummaTplValue summa_tpl_int(int64_t i);
SummaTplValue summa_tpl_float(double f);
SummaTplValue summa_tpl_string(const char* s, size_t len);
SummaTplValue summa_tpl_cstr(const char* s);
SummaTplValue summa_tpl_list(void);
SummaTplValue summa_tpl_map(void);
bool          summa_tpl_list_push(SummaTplValue* list, SummaTplValue item);
bool          summa_tpl_map_set(SummaTplValue* map, const char* key, size_t key_len, SummaTplValue val);
bool          summa_tpl_map_set_cstr(SummaTplValue* map, const char* key, SummaTplValue val);
void          summa_tpl_value_free(SummaTplValue* val);

void          summa_tpl_partials_init(SummaTplPartials* partials);
SummaTplError summa_tpl_partials_add(SummaTplPartials*             partials,
                                     const char*                   name,
                                     size_t                        name_len,
                                     const char*                   src,
                                     size_t                        src_len,
                                     const SummaTplCompileOptions* copts,
                                     SummaTplErrorInfo*            err_info);
void          summa_tpl_partials_free(SummaTplPartials* partials);

SummaTplError summa_tpl_compile(
    const char* src, size_t len, const SummaTplCompileOptions* opts, SummaTpl** out_tpl, SummaTplErrorInfo* err_info);
void summa_tpl_free(SummaTpl* tpl);

SummaTplError summa_tpl_render(const SummaTpl*              tpl,
                               const SummaTplValue*         root,
                               const SummaTplRenderOptions* opts,
                               SummaTplBuffer*              out,
                               SummaTplErrorInfo*           err_info);

SummaTplError summa_tpl_render_str(const char*                   src,
                                   size_t                        len,
                                   const SummaTplValue*          root,
                                   const SummaTplCompileOptions* copts,
                                   const SummaTplRenderOptions*  ropts,
                                   SummaTplBuffer*               out,
                                   SummaTplErrorInfo*            err_info);

bool summa_tpl_escape_html(const char* s, size_t len, SummaTplBuffer* out);

#endif /* SUMMA_TEMPLATE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TEMPLATE_IMPLEMENTATION
#ifndef SUMMA_TEMPLATE_IMPLEMENTATION_ONCE
#define SUMMA_TEMPLATE_IMPLEMENTATION_ONCE

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Defaults & Error Helpers ─────────────────────────────────────────────── */

SummaTplCompileOptions summa_tpl_compile_options_default(void) {
    return (SummaTplCompileOptions){
        .open_delim       = "{{",
        .close_delim      = "}}",
        .strip_standalone = true,
        .max_depth        = SUMMA_TPL_DEFAULT_MAX_DEPTH,
    };
}

SummaTplRenderOptions summa_tpl_render_options_default(void) {
    return (SummaTplRenderOptions){
        .auto_escape  = true,
        .strict_vars  = false,
        .max_depth    = SUMMA_TPL_DEFAULT_MAX_DEPTH,
        .partials     = nullptr,
        .filters      = nullptr,
        .filter_count = 0u,
    };
}

const char* summa_tpl_error_str(SummaTplError err) {
    switch (err) {
    case SUMMA_TPL_OK:
        return "ok";
    case SUMMA_TPL_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_TPL_ERR_OOM:
        return "out of memory";
    case SUMMA_TPL_ERR_SYNTAX:
        return "template syntax error";
    case SUMMA_TPL_ERR_UNCLOSED_SECTION:
        return "unclosed section";
    case SUMMA_TPL_ERR_MISMATCHED_SECTION:
        return "mismatched section closing tag";
    case SUMMA_TPL_ERR_UNKNOWN_FILTER:
        return "unknown filter";
    case SUMMA_TPL_ERR_MISSING_VAR:
        return "missing variable";
    case SUMMA_TPL_ERR_DEPTH_LIMIT:
        return "nesting depth limit exceeded";
    }
    return "unknown error";
}

static void summa_tpl__set_err(SummaTplErrorInfo* info, size_t line, size_t col, const char* fmt, ...) {
    if (!info) {
        return;
    }
    info->line = line;
    info->col  = col;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(info->message, sizeof(info->message), fmt, ap);
    va_end(ap);
}

/* ── Buffer & String Helpers ──────────────────────────────────────────────── */

static bool summa_tpl__buf_reserve(SummaTplBuffer* b, size_t extra) {
    if (extra > SIZE_MAX - b->len - 1u) {
        return false;
    }
    size_t need = b->len + extra + 1u;
    if (need <= b->cap) {
        return true;
    }
    size_t ncap = b->cap ? b->cap : 64u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    char* p = (char*)realloc(b->data, ncap);
    if (!p) {
        return false;
    }
    b->data = p;
    b->cap  = ncap;
    return true;
}

static bool summa_tpl__buf_append(SummaTplBuffer* b, const char* s, size_t n) {
    if (!summa_tpl__buf_reserve(b, n)) {
        return false;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_tpl__buf_append_cstr(SummaTplBuffer* b, const char* s) {
    return summa_tpl__buf_append(b, s, strlen(s));
}

static bool summa_tpl__buf_append_ch(SummaTplBuffer* b, char c) {
    return summa_tpl__buf_append(b, &c, 1u);
}

void summa_tpl_buffer_free(SummaTplBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    buf->data = nullptr;
    buf->len  = 0u;
    buf->cap  = 0u;
}

static char* summa_tpl__dup_n(const char* s, size_t n) {
    char* p = (char*)malloc(n + 1u);
    if (!p) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(p, s, n);
    }
    p[n] = '\0';
    return p;
}

static bool summa_tpl__is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

static bool summa_tpl__is_hws(char c) {
    return c == ' ' || c == '\t';
}

static char summa_tpl__ascii_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static char summa_tpl__ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static void summa_tpl__trim_span(const char** ptr, size_t* len) {
    const char* s = *ptr;
    size_t      n = *len;
    while (n > 0u && summa_tpl__is_ws(*s)) {
        ++s;
        --n;
    }
    while (n > 0u && summa_tpl__is_ws(s[n - 1u])) {
        --n;
    }
    *ptr = s;
    *len = n;
}

bool summa_tpl_escape_html(const char* s, size_t len, SummaTplBuffer* out) {
    if (!out || (!s && len > 0u)) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        switch (s[i]) {
        case '&':
            if (!summa_tpl__buf_append_cstr(out, "&amp;")) {
                return false;
            }
            break;
        case '<':
            if (!summa_tpl__buf_append_cstr(out, "&lt;")) {
                return false;
            }
            break;
        case '>':
            if (!summa_tpl__buf_append_cstr(out, "&gt;")) {
                return false;
            }
            break;
        case '"':
            if (!summa_tpl__buf_append_cstr(out, "&quot;")) {
                return false;
            }
            break;
        case '\'':
            if (!summa_tpl__buf_append_cstr(out, "&#39;")) {
                return false;
            }
            break;
        default:
            if (!summa_tpl__buf_append_ch(out, s[i])) {
                return false;
            }
            break;
        }
    }
    if (!out->data && !summa_tpl__buf_append(out, "", 0u)) {
        return false;
    }
    return true;
}

/* ── Value Model ──────────────────────────────────────────────────────────── */

SummaTplValue summa_tpl_null(void) {
    return (SummaTplValue){.type = SUMMA_TPL_NULL};
}

SummaTplValue summa_tpl_bool(bool b) {
    return (SummaTplValue){.type = SUMMA_TPL_BOOL, .as.b = b};
}

SummaTplValue summa_tpl_int(int64_t i) {
    return (SummaTplValue){.type = SUMMA_TPL_INT, .as.i = i};
}

SummaTplValue summa_tpl_float(double f) {
    return (SummaTplValue){.type = SUMMA_TPL_FLOAT, .as.f = f};
}

SummaTplValue summa_tpl_string(const char* s, size_t len) {
    char* copy = summa_tpl__dup_n(s ? s : "", len);
    if (!copy) {
        return summa_tpl_null();
    }
    return (SummaTplValue){.type = SUMMA_TPL_STRING, .as.str = {.data = copy, .len = len}};
}

SummaTplValue summa_tpl_cstr(const char* s) {
    return summa_tpl_string(s ? s : "", s ? strlen(s) : 0u);
}

SummaTplValue summa_tpl_list(void) {
    return (SummaTplValue){.type = SUMMA_TPL_LIST};
}

SummaTplValue summa_tpl_map(void) {
    return (SummaTplValue){.type = SUMMA_TPL_MAP};
}

bool summa_tpl_list_push(SummaTplValue* list, SummaTplValue item) {
    if (!list || list->type != SUMMA_TPL_LIST) {
        return false;
    }
    if (list->as.list.len == list->as.list.cap) {
        size_t ncap = list->as.list.cap ? list->as.list.cap * 2u : 8u;
        if (ncap < list->as.list.cap || ncap > SIZE_MAX / sizeof(SummaTplValue)) {
            return false;
        }
        SummaTplValue* arr = (SummaTplValue*)realloc(list->as.list.items, ncap * sizeof(SummaTplValue));
        if (!arr) {
            return false;
        }
        list->as.list.items = arr;
        list->as.list.cap   = ncap;
    }
    list->as.list.items[list->as.list.len++] = item;
    return true;
}

bool summa_tpl_map_set(SummaTplValue* map, const char* key, size_t key_len, SummaTplValue val) {
    if (!map || map->type != SUMMA_TPL_MAP || (!key && key_len > 0u)) {
        return false;
    }
    for (size_t i = 0u; i < map->as.map.len; ++i) {
        SummaTplMapEntry* e = &map->as.map.entries[i];
        if (e->key_len == key_len && (key_len == 0u || memcmp(e->key, key, key_len) == 0)) {
            summa_tpl_value_free(&e->val);
            e->val = val;
            return true;
        }
    }
    if (map->as.map.len == map->as.map.cap) {
        size_t ncap = map->as.map.cap ? map->as.map.cap * 2u : 8u;
        if (ncap < map->as.map.cap || ncap > SIZE_MAX / sizeof(SummaTplMapEntry)) {
            return false;
        }
        SummaTplMapEntry* arr = (SummaTplMapEntry*)realloc(map->as.map.entries, ncap * sizeof(SummaTplMapEntry));
        if (!arr) {
            return false;
        }
        map->as.map.entries = arr;
        map->as.map.cap     = ncap;
    }
    char* kcopy = summa_tpl__dup_n(key ? key : "", key_len);
    if (!kcopy) {
        return false;
    }
    map->as.map.entries[map->as.map.len++] = (SummaTplMapEntry){
        .key     = kcopy,
        .key_len = key_len,
        .val     = val,
    };
    return true;
}

bool summa_tpl_map_set_cstr(SummaTplValue* map, const char* key, SummaTplValue val) {
    return key ? summa_tpl_map_set(map, key, strlen(key), val) : false;
}

void summa_tpl_value_free(SummaTplValue* val) {
    if (!val) {
        return;
    }
    switch (val->type) {
    case SUMMA_TPL_STRING:
        free(val->as.str.data);
        break;
    case SUMMA_TPL_LIST:
        for (size_t i = 0u; i < val->as.list.len; ++i) {
            summa_tpl_value_free(&val->as.list.items[i]);
        }
        free(val->as.list.items);
        break;
    case SUMMA_TPL_MAP:
        for (size_t i = 0u; i < val->as.map.len; ++i) {
            free(val->as.map.entries[i].key);
            summa_tpl_value_free(&val->as.map.entries[i].val);
        }
        free(val->as.map.entries);
        break;
    default:
        break;
    }
    *val = summa_tpl_null();
}

static bool summa_tpl__is_truthy(const SummaTplValue* v) {
    if (!v) {
        return false;
    }
    switch (v->type) {
    case SUMMA_TPL_NULL:
        return false;
    case SUMMA_TPL_BOOL:
        return v->as.b;
    case SUMMA_TPL_INT:
        return v->as.i != 0;
    case SUMMA_TPL_FLOAT:
        return v->as.f != 0.0;
    case SUMMA_TPL_STRING:
        return v->as.str.len > 0u;
    case SUMMA_TPL_LIST:
        return v->as.list.len > 0u;
    case SUMMA_TPL_MAP:
        return true;
    }
    return false;
}

/* ── AST Types ────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_TPL_NODE_LITERAL = 0,
    SUMMA_TPL_NODE_VAR,
    SUMMA_TPL_NODE_SECTION,
    SUMMA_TPL_NODE_INVERTED,
    SUMMA_TPL_NODE_PARTIAL,
} SummaTplNodeKind;

typedef struct {
    char*  name;
    size_t name_len;
    char*  arg;
    size_t arg_len;
    bool   has_arg;
} SummaTplFilterCall;

typedef struct SummaTplNode SummaTplNode;

typedef struct {
    SummaTplNode* items;
    size_t        len;
    size_t        cap;
} SummaTplNodeList;

struct SummaTplNode {
    SummaTplNodeKind    kind;
    char*               text;
    size_t              text_len;
    char*               indent;
    size_t              indent_len;
    bool                unescaped;
    SummaTplFilterCall* filters;
    size_t              filter_count;
    SummaTplNodeList    children;
    size_t              line;
    size_t              col;
};

struct SummaTpl {
    SummaTplNodeList root;
};

static void summa_tpl__node_list_free(SummaTplNodeList* list);

static void summa_tpl__node_free(SummaTplNode* n) {
    free(n->text);
    free(n->indent);
    for (size_t i = 0u; i < n->filter_count; ++i) {
        free(n->filters[i].name);
        free(n->filters[i].arg);
    }
    free(n->filters);
    summa_tpl__node_list_free(&n->children);
    memset(n, 0, sizeof(*n));
}

static void summa_tpl__node_list_free(SummaTplNodeList* list) {
    for (size_t i = 0u; i < list->len; ++i) {
        summa_tpl__node_free(&list->items[i]);
    }
    free(list->items);
    list->items = nullptr;
    list->len   = 0u;
    list->cap   = 0u;
}

static SummaTplNode* summa_tpl__node_list_push(SummaTplNodeList* list, SummaTplNode node) {
    if (list->len == list->cap) {
        size_t ncap = list->cap ? list->cap * 2u : 8u;
        if (ncap < list->cap || ncap > SIZE_MAX / sizeof(SummaTplNode)) {
            return nullptr;
        }
        SummaTplNode* arr = (SummaTplNode*)realloc(list->items, ncap * sizeof(SummaTplNode));
        if (!arr) {
            return nullptr;
        }
        list->items = arr;
        list->cap   = ncap;
    }
    list->items[list->len] = node;
    return &list->items[list->len++];
}

void summa_tpl_free(SummaTpl* tpl) {
    if (!tpl) {
        return;
    }
    summa_tpl__node_list_free(&tpl->root);
    free(tpl);
}

/* ── Expression & Filter Parsing ──────────────────────────────────────────── */

static bool summa_tpl__parse_filter_call(const char* s, size_t len, SummaTplFilterCall* out) {
    *out = (SummaTplFilterCall){0};
    summa_tpl__trim_span(&s, &len);
    if (len == 0u) {
        return false;
    }
    size_t colon = SIZE_MAX;
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == ':') {
            colon = i;
            break;
        }
    }
    const char* name_p   = s;
    size_t      name_len = (colon == SIZE_MAX) ? len : colon;
    summa_tpl__trim_span(&name_p, &name_len);
    if (name_len == 0u) {
        return false;
    }
    out->name = summa_tpl__dup_n(name_p, name_len);
    if (!out->name) {
        return false;
    }
    out->name_len = name_len;

    if (colon != SIZE_MAX) {
        const char* arg_p   = s + colon + 1u;
        size_t      arg_len = len - (colon + 1u);
        summa_tpl__trim_span(&arg_p, &arg_len);
        out->has_arg = true;
        if (arg_len >= 2u && (arg_p[0] == '"' || arg_p[0] == '\'')) {
            char           q   = arg_p[0];
            SummaTplBuffer buf = {0};
            bool           ok  = true;
            size_t         i   = 1u;
            while (i < arg_len && arg_p[i] != q) {
                if (arg_p[i] == '\\' && i + 1u < arg_len) {
                    ++i;
                    char esc = arg_p[i];
                    if (esc == 'n') {
                        esc = '\n';
                    } else if (esc == 't') {
                        esc = '\t';
                    } else if (esc == 'r') {
                        esc = '\r';
                    }
                    ok = summa_tpl__buf_append_ch(&buf, esc);
                } else {
                    ok = summa_tpl__buf_append_ch(&buf, arg_p[i]);
                }
                if (!ok) {
                    summa_tpl_buffer_free(&buf);
                    free(out->name);
                    *out = (SummaTplFilterCall){0};
                    return false;
                }
                ++i;
            }
            if (i >= arg_len || arg_p[i] != q || i + 1u != arg_len) {
                summa_tpl_buffer_free(&buf);
                free(out->name);
                *out = (SummaTplFilterCall){0};
                return false;
            }
            if (!buf.data && !summa_tpl__buf_append(&buf, "", 0u)) {
                free(out->name);
                *out = (SummaTplFilterCall){0};
                return false;
            }
            out->arg     = buf.data;
            out->arg_len = buf.len;
        } else {
            out->arg = summa_tpl__dup_n(arg_p, arg_len);
            if (!out->arg) {
                free(out->name);
                *out = (SummaTplFilterCall){0};
                return false;
            }
            out->arg_len = arg_len;
        }
    }
    return true;
}

static SummaTplError summa_tpl__parse_var_expr(const char*          expr,
                                               size_t               len,
                                               char**               out_path,
                                               size_t*              out_path_len,
                                               SummaTplFilterCall** out_filters,
                                               size_t*              out_filter_count,
                                               size_t               line,
                                               size_t               col,
                                               SummaTplErrorInfo*   err_info) {
    *out_path         = nullptr;
    *out_path_len     = 0u;
    *out_filters      = nullptr;
    *out_filter_count = 0u;

    summa_tpl__trim_span(&expr, &len);
    if (len == 0u) {
        summa_tpl__set_err(err_info, line, col, "empty variable expression");
        return SUMMA_TPL_ERR_SYNTAX;
    }

    size_t              cap     = 0u;
    size_t              count   = 0u;
    SummaTplFilterCall* filters = nullptr;

    size_t start   = 0u;
    bool   in_q    = false;
    char   qch     = '\0';
    bool   is_path = true;

    for (size_t i = 0u; i <= len; ++i) {
        bool split = (i == len);
        if (i < len) {
            char c = expr[i];
            if (in_q) {
                if (c == '\\' && i + 1u < len) {
                    ++i;
                    continue;
                }
                if (c == qch) {
                    in_q = false;
                }
            } else {
                if (c == '"' || c == '\'') {
                    in_q = true;
                    qch  = c;
                } else if (c == '|') {
                    split = true;
                }
            }
        }
        if (split) {
            if (in_q) {
                summa_tpl__set_err(err_info, line, col, "unterminated quote in filter expression");
                goto syntax_fail;
            }
            const char* seg     = expr + start;
            size_t      seg_len = i - start;
            summa_tpl__trim_span(&seg, &seg_len);
            if (is_path) {
                if (seg_len == 0u) {
                    summa_tpl__set_err(err_info, line, col, "empty path before '|'");
                    goto syntax_fail;
                }
                *out_path = summa_tpl__dup_n(seg, seg_len);
                if (!*out_path) {
                    goto oom_fail;
                }
                *out_path_len = seg_len;
                is_path       = false;
            } else {
                SummaTplFilterCall fc = {0};
                if (!summa_tpl__parse_filter_call(seg, seg_len, &fc)) {
                    summa_tpl__set_err(err_info, line, col, "invalid filter expression");
                    goto syntax_fail;
                }
                if (count == cap) {
                    size_t              ncap = cap ? cap * 2u : 4u;
                    SummaTplFilterCall* tmp = (SummaTplFilterCall*)realloc(filters, ncap * sizeof(SummaTplFilterCall));
                    if (!tmp) {
                        free(fc.name);
                        free(fc.arg);
                        goto oom_fail;
                    }
                    filters = tmp;
                    cap     = ncap;
                }
                filters[count++] = fc;
            }
            start = i + 1u;
        }
    }
    *out_filters      = filters;
    *out_filter_count = count;
    return SUMMA_TPL_OK;

syntax_fail:
    free(*out_path);
    *out_path     = nullptr;
    *out_path_len = 0u;
    for (size_t i = 0u; i < count; ++i) {
        free(filters[i].name);
        free(filters[i].arg);
    }
    free(filters);
    return SUMMA_TPL_ERR_SYNTAX;

oom_fail:
    free(*out_path);
    *out_path     = nullptr;
    *out_path_len = 0u;
    for (size_t i = 0u; i < count; ++i) {
        free(filters[i].name);
        free(filters[i].arg);
    }
    free(filters);
    return SUMMA_TPL_ERR_OOM;
}

/* ── Compiler ─────────────────────────────────────────────────────────────── */

typedef struct {
    SummaTplNodeList* list;
    char*             name;
    size_t            name_len;
    size_t            line;
    size_t            col;
} SummaTplOpenFrame;

static void summa_tpl__advance_pos(const char* s, size_t len, size_t* line, size_t* col) {
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == '\n') {
            (*line)++;
            *col = 1u;
        } else {
            (*col)++;
        }
    }
}

static size_t
summa_tpl__find_str(const char* hay, size_t hay_len, size_t start, const char* needle, size_t needle_len) {
    if (needle_len == 0u || start + needle_len > hay_len) {
        return SIZE_MAX;
    }
    for (size_t i = start; i + needle_len <= hay_len; ++i) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, needle_len) == 0) {
            return i;
        }
    }
    return SIZE_MAX;
}

static bool summa_tpl__push_literal(SummaTplNodeList* list, const char* s, size_t len, size_t line, size_t col) {
    if (len == 0u) {
        return true;
    }
    char* dup = summa_tpl__dup_n(s, len);
    if (!dup) {
        return false;
    }
    SummaTplNode node = {
        .kind     = SUMMA_TPL_NODE_LITERAL,
        .text     = dup,
        .text_len = len,
        .line     = line,
        .col      = col,
    };
    if (!summa_tpl__node_list_push(list, node)) {
        free(dup);
        return false;
    }
    return true;
}

static bool summa_tpl__trim_trailing_hws_from_literal(SummaTplNodeList* list, char** out_ws, size_t* out_ws_len) {
    *out_ws     = nullptr;
    *out_ws_len = 0u;
    if (list->len == 0u) {
        return true;
    }
    SummaTplNode* last = &list->items[list->len - 1u];
    if (last->kind != SUMMA_TPL_NODE_LITERAL) {
        return true;
    }
    size_t trim = 0u;
    while (trim < last->text_len && summa_tpl__is_hws(last->text[last->text_len - 1u - trim])) {
        ++trim;
    }
    if (trim == 0u) {
        return true;
    }
    if (out_ws) {
        *out_ws = summa_tpl__dup_n(last->text + (last->text_len - trim), trim);
        if (!*out_ws) {
            return false;
        }
        *out_ws_len = trim;
    }
    last->text_len -= trim;
    last->text[last->text_len] = '\0';
    return true;
}

static bool summa_tpl__line_is_standalone(
    const char* src, size_t len, size_t tag_start, size_t tag_end, size_t* out_ws_start, size_t* out_after_nl) {
    size_t ls = tag_start;
    while (ls > 0u && src[ls - 1u] != '\n') {
        if (!summa_tpl__is_hws(src[ls - 1u])) {
            return false;
        }
        --ls;
    }
    size_t re = tag_end;
    while (re < len && summa_tpl__is_hws(src[re])) {
        ++re;
    }
    if (re < len && src[re] == '\r' && re + 1u < len && src[re + 1u] == '\n') {
        re += 2u;
    } else if (re < len && src[re] == '\n') {
        re += 1u;
    } else if (re != len) {
        return false;
    }
    *out_ws_start = ls;
    *out_after_nl = re;
    return true;
}

static bool summa_tpl__parse_set_delim(
    const char* inner, size_t len, char** out_open, size_t* out_open_len, char** out_close, size_t* out_close_len) {
    summa_tpl__trim_span(&inner, &len);
    if (len < 3u || inner[len - 1u] != '=') {
        return false;
    }
    --len;
    summa_tpl__trim_span(&inner, &len);
    size_t sp = 0u;
    while (sp < len && !summa_tpl__is_ws(inner[sp])) {
        ++sp;
    }
    if (sp == 0u || sp >= len) {
        return false;
    }
    size_t cstart = sp;
    while (cstart < len && summa_tpl__is_ws(inner[cstart])) {
        ++cstart;
    }
    if (cstart >= len) {
        return false;
    }
    for (size_t i = cstart; i < len; ++i) {
        if (summa_tpl__is_ws(inner[i])) {
            return false;
        }
    }
    char* no = summa_tpl__dup_n(inner, sp);
    char* nc = summa_tpl__dup_n(inner + cstart, len - cstart);
    if (!no || !nc) {
        free(no);
        free(nc);
        return false;
    }
    *out_open      = no;
    *out_open_len  = sp;
    *out_close     = nc;
    *out_close_len = len - cstart;
    return true;
}

SummaTplError summa_tpl_compile(
    const char* src, size_t len, const SummaTplCompileOptions* opts, SummaTpl** out_tpl, SummaTplErrorInfo* err_info) {
    if (!out_tpl || (!src && len > 0u)) {
        return SUMMA_TPL_ERR_INVALID_ARG;
    }
    *out_tpl = nullptr;
    if (err_info) {
        *err_info = (SummaTplErrorInfo){0};
    }

    SummaTplCompileOptions copts = opts ? *opts : summa_tpl_compile_options_default();
    if (!copts.open_delim || !copts.close_delim || copts.open_delim[0] == '\0' || copts.close_delim[0] == '\0') {
        summa_tpl__set_err(err_info, 1u, 1u, "empty delimiters are not allowed");
        return SUMMA_TPL_ERR_INVALID_ARG;
    }
    if (copts.max_depth == 0u) {
        copts.max_depth = SUMMA_TPL_DEFAULT_MAX_DEPTH;
    }

    size_t    open_len  = strlen(copts.open_delim);
    size_t    close_len = strlen(copts.close_delim);
    char*     open_d    = summa_tpl__dup_n(copts.open_delim, open_len);
    char*     close_d   = summa_tpl__dup_n(copts.close_delim, close_len);
    SummaTpl* tpl       = (SummaTpl*)calloc(1u, sizeof(SummaTpl));
    if (!open_d || !close_d || !tpl) {
        free(open_d);
        free(close_d);
        free(tpl);
        return SUMMA_TPL_ERR_OOM;
    }

    SummaTplOpenFrame* stack     = nullptr;
    size_t             stack_len = 0u;
    size_t             stack_cap = 0u;
    SummaTplNodeList*  cur_list  = &tpl->root;
    SummaTplError      err       = SUMMA_TPL_OK;

    size_t pos  = 0u;
    size_t line = 1u;
    size_t col  = 1u;

    while (pos < len) {
        size_t tag_start = summa_tpl__find_str(src, len, pos, open_d, open_len);
        if (tag_start == SIZE_MAX) {
            if (!summa_tpl__push_literal(cur_list, src + pos, len - pos, line, col)) {
                err = SUMMA_TPL_ERR_OOM;
            }
            break;
        }
        if (tag_start > pos) {
            if (!summa_tpl__push_literal(cur_list, src + pos, tag_start - pos, line, col)) {
                err = SUMMA_TPL_ERR_OOM;
                goto fail;
            }
            summa_tpl__advance_pos(src + pos, tag_start - pos, &line, &col);
        }

        size_t tag_line   = line;
        size_t tag_col    = col;
        size_t body_start = tag_start + open_len;
        bool   is_default = (open_len == 2u && open_d[0] == '{' && open_d[1] == '{' && close_len == 2u &&
                             close_d[0] == '}' && close_d[1] == '}');
        bool   is_triple  = (is_default && body_start < len && src[body_start] == '{');

        size_t body_end = SIZE_MAX;
        size_t tag_end  = SIZE_MAX;
        if (is_triple) {
            char close3[4] = "}}}";
            body_start += 1u;
            body_end = summa_tpl__find_str(src, len, body_start, close3, 3u);
            if (body_end != SIZE_MAX) {
                tag_end = body_end + 3u;
            }
        } else {
            body_end = summa_tpl__find_str(src, len, body_start, close_d, close_len);
            if (body_end != SIZE_MAX) {
                tag_end = body_end + close_len;
            }
        }
        if (body_end == SIZE_MAX) {
            summa_tpl__set_err(err_info, tag_line, tag_col, "unclosed template tag");
            err = SUMMA_TPL_ERR_SYNTAX;
            goto fail;
        }

        const char* raw_body = src + body_start;
        size_t      raw_len  = body_end - body_start;

        char sigil = (!is_triple && raw_len > 0u) ? raw_body[0] : '\0';
        bool is_standalone_kind =
            (sigil == '!' || sigil == '#' || sigil == '^' || sigil == '/' || sigil == '>' || sigil == '=');

        size_t ws_start   = tag_start;
        size_t after_nl   = tag_end;
        bool   standalone = false;
        if (copts.strip_standalone && is_standalone_kind &&
            summa_tpl__line_is_standalone(src, len, tag_start, tag_end, &ws_start, &after_nl)) {
            standalone = true;
        }

        char*  indent_buf = nullptr;
        size_t indent_len = 0u;
        if (standalone) {
            if (!summa_tpl__trim_trailing_hws_from_literal(cur_list, &indent_buf, &indent_len)) {
                err = SUMMA_TPL_ERR_OOM;
                goto fail;
            }
            if (sigil != '>') {
                free(indent_buf);
                indent_buf = nullptr;
                indent_len = 0u;
            }
            summa_tpl__advance_pos(src + tag_start, after_nl - tag_start, &line, &col);
            pos = after_nl;
        } else {
            summa_tpl__advance_pos(src + tag_start, tag_end - tag_start, &line, &col);
            pos = tag_end;
        }

        if (sigil == '!') {
            continue;
        }

        if (sigil == '=') {
            char*  no  = nullptr;
            size_t nol = 0u;
            char*  nc  = nullptr;
            size_t ncl = 0u;
            if (!summa_tpl__parse_set_delim(raw_body + 1u, raw_len - 1u, &no, &nol, &nc, &ncl)) {
                summa_tpl__set_err(err_info, tag_line, tag_col, "invalid set-delimiter tag");
                err = SUMMA_TPL_ERR_SYNTAX;
                goto fail;
            }
            free(open_d);
            free(close_d);
            open_d    = no;
            open_len  = nol;
            close_d   = nc;
            close_len = ncl;
            continue;
        }

        if (sigil == '#' || sigil == '^') {
            if (stack_len >= copts.max_depth) {
                summa_tpl__set_err(err_info, tag_line, tag_col, "section nesting depth limit exceeded");
                err = SUMMA_TPL_ERR_DEPTH_LIMIT;
                goto fail;
            }
            const char* name_p   = raw_body + 1u;
            size_t      name_len = raw_len - 1u;
            summa_tpl__trim_span(&name_p, &name_len);
            if (name_len == 0u) {
                summa_tpl__set_err(err_info, tag_line, tag_col, "empty section name");
                err = SUMMA_TPL_ERR_SYNTAX;
                goto fail;
            }
            char* ncopy = summa_tpl__dup_n(name_p, name_len);
            char* fcopy = summa_tpl__dup_n(name_p, name_len);
            if (!ncopy || !fcopy) {
                free(ncopy);
                free(fcopy);
                err = SUMMA_TPL_ERR_OOM;
                goto fail;
            }
            SummaTplNode sec = {
                .kind     = (sigil == '#') ? SUMMA_TPL_NODE_SECTION : SUMMA_TPL_NODE_INVERTED,
                .text     = ncopy,
                .text_len = name_len,
                .line     = tag_line,
                .col      = tag_col,
            };
            SummaTplNode* pushed = summa_tpl__node_list_push(cur_list, sec);
            if (!pushed) {
                free(ncopy);
                free(fcopy);
                err = SUMMA_TPL_ERR_OOM;
                goto fail;
            }
            if (stack_len == stack_cap) {
                size_t             ncap = stack_cap ? stack_cap * 2u : 8u;
                SummaTplOpenFrame* tmp  = (SummaTplOpenFrame*)realloc(stack, ncap * sizeof(SummaTplOpenFrame));
                if (!tmp) {
                    free(fcopy);
                    err = SUMMA_TPL_ERR_OOM;
                    goto fail;
                }
                stack     = tmp;
                stack_cap = ncap;
            }
            stack[stack_len++] = (SummaTplOpenFrame){
                .list     = cur_list,
                .name     = fcopy,
                .name_len = name_len,
                .line     = tag_line,
                .col      = tag_col,
            };
            /* Point cur_list to the newly pushed section's children. Note: realloc of parent list cannot happen
             * until this frame is popped! */
            cur_list = &pushed->children;
            continue;
        }

        if (sigil == '/') {
            const char* name_p   = raw_body + 1u;
            size_t      name_len = raw_len - 1u;
            summa_tpl__trim_span(&name_p, &name_len);
            if (stack_len == 0u) {
                summa_tpl__set_err(
                    err_info, tag_line, tag_col, "unexpected closing section tag '/%.*s'", (int)name_len, name_p);
                err = SUMMA_TPL_ERR_MISMATCHED_SECTION;
                goto fail;
            }
            SummaTplOpenFrame* top = &stack[stack_len - 1u];
            if (top->name_len != name_len || memcmp(top->name, name_p, name_len) != 0) {
                summa_tpl__set_err(err_info,
                                   tag_line,
                                   tag_col,
                                   "mismatched closing tag '/%.*s', expected '/%.*s'",
                                   (int)name_len,
                                   name_p,
                                   (int)top->name_len,
                                   top->name);
                err = SUMMA_TPL_ERR_MISMATCHED_SECTION;
                goto fail;
            }
            free(top->name);
            cur_list = top->list;
            --stack_len;
            continue;
        }

        if (sigil == '>') {
            const char* name_p   = raw_body + 1u;
            size_t      name_len = raw_len - 1u;
            summa_tpl__trim_span(&name_p, &name_len);
            if (name_len == 0u) {
                free(indent_buf);
                summa_tpl__set_err(err_info, tag_line, tag_col, "empty partial name");
                err = SUMMA_TPL_ERR_SYNTAX;
                goto fail;
            }
            char* ncopy = summa_tpl__dup_n(name_p, name_len);
            if (!ncopy) {
                free(indent_buf);
                err = SUMMA_TPL_ERR_OOM;
                goto fail;
            }
            SummaTplNode pnode = {
                .kind       = SUMMA_TPL_NODE_PARTIAL,
                .text       = ncopy,
                .text_len   = name_len,
                .indent     = indent_buf,
                .indent_len = indent_len,
                .line       = tag_line,
                .col        = tag_col,
            };
            if (!summa_tpl__node_list_push(cur_list, pnode)) {
                free(ncopy);
                free(indent_buf);
                err = SUMMA_TPL_ERR_OOM;
                goto fail;
            }
            continue;
        }

        /* Variable interpolation ({{expr}}, {{& expr}}, {{{expr}}}). */
        bool        unescaped = is_triple || (sigil == '&');
        const char* expr_p    = (!is_triple && sigil == '&') ? raw_body + 1u : raw_body;
        size_t      expr_len  = (!is_triple && sigil == '&') ? raw_len - 1u : raw_len;

        char*               path    = nullptr;
        size_t              plen    = 0u;
        SummaTplFilterCall* filters = nullptr;
        size_t              fcount  = 0u;
        err =
            summa_tpl__parse_var_expr(expr_p, expr_len, &path, &plen, &filters, &fcount, tag_line, tag_col, err_info);
        if (err != SUMMA_TPL_OK) {
            goto fail;
        }
        SummaTplNode vnode = {
            .kind         = SUMMA_TPL_NODE_VAR,
            .text         = path,
            .text_len     = plen,
            .unescaped    = unescaped,
            .filters      = filters,
            .filter_count = fcount,
            .line         = tag_line,
            .col          = tag_col,
        };
        if (!summa_tpl__node_list_push(cur_list, vnode)) {
            summa_tpl__node_free(&vnode);
            err = SUMMA_TPL_ERR_OOM;
            goto fail;
        }
    }

    if (stack_len > 0u) {
        SummaTplOpenFrame* top = &stack[stack_len - 1u];
        summa_tpl__set_err(err_info, top->line, top->col, "unclosed section '%.*s'", (int)top->name_len, top->name);
        err = SUMMA_TPL_ERR_UNCLOSED_SECTION;
        goto fail;
    }

    free(stack);
    free(open_d);
    free(close_d);
    *out_tpl = tpl;
    return SUMMA_TPL_OK;

fail:
    for (size_t i = 0u; i < stack_len; ++i) {
        free(stack[i].name);
    }
    free(stack);
    free(open_d);
    free(close_d);
    summa_tpl_free(tpl);
    return err;
}

/* ── Partials Registry ────────────────────────────────────────────────────── */

void summa_tpl_partials_init(SummaTplPartials* partials) {
    if (!partials) {
        return;
    }
    partials->entries = nullptr;
    partials->len     = 0u;
    partials->cap     = 0u;
}

SummaTplError summa_tpl_partials_add(SummaTplPartials*             partials,
                                     const char*                   name,
                                     size_t                        name_len,
                                     const char*                   src,
                                     size_t                        src_len,
                                     const SummaTplCompileOptions* copts,
                                     SummaTplErrorInfo*            err_info) {
    if (!partials || !name || name_len == 0u || (!src && src_len > 0u)) {
        return SUMMA_TPL_ERR_INVALID_ARG;
    }
    SummaTpl*     compiled = nullptr;
    SummaTplError err      = summa_tpl_compile(src, src_len, copts, &compiled, err_info);
    if (err != SUMMA_TPL_OK) {
        return err;
    }
    for (size_t i = 0u; i < partials->len; ++i) {
        SummaTplPartialEntry* e = &partials->entries[i];
        if (e->name_len == name_len && memcmp(e->name, name, name_len) == 0) {
            summa_tpl_free(e->tpl);
            e->tpl = compiled;
            return SUMMA_TPL_OK;
        }
    }
    if (partials->len == partials->cap) {
        size_t ncap = partials->cap ? partials->cap * 2u : 8u;
        if (ncap < partials->cap || ncap > SIZE_MAX / sizeof(SummaTplPartialEntry)) {
            summa_tpl_free(compiled);
            return SUMMA_TPL_ERR_OOM;
        }
        SummaTplPartialEntry* arr =
            (SummaTplPartialEntry*)realloc(partials->entries, ncap * sizeof(SummaTplPartialEntry));
        if (!arr) {
            summa_tpl_free(compiled);
            return SUMMA_TPL_ERR_OOM;
        }
        partials->entries = arr;
        partials->cap     = ncap;
    }
    char* ncopy = summa_tpl__dup_n(name, name_len);
    if (!ncopy) {
        summa_tpl_free(compiled);
        return SUMMA_TPL_ERR_OOM;
    }
    partials->entries[partials->len++] = (SummaTplPartialEntry){
        .name     = ncopy,
        .name_len = name_len,
        .tpl      = compiled,
    };
    return SUMMA_TPL_OK;
}

void summa_tpl_partials_free(SummaTplPartials* partials) {
    if (!partials) {
        return;
    }
    for (size_t i = 0u; i < partials->len; ++i) {
        free(partials->entries[i].name);
        summa_tpl_free(partials->entries[i].tpl);
    }
    free(partials->entries);
    partials->entries = nullptr;
    partials->len     = 0u;
    partials->cap     = 0u;
}

static const SummaTpl* summa_tpl__find_partial(const SummaTplPartials* partials, const char* name, size_t name_len) {
    if (!partials) {
        return nullptr;
    }
    for (size_t i = 0u; i < partials->len; ++i) {
        if (partials->entries[i].name_len == name_len && memcmp(partials->entries[i].name, name, name_len) == 0) {
            return partials->entries[i].tpl;
        }
    }
    return nullptr;
}

/* ── Renderer & Context Lookup ────────────────────────────────────────────── */

typedef struct {
    const SummaTplValue* value;
    bool                 in_loop;
    size_t               index;
    bool                 first;
    bool                 last;
} SummaTplFrame;

typedef struct {
    SummaTplRenderOptions opts;
    SummaTplFrame*        stack;
    size_t                stack_len;
    size_t                stack_cap;
    SummaTplBuffer*       out;
    SummaTplBuffer        indent;
    bool                  at_line_start;
    SummaTplErrorInfo*    err_info;
} SummaTplRenderer;

static bool summa_tpl__emit_raw(SummaTplRenderer* r, const char* s, size_t len) {
    if (len == 0u) {
        return true;
    }
    if (r->indent.len == 0u) {
        char last        = s[len - 1u];
        r->at_line_start = (last == '\n');
        return summa_tpl__buf_append(r->out, s, len);
    }
    for (size_t i = 0u; i < len; ++i) {
        if (r->at_line_start && s[i] != '\n') {
            if (!summa_tpl__buf_append(r->out, r->indent.data, r->indent.len)) {
                return false;
            }
            r->at_line_start = false;
        }
        if (!summa_tpl__buf_append_ch(r->out, s[i])) {
            return false;
        }
        if (s[i] == '\n') {
            r->at_line_start = true;
        }
    }
    return true;
}

static bool summa_tpl__push_frame(SummaTplRenderer* r, SummaTplFrame frame) {
    if (r->stack_len == r->stack_cap) {
        size_t         ncap = r->stack_cap ? r->stack_cap * 2u : 16u;
        SummaTplFrame* arr  = (SummaTplFrame*)realloc(r->stack, ncap * sizeof(SummaTplFrame));
        if (!arr) {
            return false;
        }
        r->stack     = arr;
        r->stack_cap = ncap;
    }
    r->stack[r->stack_len++] = frame;
    return true;
}

static const SummaTplValue* summa_tpl__map_get(const SummaTplValue* map, const char* key, size_t key_len) {
    if (!map || map->type != SUMMA_TPL_MAP) {
        return nullptr;
    }
    for (size_t i = 0u; i < map->as.map.len; ++i) {
        const SummaTplMapEntry* e = &map->as.map.entries[i];
        if (e->key_len == key_len && (key_len == 0u || memcmp(e->key, key, key_len) == 0)) {
            return &e->val;
        }
    }
    return nullptr;
}

static const SummaTplValue* summa_tpl__lookup(
    const SummaTplRenderer* r, const char* path, size_t path_len, SummaTplValue* synth_out, bool* out_found) {
    *out_found = false;
    if (r->stack_len == 0u) {
        return nullptr;
    }
    if ((path_len == 1u && path[0] == '.') || (path_len == 4u && memcmp(path, "this", 4u) == 0)) {
        *out_found = true;
        return r->stack[r->stack_len - 1u].value;
    }
    if (path_len > 0u && path[0] == '@') {
        for (size_t i = r->stack_len; i > 0u; --i) {
            const SummaTplFrame* f = &r->stack[i - 1u];
            if (!f->in_loop) {
                continue;
            }
            if (path_len == 6u && memcmp(path, "@index", 6u) == 0) {
                *synth_out = summa_tpl_int((int64_t)f->index);
                *out_found = true;
                return synth_out;
            }
            if (path_len == 6u && memcmp(path, "@first", 6u) == 0) {
                *synth_out = summa_tpl_bool(f->first);
                *out_found = true;
                return synth_out;
            }
            if (path_len == 5u && memcmp(path, "@last", 5u) == 0) {
                *synth_out = summa_tpl_bool(f->last);
                *out_found = true;
                return synth_out;
            }
            break;
        }
        return nullptr;
    }

    size_t dot     = 0u;
    size_t seg_len = 0u;
    while (dot < path_len && path[dot] != '.') {
        ++dot;
    }
    seg_len = dot;

    const SummaTplValue* cur = nullptr;
    for (size_t i = r->stack_len; i > 0u; --i) {
        const SummaTplValue* v = r->stack[i - 1u].value;
        if (v && v->type == SUMMA_TPL_MAP) {
            const SummaTplValue* hit = summa_tpl__map_get(v, path, seg_len);
            if (hit) {
                cur = hit;
                break;
            }
        }
    }
    if (!cur) {
        return nullptr;
    }

    size_t pos = dot;
    while (pos < path_len) {
        ++pos; /* skip '.' */
        size_t next = pos;
        while (next < path_len && path[next] != '.') {
            ++next;
        }
        const char* seg = path + pos;
        size_t      sl  = next - pos;
        if (sl == 0u || cur->type != SUMMA_TPL_MAP) {
            return nullptr;
        }
        cur = summa_tpl__map_get(cur, seg, sl);
        if (!cur) {
            return nullptr;
        }
        pos = next;
    }
    *out_found = true;
    return cur;
}

static bool summa_tpl__value_to_string(const SummaTplValue* v, SummaTplBuffer* out) {
    if (!v || v->type == SUMMA_TPL_NULL) {
        return summa_tpl__buf_append(out, "", 0u);
    }
    switch (v->type) {
    case SUMMA_TPL_BOOL:
        return summa_tpl__buf_append_cstr(out, v->as.b ? "true" : "false");
    case SUMMA_TPL_INT: {
        char buf[32];
        int  n = snprintf(buf, sizeof(buf), "%" PRId64, v->as.i);
        return n > 0 && summa_tpl__buf_append(out, buf, (size_t)n);
    }
    case SUMMA_TPL_FLOAT: {
        char buf[64];
        int  n = snprintf(buf, sizeof(buf), "%.15g", v->as.f);
        return n > 0 && summa_tpl__buf_append(out, buf, (size_t)n);
    }
    case SUMMA_TPL_STRING:
        return summa_tpl__buf_append(out, v->as.str.data ? v->as.str.data : "", v->as.str.len);
    case SUMMA_TPL_LIST:
    case SUMMA_TPL_MAP:
    case SUMMA_TPL_NULL:
        return summa_tpl__buf_append(out, "", 0u);
    }
    return false;
}

static bool summa_tpl__filter_eq(const SummaTplFilterCall* fc, const char* name) {
    size_t n = strlen(name);
    return fc->name_len == n && memcmp(fc->name, name, n) == 0;
}

static bool summa_tpl__url_encode(const char* in, size_t len, SummaTplBuffer* out) {
    static const char HEX[] = "0123456789ABCDEF";
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)in[i];
        bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                          c == '_' || c == '.' || c == '~';
        if (unreserved) {
            if (!summa_tpl__buf_append_ch(out, (char)c)) {
                return false;
            }
        } else {
            char pct[3] = {'%', HEX[(c >> 4) & 0x0Fu], HEX[c & 0x0Fu]};
            if (!summa_tpl__buf_append(out, pct, 3u)) {
                return false;
            }
        }
    }
    if (!out->data && !summa_tpl__buf_append(out, "", 0u)) {
        return false;
    }
    return true;
}

static SummaTplError summa_tpl__apply_filters(SummaTplRenderer*    r,
                                              const SummaTplNode*  node,
                                              const SummaTplValue* val,
                                              bool                 found,
                                              SummaTplBuffer*      cur,
                                              bool*                io_raw) {
    bool is_empty_or_null =
        !found || !val || val->type == SUMMA_TPL_NULL || (val->type == SUMMA_TPL_STRING && val->as.str.len == 0u);
    for (size_t i = 0u; i < node->filter_count; ++i) {
        const SummaTplFilterCall* fc   = &node->filters[i];
        SummaTplBuffer            next = {0};

        if (summa_tpl__filter_eq(fc, "raw")) {
            *io_raw = true;
            continue;
        }
        if (summa_tpl__filter_eq(fc, "default")) {
            if (is_empty_or_null && cur->len == 0u) {
                if (!summa_tpl__buf_append(&next, fc->arg ? fc->arg : "", fc->arg_len)) {
                    return SUMMA_TPL_ERR_OOM;
                }
                summa_tpl_buffer_free(cur);
                *cur             = next;
                is_empty_or_null = (cur->len == 0u);
            }
            continue;
        }
        if (summa_tpl__filter_eq(fc, "length")) {
            size_t count = cur->len;
            if (i == 0u && found && val) {
                if (val->type == SUMMA_TPL_LIST) {
                    count = val->as.list.len;
                } else if (val->type == SUMMA_TPL_MAP) {
                    count = val->as.map.len;
                } else if (val->type == SUMMA_TPL_STRING) {
                    count = val->as.str.len;
                }
            }
            char buf[32];
            int  n = snprintf(buf, sizeof(buf), "%zu", count);
            if (n <= 0 || !summa_tpl__buf_append(&next, buf, (size_t)n)) {
                summa_tpl_buffer_free(&next);
                return SUMMA_TPL_ERR_OOM;
            }
            summa_tpl_buffer_free(cur);
            *cur             = next;
            is_empty_or_null = false;
            continue;
        }
        if (summa_tpl__filter_eq(fc, "upper")) {
            for (size_t k = 0u; k < cur->len; ++k) {
                if (!summa_tpl__buf_append_ch(&next, summa_tpl__ascii_upper(cur->data[k]))) {
                    summa_tpl_buffer_free(&next);
                    return SUMMA_TPL_ERR_OOM;
                }
            }
            if (!next.data && !summa_tpl__buf_append(&next, "", 0u)) {
                return SUMMA_TPL_ERR_OOM;
            }
            summa_tpl_buffer_free(cur);
            *cur = next;
            continue;
        }
        if (summa_tpl__filter_eq(fc, "lower")) {
            for (size_t k = 0u; k < cur->len; ++k) {
                if (!summa_tpl__buf_append_ch(&next, summa_tpl__ascii_lower(cur->data[k]))) {
                    summa_tpl_buffer_free(&next);
                    return SUMMA_TPL_ERR_OOM;
                }
            }
            if (!next.data && !summa_tpl__buf_append(&next, "", 0u)) {
                return SUMMA_TPL_ERR_OOM;
            }
            summa_tpl_buffer_free(cur);
            *cur = next;
            continue;
        }
        if (summa_tpl__filter_eq(fc, "trim")) {
            const char* p = cur->data ? cur->data : "";
            size_t      n = cur->len;
            summa_tpl__trim_span(&p, &n);
            if (!summa_tpl__buf_append(&next, p, n)) {
                return SUMMA_TPL_ERR_OOM;
            }
            summa_tpl_buffer_free(cur);
            *cur             = next;
            is_empty_or_null = (cur->len == 0u);
            continue;
        }
        if (summa_tpl__filter_eq(fc, "url")) {
            if (!summa_tpl__url_encode(cur->data ? cur->data : "", cur->len, &next)) {
                summa_tpl_buffer_free(&next);
                return SUMMA_TPL_ERR_OOM;
            }
            summa_tpl_buffer_free(cur);
            *cur = next;
            continue;
        }

        const SummaTplFilter* custom = nullptr;
        for (size_t k = 0u; k < r->opts.filter_count; ++k) {
            if (r->opts.filters[k].name && summa_tpl__filter_eq(fc, r->opts.filters[k].name)) {
                custom = &r->opts.filters[k];
                break;
            }
        }
        if (!custom || !custom->fn) {
            summa_tpl__set_err(
                r->err_info, node->line, node->col, "unknown filter '%.*s'", (int)fc->name_len, fc->name);
            return SUMMA_TPL_ERR_UNKNOWN_FILTER;
        }
        if (!custom->fn(
                cur->data ? cur->data : "", cur->len, fc->arg ? fc->arg : "", fc->arg_len, &next, custom->userdata)) {
            summa_tpl_buffer_free(&next);
            return SUMMA_TPL_ERR_OOM;
        }
        if (!next.data && !summa_tpl__buf_append(&next, "", 0u)) {
            return SUMMA_TPL_ERR_OOM;
        }
        summa_tpl_buffer_free(cur);
        *cur             = next;
        is_empty_or_null = (cur->len == 0u);
    }
    return SUMMA_TPL_OK;
}

static bool summa_tpl__node_has_default_filter(const SummaTplNode* node) {
    for (size_t i = 0u; i < node->filter_count; ++i) {
        if (summa_tpl__filter_eq(&node->filters[i], "default")) {
            return true;
        }
    }
    return false;
}

static SummaTplError summa_tpl__render_list(SummaTplRenderer* r, const SummaTplNodeList* list, size_t depth) {
    if (depth > r->opts.max_depth) {
        summa_tpl__set_err(r->err_info, 1u, 1u, "render depth limit exceeded");
        return SUMMA_TPL_ERR_DEPTH_LIMIT;
    }

    for (size_t i = 0u; i < list->len; ++i) {
        const SummaTplNode* node = &list->items[i];

        switch (node->kind) {
        case SUMMA_TPL_NODE_LITERAL:
            if (!summa_tpl__emit_raw(r, node->text, node->text_len)) {
                return SUMMA_TPL_ERR_OOM;
            }
            break;

        case SUMMA_TPL_NODE_VAR: {
            SummaTplValue        synth = summa_tpl_null();
            bool                 found = false;
            const SummaTplValue* val   = summa_tpl__lookup(r, node->text, node->text_len, &synth, &found);
            if (!found && r->opts.strict_vars && !summa_tpl__node_has_default_filter(node)) {
                summa_tpl__set_err(
                    r->err_info, node->line, node->col, "missing variable '%.*s'", (int)node->text_len, node->text);
                return SUMMA_TPL_ERR_MISSING_VAR;
            }
            SummaTplBuffer rendered = {0};
            if (!summa_tpl__value_to_string(val, &rendered)) {
                return SUMMA_TPL_ERR_OOM;
            }
            bool          is_raw = node->unescaped || !r->opts.auto_escape;
            SummaTplError err    = summa_tpl__apply_filters(r, node, val, found, &rendered, &is_raw);
            if (err != SUMMA_TPL_OK) {
                summa_tpl_buffer_free(&rendered);
                return err;
            }
            bool ok = true;
            if (is_raw) {
                ok = summa_tpl__emit_raw(r, rendered.data ? rendered.data : "", rendered.len);
            } else {
                SummaTplBuffer esc = {0};
                ok                 = summa_tpl_escape_html(rendered.data ? rendered.data : "", rendered.len, &esc) &&
                                     summa_tpl__emit_raw(r, esc.data ? esc.data : "", esc.len);
                summa_tpl_buffer_free(&esc);
            }
            summa_tpl_buffer_free(&rendered);
            if (!ok) {
                return SUMMA_TPL_ERR_OOM;
            }
            break;
        }

        case SUMMA_TPL_NODE_SECTION: {
            SummaTplValue        synth = summa_tpl_null();
            bool                 found = false;
            const SummaTplValue* val   = summa_tpl__lookup(r, node->text, node->text_len, &synth, &found);
            if (!found || !summa_tpl__is_truthy(val)) {
                break;
            }
            if (val->type == SUMMA_TPL_LIST) {
                size_t count = val->as.list.len;
                for (size_t k = 0u; k < count; ++k) {
                    SummaTplFrame frame = {
                        .value   = &val->as.list.items[k],
                        .in_loop = true,
                        .index   = k,
                        .first   = (k == 0u),
                        .last    = (k + 1u == count),
                    };
                    if (!summa_tpl__push_frame(r, frame)) {
                        return SUMMA_TPL_ERR_OOM;
                    }
                    SummaTplError err = summa_tpl__render_list(r, &node->children, depth + 1u);
                    --r->stack_len;
                    if (err != SUMMA_TPL_OK) {
                        return err;
                    }
                }
            } else if (val->type == SUMMA_TPL_MAP) {
                SummaTplFrame frame = {.value = val};
                if (!summa_tpl__push_frame(r, frame)) {
                    return SUMMA_TPL_ERR_OOM;
                }
                SummaTplError err = summa_tpl__render_list(r, &node->children, depth + 1u);
                --r->stack_len;
                if (err != SUMMA_TPL_OK) {
                    return err;
                }
            } else {
                SummaTplError err = summa_tpl__render_list(r, &node->children, depth + 1u);
                if (err != SUMMA_TPL_OK) {
                    return err;
                }
            }
            break;
        }

        case SUMMA_TPL_NODE_INVERTED: {
            SummaTplValue        synth = summa_tpl_null();
            bool                 found = false;
            const SummaTplValue* val   = summa_tpl__lookup(r, node->text, node->text_len, &synth, &found);
            if (!found || !summa_tpl__is_truthy(val)) {
                SummaTplError err = summa_tpl__render_list(r, &node->children, depth + 1u);
                if (err != SUMMA_TPL_OK) {
                    return err;
                }
            }
            break;
        }

        case SUMMA_TPL_NODE_PARTIAL: {
            const SummaTpl* partial = summa_tpl__find_partial(r->opts.partials, node->text, node->text_len);
            if (!partial) {
                if (r->opts.strict_vars) {
                    summa_tpl__set_err(
                        r->err_info, node->line, node->col, "missing partial '%.*s'", (int)node->text_len, node->text);
                    return SUMMA_TPL_ERR_MISSING_VAR;
                }
                break;
            }
            size_t saved_indent = r->indent.len;
            if (node->indent_len > 0u && !summa_tpl__buf_append(&r->indent, node->indent, node->indent_len)) {
                return SUMMA_TPL_ERR_OOM;
            }
            SummaTplError err = summa_tpl__render_list(r, &partial->root, depth + 1u);
            r->indent.len     = saved_indent;
            if (r->indent.data) {
                r->indent.data[r->indent.len] = '\0';
            }
            if (err != SUMMA_TPL_OK) {
                return err;
            }
            break;
        }
        }
    }
    return SUMMA_TPL_OK;
}

SummaTplError summa_tpl_render(const SummaTpl*              tpl,
                               const SummaTplValue*         root,
                               const SummaTplRenderOptions* opts,
                               SummaTplBuffer*              out,
                               SummaTplErrorInfo*           err_info) {
    if (!tpl || !out) {
        return SUMMA_TPL_ERR_INVALID_ARG;
    }
    *out = (SummaTplBuffer){0};
    if (err_info) {
        *err_info = (SummaTplErrorInfo){0};
    }

    SummaTplRenderOptions ropts = opts ? *opts : summa_tpl_render_options_default();
    if (ropts.max_depth == 0u) {
        ropts.max_depth = SUMMA_TPL_DEFAULT_MAX_DEPTH;
    }
    SummaTplValue    null_root = summa_tpl_null();
    SummaTplRenderer r         = {
        .opts          = ropts,
        .out           = out,
        .at_line_start = true,
        .err_info      = err_info,
    };
    SummaTplError err = SUMMA_TPL_OK;
    if (!summa_tpl__push_frame(&r, (SummaTplFrame){.value = root ? root : &null_root})) {
        err = SUMMA_TPL_ERR_OOM;
    } else {
        err = summa_tpl__render_list(&r, &tpl->root, 0u);
    }
    free(r.stack);
    summa_tpl_buffer_free(&r.indent);
    if (err != SUMMA_TPL_OK) {
        summa_tpl_buffer_free(out);
        return err;
    }
    if (!out->data && !summa_tpl__buf_append(out, "", 0u)) {
        return SUMMA_TPL_ERR_OOM;
    }
    return SUMMA_TPL_OK;
}

SummaTplError summa_tpl_render_str(const char*                   src,
                                   size_t                        len,
                                   const SummaTplValue*          root,
                                   const SummaTplCompileOptions* copts,
                                   const SummaTplRenderOptions*  ropts,
                                   SummaTplBuffer*               out,
                                   SummaTplErrorInfo*            err_info) {
    if (!out) {
        return SUMMA_TPL_ERR_INVALID_ARG;
    }
    SummaTpl*     tpl = nullptr;
    SummaTplError err = summa_tpl_compile(src, len, copts, &tpl, err_info);
    if (err != SUMMA_TPL_OK) {
        return err;
    }
    err = summa_tpl_render(tpl, root, ropts, out, err_info);
    summa_tpl_free(tpl);
    return err;
}

#endif /* SUMMA_TEMPLATE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TEMPLATE_IMPLEMENTATION */
