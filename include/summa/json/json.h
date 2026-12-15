#ifndef SUMMA_JSON_H
#define SUMMA_JSON_H

/*
 * summa/json/json.h — Strict RFC 8259 JSON parser, DOM, and serializer.
 * Single-file STB-style C23 library. No external dependencies.
 * Define SUMMA_JSON_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SUMMA_JSON_DEFAULT_MAX_DEPTH
#define SUMMA_JSON_DEFAULT_MAX_DEPTH 256u
#endif

/* ── Types ───────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_JSON_NULL = 0,
    SUMMA_JSON_BOOL,
    SUMMA_JSON_NUMBER,
    SUMMA_JSON_STRING,
    SUMMA_JSON_ARRAY,
    SUMMA_JSON_OBJECT,
} SummaJsonType;

typedef struct SummaJsonValue  SummaJsonValue;
typedef struct SummaJsonMember SummaJsonMember;

typedef struct {
    char*  data;
    size_t len;
} SummaJsonString;

typedef struct {
    SummaJsonValue* items;
    size_t          len;
    size_t          cap;
} SummaJsonArray;

typedef struct {
    SummaJsonMember* entries;
    size_t           len;
    size_t           cap;
} SummaJsonObject;

struct SummaJsonValue {
    SummaJsonType type;
    union {
        bool            boolean;
        double          number;
        SummaJsonString string;
        SummaJsonArray  array;
        SummaJsonObject object;
    } as;
};

struct SummaJsonMember {
    char*          key;
    size_t         key_len;
    SummaJsonValue value;
};

typedef struct {
    size_t offset;
    size_t line;
    size_t col;
    char   message[128];
} SummaJsonError;

typedef struct {
    bool           ok;
    SummaJsonValue value;
    SummaJsonError error;
} SummaJsonResult;

typedef struct {
    size_t max_depth;
    bool   allow_trailing_garbage;
} SummaJsonParseOptions;

typedef struct {
    bool   ok;
    char*  data;
    size_t len;
} SummaJsonStringResult;

/* ── Parser API ──────────────────────────────────────────────────────────── */

SummaJsonParseOptions summa_json_default_parse_options(void);
SummaJsonResult       summa_json_parse_opts(const char* input, size_t len, const SummaJsonParseOptions* opts);
SummaJsonResult       summa_json_parse(const char* input, size_t len);
SummaJsonResult       summa_json_parse_cstr(const char* input);

/* ── DOM Constructors, Query, Mutation & Free ────────────────────────────── */

SummaJsonValue summa_json_null(void);
SummaJsonValue summa_json_bool(bool value);
SummaJsonValue summa_json_number(double value);
SummaJsonValue summa_json_string(const char* str);
SummaJsonValue summa_json_string_n(const char* str, size_t len);
SummaJsonValue summa_json_array(void);
SummaJsonValue summa_json_object(void);

void           summa_json_free(SummaJsonValue* val);
SummaJsonValue summa_json_clone(const SummaJsonValue* val, bool* ok);
bool           summa_json_equals(const SummaJsonValue* a, const SummaJsonValue* b);

size_t                summa_json_array_len(const SummaJsonValue* arr);
const SummaJsonValue* summa_json_array_get(const SummaJsonValue* arr, size_t index);
SummaJsonValue*       summa_json_array_get_mut(SummaJsonValue* arr, size_t index);
bool                  summa_json_array_push(SummaJsonValue* arr, SummaJsonValue item);

size_t                summa_json_object_len(const SummaJsonValue* obj);
const SummaJsonValue* summa_json_object_get(const SummaJsonValue* obj, const char* key);
const SummaJsonValue* summa_json_object_get_n(const SummaJsonValue* obj, const char* key, size_t key_len);
SummaJsonValue*       summa_json_object_get_mut(SummaJsonValue* obj, const char* key);
bool                  summa_json_object_has(const SummaJsonValue* obj, const char* key);
bool                  summa_json_object_set(SummaJsonValue* obj, const char* key, SummaJsonValue value);
bool        summa_json_object_set_n(SummaJsonValue* obj, const char* key, size_t key_len, SummaJsonValue value);
bool        summa_json_object_remove(SummaJsonValue* obj, const char* key);
bool        summa_json_object_remove_n(SummaJsonValue* obj, const char* key, size_t key_len);
const char* summa_json_object_key_at(const SummaJsonValue* obj, size_t index, size_t* out_len);
const SummaJsonValue* summa_json_object_value_at(const SummaJsonValue* obj, size_t index);

/* ── Serializer API ──────────────────────────────────────────────────────── */

SummaJsonStringResult summa_json_stringify(const SummaJsonValue* val, bool pretty);
void                  summa_json_free_string(SummaJsonStringResult* res);

#endif /* SUMMA_JSON_H */

/* ── Implementation ──────────────────────────────────────────────────────── */
#ifdef SUMMA_JSON_IMPLEMENTATION
#ifndef SUMMA_JSON_IMPLEMENTATION_ONCE
#define SUMMA_JSON_IMPLEMENTATION_ONCE

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_JSON__SAFETY_DEPTH 1024u

/* ── Internal Allocation & Writer Helpers ────────────────────────────────── */

static char* summa_json__dup_bytes(const char* const src, const size_t len) {
    if (len == SIZE_MAX || (!src && len > 0u)) {
        return nullptr;
    }
    char* out = (char*)malloc(len + 1u);
    if (!out) {
        return nullptr;
    }
    if (len > 0u) {
        memcpy(out, src, len);
    }
    out[len] = '\0';
    return out;
}

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaJsonWriter;

static bool summa_json__writer_reserve(SummaJsonWriter* const w, const size_t extra) {
    if (extra > SIZE_MAX - w->len) {
        return false;
    }
    const size_t needed = w->len + extra;
    if (needed <= w->cap) {
        return true;
    }
    size_t new_cap = w->cap == 0u ? 64u : w->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* resized = (char*)realloc(w->data, new_cap);
    if (!resized) {
        return false;
    }
    w->data = resized;
    w->cap  = new_cap;
    return true;
}

static bool summa_json__writer_byte(SummaJsonWriter* const w, const char b) {
    if (!summa_json__writer_reserve(w, 1u)) {
        return false;
    }
    w->data[w->len++] = b;
    return true;
}

