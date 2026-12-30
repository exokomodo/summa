#ifndef SUMMA_DRON_H
#define SUMMA_DRON_H

/* dron.h — S-expression DRON (Data Rich Object Notation) text & binary codec.
 *
 * Single-file STB-style C23 library. Define SUMMA_DRON_IMPLEMENTATION in
 * exactly one translation unit before including this header. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SUMMA_DRON_MAX_DEPTH
#define SUMMA_DRON_MAX_DEPTH 128u
#endif

typedef enum {
    SummaDronNil = 0,
    SummaDronBool,
    SummaDronInt,
    SummaDronFloat,
    SummaDronString,
    SummaDronBytes,
    SummaDronSymbol,
    SummaDronKeyword,
    SummaDronRef,
    SummaDronList,
    SummaDronMap,
    SummaDronTagged,
} SummaDronType;

typedef struct SummaDron_t         SummaDron;
typedef struct SummaDronMapEntry_t SummaDronMapEntry;

typedef struct {
    char*  data;
    size_t len;
} SummaDronSlice;

typedef struct {
    SummaDron* items;
    size_t     len;
    size_t     cap;
} SummaDronListData;

typedef struct {
    SummaDronMapEntry* entries;
    size_t             len;
    size_t             cap;
} SummaDronMapData;

typedef struct {
    char*      tag;
    size_t     tag_len;
    SummaDron* inner;
} SummaDronTaggedData;

struct SummaDron_t {
    SummaDronType type;
    union {
        bool                boolean;
        int64_t             integer;
        double              floating;
        SummaDronSlice      slice;
        SummaDronListData   list;
        SummaDronMapData    map;
        SummaDronTaggedData tagged;
    } as;
};

struct SummaDronMapEntry_t {
    SummaDron key;
    SummaDron value;
};

typedef enum {
    SummaDronOk = 0,
    SummaDronErrSyntax,
    SummaDronErrUnexpectedEof,
    SummaDronErrTrailingInput,
    SummaDronErrOverflow,
    SummaDronErrDepthExceeded,
    SummaDronErrInvalidFormat,
    SummaDronErrAlloc,
    SummaDronErrInvalidArg,
    SummaDronErrIo,
} SummaDronErrorCode;

typedef struct {
    SummaDronErrorCode code;
    size_t             offset;
    size_t             line;
    size_t             column;
    char               message[128];
} SummaDronError;

typedef struct {
    bool           ok;
    SummaDron      value;
    SummaDronError error;
} SummaDronResult;

typedef struct {
    uint8_t* data;
    size_t   len;
} SummaDronBuffer;

typedef struct {
    bool            ok;
    SummaDronBuffer buffer;
    SummaDronError  error;
} SummaDronBytesResult;

/* ── Constructors & Memory Management ────────────────────────────────────── */

SummaDron summa_dron_make_nil(void);
SummaDron summa_dron_make_bool(bool value);
SummaDron summa_dron_make_int(int64_t value);
SummaDron summa_dron_make_float(double value);

SummaDron summa_dron_make_string(const char* str);
SummaDron summa_dron_make_string_len(const char* str, size_t len);
SummaDron summa_dron_make_bytes(const uint8_t* data, size_t len);
SummaDron summa_dron_make_symbol(const char* sym);
SummaDron summa_dron_make_symbol_len(const char* sym, size_t len);
SummaDron summa_dron_make_keyword(const char* kw);
SummaDron summa_dron_make_keyword_len(const char* kw, size_t len);
SummaDron summa_dron_make_ref(const char* ref);
SummaDron summa_dron_make_ref_len(const char* ref, size_t len);

SummaDron summa_dron_make_list(void);
SummaDron summa_dron_make_map(void);
SummaDron summa_dron_make_tagged(const char* tag, SummaDron inner);
SummaDron summa_dron_make_tagged_len(const char* tag, size_t tag_len, SummaDron inner);

bool             summa_dron_list_push(SummaDron* list, SummaDron item);
bool             summa_dron_map_set(SummaDron* map, SummaDron key, SummaDron value);
const SummaDron* summa_dron_map_get(const SummaDron* map, const SummaDron* key);
const SummaDron* summa_dron_map_get_keyword(const SummaDron* map, const char* kw);
const SummaDron* summa_dron_map_get_string(const SummaDron* map, const char* str);

SummaDron summa_dron_clone(const SummaDron* val);
bool      summa_dron_equals(const SummaDron* a, const SummaDron* b);
void      summa_dron_free(SummaDron* val);
void      summa_dron_buffer_free(SummaDronBuffer* buf);

/* ── Text & Binary Codecs ────────────────────────────────────────────────── */

SummaDronResult      summa_dron_parse_text(const char* text, size_t len);
SummaDronResult      summa_dron_parse_cstr(const char* text);
SummaDronBytesResult summa_dron_format_text(const SummaDron* val, bool pretty);
SummaDronBytesResult summa_dron_encode_binary(const SummaDron* val);
SummaDronResult      summa_dron_decode_binary(const uint8_t* data, size_t len);

/* Decodes binary when `data` starts with the binary magic, and parses text otherwise. */
SummaDronResult summa_dron_parse_any(const uint8_t* data, size_t len);

/* Binary can hold any name, but text can only hold those that read back as the same type. Returns
 * SummaDronErrInvalidFormat naming the first symbol, keyword, ref, or tag in `val` that would not. */
SummaDronError summa_dron_check_names(const SummaDron* val);

/* Writes "line L, column C: message", "byte N: message" for binary input, or just the message. */
void summa_dron_error_describe(const SummaDronError* err, char* out, size_t cap);

/* ── Files ───────────────────────────────────────────────────────────────── */

/* Reads text or binary, told apart by content and never by name. */
SummaDronResult summa_dron_read_file(const char* path);

/* Writes binary to a path ending in ".dronb" and pretty text to one ending in ".dron". The data goes to a
 * temporary file beside `path`, is read back and compared, and only then renamed over `path`. On failure
 * returns false, fills `err` (may be null), and leaves any existing file as it was. */
bool summa_dron_write_file(const char* path, const SummaDron* val, SummaDronError* err);

#endif /* SUMMA_DRON_H */

#ifdef SUMMA_DRON_IMPLEMENTATION
#ifndef SUMMA_DRON_IMPLEMENTATION_ONCE
#define SUMMA_DRON_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Strict ISO mode hides fsync on glibc unless the including file asked for POSIX. */
#if defined(__APPLE__) || defined(__USE_XOPEN2K)
#include <unistd.h>
#define SUMMA_DRON__HAS_FSYNC 1
#endif

#define SUMMA_DRON_BINARY_MAGIC_0 'D'
#define SUMMA_DRON_BINARY_MAGIC_1 'R'
#define SUMMA_DRON_BINARY_MAGIC_2 'O'
#define SUMMA_DRON_BINARY_MAGIC_3 'N'
#define SUMMA_DRON_BINARY_VERSION 0x01u
#define SUMMA_DRON_BINARY_HEADER_SIZE 12u

typedef enum {
    SummaDronBinNil       = 0x00u,
    SummaDronBinBoolFalse = 0x01u,
    SummaDronBinBoolTrue  = 0x02u,
    SummaDronBinInt64     = 0x03u,
    SummaDronBinFloat64   = 0x04u,
    SummaDronBinString    = 0x05u,
    SummaDronBinBytes     = 0x06u,
    SummaDronBinSymbol    = 0x07u,
    SummaDronBinKeyword   = 0x08u,
    SummaDronBinRef       = 0x09u,
    SummaDronBinList      = 0x0Au,
    SummaDronBinMap       = 0x0Bu,
    SummaDronBinTagged    = 0x0Cu,
} SummaDronBinOpcode;

/* ── Internal Allocation & Error Helpers ─────────────────────────────────── */

static char* summa_dron__dup_bytes(const char* src, const size_t len) {
    char* out = (char*)malloc(len + 1u);
    if (!out) {
        return nullptr;
    }
    if (len > 0u && src != nullptr) {
        memcpy(out, src, len);
    }
    out[len] = '\0';
    return out;
}

static SummaDron summa_dron__make_slice(const SummaDronType type, const char* src, const size_t len) {
    char* copy = summa_dron__dup_bytes(src, len);
    if (!copy) {
        return (SummaDron){.type = SummaDronNil};
    }
    return (SummaDron){
        .type     = type,
        .as.slice = {.data = copy, .len = len},
    };
}

static SummaDronError summa_dron__make_error(
    const SummaDronErrorCode code, const size_t offset, const size_t line, const size_t column, const char* fmt, ...) {
    SummaDronError err = {
        .code    = code,
        .offset  = offset,
        .line    = line,
        .column  = column,
        .message = {},
    };
    va_list args;
    va_start(args, fmt);
    vsnprintf(err.message, sizeof(err.message), fmt, args);
    va_end(args);
    return err;
}

static SummaDronResult summa_dron__err_result(
    const SummaDronErrorCode code, const size_t offset, const size_t line, const size_t column, const char* fmt, ...) {
    SummaDronResult res = {
        .ok    = false,
        .value = {.type = SummaDronNil},
        .error = {.code = code, .offset = offset, .line = line, .column = column, .message = {}},
    };
    va_list args;
    va_start(args, fmt);
    vsnprintf(res.error.message, sizeof(res.error.message), fmt, args);
    va_end(args);
    return res;
}

static SummaDronBytesResult
summa_dron__err_bytes(const SummaDronErrorCode code, const size_t offset, const char* fmt, ...) {
    SummaDronBytesResult res = {
        .ok     = false,
        .buffer = {.data = nullptr, .len = 0u},
        .error  = {.code = code, .offset = offset, .line = 0u, .column = 0u, .message = {}},
    };
    va_list args;
    va_start(args, fmt);
    vsnprintf(res.error.message, sizeof(res.error.message), fmt, args);
    va_end(args);
    return res;
}

/* ── Constructors & Memory Management ────────────────────────────────────── */

SummaDron summa_dron_make_nil(void) {
    return (SummaDron){.type = SummaDronNil};
}

SummaDron summa_dron_make_bool(const bool value) {
    return (SummaDron){.type = SummaDronBool, .as.boolean = value};
}

SummaDron summa_dron_make_int(const int64_t value) {
    return (SummaDron){.type = SummaDronInt, .as.integer = value};
}

SummaDron summa_dron_make_float(const double value) {
    return (SummaDron){.type = SummaDronFloat, .as.floating = value};
}

SummaDron summa_dron_make_string(const char* const str) {
    if (!str) {
        return summa_dron_make_string_len("", 0u);
    }
    return summa_dron_make_string_len(str, strlen(str));
}

SummaDron summa_dron_make_string_len(const char* const str, const size_t len) {
    return summa_dron__make_slice(SummaDronString, str, len);
}

SummaDron summa_dron_make_bytes(const uint8_t* const data, const size_t len) {
    return summa_dron__make_slice(SummaDronBytes, (const char*)data, len);
}

