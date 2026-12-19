#ifndef SUMMA_CBOR_H
#define SUMMA_CBOR_H

/*
 * summa/cbor/cbor.h — Zero-dependency ISO C23 RFC 8949 CBOR codec,
 *                     Core Deterministic Encoding (§4.2), typed DOM/builder,
 *                     and RFC 8949 §8 diagnostic notation formatter.
 *
 * Single-file STB-style header. Pure ISO C23 standard library only.
 * Define SUMMA_CBOR_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SUMMA_CBOR_DEFAULT_MAX_DEPTH
#define SUMMA_CBOR_DEFAULT_MAX_DEPTH 128u
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_CBOR_UINT = 0,  /* Major 0: 0 .. 2^64 - 1 */
    SUMMA_CBOR_NINT,      /* Major 1: value = -1 - nint_arg (-2^64 .. -1) */
    SUMMA_CBOR_BYTES,     /* Major 2: raw byte string */
    SUMMA_CBOR_TEXT,      /* Major 3: UTF-8 text string */
    SUMMA_CBOR_ARRAY,     /* Major 4 */
    SUMMA_CBOR_MAP,       /* Major 5 */
    SUMMA_CBOR_TAG,       /* Major 6 */
    SUMMA_CBOR_BOOL,      /* Major 7: 20/21 */
    SUMMA_CBOR_NULL,      /* Major 7: 22 */
    SUMMA_CBOR_UNDEFINED, /* Major 7: 23 */
    SUMMA_CBOR_SIMPLE,    /* Major 7: simple value 0..19, 32..255 */
    SUMMA_CBOR_FLOAT,     /* Major 7: IEEE 754 binary16/32/64 */
} SummaCborType;

typedef enum {
    SUMMA_CBOR_OK = 0,
    SUMMA_CBOR_ERR_INVALID_ARG,
    SUMMA_CBOR_ERR_TRUNCATED,
    SUMMA_CBOR_ERR_TRAILING_BYTES,
    SUMMA_CBOR_ERR_SYNTAX,
    SUMMA_CBOR_ERR_INVALID_UTF8,
    SUMMA_CBOR_ERR_NON_CANONICAL,
    SUMMA_CBOR_ERR_DUPLICATE_KEY,
    SUMMA_CBOR_ERR_DEPTH_EXCEEDED,
    SUMMA_CBOR_ERR_INDEFINITE_FORBIDDEN,
    SUMMA_CBOR_ERR_OOM,
} SummaCborStatus;

typedef struct SummaCborValue    SummaCborValue;
typedef struct SummaCborMapEntry SummaCborMapEntry;
typedef struct SummaCborTag      SummaCborTag;

typedef struct {
    uint8_t* data;
    size_t   len;
} SummaCborBytes;

typedef struct {
    char*  data;
    size_t len;
} SummaCborText;

typedef struct {
    SummaCborValue* items;
    size_t          len;
    size_t          cap;
} SummaCborArray;

typedef struct {
    SummaCborMapEntry* entries;
    size_t             len;
    size_t             cap;
} SummaCborMap;

struct SummaCborValue {
    SummaCborType type;
    union {
        uint64_t       uint_val;
        uint64_t       nint_arg; /* represents -1 - nint_arg */
        SummaCborBytes bytes;
        SummaCborText  text;
        SummaCborArray array;
        SummaCborMap   map;
        SummaCborTag*  tag;
        bool           boolean;
        uint8_t        simple;
        double         floating;
    } as;
};

struct SummaCborMapEntry {
    SummaCborValue key;
    SummaCborValue value;
};

struct SummaCborTag {
    uint64_t       number;
    SummaCborValue value;
};

typedef struct {
    size_t max_depth;
    bool   strict_utf8;
    bool   allow_indefinite;
    bool   require_deterministic;
    bool   reject_duplicate_keys;
    bool   allow_trailing_bytes;
} SummaCborDecodeOptions;

typedef struct {
    bool deterministic;
    bool preferred_float;
} SummaCborEncodeOptions;

typedef struct {
    SummaCborStatus status;
    SummaCborValue  value;
    size_t          consumed;
    size_t          error_offset;
} SummaCborDecodeResult;

typedef struct {
    SummaCborStatus status;
    uint8_t*        data;
    size_t          len;
} SummaCborEncodeResult;

/* ── IEEE 754 Half/Single/Double Helpers ──────────────────────────────────── */

double summa_cbor_f16_to_double(uint16_t half);
bool   summa_cbor_double_to_f16_exact(double d, uint16_t* out_half);
bool   summa_cbor_double_to_f32_exact(double d, uint32_t* out_bits);

/* ── Codec & Diagnostic API ───────────────────────────────────────────────── */

const char*            summa_cbor_status_str(SummaCborStatus status);
SummaCborDecodeOptions summa_cbor_default_decode_options(void);
SummaCborEncodeOptions summa_cbor_default_encode_options(void);

SummaCborDecodeResult summa_cbor_decode_opts(const uint8_t* data, size_t len, const SummaCborDecodeOptions* opts);
SummaCborDecodeResult summa_cbor_decode(const uint8_t* data, size_t len);
SummaCborEncodeResult summa_cbor_encode_opts(const SummaCborValue* val, const SummaCborEncodeOptions* opts);
SummaCborEncodeResult summa_cbor_encode(const SummaCborValue* val);
void                  summa_cbor_free_encode(SummaCborEncodeResult* res);

bool summa_cbor_to_diagnostic(const SummaCborValue* val, char** out_str, size_t* out_len);

/* ── DOM Constructors, Query, Mutation & Free ─────────────────────────────── */

SummaCborValue summa_cbor_uint(uint64_t val);
SummaCborValue summa_cbor_nint(uint64_t nint_arg);
SummaCborValue summa_cbor_int(int64_t val);
SummaCborValue summa_cbor_bytes(const uint8_t* data, size_t len);
SummaCborValue summa_cbor_text(const char* cstr);
SummaCborValue summa_cbor_text_n(const char* str, size_t len);
SummaCborValue summa_cbor_array(void);
SummaCborValue summa_cbor_map(void);
SummaCborValue summa_cbor_tag(uint64_t number, SummaCborValue item, bool* ok);
SummaCborValue summa_cbor_bool(bool val);
SummaCborValue summa_cbor_null(void);
SummaCborValue summa_cbor_undefined(void);
SummaCborValue summa_cbor_simple(uint8_t val);
SummaCborValue summa_cbor_float(double val);

bool           summa_cbor_as_i64(const SummaCborValue* val, int64_t* out);
void           summa_cbor_free(SummaCborValue* val);
SummaCborValue summa_cbor_clone(const SummaCborValue* val, bool* ok);
bool           summa_cbor_equals(const SummaCborValue* a, const SummaCborValue* b);

size_t                summa_cbor_array_len(const SummaCborValue* arr);
const SummaCborValue* summa_cbor_array_get(const SummaCborValue* arr, size_t index);
bool                  summa_cbor_array_push(SummaCborValue* arr, SummaCborValue item);

size_t                summa_cbor_map_len(const SummaCborValue* map);
const SummaCborValue* summa_cbor_map_get(const SummaCborValue* map, const SummaCborValue* key);
const SummaCborValue* summa_cbor_map_get_text(const SummaCborValue* map, const char* key);
const SummaCborValue* summa_cbor_map_get_int(const SummaCborValue* map, int64_t key);
bool                  summa_cbor_map_set(SummaCborValue* map, SummaCborValue key, SummaCborValue value);
bool                  summa_cbor_map_set_text(SummaCborValue* map, const char* key, SummaCborValue value);
bool                  summa_cbor_map_set_int(SummaCborValue* map, int64_t key, SummaCborValue value);
bool                  summa_cbor_map_remove(SummaCborValue* map, const SummaCborValue* key);

#endif /* SUMMA_CBOR_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CBOR_IMPLEMENTATION
#ifndef SUMMA_CBOR_IMPLEMENTATION_ONCE
#define SUMMA_CBOR_IMPLEMENTATION_ONCE

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_CBOR__SAFETY_DEPTH 512u

/* ── Buffer & UTF-8 Helpers ───────────────────────────────────────────────── */

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaCborBuf;

static bool summa_cbor__buf_reserve(SummaCborBuf* b, size_t extra) {
    if (extra > SIZE_MAX - b->len) {
        return false;
    }
    size_t needed = b->len + extra;
    if (needed <= b->cap) {
        return true;
    }
    size_t new_cap = b->cap == 0u ? 64u : b->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* next = (uint8_t*)realloc(b->data, new_cap);
    if (!next) {
        return false;
    }
    b->data = next;
    b->cap  = new_cap;
    return true;
}

