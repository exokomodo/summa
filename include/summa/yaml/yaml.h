#ifndef SUMMA_YAML_H
#define SUMMA_YAML_H

/*
 * summa/yaml/yaml.h — Zero-dependency C23 YAML 1.2 Core Schema DOM parser & emitter
 * Single-file STB-style C23 library. No external dependencies.
 *
 * Features:
 *   - YAML 1.2 Core Schema scalar resolution (null, bool, dec/oct/hex int, float/.inf/.nan)
 *   - Block & flow mappings/sequences, compact `- key: val`, same-indent sequences
 *   - Single/double-quoted scalars (\u/\U UTF-8 escapes) & literal/folded block scalars (|/ >)
 *   - Anchors (&a), aliases (*a), merge keys (<<:), alias-bomb node limit, multi-doc streams
 *   - Round-trip block and flow emitters
 *
 * Define SUMMA_YAML_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_YAML_DEFAULT_MAX_DEPTH 128u
#define SUMMA_YAML_DEFAULT_MAX_ALIAS_EXPANSIONS 1024u
#define SUMMA_YAML_DEFAULT_INDENT 2u

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_YAML_OK = 0,
    SUMMA_YAML_ERR_INVALID_ARG,
    SUMMA_YAML_ERR_NOMEM,
    SUMMA_YAML_ERR_SYNTAX,
    SUMMA_YAML_ERR_UNRESOLVED_ALIAS,
    SUMMA_YAML_ERR_DEPTH_LIMIT,
    SUMMA_YAML_ERR_ALIAS_LIMIT,
    SUMMA_YAML_ERR_DUPLICATE_KEY,
} SummaYamlError;

typedef enum {
    SUMMA_YAML_NULL = 0,
    SUMMA_YAML_BOOL,
    SUMMA_YAML_INT,
    SUMMA_YAML_FLOAT,
    SUMMA_YAML_STRING,
    SUMMA_YAML_SEQ,
    SUMMA_YAML_MAP,
} SummaYamlType;

typedef struct SummaYamlValue    SummaYamlValue;
typedef struct SummaYamlMapEntry SummaYamlMapEntry;

struct SummaYamlValue {
    SummaYamlType type;
    union {
        bool    b;
        int64_t i;
        double  f;
        struct {
            char*  data;
            size_t len;
        } str;
        struct {
            SummaYamlValue* items;
            size_t          len;
            size_t          cap;
        } seq;
        struct {
            SummaYamlMapEntry* entries;
            size_t             len;
            size_t             cap;
        } map;
    } as;
};

struct SummaYamlMapEntry {
    char*          key;
    size_t         key_len;
    SummaYamlValue val;
};

typedef struct {
    SummaYamlValue* docs;
    size_t          count;
    size_t          cap;
} SummaYamlStream;

typedef struct {
    size_t max_depth;
    size_t max_alias_expansions;
    bool   allow_duplicate_keys;
} SummaYamlParseOptions;

typedef struct {
    size_t indent;
    bool   flow_style;
    bool   explicit_doc_markers;
} SummaYamlEmitOptions;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaYamlBuffer;

typedef struct {
    size_t line;
    size_t col;
    char   message[128];
} SummaYamlParseErrorInfo;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*           summa_yaml_error_str(SummaYamlError err);
SummaYamlParseOptions summa_yaml_parse_options_default(void);
SummaYamlEmitOptions  summa_yaml_emit_options_default(void);

void summa_yaml_buffer_free(SummaYamlBuffer* buf);
void summa_yaml_value_free(SummaYamlValue* val);
void summa_yaml_stream_free(SummaYamlStream* stream);

SummaYamlValue summa_yaml_null(void);
SummaYamlValue summa_yaml_bool(bool b);
SummaYamlValue summa_yaml_int(int64_t i);
SummaYamlValue summa_yaml_float(double f);
SummaYamlValue summa_yaml_string(const char* s, size_t len);
SummaYamlValue summa_yaml_seq(void);
SummaYamlValue summa_yaml_map(void);

bool                  summa_yaml_value_clone(const SummaYamlValue* src, SummaYamlValue* dst);
bool                  summa_yaml_seq_push(SummaYamlValue* seq, SummaYamlValue item);
bool                  summa_yaml_map_set(SummaYamlValue* map, const char* key, size_t key_len, SummaYamlValue val);
const SummaYamlValue* summa_yaml_map_get(const SummaYamlValue* map, const char* key);
bool                  summa_yaml_value_equal(const SummaYamlValue* a, const SummaYamlValue* b);

SummaYamlError summa_yaml_parse(const char*                  src,
                                size_t                       len,
                                const SummaYamlParseOptions* opts,
                                SummaYamlValue*              out,
                                SummaYamlParseErrorInfo*     err_info);
SummaYamlError summa_yaml_parse_all(const char*                  src,
                                    size_t                       len,
                                    const SummaYamlParseOptions* opts,
                                    SummaYamlStream*             out,
                                    SummaYamlParseErrorInfo*     err_info);
SummaYamlError summa_yaml_emit(const SummaYamlValue* val, const SummaYamlEmitOptions* opts, SummaYamlBuffer* out);
SummaYamlError
summa_yaml_emit_all(const SummaYamlStream* stream, const SummaYamlEmitOptions* opts, SummaYamlBuffer* out);

#endif /* SUMMA_YAML_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_YAML_IMPLEMENTATION
#ifndef SUMMA_YAML_IMPLEMENTATION_ONCE
#define SUMMA_YAML_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Helpers ──────────────────────────────────────────────────────────────── */

static char* summa_yaml__strndup(const char* s, size_t n) {
    char* c = (char*)malloc(n + 1u);
    if (!c) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(c, s, n);
    }
    c[n] = '\0';
    return c;
}

static bool summa_yaml__buf_reserve(SummaYamlBuffer* b, size_t add) {
    if (add > SIZE_MAX - b->len - 1u) {
        return false;
    }
    size_t need = b->len + add + 1u;
    if (need <= b->cap) {
        return true;
    }
    size_t cap = b->cap == 0u ? 128u : b->cap;
    while (cap < need) {
        cap = (cap > SIZE_MAX / 2u) ? need : cap * 2u;
    }
    char* next = (char*)realloc(b->data, cap);
    if (!next) {
        return false;
    }
    b->data = next;
    b->cap  = cap;
    return true;
}