SummaDron summa_dron_make_symbol(const char* const sym) {
    if (!sym) {
        return summa_dron_make_symbol_len("", 0u);
    }
    return summa_dron_make_symbol_len(sym, strlen(sym));
}

SummaDron summa_dron_make_symbol_len(const char* const sym, const size_t len) {
    return summa_dron__make_slice(SummaDronSymbol, sym, len);
}

SummaDron summa_dron_make_keyword(const char* const kw) {
    if (!kw) {
        return summa_dron_make_keyword_len("", 0u);
    }
    return summa_dron_make_keyword_len(kw, strlen(kw));
}

SummaDron summa_dron_make_keyword_len(const char* const kw, const size_t len) {
    return summa_dron__make_slice(SummaDronKeyword, kw, len);
}

SummaDron summa_dron_make_ref(const char* const ref) {
    if (!ref) {
        return summa_dron_make_ref_len("", 0u);
    }
    return summa_dron_make_ref_len(ref, strlen(ref));
}

SummaDron summa_dron_make_ref_len(const char* const ref, const size_t len) {
    return summa_dron__make_slice(SummaDronRef, ref, len);
}

SummaDron summa_dron_make_list(void) {
    return (SummaDron){
        .type    = SummaDronList,
        .as.list = {.items = nullptr, .len = 0u, .cap = 0u},
    };
}

SummaDron summa_dron_make_map(void) {
    return (SummaDron){
        .type   = SummaDronMap,
        .as.map = {.entries = nullptr, .len = 0u, .cap = 0u},
    };
}

SummaDron summa_dron_make_tagged(const char* const tag, SummaDron inner) {
    if (!tag) {
        return summa_dron_make_tagged_len("", 0u, inner);
    }
    return summa_dron_make_tagged_len(tag, strlen(tag), inner);
}

SummaDron summa_dron_make_tagged_len(const char* const tag, const size_t tag_len, SummaDron inner) {
    char* tag_copy = summa_dron__dup_bytes(tag, tag_len);
    if (!tag_copy) {
        summa_dron_free(&inner);
        return (SummaDron){.type = SummaDronNil};
    }
    SummaDron* boxed = (SummaDron*)malloc(sizeof(SummaDron));
    if (!boxed) {
        free(tag_copy);
        summa_dron_free(&inner);
        return (SummaDron){.type = SummaDronNil};
    }
    *boxed = inner;
    return (SummaDron){
        .type      = SummaDronTagged,
        .as.tagged = {.tag = tag_copy, .tag_len = tag_len, .inner = boxed},
    };
}

bool summa_dron_list_push(SummaDron* const list, const SummaDron item) {
    if (!list || list->type != SummaDronList) {
        return false;
    }
    if (list->as.list.len == list->as.list.cap) {
        const size_t new_cap = list->as.list.cap == 0u ? 8u : list->as.list.cap * 2u;
        SummaDron*   resized = (SummaDron*)realloc(list->as.list.items, new_cap * sizeof(SummaDron));
        if (!resized) {
            return false;
        }
        list->as.list.items = resized;
        list->as.list.cap   = new_cap;
    }
    list->as.list.items[list->as.list.len++] = item;
    return true;
}

bool summa_dron_map_set(SummaDron* const map, SummaDron key, SummaDron value) {
    if (!map || map->type != SummaDronMap) {
        return false;
    }
    for (size_t i = 0u; i < map->as.map.len; i++) {
        if (summa_dron_equals(&map->as.map.entries[i].key, &key)) {
            summa_dron_free(&map->as.map.entries[i].value);
            summa_dron_free(&key);
            map->as.map.entries[i].value = value;
            return true;
        }
    }
    if (map->as.map.len == map->as.map.cap) {
        const size_t       new_cap = map->as.map.cap == 0u ? 8u : map->as.map.cap * 2u;
        SummaDronMapEntry* resized =
            (SummaDronMapEntry*)realloc(map->as.map.entries, new_cap * sizeof(SummaDronMapEntry));
        if (!resized) {
            return false;
        }
        map->as.map.entries = resized;
        map->as.map.cap     = new_cap;
    }
    map->as.map.entries[map->as.map.len++] = (SummaDronMapEntry){.key = key, .value = value};
    return true;
}

const SummaDron* summa_dron_map_get(const SummaDron* const map, const SummaDron* const key) {
    if (!map || !key || map->type != SummaDronMap) {
        return nullptr;
    }
    for (size_t i = 0u; i < map->as.map.len; i++) {
        if (summa_dron_equals(&map->as.map.entries[i].key, key)) {
            return &map->as.map.entries[i].value;
        }
    }
    return nullptr;
}

const SummaDron* summa_dron_map_get_keyword(const SummaDron* const map, const char* const kw) {
    if (!map || !kw || map->type != SummaDronMap) {
        return nullptr;
    }
    const size_t kw_len = strlen(kw);
    for (size_t i = 0u; i < map->as.map.len; i++) {
        const SummaDron* k = &map->as.map.entries[i].key;
        if (k->type == SummaDronKeyword && k->as.slice.len == kw_len &&
            (kw_len == 0u || memcmp(k->as.slice.data, kw, kw_len) == 0)) {
            return &map->as.map.entries[i].value;
        }
    }
    return nullptr;
}

const SummaDron* summa_dron_map_get_string(const SummaDron* const map, const char* const str) {
    if (!map || !str || map->type != SummaDronMap) {
        return nullptr;
    }
    const size_t str_len = strlen(str);
    for (size_t i = 0u; i < map->as.map.len; i++) {
        const SummaDron* k = &map->as.map.entries[i].key;
        if (k->type == SummaDronString && k->as.slice.len == str_len &&
            (str_len == 0u || memcmp(k->as.slice.data, str, str_len) == 0)) {
            return &map->as.map.entries[i].value;
        }
    }
    return nullptr;
}

static bool summa_dron__clone_depth(const SummaDron* const val, SummaDron* const out, const size_t depth) {
    if (!val || !out || depth > SUMMA_DRON_MAX_DEPTH) {
        return false;
    }
    switch (val->type) {
    case SummaDronNil:
        *out = summa_dron_make_nil();
        return true;
    case SummaDronBool:
        *out = summa_dron_make_bool(val->as.boolean);
        return true;
    case SummaDronInt:
        *out = summa_dron_make_int(val->as.integer);
        return true;
    case SummaDronFloat:
        *out = summa_dron_make_float(val->as.floating);
        return true;
    case SummaDronString:
    case SummaDronBytes:
    case SummaDronSymbol:
    case SummaDronKeyword:
    case SummaDronRef: {
        char* copy = summa_dron__dup_bytes(val->as.slice.data, val->as.slice.len);
        if (!copy) {
            return false;
        }
        *out = (SummaDron){
            .type     = val->type,
            .as.slice = {.data = copy, .len = val->as.slice.len},
        };
        return true;
    }
    case SummaDronList: {
        SummaDron res = summa_dron_make_list();
        if (val->as.list.len > 0u) {
            res.as.list.items = (SummaDron*)calloc(val->as.list.len, sizeof(SummaDron));
            if (!res.as.list.items) {
                return false;
            }
            res.as.list.cap = val->as.list.len;
            for (size_t i = 0u; i < val->as.list.len; i++) {
                SummaDron cloned = summa_dron_make_nil();
                if (!summa_dron__clone_depth(&val->as.list.items[i], &cloned, depth + 1u)) {
                    summa_dron_free(&res);
                    return false;
                }
                res.as.list.items[res.as.list.len++] = cloned;
            }
        }
        *out = res;
        return true;
    }
    case SummaDronMap: {
        SummaDron res = summa_dron_make_map();
        if (val->as.map.len > 0u) {
            res.as.map.entries = (SummaDronMapEntry*)calloc(val->as.map.len, sizeof(SummaDronMapEntry));
            if (!res.as.map.entries) {
                return false;
            }
            res.as.map.cap = val->as.map.len;
            for (size_t i = 0u; i < val->as.map.len; i++) {
                SummaDron k = summa_dron_make_nil();
                SummaDron v = summa_dron_make_nil();
                if (!summa_dron__clone_depth(&val->as.map.entries[i].key, &k, depth + 1u) ||
                    !summa_dron__clone_depth(&val->as.map.entries[i].value, &v, depth + 1u)) {
                    summa_dron_free(&k);
                    summa_dron_free(&v);
                    summa_dron_free(&res);
                    return false;
                }
                res.as.map.entries[res.as.map.len++] = (SummaDronMapEntry){.key = k, .value = v};
            }
        }
        *out = res;
        return true;
    }
    case SummaDronTagged: {
        SummaDron inner = summa_dron_make_nil();
        if (!val->as.tagged.inner || !summa_dron__clone_depth(val->as.tagged.inner, &inner, depth + 1u)) {
            return false;
        }
        SummaDron res = summa_dron_make_tagged_len(val->as.tagged.tag, val->as.tagged.tag_len, inner);
        if (res.type != SummaDronTagged) {
            return false;
        }
        *out = res;
        return true;
    }
    }
    return false;
}

SummaDron summa_dron_clone(const SummaDron* const val) {
    SummaDron out = summa_dron_make_nil();
    if (!summa_dron__clone_depth(val, &out, 0u)) {
        return summa_dron_make_nil();
    }
    return out;
}

static bool summa_dron__equals_depth(const SummaDron* const a, const SummaDron* const b, const size_t depth) {
    if (a == b) {
        return true;
    }
    if (!a || !b || depth > SUMMA_DRON_MAX_DEPTH || a->type != b->type) {
        return false;
    }
    switch (a->type) {
    case SummaDronNil:
        return true;
    case SummaDronBool:
        return a->as.boolean == b->as.boolean;
    case SummaDronInt:
        return a->as.integer == b->as.integer;
    case SummaDronFloat:
        if (isnan(a->as.floating) && isnan(b->as.floating)) {
            return true;
        }
        return a->as.floating == b->as.floating;
    case SummaDronString:
    case SummaDronBytes:
    case SummaDronSymbol:
    case SummaDronKeyword:
    case SummaDronRef:
        if (a->as.slice.len != b->as.slice.len) {
            return false;
        }
        return a->as.slice.len == 0u || memcmp(a->as.slice.data, b->as.slice.data, a->as.slice.len) == 0;
    case SummaDronList:
        if (a->as.list.len != b->as.list.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.list.len; i++) {
            if (!summa_dron__equals_depth(&a->as.list.items[i], &b->as.list.items[i], depth + 1u)) {
                return false;
            }
        }
        return true;
    case SummaDronMap:
        if (a->as.map.len != b->as.map.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.map.len; i++) {
            const SummaDron* bv = summa_dron_map_get(b, &a->as.map.entries[i].key);
            if (!bv || !summa_dron__equals_depth(&a->as.map.entries[i].value, bv, depth + 1u)) {
                return false;
            }
        }
        return true;
    case SummaDronTagged:
        if (a->as.tagged.tag_len != b->as.tagged.tag_len) {
            return false;
        }
        if (a->as.tagged.tag_len > 0u && memcmp(a->as.tagged.tag, b->as.tagged.tag, a->as.tagged.tag_len) != 0) {
            return false;
        }
        return summa_dron__equals_depth(a->as.tagged.inner, b->as.tagged.inner, depth + 1u);
    }
    return false;
}