static bool summa_cbor__buf_push(SummaCborBuf* b, uint8_t byte) {
    if (!summa_cbor__buf_reserve(b, 1u)) {
        return false;
    }
    b->data[b->len++] = byte;
    return true;
}

static bool summa_cbor__buf_append(SummaCborBuf* b, const void* src, size_t n) {
    if (n == 0u) {
        return true;
    }
    if (!summa_cbor__buf_reserve(b, n)) {
        return false;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

static bool summa_cbor__buf_cstr(SummaCborBuf* b, const char* s) {
    return summa_cbor__buf_append(b, s, strlen(s));
}

static bool summa_cbor__valid_utf8(const uint8_t* s, size_t len) {
    size_t i = 0u;
    while (i < len) {
        uint8_t b0 = s[i];
        if (b0 < 0x80u) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1u >= len || (s[i + 1u] & 0xC0u) != 0x80u) {
                return false;
            }
            i += 2u;
        } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2u >= len || (s[i + 1u] & 0xC0u) != 0x80u || (s[i + 2u] & 0xC0u) != 0x80u) {
                return false;
            }
            if ((b0 == 0xE0u && s[i + 1u] < 0xA0u) || (b0 == 0xEDu && s[i + 1u] >= 0xA0u)) {
                return false;
            }
            i += 3u;
        } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3u >= len || (s[i + 1u] & 0xC0u) != 0x80u || (s[i + 2u] & 0xC0u) != 0x80u ||
                (s[i + 3u] & 0xC0u) != 0x80u) {
                return false;
            }
            if ((b0 == 0xF0u && s[i + 1u] < 0x90u) || (b0 == 0xF4u && s[i + 1u] > 0x8Fu)) {
                return false;
            }
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

static uint8_t* summa_cbor__dup_bytes(const uint8_t* src, size_t len) {
    if (len == SIZE_MAX || (!src && len > 0u)) {
        return nullptr;
    }
    uint8_t* out = (uint8_t*)malloc(len + 1u);
    if (!out) {
        return nullptr;
    }
    if (len > 0u) {
        memcpy(out, src, len);
    }
    out[len] = 0u;
    return out;
}

/* ── IEEE 754 Half/Single/Double Helpers ──────────────────────────────────── */

double summa_cbor_f16_to_double(uint16_t half) {
    uint64_t sign = (uint64_t)((half >> 15u) & 1u);
    uint32_t exp  = (uint32_t)((half >> 10u) & 0x1Fu);
    uint32_t mant = (uint32_t)(half & 0x3FFu);

    if (exp == 0u) {
        if (mant == 0u) {
            uint64_t zbits = sign << 63u;
            double   z     = 0.0;
            memcpy(&z, &zbits, 8u);
            return z;
        }
        double sub = (double)mant * (1.0 / 16777216.0); /* exact 2^-24 */
        return sign ? -sub : sub;
    }
    if (exp == 31u) {
        if (mant == 0u) {
            return sign ? -INFINITY : INFINITY;
        }
        return NAN;
    }

    uint64_t f64_bits = (sign << 63u) | ((uint64_t)(exp - 15u + 1023u) << 52u) | ((uint64_t)mant << 42u);
    double   out      = 0.0;
    memcpy(&out, &f64_bits, 8u);
    return out;
}

bool summa_cbor_double_to_f16_exact(double d, uint16_t* out_half) {
    uint64_t bits = 0u;
    memcpy(&bits, &d, 8u);
    uint16_t sign   = (uint16_t)((bits >> 63u) & 1u);
    int      exp64  = (int)((bits >> 52u) & 0x7FFu);
    uint64_t mant64 = bits & 0x000FFFFFFFFFFFFFULL;

    if (exp64 == 0x7FF) {
        if (out_half) {
            *out_half = (mant64 != 0u) ? 0x7E00u : (uint16_t)((sign << 15u) | 0x7C00u);
        }
        return true;
    }
    if (exp64 == 0) {
        if (mant64 != 0u) {
            return false;
        }
        if (out_half) {
            *out_half = (uint16_t)(sign << 15u);
        }
        return true;
    }

    int exp = exp64 - 1023;
    if (exp >= -14 && exp <= 15) {
        if ((mant64 & ((1ULL << 42u) - 1ULL)) != 0ULL) {
            return false;
        }
        if (out_half) {
            *out_half = (uint16_t)((sign << 15u) | ((uint16_t)(exp + 15) << 10u) | (uint16_t)(mant64 >> 42u));
        }
        return true;
    }
    if (exp >= -24 && exp < -14) {
        uint64_t full  = (1ULL << 52u) | mant64;
        int      shift = 42 + (-14 - exp);
        if ((full & ((1ULL << shift) - 1ULL)) != 0ULL) {
            return false;
        }
        if (out_half) {
            *out_half = (uint16_t)((sign << 15u) | (uint16_t)(full >> shift));
        }
        return true;
    }
    return false;
}

bool summa_cbor_double_to_f32_exact(double d, uint32_t* out_bits) {
    if (isnan(d)) {
        return false; /* preferred NaN is binary16 0x7E00 */
    }
    float    f  = (float)d;
    double   rt = (double)f;
    uint64_t b1 = 0u, b2 = 0u;
    memcpy(&b1, &d, 8u);
    memcpy(&b2, &rt, 8u);
    if (b1 != b2) {
        return false;
    }
    if (out_bits) {
        memcpy(out_bits, &f, 4u);
    }
    return true;
}

/* ── Status & Options ─────────────────────────────────────────────────────── */

const char* summa_cbor_status_str(SummaCborStatus status) {
    switch (status) {
    case SUMMA_CBOR_OK:
        return "ok";
    case SUMMA_CBOR_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_CBOR_ERR_TRUNCATED:
        return "truncated CBOR input";
    case SUMMA_CBOR_ERR_TRAILING_BYTES:
        return "unexpected trailing bytes after CBOR item";
    case SUMMA_CBOR_ERR_SYNTAX:
        return "malformed CBOR syntax";
    case SUMMA_CBOR_ERR_INVALID_UTF8:
        return "invalid UTF-8 in CBOR text string";
    case SUMMA_CBOR_ERR_NON_CANONICAL:
        return "CBOR violates deterministic encoding rules";
    case SUMMA_CBOR_ERR_DUPLICATE_KEY:
        return "duplicate key in CBOR map";
    case SUMMA_CBOR_ERR_DEPTH_EXCEEDED:
        return "maximum CBOR nesting depth exceeded";
    case SUMMA_CBOR_ERR_INDEFINITE_FORBIDDEN:
        return "indefinite-length CBOR item forbidden";
    case SUMMA_CBOR_ERR_OOM:
        return "out of memory";
    }
    return "unknown CBOR error";
}

SummaCborDecodeOptions summa_cbor_default_decode_options(void) {
    return (SummaCborDecodeOptions){
        .max_depth             = SUMMA_CBOR_DEFAULT_MAX_DEPTH,
        .strict_utf8           = true,
        .allow_indefinite      = true,
        .require_deterministic = false,
        .reject_duplicate_keys = false,
        .allow_trailing_bytes  = false,
    };
}

SummaCborEncodeOptions summa_cbor_default_encode_options(void) {
    return (SummaCborEncodeOptions){
        .deterministic   = true,
        .preferred_float = true,
    };
}

/* ── DOM Constructors, Lifecycle & Equality ───────────────────────────────── */

SummaCborValue summa_cbor_uint(uint64_t val) {
    return (SummaCborValue){.type = SUMMA_CBOR_UINT, .as.uint_val = val};
}

SummaCborValue summa_cbor_nint(uint64_t nint_arg) {
    return (SummaCborValue){.type = SUMMA_CBOR_NINT, .as.nint_arg = nint_arg};
}

SummaCborValue summa_cbor_int(int64_t val) {
    if (val >= 0) {
        return summa_cbor_uint((uint64_t)val);
    }
    /* Compute -1 - val safely without UB on INT64_MIN */
    uint64_t arg = (uint64_t)(-(val + 1));
    return summa_cbor_nint(arg);
}

SummaCborValue summa_cbor_bytes(const uint8_t* data, size_t len) {
    SummaCborValue v = {.type = SUMMA_CBOR_BYTES};
    v.as.bytes.data  = summa_cbor__dup_bytes(data ? data : (const uint8_t*)"", len);
    v.as.bytes.len   = v.as.bytes.data ? len : 0u;
    return v;
}

SummaCborValue summa_cbor_text_n(const char* str, size_t len) {
    SummaCborValue v = {.type = SUMMA_CBOR_TEXT};
    v.as.text.data   = (char*)summa_cbor__dup_bytes((const uint8_t*)(str ? str : ""), len);
    v.as.text.len    = v.as.text.data ? len : 0u;
    return v;
}