static bool summa_json__writer_bytes(SummaJsonWriter* const w, const char* const src, const size_t len) {
    if (len == 0u) {
        return true;
    }
    if (!summa_json__writer_reserve(w, len)) {
        return false;
    }
    memcpy(w->data + w->len, src, len);
    w->len += len;
    return true;
}

static bool summa_json__writer_cstr(SummaJsonWriter* const w, const char* const s) {
    return summa_json__writer_bytes(w, s, strlen(s));
}

static bool summa_json__writer_indent(SummaJsonWriter* const w, const size_t indent) {
    for (size_t i = 0u; i < indent; i++) {
        if (!summa_json__writer_bytes(w, "  ", 2u)) {
            return false;
        }
    }
    return true;
}

/* ── DOM Constructors, Query, Mutation & Free ────────────────────────────── */

SummaJsonValue summa_json_null(void) {
    return (SummaJsonValue){.type = SUMMA_JSON_NULL};
}

SummaJsonValue summa_json_bool(const bool value) {
    return (SummaJsonValue){.type = SUMMA_JSON_BOOL, .as.boolean = value};
}

SummaJsonValue summa_json_number(const double value) {
    return (SummaJsonValue){.type = SUMMA_JSON_NUMBER, .as.number = value};
}

SummaJsonValue summa_json_string(const char* const str) {
    if (!str) {
        return summa_json_string_n("", 0u);
    }
    return summa_json_string_n(str, strlen(str));
}

SummaJsonValue summa_json_string_n(const char* const str, const size_t len) {
    char* copy = summa_json__dup_bytes(str, len);
    if (!copy) {
        return summa_json_null();
    }
    return (SummaJsonValue){
        .type      = SUMMA_JSON_STRING,
        .as.string = {.data = copy, .len = len},
    };
}

SummaJsonValue summa_json_array(void) {
    return (SummaJsonValue){
        .type     = SUMMA_JSON_ARRAY,
        .as.array = {.items = nullptr, .len = 0u, .cap = 0u},
    };
}

SummaJsonValue summa_json_object(void) {
    return (SummaJsonValue){
        .type      = SUMMA_JSON_OBJECT,
        .as.object = {.entries = nullptr, .len = 0u, .cap = 0u},
    };
}

void summa_json_free(SummaJsonValue* const val) {
    if (!val) {
        return;
    }
    switch (val->type) {
    case SUMMA_JSON_NULL:
    case SUMMA_JSON_BOOL:
    case SUMMA_JSON_NUMBER:
        break;
    case SUMMA_JSON_STRING:
        free(val->as.string.data);
        break;
    case SUMMA_JSON_ARRAY:
        for (size_t i = 0u; i < val->as.array.len; i++) {
            summa_json_free(&val->as.array.items[i]);
        }
        free(val->as.array.items);
        break;
    case SUMMA_JSON_OBJECT:
        for (size_t i = 0u; i < val->as.object.len; i++) {
            free(val->as.object.entries[i].key);
            summa_json_free(&val->as.object.entries[i].value);
        }
        free(val->as.object.entries);
        break;
    }
    *val = summa_json_null();
}

static bool summa_json__clone_depth(const SummaJsonValue* const val, SummaJsonValue* const out, const size_t depth) {
    if (!val || !out || depth > SUMMA_JSON__SAFETY_DEPTH) {
        return false;
    }
    switch (val->type) {
    case SUMMA_JSON_NULL:
        *out = summa_json_null();
        return true;
    case SUMMA_JSON_BOOL:
        *out = summa_json_bool(val->as.boolean);
        return true;
    case SUMMA_JSON_NUMBER:
        *out = summa_json_number(val->as.number);
        return true;
    case SUMMA_JSON_STRING: {
        char* copy = summa_json__dup_bytes(val->as.string.data, val->as.string.len);
        if (!copy) {
            return false;
        }
        *out = (SummaJsonValue){
            .type      = SUMMA_JSON_STRING,
            .as.string = {.data = copy, .len = val->as.string.len},
        };
        return true;
    }
    case SUMMA_JSON_ARRAY: {
        SummaJsonValue res = summa_json_array();
        if (val->as.array.len > 0u) {
            if (val->as.array.len > SIZE_MAX / sizeof(SummaJsonValue)) {
                return false;
            }
            res.as.array.items = (SummaJsonValue*)calloc(val->as.array.len, sizeof(SummaJsonValue));
            if (!res.as.array.items) {
                return false;
            }
            res.as.array.cap = val->as.array.len;
            for (size_t i = 0u; i < val->as.array.len; i++) {
                SummaJsonValue cloned = summa_json_null();
                if (!summa_json__clone_depth(&val->as.array.items[i], &cloned, depth + 1u)) {
                    summa_json_free(&res);
                    return false;
                }
                res.as.array.items[res.as.array.len++] = cloned;
            }
        }
        *out = res;
        return true;
    }
    case SUMMA_JSON_OBJECT: {
        SummaJsonValue res = summa_json_object();
        if (val->as.object.len > 0u) {
            if (val->as.object.len > SIZE_MAX / sizeof(SummaJsonMember)) {
                return false;
            }
            res.as.object.entries = (SummaJsonMember*)calloc(val->as.object.len, sizeof(SummaJsonMember));
            if (!res.as.object.entries) {
                return false;
            }
            res.as.object.cap = val->as.object.len;
            for (size_t i = 0u; i < val->as.object.len; i++) {
                const SummaJsonMember* src_entry = &val->as.object.entries[i];
                char*                  key_copy  = summa_json__dup_bytes(src_entry->key, src_entry->key_len);
                if (!key_copy) {
                    summa_json_free(&res);
                    return false;
                }
                SummaJsonValue cloned_val = summa_json_null();
                if (!summa_json__clone_depth(&src_entry->value, &cloned_val, depth + 1u)) {
                    free(key_copy);
                    summa_json_free(&res);
                    return false;
                }
                res.as.object.entries[res.as.object.len++] = (SummaJsonMember){
                    .key     = key_copy,
                    .key_len = src_entry->key_len,
                    .value   = cloned_val,
                };
            }
        }
        *out = res;
        return true;
    }
    }
    return false;
}