bool summa_dron_equals(const SummaDron* const a, const SummaDron* const b) {
    return summa_dron__equals_depth(a, b, 0u);
}

void summa_dron_free(SummaDron* const val) {
    if (!val) {
        return;
    }
    switch (val->type) {
    case SummaDronNil:
    case SummaDronBool:
    case SummaDronInt:
    case SummaDronFloat:
        break;
    case SummaDronString:
    case SummaDronBytes:
    case SummaDronSymbol:
    case SummaDronKeyword:
    case SummaDronRef:
        free(val->as.slice.data);
        break;
    case SummaDronList:
        for (size_t i = 0u; i < val->as.list.len; i++) {
            summa_dron_free(&val->as.list.items[i]);
        }
        free(val->as.list.items);
        break;
    case SummaDronMap:
        for (size_t i = 0u; i < val->as.map.len; i++) {
            summa_dron_free(&val->as.map.entries[i].key);
            summa_dron_free(&val->as.map.entries[i].value);
        }
        free(val->as.map.entries);
        break;
    case SummaDronTagged:
        free(val->as.tagged.tag);
        if (val->as.tagged.inner) {
            summa_dron_free(val->as.tagged.inner);
            free(val->as.tagged.inner);
        }
        break;
    }
    *val = (SummaDron){.type = SummaDronNil};
}

void summa_dron_buffer_free(SummaDronBuffer* const buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    buf->data = nullptr;
    buf->len  = 0u;
}

/* ── Growable Byte Writer ────────────────────────────────────────────────── */

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaDronWriter;

static bool summa_dron__writer_reserve(SummaDronWriter* const w, const size_t extra) {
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
    uint8_t* resized = (uint8_t*)realloc(w->data, new_cap);
    if (!resized) {
        return false;
    }
    w->data = resized;
    w->cap  = new_cap;
    return true;
}

static bool summa_dron__writer_byte(SummaDronWriter* const w, const uint8_t b) {
    if (!summa_dron__writer_reserve(w, 1u)) {
        return false;
    }
    w->data[w->len++] = b;
    return true;
}

static bool summa_dron__writer_bytes(SummaDronWriter* const w, const void* const src, const size_t len) {
    if (len == 0u) {
        return true;
    }
    if (!summa_dron__writer_reserve(w, len)) {
        return false;
    }
    memcpy(w->data + w->len, src, len);
    w->len += len;
    return true;
}

static bool summa_dron__writer_cstr(SummaDronWriter* const w, const char* const s) {
    return summa_dron__writer_bytes(w, s, strlen(s));
}

static bool summa_dron__writer_indent(SummaDronWriter* const w, const size_t indent) {
    for (size_t i = 0u; i < indent; i++) {
        if (!summa_dron__writer_bytes(w, "  ", 2u)) {
            return false;
        }
    }
    return true;
}

/* ── Text Parser ─────────────────────────────────────────────────────────── */

typedef struct {
    const char* src;
    size_t      len;
    size_t      pos;
    size_t      line;
    size_t      column;
} SummaDronParser;

static bool summa_dron__is_delim(const unsigned char c) {
    return c <= 0x20u || c == '(' || c == ')' || c == '{' || c == '}' || c == '"' || c == ';';
}

static bool summa_dron__is_ident_start(const unsigned char c) {
    if (summa_dron__is_delim(c) || c == 0x7Fu) {
        return false;
    }
    if (c == ':' || c == '@' || c == '^' || c == '#') {
        return false;
    }
    return true;
}

static bool summa_dron__is_ident_cont(const unsigned char c) {
    if (summa_dron__is_delim(c) || c == 0x7Fu) {
        return false;
    }
    return true;
}

static int summa_dron__hex_val(const unsigned char c) {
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

static void summa_dron__advance(SummaDronParser* const p) {
    if (p->pos >= p->len) {
        return;
    }
    if (p->src[p->pos] == '\n') {
        p->line++;
        p->column = 1u;
    } else {
        p->column++;
    }
    p->pos++;
}

static void summa_dron__skip_ws(SummaDronParser* const p) {
    while (p->pos < p->len) {
        const unsigned char c = (unsigned char)p->src[p->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            summa_dron__advance(p);
        } else if (c == ';') {
            while (p->pos < p->len && p->src[p->pos] != '\n') {
                summa_dron__advance(p);
            }
        } else {
            break;
        }
    }
}

static SummaDronResult summa_dron__parse_string_token(SummaDronParser* const p) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->column;

    summa_dron__advance(p); /* consume opening '"' */

    SummaDronWriter w = {};
    while (p->pos < p->len) {
        const unsigned char c = (unsigned char)p->src[p->pos];
        if (c == '"') {
            summa_dron__advance(p);
            SummaDron val = summa_dron_make_string_len((const char*)w.data, w.len);
            free(w.data);
            if (val.type != SummaDronString) {
                return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
            }
            return (SummaDronResult){.ok = true, .value = val, .error = {.code = SummaDronOk}};
        }
        if (c < 0x20u) {
            const size_t off = p->pos;
            const size_t ln  = p->line;
            const size_t col = p->column;
            free(w.data);
            return summa_dron__err_result(SummaDronErrSyntax, off, ln, col, "unescaped control character in string");
        }
        if (c == '\\') {
            const size_t esc_off  = p->pos;
            const size_t esc_line = p->line;
            const size_t esc_col  = p->column;
            summa_dron__advance(p);
            if (p->pos >= p->len) {
                free(w.data);
                return summa_dron__err_result(
                    SummaDronErrUnexpectedEof, esc_off, esc_line, esc_col, "unterminated escape in string");
            }
            const unsigned char esc = (unsigned char)p->src[p->pos];
            summa_dron__advance(p);
            uint8_t out_b = 0u;
            switch (esc) {
            case '"':
                out_b = '"';
                break;
            case '\\':
                out_b = '\\';
                break;
            case 'n':
                out_b = '\n';
                break;
            case 'r':
                out_b = '\r';
                break;
            case 't':
                out_b = '\t';
                break;
            case '0':
                out_b = '\0';
                break;
            case 'x': {
                if (p->pos + 1u >= p->len) {
                    free(w.data);
                    return summa_dron__err_result(
                        SummaDronErrSyntax, esc_off, esc_line, esc_col, "incomplete \\xHH escape in string");
                }
                const int hi = summa_dron__hex_val((unsigned char)p->src[p->pos]);
                const int lo = summa_dron__hex_val((unsigned char)p->src[p->pos + 1u]);
                if (hi < 0 || lo < 0) {
                    free(w.data);
                    return summa_dron__err_result(
                        SummaDronErrSyntax, esc_off, esc_line, esc_col, "invalid \\xHH escape in string");
                }
                summa_dron__advance(p);
                summa_dron__advance(p);
                out_b = (uint8_t)((hi << 4) | lo);
                break;
            }
            default:
                free(w.data);
                return summa_dron__err_result(
                    SummaDronErrSyntax, esc_off, esc_line, esc_col, "unknown escape sequence '\\%c'", esc);
            }
            if (!summa_dron__writer_byte(&w, out_b)) {
                free(w.data);
                return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
            }
        } else {
            if (!summa_dron__writer_byte(&w, c)) {
                free(w.data);
                return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
            }
            summa_dron__advance(p);
        }
    }

    free(w.data);
    return summa_dron__err_result(
        SummaDronErrUnexpectedEof, start_off, start_line, start_col, "unterminated string literal");
}

static SummaDronResult summa_dron__parse_bytes_token(SummaDronParser* const p) {
    const size_t start_off  = p->pos;
    const size_t start_line = p->line;
    const size_t start_col  = p->column;

    /* Consume '#x"' */
    summa_dron__advance(p);
    summa_dron__advance(p);
    summa_dron__advance(p);

    SummaDronWriter w = {};
    while (p->pos < p->len) {
        const unsigned char c = (unsigned char)p->src[p->pos];
        if (c == '"') {
            summa_dron__advance(p);
            SummaDron val = summa_dron_make_bytes(w.data, w.len);
            free(w.data);
            if (val.type != SummaDronBytes) {
                return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
            }
            return (SummaDronResult){.ok = true, .value = val, .error = {.code = SummaDronOk}};
        }
        const int hi = summa_dron__hex_val(c);
        if (hi < 0) {
            const size_t off = p->pos;
            const size_t ln  = p->line;
            const size_t col = p->column;
            free(w.data);
            return summa_dron__err_result(SummaDronErrSyntax, off, ln, col, "invalid hex digit in #x\"...\" literal");
        }
        summa_dron__advance(p);
        if (p->pos >= p->len || p->src[p->pos] == '"') {
            const size_t off = p->pos;
            const size_t ln  = p->line;
            const size_t col = p->column;
            free(w.data);
            return summa_dron__err_result(
                SummaDronErrSyntax, off, ln, col, "odd number of hex digits in #x\"...\" literal");
        }
        const int lo = summa_dron__hex_val((unsigned char)p->src[p->pos]);
        if (lo < 0) {
            const size_t off = p->pos;
            const size_t ln  = p->line;
            const size_t col = p->column;
            free(w.data);
            return summa_dron__err_result(SummaDronErrSyntax, off, ln, col, "invalid hex digit in #x\"...\" literal");
        }
        summa_dron__advance(p);
        if (!summa_dron__writer_byte(&w, (uint8_t)((hi << 4) | lo))) {
            free(w.data);
            return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
        }
    }

    free(w.data);
    return summa_dron__err_result(
        SummaDronErrUnexpectedEof, start_off, start_line, start_col, "unterminated #x\"...\" literal");
}

static bool summa_dron__is_number_start(const char* const src, const size_t pos, const size_t len) {
    const unsigned char c = (unsigned char)src[pos];
    if (c >= '0' && c <= '9') {
        return true;
    }
    if ((c == '-' || c == '+') && pos + 1u < len) {
        const unsigned char next = (unsigned char)src[pos + 1u];
        if (next >= '0' && next <= '9') {
            return true;
        }
    }
    return false;
}