static bool summa_yaml__buf_append(SummaYamlBuffer* b, const char* s, size_t len) {
    if (!summa_yaml__buf_reserve(b, len)) {
        return false;
    }
    if (len > 0u) {
        memcpy(b->data + b->len, s, len);
        b->len += len;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_yaml__buf_cstr(SummaYamlBuffer* b, const char* s) {
    return summa_yaml__buf_append(b, s, strlen(s));
}

static bool summa_yaml__buf_char(SummaYamlBuffer* b, char ch) {
    return summa_yaml__buf_append(b, &ch, 1u);
}

static bool summa_yaml__buf_spaces(SummaYamlBuffer* b, size_t n) {
    if (!summa_yaml__buf_reserve(b, n)) {
        return false;
    }
    if (n > 0u) {
        memset(b->data + b->len, ' ', n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_yaml__buf_utf8(SummaYamlBuffer* b, uint32_t cp) {
    char   tmp[4];
    size_t n = 0u;
    if (cp <= 0x7Fu) {
        tmp[n++] = (char)cp;
    } else if (cp <= 0x7FFu) {
        tmp[n++] = (char)(0xC0u | (cp >> 6u));
        tmp[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0xFFFFu) {
        tmp[n++] = (char)(0xE0u | (cp >> 12u));
        tmp[n++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        tmp[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else if (cp <= 0x10FFFFu) {
        tmp[n++] = (char)(0xF0u | (cp >> 18u));
        tmp[n++] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
        tmp[n++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        tmp[n++] = (char)(0x80u | (cp & 0x3Fu));
    } else {
        return false;
    }
    return summa_yaml__buf_append(b, tmp, n);
}

static int summa_yaml__hex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* ── Public Lifecycle & DOM ───────────────────────────────────────────────── */

const char* summa_yaml_error_str(SummaYamlError err) {
    switch (err) {
    case SUMMA_YAML_OK:
        return "ok";
    case SUMMA_YAML_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_YAML_ERR_NOMEM:
        return "out of memory";
    case SUMMA_YAML_ERR_SYNTAX:
        return "yaml syntax error";
    case SUMMA_YAML_ERR_UNRESOLVED_ALIAS:
        return "unresolved yaml alias";
    case SUMMA_YAML_ERR_DEPTH_LIMIT:
        return "yaml nesting depth limit exceeded";
    case SUMMA_YAML_ERR_ALIAS_LIMIT:
        return "yaml alias expansion limit exceeded";
    case SUMMA_YAML_ERR_DUPLICATE_KEY:
        return "duplicate yaml mapping key";
    }
    return "unknown yaml error";
}

SummaYamlParseOptions summa_yaml_parse_options_default(void) {
    return (SummaYamlParseOptions){
        .max_depth            = SUMMA_YAML_DEFAULT_MAX_DEPTH,
        .max_alias_expansions = SUMMA_YAML_DEFAULT_MAX_ALIAS_EXPANSIONS,
        .allow_duplicate_keys = true,
    };
}

SummaYamlEmitOptions summa_yaml_emit_options_default(void) {
    return (SummaYamlEmitOptions){
        .indent               = SUMMA_YAML_DEFAULT_INDENT,
        .flow_style           = false,
        .explicit_doc_markers = false,
    };
}

void summa_yaml_buffer_free(SummaYamlBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    memset(buf, 0, sizeof(*buf));
}

void summa_yaml_value_free(SummaYamlValue* val) {
    if (!val) {
        return;
    }
    switch (val->type) {
    case SUMMA_YAML_STRING:
        free(val->as.str.data);
        break;
    case SUMMA_YAML_SEQ:
        for (size_t i = 0u; i < val->as.seq.len; ++i) {
            summa_yaml_value_free(&val->as.seq.items[i]);
        }
        free(val->as.seq.items);
        break;
    case SUMMA_YAML_MAP:
        for (size_t i = 0u; i < val->as.map.len; ++i) {
            free(val->as.map.entries[i].key);
            summa_yaml_value_free(&val->as.map.entries[i].val);
        }
        free(val->as.map.entries);
        break;
    default:
        break;
    }
    memset(val, 0, sizeof(*val));
}

void summa_yaml_stream_free(SummaYamlStream* stream) {
    if (!stream) {
        return;
    }
    for (size_t i = 0u; i < stream->count; ++i) {
        summa_yaml_value_free(&stream->docs[i]);
    }
    free(stream->docs);
    memset(stream, 0, sizeof(*stream));
}

SummaYamlValue summa_yaml_null(void) {
    return (SummaYamlValue){.type = SUMMA_YAML_NULL};
}

SummaYamlValue summa_yaml_bool(bool b) {
    return (SummaYamlValue){.type = SUMMA_YAML_BOOL, .as.b = b};
}

SummaYamlValue summa_yaml_int(int64_t i) {
    return (SummaYamlValue){.type = SUMMA_YAML_INT, .as.i = i};
}

SummaYamlValue summa_yaml_float(double f) {
    return (SummaYamlValue){.type = SUMMA_YAML_FLOAT, .as.f = f};
}

SummaYamlValue summa_yaml_string(const char* s, size_t len) {
    char* copy = summa_yaml__strndup(s ? s : "", len);
    if (!copy) {
        return summa_yaml_null();
    }
    return (SummaYamlValue){.type = SUMMA_YAML_STRING, .as.str = {copy, len}};
}

SummaYamlValue summa_yaml_seq(void) {
    return (SummaYamlValue){.type = SUMMA_YAML_SEQ};
}

SummaYamlValue summa_yaml_map(void) {
    return (SummaYamlValue){.type = SUMMA_YAML_MAP};
}

static bool
summa_yaml__clone_counted(const SummaYamlValue* src, SummaYamlValue* dst, size_t* budget_used, size_t budget_max) {
    *dst = summa_yaml_null();
    if (budget_max > 0u) {
        if (*budget_used >= budget_max) {
            return false;
        }
        (*budget_used)++;
    }
    switch (src->type) {
    case SUMMA_YAML_NULL:
    case SUMMA_YAML_BOOL:
    case SUMMA_YAML_INT:
    case SUMMA_YAML_FLOAT:
        *dst = *src;
        return true;
    case SUMMA_YAML_STRING: {
        char* c = summa_yaml__strndup(src->as.str.data ? src->as.str.data : "", src->as.str.len);
        if (!c) {
            return false;
        }
        dst->type        = SUMMA_YAML_STRING;
        dst->as.str.data = c;
        dst->as.str.len  = src->as.str.len;
        return true;
    }
    case SUMMA_YAML_SEQ: {
        SummaYamlValue s = summa_yaml_seq();
        for (size_t i = 0u; i < src->as.seq.len; ++i) {
            SummaYamlValue item = summa_yaml_null();
            if (!summa_yaml__clone_counted(&src->as.seq.items[i], &item, budget_used, budget_max) ||
                !summa_yaml_seq_push(&s, item)) {
                summa_yaml_value_free(&item);
                summa_yaml_value_free(&s);
                return false;
            }
        }
        *dst = s;
        return true;
    }
    case SUMMA_YAML_MAP: {
        SummaYamlValue m = summa_yaml_map();
        for (size_t i = 0u; i < src->as.map.len; ++i) {
            const SummaYamlMapEntry* e = &src->as.map.entries[i];
            SummaYamlValue           v = summa_yaml_null();
            if (!summa_yaml__clone_counted(&e->val, &v, budget_used, budget_max) ||
                !summa_yaml_map_set(&m, e->key, e->key_len, v)) {
                summa_yaml_value_free(&v);
                summa_yaml_value_free(&m);
                return false;
            }
        }
        *dst = m;
        return true;
    }
    }
    return false;
}

bool summa_yaml_value_clone(const SummaYamlValue* src, SummaYamlValue* dst) {
    if (!src || !dst) {
        return false;
    }
    size_t used = 0u;
    return summa_yaml__clone_counted(src, dst, &used, 0u);
}

bool summa_yaml_seq_push(SummaYamlValue* seq, SummaYamlValue item) {
    if (!seq || seq->type != SUMMA_YAML_SEQ) {
        return false;
    }
    if (seq->as.seq.len == seq->as.seq.cap) {
        size_t          nc   = seq->as.seq.cap == 0u ? 8u : seq->as.seq.cap * 2u;
        SummaYamlValue* next = (SummaYamlValue*)realloc(seq->as.seq.items, nc * sizeof(SummaYamlValue));
        if (!next) {
            return false;
        }
        seq->as.seq.items = next;
        seq->as.seq.cap   = nc;
    }
    seq->as.seq.items[seq->as.seq.len++] = item;
    return true;
}

static size_t summa_yaml__map_find_idx(const SummaYamlValue* map, const char* key, size_t key_len) {
    for (size_t i = 0u; i < map->as.map.len; ++i) {
        if (map->as.map.entries[i].key_len == key_len &&
            (key_len == 0u || memcmp(map->as.map.entries[i].key, key, key_len) == 0)) {
            return i;
        }
    }
    return SIZE_MAX;
}

bool summa_yaml_map_set(SummaYamlValue* map, const char* key, size_t key_len, SummaYamlValue val) {
    if (!map || map->type != SUMMA_YAML_MAP || (!key && key_len > 0u)) {
        return false;
    }
    size_t idx = summa_yaml__map_find_idx(map, key ? key : "", key_len);
    if (idx != SIZE_MAX) {
        summa_yaml_value_free(&map->as.map.entries[idx].val);
        map->as.map.entries[idx].val = val;
        return true;
    }
    if (map->as.map.len == map->as.map.cap) {
        size_t             nc   = map->as.map.cap == 0u ? 8u : map->as.map.cap * 2u;
        SummaYamlMapEntry* next = (SummaYamlMapEntry*)realloc(map->as.map.entries, nc * sizeof(SummaYamlMapEntry));
        if (!next) {
            return false;
        }
        map->as.map.entries = next;
        map->as.map.cap     = nc;
    }
    char* kcopy = summa_yaml__strndup(key ? key : "", key_len);
    if (!kcopy) {
        return false;
    }
    map->as.map.entries[map->as.map.len++] = (SummaYamlMapEntry){.key = kcopy, .key_len = key_len, .val = val};
    return true;
}

const SummaYamlValue* summa_yaml_map_get(const SummaYamlValue* map, const char* key) {
    if (!map || map->type != SUMMA_YAML_MAP || !key) {
        return nullptr;
    }
    size_t idx = summa_yaml__map_find_idx(map, key, strlen(key));
    return idx == SIZE_MAX ? nullptr : &map->as.map.entries[idx].val;
}

bool summa_yaml_value_equal(const SummaYamlValue* a, const SummaYamlValue* b) {
    if (!a || !b || a->type != b->type) {
        return false;
    }
    switch (a->type) {
    case SUMMA_YAML_NULL:
        return true;
    case SUMMA_YAML_BOOL:
        return a->as.b == b->as.b;
    case SUMMA_YAML_INT:
        return a->as.i == b->as.i;
    case SUMMA_YAML_FLOAT:
        if (a->as.f != a->as.f && b->as.f != b->as.f) {
            return true;
        }
        return a->as.f == b->as.f;
    case SUMMA_YAML_STRING:
        return a->as.str.len == b->as.str.len &&
               (a->as.str.len == 0u || memcmp(a->as.str.data, b->as.str.data, a->as.str.len) == 0);
    case SUMMA_YAML_SEQ:
        if (a->as.seq.len != b->as.seq.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.seq.len; ++i) {
            if (!summa_yaml_value_equal(&a->as.seq.items[i], &b->as.seq.items[i])) {
                return false;
            }
        }
        return true;
    case SUMMA_YAML_MAP:
        if (a->as.map.len != b->as.map.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.map.len; ++i) {
            const SummaYamlMapEntry* ea = &a->as.map.entries[i];
            size_t                   bi = summa_yaml__map_find_idx(b, ea->key, ea->key_len);
            if (bi == SIZE_MAX || !summa_yaml_value_equal(&ea->val, &b->as.map.entries[bi].val)) {
                return false;
            }
        }
        return true;
    }
    return false;
}

/* ── YAML 1.2 Core Schema Scalar Resolution ───────────────────────────────── */

static SummaYamlValue summa_yaml__resolve_plain(const char* s, size_t len) {
    if (len == 0u || (len == 1u && s[0] == '~') ||
        (len == 4u && (memcmp(s, "null", 4u) == 0 || memcmp(s, "Null", 4u) == 0 || memcmp(s, "NULL", 4u) == 0))) {
        return summa_yaml_null();
    }
    if (len == 4u && (memcmp(s, "true", 4u) == 0 || memcmp(s, "True", 4u) == 0 || memcmp(s, "TRUE", 4u) == 0)) {
        return summa_yaml_bool(true);
    }
    if (len == 5u && (memcmp(s, "false", 5u) == 0 || memcmp(s, "False", 5u) == 0 || memcmp(s, "FALSE", 5u) == 0)) {
        return summa_yaml_bool(false);
    }
    /* Infinity & NaN */
    if (len == 4u && (memcmp(s, ".inf", 4u) == 0 || memcmp(s, ".Inf", 4u) == 0 || memcmp(s, ".INF", 4u) == 0)) {
        return summa_yaml_float(strtod("inf", nullptr));
    }
    if (len == 5u && s[0] == '+' &&
        (memcmp(s + 1, ".inf", 4u) == 0 || memcmp(s + 1, ".Inf", 4u) == 0 || memcmp(s + 1, ".INF", 4u) == 0)) {
        return summa_yaml_float(strtod("inf", nullptr));
    }
    if (len == 5u && s[0] == '-' &&
        (memcmp(s + 1, ".inf", 4u) == 0 || memcmp(s + 1, ".Inf", 4u) == 0 || memcmp(s + 1, ".INF", 4u) == 0)) {
        return summa_yaml_float(strtod("-inf", nullptr));
    }
    if (len == 4u && (memcmp(s, ".nan", 4u) == 0 || memcmp(s, ".NaN", 4u) == 0 || memcmp(s, ".NAN", 4u) == 0)) {
        return summa_yaml_float(strtod("nan", nullptr));
    }

    /* Hex / Octal int */
    if (len > 2u && s[0] == '0' && s[1] == 'x') {
        uint64_t v  = 0u;
        bool     ok = true;
        for (size_t i = 2u; i < len; ++i) {
            int h = summa_yaml__hex(s[i]);
            if (h < 0 || v > (UINT64_MAX >> 4u)) {
                ok = false;
                break;
            }
            v = (v << 4u) | (uint64_t)h;
        }
        if (ok && v <= (uint64_t)INT64_MAX) {
            return summa_yaml_int((int64_t)v);
        }
    }
    if (len > 2u && s[0] == '0' && s[1] == 'o') {
        uint64_t v  = 0u;
        bool     ok = true;
        for (size_t i = 2u; i < len; ++i) {
            if (s[i] < '0' || s[i] > '7' || v > (UINT64_MAX >> 3u)) {
                ok = false;
                break;
            }
            v = (v << 3u) | (uint64_t)(s[i] - '0');
        }
        if (ok && v <= (uint64_t)INT64_MAX) {
            return summa_yaml_int((int64_t)v);
        }
    }

    /* Decimal int */
    size_t i = 0u;
    if (s[i] == '+' || s[i] == '-') {
        ++i;
    }
    if (i < len && isdigit((unsigned char)s[i])) {
        size_t j = i;
        while (j < len && isdigit((unsigned char)s[j])) {
            ++j;
        }
        if (j == len) {
            char* tmp = summa_yaml__strndup(s, len);
            if (tmp) {
                errno         = 0;
                char*     end = nullptr;
                long long v   = strtoll(tmp, &end, 10);
                bool      ok  = (errno == 0 && end && *end == '\0');
                free(tmp);
                if (ok) {
                    return summa_yaml_int((int64_t)v);
                }
            }
        }
    }

    /* Decimal / scientific float */
    i = 0u;
    if (s[i] == '+' || s[i] == '-') {
        ++i;
    }
    bool has_dot = false, has_exp = false, has_dig = false;
    while (i < len && isdigit((unsigned char)s[i])) {
        has_dig = true;
        ++i;
    }
    if (i < len && s[i] == '.') {
        has_dot = true;
        ++i;
        while (i < len && isdigit((unsigned char)s[i])) {
            has_dig = true;
            ++i;
        }
    }
    if (has_dig && i < len && (s[i] == 'e' || s[i] == 'E')) {
        has_exp = true;
        ++i;
        if (i < len && (s[i] == '+' || s[i] == '-')) {
            ++i;
        }
        bool exp_dig = false;
        while (i < len && isdigit((unsigned char)s[i])) {
            exp_dig = true;
            ++i;
        }
        if (!exp_dig) {
            has_exp = false;
            i       = 0u;
        }
    }
    if (has_dig && (has_dot || has_exp) && i == len) {
        char* tmp = summa_yaml__strndup(s, len);
        if (tmp) {
            double v = strtod(tmp, nullptr);
            free(tmp);
            return summa_yaml_float(v);
        }
    }

    return summa_yaml_string(s, len);
}

/* ── Parser State ─────────────────────────────────────────────────────────── */

typedef struct {
    char*          name;
    SummaYamlValue val;
} SummaYamlAnchor;

typedef struct {
    const char*              src;
    size_t                   len;
    size_t                   pos;
    size_t                   line;
    size_t                   col;
    SummaYamlParseOptions    opts;
    SummaYamlParseErrorInfo* err_info;
    SummaYamlAnchor*         anchors;
    size_t                   anchor_count;
    size_t                   alias_used;
} SummaYamlParser;

static void summa_yaml__anchors_free(SummaYamlParser* p) {
    for (size_t i = 0u; i < p->anchor_count; ++i) {
        free(p->anchors[i].name);
        summa_yaml_value_free(&p->anchors[i].val);
    }
    free(p->anchors);
    p->anchors      = nullptr;
    p->anchor_count = 0u;
}

static SummaYamlError summa_yaml__fail(SummaYamlParser* p, SummaYamlError err, const char* msg) {
    if (p->err_info) {
        p->err_info->line = p->line;
        p->err_info->col  = p->col;
        size_t n          = msg ? strlen(msg) : 0u;
        if (n >= sizeof(p->err_info->message)) {
            n = sizeof(p->err_info->message) - 1u;
        }
        if (n > 0u) {
            memcpy(p->err_info->message, msg, n);
        }
        p->err_info->message[n] = '\0';
    }
    return err;
}

static char summa_yaml__peek(const SummaYamlParser* p) {
    return p->pos < p->len ? p->src[p->pos] : '\0';
}

static char summa_yaml__get(SummaYamlParser* p) {
    if (p->pos >= p->len) {
        return '\0';
    }
    char ch = p->src[p->pos++];
    if (ch == '\n') {
        p->line++;
        p->col = 1u;
    } else {
        p->col++;
    }
    return ch;
}

static void summa_yaml__skip_inline_ws(SummaYamlParser* p) {
    while (p->pos < p->len && (p->src[p->pos] == ' ' || p->src[p->pos] == '\t')) {
        (void)summa_yaml__get(p);
    }
}

static void summa_yaml__skip_to_eol(SummaYamlParser* p) {
    while (p->pos < p->len && p->src[p->pos] != '\n') {
        (void)summa_yaml__get(p);
    }
    if (p->pos < p->len && p->src[p->pos] == '\n') {
        (void)summa_yaml__get(p);
    }
}

static bool summa_yaml__at_doc_marker(const SummaYamlParser* p, const char* mark) {
    if (p->col != 1u || p->pos + 3u > p->len || memcmp(p->src + p->pos, mark, 3u) != 0) {
        return false;
    }
    if (p->pos + 3u == p->len) {
        return true;
    }
    char next = p->src[p->pos + 3u];
    return next == ' ' || next == '\t' || next == '\r' || next == '\n';
}

static SummaYamlError summa_yaml__skip_blank_and_comments(SummaYamlParser* p) {
    for (;;) {
        size_t save_pos = p->pos;
        size_t save_ln  = p->line;
        size_t save_col = p->col;
        bool   saw_tab  = false;
        while (p->pos < p->len && (p->src[p->pos] == ' ' || p->src[p->pos] == '\t')) {
            if (p->src[p->pos] == '\t' && p->col >= 1u) {
                saw_tab = true;
            }
            (void)summa_yaml__get(p);
        }
        char ch = summa_yaml__peek(p);
        if (ch == '\r') {
            (void)summa_yaml__get(p);
            if (summa_yaml__peek(p) == '\n') {
                (void)summa_yaml__get(p);
            }
            continue;
        }
        if (ch == '\n') {
            (void)summa_yaml__get(p);
            continue;
        }
        if (ch == '#') {
            summa_yaml__skip_to_eol(p);
            continue;
        }
        if (ch == '\0' || summa_yaml__at_doc_marker(p, "---") || summa_yaml__at_doc_marker(p, "...")) {
            return SUMMA_YAML_OK;
        }
        if (saw_tab && save_col == 1u) {
            p->pos  = save_pos;
            p->line = save_ln;
            p->col  = save_col;
            return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "tabs not allowed for indentation");
        }
        return SUMMA_YAML_OK;
    }
}

static bool summa_yaml__anchor_set(SummaYamlParser* p, const char* name, size_t nlen, const SummaYamlValue* val) {
    for (size_t i = 0u; i < p->anchor_count; ++i) {
        if (strlen(p->anchors[i].name) == nlen && memcmp(p->anchors[i].name, name, nlen) == 0) {
            summa_yaml_value_free(&p->anchors[i].val);
            return summa_yaml_value_clone(val, &p->anchors[i].val);
        }
    }
    SummaYamlAnchor* next = (SummaYamlAnchor*)realloc(p->anchors, (p->anchor_count + 1u) * sizeof(SummaYamlAnchor));
    if (!next) {
        return false;
    }
    p->anchors = next;
    char* nc   = summa_yaml__strndup(name, nlen);
    if (!nc) {
        return false;
    }
    SummaYamlValue copy = summa_yaml_null();
    if (!summa_yaml_value_clone(val, &copy)) {
        free(nc);
        return false;
    }
    p->anchors[p->anchor_count++] = (SummaYamlAnchor){.name = nc, .val = copy};
    return true;
}

static const SummaYamlValue* summa_yaml__anchor_get(const SummaYamlParser* p, const char* name, size_t nlen) {
    for (size_t i = p->anchor_count; i > 0u; --i) {
        if (strlen(p->anchors[i - 1u].name) == nlen && memcmp(p->anchors[i - 1u].name, name, nlen) == 0) {
            return &p->anchors[i - 1u].val;
        }
    }
    return nullptr;
}

static bool summa_yaml__is_seq_dash(const SummaYamlParser* p) {
    if (summa_yaml__peek(p) != '-') {
        return false;
    }
    if (p->pos + 1u >= p->len) {
        return true;
    }
    char next = p->src[p->pos + 1u];
    return next == ' ' || next == '\t' || next == '\r' || next == '\n';
}

/* ── Quoted & Block Scalar Parsers ────────────────────────────────────────── */

static SummaYamlError summa_yaml__parse_single_quoted(SummaYamlParser* p, SummaYamlBuffer* out) {
    (void)summa_yaml__get(p); /* opening '\'' */
    for (;;) {
        if (p->pos >= p->len) {
            return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "unterminated single-quoted scalar");
        }
        char ch = summa_yaml__get(p);
        if (ch == '\'') {
            if (summa_yaml__peek(p) == '\'') {
                (void)summa_yaml__get(p);
                if (!summa_yaml__buf_char(out, '\'')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                continue;
            }
            if (!out->data && !summa_yaml__buf_append(out, "", 0u)) {
                return SUMMA_YAML_ERR_NOMEM;
            }
            return SUMMA_YAML_OK;
        }
        if (!summa_yaml__buf_char(out, ch)) {
            return SUMMA_YAML_ERR_NOMEM;
        }
    }
}

static SummaYamlError summa_yaml__parse_double_quoted(SummaYamlParser* p, SummaYamlBuffer* out) {
    (void)summa_yaml__get(p); /* opening '"' */
    for (;;) {
        if (p->pos >= p->len) {
            return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "unterminated double-quoted scalar");
        }
        char ch = summa_yaml__get(p);
        if (ch == '"') {
            if (!out->data && !summa_yaml__buf_append(out, "", 0u)) {
                return SUMMA_YAML_ERR_NOMEM;
            }
            return SUMMA_YAML_OK;
        }
        if (ch == '\\') {
            if (p->pos >= p->len) {
                return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "unterminated escape sequence");
            }
            char esc = summa_yaml__get(p);
            switch (esc) {
            case '\\':
            case '"':
            case '/':
            case ' ':
                if (!summa_yaml__buf_char(out, esc)) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case '0':
                if (!summa_yaml__buf_char(out, '\0')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'a':
                if (!summa_yaml__buf_char(out, '\a')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'b':
                if (!summa_yaml__buf_char(out, '\b')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 't':
            case '\t':
                if (!summa_yaml__buf_char(out, '\t')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'n':
                if (!summa_yaml__buf_char(out, '\n')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'v':
                if (!summa_yaml__buf_char(out, '\v')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'f':
                if (!summa_yaml__buf_char(out, '\f')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'r':
                if (!summa_yaml__buf_char(out, '\r')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'e':
                if (!summa_yaml__buf_char(out, '\x1B')) {
                    return SUMMA_YAML_ERR_NOMEM;
                }
                break;
            case 'x':
            case 'u':
            case 'U': {
                size_t   digits = (esc == 'x') ? 2u : (esc == 'u' ? 4u : 8u);
                uint32_t cp     = 0u;
                for (size_t d = 0u; d < digits; ++d) {
                    int hv = summa_yaml__hex(summa_yaml__get(p));
                    if (hv < 0) {
                        return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "invalid hex escape");
                    }
                    cp = (cp << 4u) | (uint32_t)hv;
                }
                if (!summa_yaml__buf_utf8(out, cp)) {
                    return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "invalid unicode code point");
                }
                break;
            }
            case '\n':
                summa_yaml__skip_inline_ws(p);
                break;
            default:
                return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "unknown escape sequence");
            }
            continue;
        }
        if (!summa_yaml__buf_char(out, ch)) {
            return SUMMA_YAML_ERR_NOMEM;
        }
    }
}

static SummaYamlError summa_yaml__parse_block_scalar(SummaYamlParser* p, int parent_indent, SummaYamlValue* out) {
    char style = summa_yaml__get(p); /* '|' or '>' */
    int  chomp = 0;                  /* 0=clip, -1=strip, 1=keep */
    int  exp_i = 0;
    for (int k = 0; k < 2; ++k) {
        char ch = summa_yaml__peek(p);
        if (ch == '-' && chomp == 0) {
            chomp = -1;
            (void)summa_yaml__get(p);
        } else if (ch == '+' && chomp == 0) {
            chomp = 1;
            (void)summa_yaml__get(p);
        } else if (ch >= '1' && ch <= '9' && exp_i == 0) {
            exp_i = ch - '0';
            (void)summa_yaml__get(p);
        }
    }
    summa_yaml__skip_inline_ws(p);
    if (summa_yaml__peek(p) == '#') {
        summa_yaml__skip_to_eol(p);
    } else if (summa_yaml__peek(p) == '\r') {
        (void)summa_yaml__get(p);
        if (summa_yaml__peek(p) == '\n') {
            (void)summa_yaml__get(p);
        }
    } else if (summa_yaml__peek(p) == '\n') {
        (void)summa_yaml__get(p);
    } else if (summa_yaml__peek(p) != '\0') {
        return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "unexpected character in block scalar header");
    }

    int content_indent = exp_i > 0 ? ((parent_indent < 0 ? 0 : parent_indent) + exp_i) : -1;
    typedef struct {
        char*  text;
        size_t len;
        bool   blank;
        bool   indented;
    } BlockLine;
    BlockLine* lines  = nullptr;
    size_t     nlines = 0u;
    size_t     cap    = 0u;

    while (p->pos < p->len) {
        size_t save_pos = p->pos;
        size_t save_ln  = p->line;
        size_t save_col = p->col;
        int    sp       = 0;
        while (p->pos < p->len && p->src[p->pos] == ' ') {
            (void)summa_yaml__get(p);
            sp++;
        }
        char ch = summa_yaml__peek(p);
        if (ch == '\r' || ch == '\n' || ch == '\0') {
            if (ch == '\r') {
                (void)summa_yaml__get(p);
                if (summa_yaml__peek(p) == '\n') {
                    (void)summa_yaml__get(p);
                }
            } else if (ch == '\n') {
                (void)summa_yaml__get(p);
            }
            if (nlines == cap) {
                size_t     nc = cap == 0u ? 8u : cap * 2u;
                BlockLine* nl = (BlockLine*)realloc(lines, nc * sizeof(BlockLine));
                if (!nl) {
                    goto oom;
                }
                lines = nl;
                cap   = nc;
            }
            size_t extra = (content_indent >= 0 && sp > content_indent) ? (size_t)(sp - content_indent) : 0u;
            char*  txt   = extra > 0u ? (char*)malloc(extra + 1u) : nullptr;
            if (extra > 0u && txt) {
                memset(txt, ' ', extra);
                txt[extra] = '\0';
            }
            lines[nlines++] = (BlockLine){.text = txt, .len = extra, .blank = (extra == 0u), .indented = (extra > 0u)};
            if (ch == '\0') {
                break;
            }
            continue;
        }
        if (content_indent < 0) {
            if (sp <= parent_indent) {
                p->pos  = save_pos;
                p->line = save_ln;
                p->col  = save_col;
                break;
            }
            content_indent = sp;
        } else if (sp < content_indent) {
            p->pos  = save_pos;
            p->line = save_ln;
            p->col  = save_col;
            break;
        }
        if (save_col == 1u && (sp == 0) &&
            (summa_yaml__at_doc_marker(p, "---") || summa_yaml__at_doc_marker(p, "..."))) {
            p->pos  = save_pos;
            p->line = save_ln;
            p->col  = save_col;
            break;
        }
        size_t start_off = save_pos + (size_t)content_indent;
        while (p->pos < p->len && p->src[p->pos] != '\n' && p->src[p->pos] != '\r') {
            (void)summa_yaml__get(p);
        }
        size_t ll = p->pos - start_off;
        if (summa_yaml__peek(p) == '\r') {
            (void)summa_yaml__get(p);
        }
        if (summa_yaml__peek(p) == '\n') {
            (void)summa_yaml__get(p);
        }
        if (nlines == cap) {
            size_t     nc = cap == 0u ? 8u : cap * 2u;
            BlockLine* nl = (BlockLine*)realloc(lines, nc * sizeof(BlockLine));
            if (!nl) {
                goto oom;
            }
            lines = nl;
            cap   = nc;
        }
        char* txt = summa_yaml__strndup(p->src + start_off, ll);
        if (!txt) {
            goto oom;
        }
        lines[nlines++] = (BlockLine){.text = txt, .len = ll, .blank = false, .indented = (sp > content_indent)};
    }

    size_t content_end = nlines;
    while (content_end > 0u && lines[content_end - 1u].blank) {
        content_end--;
    }

    SummaYamlBuffer buf = {0};
    (void)summa_yaml__buf_append(&buf, "", 0u);
    if (style == '|') {
        for (size_t i = 0u; i < content_end; ++i) {
            if (lines[i].text) {
                (void)summa_yaml__buf_append(&buf, lines[i].text, lines[i].len);
            }
            if (i + 1u < content_end) {
                (void)summa_yaml__buf_char(&buf, '\n');
            }
        }
    } else {
        for (size_t i = 0u; i < content_end; ++i) {
            if (lines[i].blank) {
                (void)summa_yaml__buf_char(&buf, '\n');
                continue;
            }
            if (lines[i].text) {
                (void)summa_yaml__buf_append(&buf, lines[i].text, lines[i].len);
            }
            if (i + 1u < content_end) {
                if (lines[i].indented || lines[i + 1u].indented) {
                    (void)summa_yaml__buf_char(&buf, '\n');
                } else if (!lines[i + 1u].blank) {
                    (void)summa_yaml__buf_char(&buf, ' ');
                }
            }
        }
    }
    if (chomp == 0 && content_end > 0u) {
        (void)summa_yaml__buf_char(&buf, '\n');
    } else if (chomp == 1) {
        if (content_end > 0u) {
            (void)summa_yaml__buf_char(&buf, '\n');
        }
        for (size_t i = content_end; i < nlines; ++i) {
            (void)summa_yaml__buf_char(&buf, '\n');
        }
    }

    for (size_t i = 0u; i < nlines; ++i) {
        free(lines[i].text);
    }
    free(lines);
    *out = summa_yaml_string(buf.data ? buf.data : "", buf.len);
    summa_yaml_buffer_free(&buf);
    return SUMMA_YAML_OK;

oom:
    for (size_t i = 0u; i < nlines; ++i) {
        free(lines[i].text);
    }
    free(lines);
    return SUMMA_YAML_ERR_NOMEM;
}

/* ── Recursive Descent Node Parser ────────────────────────────────────────── */

static SummaYamlError summa_yaml__parse_node(SummaYamlParser* p, int parent_indent, size_t depth, SummaYamlValue* out);
static SummaYamlError summa_yaml__parse_flow_node(SummaYamlParser* p, size_t depth, SummaYamlValue* out);

static SummaYamlError summa_yaml__apply_merges(SummaYamlValue* map, SummaYamlValue* merges) {
    for (size_t i = 0u; i < merges->as.seq.len; ++i) {
        const SummaYamlValue* src = &merges->as.seq.items[i];
        if (src->type == SUMMA_YAML_MAP) {
            for (size_t k = 0u; k < src->as.map.len; ++k) {
                const SummaYamlMapEntry* e = &src->as.map.entries[k];
                if (summa_yaml__map_find_idx(map, e->key, e->key_len) == SIZE_MAX) {
                    SummaYamlValue vcopy = summa_yaml_null();
                    if (!summa_yaml_value_clone(&e->val, &vcopy) ||
                        !summa_yaml_map_set(map, e->key, e->key_len, vcopy)) {
                        summa_yaml_value_free(&vcopy);
                        return SUMMA_YAML_ERR_NOMEM;
                    }
                }
            }
        } else if (src->type == SUMMA_YAML_SEQ) {
            for (size_t j = 0u; j < src->as.seq.len; ++j) {
                const SummaYamlValue* sub = &src->as.seq.items[j];
                if (sub->type == SUMMA_YAML_MAP) {
                    for (size_t k = 0u; k < sub->as.map.len; ++k) {
                        const SummaYamlMapEntry* e = &sub->as.map.entries[k];
                        if (summa_yaml__map_find_idx(map, e->key, e->key_len) == SIZE_MAX) {
                            SummaYamlValue vcopy = summa_yaml_null();
                            if (!summa_yaml_value_clone(&e->val, &vcopy) ||
                                !summa_yaml_map_set(map, e->key, e->key_len, vcopy)) {
                                summa_yaml_value_free(&vcopy);
                                return SUMMA_YAML_ERR_NOMEM;
                            }
                        }
                    }
                }
            }
        }
    }
    return SUMMA_YAML_OK;
}

static bool summa_yaml__line_has_mapping_colon(const SummaYamlParser* p) {
    size_t i = p->pos;
    if (i >= p->len) {
        return false;
    }
    char first = p->src[i];
    if (first == '\'' || first == '"') {
        char q = first;
        ++i;
        while (i < p->len && p->src[i] != '\n') {
            if (q == '"' && p->src[i] == '\\' && i + 1u < p->len) {
                i += 2u;
                continue;
            }
            if (p->src[i] == q) {
                if (q == '\'' && i + 1u < p->len && p->src[i + 1u] == '\'') {
                    i += 2u;
                    continue;
                }
                ++i;
                break;
            }
            ++i;
        }
        while (i < p->len && (p->src[i] == ' ' || p->src[i] == '\t')) {
            ++i;
        }
        return i < p->len && p->src[i] == ':' &&
               (i + 1u == p->len || p->src[i + 1u] == ' ' || p->src[i + 1u] == '\t' || p->src[i + 1u] == '\r' ||
                p->src[i + 1u] == '\n');
    }
    if (first == '[' || first == '{' || first == '|' || first == '>' || first == '&' || first == '*') {
        return false;
    }
    while (i < p->len && p->src[i] != '\n' && p->src[i] != '\r') {
        if (p->src[i] == '#' && i > p->pos && (p->src[i - 1u] == ' ' || p->src[i - 1u] == '\t')) {
            break;
        }
        if (p->src[i] == ':' && (i + 1u == p->len || p->src[i + 1u] == ' ' || p->src[i + 1u] == '\t' ||
                                 p->src[i + 1u] == '\r' || p->src[i + 1u] == '\n')) {
            return true;
        }
        ++i;
    }
    return false;
}

static void summa_yaml__trim_end(char* s, size_t* len) {
    while (*len > 0u && (s[*len - 1u] == ' ' || s[*len - 1u] == '\t' || s[*len - 1u] == '\r')) {
        (*len)--;
    }
    s[*len] = '\0';
}

static SummaYamlError summa_yaml__parse_flow_seq(SummaYamlParser* p, size_t depth, SummaYamlValue* out) {
    (void)summa_yaml__get(p); /* '[' */
    SummaYamlValue seq = summa_yaml_seq();
    for (;;) {
        SummaYamlError err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&seq);
            return err;
        }
        if (summa_yaml__peek(p) == ']') {
            (void)summa_yaml__get(p);
            *out = seq;
            return SUMMA_YAML_OK;
        }
        SummaYamlValue item = summa_yaml_null();
        err                 = summa_yaml__parse_flow_node(p, depth + 1u, &item);
        if (err != SUMMA_YAML_OK || !summa_yaml_seq_push(&seq, item)) {
            summa_yaml_value_free(&item);
            summa_yaml_value_free(&seq);
            return err == SUMMA_YAML_OK ? SUMMA_YAML_ERR_NOMEM : err;
        }
        err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&seq);
            return err;
        }
        if (summa_yaml__peek(p) == ',') {
            (void)summa_yaml__get(p);
            continue;
        }
        if (summa_yaml__peek(p) == ']') {
            (void)summa_yaml__get(p);
            *out = seq;
            return SUMMA_YAML_OK;
        }
        summa_yaml_value_free(&seq);
        return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "expected ',' or ']' in flow sequence");
    }
}

static SummaYamlError summa_yaml__parse_flow_map(SummaYamlParser* p, size_t depth, SummaYamlValue* out) {
    (void)summa_yaml__get(p); /* '{' */
    SummaYamlValue map    = summa_yaml_map();
    SummaYamlValue merges = summa_yaml_seq();
    for (;;) {
        SummaYamlError err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        if (summa_yaml__peek(p) == '}') {
            (void)summa_yaml__get(p);
            err = summa_yaml__apply_merges(&map, &merges);
            summa_yaml_value_free(&merges);
            if (err != SUMMA_YAML_OK) {
                summa_yaml_value_free(&map);
                return err;
            }
            *out = map;
            return SUMMA_YAML_OK;
        }
        SummaYamlBuffer kbuf   = {0};
        bool            quoted = false;
        if (summa_yaml__peek(p) == '"') {
            quoted = true;
            err    = summa_yaml__parse_double_quoted(p, &kbuf);
        } else if (summa_yaml__peek(p) == '\'') {
            quoted = true;
            err    = summa_yaml__parse_single_quoted(p, &kbuf);
        } else {
            while (p->pos < p->len && p->src[p->pos] != ':' && p->src[p->pos] != ',' && p->src[p->pos] != '}' &&
                   p->src[p->pos] != '\n') {
                (void)summa_yaml__buf_char(&kbuf, summa_yaml__get(p));
            }
            if (kbuf.data) {
                summa_yaml__trim_end(kbuf.data, &kbuf.len);
            }
        }
        if (err != SUMMA_YAML_OK) {
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        summa_yaml__skip_inline_ws(p);
        if (summa_yaml__peek(p) != ':') {
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "expected ':' in flow mapping");
        }
        (void)summa_yaml__get(p);
        err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        SummaYamlValue val = summa_yaml_null();
        err                = summa_yaml__parse_flow_node(p, depth + 1u, &val);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        const char* ks = kbuf.data ? kbuf.data : "";
        if (!quoted && kbuf.len == 2u && memcmp(ks, "<<", 2u) == 0) {
            (void)summa_yaml_seq_push(&merges, val);
        } else {
            if (!p->opts.allow_duplicate_keys && summa_yaml__map_find_idx(&map, ks, kbuf.len) != SIZE_MAX) {
                summa_yaml_value_free(&val);
                summa_yaml_buffer_free(&kbuf);
                summa_yaml_value_free(&merges);
                summa_yaml_value_free(&map);
                return summa_yaml__fail(p, SUMMA_YAML_ERR_DUPLICATE_KEY, "duplicate key in flow mapping");
            }
            if (!summa_yaml_map_set(&map, ks, kbuf.len, val)) {
                summa_yaml_value_free(&val);
                summa_yaml_buffer_free(&kbuf);
                summa_yaml_value_free(&merges);
                summa_yaml_value_free(&map);
                return SUMMA_YAML_ERR_NOMEM;
            }
        }
        summa_yaml_buffer_free(&kbuf);
        err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        if (summa_yaml__peek(p) == ',') {
            (void)summa_yaml__get(p);
            continue;
        }
        if (summa_yaml__peek(p) == '}') {
            (void)summa_yaml__get(p);
            err = summa_yaml__apply_merges(&map, &merges);
            summa_yaml_value_free(&merges);
            if (err != SUMMA_YAML_OK) {
                summa_yaml_value_free(&map);
                return err;
            }
            *out = map;
            return SUMMA_YAML_OK;
        }
        summa_yaml_value_free(&merges);
        summa_yaml_value_free(&map);
        return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "expected ',' or '}' in flow mapping");
    }
}

static SummaYamlError summa_yaml__parse_flow_node(SummaYamlParser* p, size_t depth, SummaYamlValue* out) {
    if (depth > p->opts.max_depth) {
        return summa_yaml__fail(p, SUMMA_YAML_ERR_DEPTH_LIMIT, "nesting depth exceeded");
    }
    char*  anchor_name = nullptr;
    size_t anchor_len  = 0u;
    if (summa_yaml__peek(p) == '&') {
        (void)summa_yaml__get(p);
        size_t st = p->pos;
        while (p->pos < p->len) {
            char c = p->src[p->pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '[' || c == ']' || c == '{' ||
                c == '}') {
                break;
            }
            (void)summa_yaml__get(p);
        }
        anchor_len  = p->pos - st;
        anchor_name = summa_yaml__strndup(p->src + st, anchor_len);
        (void)summa_yaml__skip_blank_and_comments(p);
    }
    if (summa_yaml__peek(p) == '*') {
        free(anchor_name);
        (void)summa_yaml__get(p);
        size_t st = p->pos;
        while (p->pos < p->len) {
            char c = p->src[p->pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '[' || c == ']' || c == '{' ||
                c == '}') {
                break;
            }
            (void)summa_yaml__get(p);
        }
        const SummaYamlValue* target = summa_yaml__anchor_get(p, p->src + st, p->pos - st);
        if (!target) {
            return summa_yaml__fail(p, SUMMA_YAML_ERR_UNRESOLVED_ALIAS, "unresolved alias");
        }
        if (!summa_yaml__clone_counted(target, out, &p->alias_used, p->opts.max_alias_expansions)) {
            return summa_yaml__fail(p, SUMMA_YAML_ERR_ALIAS_LIMIT, "alias expansion limit exceeded");
        }
        return SUMMA_YAML_OK;
    }
    SummaYamlError err = SUMMA_YAML_OK;
    char           ch  = summa_yaml__peek(p);
    if (ch == '[') {
        err = summa_yaml__parse_flow_seq(p, depth, out);
    } else if (ch == '{') {
        err = summa_yaml__parse_flow_map(p, depth, out);
    } else if (ch == '"') {
        SummaYamlBuffer sb = {0};
        err                = summa_yaml__parse_double_quoted(p, &sb);
        if (err == SUMMA_YAML_OK) {
            *out = summa_yaml_string(sb.data ? sb.data : "", sb.len);
        }
        summa_yaml_buffer_free(&sb);
    } else if (ch == '\'') {
        SummaYamlBuffer sb = {0};
        err                = summa_yaml__parse_single_quoted(p, &sb);
        if (err == SUMMA_YAML_OK) {
            *out = summa_yaml_string(sb.data ? sb.data : "", sb.len);
        }
        summa_yaml_buffer_free(&sb);
    } else {
        SummaYamlBuffer sb = {0};
        while (p->pos < p->len) {
            char c = p->src[p->pos];
            if (c == ',' || c == ']' || c == '}' || c == '\n' || c == '\r') {
                break;
            }
            if (c == '#' && sb.len > 0u && (sb.data[sb.len - 1u] == ' ' || sb.data[sb.len - 1u] == '\t')) {
                break;
            }
            (void)summa_yaml__buf_char(&sb, summa_yaml__get(p));
        }
        if (sb.data) {
            summa_yaml__trim_end(sb.data, &sb.len);
        }
        *out = summa_yaml__resolve_plain(sb.data ? sb.data : "", sb.len);
        summa_yaml_buffer_free(&sb);
    }
    if (err == SUMMA_YAML_OK && anchor_name) {
        if (!summa_yaml__anchor_set(p, anchor_name, anchor_len, out)) {
            err = SUMMA_YAML_ERR_NOMEM;
        }
    }
    free(anchor_name);
    return err;
}

static SummaYamlError
summa_yaml__parse_block_seq(SummaYamlParser* p, int seq_indent, size_t depth, SummaYamlValue* out) {
    SummaYamlValue seq = summa_yaml_seq();
    for (;;) {
        SummaYamlError err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&seq);
            return err;
        }
        if (p->pos >= p->len || summa_yaml__at_doc_marker(p, "---") || summa_yaml__at_doc_marker(p, "...")) {
            break;
        }
        int ind = (int)(p->col - 1u);
        if (ind < seq_indent || (ind == seq_indent && !summa_yaml__is_seq_dash(p)) || ind > seq_indent) {
            break;
        }
        (void)summa_yaml__get(p); /* '-' */
        summa_yaml__skip_inline_ws(p);
        SummaYamlValue item = summa_yaml_null();
        if (summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n' || summa_yaml__peek(p) == '#' ||
            summa_yaml__peek(p) == '\0') {
            if (summa_yaml__peek(p) == '#') {
                summa_yaml__skip_to_eol(p);
            } else if (summa_yaml__peek(p) != '\0') {
                summa_yaml__skip_to_eol(p);
            }
            err = summa_yaml__skip_blank_and_comments(p);
            if (err == SUMMA_YAML_OK && p->pos < p->len && !summa_yaml__at_doc_marker(p, "---") &&
                !summa_yaml__at_doc_marker(p, "...") && (int)(p->col - 1u) > seq_indent) {
                err = summa_yaml__parse_node(p, seq_indent, depth + 1u, &item);
            }
        } else {
            err = summa_yaml__parse_node(p, seq_indent, depth + 1u, &item);
        }
        if (err != SUMMA_YAML_OK || !summa_yaml_seq_push(&seq, item)) {
            summa_yaml_value_free(&item);
            summa_yaml_value_free(&seq);
            return err == SUMMA_YAML_OK ? SUMMA_YAML_ERR_NOMEM : err;
        }
    }
    *out = seq;
    return SUMMA_YAML_OK;
}

static SummaYamlError
summa_yaml__parse_block_map(SummaYamlParser* p, int map_indent, size_t depth, SummaYamlValue* out) {
    SummaYamlValue map    = summa_yaml_map();
    SummaYamlValue merges = summa_yaml_seq();
    for (;;) {
        SummaYamlError err = summa_yaml__skip_blank_and_comments(p);
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        if (p->pos >= p->len || summa_yaml__at_doc_marker(p, "---") || summa_yaml__at_doc_marker(p, "...")) {
            break;
        }
        int ind = (int)(p->col - 1u);
        if (ind != map_indent || !summa_yaml__line_has_mapping_colon(p)) {
            break;
        }

        SummaYamlBuffer kbuf   = {0};
        bool            quoted = false;
        if (summa_yaml__peek(p) == '"') {
            quoted = true;
            err    = summa_yaml__parse_double_quoted(p, &kbuf);
        } else if (summa_yaml__peek(p) == '\'') {
            quoted = true;
            err    = summa_yaml__parse_single_quoted(p, &kbuf);
        } else {
            while (p->pos < p->len && p->src[p->pos] != '\n' && p->src[p->pos] != '\r') {
                if (p->src[p->pos] == ':' &&
                    (p->pos + 1u == p->len || p->src[p->pos + 1u] == ' ' || p->src[p->pos + 1u] == '\t' ||
                     p->src[p->pos + 1u] == '\r' || p->src[p->pos + 1u] == '\n')) {
                    break;
                }
                (void)summa_yaml__buf_char(&kbuf, summa_yaml__get(p));
            }
            if (kbuf.data) {
                summa_yaml__trim_end(kbuf.data, &kbuf.len);
            }
        }
        if (err != SUMMA_YAML_OK) {
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        summa_yaml__skip_inline_ws(p);
        if (summa_yaml__peek(p) != ':') {
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return summa_yaml__fail(p, SUMMA_YAML_ERR_SYNTAX, "expected ':' after mapping key");
        }
        (void)summa_yaml__get(p); /* ':' */
        summa_yaml__skip_inline_ws(p);

        SummaYamlValue val = summa_yaml_null();
        char           ch  = summa_yaml__peek(p);
        if (ch == '\r' || ch == '\n' || ch == '#' || ch == '\0') {
            if (ch != '\0') {
                summa_yaml__skip_to_eol(p);
            }
            err = summa_yaml__skip_blank_and_comments(p);
            if (err == SUMMA_YAML_OK && p->pos < p->len && !summa_yaml__at_doc_marker(p, "---") &&
                !summa_yaml__at_doc_marker(p, "...")) {
                int next_ind = (int)(p->col - 1u);
                if (next_ind > map_indent || (next_ind == map_indent && summa_yaml__is_seq_dash(p))) {
                    err = summa_yaml__parse_node(p, map_indent, depth + 1u, &val);
                }
            }
        } else {
            err = summa_yaml__parse_node(p, map_indent, depth + 1u, &val);
        }
        if (err != SUMMA_YAML_OK) {
            summa_yaml_value_free(&val);
            summa_yaml_buffer_free(&kbuf);
            summa_yaml_value_free(&merges);
            summa_yaml_value_free(&map);
            return err;
        }
        const char* ks = kbuf.data ? kbuf.data : "";
        if (!quoted && kbuf.len == 2u && memcmp(ks, "<<", 2u) == 0) {
            (void)summa_yaml_seq_push(&merges, val);
        } else {
            if (!p->opts.allow_duplicate_keys && summa_yaml__map_find_idx(&map, ks, kbuf.len) != SIZE_MAX) {
                summa_yaml_value_free(&val);
                summa_yaml_buffer_free(&kbuf);
                summa_yaml_value_free(&merges);
                summa_yaml_value_free(&map);
                return summa_yaml__fail(p, SUMMA_YAML_ERR_DUPLICATE_KEY, "duplicate mapping key");
            }
            if (!summa_yaml_map_set(&map, ks, kbuf.len, val)) {
                summa_yaml_value_free(&val);
                summa_yaml_buffer_free(&kbuf);
                summa_yaml_value_free(&merges);
                summa_yaml_value_free(&map);
                return SUMMA_YAML_ERR_NOMEM;
            }
        }
        summa_yaml_buffer_free(&kbuf);
    }

    SummaYamlError err = summa_yaml__apply_merges(&map, &merges);
    summa_yaml_value_free(&merges);
    if (err != SUMMA_YAML_OK) {
        summa_yaml_value_free(&map);
        return err;
    }
    *out = map;
    return SUMMA_YAML_OK;
}

static SummaYamlError
summa_yaml__parse_node(SummaYamlParser* p, int parent_indent, size_t depth, SummaYamlValue* out) {
    if (depth > p->opts.max_depth) {
        return summa_yaml__fail(p, SUMMA_YAML_ERR_DEPTH_LIMIT, "nesting depth exceeded");
    }
    SummaYamlError err = summa_yaml__skip_blank_and_comments(p);
    if (err != SUMMA_YAML_OK) {
        return err;
    }
    if (p->pos >= p->len || summa_yaml__at_doc_marker(p, "---") || summa_yaml__at_doc_marker(p, "...")) {
        *out = summa_yaml_null();
        return SUMMA_YAML_OK;
    }

    int    cur_ind     = (int)(p->col - 1u);
    char*  anchor_name = nullptr;
    size_t anchor_len  = 0u;
    if (summa_yaml__peek(p) == '&') {
        (void)summa_yaml__get(p);
        size_t st = p->pos;
        while (p->pos < p->len) {
            char c = p->src[p->pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '[' || c == ']' || c == '{' ||
                c == '}') {
                break;
            }
            (void)summa_yaml__get(p);
        }
        anchor_len  = p->pos - st;
        anchor_name = summa_yaml__strndup(p->src + st, anchor_len);
        summa_yaml__skip_inline_ws(p);
        char next = summa_yaml__peek(p);
        if (next == '\r' || next == '\n' || next == '#' || next == '\0') {
            if (next != '\0') {
                summa_yaml__skip_to_eol(p);
            }
            err = summa_yaml__skip_blank_and_comments(p);
            if (err != SUMMA_YAML_OK) {
                free(anchor_name);
                return err;
            }
            cur_ind = (int)(p->col - 1u);
            if (p->pos >= p->len || summa_yaml__at_doc_marker(p, "---") || summa_yaml__at_doc_marker(p, "...") ||
                cur_ind <= parent_indent) {
                *out = summa_yaml_null();
                if (!summa_yaml__anchor_set(p, anchor_name, anchor_len, out)) {
                    free(anchor_name);
                    return SUMMA_YAML_ERR_NOMEM;
                }
                free(anchor_name);
                return SUMMA_YAML_OK;
            }
        }
    }

    if (summa_yaml__peek(p) == '*') {
        free(anchor_name);
        (void)summa_yaml__get(p);
        size_t st = p->pos;
        while (p->pos < p->len) {
            char c = p->src[p->pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '[' || c == ']' || c == '{' ||
                c == '}') {
                break;
            }
            (void)summa_yaml__get(p);
        }
        const SummaYamlValue* target = summa_yaml__anchor_get(p, p->src + st, p->pos - st);
        if (!target) {
            return summa_yaml__fail(p, SUMMA_YAML_ERR_UNRESOLVED_ALIAS, "unresolved alias");
        }
        if (!summa_yaml__clone_counted(target, out, &p->alias_used, p->opts.max_alias_expansions)) {
            return summa_yaml__fail(p, SUMMA_YAML_ERR_ALIAS_LIMIT, "alias expansion limit exceeded");
        }
        summa_yaml__skip_inline_ws(p);
        if (summa_yaml__peek(p) == '#' || summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n') {
            summa_yaml__skip_to_eol(p);
        }
        return SUMMA_YAML_OK;
    }

    char ch = summa_yaml__peek(p);
    if (summa_yaml__is_seq_dash(p)) {
        err = summa_yaml__parse_block_seq(p, cur_ind, depth, out);
    } else if (summa_yaml__line_has_mapping_colon(p)) {
        err = summa_yaml__parse_block_map(p, cur_ind, depth, out);
    } else if (ch == '[') {
        err = summa_yaml__parse_flow_seq(p, depth, out);
        if (err == SUMMA_YAML_OK) {
            summa_yaml__skip_inline_ws(p);
            if (summa_yaml__peek(p) == '#' || summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n') {
                summa_yaml__skip_to_eol(p);
            }
        }
    } else if (ch == '{') {
        err = summa_yaml__parse_flow_map(p, depth, out);
        if (err == SUMMA_YAML_OK) {
            summa_yaml__skip_inline_ws(p);
            if (summa_yaml__peek(p) == '#' || summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n') {
                summa_yaml__skip_to_eol(p);
            }
        }
    } else if (ch == '|' || ch == '>') {
        err = summa_yaml__parse_block_scalar(p, parent_indent, out);
    } else if (ch == '"') {
        SummaYamlBuffer sb = {0};
        err                = summa_yaml__parse_double_quoted(p, &sb);
        if (err == SUMMA_YAML_OK) {
            *out = summa_yaml_string(sb.data ? sb.data : "", sb.len);
            summa_yaml__skip_inline_ws(p);
            if (summa_yaml__peek(p) == '#' || summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n') {
                summa_yaml__skip_to_eol(p);
            }
        }
        summa_yaml_buffer_free(&sb);
    } else if (ch == '\'') {
        SummaYamlBuffer sb = {0};
        err                = summa_yaml__parse_single_quoted(p, &sb);
        if (err == SUMMA_YAML_OK) {
            *out = summa_yaml_string(sb.data ? sb.data : "", sb.len);
            summa_yaml__skip_inline_ws(p);
            if (summa_yaml__peek(p) == '#' || summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n') {
                summa_yaml__skip_to_eol(p);
            }
        }
        summa_yaml_buffer_free(&sb);
    } else {
        SummaYamlBuffer sb = {0};
        while (p->pos < p->len && p->src[p->pos] != '\n' && p->src[p->pos] != '\r') {
            if (p->src[p->pos] == '#' && sb.len > 0u &&
                (sb.data[sb.len - 1u] == ' ' || sb.data[sb.len - 1u] == '\t')) {
                break;
            }
            (void)summa_yaml__buf_char(&sb, summa_yaml__get(p));
        }
        if (sb.data) {
            summa_yaml__trim_end(sb.data, &sb.len);
        }
        *out = summa_yaml__resolve_plain(sb.data ? sb.data : "", sb.len);
        summa_yaml_buffer_free(&sb);
        if (summa_yaml__peek(p) == '#' || summa_yaml__peek(p) == '\r' || summa_yaml__peek(p) == '\n') {
            summa_yaml__skip_to_eol(p);
        }
    }

    if (err == SUMMA_YAML_OK && anchor_name) {
        if (!summa_yaml__anchor_set(p, anchor_name, anchor_len, out)) {
            err = SUMMA_YAML_ERR_NOMEM;
        }
    }
    free(anchor_name);
    return err;
}

SummaYamlError summa_yaml_parse_all(const char*                  src,
                                    size_t                       len,
                                    const SummaYamlParseOptions* opts,
                                    SummaYamlStream*             out,
                                    SummaYamlParseErrorInfo*     err_info) {
    if ((!src && len > 0u) || !out) {
        return SUMMA_YAML_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    SummaYamlParser p = {
        .src      = src ? src : "",
        .len      = len,
        .pos      = 0u,
        .line     = 1u,
        .col      = 1u,
        .opts     = opts ? *opts : summa_yaml_parse_options_default(),
        .err_info = err_info,
    };
    if (p.opts.max_depth == 0u) {
        p.opts.max_depth = SUMMA_YAML_DEFAULT_MAX_DEPTH;
    }
    if (p.opts.max_alias_expansions == 0u) {
        p.opts.max_alias_expansions = SUMMA_YAML_DEFAULT_MAX_ALIAS_EXPANSIONS;
    }

    SummaYamlError err = SUMMA_YAML_OK;
    for (;;) {
        err = summa_yaml__skip_blank_and_comments(&p);
        if (err != SUMMA_YAML_OK) {
            break;
        }
        /* Skip %YAML / %TAG directives */
        while (p.col == 1u && summa_yaml__peek(&p) == '%') {
            summa_yaml__skip_to_eol(&p);
            err = summa_yaml__skip_blank_and_comments(&p);
            if (err != SUMMA_YAML_OK) {
                goto cleanup;
            }
        }
        if (p.pos >= p.len) {
            break;
        }
        bool saw_start = false;
        if (summa_yaml__at_doc_marker(&p, "...")) {
            summa_yaml__skip_to_eol(&p);
            continue;
        }
        if (summa_yaml__at_doc_marker(&p, "---")) {
            saw_start = true;
            p.pos += 3u;
            p.col += 3u;
            summa_yaml__skip_to_eol(&p);
            err = summa_yaml__skip_blank_and_comments(&p);
            if (err != SUMMA_YAML_OK) {
                break;
            }
        }
        summa_yaml__anchors_free(&p);
        SummaYamlValue doc = summa_yaml_null();
        if (p.pos < p.len && !summa_yaml__at_doc_marker(&p, "---") && !summa_yaml__at_doc_marker(&p, "...")) {
            err = summa_yaml__parse_node(&p, -1, 0u, &doc);
            if (err != SUMMA_YAML_OK) {
                summa_yaml_value_free(&doc);
                break;
            }
        } else if (!saw_start) {
            break;
        }
        if (out->count == out->cap) {
            size_t          nc   = out->cap == 0u ? 4u : out->cap * 2u;
            SummaYamlValue* next = (SummaYamlValue*)realloc(out->docs, nc * sizeof(SummaYamlValue));
            if (!next) {
                summa_yaml_value_free(&doc);
                err = SUMMA_YAML_ERR_NOMEM;
                break;
            }
            out->docs = next;
            out->cap  = nc;
        }
        out->docs[out->count++] = doc;
        if (p.pos < p.len && summa_yaml__at_doc_marker(&p, "...")) {
            summa_yaml__skip_to_eol(&p);
        }
    }

cleanup:
    summa_yaml__anchors_free(&p);
    if (err != SUMMA_YAML_OK) {
        summa_yaml_stream_free(out);
    }
    return err;
}

SummaYamlError summa_yaml_parse(const char*                  src,
                                size_t                       len,
                                const SummaYamlParseOptions* opts,
                                SummaYamlValue*              out,
                                SummaYamlParseErrorInfo*     err_info) {
    if (!out) {
        return SUMMA_YAML_ERR_INVALID_ARG;
    }
    *out = summa_yaml_null();
    SummaYamlStream stream;
    SummaYamlError  err = summa_yaml_parse_all(src, len, opts, &stream, err_info);
    if (err != SUMMA_YAML_OK) {
        return err;
    }
    if (stream.count > 0u) {
        *out           = stream.docs[0];
        stream.docs[0] = summa_yaml_null();
    }
    summa_yaml_stream_free(&stream);
    return SUMMA_YAML_OK;
}

/* ── Emitter ──────────────────────────────────────────────────────────────── */

static bool summa_yaml__needs_quote(const char* s, size_t len, bool flow) {
    if (len == 0u) {
        return true;
    }
    if (s[0] == ' ' || s[0] == '\t' || s[len - 1u] == ' ' || s[len - 1u] == '\t') {
        return true;
    }
    char c0 = s[0];
    if (c0 == '#' || c0 == '&' || c0 == '*' || c0 == '!' || c0 == '|' || c0 == '>' || c0 == '\'' || c0 == '"' ||
        c0 == '%' || c0 == '@' || c0 == '`' || c0 == '-' || c0 == '?' || c0 == '[' || c0 == ']' || c0 == '{' ||
        c0 == '}' || c0 == ',') {
        return true;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c == 0x7Fu || c == '"' || c == '\'') {
            return true;
        }
        if (c == ':' && (i + 1u == len || s[i + 1u] == ' ' || s[i + 1u] == '\t')) {
            return true;
        }
        if (c == '#' && i > 0u && (s[i - 1u] == ' ' || s[i - 1u] == '\t')) {
            return true;
        }
        if (flow && (c == ',' || c == '[' || c == ']' || c == '{' || c == '}')) {
            return true;
        }
    }
    SummaYamlValue probe = summa_yaml__resolve_plain(s, len);
    bool           non_s = (probe.type != SUMMA_YAML_STRING);
    summa_yaml_value_free(&probe);
    return non_s;
}

static bool summa_yaml__emit_string(SummaYamlBuffer* out, const char* s, size_t len, bool flow) {
    if (!summa_yaml__needs_quote(s, len, flow)) {
        return summa_yaml__buf_append(out, s, len);
    }
    if (!summa_yaml__buf_char(out, '"')) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '"':
            if (!summa_yaml__buf_cstr(out, "\\\"")) {
                return false;
            }
            break;
        case '\\':
            if (!summa_yaml__buf_cstr(out, "\\\\")) {
                return false;
            }
            break;
        case '\n':
            if (!summa_yaml__buf_cstr(out, "\\n")) {
                return false;
            }
            break;
        case '\r':
            if (!summa_yaml__buf_cstr(out, "\\r")) {
                return false;
            }
            break;
        case '\t':
            if (!summa_yaml__buf_cstr(out, "\\t")) {
                return false;
            }
            break;
        case '\b':
            if (!summa_yaml__buf_cstr(out, "\\b")) {
                return false;
            }
            break;
        case '\f':
            if (!summa_yaml__buf_cstr(out, "\\f")) {
                return false;
            }
            break;
        default:
            if (c < 0x20u) {
                char              esc[5];
                static const char HEX[] = "0123456789abcdef";
                esc[0]                  = '\\';
                esc[1]                  = 'x';
                esc[2]                  = HEX[(c >> 4u) & 0xFu];
                esc[3]                  = HEX[c & 0xFu];
                esc[4]                  = '\0';
                if (!summa_yaml__buf_append(out, esc, 4u)) {
                    return false;
                }
            } else if (!summa_yaml__buf_char(out, (char)c)) {
                return false;
            }
            break;
        }
    }
    return summa_yaml__buf_char(out, '"');
}

static bool summa_yaml__emit_scalar(SummaYamlBuffer* out, const SummaYamlValue* v, bool flow) {
    char tmp[64];
    switch (v->type) {
    case SUMMA_YAML_NULL:
        return summa_yaml__buf_cstr(out, "null");
    case SUMMA_YAML_BOOL:
        return summa_yaml__buf_cstr(out, v->as.b ? "true" : "false");
    case SUMMA_YAML_INT: {
        int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)v->as.i);
        return n > 0 && summa_yaml__buf_append(out, tmp, (size_t)n);
    }
    case SUMMA_YAML_FLOAT: {
        double f = v->as.f;
        if (f != f) {
            return summa_yaml__buf_cstr(out, ".nan");
        }
        if (f > 1e308 && f == f * 2.0) {
            return summa_yaml__buf_cstr(out, ".inf");
        }
        if (f < -1e308 && f == f * 2.0) {
            return summa_yaml__buf_cstr(out, "-.inf");
        }
        int n = snprintf(tmp, sizeof(tmp), "%.17g", f);
        if (n <= 0) {
            return false;
        }
        if (!strchr(tmp, '.') && !strchr(tmp, 'e') && !strchr(tmp, 'E')) {
            return summa_yaml__buf_append(out, tmp, (size_t)n) && summa_yaml__buf_cstr(out, ".0");
        }
        return summa_yaml__buf_append(out, tmp, (size_t)n);
    }
    case SUMMA_YAML_STRING:
        return summa_yaml__emit_string(out, v->as.str.data ? v->as.str.data : "", v->as.str.len, flow);
    default:
        return false;
    }
}