SummaCborValue summa_cbor_text(const char* cstr) {
    return summa_cbor_text_n(cstr ? cstr : "", cstr ? strlen(cstr) : 0u);
}

SummaCborValue summa_cbor_array(void) {
    return (SummaCborValue){.type = SUMMA_CBOR_ARRAY};
}

SummaCborValue summa_cbor_map(void) {
    return (SummaCborValue){.type = SUMMA_CBOR_MAP};
}

SummaCborValue summa_cbor_tag(uint64_t number, SummaCborValue item, bool* ok) {
    SummaCborTag* t = (SummaCborTag*)malloc(sizeof(*t));
    if (!t) {
        if (ok) {
            *ok = false;
        }
        summa_cbor_free(&item);
        return summa_cbor_null();
    }
    t->number = number;
    t->value  = item;
    if (ok) {
        *ok = true;
    }
    return (SummaCborValue){.type = SUMMA_CBOR_TAG, .as.tag = t};
}

SummaCborValue summa_cbor_bool(bool val) {
    return (SummaCborValue){.type = SUMMA_CBOR_BOOL, .as.boolean = val};
}

SummaCborValue summa_cbor_null(void) {
    return (SummaCborValue){.type = SUMMA_CBOR_NULL};
}

SummaCborValue summa_cbor_undefined(void) {
    return (SummaCborValue){.type = SUMMA_CBOR_UNDEFINED};
}

SummaCborValue summa_cbor_simple(uint8_t val) {
    return (SummaCborValue){.type = SUMMA_CBOR_SIMPLE, .as.simple = val};
}

SummaCborValue summa_cbor_float(double val) {
    return (SummaCborValue){.type = SUMMA_CBOR_FLOAT, .as.floating = val};
}

bool summa_cbor_as_i64(const SummaCborValue* val, int64_t* out) {
    if (!val || !out) {
        return false;
    }
    if (val->type == SUMMA_CBOR_UINT) {
        if (val->as.uint_val > (uint64_t)INT64_MAX) {
            return false;
        }
        *out = (int64_t)val->as.uint_val;
        return true;
    }
    if (val->type == SUMMA_CBOR_NINT) {
        if (val->as.nint_arg > (uint64_t)INT64_MAX) {
            return false;
        }
        *out = -(int64_t)val->as.nint_arg - 1;
        return true;
    }
    return false;
}

void summa_cbor_free(SummaCborValue* val) {
    if (!val) {
        return;
    }
    switch (val->type) {
    case SUMMA_CBOR_BYTES:
        free(val->as.bytes.data);
        break;
    case SUMMA_CBOR_TEXT:
        free(val->as.text.data);
        break;
    case SUMMA_CBOR_ARRAY:
        for (size_t i = 0u; i < val->as.array.len; ++i) {
            summa_cbor_free(&val->as.array.items[i]);
        }
        free(val->as.array.items);
        break;
    case SUMMA_CBOR_MAP:
        for (size_t i = 0u; i < val->as.map.len; ++i) {
            summa_cbor_free(&val->as.map.entries[i].key);
            summa_cbor_free(&val->as.map.entries[i].value);
        }
        free(val->as.map.entries);
        break;
    case SUMMA_CBOR_TAG:
        if (val->as.tag) {
            summa_cbor_free(&val->as.tag->value);
            free(val->as.tag);
        }
        break;
    default:
        break;
    }
    *val = (SummaCborValue){0};
}

static SummaCborValue summa_cbor__clone_depth(const SummaCborValue* val, size_t depth, bool* ok) {
    if (!val || depth > SUMMA_CBOR__SAFETY_DEPTH) {
        *ok = false;
        return summa_cbor_null();
    }
    switch (val->type) {
    case SUMMA_CBOR_UINT:
        return summa_cbor_uint(val->as.uint_val);
    case SUMMA_CBOR_NINT:
        return summa_cbor_nint(val->as.nint_arg);
    case SUMMA_CBOR_BYTES: {
        SummaCborValue out = summa_cbor_bytes(val->as.bytes.data, val->as.bytes.len);
        if (!out.as.bytes.data) {
            *ok = false;
        }
        return out;
    }
    case SUMMA_CBOR_TEXT: {
        SummaCborValue out = summa_cbor_text_n(val->as.text.data, val->as.text.len);
        if (!out.as.text.data) {
            *ok = false;
        }
        return out;
    }
    case SUMMA_CBOR_ARRAY: {
        SummaCborValue out = summa_cbor_array();
        for (size_t i = 0u; i < val->as.array.len; ++i) {
            bool           iok  = true;
            SummaCborValue item = summa_cbor__clone_depth(&val->as.array.items[i], depth + 1u, &iok);
            if (!iok || !summa_cbor_array_push(&out, item)) {
                summa_cbor_free(&item);
                summa_cbor_free(&out);
                *ok = false;
                return summa_cbor_null();
            }
        }
        return out;
    }
    case SUMMA_CBOR_MAP: {
        SummaCborValue out = summa_cbor_map();
        for (size_t i = 0u; i < val->as.map.len; ++i) {
            bool           kok = true, vok = true;
            SummaCborValue k = summa_cbor__clone_depth(&val->as.map.entries[i].key, depth + 1u, &kok);
            SummaCborValue v = summa_cbor__clone_depth(&val->as.map.entries[i].value, depth + 1u, &vok);
            if (!kok || !vok || !summa_cbor_map_set(&out, k, v)) {
                summa_cbor_free(&k);
                summa_cbor_free(&v);
                summa_cbor_free(&out);
                *ok = false;
                return summa_cbor_null();
            }
        }
        return out;
    }
    case SUMMA_CBOR_TAG: {
        if (!val->as.tag) {
            *ok = false;
            return summa_cbor_null();
        }
        bool           iok   = true;
        SummaCborValue inner = summa_cbor__clone_depth(&val->as.tag->value, depth + 1u, &iok);
        if (!iok) {
            *ok = false;
            return summa_cbor_null();
        }
        return summa_cbor_tag(val->as.tag->number, inner, ok);
    }
    case SUMMA_CBOR_BOOL:
        return summa_cbor_bool(val->as.boolean);
    case SUMMA_CBOR_NULL:
        return summa_cbor_null();
    case SUMMA_CBOR_UNDEFINED:
        return summa_cbor_undefined();
    case SUMMA_CBOR_SIMPLE:
        return summa_cbor_simple(val->as.simple);
    case SUMMA_CBOR_FLOAT:
        return summa_cbor_float(val->as.floating);
    }
    *ok = false;
    return summa_cbor_null();
}

SummaCborValue summa_cbor_clone(const SummaCborValue* val, bool* ok) {
    bool  dummy = true;
    bool* res   = ok ? ok : &dummy;
    *res        = true;
    return summa_cbor__clone_depth(val, 0u, res);
}

static bool summa_cbor__equals_depth(const SummaCborValue* a, const SummaCborValue* b, size_t depth) {
    if (!a || !b) {
        return a == b;
    }
    if (depth > SUMMA_CBOR__SAFETY_DEPTH || a->type != b->type) {
        return false;
    }
    switch (a->type) {
    case SUMMA_CBOR_UINT:
        return a->as.uint_val == b->as.uint_val;
    case SUMMA_CBOR_NINT:
        return a->as.nint_arg == b->as.nint_arg;
    case SUMMA_CBOR_BYTES:
        return a->as.bytes.len == b->as.bytes.len &&
               (a->as.bytes.len == 0u || memcmp(a->as.bytes.data, b->as.bytes.data, a->as.bytes.len) == 0);
    case SUMMA_CBOR_TEXT:
        return a->as.text.len == b->as.text.len &&
               (a->as.text.len == 0u || memcmp(a->as.text.data, b->as.text.data, a->as.text.len) == 0);
    case SUMMA_CBOR_ARRAY:
        if (a->as.array.len != b->as.array.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.array.len; ++i) {
            if (!summa_cbor__equals_depth(&a->as.array.items[i], &b->as.array.items[i], depth + 1u)) {
                return false;
            }
        }
        return true;
    case SUMMA_CBOR_MAP:
        if (a->as.map.len != b->as.map.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.map.len; ++i) {
            const SummaCborValue* other = summa_cbor_map_get(b, &a->as.map.entries[i].key);
            if (!other || !summa_cbor__equals_depth(&a->as.map.entries[i].value, other, depth + 1u)) {
                return false;
            }
        }
        return true;
    case SUMMA_CBOR_TAG:
        if (!a->as.tag || !b->as.tag) {
            return a->as.tag == b->as.tag;
        }
        return a->as.tag->number == b->as.tag->number &&
               summa_cbor__equals_depth(&a->as.tag->value, &b->as.tag->value, depth + 1u);
    case SUMMA_CBOR_BOOL:
        return a->as.boolean == b->as.boolean;
    case SUMMA_CBOR_NULL:
    case SUMMA_CBOR_UNDEFINED:
        return true;
    case SUMMA_CBOR_SIMPLE:
        return a->as.simple == b->as.simple;
    case SUMMA_CBOR_FLOAT:
        if (isnan(a->as.floating) && isnan(b->as.floating)) {
            return true;
        }
        if (a->as.floating == 0.0 && b->as.floating == 0.0) {
            return signbit(a->as.floating) == signbit(b->as.floating);
        }
        return a->as.floating == b->as.floating;
    }
    return false;
}