SummaJsonValue summa_json_clone(const SummaJsonValue* const val, bool* const ok) {
    if (ok) {
        *ok = false;
    }
    SummaJsonValue out = summa_json_null();
    if (!summa_json__clone_depth(val, &out, 0u)) {
        return summa_json_null();
    }
    if (ok) {
        *ok = true;
    }
    return out;
}

static bool
summa_json__equals_depth(const SummaJsonValue* const a, const SummaJsonValue* const b, const size_t depth) {
    if (a == b) {
        return true;
    }
    if (!a || !b || depth > SUMMA_JSON__SAFETY_DEPTH || a->type != b->type) {
        return false;
    }
    switch (a->type) {
    case SUMMA_JSON_NULL:
        return true;
    case SUMMA_JSON_BOOL:
        return a->as.boolean == b->as.boolean;
    case SUMMA_JSON_NUMBER:
        if (isnan(a->as.number) && isnan(b->as.number)) {
            return true;
        }
        return a->as.number == b->as.number;
    case SUMMA_JSON_STRING:
        if (a->as.string.len != b->as.string.len) {
            return false;
        }
        return a->as.string.len == 0u || memcmp(a->as.string.data, b->as.string.data, a->as.string.len) == 0;
    case SUMMA_JSON_ARRAY:
        if (a->as.array.len != b->as.array.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.array.len; i++) {
            if (!summa_json__equals_depth(&a->as.array.items[i], &b->as.array.items[i], depth + 1u)) {
                return false;
            }
        }
        return true;
    case SUMMA_JSON_OBJECT:
        if (a->as.object.len != b->as.object.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.object.len; i++) {
            const SummaJsonMember* entry = &a->as.object.entries[i];
            const SummaJsonValue*  bv    = summa_json_object_get_n(b, entry->key, entry->key_len);
            if (!bv || !summa_json__equals_depth(&entry->value, bv, depth + 1u)) {
                return false;
            }
        }
        return true;
    }
    return false;
}

bool summa_json_equals(const SummaJsonValue* const a, const SummaJsonValue* const b) {
    return summa_json__equals_depth(a, b, 0u);
}

size_t summa_json_array_len(const SummaJsonValue* const arr) {
    if (!arr || arr->type != SUMMA_JSON_ARRAY) {
        return 0u;
    }
    return arr->as.array.len;
}

const SummaJsonValue* summa_json_array_get(const SummaJsonValue* const arr, const size_t index) {
    if (!arr || arr->type != SUMMA_JSON_ARRAY || index >= arr->as.array.len) {
        return nullptr;
    }
    return &arr->as.array.items[index];
}

SummaJsonValue* summa_json_array_get_mut(SummaJsonValue* const arr, const size_t index) {
    if (!arr || arr->type != SUMMA_JSON_ARRAY || index >= arr->as.array.len) {
        return nullptr;
    }
    return &arr->as.array.items[index];
}

bool summa_json_array_push(SummaJsonValue* const arr, const SummaJsonValue item) {
    if (!arr || arr->type != SUMMA_JSON_ARRAY) {
        return false;
    }
    if (arr->as.array.len == arr->as.array.cap) {
        if (arr->as.array.cap > SIZE_MAX / 2u) {
            return false;
        }
        const size_t new_cap = arr->as.array.cap == 0u ? 8u : arr->as.array.cap * 2u;
        if (new_cap > SIZE_MAX / sizeof(SummaJsonValue)) {
            return false;
        }
        SummaJsonValue* resized = (SummaJsonValue*)realloc(arr->as.array.items, new_cap * sizeof(SummaJsonValue));
        if (!resized) {
            return false;
        }
        arr->as.array.items = resized;
        arr->as.array.cap   = new_cap;
    }
    arr->as.array.items[arr->as.array.len++] = item;
    return true;
}

static bool summa_json__object_find(const SummaJsonValue* const obj,
                                    const char* const           key,
                                    const size_t                key_len,
                                    size_t* const               out_idx) {
    if (!obj || obj->type != SUMMA_JSON_OBJECT || (!key && key_len > 0u)) {
        return false;
    }
    for (size_t i = 0u; i < obj->as.object.len; i++) {
        const SummaJsonMember* e = &obj->as.object.entries[i];
        if (e->key_len == key_len && (key_len == 0u || memcmp(e->key, key, key_len) == 0)) {
            if (out_idx) {
                *out_idx = i;
            }
            return true;
        }
    }
    return false;
}

size_t summa_json_object_len(const SummaJsonValue* const obj) {
    if (!obj || obj->type != SUMMA_JSON_OBJECT) {
        return 0u;
    }
    return obj->as.object.len;
}

const SummaJsonValue* summa_json_object_get(const SummaJsonValue* const obj, const char* const key) {
    if (!key) {
        return nullptr;
    }
    return summa_json_object_get_n(obj, key, strlen(key));
}

const SummaJsonValue*
summa_json_object_get_n(const SummaJsonValue* const obj, const char* const key, const size_t key_len) {
    size_t idx = 0u;
    if (!summa_json__object_find(obj, key, key_len, &idx)) {
        return nullptr;
    }
    return &obj->as.object.entries[idx].value;
}

SummaJsonValue* summa_json_object_get_mut(SummaJsonValue* const obj, const char* const key) {
    if (!key) {
        return nullptr;
    }
    size_t idx = 0u;
    if (!summa_json__object_find(obj, key, strlen(key), &idx)) {
        return nullptr;
    }
    return &obj->as.object.entries[idx].value;
}

bool summa_json_object_has(const SummaJsonValue* const obj, const char* const key) {
    return summa_json_object_get(obj, key) != nullptr;
}