static bool summa_yaml__emit_flow(SummaYamlBuffer* out, const SummaYamlValue* v) {
    if (v->type == SUMMA_YAML_SEQ) {
        if (!summa_yaml__buf_char(out, '[')) {
            return false;
        }
        for (size_t i = 0u; i < v->as.seq.len; ++i) {
            if (i > 0u && !summa_yaml__buf_cstr(out, ", ")) {
                return false;
            }
            if (!summa_yaml__emit_flow(out, &v->as.seq.items[i])) {
                return false;
            }
        }
        return summa_yaml__buf_char(out, ']');
    }
    if (v->type == SUMMA_YAML_MAP) {
        if (!summa_yaml__buf_char(out, '{')) {
            return false;
        }
        for (size_t i = 0u; i < v->as.map.len; ++i) {
            if (i > 0u && !summa_yaml__buf_cstr(out, ", ")) {
                return false;
            }
            const SummaYamlMapEntry* e = &v->as.map.entries[i];
            if (!summa_yaml__emit_string(out, e->key, e->key_len, true) || !summa_yaml__buf_cstr(out, ": ") ||
                !summa_yaml__emit_flow(out, &e->val)) {
                return false;
            }
        }
        return summa_yaml__buf_char(out, '}');
    }
    return summa_yaml__emit_scalar(out, v, true);
}