bool summa_cbor_equals(const SummaCborValue* a, const SummaCborValue* b) {
    return summa_cbor__equals_depth(a, b, 0u);
}

/* ── Array & Map Helpers ──────────────────────────────────────────────────── */

size_t summa_cbor_array_len(const SummaCborValue* arr) {
    return (arr && arr->type == SUMMA_CBOR_ARRAY) ? arr->as.array.len : 0u;
}

const SummaCborValue* summa_cbor_array_get(const SummaCborValue* arr, size_t index) {
    if (!arr || arr->type != SUMMA_CBOR_ARRAY || index >= arr->as.array.len) {
        return nullptr;
    }
    return &arr->as.array.items[index];
}

bool summa_cbor_array_push(SummaCborValue* arr, SummaCborValue item) {
    if (!arr || arr->type != SUMMA_CBOR_ARRAY) {
        return false;
    }
    if (arr->as.array.len == arr->as.array.cap) {
        size_t new_cap = arr->as.array.cap == 0u ? 8u : arr->as.array.cap * 2u;
        if (new_cap < arr->as.array.len + 1u || new_cap > SIZE_MAX / sizeof(SummaCborValue)) {
            return false;
        }
        SummaCborValue* next = (SummaCborValue*)realloc(arr->as.array.items, new_cap * sizeof(SummaCborValue));
        if (!next) {
            return false;
        }
        arr->as.array.items = next;
        arr->as.array.cap   = new_cap;
    }
    arr->as.array.items[arr->as.array.len++] = item;
    return true;
}

size_t summa_cbor_map_len(const SummaCborValue* map) {
    return (map && map->type == SUMMA_CBOR_MAP) ? map->as.map.len : 0u;
}

static size_t summa_cbor__map_find_idx(const SummaCborValue* map, const SummaCborValue* key) {
    if (!map || map->type != SUMMA_CBOR_MAP || !key) {
        return SIZE_MAX;
    }
    for (size_t i = 0u; i < map->as.map.len; ++i) {
        if (summa_cbor_equals(&map->as.map.entries[i].key, key)) {
            return i;
        }
    }
    return SIZE_MAX;
}

const SummaCborValue* summa_cbor_map_get(const SummaCborValue* map, const SummaCborValue* key) {
    size_t idx = summa_cbor__map_find_idx(map, key);
    return idx == SIZE_MAX ? nullptr : &map->as.map.entries[idx].value;
}

const SummaCborValue* summa_cbor_map_get_text(const SummaCborValue* map, const char* key) {
    if (!map || map->type != SUMMA_CBOR_MAP || !key) {
        return nullptr;
    }
    size_t klen = strlen(key);
    for (size_t i = 0u; i < map->as.map.len; ++i) {
        const SummaCborValue* k = &map->as.map.entries[i].key;
        if (k->type == SUMMA_CBOR_TEXT && k->as.text.len == klen &&
            (klen == 0u || memcmp(k->as.text.data, key, klen) == 0)) {
            return &map->as.map.entries[i].value;
        }
    }
    return nullptr;
}

const SummaCborValue* summa_cbor_map_get_int(const SummaCborValue* map, int64_t key) {
    SummaCborValue kv = summa_cbor_int(key);
    return summa_cbor_map_get(map, &kv);
}

bool summa_cbor_map_set(SummaCborValue* map, SummaCborValue key, SummaCborValue value) {
    if (!map || map->type != SUMMA_CBOR_MAP) {
        return false;
    }
    size_t idx = summa_cbor__map_find_idx(map, &key);
    if (idx != SIZE_MAX) {
        summa_cbor_free(&key);
        summa_cbor_free(&map->as.map.entries[idx].value);
        map->as.map.entries[idx].value = value;
        return true;
    }
    if (map->as.map.len == map->as.map.cap) {
        size_t new_cap = map->as.map.cap == 0u ? 8u : map->as.map.cap * 2u;
        if (new_cap < map->as.map.len + 1u || new_cap > SIZE_MAX / sizeof(SummaCborMapEntry)) {
            return false;
        }
        SummaCborMapEntry* next =
            (SummaCborMapEntry*)realloc(map->as.map.entries, new_cap * sizeof(SummaCborMapEntry));
        if (!next) {
            return false;
        }
        map->as.map.entries = next;
        map->as.map.cap     = new_cap;
    }
    map->as.map.entries[map->as.map.len++] = (SummaCborMapEntry){.key = key, .value = value};
    return true;
}

bool summa_cbor_map_set_text(SummaCborValue* map, const char* key, SummaCborValue value) {
    if (!key) {
        summa_cbor_free(&value);
        return false;
    }
    SummaCborValue kv = summa_cbor_text(key);
    if (!kv.as.text.data) {
        summa_cbor_free(&value);
        return false;
    }
    return summa_cbor_map_set(map, kv, value);
}

bool summa_cbor_map_set_int(SummaCborValue* map, int64_t key, SummaCborValue value) {
    return summa_cbor_map_set(map, summa_cbor_int(key), value);
}

bool summa_cbor_map_remove(SummaCborValue* map, const SummaCborValue* key) {
    size_t idx = summa_cbor__map_find_idx(map, key);
    if (idx == SIZE_MAX) {
        return false;
    }
    summa_cbor_free(&map->as.map.entries[idx].key);
    summa_cbor_free(&map->as.map.entries[idx].value);
    for (size_t i = idx + 1u; i < map->as.map.len; ++i) {
        map->as.map.entries[i - 1u] = map->as.map.entries[i];
    }
    map->as.map.len--;
    return true;
}

/* ── Encoder (RFC 8949 + §4.2 Core Deterministic Encoding) ────────────────── */

static bool summa_cbor__write_head(SummaCborBuf* b, uint8_t major, uint64_t arg) {
    uint8_t m = (uint8_t)(major << 5u);
    if (arg < 24u) {
        return summa_cbor__buf_push(b, (uint8_t)(m | (uint8_t)arg));
    }
    if (arg <= 0xFFu) {
        uint8_t raw[2] = {(uint8_t)(m | 24u), (uint8_t)arg};
        return summa_cbor__buf_append(b, raw, 2u);
    }
    if (arg <= 0xFFFFu) {
        uint8_t raw[3] = {(uint8_t)(m | 25u), (uint8_t)(arg >> 8u), (uint8_t)(arg & 0xFFu)};
        return summa_cbor__buf_append(b, raw, 3u);
    }
    if (arg <= 0xFFFFFFFFu) {
        uint8_t raw[5] = {
            (uint8_t)(m | 26u),
            (uint8_t)(arg >> 24u),
            (uint8_t)((arg >> 16u) & 0xFFu),
            (uint8_t)((arg >> 8u) & 0xFFu),
            (uint8_t)(arg & 0xFFu),
        };
        return summa_cbor__buf_append(b, raw, 5u);
    }
    uint8_t raw[9] = {
        (uint8_t)(m | 27u),
        (uint8_t)(arg >> 56u),
        (uint8_t)((arg >> 48u) & 0xFFu),
        (uint8_t)((arg >> 40u) & 0xFFu),
        (uint8_t)((arg >> 32u) & 0xFFu),
        (uint8_t)((arg >> 24u) & 0xFFu),
        (uint8_t)((arg >> 16u) & 0xFFu),
        (uint8_t)((arg >> 8u) & 0xFFu),
        (uint8_t)(arg & 0xFFu),
    };
    return summa_cbor__buf_append(b, raw, 9u);
}

typedef struct {
    uint8_t* key_bytes;
    size_t   key_len;
    size_t   index;
} SummaCborSortKey;

static int summa_cbor__cmp_sort_keys(const void* pa, const void* pb) {
    const SummaCborSortKey* a = (const SummaCborSortKey*)pa;
    const SummaCborSortKey* b = (const SummaCborSortKey*)pb;
    size_t                  m = a->key_len < b->key_len ? a->key_len : b->key_len;
    if (m > 0u) {
        int c = memcmp(a->key_bytes, b->key_bytes, m);
        if (c != 0) {
            return c;
        }
    }
    if (a->key_len < b->key_len) {
        return -1;
    }
    if (a->key_len > b->key_len) {
        return 1;
    }
    return 0;
}