static bool summa_json__object_set_owned(SummaJsonValue* const obj,
                                         char* const           owned_key,
                                         const size_t          key_len,
                                         const SummaJsonValue  value) {
    size_t idx = 0u;
    if (summa_json__object_find(obj, owned_key, key_len, &idx)) {
        summa_json_free(&obj->as.object.entries[idx].value);
        free(owned_key);
        obj->as.object.entries[idx].value = value;
        return true;
    }
    if (obj->as.object.len == obj->as.object.cap) {
        if (obj->as.object.cap > SIZE_MAX / 2u) {
            return false;
        }
        const size_t new_cap = obj->as.object.cap == 0u ? 8u : obj->as.object.cap * 2u;
        if (new_cap > SIZE_MAX / sizeof(SummaJsonMember)) {
            return false;
        }
        SummaJsonMember* resized =
            (SummaJsonMember*)realloc(obj->as.object.entries, new_cap * sizeof(SummaJsonMember));
        if (!resized) {
            return false;
        }
        obj->as.object.entries = resized;
        obj->as.object.cap     = new_cap;
    }
    obj->as.object.entries[obj->as.object.len++] = (SummaJsonMember){
        .key     = owned_key,
        .key_len = key_len,
        .value   = value,
    };
    return true;
}

bool summa_json_object_set(SummaJsonValue* const obj, const char* const key, const SummaJsonValue value) {
    if (!key) {
        return false;
    }
    return summa_json_object_set_n(obj, key, strlen(key), value);
}

bool summa_json_object_set_n(SummaJsonValue* const obj,
                             const char* const     key,
                             const size_t          key_len,
                             const SummaJsonValue  value) {
    if (!obj || obj->type != SUMMA_JSON_OBJECT || (!key && key_len > 0u)) {
        return false;
    }
    size_t idx = 0u;
    if (summa_json__object_find(obj, key, key_len, &idx)) {
        summa_json_free(&obj->as.object.entries[idx].value);
        obj->as.object.entries[idx].value = value;
        return true;
    }
    char* key_copy = summa_json__dup_bytes(key, key_len);
    if (!key_copy) {
        return false;
    }
    if (!summa_json__object_set_owned(obj, key_copy, key_len, value)) {
        free(key_copy);
        return false;
    }
    return true;
}

bool summa_json_object_remove(SummaJsonValue* const obj, const char* const key) {
    if (!key) {
        return false;
    }
    return summa_json_object_remove_n(obj, key, strlen(key));
}

bool summa_json_object_remove_n(SummaJsonValue* const obj, const char* const key, const size_t key_len) {
    size_t idx = 0u;
    if (!summa_json__object_find(obj, key, key_len, &idx)) {
        return false;
    }
    free(obj->as.object.entries[idx].key);
    summa_json_free(&obj->as.object.entries[idx].value);
    const size_t tail = obj->as.object.len - idx - 1u;
    if (tail > 0u) {
        memmove(&obj->as.object.entries[idx], &obj->as.object.entries[idx + 1u], tail * sizeof(SummaJsonMember));
    }
    obj->as.object.len--;
    return true;
}

const char* summa_json_object_key_at(const SummaJsonValue* const obj, const size_t index, size_t* const out_len) {
    if (out_len) {
        *out_len = 0u;
    }
    if (!obj || obj->type != SUMMA_JSON_OBJECT || index >= obj->as.object.len) {
        return nullptr;
    }
    if (out_len) {
        *out_len = obj->as.object.entries[index].key_len;
    }
    return obj->as.object.entries[index].key;
}

const SummaJsonValue* summa_json_object_value_at(const SummaJsonValue* const obj, const size_t index) {
    if (!obj || obj->type != SUMMA_JSON_OBJECT || index >= obj->as.object.len) {
        return nullptr;
    }
    return &obj->as.object.entries[index].value;
}

/* ── Strict RFC 8259 Parser ──────────────────────────────────────────────── */

typedef struct {
    const char*    src;
    size_t         len;
    size_t         pos;
    size_t         line;
    size_t         col;
    size_t         max_depth;
    SummaJsonError error;
} SummaJsonParser;

static bool summa_json__fail(
    SummaJsonParser* const p, const size_t offset, const size_t line, const size_t col, const char* const msg) {
    p->error.offset = offset;
    p->error.line   = line;
    p->error.col    = col;
    size_t msg_len  = strlen(msg);
    if (msg_len >= sizeof(p->error.message)) {
        msg_len = sizeof(p->error.message) - 1u;
    }
    if (msg_len > 0u) {
        memcpy(p->error.message, msg, msg_len);
    }
    p->error.message[msg_len] = '\0';
    return false;
}

static bool summa_json__fail_here(SummaJsonParser* const p, const char* const msg) {
    return summa_json__fail(p, p->pos, p->line, p->col, msg);
}

static void summa_json__advance(SummaJsonParser* const p) {
    if (p->pos >= p->len) {
        return;
    }
    if (p->src[p->pos] == '\n') {
        p->line++;
        p->col = 1u;
    } else {
        p->col++;
    }
    p->pos++;
}

static void summa_json__skip_ws(SummaJsonParser* const p) {
    while (p->pos < p->len) {
        const unsigned char c = (unsigned char)p->src[p->pos];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            summa_json__advance(p);
        } else {
            break;
        }
    }
}

static bool summa_json__is_ascii_digit(const unsigned char c) {
    return c >= '0' && c <= '9';
}

static int summa_json__hex_val(const unsigned char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (int)(c - 'a' + 10);
    }
    if (c >= 'A' && c <= 'F') {
        return (int)(c - 'A' + 10);
    }
    return -1;
}

static bool summa_json__parse_hex4(
    SummaJsonParser* const p, uint16_t* const out, const size_t esc_off, const size_t esc_line, const size_t esc_col) {
    if (p->len - p->pos < 4u) {
        return summa_json__fail(p, esc_off, esc_line, esc_col, "incomplete \\uXXXX escape in string");
    }
    uint32_t acc = 0u;
    for (size_t i = 0u; i < 4u; i++) {
        const int d = summa_json__hex_val((unsigned char)p->src[p->pos]);
        if (d < 0) {
            return summa_json__fail(p, p->pos, p->line, p->col, "invalid hex digit in \\uXXXX escape");
        }
        acc = (acc << 4) | (uint32_t)d;
        summa_json__advance(p);
    }
    *out = (uint16_t)acc;
    return true;
}