static SummaDronResult summa_dron__parse_number_token(
    const char* const tok, const size_t tok_len, const size_t off, const size_t line, const size_t col) {
    size_t i   = 0u;
    bool   neg = false;
    if (tok[i] == '-') {
        neg = true;
        i++;
    } else if (tok[i] == '+') {
        i++;
    }

    if (i + 1u < tok_len && tok[i] == '0' && (tok[i + 1u] == 'x' || tok[i + 1u] == 'X')) {
        i += 2u;
        if (i >= tok_len) {
            return summa_dron__err_result(SummaDronErrSyntax, off, line, col, "invalid hex integer literal");
        }
        uint64_t       mag     = 0u;
        const uint64_t max_mag = neg ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)INT64_MAX;
        for (; i < tok_len; i++) {
            const int d = summa_dron__hex_val((unsigned char)tok[i]);
            if (d < 0) {
                return summa_dron__err_result(SummaDronErrSyntax, off, line, col, "invalid hex integer literal");
            }
            if (mag > (max_mag - (uint64_t)d) / 16u) {
                return summa_dron__err_result(SummaDronErrOverflow, off, line, col, "integer literal out of range");
            }
            mag = (mag * 16u) + (uint64_t)d;
        }
        int64_t val = 0;
        if (neg) {
            val = (mag == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)mag;
        } else {
            val = (int64_t)mag;
        }
        return (SummaDronResult){.ok = true, .value = summa_dron_make_int(val), .error = {.code = SummaDronOk}};
    }

    bool   has_dot = false;
    bool   has_exp = false;
    size_t j       = i;
    while (j < tok_len && tok[j] >= '0' && tok[j] <= '9') {
        j++;
    }
    if (j == i) {
        return summa_dron__err_result(SummaDronErrSyntax, off, line, col, "invalid numeric literal");
    }
    if (j < tok_len && tok[j] == '.') {
        has_dot = true;
        j++;
        const size_t frac_start = j;
        while (j < tok_len && tok[j] >= '0' && tok[j] <= '9') {
            j++;
        }
        if (j == frac_start) {
            return summa_dron__err_result(SummaDronErrSyntax, off, line, col, "expected digits after decimal point");
        }
    }
    if (j < tok_len && (tok[j] == 'e' || tok[j] == 'E')) {
        has_exp = true;
        j++;
        if (j < tok_len && (tok[j] == '+' || tok[j] == '-')) {
            j++;
        }
        const size_t exp_start = j;
        while (j < tok_len && tok[j] >= '0' && tok[j] <= '9') {
            j++;
        }
        if (j == exp_start) {
            return summa_dron__err_result(SummaDronErrSyntax, off, line, col, "expected digits in exponent");
        }
    }
    if (j != tok_len) {
        return summa_dron__err_result(SummaDronErrSyntax, off, line, col, "invalid numeric literal");
    }

    if (!has_dot && !has_exp) {
        uint64_t       mag     = 0u;
        const uint64_t max_mag = neg ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)INT64_MAX;
        for (size_t k = i; k < tok_len; k++) {
            const uint64_t d = (uint64_t)(tok[k] - '0');
            if (mag > (max_mag - d) / 10u) {
                return summa_dron__err_result(SummaDronErrOverflow, off, line, col, "integer literal out of range");
            }
            mag = (mag * 10u) + d;
        }
        int64_t val = 0;
        if (neg) {
            val = (mag == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)mag;
        } else {
            val = (int64_t)mag;
        }
        return (SummaDronResult){.ok = true, .value = summa_dron_make_int(val), .error = {.code = SummaDronOk}};
    }

    char* tmp = summa_dron__dup_bytes(tok, tok_len);
    if (!tmp) {
        return summa_dron__err_result(SummaDronErrAlloc, off, line, col, "out of memory");
    }
    char*  end  = nullptr;
    double dval = strtod(tmp, &end);
    if (end != tmp + tok_len || !isfinite(dval)) {
        free(tmp);
        return summa_dron__err_result(SummaDronErrOverflow, off, line, col, "floating literal out of range");
    }
    free(tmp);
    return (SummaDronResult){.ok = true, .value = summa_dron_make_float(dval), .error = {.code = SummaDronOk}};
}

static SummaDronResult summa_dron__parse_value(SummaDronParser* const p, const size_t depth) {
    summa_dron__skip_ws(p);
    if (p->pos >= p->len) {
        return summa_dron__err_result(
            SummaDronErrUnexpectedEof, p->pos, p->line, p->column, "unexpected end of input");
    }
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron__err_result(
            SummaDronErrDepthExceeded, p->pos, p->line, p->column, "maximum nesting depth exceeded");
    }

    const size_t        start_off  = p->pos;
    const size_t        start_line = p->line;
    const size_t        start_col  = p->column;
    const unsigned char c          = (unsigned char)p->src[p->pos];

    if (c == '"') {
        return summa_dron__parse_string_token(p);
    }

    if (c == '#') {
        if (p->pos + 2u < p->len && p->src[p->pos + 1u] == 'x' && p->src[p->pos + 2u] == '"') {
            return summa_dron__parse_bytes_token(p);
        }
        if (p->pos + 1u < p->len && (p->src[p->pos + 1u] == 't' || p->src[p->pos + 1u] == 'f') &&
            (p->pos + 2u >= p->len || summa_dron__is_delim((unsigned char)p->src[p->pos + 2u]))) {
            const bool b = p->src[p->pos + 1u] == 't';
            summa_dron__advance(p);
            summa_dron__advance(p);
            return (SummaDronResult){.ok = true, .value = summa_dron_make_bool(b), .error = {.code = SummaDronOk}};
        }
        return summa_dron__err_result(
            SummaDronErrSyntax, start_off, start_line, start_col, "invalid '#' dispatch token");
    }

    if (c == '(') {
        summa_dron__advance(p);
        SummaDron list = summa_dron_make_list();
        for (;;) {
            summa_dron__skip_ws(p);
            if (p->pos >= p->len) {
                summa_dron_free(&list);
                return summa_dron__err_result(
                    SummaDronErrUnexpectedEof, start_off, start_line, start_col, "unterminated list '('");
            }
            if (p->src[p->pos] == ')') {
                summa_dron__advance(p);
                return (SummaDronResult){.ok = true, .value = list, .error = {.code = SummaDronOk}};
            }
            SummaDronResult elem = summa_dron__parse_value(p, depth + 1u);
            if (!elem.ok) {
                summa_dron_free(&list);
                return elem;
            }
            if (!summa_dron_list_push(&list, elem.value)) {
                summa_dron_free(&elem.value);
                summa_dron_free(&list);
                return summa_dron__err_result(SummaDronErrAlloc, p->pos, p->line, p->column, "out of memory");
            }
        }
    }

    if (c == '{') {
        summa_dron__advance(p);
        SummaDron map = summa_dron_make_map();
        for (;;) {
            summa_dron__skip_ws(p);
            if (p->pos >= p->len) {
                summa_dron_free(&map);
                return summa_dron__err_result(
                    SummaDronErrUnexpectedEof, start_off, start_line, start_col, "unterminated map '{'");
            }
            if (p->src[p->pos] == '}') {
                summa_dron__advance(p);
                return (SummaDronResult){.ok = true, .value = map, .error = {.code = SummaDronOk}};
            }
            SummaDronResult key_res = summa_dron__parse_value(p, depth + 1u);
            if (!key_res.ok) {
                summa_dron_free(&map);
                return key_res;
            }
            summa_dron__skip_ws(p);
            if (p->pos >= p->len) {
                summa_dron_free(&key_res.value);
                summa_dron_free(&map);
                return summa_dron__err_result(
                    SummaDronErrUnexpectedEof, start_off, start_line, start_col, "unterminated map '{'");
            }
            if (p->src[p->pos] == '}') {
                const size_t err_off  = p->pos;
                const size_t err_line = p->line;
                const size_t err_col  = p->column;
                summa_dron_free(&key_res.value);
                summa_dron_free(&map);
                return summa_dron__err_result(
                    SummaDronErrSyntax, err_off, err_line, err_col, "odd number of forms in map");
            }
            SummaDronResult val_res = summa_dron__parse_value(p, depth + 1u);
            if (!val_res.ok) {
                summa_dron_free(&key_res.value);
                summa_dron_free(&map);
                return val_res;
            }
            if (!summa_dron_map_set(&map, key_res.value, val_res.value)) {
                summa_dron_free(&key_res.value);
                summa_dron_free(&val_res.value);
                summa_dron_free(&map);
                return summa_dron__err_result(SummaDronErrAlloc, p->pos, p->line, p->column, "out of memory");
            }
        }
    }

    if (c == ')' || c == '}') {
        return summa_dron__err_result(
            SummaDronErrSyntax, start_off, start_line, start_col, "unexpected closing delimiter '%c'", c);
    }

    if (c == ':' || c == '@' || c == '^') {
        summa_dron__advance(p);
        if (p->pos >= p->len || !summa_dron__is_ident_start((unsigned char)p->src[p->pos])) {
            return summa_dron__err_result(
                SummaDronErrSyntax, start_off, start_line, start_col, "expected identifier after '%c'", c);
        }
        const size_t name_start = p->pos;
        while (p->pos < p->len && summa_dron__is_ident_cont((unsigned char)p->src[p->pos])) {
            summa_dron__advance(p);
        }
        const size_t name_len = p->pos - name_start;
        if (c == ':') {
            SummaDron kw = summa_dron_make_keyword_len(p->src + name_start, name_len);
            if (kw.type != SummaDronKeyword) {
                return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
            }
            return (SummaDronResult){.ok = true, .value = kw, .error = {.code = SummaDronOk}};
        }
        if (c == '@') {
            SummaDron ref = summa_dron_make_ref_len(p->src + name_start, name_len);
            if (ref.type != SummaDronRef) {
                return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
            }
            return (SummaDronResult){.ok = true, .value = ref, .error = {.code = SummaDronOk}};
        }
        SummaDronResult inner_res = summa_dron__parse_value(p, depth + 1u);
        if (!inner_res.ok) {
            return inner_res;
        }
        SummaDron tagged = summa_dron_make_tagged_len(p->src + name_start, name_len, inner_res.value);
        if (tagged.type != SummaDronTagged) {
            return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
        }
        return (SummaDronResult){.ok = true, .value = tagged, .error = {.code = SummaDronOk}};
    }

    if (summa_dron__is_number_start(p->src, p->pos, p->len)) {
        const size_t tok_start = p->pos;
        while (p->pos < p->len && !summa_dron__is_delim((unsigned char)p->src[p->pos])) {
            summa_dron__advance(p);
        }
        return summa_dron__parse_number_token(
            p->src + tok_start, p->pos - tok_start, start_off, start_line, start_col);
    }

    if (summa_dron__is_ident_start(c)) {
        const size_t tok_start = p->pos;
        while (p->pos < p->len && summa_dron__is_ident_cont((unsigned char)p->src[p->pos])) {
            summa_dron__advance(p);
        }
        const size_t tok_len = p->pos - tok_start;
        if (tok_len == 3u && memcmp(p->src + tok_start, "nil", 3u) == 0) {
            return (SummaDronResult){.ok = true, .value = summa_dron_make_nil(), .error = {.code = SummaDronOk}};
        }
        SummaDron sym = summa_dron_make_symbol_len(p->src + tok_start, tok_len);
        if (sym.type != SummaDronSymbol) {
            return summa_dron__err_result(SummaDronErrAlloc, start_off, start_line, start_col, "out of memory");
        }
        return (SummaDronResult){.ok = true, .value = sym, .error = {.code = SummaDronOk}};
    }

    return summa_dron__err_result(SummaDronErrSyntax, start_off, start_line, start_col, "unexpected character");
}