static SummaCborStatus
summa_cbor__encode_item(const SummaCborValue* val, SummaCborBuf* b, const SummaCborEncodeOptions* opts, size_t depth) {
    if (!val) {
        return SUMMA_CBOR_ERR_INVALID_ARG;
    }
    if (depth > SUMMA_CBOR__SAFETY_DEPTH) {
        return SUMMA_CBOR_ERR_DEPTH_EXCEEDED;
    }
    switch (val->type) {
    case SUMMA_CBOR_UINT:
        return summa_cbor__write_head(b, 0u, val->as.uint_val) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    case SUMMA_CBOR_NINT:
        return summa_cbor__write_head(b, 1u, val->as.nint_arg) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    case SUMMA_CBOR_BYTES:
        if (!summa_cbor__write_head(b, 2u, val->as.bytes.len) ||
            !summa_cbor__buf_append(b, val->as.bytes.data, val->as.bytes.len)) {
            return SUMMA_CBOR_ERR_OOM;
        }
        return SUMMA_CBOR_OK;
    case SUMMA_CBOR_TEXT:
        if (!summa_cbor__write_head(b, 3u, val->as.text.len) ||
            !summa_cbor__buf_append(b, val->as.text.data, val->as.text.len)) {
            return SUMMA_CBOR_ERR_OOM;
        }
        return SUMMA_CBOR_OK;
    case SUMMA_CBOR_ARRAY:
        if (!summa_cbor__write_head(b, 4u, val->as.array.len)) {
            return SUMMA_CBOR_ERR_OOM;
        }
        for (size_t i = 0u; i < val->as.array.len; ++i) {
            SummaCborStatus st = summa_cbor__encode_item(&val->as.array.items[i], b, opts, depth + 1u);
            if (st != SUMMA_CBOR_OK) {
                return st;
            }
        }
        return SUMMA_CBOR_OK;
    case SUMMA_CBOR_MAP: {
        size_t n = val->as.map.len;
        if (!summa_cbor__write_head(b, 5u, n)) {
            return SUMMA_CBOR_ERR_OOM;
        }
        if (n == 0u) {
            return SUMMA_CBOR_OK;
        }
        if (!opts->deterministic) {
            for (size_t i = 0u; i < n; ++i) {
                SummaCborStatus st = summa_cbor__encode_item(&val->as.map.entries[i].key, b, opts, depth + 1u);
                if (st != SUMMA_CBOR_OK) {
                    return st;
                }
                st = summa_cbor__encode_item(&val->as.map.entries[i].value, b, opts, depth + 1u);
                if (st != SUMMA_CBOR_OK) {
                    return st;
                }
            }
            return SUMMA_CBOR_OK;
        }

        SummaCborSortKey* sk = (SummaCborSortKey*)calloc(n, sizeof(*sk));
        if (!sk) {
            return SUMMA_CBOR_ERR_OOM;
        }
        SummaCborStatus st = SUMMA_CBOR_OK;
        for (size_t i = 0u; i < n; ++i) {
            SummaCborBuf kb = {0};
            st              = summa_cbor__encode_item(&val->as.map.entries[i].key, &kb, opts, depth + 1u);
            if (st != SUMMA_CBOR_OK) {
                free(kb.data);
                goto map_cleanup;
            }
            sk[i].key_bytes = kb.data;
            sk[i].key_len   = kb.len;
            sk[i].index     = i;
        }
        qsort(sk, n, sizeof(*sk), summa_cbor__cmp_sort_keys);
        for (size_t i = 1u; i < n; ++i) {
            if (summa_cbor__cmp_sort_keys(&sk[i - 1u], &sk[i]) == 0) {
                st = SUMMA_CBOR_ERR_DUPLICATE_KEY;
                goto map_cleanup;
            }
        }
        for (size_t i = 0u; i < n; ++i) {
            if (!summa_cbor__buf_append(b, sk[i].key_bytes, sk[i].key_len)) {
                st = SUMMA_CBOR_ERR_OOM;
                goto map_cleanup;
            }
            st = summa_cbor__encode_item(&val->as.map.entries[sk[i].index].value, b, opts, depth + 1u);
            if (st != SUMMA_CBOR_OK) {
                goto map_cleanup;
            }
        }
    map_cleanup:
        for (size_t i = 0u; i < n; ++i) {
            free(sk[i].key_bytes);
        }
        free(sk);
        return st;
    }
    case SUMMA_CBOR_TAG:
        if (!val->as.tag) {
            return SUMMA_CBOR_ERR_INVALID_ARG;
        }
        if (!summa_cbor__write_head(b, 6u, val->as.tag->number)) {
            return SUMMA_CBOR_ERR_OOM;
        }
        return summa_cbor__encode_item(&val->as.tag->value, b, opts, depth + 1u);
    case SUMMA_CBOR_BOOL:
        return summa_cbor__buf_push(b, val->as.boolean ? 0xF5u : 0xF4u) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    case SUMMA_CBOR_NULL:
        return summa_cbor__buf_push(b, 0xF6u) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    case SUMMA_CBOR_UNDEFINED:
        return summa_cbor__buf_push(b, 0xF7u) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    case SUMMA_CBOR_SIMPLE:
        if (val->as.simple >= 24u && val->as.simple < 32u) {
            return SUMMA_CBOR_ERR_INVALID_ARG;
        }
        return summa_cbor__write_head(b, 7u, val->as.simple) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    case SUMMA_CBOR_FLOAT: {
        double d = val->as.floating;
        if (opts->deterministic || opts->preferred_float) {
            uint16_t h = 0u;
            if (summa_cbor_double_to_f16_exact(d, &h)) {
                uint8_t raw[3] = {0xF9u, (uint8_t)(h >> 8u), (uint8_t)(h & 0xFFu)};
                return summa_cbor__buf_append(b, raw, 3u) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
            }
            uint32_t f32 = 0u;
            if (summa_cbor_double_to_f32_exact(d, &f32)) {
                uint8_t raw[5] = {
                    0xFAu,
                    (uint8_t)(f32 >> 24u),
                    (uint8_t)((f32 >> 16u) & 0xFFu),
                    (uint8_t)((f32 >> 8u) & 0xFFu),
                    (uint8_t)(f32 & 0xFFu),
                };
                return summa_cbor__buf_append(b, raw, 5u) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
            }
        }
        uint64_t f64 = 0u;
        memcpy(&f64, &d, 8u);
        uint8_t raw[9] = {
            0xFBu,
            (uint8_t)(f64 >> 56u),
            (uint8_t)((f64 >> 48u) & 0xFFu),
            (uint8_t)((f64 >> 40u) & 0xFFu),
            (uint8_t)((f64 >> 32u) & 0xFFu),
            (uint8_t)((f64 >> 24u) & 0xFFu),
            (uint8_t)((f64 >> 16u) & 0xFFu),
            (uint8_t)((f64 >> 8u) & 0xFFu),
            (uint8_t)(f64 & 0xFFu),
        };
        return summa_cbor__buf_append(b, raw, 9u) ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    }
    }
    return SUMMA_CBOR_ERR_INVALID_ARG;
}

SummaCborEncodeResult summa_cbor_encode_opts(const SummaCborValue* val, const SummaCborEncodeOptions* opts) {
    SummaCborEncodeResult  res = {.status = SUMMA_CBOR_ERR_INVALID_ARG};
    SummaCborEncodeOptions eff = opts ? *opts : summa_cbor_default_encode_options();
    SummaCborBuf           buf = {0};
    if (!val) {
        return res;
    }
    res.status = summa_cbor__encode_item(val, &buf, &eff, 0u);
    if (res.status != SUMMA_CBOR_OK) {
        free(buf.data);
        return res;
    }
    res.data = buf.data;
    res.len  = buf.len;
    return res;
}

SummaCborEncodeResult summa_cbor_encode(const SummaCborValue* val) {
    return summa_cbor_encode_opts(val, nullptr);
}

void summa_cbor_free_encode(SummaCborEncodeResult* res) {
    if (!res) {
        return;
    }
    free(res->data);
    *res = (SummaCborEncodeResult){0};
}

/* ── Decoder (RFC 8949) ───────────────────────────────────────────────────── */

typedef struct {
    const uint8_t*         data;
    size_t                 len;
    size_t                 pos;
    size_t                 err_off;
    SummaCborDecodeOptions opts;
} SummaCborDec;