static bool summa_json__encode_utf8(SummaJsonWriter* const w, const uint32_t cp) {
    if (cp <= 0x7Fu) {
        return summa_json__writer_byte(w, (char)cp);
    }
    if (cp <= 0x7FFu) {
        const char bytes[2] = {
            (char)(0xC0u | (cp >> 6)),
            (char)(0x80u | (cp & 0x3Fu)),
        };
        return summa_json__writer_bytes(w, bytes, 2u);
    }
    if (cp <= 0xFFFFu) {
        const char bytes[3] = {
            (char)(0xE0u | (cp >> 12)),
            (char)(0x80u | ((cp >> 6) & 0x3Fu)),
            (char)(0x80u | (cp & 0x3Fu)),
        };
        return summa_json__writer_bytes(w, bytes, 3u);
    }
    const char bytes[4] = {
        (char)(0xF0u | (cp >> 18)),
        (char)(0x80u | ((cp >> 12) & 0x3Fu)),
        (char)(0x80u | ((cp >> 6) & 0x3Fu)),
        (char)(0x80u | (cp & 0x3Fu)),
    };
    return summa_json__writer_bytes(w, bytes, 4u);
}

static bool summa_json__is_utf8_cont(const unsigned char c) {
    return (c & 0xC0u) == 0x80u;
}

static bool summa_json__copy_utf8_seq(SummaJsonParser* const p, SummaJsonWriter* const w) {
    const unsigned char b0 = (unsigned char)p->src[p->pos];
    size_t              seq_len;
    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        seq_len = 2u;
    } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
        seq_len = 3u;
    } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
        seq_len = 4u;
    } else {
        return summa_json__fail_here(p, "invalid UTF-8 leading byte in string");
    }

    if (p->len - p->pos < seq_len) {
        return summa_json__fail_here(p, "truncated UTF-8 sequence in string");
    }

    const unsigned char b1 = (unsigned char)p->src[p->pos + 1u];
    if (seq_len == 2u) {
        if (!summa_json__is_utf8_cont(b1)) {
            return summa_json__fail_here(p, "invalid UTF-8 continuation byte in string");
        }
    } else if (seq_len == 3u) {
        const unsigned char b2 = (unsigned char)p->src[p->pos + 2u];
        if ((b0 == 0xE0u && (b1 < 0xA0u || b1 > 0xBFu)) || (b0 == 0xEDu && (b1 < 0x80u || b1 > 0x9Fu)) ||
            (b0 != 0xE0u && b0 != 0xEDu && !summa_json__is_utf8_cont(b1)) || !summa_json__is_utf8_cont(b2)) {
            return summa_json__fail_here(p, "invalid UTF-8 3-byte sequence in string");
        }
    } else {
        const unsigned char b2 = (unsigned char)p->src[p->pos + 2u];
        const unsigned char b3 = (unsigned char)p->src[p->pos + 3u];
        if ((b0 == 0xF0u && (b1 < 0x90u || b1 > 0xBFu)) || (b0 == 0xF4u && (b1 < 0x80u || b1 > 0x8Fu)) ||
            (b0 != 0xF0u && b0 != 0xF4u && !summa_json__is_utf8_cont(b1)) || !summa_json__is_utf8_cont(b2) ||
            !summa_json__is_utf8_cont(b3)) {
            return summa_json__fail_here(p, "invalid UTF-8 4-byte sequence in string");
        }
    }

    if (!summa_json__writer_bytes(w, p->src + p->pos, seq_len)) {
        return summa_json__fail_here(p, "out of memory");
    }
    for (size_t i = 0u; i < seq_len; i++) {
        summa_json__advance(p);
    }
    return true;
}