static bool summa_yaml__emit_block(SummaYamlBuffer* out, const SummaYamlValue* v, size_t indent, size_t step) {
    if (v->type == SUMMA_YAML_SEQ) {
        if (v->as.seq.len == 0u) {
            return summa_yaml__buf_cstr(out, "[]\n");
        }
        for (size_t i = 0u; i < v->as.seq.len; ++i) {
            const SummaYamlValue* item = &v->as.seq.items[i];
            if (!summa_yaml__buf_spaces(out, indent) || !summa_yaml__buf_cstr(out, "-")) {
                return false;
            }
            if (item->type == SUMMA_YAML_SEQ && item->as.seq.len > 0u) {
                if (!summa_yaml__buf_char(out, '\n') || !summa_yaml__emit_block(out, item, indent + step, step)) {
                    return false;
                }
            } else if (item->type == SUMMA_YAML_MAP && item->as.map.len > 0u) {
                if (!summa_yaml__buf_char(out, '\n') || !summa_yaml__emit_block(out, item, indent + step, step)) {
                    return false;
                }
            } else if (item->type == SUMMA_YAML_SEQ) {
                if (!summa_yaml__buf_cstr(out, " []\n")) {
                    return false;
                }
            } else if (item->type == SUMMA_YAML_MAP) {
                if (!summa_yaml__buf_cstr(out, " {}\n")) {
                    return false;
                }
            } else {
                if (!summa_yaml__buf_char(out, ' ') || !summa_yaml__emit_scalar(out, item, false) ||
                    !summa_yaml__buf_char(out, '\n')) {
                    return false;
                }
            }
        }
        return true;
    }
    if (v->type == SUMMA_YAML_MAP) {
        if (v->as.map.len == 0u) {
            return summa_yaml__buf_cstr(out, "{}\n");
        }
        for (size_t i = 0u; i < v->as.map.len; ++i) {
            const SummaYamlMapEntry* e = &v->as.map.entries[i];
            if (!summa_yaml__buf_spaces(out, indent) || !summa_yaml__emit_string(out, e->key, e->key_len, false) ||
                !summa_yaml__buf_char(out, ':')) {
                return false;
            }
            if (e->val.type == SUMMA_YAML_MAP && e->val.as.map.len > 0u) {
                if (!summa_yaml__buf_char(out, '\n') || !summa_yaml__emit_block(out, &e->val, indent + step, step)) {
                    return false;
                }
            } else if (e->val.type == SUMMA_YAML_SEQ && e->val.as.seq.len > 0u) {
                if (!summa_yaml__buf_char(out, '\n') || !summa_yaml__emit_block(out, &e->val, indent + step, step)) {
                    return false;
                }
            } else if (e->val.type == SUMMA_YAML_MAP) {
                if (!summa_yaml__buf_cstr(out, " {}\n")) {
                    return false;
                }
            } else if (e->val.type == SUMMA_YAML_SEQ) {
                if (!summa_yaml__buf_cstr(out, " []\n")) {
                    return false;
                }
            } else {
                if (!summa_yaml__buf_char(out, ' ') || !summa_yaml__emit_scalar(out, &e->val, false) ||
                    !summa_yaml__buf_char(out, '\n')) {
                    return false;
                }
            }
        }
        return true;
    }
    return summa_yaml__buf_spaces(out, indent) && summa_yaml__emit_scalar(out, v, false) &&
           summa_yaml__buf_char(out, '\n');
}