static SummaCborStatus summa_cbor__read_arg(SummaCborDec* d, uint8_t ai, uint64_t* out_arg, size_t item_start) {
    if (ai < 24u) {
        *out_arg = ai;
        return SUMMA_CBOR_OK;
    }
    if (ai == 24u) {
        if (d->pos + 1u > d->len) {
            d->err_off = d->pos;
            return SUMMA_CBOR_ERR_TRUNCATED;
        }
        uint64_t v = d->data[d->pos++];
        if (d->opts.require_deterministic && v < 24u) {
            d->err_off = item_start;
            return SUMMA_CBOR_ERR_NON_CANONICAL;
        }
        *out_arg = v;
        return SUMMA_CBOR_OK;
    }
    if (ai == 25u) {
        if (d->pos + 2u > d->len) {
            d->err_off = d->pos;
            return SUMMA_CBOR_ERR_TRUNCATED;
        }
        uint64_t v = ((uint64_t)d->data[d->pos] << 8u) | (uint64_t)d->data[d->pos + 1u];
        d->pos += 2u;
        if (d->opts.require_deterministic && v <= 0xFFu) {
            d->err_off = item_start;
            return SUMMA_CBOR_ERR_NON_CANONICAL;
        }
        *out_arg = v;
        return SUMMA_CBOR_OK;
    }
    if (ai == 26u) {
        if (d->pos + 4u > d->len) {
            d->err_off = d->pos;
            return SUMMA_CBOR_ERR_TRUNCATED;
        }
        uint64_t v = ((uint64_t)d->data[d->pos] << 24u) | ((uint64_t)d->data[d->pos + 1u] << 16u) |
                     ((uint64_t)d->data[d->pos + 2u] << 8u) | (uint64_t)d->data[d->pos + 3u];
        d->pos += 4u;
        if (d->opts.require_deterministic && v <= 0xFFFFu) {
            d->err_off = item_start;
            return SUMMA_CBOR_ERR_NON_CANONICAL;
        }
        *out_arg = v;
        return SUMMA_CBOR_OK;
    }
    if (ai == 27u) {
        if (d->pos + 8u > d->len) {
            d->err_off = d->pos;
            return SUMMA_CBOR_ERR_TRUNCATED;
        }
        uint64_t v = 0u;
        for (int i = 0; i < 8; ++i) {
            v = (v << 8u) | (uint64_t)d->data[d->pos++];
        }
        if (d->opts.require_deterministic && v <= 0xFFFFFFFFu) {
            d->err_off = item_start;
            return SUMMA_CBOR_ERR_NON_CANONICAL;
        }
        *out_arg = v;
        return SUMMA_CBOR_OK;
    }
    d->err_off = item_start;
    return SUMMA_CBOR_ERR_SYNTAX;
}

static int summa_cbor__cmp_raw(const uint8_t* a, size_t alen, const uint8_t* b, size_t blen) {
    size_t m = alen < blen ? alen : blen;
    if (m > 0u) {
        int c = memcmp(a, b, m);
        if (c != 0) {
            return c;
        }
    }
    if (alen < blen) {
        return -1;
    }
    if (alen > blen) {
        return 1;
    }
    return 0;
}