static bool summa_json__parse_string_raw(SummaJsonParser* const p, char** const out_data, size_t* const out_len) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->col;

    summa_json__advance(p); /* consume opening '"' */

    SummaJsonWriter w = {};
    while (p->pos < p->len) {
        const unsigned char c = (unsigned char)p->src[p->pos];
        if (c == '"') {
            summa_json__advance(p);
            const size_t str_len = w.len;
            if (!summa_json__writer_byte(&w, '\0')) {
                free(w.data);
                return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
            }
            *out_data = w.data;
            *out_len  = str_len;
            return true;
        }
        if (c < 0x20u) {
            free(w.data);
            return summa_json__fail_here(p, "unescaped control character in string");
        }
        if (c == '\\') {
            const size_t esc_off  = p->pos;
            const size_t esc_line = p->line;
            const size_t esc_col  = p->col;
            summa_json__advance(p);
            if (p->pos >= p->len) {
                free(w.data);
                return summa_json__fail(p, esc_off, esc_line, esc_col, "unterminated escape sequence in string");
            }
            const unsigned char esc = (unsigned char)p->src[p->pos];
            summa_json__advance(p);
            switch (esc) {
            case '"':
                if (!summa_json__writer_byte(&w, '"')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case '\\':
                if (!summa_json__writer_byte(&w, '\\')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case '/':
                if (!summa_json__writer_byte(&w, '/')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case 'b':
                if (!summa_json__writer_byte(&w, '\b')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case 'f':
                if (!summa_json__writer_byte(&w, '\f')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case 'n':
                if (!summa_json__writer_byte(&w, '\n')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case 'r':
                if (!summa_json__writer_byte(&w, '\r')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case 't':
                if (!summa_json__writer_byte(&w, '\t')) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            case 'u': {
                uint16_t u1 = 0u;
                if (!summa_json__parse_hex4(p, &u1, esc_off, esc_line, esc_col)) {
                    free(w.data);
                    return false;
                }
                uint32_t cp = (uint32_t)u1;
                if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
                    if (p->len - p->pos < 2u || p->src[p->pos] != '\\' || p->src[p->pos + 1u] != 'u') {
                        free(w.data);
                        return summa_json__fail(p, esc_off, esc_line, esc_col, "lone high surrogate in string");
                    }
                    const size_t pair_off  = p->pos;
                    const size_t pair_line = p->line;
                    const size_t pair_col  = p->col;
                    summa_json__advance(p);
                    summa_json__advance(p);
                    uint16_t u2 = 0u;
                    if (!summa_json__parse_hex4(p, &u2, pair_off, pair_line, pair_col)) {
                        free(w.data);
                        return false;
                    }
                    if (u2 < 0xDC00u || u2 > 0xDFFFu) {
                        free(w.data);
                        return summa_json__fail(
                            p, pair_off, pair_line, pair_col, "invalid low surrogate in surrogate pair");
                    }
                    cp = 0x10000u + (((uint32_t)(u1 - 0xD800u) << 10) | (uint32_t)(u2 - 0xDC00u));
                } else if (u1 >= 0xDC00u && u1 <= 0xDFFFu) {
                    free(w.data);
                    return summa_json__fail(p, esc_off, esc_line, esc_col, "lone low surrogate in string");
                }
                if (!summa_json__encode_utf8(&w, cp)) {
                    free(w.data);
                    return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
                }
                break;
            }
            default:
                free(w.data);
                return summa_json__fail(p, esc_off, esc_line, esc_col, "invalid escape sequence in string");
            }
        } else if (c >= 0x80u) {
            if (!summa_json__copy_utf8_seq(p, &w)) {
                free(w.data);
                return false;
            }
        } else {
            if (!summa_json__writer_byte(&w, (char)c)) {
                free(w.data);
                return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
            }
            summa_json__advance(p);
        }
    }

    free(w.data);
    return summa_json__fail(p, start_off, start_line, start_col, "unterminated string literal");
}

static bool summa_json__parse_literal(SummaJsonParser* const p,
                                      const char* const      expected,
                                      const size_t           exp_len,
                                      const SummaJsonValue   val,
                                      SummaJsonValue* const  out) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->col;
    if (p->len - p->pos < exp_len || memcmp(p->src + p->pos, expected, exp_len) != 0) {
        return summa_json__fail(p, start_off, start_line, start_col, "invalid literal");
    }
    for (size_t i = 0u; i < exp_len; i++) {
        summa_json__advance(p);
    }
    *out = val;
    return true;
}

static bool summa_json__parse_number(SummaJsonParser* const p, SummaJsonValue* const out) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->col;

    if (p->pos < p->len && p->src[p->pos] == '-') {
        summa_json__advance(p);
    }
    if (p->pos >= p->len || !summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
        return summa_json__fail(p, start_off, start_line, start_col, "invalid number");
    }
    if (p->src[p->pos] == '0') {
        summa_json__advance(p);
        if (p->pos < p->len && summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
            return summa_json__fail_here(p, "leading zeros are not allowed in numbers");
        }
    } else {
        while (p->pos < p->len && summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
            summa_json__advance(p);
        }
    }

    if (p->pos < p->len && p->src[p->pos] == '.') {
        summa_json__advance(p);
        if (p->pos >= p->len || !summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
            return summa_json__fail_here(p, "expected digit after decimal point");
        }
        while (p->pos < p->len && summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
            summa_json__advance(p);
        }
    }

    if (p->pos < p->len && (p->src[p->pos] == 'e' || p->src[p->pos] == 'E')) {
        summa_json__advance(p);
        if (p->pos < p->len && (p->src[p->pos] == '+' || p->src[p->pos] == '-')) {
            summa_json__advance(p);
        }
        if (p->pos >= p->len || !summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
            return summa_json__fail_here(p, "expected digit in exponent");
        }
        while (p->pos < p->len && summa_json__is_ascii_digit((unsigned char)p->src[p->pos])) {
            summa_json__advance(p);
        }
    }

    const size_t tok_len = p->pos - start_off;
    char         stack_buf[128];
    char*        heap_buf = nullptr;
    char*        tmp      = stack_buf;
    if (tok_len >= sizeof(stack_buf)) {
        heap_buf = summa_json__dup_bytes(p->src + start_off, tok_len);
        if (!heap_buf) {
            return summa_json__fail(p, start_off, start_line, start_col, "out of memory");
        }
        tmp = heap_buf;
    } else {
        memcpy(stack_buf, p->src + start_off, tok_len);
        stack_buf[tok_len] = '\0';
    }

    errno          = 0;
    char*      end = nullptr;
    double     val = strtod(tmp, &end);
    const bool ok  = (end == tmp + tok_len) && isfinite(val);
    free(heap_buf);
    if (!ok) {
        return summa_json__fail(p, start_off, start_line, start_col, "number out of range");
    }

    *out = summa_json_number(val);
    return true;
}

static bool summa_json__parse_value(SummaJsonParser* const p, SummaJsonValue* const out, const size_t depth);

static bool summa_json__parse_array(SummaJsonParser* const p, SummaJsonValue* const out, const size_t depth) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->col;

    if (depth >= p->max_depth) {
        return summa_json__fail(p, start_off, start_line, start_col, "maximum nesting depth exceeded");
    }

    summa_json__advance(p); /* consume '[' */
    SummaJsonValue arr = summa_json_array();

    summa_json__skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == ']') {
        summa_json__advance(p);
        *out = arr;
        return true;
    }

    for (;;) {
        SummaJsonValue elem = summa_json_null();
        if (!summa_json__parse_value(p, &elem, depth + 1u)) {
            summa_json_free(&arr);
            return false;
        }
        if (!summa_json_array_push(&arr, elem)) {
            summa_json_free(&elem);
            summa_json_free(&arr);
            return summa_json__fail_here(p, "out of memory");
        }

        summa_json__skip_ws(p);
        if (p->pos >= p->len) {
            summa_json_free(&arr);
            return summa_json__fail(p, start_off, start_line, start_col, "unterminated array");
        }
        if (p->src[p->pos] == ']') {
            summa_json__advance(p);
            *out = arr;
            return true;
        }
        if (p->src[p->pos] != ',') {
            summa_json_free(&arr);
            return summa_json__fail_here(p, "expected ',' or ']' in array");
        }
        summa_json__advance(p); /* consume ',' */
        summa_json__skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == ']') {
            summa_json_free(&arr);
            return summa_json__fail_here(p, "trailing comma in array");
        }
    }
}