SummaDronResult summa_dron_parse_text(const char* const text, const size_t len) {
    if (!text && len > 0u) {
        return summa_dron__err_result(SummaDronErrInvalidArg, 0u, 1u, 1u, "null text pointer with non-zero length");
    }
    if (!text) {
        return summa_dron__err_result(SummaDronErrUnexpectedEof, 0u, 1u, 1u, "unexpected end of input");
    }
    SummaDronParser p = {
        .src    = text,
        .len    = len,
        .pos    = 0u,
        .line   = 1u,
        .column = 1u,
    };
    SummaDronResult res = summa_dron__parse_value(&p, 0u);
    if (!res.ok) {
        return res;
    }
    summa_dron__skip_ws(&p);
    if (p.pos < p.len) {
        summa_dron_free(&res.value);
        return summa_dron__err_result(
            SummaDronErrTrailingInput, p.pos, p.line, p.column, "unexpected trailing input after root value");
    }
    return res;
}

SummaDronResult summa_dron_parse_cstr(const char* const text) {
    if (!text) {
        return summa_dron__err_result(SummaDronErrInvalidArg, 0u, 1u, 1u, "null input string");
    }
    return summa_dron_parse_text(text, strlen(text));
}

/* ── Text Formatter ──────────────────────────────────────────────────────── */

static bool summa_dron__format_string(SummaDronWriter* const w, const char* const data, const size_t len) {
    static const char hex_digits[] = "0123456789abcdef";
    if (!summa_dron__writer_byte(w, '"')) {
        return false;
    }
    for (size_t i = 0u; i < len; i++) {
        const uint8_t b = (uint8_t)data[i];
        switch (b) {
        case '"':
            if (!summa_dron__writer_bytes(w, "\\\"", 2u)) {
                return false;
            }
            break;
        case '\\':
            if (!summa_dron__writer_bytes(w, "\\\\", 2u)) {
                return false;
            }
            break;
        case '\n':
            if (!summa_dron__writer_bytes(w, "\\n", 2u)) {
                return false;
            }
            break;
        case '\r':
            if (!summa_dron__writer_bytes(w, "\\r", 2u)) {
                return false;
            }
            break;
        case '\t':
            if (!summa_dron__writer_bytes(w, "\\t", 2u)) {
                return false;
            }
            break;
        case '\0':
            if (!summa_dron__writer_bytes(w, "\\0", 2u)) {
                return false;
            }
            break;
        default:
            if (b < 0x20u || b == 0x7Fu) {
                const char esc[4] = {'\\', 'x', hex_digits[(b >> 4) & 0x0Fu], hex_digits[b & 0x0Fu]};
                if (!summa_dron__writer_bytes(w, esc, 4u)) {
                    return false;
                }
            } else if (!summa_dron__writer_byte(w, b)) {
                return false;
            }
            break;
        }
    }
    return summa_dron__writer_byte(w, '"');
}

static bool summa_dron__is_scalar(const SummaDron* const v) {
    return v->type != SummaDronList && v->type != SummaDronMap && v->type != SummaDronTagged;
}

static bool summa_dron__list_inline_friendly(const SummaDron* const v) {
    if (v->type != SummaDronList || v->as.list.len > 4u) {
        return false;
    }
    for (size_t i = 0u; i < v->as.list.len; i++) {
        if (!summa_dron__is_scalar(&v->as.list.items[i])) {
            return false;
        }
    }
    return true;
}