SummaYamlError summa_yaml_emit(const SummaYamlValue* val, const SummaYamlEmitOptions* opts, SummaYamlBuffer* out) {
    if (!val || !out) {
        return SUMMA_YAML_ERR_INVALID_ARG;
    }
    SummaYamlEmitOptions eff = opts ? *opts : summa_yaml_emit_options_default();
    if (eff.indent == 0u) {
        eff.indent = SUMMA_YAML_DEFAULT_INDENT;
    }
    SummaYamlBuffer buf = {0};
    bool            ok  = true;
    if (eff.explicit_doc_markers) {
        ok = summa_yaml__buf_cstr(&buf, "---\n");
    }
    if (ok) {
        ok = eff.flow_style ? (summa_yaml__emit_flow(&buf, val) && summa_yaml__buf_char(&buf, '\n'))
                            : summa_yaml__emit_block(&buf, val, 0u, eff.indent);
    }
    if (ok && eff.explicit_doc_markers) {
        ok = summa_yaml__buf_cstr(&buf, "...\n");
    }
    if (!ok) {
        summa_yaml_buffer_free(&buf);
        return SUMMA_YAML_ERR_NOMEM;
    }
    *out = buf;
    return SUMMA_YAML_OK;
}

SummaYamlError
summa_yaml_emit_all(const SummaYamlStream* stream, const SummaYamlEmitOptions* opts, SummaYamlBuffer* out) {
    if (!stream || !out) {
        return SUMMA_YAML_ERR_INVALID_ARG;
    }
    SummaYamlEmitOptions eff = opts ? *opts : summa_yaml_emit_options_default();
    if (eff.indent == 0u) {
        eff.indent = SUMMA_YAML_DEFAULT_INDENT;
    }
    SummaYamlBuffer buf = {0};
    (void)summa_yaml__buf_append(&buf, "", 0u);
    for (size_t i = 0u; i < stream->count; ++i) {
        bool ok =
            (i > 0u || eff.explicit_doc_markers || stream->count > 1u) ? summa_yaml__buf_cstr(&buf, "---\n") : true;
        if (ok) {
            ok = eff.flow_style ? (summa_yaml__emit_flow(&buf, &stream->docs[i]) && summa_yaml__buf_char(&buf, '\n'))
                                : summa_yaml__emit_block(&buf, &stream->docs[i], 0u, eff.indent);
        }
        if (!ok) {
            summa_yaml_buffer_free(&buf);
            return SUMMA_YAML_ERR_NOMEM;
        }
    }
    if (eff.explicit_doc_markers && stream->count > 0u) {
        if (!summa_yaml__buf_cstr(&buf, "...\n")) {
            summa_yaml_buffer_free(&buf);
            return SUMMA_YAML_ERR_NOMEM;
        }
    }
    *out = buf;
    return SUMMA_YAML_OK;
}

#endif /* SUMMA_YAML_IMPLEMENTATION_ONCE */
#endif /* SUMMA_YAML_IMPLEMENTATION */