static bool summa_json__parse_object(SummaJsonParser* const p, SummaJsonValue* const out, const size_t depth) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->col;

    if (depth >= p->max_depth) {
        return summa_json__fail(p, start_off, start_line, start_col, "maximum nesting depth exceeded");
    }

    summa_json__advance(p); /* consume '{' */
    SummaJsonValue obj = summa_json_object();

    summa_json__skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == '}') {
        summa_json__advance(p);
        *out = obj;
        return true;
    }

    for (;;) {
        summa_json__skip_ws(p);
        if (p->pos >= p->len) {
            summa_json_free(&obj);
            return summa_json__fail(p, start_off, start_line, start_col, "unterminated object");
        }
        if (p->src[p->pos] != '"') {
            summa_json_free(&obj);
            return summa_json__fail_here(
                p, p->src[p->pos] == '}' ? "trailing comma in object" : "expected string key in object");
        }

        char*  key     = nullptr;
        size_t key_len = 0u;
        if (!summa_json__parse_string_raw(p, &key, &key_len)) {
            summa_json_free(&obj);
            return false;
        }

        summa_json__skip_ws(p);
        if (p->pos >= p->len || p->src[p->pos] != ':') {
            free(key);
            summa_json_free(&obj);
            return summa_json__fail_here(p, "expected ':' after object key");
        }
        summa_json__advance(p); /* consume ':' */

        SummaJsonValue val = summa_json_null();
        if (!summa_json__parse_value(p, &val, depth + 1u)) {
            free(key);
            summa_json_free(&obj);
            return false;
        }

        if (!summa_json__object_set_owned(&obj, key, key_len, val)) {
            free(key);
            summa_json_free(&val);
            summa_json_free(&obj);
            return summa_json__fail_here(p, "out of memory");
        }

        summa_json__skip_ws(p);
        if (p->pos >= p->len) {
            summa_json_free(&obj);
            return summa_json__fail(p, start_off, start_line, start_col, "unterminated object");
        }
        if (p->src[p->pos] == '}') {
            summa_json__advance(p);
            *out = obj;
            return true;
        }
        if (p->src[p->pos] != ',') {
            summa_json_free(&obj);
            return summa_json__fail_here(p, "expected ',' or '}' in object");
        }
        summa_json__advance(p); /* consume ',' */
        summa_json__skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == '}') {
            summa_json_free(&obj);
            return summa_json__fail_here(p, "trailing comma in object");
        }
    }
}

static bool summa_json__parse_value(SummaJsonParser* const p, SummaJsonValue* const out, const size_t depth) {
    summa_json__skip_ws(p);
    if (p->pos >= p->len) {
        return summa_json__fail_here(p, "unexpected end of input");
    }

    const unsigned char c = (unsigned char)p->src[p->pos];
    switch (c) {
    case 'n':
        return summa_json__parse_literal(p, "null", 4u, summa_json_null(), out);
    case 't':
        return summa_json__parse_literal(p, "true", 4u, summa_json_bool(true), out);
    case 'f':
        return summa_json__parse_literal(p, "false", 5u, summa_json_bool(false), out);
    case '"': {
        char*  data = nullptr;
        size_t len  = 0u;
        if (!summa_json__parse_string_raw(p, &data, &len)) {
            return false;
        }
        *out = (SummaJsonValue){
            .type      = SUMMA_JSON_STRING,
            .as.string = {.data = data, .len = len},
        };
        return true;
    }
    case '[':
        return summa_json__parse_array(p, out, depth);
    case '{':
        return summa_json__parse_object(p, out, depth);
    default:
        if (c == '-' || summa_json__is_ascii_digit(c)) {
            return summa_json__parse_number(p, out);
        }
        return summa_json__fail_here(p, "unexpected character");
    }
}

SummaJsonParseOptions summa_json_default_parse_options(void) {
    return (SummaJsonParseOptions){
        .max_depth              = SUMMA_JSON_DEFAULT_MAX_DEPTH,
        .allow_trailing_garbage = false,
    };
}

SummaJsonResult
summa_json_parse_opts(const char* const input, const size_t len, const SummaJsonParseOptions* const opts) {
    SummaJsonParser p = {
        .src       = input,
        .len       = len,
        .pos       = 0u,
        .line      = 1u,
        .col       = 1u,
        .max_depth = (opts && opts->max_depth > 0u) ? opts->max_depth : SUMMA_JSON_DEFAULT_MAX_DEPTH,
        .error     = {.offset = 0u, .line = 1u, .col = 1u, .message = {}},
    };
    const bool allow_trailing = opts ? opts->allow_trailing_garbage : false;

    if (!input && len > 0u) {
        summa_json__fail(&p, 0u, 1u, 1u, "null input pointer with non-zero length");
        return (SummaJsonResult){.ok = false, .value = summa_json_null(), .error = p.error};
    }
    if (!input) {
        summa_json__fail(&p, 0u, 1u, 1u, "unexpected end of input");
        return (SummaJsonResult){.ok = false, .value = summa_json_null(), .error = p.error};
    }

    SummaJsonValue root = summa_json_null();
    if (!summa_json__parse_value(&p, &root, 0u)) {
        return (SummaJsonResult){.ok = false, .value = summa_json_null(), .error = p.error};
    }

    if (!allow_trailing) {
        summa_json__skip_ws(&p);
        if (p.pos < p.len) {
            summa_json_free(&root);
            summa_json__fail_here(&p, "unexpected trailing content after root value");
            return (SummaJsonResult){.ok = false, .value = summa_json_null(), .error = p.error};
        }
    }

    return (SummaJsonResult){
        .ok    = true,
        .value = root,
        .error = {.offset = 0u, .line = 0u, .col = 0u, .message = {}},
    };
}

SummaJsonResult summa_json_parse(const char* const input, const size_t len) {
    return summa_json_parse_opts(input, len, nullptr);
}

SummaJsonResult summa_json_parse_cstr(const char* const input) {
    if (!input) {
        return summa_json_parse_opts(nullptr, 0u, nullptr);
    }
    return summa_json_parse_opts(input, strlen(input), nullptr);
}

/* ── Serializer ──────────────────────────────────────────────────────────── */