static SummaCborStatus summa_cbor__decode_item(SummaCborDec* d, size_t depth, SummaCborValue* out) {
    if (depth > d->opts.max_depth) {
        d->err_off = d->pos;
        return SUMMA_CBOR_ERR_DEPTH_EXCEEDED;
    }
    if (d->pos >= d->len) {
        d->err_off = d->pos;
        return SUMMA_CBOR_ERR_TRUNCATED;
    }
    size_t  start = d->pos;
    uint8_t ib    = d->data[d->pos++];
    uint8_t major = (uint8_t)(ib >> 5u);
    uint8_t ai    = (uint8_t)(ib & 0x1Fu);

    if (ai >= 28u && ai <= 30u) {
        d->err_off = start;
        return SUMMA_CBOR_ERR_SYNTAX;
    }

    switch (major) {
    case 0u: {
        uint64_t        arg = 0u;
        SummaCborStatus st  = summa_cbor__read_arg(d, ai, &arg, start);
        if (st != SUMMA_CBOR_OK) {
            return st;
        }
        *out = summa_cbor_uint(arg);
        return SUMMA_CBOR_OK;
    }
    case 1u: {
        uint64_t        arg = 0u;
        SummaCborStatus st  = summa_cbor__read_arg(d, ai, &arg, start);
        if (st != SUMMA_CBOR_OK) {
            return st;
        }
        *out = summa_cbor_nint(arg);
        return SUMMA_CBOR_OK;
    }
    case 2u:
    case 3u: {
        bool is_text = (major == 3u);
        if (ai == 31u) {
            if (!d->opts.allow_indefinite || d->opts.require_deterministic) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_INDEFINITE_FORBIDDEN;
            }
            SummaCborBuf acc = {0};
            for (;;) {
                if (d->pos >= d->len) {
                    free(acc.data);
                    d->err_off = d->pos;
                    return SUMMA_CBOR_ERR_TRUNCATED;
                }
                if (d->data[d->pos] == 0xFFu) {
                    ++d->pos;
                    break;
                }
                size_t  cstart = d->pos;
                uint8_t cib    = d->data[d->pos++];
                uint8_t cmaj   = (uint8_t)(cib >> 5u);
                uint8_t cai    = (uint8_t)(cib & 0x1Fu);
                if (cmaj != major || cai == 31u || cai >= 28u) {
                    free(acc.data);
                    d->err_off = cstart;
                    return SUMMA_CBOR_ERR_SYNTAX;
                }
                uint64_t        clen = 0u;
                SummaCborStatus st   = summa_cbor__read_arg(d, cai, &clen, cstart);
                if (st != SUMMA_CBOR_OK) {
                    free(acc.data);
                    return st;
                }
                if (clen > d->len - d->pos) {
                    free(acc.data);
                    d->err_off = cstart;
                    return SUMMA_CBOR_ERR_TRUNCATED;
                }
                if (is_text && d->opts.strict_utf8 && !summa_cbor__valid_utf8(d->data + d->pos, (size_t)clen)) {
                    free(acc.data);
                    d->err_off = d->pos;
                    return SUMMA_CBOR_ERR_INVALID_UTF8;
                }
                if (!summa_cbor__buf_append(&acc, d->data + d->pos, (size_t)clen)) {
                    free(acc.data);
                    return SUMMA_CBOR_ERR_OOM;
                }
                d->pos += (size_t)clen;
            }
            if (is_text) {
                *out = summa_cbor_text_n((const char*)(acc.data ? acc.data : (const uint8_t*)""), acc.len);
            } else {
                *out = summa_cbor_bytes(acc.data, acc.len);
            }
            free(acc.data);
            return (is_text ? out->as.text.data != nullptr : out->as.bytes.data != nullptr) ? SUMMA_CBOR_OK
                                                                                            : SUMMA_CBOR_ERR_OOM;
        }

        uint64_t        slen = 0u;
        SummaCborStatus st   = summa_cbor__read_arg(d, ai, &slen, start);
        if (st != SUMMA_CBOR_OK) {
            return st;
        }
        if (slen > d->len - d->pos) {
            d->err_off = start;
            return SUMMA_CBOR_ERR_TRUNCATED;
        }
        if (is_text && d->opts.strict_utf8 && !summa_cbor__valid_utf8(d->data + d->pos, (size_t)slen)) {
            d->err_off = d->pos;
            return SUMMA_CBOR_ERR_INVALID_UTF8;
        }
        if (is_text) {
            *out = summa_cbor_text_n((const char*)(d->data + d->pos), (size_t)slen);
        } else {
            *out = summa_cbor_bytes(d->data + d->pos, (size_t)slen);
        }
        d->pos += (size_t)slen;
        return (is_text ? out->as.text.data != nullptr : out->as.bytes.data != nullptr) ? SUMMA_CBOR_OK
                                                                                        : SUMMA_CBOR_ERR_OOM;
    }
    case 4u: {
        SummaCborValue arr = summa_cbor_array();
        if (ai == 31u) {
            if (!d->opts.allow_indefinite || d->opts.require_deterministic) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_INDEFINITE_FORBIDDEN;
            }
            for (;;) {
                if (d->pos >= d->len) {
                    summa_cbor_free(&arr);
                    d->err_off = d->pos;
                    return SUMMA_CBOR_ERR_TRUNCATED;
                }
                if (d->data[d->pos] == 0xFFu) {
                    ++d->pos;
                    break;
                }
                SummaCborValue  elem = {0};
                SummaCborStatus st   = summa_cbor__decode_item(d, depth + 1u, &elem);
                if (st != SUMMA_CBOR_OK) {
                    summa_cbor_free(&arr);
                    return st;
                }
                if (!summa_cbor_array_push(&arr, elem)) {
                    summa_cbor_free(&elem);
                    summa_cbor_free(&arr);
                    return SUMMA_CBOR_ERR_OOM;
                }
            }
            *out = arr;
            return SUMMA_CBOR_OK;
        }

        uint64_t        count = 0u;
        SummaCborStatus st    = summa_cbor__read_arg(d, ai, &count, start);
        if (st != SUMMA_CBOR_OK) {
            return st;
        }
        if (count > d->len - d->pos) {
            d->err_off = start;
            return SUMMA_CBOR_ERR_TRUNCATED;
        }
        for (uint64_t i = 0u; i < count; ++i) {
            SummaCborValue elem = {0};
            st                  = summa_cbor__decode_item(d, depth + 1u, &elem);
            if (st != SUMMA_CBOR_OK) {
                summa_cbor_free(&arr);
                return st;
            }
            if (!summa_cbor_array_push(&arr, elem)) {
                summa_cbor_free(&elem);
                summa_cbor_free(&arr);
                return SUMMA_CBOR_ERR_OOM;
            }
        }
        *out = arr;
        return SUMMA_CBOR_OK;
    }
    case 5u: {
        SummaCborValue map   = summa_cbor_map();
        bool           indef = (ai == 31u);
        uint64_t       count = 0u;
        if (indef) {
            if (!d->opts.allow_indefinite || d->opts.require_deterministic) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_INDEFINITE_FORBIDDEN;
            }
        } else {
            SummaCborStatus st = summa_cbor__read_arg(d, ai, &count, start);
            if (st != SUMMA_CBOR_OK) {
                return st;
            }
            if (count > (d->len - d->pos) / 2u) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_TRUNCATED;
            }
        }

        const uint8_t* prev_raw     = nullptr;
        size_t         prev_raw_len = 0u;
        for (uint64_t i = 0u; indef || i < count; ++i) {
            if (indef) {
                if (d->pos >= d->len) {
                    summa_cbor_free(&map);
                    d->err_off = d->pos;
                    return SUMMA_CBOR_ERR_TRUNCATED;
                }
                if (d->data[d->pos] == 0xFFu) {
                    ++d->pos;
                    break;
                }
            }
            size_t          kstart = d->pos;
            SummaCborValue  key    = {0};
            SummaCborStatus st     = summa_cbor__decode_item(d, depth + 1u, &key);
            if (st != SUMMA_CBOR_OK) {
                summa_cbor_free(&map);
                return st;
            }
            size_t klen = d->pos - kstart;
            if (d->opts.require_deterministic) {
                if (prev_raw) {
                    int cmp = summa_cbor__cmp_raw(prev_raw, prev_raw_len, d->data + kstart, klen);
                    if (cmp == 0) {
                        summa_cbor_free(&key);
                        summa_cbor_free(&map);
                        d->err_off = kstart;
                        return SUMMA_CBOR_ERR_DUPLICATE_KEY;
                    }
                    if (cmp > 0) {
                        summa_cbor_free(&key);
                        summa_cbor_free(&map);
                        d->err_off = kstart;
                        return SUMMA_CBOR_ERR_NON_CANONICAL;
                    }
                }
                prev_raw     = d->data + kstart;
                prev_raw_len = klen;
            } else if (d->opts.reject_duplicate_keys && summa_cbor__map_find_idx(&map, &key) != SIZE_MAX) {
                summa_cbor_free(&key);
                summa_cbor_free(&map);
                d->err_off = kstart;
                return SUMMA_CBOR_ERR_DUPLICATE_KEY;
            }

            SummaCborValue val = {0};
            st                 = summa_cbor__decode_item(d, depth + 1u, &val);
            if (st != SUMMA_CBOR_OK) {
                summa_cbor_free(&key);
                summa_cbor_free(&map);
                return st;
            }
            if (!summa_cbor_map_set(&map, key, val)) {
                summa_cbor_free(&key);
                summa_cbor_free(&val);
                summa_cbor_free(&map);
                return SUMMA_CBOR_ERR_OOM;
            }
        }
        *out = map;
        return SUMMA_CBOR_OK;
    }
    case 6u: {
        if (ai == 31u) {
            d->err_off = start;
            return SUMMA_CBOR_ERR_SYNTAX;
        }
        uint64_t        tnum = 0u;
        SummaCborStatus st   = summa_cbor__read_arg(d, ai, &tnum, start);
        if (st != SUMMA_CBOR_OK) {
            return st;
        }
        SummaCborValue inner = {0};
        st                   = summa_cbor__decode_item(d, depth + 1u, &inner);
        if (st != SUMMA_CBOR_OK) {
            return st;
        }
        bool ok = false;
        *out    = summa_cbor_tag(tnum, inner, &ok);
        return ok ? SUMMA_CBOR_OK : SUMMA_CBOR_ERR_OOM;
    }
    case 7u: {
        if (ai < 20u) {
            *out = summa_cbor_simple(ai);
            return SUMMA_CBOR_OK;
        }
        if (ai == 20u) {
            *out = summa_cbor_bool(false);
            return SUMMA_CBOR_OK;
        }
        if (ai == 21u) {
            *out = summa_cbor_bool(true);
            return SUMMA_CBOR_OK;
        }
        if (ai == 22u) {
            *out = summa_cbor_null();
            return SUMMA_CBOR_OK;
        }
        if (ai == 23u) {
            *out = summa_cbor_undefined();
            return SUMMA_CBOR_OK;
        }
        if (ai == 24u) {
            if (d->pos + 1u > d->len) {
                d->err_off = d->pos;
                return SUMMA_CBOR_ERR_TRUNCATED;
            }
            uint8_t s = d->data[d->pos++];
            if (s < 32u) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_SYNTAX; /* RFC 8949 §3.3 forbids 1-byte simple < 32 */
            }
            *out = summa_cbor_simple(s);
            return SUMMA_CBOR_OK;
        }
        if (ai == 25u) {
            if (d->pos + 2u > d->len) {
                d->err_off = d->pos;
                return SUMMA_CBOR_ERR_TRUNCATED;
            }
            uint16_t h = (uint16_t)(((uint16_t)d->data[d->pos] << 8u) | (uint16_t)d->data[d->pos + 1u]);
            d->pos += 2u;
            double dv = summa_cbor_f16_to_double(h);
            if (d->opts.require_deterministic && isnan(dv) && h != 0x7E00u) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_NON_CANONICAL;
            }
            *out = summa_cbor_float(dv);
            return SUMMA_CBOR_OK;
        }
        if (ai == 26u) {
            if (d->pos + 4u > d->len) {
                d->err_off = d->pos;
                return SUMMA_CBOR_ERR_TRUNCATED;
            }
            uint32_t fb = ((uint32_t)d->data[d->pos] << 24u) | ((uint32_t)d->data[d->pos + 1u] << 16u) |
                          ((uint32_t)d->data[d->pos + 2u] << 8u) | (uint32_t)d->data[d->pos + 3u];
            d->pos += 4u;
            float f = 0.0f;
            memcpy(&f, &fb, 4u);
            double   dv = (double)f;
            uint16_t h  = 0u;
            if (d->opts.require_deterministic && summa_cbor_double_to_f16_exact(dv, &h)) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_NON_CANONICAL;
            }
            *out = summa_cbor_float(dv);
            return SUMMA_CBOR_OK;
        }
        if (ai == 27u) {
            if (d->pos + 8u > d->len) {
                d->err_off = d->pos;
                return SUMMA_CBOR_ERR_TRUNCATED;
            }
            uint64_t db = 0u;
            for (int i = 0; i < 8; ++i) {
                db = (db << 8u) | (uint64_t)d->data[d->pos++];
            }
            double   dv  = 0.0;
            uint16_t h   = 0u;
            uint32_t f32 = 0u;
            memcpy(&dv, &db, 8u);
            if (d->opts.require_deterministic &&
                (isnan(dv) || summa_cbor_double_to_f16_exact(dv, &h) || summa_cbor_double_to_f32_exact(dv, &f32))) {
                d->err_off = start;
                return SUMMA_CBOR_ERR_NON_CANONICAL;
            }
            *out = summa_cbor_float(dv);
            return SUMMA_CBOR_OK;
        }
        d->err_off = start;
        return SUMMA_CBOR_ERR_SYNTAX;
    }
    }
    d->err_off = start;
    return SUMMA_CBOR_ERR_SYNTAX;
}