static SummaDronError summa_dron__format_node(
    SummaDronWriter* const w, const SummaDron* const v, const bool pretty, const size_t indent, const size_t depth) {
    if (!v) {
        return summa_dron__make_error(SummaDronErrInvalidArg, 0u, 0u, 0u, "null value");
    }
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron__make_error(SummaDronErrDepthExceeded, 0u, 0u, 0u, "maximum nesting depth exceeded");
    }

    switch (v->type) {
    case SummaDronNil:
        if (!summa_dron__writer_cstr(w, "nil")) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronBool:
        if (!summa_dron__writer_cstr(w, v->as.boolean ? "#t" : "#f")) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronInt: {
        char buf[32];
        snprintf(buf, sizeof(buf), "%" PRId64, v->as.integer);
        if (!summa_dron__writer_cstr(w, buf)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronFloat: {
        if (!isfinite(v->as.floating)) {
            return summa_dron__make_error(
                SummaDronErrInvalidFormat, 0u, 0u, 0u, "non-finite float cannot be formatted");
        }
        /* The fewest digits that read back exactly, so 0.1 stays 0.1. Up to 15 always do, except for
         * subnormals, which hold fewer. */
        char buf[64];
        for (int digits = fabs(v->as.floating) < DBL_MIN ? 1 : 15; digits <= 17; digits++) {
            snprintf(buf, sizeof(buf), "%.*g", digits, v->as.floating);
            if (strtod(buf, nullptr) == v->as.floating) {
                break;
            }
        }
        if (!strchr(buf, '.') && !strchr(buf, 'e') && !strchr(buf, 'E')) {
            const size_t n = strlen(buf);
            if (n + 2u < sizeof(buf)) {
                buf[n]      = '.';
                buf[n + 1u] = '0';
                buf[n + 2u] = '\0';
            }
        }
        if (!summa_dron__writer_cstr(w, buf)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronString:
        if (!summa_dron__format_string(w, v->as.slice.data, v->as.slice.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronBytes: {
        static const char hex_digits[] = "0123456789abcdef";
        if (!summa_dron__writer_bytes(w, "#x\"", 3u)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        for (size_t i = 0u; i < v->as.slice.len; i++) {
            const uint8_t b      = (uint8_t)v->as.slice.data[i];
            const char    pair[] = {hex_digits[(b >> 4) & 0x0Fu], hex_digits[b & 0x0Fu]};
            if (!summa_dron__writer_bytes(w, pair, 2u)) {
                return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
            }
        }
        if (!summa_dron__writer_byte(w, '"')) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronSymbol:
        if (!summa_dron__writer_bytes(w, v->as.slice.data, v->as.slice.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronKeyword:
        if (!summa_dron__writer_byte(w, ':') || !summa_dron__writer_bytes(w, v->as.slice.data, v->as.slice.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronRef:
        if (!summa_dron__writer_byte(w, '@') || !summa_dron__writer_bytes(w, v->as.slice.data, v->as.slice.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronTagged:
        if (!summa_dron__writer_byte(w, '^') || !summa_dron__writer_bytes(w, v->as.tagged.tag, v->as.tagged.tag_len) ||
            !summa_dron__writer_byte(w, ' ')) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return summa_dron__format_node(w, v->as.tagged.inner, pretty, indent, depth + 1u);
    case SummaDronList: {
        if (!summa_dron__writer_byte(w, '(')) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        const bool multiline = pretty && v->as.list.len > 0u && !summa_dron__list_inline_friendly(v);
        for (size_t i = 0u; i < v->as.list.len; i++) {
            if (multiline) {
                if (!summa_dron__writer_byte(w, '\n') || !summa_dron__writer_indent(w, indent + 1u)) {
                    return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
                }
            } else if (i > 0u) {
                if (!summa_dron__writer_byte(w, ' ')) {
                    return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
                }
            }
            const SummaDronError err =
                summa_dron__format_node(w, &v->as.list.items[i], pretty, indent + 1u, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        if (multiline) {
            if (!summa_dron__writer_byte(w, '\n') || !summa_dron__writer_indent(w, indent)) {
                return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
            }
        }
        if (!summa_dron__writer_byte(w, ')')) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronMap: {
        if (!summa_dron__writer_byte(w, '{')) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        const bool multiline = pretty && v->as.map.len > 1u;
        for (size_t i = 0u; i < v->as.map.len; i++) {
            if (multiline) {
                if (!summa_dron__writer_byte(w, '\n') || !summa_dron__writer_indent(w, indent + 1u)) {
                    return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
                }
            } else if (i > 0u) {
                if (!summa_dron__writer_byte(w, ' ')) {
                    return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
                }
            }
            SummaDronError err =
                summa_dron__format_node(w, &v->as.map.entries[i].key, pretty, indent + 1u, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
            if (!summa_dron__writer_byte(w, ' ')) {
                return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
            }
            err = summa_dron__format_node(w, &v->as.map.entries[i].value, pretty, indent + 1u, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        if (multiline) {
            if (!summa_dron__writer_byte(w, '\n') || !summa_dron__writer_indent(w, indent)) {
                return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
            }
        }
        if (!summa_dron__writer_byte(w, '}')) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    }
    return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "unknown DRON value type");
}

SummaDronBytesResult summa_dron_format_text(const SummaDron* const val, const bool pretty) {
    if (!val) {
        return summa_dron__err_bytes(SummaDronErrInvalidArg, 0u, "null DRON value");
    }
    SummaDronWriter      w   = {};
    const SummaDronError err = summa_dron__format_node(&w, val, pretty, 0u, 0u);
    if (err.code != SummaDronOk) {
        free(w.data);
        return (SummaDronBytesResult){
            .ok     = false,
            .buffer = {.data = nullptr, .len = 0u},
            .error  = err,
        };
    }
    const size_t text_len = w.len;
    if (!summa_dron__writer_byte(&w, '\0')) {
        free(w.data);
        return summa_dron__err_bytes(SummaDronErrAlloc, 0u, "out of memory");
    }
    return (SummaDronBytesResult){
        .ok     = true,
        .buffer = {.data = w.data, .len = text_len},
        .error  = {.code = SummaDronOk},
    };
}

/* ── Binary Codec Helpers ────────────────────────────────────────────────── */

static bool summa_dron__write_uleb128(SummaDronWriter* const w, uint64_t val) {
    do {
        uint8_t byte = (uint8_t)(val & 0x7Fu);
        val >>= 7u;
        if (val != 0u) {
            byte |= 0x80u;
        }
        if (!summa_dron__writer_byte(w, byte)) {
            return false;
        }
    } while (val != 0u);
    return true;
}

static bool summa_dron__read_uleb128(
    const uint8_t* const data, const size_t len, size_t* const pos, uint64_t* const out, SummaDronError* const err) {
    uint64_t result = 0u;
    unsigned shift  = 0u;
    for (unsigned step = 0u; step < 10u; step++) {
        if (*pos >= len) {
            *err = summa_dron__make_error(
                SummaDronErrUnexpectedEof, *pos, 0u, 0u, "unexpected EOF while reading ULEB128");
            return false;
        }
        const uint8_t byte = data[*pos];
        (*pos)++;
        if (step == 9u && (byte > 1u)) {
            *err = summa_dron__make_error(SummaDronErrOverflow, *pos - 1u, 0u, 0u, "ULEB128 overflows uint64");
            return false;
        }
        result |= ((uint64_t)(byte & 0x7Fu)) << shift;
        if ((byte & 0x80u) == 0u) {
            *out = result;
            return true;
        }
        shift += 7u;
    }
    *err = summa_dron__make_error(SummaDronErrOverflow, *pos, 0u, 0u, "ULEB128 exceeds 10 bytes");
    return false;
}

static void summa_dron__write_u32_le(uint8_t* const dst, const uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t summa_dron__read_u32_le(const uint8_t* const src) {
    return ((uint32_t)src[0]) | (((uint32_t)src[1]) << 8) | (((uint32_t)src[2]) << 16) | (((uint32_t)src[3]) << 24);
}

static void summa_dron__write_u64_le(uint8_t* const dst, const uint64_t v) {
    for (unsigned i = 0u; i < 8u; i++) {
        dst[i] = (uint8_t)((v >> (i * 8u)) & 0xFFu);
    }
}

static uint64_t summa_dron__read_u64_le(const uint8_t* const src) {
    uint64_t v = 0u;
    for (unsigned i = 0u; i < 8u; i++) {
        v |= ((uint64_t)src[i]) << (i * 8u);
    }
    return v;
}

/* ── Symbol Interning Table for Binary Encoding ──────────────────────────── */

typedef struct {
    const char* ptr;
    size_t      len;
    uint32_t    id;
} SummaDronSymEntry;

typedef struct {
    SummaDronSymEntry* items;
    uint32_t           len;
    uint32_t           cap;
    uint32_t*          buckets;
    size_t             bucket_cap;
} SummaDronSymTable;

static uint64_t summa_dron__fnv1a(const char* const ptr, const size_t len) {
    uint64_t h = UINT64_C(14695981039346656037);
    for (size_t i = 0u; i < len; i++) {
        h ^= (uint8_t)ptr[i];
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static void summa_dron__sym_table_free(SummaDronSymTable* const t) {
    free(t->items);
    free(t->buckets);
    t->items      = nullptr;
    t->buckets    = nullptr;
    t->len        = 0u;
    t->cap        = 0u;
    t->bucket_cap = 0u;
}

static bool summa_dron__sym_table_rehash(SummaDronSymTable* const t, const size_t new_bcap) {
    uint32_t* new_buckets = (uint32_t*)malloc(new_bcap * sizeof(uint32_t));
    if (!new_buckets) {
        return false;
    }
    for (size_t i = 0u; i < new_bcap; i++) {
        new_buckets[i] = UINT32_MAX;
    }
    const size_t mask = new_bcap - 1u;
    for (uint32_t idx = 0u; idx < t->len; idx++) {
        size_t slot = (size_t)(summa_dron__fnv1a(t->items[idx].ptr, t->items[idx].len) & mask);
        while (new_buckets[slot] != UINT32_MAX) {
            slot = (slot + 1u) & mask;
        }
        new_buckets[slot] = idx;
    }
    free(t->buckets);
    t->buckets    = new_buckets;
    t->bucket_cap = new_bcap;
    return true;
}

static bool
summa_dron__sym_intern(SummaDronSymTable* const t, const char* const ptr, const size_t len, uint32_t* const out_id) {
    if (t->bucket_cap == 0u || ((size_t)t->len + 1u) * 2u >= t->bucket_cap) {
        const size_t new_bcap = t->bucket_cap == 0u ? 64u : t->bucket_cap * 2u;
        if (!summa_dron__sym_table_rehash(t, new_bcap)) {
            return false;
        }
    }
    const size_t mask = t->bucket_cap - 1u;
    size_t       slot = (size_t)(summa_dron__fnv1a(ptr, len) & mask);
    while (t->buckets[slot] != UINT32_MAX) {
        const uint32_t           existing = t->buckets[slot];
        const SummaDronSymEntry* e        = &t->items[existing];
        if (e->len == len && (len == 0u || memcmp(e->ptr, ptr, len) == 0)) {
            if (out_id) {
                *out_id = e->id;
            }
            return true;
        }
        slot = (slot + 1u) & mask;
    }

    if (t->len == UINT32_MAX) {
        return false;
    }
    if (t->len == t->cap) {
        const uint32_t     new_cap = t->cap == 0u ? 16u : t->cap * 2u;
        SummaDronSymEntry* resized = (SummaDronSymEntry*)realloc(t->items, new_cap * sizeof(SummaDronSymEntry));
        if (!resized) {
            return false;
        }
        t->items = resized;
        t->cap   = new_cap;
    }
    const uint32_t id = t->len;
    t->items[id]      = (SummaDronSymEntry){.ptr = ptr, .len = len, .id = id};
    t->len++;
    t->buckets[slot] = id;
    if (out_id) {
        *out_id = id;
    }
    return true;
}

static bool summa_dron__sym_lookup(const SummaDronSymTable* const t,
                                   const char* const              ptr,
                                   const size_t                   len,
                                   uint32_t* const                out_id) {
    if (t->bucket_cap == 0u) {
        return false;
    }
    const size_t mask = t->bucket_cap - 1u;
    size_t       slot = (size_t)(summa_dron__fnv1a(ptr, len) & mask);
    while (t->buckets[slot] != UINT32_MAX) {
        const SummaDronSymEntry* e = &t->items[t->buckets[slot]];
        if (e->len == len && (len == 0u || memcmp(e->ptr, ptr, len) == 0)) {
            *out_id = e->id;
            return true;
        }
        slot = (slot + 1u) & mask;
    }
    return false;
}

static SummaDronError
summa_dron__collect_symbols(const SummaDron* const v, SummaDronSymTable* const syms, const size_t depth) {
    if (!v) {
        return summa_dron__make_error(SummaDronErrInvalidArg, 0u, 0u, 0u, "null DRON value");
    }
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron__make_error(SummaDronErrDepthExceeded, 0u, 0u, 0u, "maximum nesting depth exceeded");
    }
    switch (v->type) {
    case SummaDronNil:
    case SummaDronBool:
    case SummaDronInt:
    case SummaDronString:
    case SummaDronBytes:
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronFloat:
        if (!isfinite(v->as.floating)) {
            return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "non-finite float cannot be encoded");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronSymbol:
    case SummaDronKeyword:
    case SummaDronRef:
        if (!summa_dron__sym_intern(syms, v->as.slice.data, v->as.slice.len, nullptr)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronList:
        for (size_t i = 0u; i < v->as.list.len; i++) {
            const SummaDronError err = summa_dron__collect_symbols(&v->as.list.items[i], syms, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronMap:
        for (size_t i = 0u; i < v->as.map.len; i++) {
            SummaDronError err = summa_dron__collect_symbols(&v->as.map.entries[i].key, syms, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
            err = summa_dron__collect_symbols(&v->as.map.entries[i].value, syms, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronTagged:
        if (!summa_dron__sym_intern(syms, v->as.tagged.tag, v->as.tagged.tag_len, nullptr)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return summa_dron__collect_symbols(v->as.tagged.inner, syms, depth + 1u);
    }
    return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "unknown DRON value type");
}

static SummaDronError summa_dron__encode_node(SummaDronWriter* const         w,
                                              const SummaDron* const         v,
                                              const SummaDronSymTable* const syms,
                                              const size_t                   depth) {
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron__make_error(SummaDronErrDepthExceeded, 0u, 0u, 0u, "maximum nesting depth exceeded");
    }
    switch (v->type) {
    case SummaDronNil:
        if (!summa_dron__writer_byte(w, (uint8_t)SummaDronBinNil)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronBool:
        if (!summa_dron__writer_byte(w, (uint8_t)(v->as.boolean ? SummaDronBinBoolTrue : SummaDronBinBoolFalse))) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronInt: {
        const uint64_t uv = (uint64_t)v->as.integer;
        const uint64_t zz = (uv << 1) ^ (v->as.integer < 0 ? ~UINT64_C(0) : UINT64_C(0));
        if (!summa_dron__writer_byte(w, (uint8_t)SummaDronBinInt64) || !summa_dron__write_uleb128(w, zz)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronFloat: {
        if (!isfinite(v->as.floating)) {
            return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "non-finite float cannot be encoded");
        }
        uint64_t bits = 0u;
        memcpy(&bits, &v->as.floating, sizeof(bits));
        uint8_t le[8];
        summa_dron__write_u64_le(le, bits);
        if (!summa_dron__writer_byte(w, (uint8_t)SummaDronBinFloat64) || !summa_dron__writer_bytes(w, le, 8u)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronString:
    case SummaDronBytes: {
        const uint8_t op = (uint8_t)(v->type == SummaDronString ? SummaDronBinString : SummaDronBinBytes);
        if (!summa_dron__writer_byte(w, op) || !summa_dron__write_uleb128(w, (uint64_t)v->as.slice.len) ||
            !summa_dron__writer_bytes(w, v->as.slice.data, v->as.slice.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronSymbol:
    case SummaDronKeyword:
    case SummaDronRef: {
        uint32_t idx = 0u;
        if (!summa_dron__sym_lookup(syms, v->as.slice.data, v->as.slice.len, &idx)) {
            return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "missing interned symbol");
        }
        const uint8_t op = (uint8_t)(v->type == SummaDronSymbol
                                         ? SummaDronBinSymbol
                                         : (v->type == SummaDronKeyword ? SummaDronBinKeyword : SummaDronBinRef));
        if (!summa_dron__writer_byte(w, op) || !summa_dron__write_uleb128(w, (uint64_t)idx)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return (SummaDronError){.code = SummaDronOk};
    }
    case SummaDronList:
        if (!summa_dron__writer_byte(w, (uint8_t)SummaDronBinList) ||
            !summa_dron__write_uleb128(w, (uint64_t)v->as.list.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        for (size_t i = 0u; i < v->as.list.len; i++) {
            const SummaDronError err = summa_dron__encode_node(w, &v->as.list.items[i], syms, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronMap:
        if (!summa_dron__writer_byte(w, (uint8_t)SummaDronBinMap) ||
            !summa_dron__write_uleb128(w, (uint64_t)v->as.map.len)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        for (size_t i = 0u; i < v->as.map.len; i++) {
            SummaDronError err = summa_dron__encode_node(w, &v->as.map.entries[i].key, syms, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
            err = summa_dron__encode_node(w, &v->as.map.entries[i].value, syms, depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronTagged: {
        uint32_t idx = 0u;
        if (!summa_dron__sym_lookup(syms, v->as.tagged.tag, v->as.tagged.tag_len, &idx)) {
            return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "missing interned tag");
        }
        if (!summa_dron__writer_byte(w, (uint8_t)SummaDronBinTagged) || !summa_dron__write_uleb128(w, (uint64_t)idx)) {
            return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        return summa_dron__encode_node(w, v->as.tagged.inner, syms, depth + 1u);
    }
    }
    return summa_dron__make_error(SummaDronErrInvalidFormat, 0u, 0u, 0u, "unknown DRON value type");
}

SummaDronBytesResult summa_dron_encode_binary(const SummaDron* const val) {
    if (!val) {
        return summa_dron__err_bytes(SummaDronErrInvalidArg, 0u, "null DRON value");
    }

    SummaDronSymTable syms = {};
    SummaDronError    err  = summa_dron__collect_symbols(val, &syms, 0u);
    if (err.code != SummaDronOk) {
        summa_dron__sym_table_free(&syms);
        return (SummaDronBytesResult){
            .ok     = false,
            .buffer = {.data = nullptr, .len = 0u},
            .error  = err,
        };
    }

    SummaDronWriter w          = {};
    uint8_t         header[12] = {
        SUMMA_DRON_BINARY_MAGIC_0,
        SUMMA_DRON_BINARY_MAGIC_1,
        SUMMA_DRON_BINARY_MAGIC_2,
        SUMMA_DRON_BINARY_MAGIC_3,
        SUMMA_DRON_BINARY_VERSION,
        0x00u,
        0x00u,
        0x00u,
        0x00u,
        0x00u,
        0x00u,
        0x00u,
    };
    summa_dron__write_u32_le(header + 8, syms.len);

    if (!summa_dron__writer_bytes(&w, header, sizeof(header))) {
        summa_dron__sym_table_free(&syms);
        free(w.data);
        return summa_dron__err_bytes(SummaDronErrAlloc, 0u, "out of memory");
    }

    for (uint32_t i = 0u; i < syms.len; i++) {
        if (!summa_dron__write_uleb128(&w, (uint64_t)syms.items[i].len) ||
            !summa_dron__writer_bytes(&w, syms.items[i].ptr, syms.items[i].len)) {
            summa_dron__sym_table_free(&syms);
            free(w.data);
            return summa_dron__err_bytes(SummaDronErrAlloc, 0u, "out of memory");
        }
    }

    err = summa_dron__encode_node(&w, val, &syms, 0u);
    summa_dron__sym_table_free(&syms);
    if (err.code != SummaDronOk) {
        free(w.data);
        return (SummaDronBytesResult){
            .ok     = false,
            .buffer = {.data = nullptr, .len = 0u},
            .error  = err,
        };
    }

    return (SummaDronBytesResult){
        .ok     = true,
        .buffer = {.data = w.data, .len = w.len},
        .error  = {.code = SummaDronOk},
    };
}

typedef struct {
    const char* ptr;
    size_t      len;
} SummaDronBinSym;

static SummaDronResult summa_dron__decode_node(const uint8_t* const         data,
                                               const size_t                 len,
                                               size_t* const                pos,
                                               const SummaDronBinSym* const syms,
                                               const uint32_t               sym_count,
                                               const size_t                 depth) {
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron__err_result(SummaDronErrDepthExceeded, *pos, 0u, 0u, "maximum nesting depth exceeded");
    }
    if (*pos >= len) {
        return summa_dron__err_result(SummaDronErrUnexpectedEof, *pos, 0u, 0u, "unexpected EOF in binary stream");
    }
    const size_t  op_off = *pos;
    const uint8_t op     = data[(*pos)++];

    switch ((SummaDronBinOpcode)op) {
    case SummaDronBinNil:
        return (SummaDronResult){.ok = true, .value = summa_dron_make_nil(), .error = {.code = SummaDronOk}};
    case SummaDronBinBoolFalse:
        return (SummaDronResult){.ok = true, .value = summa_dron_make_bool(false), .error = {.code = SummaDronOk}};
    case SummaDronBinBoolTrue:
        return (SummaDronResult){.ok = true, .value = summa_dron_make_bool(true), .error = {.code = SummaDronOk}};
    case SummaDronBinInt64: {
        uint64_t       zz  = 0u;
        SummaDronError err = {};
        if (!summa_dron__read_uleb128(data, len, pos, &zz, &err)) {
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        const uint64_t sign = (zz & 1u) ? ~UINT64_C(0) : UINT64_C(0);
        const int64_t  v    = (int64_t)((zz >> 1) ^ sign);
        return (SummaDronResult){.ok = true, .value = summa_dron_make_int(v), .error = {.code = SummaDronOk}};
    }
    case SummaDronBinFloat64: {
        if (len - *pos < 8u) {
            return summa_dron__err_result(SummaDronErrUnexpectedEof, *pos, 0u, 0u, "truncated float64");
        }
        const uint64_t bits = summa_dron__read_u64_le(data + *pos);
        *pos += 8u;
        double d = 0.0;
        memcpy(&d, &bits, sizeof(d));
        if (!isfinite(d)) {
            return summa_dron__err_result(
                SummaDronErrInvalidFormat, op_off, 0u, 0u, "non-finite float64 in binary stream");
        }
        return (SummaDronResult){.ok = true, .value = summa_dron_make_float(d), .error = {.code = SummaDronOk}};
    }
    case SummaDronBinString:
    case SummaDronBinBytes: {
        uint64_t       blen = 0u;
        SummaDronError err  = {};
        if (!summa_dron__read_uleb128(data, len, pos, &blen, &err)) {
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        if (blen > (uint64_t)(len - *pos)) {
            return summa_dron__err_result(
                SummaDronErrUnexpectedEof, *pos, 0u, 0u, "string/bytes payload extends past EOF");
        }
        const SummaDronType t = op == SummaDronBinString ? SummaDronString : SummaDronBytes;
        SummaDron           v = summa_dron__make_slice(t, (const char*)(data + *pos), (size_t)blen);
        if (v.type != t) {
            return summa_dron__err_result(SummaDronErrAlloc, op_off, 0u, 0u, "out of memory");
        }
        *pos += (size_t)blen;
        return (SummaDronResult){.ok = true, .value = v, .error = {.code = SummaDronOk}};
    }
    case SummaDronBinSymbol:
    case SummaDronBinKeyword:
    case SummaDronBinRef: {
        uint64_t       idx = 0u;
        SummaDronError err = {};
        if (!summa_dron__read_uleb128(data, len, pos, &idx, &err)) {
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        if (idx >= (uint64_t)sym_count) {
            return summa_dron__err_result(SummaDronErrInvalidFormat, op_off, 0u, 0u, "symbol index out of range");
        }
        const SummaDronType t = (op == SummaDronBinSymbol)
                                    ? SummaDronSymbol
                                    : (op == SummaDronBinKeyword ? SummaDronKeyword : SummaDronRef);
        SummaDron           v = summa_dron__make_slice(t, syms[idx].ptr, syms[idx].len);
        if (v.type != t) {
            return summa_dron__err_result(SummaDronErrAlloc, op_off, 0u, 0u, "out of memory");
        }
        return (SummaDronResult){.ok = true, .value = v, .error = {.code = SummaDronOk}};
    }
    case SummaDronBinList: {
        uint64_t       count = 0u;
        SummaDronError err   = {};
        if (!summa_dron__read_uleb128(data, len, pos, &count, &err)) {
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        if (count > (uint64_t)(len - *pos)) {
            return summa_dron__err_result(
                SummaDronErrUnexpectedEof, op_off, 0u, 0u, "list item count exceeds remaining bytes");
        }
        SummaDron list = summa_dron_make_list();
        for (uint64_t i = 0u; i < count; i++) {
            SummaDronResult elem = summa_dron__decode_node(data, len, pos, syms, sym_count, depth + 1u);
            if (!elem.ok) {
                summa_dron_free(&list);
                return elem;
            }
            if (!summa_dron_list_push(&list, elem.value)) {
                summa_dron_free(&elem.value);
                summa_dron_free(&list);
                return summa_dron__err_result(SummaDronErrAlloc, op_off, 0u, 0u, "out of memory");
            }
        }
        return (SummaDronResult){.ok = true, .value = list, .error = {.code = SummaDronOk}};
    }
    case SummaDronBinMap: {
        uint64_t       pair_count = 0u;
        SummaDronError err        = {};
        if (!summa_dron__read_uleb128(data, len, pos, &pair_count, &err)) {
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        if (pair_count > (uint64_t)((len - *pos) / 2u)) {
            return summa_dron__err_result(
                SummaDronErrUnexpectedEof, op_off, 0u, 0u, "map pair count exceeds remaining bytes");
        }
        SummaDron map = summa_dron_make_map();
        for (uint64_t i = 0u; i < pair_count; i++) {
            SummaDronResult k = summa_dron__decode_node(data, len, pos, syms, sym_count, depth + 1u);
            if (!k.ok) {
                summa_dron_free(&map);
                return k;
            }
            SummaDronResult v = summa_dron__decode_node(data, len, pos, syms, sym_count, depth + 1u);
            if (!v.ok) {
                summa_dron_free(&k.value);
                summa_dron_free(&map);
                return v;
            }
            if (!summa_dron_map_set(&map, k.value, v.value)) {
                summa_dron_free(&k.value);
                summa_dron_free(&v.value);
                summa_dron_free(&map);
                return summa_dron__err_result(SummaDronErrAlloc, op_off, 0u, 0u, "out of memory");
            }
        }
        return (SummaDronResult){.ok = true, .value = map, .error = {.code = SummaDronOk}};
    }
    case SummaDronBinTagged: {
        uint64_t       idx = 0u;
        SummaDronError err = {};
        if (!summa_dron__read_uleb128(data, len, pos, &idx, &err)) {
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        if (idx >= (uint64_t)sym_count) {
            return summa_dron__err_result(SummaDronErrInvalidFormat, op_off, 0u, 0u, "tag symbol index out of range");
        }
        SummaDronResult inner = summa_dron__decode_node(data, len, pos, syms, sym_count, depth + 1u);
        if (!inner.ok) {
            return inner;
        }
        SummaDron tagged = summa_dron_make_tagged_len(syms[idx].ptr, syms[idx].len, inner.value);
        if (tagged.type != SummaDronTagged) {
            return summa_dron__err_result(SummaDronErrAlloc, op_off, 0u, 0u, "out of memory");
        }
        return (SummaDronResult){.ok = true, .value = tagged, .error = {.code = SummaDronOk}};
    }
    }

    return summa_dron__err_result(SummaDronErrInvalidFormat, op_off, 0u, 0u, "unknown binary opcode 0x%02x", op);
}

SummaDronResult summa_dron_decode_binary(const uint8_t* const data, const size_t len) {
    if (!data && len > 0u) {
        return summa_dron__err_result(SummaDronErrInvalidArg, 0u, 0u, 0u, "null binary buffer");
    }
    if (len < SUMMA_DRON_BINARY_HEADER_SIZE) {
        return summa_dron__err_result(SummaDronErrUnexpectedEof, len, 0u, 0u, "binary DRON header truncated");
    }
    if (data[0] != SUMMA_DRON_BINARY_MAGIC_0 || data[1] != SUMMA_DRON_BINARY_MAGIC_1 ||
        data[2] != SUMMA_DRON_BINARY_MAGIC_2 || data[3] != SUMMA_DRON_BINARY_MAGIC_3) {
        return summa_dron__err_result(SummaDronErrInvalidFormat, 0u, 0u, 0u, "invalid DRON binary magic");
    }
    if (data[4] != SUMMA_DRON_BINARY_VERSION) {
        return summa_dron__err_result(SummaDronErrInvalidFormat, 4u, 0u, 0u, "unsupported DRON binary version");
    }
    if (data[5] != 0x00u || data[6] != 0x00u || data[7] != 0x00u) {
        return summa_dron__err_result(
            SummaDronErrInvalidFormat, 5u, 0u, 0u, "non-zero flags or reserved bytes in DRON header");
    }

    const uint32_t sym_count = summa_dron__read_u32_le(data + 8);
    if ((size_t)sym_count > len - SUMMA_DRON_BINARY_HEADER_SIZE) {
        return summa_dron__err_result(
            SummaDronErrUnexpectedEof, 8u, 0u, 0u, "symbol table count exceeds remaining bytes");
    }

    SummaDronBinSym* syms = nullptr;
    if (sym_count > 0u) {
        syms = (SummaDronBinSym*)calloc((size_t)sym_count, sizeof(SummaDronBinSym));
        if (!syms) {
            return summa_dron__err_result(SummaDronErrAlloc, 8u, 0u, 0u, "out of memory");
        }
    }

    size_t pos = SUMMA_DRON_BINARY_HEADER_SIZE;
    for (uint32_t i = 0u; i < sym_count; i++) {
        uint64_t       slen = 0u;
        SummaDronError err  = {};
        if (!summa_dron__read_uleb128(data, len, &pos, &slen, &err)) {
            free(syms);
            return (SummaDronResult){.ok = false, .value = {.type = SummaDronNil}, .error = err};
        }
        if (slen > (uint64_t)(len - pos)) {
            free(syms);
            return summa_dron__err_result(
                SummaDronErrUnexpectedEof, pos, 0u, 0u, "symbol table entry extends past EOF");
        }
        syms[i] = (SummaDronBinSym){.ptr = (const char*)(data + pos), .len = (size_t)slen};
        pos += (size_t)slen;
    }

    SummaDronResult res = summa_dron__decode_node(data, len, &pos, syms, sym_count, 0u);
    free(syms);
    if (!res.ok) {
        return res;
    }
    if (pos != len) {
        summa_dron_free(&res.value);
        return summa_dron__err_result(
            SummaDronErrTrailingInput, pos, 0u, 0u, "trailing bytes after binary root value");
    }
    return res;
}

SummaDronResult summa_dron_parse_any(const uint8_t* const data, const size_t len) {
    /* Text may be the symbol DRON, but there the next byte is never a control character other than a
     * line break or tab. In binary it is the version. */
    if (data && len > 4u && memcmp(data, "DRON", 4u) == 0 && data[4] < 0x20u && data[4] != '\t' && data[4] != '\n' &&
        data[4] != '\r') {
        return summa_dron_decode_binary(data, len);
    }
    return summa_dron_parse_text((const char*)data, len);
}

static bool summa_dron__name_is_textual(const SummaDronType type, const char* const name, const size_t len) {
    if (len == 0u || !summa_dron__is_ident_start((unsigned char)name[0])) {
        return false;
    }
    for (size_t i = 1u; i < len; i++) {
        if (!summa_dron__is_ident_cont((unsigned char)name[i])) {
            return false;
        }
    }
    return type != SummaDronSymbol ||
           (!summa_dron__is_number_start(name, 0u, len) && !(len == 3u && memcmp(name, "nil", 3u) == 0));
}

static SummaDronError summa_dron__check_names_depth(const SummaDron* const v, const size_t depth) {
    if (!v) {
        return summa_dron__make_error(SummaDronErrInvalidArg, 0u, 0u, 0u, "null DRON value");
    }
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron__make_error(SummaDronErrDepthExceeded, 0u, 0u, 0u, "maximum nesting depth exceeded");
    }
    const char* kind = nullptr;
    const char* name = nullptr;
    size_t      len  = 0u;
    switch (v->type) {
    case SummaDronNil:
    case SummaDronBool:
    case SummaDronInt:
    case SummaDronFloat:
    case SummaDronString:
    case SummaDronBytes:
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronSymbol:
    case SummaDronKeyword:
    case SummaDronRef:
        kind = v->type == SummaDronSymbol ? "symbol" : (v->type == SummaDronKeyword ? "keyword" : "ref");
        name = v->as.slice.data;
        len  = v->as.slice.len;
        break;
    case SummaDronList:
        for (size_t i = 0u; i < v->as.list.len; i++) {
            const SummaDronError err = summa_dron__check_names_depth(&v->as.list.items[i], depth + 1u);
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronMap:
        for (size_t i = 0u; i < v->as.map.len; i++) {
            SummaDronError err = summa_dron__check_names_depth(&v->as.map.entries[i].key, depth + 1u);
            if (err.code == SummaDronOk) {
                err = summa_dron__check_names_depth(&v->as.map.entries[i].value, depth + 1u);
            }
            if (err.code != SummaDronOk) {
                return err;
            }
        }
        return (SummaDronError){.code = SummaDronOk};
    case SummaDronTagged: {
        const SummaDronError err = summa_dron__check_names_depth(v->as.tagged.inner, depth + 1u);
        if (err.code != SummaDronOk) {
            return err;
        }
        kind = "tag";
        name = v->as.tagged.tag;
        len  = v->as.tagged.tag_len;
        break;
    }
    }
    if (kind && !summa_dron__name_is_textual(v->type, name, len)) {
        return summa_dron__make_error(SummaDronErrInvalidFormat,
                                      0u,
                                      0u,
                                      0u,
                                      "%s \"%.*s\" cannot be written as text",
                                      kind,
                                      (int)(len < 48u ? len : 48u),
                                      name);
    }
    return (SummaDronError){.code = SummaDronOk};
}

SummaDronError summa_dron_check_names(const SummaDron* const val) {
    return summa_dron__check_names_depth(val, 0u);
}

void summa_dron_error_describe(const SummaDronError* const err, char* const out, const size_t cap) {
    if (!err || !out || cap == 0u) {
        return;
    }
    if (err->line > 0u) {
        snprintf(out, cap, "line %zu, column %zu: %s", err->line, err->column, err->message);
    } else if (err->offset > 0u) {
        snprintf(out, cap, "byte %zu: %s", err->offset, err->message);
    } else {
        snprintf(out, cap, "%s", err->message);
    }
}

/* ── Files ───────────────────────────────────────────────────────────────── */

SummaDronResult summa_dron_read_file(const char* const path) {
    if (!path) {
        return summa_dron__err_result(SummaDronErrInvalidArg, 0u, 0u, 0u, "null path");
    }
    FILE* const f = fopen(path, "rb");
    if (!f) {
        return summa_dron__err_result(SummaDronErrIo, 0u, 0u, 0u, "cannot open: %s", strerror(errno));
    }
    SummaDronWriter w = {};
    while (!ferror(f) && !feof(f)) {
        if (!summa_dron__writer_reserve(&w, 65536u)) {
            free(w.data);
            fclose(f);
            return summa_dron__err_result(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
        }
        w.len += fread(w.data + w.len, 1u, w.cap - w.len, f);
    }
    const bool failed = ferror(f) != 0;
    const int  code   = errno;
    fclose(f);
    if (failed) {
        free(w.data);
        return summa_dron__err_result(SummaDronErrIo, 0u, 0u, 0u, "cannot read: %s", strerror(code));
    }
    const SummaDronResult res = summa_dron_parse_any(w.data, w.len);
    free(w.data);
    return res;
}

static bool summa_dron__write_synced(FILE* const f, const SummaDronBuffer* const buf, const bool newline) {
    bool ok = fwrite(buf->data, 1u, buf->len, f) == buf->len;
    ok      = ok && (!newline || fputc('\n', f) != EOF);
    ok      = ok && fflush(f) == 0;
#ifdef SUMMA_DRON__HAS_FSYNC
    /* Without this a power cut after the rename could leave an empty file. EINVAL: the target cannot sync. */
    ok = ok && (fsync(fileno(f)) == 0 || errno == EINVAL);
#endif
    const int code = errno;
    const int rc   = fclose(f);
    if (!ok) {
        errno = code;
    }
    return ok && rc == 0;
}

static bool summa_dron__has_suffix(const char* const s, const char* const suffix) {
    const size_t n = strlen(s);
    const size_t m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static SummaDronError summa_dron__write_file(const char* const path, const SummaDron* const val) {
    if (!path || !val) {
        return summa_dron__make_error(SummaDronErrInvalidArg, 0u, 0u, 0u, "null path or value");
    }
    const bool binary = summa_dron__has_suffix(path, ".dronb");
    if (!binary && !summa_dron__has_suffix(path, ".dron")) {
        return summa_dron__make_error(
            SummaDronErrInvalidArg, 0u, 0u, 0u, "output path must end in .dron for text or .dronb for binary");
    }
    if (!binary) {
        const SummaDronError names = summa_dron_check_names(val);
        if (names.code != SummaDronOk) {
            return names;
        }
    }
    SummaDronBytesResult bytes = binary ? summa_dron_encode_binary(val) : summa_dron_format_text(val, true);
    if (!bytes.ok) {
        return bytes.error;
    }

    const size_t tmp_cap = strlen(path) + 16u;
    char* const  tmp     = (char*)malloc(tmp_cap);
    if (!tmp) {
        summa_dron_buffer_free(&bytes.buffer);
        return summa_dron__make_error(SummaDronErrAlloc, 0u, 0u, 0u, "out of memory");
    }
    /* Exclusive creation, so two writers never share a file. Names are only taken by those and by crashes. */
    FILE* f = nullptr;
    for (unsigned i = 0u; !f && i < 1000u; i++) {
        snprintf(tmp, tmp_cap, "%s.%u.tmp", path, i);
        f = fopen(tmp, "wbx");
        if (!f && errno != EEXIST) {
            break;
        }
    }
    if (!f) {
        const int code = errno;
        free(tmp);
        summa_dron_buffer_free(&bytes.buffer);
        return summa_dron__make_error(
            SummaDronErrIo, 0u, 0u, 0u, "cannot create a temporary file: %s", strerror(code));
    }

    SummaDronError err = {.code = SummaDronOk};
    if (!summa_dron__write_synced(f, &bytes.buffer, !binary)) {
        err = summa_dron__make_error(SummaDronErrIo, 0u, 0u, 0u, "cannot write: %s", strerror(errno));
    }
    summa_dron_buffer_free(&bytes.buffer);
    if (err.code == SummaDronOk) {
        SummaDronResult check = summa_dron_read_file(tmp);
        if (!check.ok || !summa_dron_equals(val, &check.value)) {
            err = summa_dron__make_error(SummaDronErrIo, 0u, 0u, 0u, "the written file does not read back the same");
        }
        summa_dron_free(&check.value);
    }
    /* ponytail: the new file gets default permissions and replaces a symlink rather than its target. */
    if (err.code == SummaDronOk && rename(tmp, path) != 0) {
        err = summa_dron__make_error(SummaDronErrIo, 0u, 0u, 0u, "cannot replace the file: %s", strerror(errno));
    }
    if (err.code != SummaDronOk) {
        remove(tmp);
    }
    free(tmp);
    return err;
}

bool summa_dron_write_file(const char* const path, const SummaDron* const val, SummaDronError* const err) {
    const SummaDronError result = summa_dron__write_file(path, val);
    if (err) {
        *err = result;
    }
    return result.code == SummaDronOk;
}

#endif /* SUMMA_DRON_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DRON_IMPLEMENTATION */