static bool summa_json__write_escaped_str(SummaJsonWriter* const w, const char* const data, const size_t len) {
    static const char hex_digits[] = "0123456789abcdef";
    if (!summa_json__writer_byte(w, '"')) {
        return false;
    }
    for (size_t i = 0u; i < len; i++) {
        const unsigned char b = (unsigned char)data[i];
        switch (b) {
        case '"':
            if (!summa_json__writer_bytes(w, "\\\"", 2u)) {
                return false;
            }
            break;
        case '\\':
            if (!summa_json__writer_bytes(w, "\\\\", 2u)) {
                return false;
            }
            break;
        case '\b':
            if (!summa_json__writer_bytes(w, "\\b", 2u)) {
                return false;
            }
            break;
        case '\f':
            if (!summa_json__writer_bytes(w, "\\f", 2u)) {
                return false;
            }
            break;
        case '\n':
            if (!summa_json__writer_bytes(w, "\\n", 2u)) {
                return false;
            }
            break;
        case '\r':
            if (!summa_json__writer_bytes(w, "\\r", 2u)) {
                return false;
            }
            break;
        case '\t':
            if (!summa_json__writer_bytes(w, "\\t", 2u)) {
                return false;
            }
            break;
        default:
            if (b < 0x20u) {
                const char esc[6] = {'\\', 'u', '0', '0', hex_digits[(b >> 4) & 0x0Fu], hex_digits[b & 0x0Fu]};
                if (!summa_json__writer_bytes(w, esc, 6u)) {
                    return false;
                }
            } else if (!summa_json__writer_byte(w, (char)b)) {
                return false;
            }
            break;
        }
    }
    return summa_json__writer_byte(w, '"');
}

static bool summa_json__write_number(SummaJsonWriter* const w, const double num) {
    if (!isfinite(num)) {
        return false;
    }
    char buf[64];
    int  n = snprintf(buf, sizeof(buf), "%.15g", num);
    if (n <= 0 || (size_t)n >= sizeof(buf)) {
        return false;
    }
    char*        end       = nullptr;
    const double roundtrip = strtod(buf, &end);
    if (end != buf + n || roundtrip != num || (signbit(roundtrip) != signbit(num))) {
        n = snprintf(buf, sizeof(buf), "%.17g", num);
        if (n <= 0 || (size_t)n >= sizeof(buf)) {
            return false;
        }
    }
    return summa_json__writer_bytes(w, buf, (size_t)n);
}

static bool summa_json__stringify_node(SummaJsonWriter* const      w,
                                       const SummaJsonValue* const val,
                                       const bool                  pretty,
                                       const size_t                indent,
                                       const size_t                depth) {
    if (!val || depth > SUMMA_JSON__SAFETY_DEPTH) {
        return false;
    }
    switch (val->type) {
    case SUMMA_JSON_NULL:
        return summa_json__writer_cstr(w, "null");
    case SUMMA_JSON_BOOL:
        return summa_json__writer_cstr(w, val->as.boolean ? "true" : "false");
    case SUMMA_JSON_NUMBER:
        return summa_json__write_number(w, val->as.number);
    case SUMMA_JSON_STRING:
        return summa_json__write_escaped_str(w, val->as.string.data, val->as.string.len);
    case SUMMA_JSON_ARRAY:
        if (val->as.array.len == 0u) {
            return summa_json__writer_bytes(w, "[]", 2u);
        }
        if (!summa_json__writer_byte(w, '[')) {
            return false;
        }
        for (size_t i = 0u; i < val->as.array.len; i++) {
            if (i > 0u && !summa_json__writer_byte(w, ',')) {
                return false;
            }
            if (pretty) {
                if (!summa_json__writer_byte(w, '\n') || !summa_json__writer_indent(w, indent + 1u)) {
                    return false;
                }
            }
            if (!summa_json__stringify_node(w, &val->as.array.items[i], pretty, indent + 1u, depth + 1u)) {
                return false;
            }
        }
        if (pretty) {
            if (!summa_json__writer_byte(w, '\n') || !summa_json__writer_indent(w, indent)) {
                return false;
            }
        }
        return summa_json__writer_byte(w, ']');
    case SUMMA_JSON_OBJECT:
        if (val->as.object.len == 0u) {
            return summa_json__writer_bytes(w, "{}", 2u);
        }
        if (!summa_json__writer_byte(w, '{')) {
            return false;
        }
        for (size_t i = 0u; i < val->as.object.len; i++) {
            const SummaJsonMember* entry = &val->as.object.entries[i];
            if (i > 0u && !summa_json__writer_byte(w, ',')) {
                return false;
            }
            if (pretty) {
                if (!summa_json__writer_byte(w, '\n') || !summa_json__writer_indent(w, indent + 1u)) {
                    return false;
                }
            }
            if (!summa_json__write_escaped_str(w, entry->key, entry->key_len)) {
                return false;
            }
            if (!summa_json__writer_bytes(w, pretty ? ": " : ":", pretty ? 2u : 1u)) {
                return false;
            }
            if (!summa_json__stringify_node(w, &entry->value, pretty, indent + 1u, depth + 1u)) {
                return false;
            }
        }
        if (pretty) {
            if (!summa_json__writer_byte(w, '\n') || !summa_json__writer_indent(w, indent)) {
                return false;
            }
        }
        return summa_json__writer_byte(w, '}');
    }
    return false;
}

SummaJsonStringResult summa_json_stringify(const SummaJsonValue* const val, const bool pretty) {
    if (!val) {
        return (SummaJsonStringResult){.ok = false, .data = nullptr, .len = 0u};
    }
    SummaJsonWriter w = {};
    if (!summa_json__stringify_node(&w, val, pretty, 0u, 0u)) {
        free(w.data);
        return (SummaJsonStringResult){.ok = false, .data = nullptr, .len = 0u};
    }
    const size_t str_len = w.len;
    if (!summa_json__writer_byte(&w, '\0')) {
        free(w.data);
        return (SummaJsonStringResult){.ok = false, .data = nullptr, .len = 0u};
    }
    return (SummaJsonStringResult){
        .ok   = true,
        .data = w.data,
        .len  = str_len,
    };
}

void summa_json_free_string(SummaJsonStringResult* const res) {
    if (!res) {
        return;
    }
    free(res->data);
    res->data = nullptr;
    res->len  = 0u;
    res->ok   = false;
}

#endif /* SUMMA_JSON_IMPLEMENTATION_ONCE */
#endif /* SUMMA_JSON_IMPLEMENTATION */