SummaCborDecodeResult summa_cbor_decode_opts(const uint8_t* data, size_t len, const SummaCborDecodeOptions* opts) {
    SummaCborDecodeResult res = {.status = SUMMA_CBOR_ERR_INVALID_ARG};
    if (!data && len > 0u) {
        return res;
    }
    SummaCborDecodeOptions eff = opts ? *opts : summa_cbor_default_decode_options();
    if (eff.max_depth == 0u) {
        eff.max_depth = SUMMA_CBOR_DEFAULT_MAX_DEPTH;
    }
    if (eff.max_depth > SUMMA_CBOR__SAFETY_DEPTH) {
        eff.max_depth = SUMMA_CBOR__SAFETY_DEPTH;
    }

    SummaCborDec dec = {.data = data ? data : (const uint8_t*)"", .len = len, .pos = 0u, .opts = eff};
    res.status       = summa_cbor__decode_item(&dec, 0u, &res.value);
    if (res.status != SUMMA_CBOR_OK) {
        res.error_offset = dec.err_off;
        return res;
    }
    if (!eff.allow_trailing_bytes && dec.pos != len) {
        summa_cbor_free(&res.value);
        res.status       = SUMMA_CBOR_ERR_TRAILING_BYTES;
        res.error_offset = dec.pos;
        return res;
    }
    res.consumed = dec.pos;
    return res;
}

SummaCborDecodeResult summa_cbor_decode(const uint8_t* data, size_t len) {
    return summa_cbor_decode_opts(data, len, nullptr);
}

/* ── RFC 8949 §8 Diagnostic Notation Formatter ────────────────────────────── */

static bool summa_cbor__diag_item(const SummaCborValue* val, SummaCborBuf* b, size_t depth) {
    if (!val || depth > SUMMA_CBOR__SAFETY_DEPTH) {
        return false;
    }
    switch (val->type) {
    case SUMMA_CBOR_UINT: {
        char tmp[32];
        int  n = snprintf(tmp, sizeof(tmp), "%llu", (unsigned long long)val->as.uint_val);
        return n > 0 && (size_t)n < sizeof(tmp) && summa_cbor__buf_append(b, tmp, (size_t)n);
    }
    case SUMMA_CBOR_NINT: {
        if (val->as.nint_arg == UINT64_MAX) {
            return summa_cbor__buf_cstr(b, "-18446744073709551616");
        }
        if (val->as.nint_arg <= (uint64_t)INT64_MAX) {
            char tmp[32];
            int  n = snprintf(tmp, sizeof(tmp), "%lld", (long long)(-(int64_t)val->as.nint_arg - 1));
            return n > 0 && (size_t)n < sizeof(tmp) && summa_cbor__buf_append(b, tmp, (size_t)n);
        }
        /* -18446744073709551615 .. -9223372036854775809 */
        uint64_t mag = val->as.nint_arg + 1u;
        char     tmp[32];
        int      n = snprintf(tmp, sizeof(tmp), "-%llu", (unsigned long long)mag);
        return n > 0 && (size_t)n < sizeof(tmp) && summa_cbor__buf_append(b, tmp, (size_t)n);
    }
    case SUMMA_CBOR_BYTES: {
        static const char HEX[] = "0123456789abcdef";
        if (!summa_cbor__buf_cstr(b, "h'")) {
            return false;
        }
        for (size_t i = 0u; i < val->as.bytes.len; ++i) {
            uint8_t byte    = val->as.bytes.data[i];
            uint8_t pair[2] = {(uint8_t)HEX[byte >> 4u], (uint8_t)HEX[byte & 0xFu]};
            if (!summa_cbor__buf_append(b, pair, 2u)) {
                return false;
            }
        }
        return summa_cbor__buf_push(b, '\'');
    }
    case SUMMA_CBOR_TEXT: {
        if (!summa_cbor__buf_push(b, '"')) {
            return false;
        }
        for (size_t i = 0u; i < val->as.text.len; ++i) {
            unsigned char c = (unsigned char)val->as.text.data[i];
            if (c == '"') {
                if (!summa_cbor__buf_cstr(b, "\\\"")) {
                    return false;
                }
            } else if (c == '\\') {
                if (!summa_cbor__buf_cstr(b, "\\\\")) {
                    return false;
                }
            } else if (c == '\n') {
                if (!summa_cbor__buf_cstr(b, "\\n")) {
                    return false;
                }
            } else if (c == '\r') {
                if (!summa_cbor__buf_cstr(b, "\\r")) {
                    return false;
                }
            } else if (c == '\t') {
                if (!summa_cbor__buf_cstr(b, "\\t")) {
                    return false;
                }
            } else if (c < 0x20u || c == 0x7Fu) {
                char esc[8];
                int  n = snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                if (n <= 0 || !summa_cbor__buf_append(b, esc, (size_t)n)) {
                    return false;
                }
            } else {
                if (!summa_cbor__buf_push(b, c)) {
                    return false;
                }
            }
        }
        return summa_cbor__buf_push(b, '"');
    }
    case SUMMA_CBOR_ARRAY:
        if (!summa_cbor__buf_push(b, '[')) {
            return false;
        }
        for (size_t i = 0u; i < val->as.array.len; ++i) {
            if (i > 0u && !summa_cbor__buf_cstr(b, ", ")) {
                return false;
            }
            if (!summa_cbor__diag_item(&val->as.array.items[i], b, depth + 1u)) {
                return false;
            }
        }
        return summa_cbor__buf_push(b, ']');
    case SUMMA_CBOR_MAP:
        if (!summa_cbor__buf_push(b, '{')) {
            return false;
        }
        for (size_t i = 0u; i < val->as.map.len; ++i) {
            if (i > 0u && !summa_cbor__buf_cstr(b, ", ")) {
                return false;
            }
            if (!summa_cbor__diag_item(&val->as.map.entries[i].key, b, depth + 1u) || !summa_cbor__buf_cstr(b, ": ") ||
                !summa_cbor__diag_item(&val->as.map.entries[i].value, b, depth + 1u)) {
                return false;
            }
        }
        return summa_cbor__buf_push(b, '}');
    case SUMMA_CBOR_TAG: {
        if (!val->as.tag) {
            return false;
        }
        char tmp[32];
        int  n = snprintf(tmp, sizeof(tmp), "%llu(", (unsigned long long)val->as.tag->number);
        return n > 0 && summa_cbor__buf_append(b, tmp, (size_t)n) &&
               summa_cbor__diag_item(&val->as.tag->value, b, depth + 1u) && summa_cbor__buf_push(b, ')');
    }
    case SUMMA_CBOR_BOOL:
        return summa_cbor__buf_cstr(b, val->as.boolean ? "true" : "false");
    case SUMMA_CBOR_NULL:
        return summa_cbor__buf_cstr(b, "null");
    case SUMMA_CBOR_UNDEFINED:
        return summa_cbor__buf_cstr(b, "undefined");
    case SUMMA_CBOR_SIMPLE: {
        char tmp[24];
        int  n = snprintf(tmp, sizeof(tmp), "simple(%u)", (unsigned)val->as.simple);
        return n > 0 && summa_cbor__buf_append(b, tmp, (size_t)n);
    }
    case SUMMA_CBOR_FLOAT: {
        double d = val->as.floating;
        if (isnan(d)) {
            return summa_cbor__buf_cstr(b, "NaN");
        }
        if (isinf(d)) {
            return summa_cbor__buf_cstr(b, d < 0.0 ? "-Infinity" : "Infinity");
        }
        if (d == 0.0) {
            return summa_cbor__buf_cstr(b, signbit(d) ? "-0.0" : "0.0");
        }
        char tmp[64];
        int  n = snprintf(tmp, sizeof(tmp), "%.15g", d);
        if (n <= 0 || (size_t)n >= sizeof(tmp)) {
            return false;
        }
        double rt = strtod(tmp, nullptr);
        if (rt != d) {
            n = snprintf(tmp, sizeof(tmp), "%.16g", d);
            if (n <= 0 || (size_t)n >= sizeof(tmp)) {
                return false;
            }
            rt = strtod(tmp, nullptr);
            if (rt != d) {
                n = snprintf(tmp, sizeof(tmp), "%.17g", d);
                if (n <= 0 || (size_t)n >= sizeof(tmp)) {
                    return false;
                }
            }
        }
        if (!summa_cbor__buf_append(b, tmp, (size_t)n)) {
            return false;
        }
        if (!strchr(tmp, '.') && !strchr(tmp, 'e') && !strchr(tmp, 'E')) {
            return summa_cbor__buf_cstr(b, ".0");
        }
        return true;
    }
    }
    return false;
}

bool summa_cbor_to_diagnostic(const SummaCborValue* val, char** out_str, size_t* out_len) {
    if (!val || !out_str) {
        return false;
    }
    SummaCborBuf b = {0};
    if (!summa_cbor__diag_item(val, &b, 0u) || !summa_cbor__buf_push(&b, 0u)) {
        free(b.data);
        return false;
    }
    *out_str = (char*)b.data;
    if (out_len) {
        *out_len = b.len - 1u;
    }
    return true;
}

#endif /* SUMMA_CBOR_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CBOR_IMPLEMENTATION */
