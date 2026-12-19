#ifndef SUMMA_MSGPACK_H
#define SUMMA_MSGPACK_H

/*
 * summa/msgpack/msgpack.h — zero-dependency MessagePack binary codec.
 *
 * Includes:
 *   - Full MessagePack specification: nil, bool, pos/neg fixint, int/uint
 *     8/16/32/64 (canonical minimal encoding), float32/64, str, bin, array,
 *     map, fixext/ext
 *   - Standard Timestamp extension (ext type -1) in 32/64/96-bit formats
 *   - Streaming writer (SummaMsgpackWriter) and DOM builder/equality/lookup
 *   - Concatenated stream decoding (out_consumed), anti-OOM bounds checks,
 *     depth limit (128), and zero-allocation structural validator
 *
 * Zero external dependencies. No <math.h>. C23.
 * Define SUMMA_MSGPACK_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaMsgpackStatus {
    SUMMA_MSGPACK_OK = 0,
    SUMMA_MSGPACK_ERR_INVALID_ARG,
    SUMMA_MSGPACK_ERR_TRUNCATED,
    SUMMA_MSGPACK_ERR_INVALID_FORMAT,
    SUMMA_MSGPACK_ERR_TRAILING_DATA,
    SUMMA_MSGPACK_ERR_DEPTH_LIMIT,
    SUMMA_MSGPACK_ERR_OUT_OF_MEMORY,
} SummaMsgpackStatus;

typedef enum SummaMsgpackType {
    SUMMA_MSGPACK_NIL = 0,
    SUMMA_MSGPACK_BOOL,
    SUMMA_MSGPACK_INT,
    SUMMA_MSGPACK_UINT,
    SUMMA_MSGPACK_FLOAT32,
    SUMMA_MSGPACK_FLOAT64,
    SUMMA_MSGPACK_STR,
    SUMMA_MSGPACK_BIN,
    SUMMA_MSGPACK_ARRAY,
    SUMMA_MSGPACK_MAP,
    SUMMA_MSGPACK_EXT,
    SUMMA_MSGPACK_TIMESTAMP,
} SummaMsgpackType;

typedef struct SummaMsgpackBuffer {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaMsgpackBuffer;

typedef struct SummaMsgpackWriter {
    SummaMsgpackBuffer buf;
} SummaMsgpackWriter;

typedef struct SummaMsgpackValue SummaMsgpackValue;
typedef struct SummaMsgpackEntry SummaMsgpackEntry;

struct SummaMsgpackValue {
    SummaMsgpackType type;
    union {
        bool     boolean;
        int64_t  i64;
        uint64_t u64;
        float    f32;
        double   f64;
        struct {
            char*  data;
            size_t len;
        } str;
        struct {
            uint8_t* data;
            size_t   len;
        } bin;
        struct {
            SummaMsgpackValue* items;
            size_t             count;
            size_t             cap;
        } array;
        struct {
            SummaMsgpackEntry* entries;
            size_t             count;
            size_t             cap;
        } map;
        struct {
            int8_t   type;
            uint8_t* data;
            size_t   len;
        } ext;
        struct {
            int64_t  seconds;
            uint32_t nanoseconds;
        } timestamp;
    } as;
};

struct SummaMsgpackEntry {
    SummaMsgpackValue key;
    SummaMsgpackValue val;
};

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_msgpack_status_str(SummaMsgpackStatus status);
void        summa_msgpack_buffer_free(SummaMsgpackBuffer* buf);

/* Streaming writer */
void               summa_msgpack_writer_init(SummaMsgpackWriter* w);
void               summa_msgpack_writer_free(SummaMsgpackWriter* w);
SummaMsgpackStatus summa_msgpack_write_nil(SummaMsgpackWriter* w);
SummaMsgpackStatus summa_msgpack_write_bool(SummaMsgpackWriter* w, bool v);
SummaMsgpackStatus summa_msgpack_write_int(SummaMsgpackWriter* w, int64_t v);
SummaMsgpackStatus summa_msgpack_write_uint(SummaMsgpackWriter* w, uint64_t v);
SummaMsgpackStatus summa_msgpack_write_float32(SummaMsgpackWriter* w, float v);
SummaMsgpackStatus summa_msgpack_write_float64(SummaMsgpackWriter* w, double v);
SummaMsgpackStatus summa_msgpack_write_str(SummaMsgpackWriter* w, const char* s, size_t len);
SummaMsgpackStatus summa_msgpack_write_cstr(SummaMsgpackWriter* w, const char* s);
SummaMsgpackStatus summa_msgpack_write_bin(SummaMsgpackWriter* w, const uint8_t* data, size_t len);
SummaMsgpackStatus summa_msgpack_write_array_header(SummaMsgpackWriter* w, uint32_t count);
SummaMsgpackStatus summa_msgpack_write_map_header(SummaMsgpackWriter* w, uint32_t count);
SummaMsgpackStatus summa_msgpack_write_ext(SummaMsgpackWriter* w, int8_t type, const uint8_t* data, uint32_t len);
SummaMsgpackStatus summa_msgpack_write_timestamp(SummaMsgpackWriter* w, int64_t seconds, uint32_t nanoseconds);

/* DOM constructors & helpers */
SummaMsgpackValue        summa_msgpack_nil(void);
SummaMsgpackValue        summa_msgpack_bool(bool v);
SummaMsgpackValue        summa_msgpack_int(int64_t v);
SummaMsgpackValue        summa_msgpack_uint(uint64_t v);
SummaMsgpackValue        summa_msgpack_float32(float v);
SummaMsgpackValue        summa_msgpack_float64(double v);
SummaMsgpackStatus       summa_msgpack_str(const char* s, size_t len, SummaMsgpackValue* out);
SummaMsgpackStatus       summa_msgpack_cstr(const char* s, SummaMsgpackValue* out);
SummaMsgpackStatus       summa_msgpack_bin(const uint8_t* data, size_t len, SummaMsgpackValue* out);
SummaMsgpackStatus       summa_msgpack_ext(int8_t type, const uint8_t* data, size_t len, SummaMsgpackValue* out);
SummaMsgpackStatus       summa_msgpack_timestamp(int64_t seconds, uint32_t nanoseconds, SummaMsgpackValue* out);
SummaMsgpackValue        summa_msgpack_array(void);
SummaMsgpackStatus       summa_msgpack_array_push(SummaMsgpackValue* arr, SummaMsgpackValue item);
SummaMsgpackValue        summa_msgpack_map(void);
SummaMsgpackStatus       summa_msgpack_map_set(SummaMsgpackValue* map, SummaMsgpackValue key, SummaMsgpackValue val);
const SummaMsgpackValue* summa_msgpack_map_get_cstr(const SummaMsgpackValue* map, const char* key);
void                     summa_msgpack_value_free(SummaMsgpackValue* v);
bool                     summa_msgpack_value_equal(const SummaMsgpackValue* a, const SummaMsgpackValue* b);

/* DOM codec & zero-allocation validator */
SummaMsgpackStatus summa_msgpack_encode(const SummaMsgpackValue* v, SummaMsgpackBuffer* out);
SummaMsgpackStatus summa_msgpack_decode(const uint8_t* data, size_t len, SummaMsgpackValue* out, size_t* out_consumed);
bool               summa_msgpack_validate(const uint8_t* data, size_t len);

#endif /* SUMMA_MSGPACK_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MSGPACK_IMPLEMENTATION
#ifndef SUMMA_MSGPACK_IMPLEMENTATION_ONCE
#define SUMMA_MSGPACK_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

#define SUMMA_MSGPACK__MAX_DEPTH 128u
#define SUMMA_MSGPACK__MAX_NSEC 999999999u

/* ── Status & Buffer Helpers ──────────────────────────────────────────────── */

const char* summa_msgpack_status_str(SummaMsgpackStatus status) {
    switch (status) {
    case SUMMA_MSGPACK_OK:
        return "ok";
    case SUMMA_MSGPACK_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_MSGPACK_ERR_TRUNCATED:
        return "truncated input";
    case SUMMA_MSGPACK_ERR_INVALID_FORMAT:
        return "invalid messagepack format";
    case SUMMA_MSGPACK_ERR_TRAILING_DATA:
        return "trailing data after messagepack value";
    case SUMMA_MSGPACK_ERR_DEPTH_LIMIT:
        return "nesting depth limit exceeded";
    case SUMMA_MSGPACK_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

void summa_msgpack_buffer_free(SummaMsgpackBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    memset(buf, 0, sizeof(*buf));
}

static bool summa_msgpack__buf_reserve(SummaMsgpackBuffer* buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + extra + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t ncap = buf->cap == 0u ? 64u : buf->cap;
    while (ncap < needed) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = needed;
            break;
        }
        ncap *= 2u;
    }
    uint8_t* grown = (uint8_t*)realloc(buf->data, ncap);
    if (!grown) {
        return false;
    }
    buf->data = grown;
    buf->cap  = ncap;
    return true;
}

static SummaMsgpackStatus summa_msgpack__buf_push(SummaMsgpackBuffer* buf, uint8_t b) {
    if (!summa_msgpack__buf_reserve(buf, 1u)) {
        return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
    }
    buf->data[buf->len++] = b;
    buf->data[buf->len]   = 0u;
    return SUMMA_MSGPACK_OK;
}

static SummaMsgpackStatus summa_msgpack__buf_append(SummaMsgpackBuffer* buf, const uint8_t* src, size_t n) {
    if (!summa_msgpack__buf_reserve(buf, n)) {
        return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
    }
    if (n > 0u) {
        memcpy(buf->data + buf->len, src, n);
        buf->len += n;
    }
    buf->data[buf->len] = 0u;
    return SUMMA_MSGPACK_OK;
}

static SummaMsgpackStatus summa_msgpack__buf_be16(SummaMsgpackBuffer* buf, uint16_t v) {
    uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)(v & 0xffu)};
    return summa_msgpack__buf_append(buf, b, 2u);
}

static SummaMsgpackStatus summa_msgpack__buf_be32(SummaMsgpackBuffer* buf, uint32_t v) {
    uint8_t b[4] = {
        (uint8_t)(v >> 24),
        (uint8_t)((v >> 16) & 0xffu),
        (uint8_t)((v >> 8) & 0xffu),
        (uint8_t)(v & 0xffu),
    };
    return summa_msgpack__buf_append(buf, b, 4u);
}

static SummaMsgpackStatus summa_msgpack__buf_be64(SummaMsgpackBuffer* buf, uint64_t v) {
    uint8_t b[8] = {
        (uint8_t)(v >> 56),
        (uint8_t)((v >> 48) & 0xffu),
        (uint8_t)((v >> 40) & 0xffu),
        (uint8_t)((v >> 32) & 0xffu),
        (uint8_t)((v >> 24) & 0xffu),
        (uint8_t)((v >> 16) & 0xffu),
        (uint8_t)((v >> 8) & 0xffu),
        (uint8_t)(v & 0xffu),
    };
    return summa_msgpack__buf_append(buf, b, 8u);
}

static uint16_t summa_msgpack__rd_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t summa_msgpack__rd_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t summa_msgpack__rd_be64(const uint8_t* p) {
    return ((uint64_t)p[0] << 56) | ((uint64_t)p[1] << 48) | ((uint64_t)p[2] << 40) | ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) | ((uint64_t)p[5] << 16) | ((uint64_t)p[6] << 8) | (uint64_t)p[7];
}

/* ── Streaming Writer ─────────────────────────────────────────────────────── */

void summa_msgpack_writer_init(SummaMsgpackWriter* w) {
    if (!w) {
        return;
    }
    memset(w, 0, sizeof(*w));
}

void summa_msgpack_writer_free(SummaMsgpackWriter* w) {
    if (!w) {
        return;
    }
    summa_msgpack_buffer_free(&w->buf);
}

SummaMsgpackStatus summa_msgpack_write_nil(SummaMsgpackWriter* w) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    return summa_msgpack__buf_push(&w->buf, 0xc0u);
}

SummaMsgpackStatus summa_msgpack_write_bool(SummaMsgpackWriter* w, bool v) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    return summa_msgpack__buf_push(&w->buf, v ? 0xc3u : 0xc2u);
}

SummaMsgpackStatus summa_msgpack_write_uint(SummaMsgpackWriter* w, uint64_t v) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (v <= 0x7fu) {
        return summa_msgpack__buf_push(&w->buf, (uint8_t)v);
    }
    if (v <= 0xffu) {
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xccu);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_push(&w->buf, (uint8_t)v) : st;
    }
    if (v <= 0xffffu) {
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xcdu);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be16(&w->buf, (uint16_t)v) : st;
    }
    if (v <= 0xffffffffull) {
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xceu);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be32(&w->buf, (uint32_t)v) : st;
    }
    SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xcfu);
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be64(&w->buf, v) : st;
}

SummaMsgpackStatus summa_msgpack_write_int(SummaMsgpackWriter* w, int64_t v) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (v >= 0) {
        return summa_msgpack_write_uint(w, (uint64_t)v);
    }
    if (v >= -32) {
        return summa_msgpack__buf_push(&w->buf, (uint8_t)(int8_t)v);
    }
    if (v >= -128) {
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xd0u);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_push(&w->buf, (uint8_t)(int8_t)v) : st;
    }
    if (v >= -32768) {
        uint16_t           u  = (uint16_t)(int16_t)v;
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xd1u);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be16(&w->buf, u) : st;
    }
    if (v >= -2147483648LL) {
        uint32_t           u  = (uint32_t)(int32_t)v;
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xd2u);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be32(&w->buf, u) : st;
    }
    uint64_t           u  = (uint64_t)v;
    SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xd3u);
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be64(&w->buf, u) : st;
}

SummaMsgpackStatus summa_msgpack_write_float32(SummaMsgpackWriter* w, float v) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    uint32_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xcau);
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be32(&w->buf, bits) : st;
}

SummaMsgpackStatus summa_msgpack_write_float64(SummaMsgpackWriter* w, double v) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    uint64_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xcbu);
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be64(&w->buf, bits) : st;
}

SummaMsgpackStatus summa_msgpack_write_str(SummaMsgpackWriter* w, const char* s, size_t len) {
    if (!w || (len > 0u && !s) || len > UINT32_MAX) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    SummaMsgpackStatus st = SUMMA_MSGPACK_OK;
    if (len <= 31u) {
        st = summa_msgpack__buf_push(&w->buf, (uint8_t)(0xa0u | (uint8_t)len));
    } else if (len <= 0xffu) {
        st = summa_msgpack__buf_push(&w->buf, 0xd9u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_push(&w->buf, (uint8_t)len);
        }
    } else if (len <= 0xffffu) {
        st = summa_msgpack__buf_push(&w->buf, 0xdau);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_be16(&w->buf, (uint16_t)len);
        }
    } else {
        st = summa_msgpack__buf_push(&w->buf, 0xdbu);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_be32(&w->buf, (uint32_t)len);
        }
    }
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_append(&w->buf, (const uint8_t*)s, len) : st;
}

SummaMsgpackStatus summa_msgpack_write_cstr(SummaMsgpackWriter* w, const char* s) {
    if (!s) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    return summa_msgpack_write_str(w, s, strlen(s));
}

SummaMsgpackStatus summa_msgpack_write_bin(SummaMsgpackWriter* w, const uint8_t* data, size_t len) {
    if (!w || (len > 0u && !data) || len > UINT32_MAX) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    SummaMsgpackStatus st = SUMMA_MSGPACK_OK;
    if (len <= 0xffu) {
        st = summa_msgpack__buf_push(&w->buf, 0xc4u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_push(&w->buf, (uint8_t)len);
        }
    } else if (len <= 0xffffu) {
        st = summa_msgpack__buf_push(&w->buf, 0xc5u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_be16(&w->buf, (uint16_t)len);
        }
    } else {
        st = summa_msgpack__buf_push(&w->buf, 0xc6u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_be32(&w->buf, (uint32_t)len);
        }
    }
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_append(&w->buf, data, len) : st;
}

SummaMsgpackStatus summa_msgpack_write_array_header(SummaMsgpackWriter* w, uint32_t count) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (count <= 15u) {
        return summa_msgpack__buf_push(&w->buf, (uint8_t)(0x90u | (uint8_t)count));
    }
    if (count <= 0xffffu) {
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xdcu);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be16(&w->buf, (uint16_t)count) : st;
    }
    SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xddu);
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be32(&w->buf, count) : st;
}

SummaMsgpackStatus summa_msgpack_write_map_header(SummaMsgpackWriter* w, uint32_t count) {
    if (!w) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (count <= 15u) {
        return summa_msgpack__buf_push(&w->buf, (uint8_t)(0x80u | (uint8_t)count));
    }
    if (count <= 0xffffu) {
        SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xdeu);
        return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be16(&w->buf, (uint16_t)count) : st;
    }
    SummaMsgpackStatus st = summa_msgpack__buf_push(&w->buf, 0xdfu);
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_be32(&w->buf, count) : st;
}

SummaMsgpackStatus summa_msgpack_write_ext(SummaMsgpackWriter* w, int8_t type, const uint8_t* data, uint32_t len) {
    if (!w || (len > 0u && !data)) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    SummaMsgpackStatus st = SUMMA_MSGPACK_OK;
    if (len == 1u) {
        st = summa_msgpack__buf_push(&w->buf, 0xd4u);
    } else if (len == 2u) {
        st = summa_msgpack__buf_push(&w->buf, 0xd5u);
    } else if (len == 4u) {
        st = summa_msgpack__buf_push(&w->buf, 0xd6u);
    } else if (len == 8u) {
        st = summa_msgpack__buf_push(&w->buf, 0xd7u);
    } else if (len == 16u) {
        st = summa_msgpack__buf_push(&w->buf, 0xd8u);
    } else if (len <= 0xffu) {
        st = summa_msgpack__buf_push(&w->buf, 0xc7u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_push(&w->buf, (uint8_t)len);
        }
    } else if (len <= 0xffffu) {
        st = summa_msgpack__buf_push(&w->buf, 0xc8u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_be16(&w->buf, (uint16_t)len);
        }
    } else {
        st = summa_msgpack__buf_push(&w->buf, 0xc9u);
        if (st == SUMMA_MSGPACK_OK) {
            st = summa_msgpack__buf_be32(&w->buf, len);
        }
    }
    if (st == SUMMA_MSGPACK_OK) {
        st = summa_msgpack__buf_push(&w->buf, (uint8_t)type);
    }
    return st == SUMMA_MSGPACK_OK ? summa_msgpack__buf_append(&w->buf, data, len) : st;
}

SummaMsgpackStatus summa_msgpack_write_timestamp(SummaMsgpackWriter* w, int64_t seconds, uint32_t nanoseconds) {
    if (!w || nanoseconds > SUMMA_MSGPACK__MAX_NSEC) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (seconds >= 0 && (uint64_t)seconds <= 0xffffffffull && nanoseconds == 0u) {
        uint32_t s32  = (uint32_t)seconds;
        uint8_t  b[4] = {(uint8_t)(s32 >> 24),
                         (uint8_t)((s32 >> 16) & 0xffu),
                         (uint8_t)((s32 >> 8) & 0xffu),
                         (uint8_t)(s32 & 0xffu)};
        return summa_msgpack_write_ext(w, -1, b, 4u);
    }
    if (seconds >= 0 && (uint64_t)seconds < (1ull << 34)) {
        uint64_t p    = ((uint64_t)nanoseconds << 34) | (uint64_t)seconds;
        uint8_t  b[8] = {
            (uint8_t)(p >> 56),
            (uint8_t)((p >> 48) & 0xffu),
            (uint8_t)((p >> 40) & 0xffu),
            (uint8_t)((p >> 32) & 0xffu),
            (uint8_t)((p >> 24) & 0xffu),
            (uint8_t)((p >> 16) & 0xffu),
            (uint8_t)((p >> 8) & 0xffu),
            (uint8_t)(p & 0xffu),
        };
        return summa_msgpack_write_ext(w, -1, b, 8u);
    }
    uint64_t su    = (uint64_t)seconds;
    uint8_t  b[12] = {
        (uint8_t)(nanoseconds >> 24),
        (uint8_t)((nanoseconds >> 16) & 0xffu),
        (uint8_t)((nanoseconds >> 8) & 0xffu),
        (uint8_t)(nanoseconds & 0xffu),
        (uint8_t)(su >> 56),
        (uint8_t)((su >> 48) & 0xffu),
        (uint8_t)((su >> 40) & 0xffu),
        (uint8_t)((su >> 32) & 0xffu),
        (uint8_t)((su >> 24) & 0xffu),
        (uint8_t)((su >> 16) & 0xffu),
        (uint8_t)((su >> 8) & 0xffu),
        (uint8_t)(su & 0xffu),
    };
    return summa_msgpack_write_ext(w, -1, b, 12u);
}

/* ── DOM Constructors & Helpers ───────────────────────────────────────────── */

SummaMsgpackValue summa_msgpack_nil(void) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_NIL};
}

SummaMsgpackValue summa_msgpack_bool(bool v) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_BOOL, .as.boolean = v};
}

SummaMsgpackValue summa_msgpack_int(int64_t v) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_INT, .as.i64 = v};
}

SummaMsgpackValue summa_msgpack_uint(uint64_t v) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_UINT, .as.u64 = v};
}

SummaMsgpackValue summa_msgpack_float32(float v) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_FLOAT32, .as.f32 = v};
}

SummaMsgpackValue summa_msgpack_float64(double v) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_FLOAT64, .as.f64 = v};
}

SummaMsgpackStatus summa_msgpack_str(const char* s, size_t len, SummaMsgpackValue* out) {
    if (!out || (len > 0u && !s)) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    char* copy = (char*)malloc(len + 1u);
    if (!copy) {
        return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
    }
    if (len > 0u) {
        memcpy(copy, s, len);
    }
    copy[len]        = '\0';
    out->type        = SUMMA_MSGPACK_STR;
    out->as.str.data = copy;
    out->as.str.len  = len;
    return SUMMA_MSGPACK_OK;
}

SummaMsgpackStatus summa_msgpack_cstr(const char* s, SummaMsgpackValue* out) {
    if (!s) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    return summa_msgpack_str(s, strlen(s), out);
}

SummaMsgpackStatus summa_msgpack_bin(const uint8_t* data, size_t len, SummaMsgpackValue* out) {
    if (!out || (len > 0u && !data)) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    uint8_t* copy = (uint8_t*)malloc(len > 0u ? len : 1u);
    if (!copy) {
        return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
    }
    if (len > 0u) {
        memcpy(copy, data, len);
    } else {
        copy[0] = 0u;
    }
    out->type        = SUMMA_MSGPACK_BIN;
    out->as.bin.data = copy;
    out->as.bin.len  = len;
    return SUMMA_MSGPACK_OK;
}

SummaMsgpackStatus summa_msgpack_ext(int8_t type, const uint8_t* data, size_t len, SummaMsgpackValue* out) {
    if (!out || (len > 0u && !data)) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    uint8_t* copy = (uint8_t*)malloc(len > 0u ? len : 1u);
    if (!copy) {
        return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
    }
    if (len > 0u) {
        memcpy(copy, data, len);
    } else {
        copy[0] = 0u;
    }
    out->type        = SUMMA_MSGPACK_EXT;
    out->as.ext.type = type;
    out->as.ext.data = copy;
    out->as.ext.len  = len;
    return SUMMA_MSGPACK_OK;
}

SummaMsgpackStatus summa_msgpack_timestamp(int64_t seconds, uint32_t nanoseconds, SummaMsgpackValue* out) {
    if (!out || nanoseconds > SUMMA_MSGPACK__MAX_NSEC) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    out->type                     = SUMMA_MSGPACK_TIMESTAMP;
    out->as.timestamp.seconds     = seconds;
    out->as.timestamp.nanoseconds = nanoseconds;
    return SUMMA_MSGPACK_OK;
}

SummaMsgpackValue summa_msgpack_array(void) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_ARRAY};
}

SummaMsgpackStatus summa_msgpack_array_push(SummaMsgpackValue* arr, SummaMsgpackValue item) {
    if (!arr || arr->type != SUMMA_MSGPACK_ARRAY) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (arr->as.array.count == arr->as.array.cap) {
        size_t             ncap  = arr->as.array.cap == 0u ? 8u : arr->as.array.cap * 2u;
        SummaMsgpackValue* grown = (SummaMsgpackValue*)realloc(arr->as.array.items, ncap * sizeof(SummaMsgpackValue));
        if (!grown) {
            return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
        }
        arr->as.array.items = grown;
        arr->as.array.cap   = ncap;
    }
    arr->as.array.items[arr->as.array.count++] = item;
    return SUMMA_MSGPACK_OK;
}

SummaMsgpackValue summa_msgpack_map(void) {
    return (SummaMsgpackValue){.type = SUMMA_MSGPACK_MAP};
}

SummaMsgpackStatus summa_msgpack_map_set(SummaMsgpackValue* map, SummaMsgpackValue key, SummaMsgpackValue val) {
    if (!map || map->type != SUMMA_MSGPACK_MAP) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    if (map->as.map.count == map->as.map.cap) {
        size_t             ncap  = map->as.map.cap == 0u ? 8u : map->as.map.cap * 2u;
        SummaMsgpackEntry* grown = (SummaMsgpackEntry*)realloc(map->as.map.entries, ncap * sizeof(SummaMsgpackEntry));
        if (!grown) {
            return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
        }
        map->as.map.entries = grown;
        map->as.map.cap     = ncap;
    }
    map->as.map.entries[map->as.map.count].key = key;
    map->as.map.entries[map->as.map.count].val = val;
    map->as.map.count += 1u;
    return SUMMA_MSGPACK_OK;
}

const SummaMsgpackValue* summa_msgpack_map_get_cstr(const SummaMsgpackValue* map, const char* key) {
    if (!map || map->type != SUMMA_MSGPACK_MAP || !key) {
        return nullptr;
    }
    size_t klen = strlen(key);
    for (size_t i = 0u; i < map->as.map.count; ++i) {
        const SummaMsgpackValue* k = &map->as.map.entries[i].key;
        if (k->type == SUMMA_MSGPACK_STR && k->as.str.len == klen &&
            (klen == 0u || memcmp(k->as.str.data, key, klen) == 0)) {
            return &map->as.map.entries[i].val;
        }
    }
    return nullptr;
}

void summa_msgpack_value_free(SummaMsgpackValue* v) {
    if (!v) {
        return;
    }
    switch (v->type) {
    case SUMMA_MSGPACK_STR:
        free(v->as.str.data);
        break;
    case SUMMA_MSGPACK_BIN:
        free(v->as.bin.data);
        break;
    case SUMMA_MSGPACK_EXT:
        free(v->as.ext.data);
        break;
    case SUMMA_MSGPACK_ARRAY:
        for (size_t i = 0u; i < v->as.array.count; ++i) {
            summa_msgpack_value_free(&v->as.array.items[i]);
        }
        free(v->as.array.items);
        break;
    case SUMMA_MSGPACK_MAP:
        for (size_t i = 0u; i < v->as.map.count; ++i) {
            summa_msgpack_value_free(&v->as.map.entries[i].key);
            summa_msgpack_value_free(&v->as.map.entries[i].val);
        }
        free(v->as.map.entries);
        break;
    default:
        break;
    }
    memset(v, 0, sizeof(*v));
}

bool summa_msgpack_value_equal(const SummaMsgpackValue* a, const SummaMsgpackValue* b) {
    if (!a || !b || a->type != b->type) {
        return false;
    }
    switch (a->type) {
    case SUMMA_MSGPACK_NIL:
        return true;
    case SUMMA_MSGPACK_BOOL:
        return a->as.boolean == b->as.boolean;
    case SUMMA_MSGPACK_INT:
        return a->as.i64 == b->as.i64;
    case SUMMA_MSGPACK_UINT:
        return a->as.u64 == b->as.u64;
    case SUMMA_MSGPACK_FLOAT32: {
        uint32_t ba = 0u, bb = 0u;
        memcpy(&ba, &a->as.f32, sizeof(ba));
        memcpy(&bb, &b->as.f32, sizeof(bb));
        return ba == bb;
    }
    case SUMMA_MSGPACK_FLOAT64: {
        uint64_t ba = 0u, bb = 0u;
        memcpy(&ba, &a->as.f64, sizeof(ba));
        memcpy(&bb, &b->as.f64, sizeof(bb));
        return ba == bb;
    }
    case SUMMA_MSGPACK_STR:
        return a->as.str.len == b->as.str.len &&
               (a->as.str.len == 0u || memcmp(a->as.str.data, b->as.str.data, a->as.str.len) == 0);
    case SUMMA_MSGPACK_BIN:
        return a->as.bin.len == b->as.bin.len &&
               (a->as.bin.len == 0u || memcmp(a->as.bin.data, b->as.bin.data, a->as.bin.len) == 0);
    case SUMMA_MSGPACK_EXT:
        return a->as.ext.type == b->as.ext.type && a->as.ext.len == b->as.ext.len &&
               (a->as.ext.len == 0u || memcmp(a->as.ext.data, b->as.ext.data, a->as.ext.len) == 0);
    case SUMMA_MSGPACK_TIMESTAMP:
        return a->as.timestamp.seconds == b->as.timestamp.seconds &&
               a->as.timestamp.nanoseconds == b->as.timestamp.nanoseconds;
    case SUMMA_MSGPACK_ARRAY:
        if (a->as.array.count != b->as.array.count) {
            return false;
        }
        for (size_t i = 0u; i < a->as.array.count; ++i) {
            if (!summa_msgpack_value_equal(&a->as.array.items[i], &b->as.array.items[i])) {
                return false;
            }
        }
        return true;
    case SUMMA_MSGPACK_MAP:
        if (a->as.map.count != b->as.map.count) {
            return false;
        }
        for (size_t i = 0u; i < a->as.map.count; ++i) {
            if (!summa_msgpack_value_equal(&a->as.map.entries[i].key, &b->as.map.entries[i].key) ||
                !summa_msgpack_value_equal(&a->as.map.entries[i].val, &b->as.map.entries[i].val)) {
                return false;
            }
        }
        return true;
    }
    return false;
}

/* ── DOM Encode ───────────────────────────────────────────────────────────── */

static SummaMsgpackStatus summa_msgpack__encode_rec(const SummaMsgpackValue* v, SummaMsgpackWriter* w, size_t depth) {
    if (depth > SUMMA_MSGPACK__MAX_DEPTH) {
        return SUMMA_MSGPACK_ERR_DEPTH_LIMIT;
    }
    switch (v->type) {
    case SUMMA_MSGPACK_NIL:
        return summa_msgpack_write_nil(w);
    case SUMMA_MSGPACK_BOOL:
        return summa_msgpack_write_bool(w, v->as.boolean);
    case SUMMA_MSGPACK_INT:
        return summa_msgpack_write_int(w, v->as.i64);
    case SUMMA_MSGPACK_UINT:
        return summa_msgpack_write_uint(w, v->as.u64);
    case SUMMA_MSGPACK_FLOAT32:
        return summa_msgpack_write_float32(w, v->as.f32);
    case SUMMA_MSGPACK_FLOAT64:
        return summa_msgpack_write_float64(w, v->as.f64);
    case SUMMA_MSGPACK_STR:
        return summa_msgpack_write_str(w, v->as.str.data, v->as.str.len);
    case SUMMA_MSGPACK_BIN:
        return summa_msgpack_write_bin(w, v->as.bin.data, v->as.bin.len);
    case SUMMA_MSGPACK_EXT:
        if (v->as.ext.len > UINT32_MAX) {
            return SUMMA_MSGPACK_ERR_INVALID_ARG;
        }
        return summa_msgpack_write_ext(w, v->as.ext.type, v->as.ext.data, (uint32_t)v->as.ext.len);
    case SUMMA_MSGPACK_TIMESTAMP:
        return summa_msgpack_write_timestamp(w, v->as.timestamp.seconds, v->as.timestamp.nanoseconds);
    case SUMMA_MSGPACK_ARRAY: {
        if (v->as.array.count > UINT32_MAX) {
            return SUMMA_MSGPACK_ERR_INVALID_ARG;
        }
        SummaMsgpackStatus st = summa_msgpack_write_array_header(w, (uint32_t)v->as.array.count);
        for (size_t i = 0u; st == SUMMA_MSGPACK_OK && i < v->as.array.count; ++i) {
            st = summa_msgpack__encode_rec(&v->as.array.items[i], w, depth + 1u);
        }
        return st;
    }
    case SUMMA_MSGPACK_MAP: {
        if (v->as.map.count > UINT32_MAX) {
            return SUMMA_MSGPACK_ERR_INVALID_ARG;
        }
        SummaMsgpackStatus st = summa_msgpack_write_map_header(w, (uint32_t)v->as.map.count);
        for (size_t i = 0u; st == SUMMA_MSGPACK_OK && i < v->as.map.count; ++i) {
            st = summa_msgpack__encode_rec(&v->as.map.entries[i].key, w, depth + 1u);
            if (st == SUMMA_MSGPACK_OK) {
                st = summa_msgpack__encode_rec(&v->as.map.entries[i].val, w, depth + 1u);
            }
        }
        return st;
    }
    }
    return SUMMA_MSGPACK_ERR_INVALID_ARG;
}

SummaMsgpackStatus summa_msgpack_encode(const SummaMsgpackValue* v, SummaMsgpackBuffer* out) {
    if (!v || !out) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    SummaMsgpackWriter w;
    summa_msgpack_writer_init(&w);
    SummaMsgpackStatus st = summa_msgpack__encode_rec(v, &w, 0u);
    if (st != SUMMA_MSGPACK_OK) {
        summa_msgpack_writer_free(&w);
        return st;
    }
    *out = w.buf;
    return SUMMA_MSGPACK_OK;
}

/* ── DOM Decode & Zero-Alloc Validator ────────────────────────────────────── */

typedef struct SummaMsgpack__Reader {
    const uint8_t* data;
    size_t         len;
    size_t         pos;
} SummaMsgpack__Reader;

static bool summa_msgpack__need(const SummaMsgpack__Reader* r, size_t n) {
    return n <= (r->len - r->pos);
}

static SummaMsgpackStatus
summa_msgpack__decode_timestamp(const uint8_t* payload, size_t plen, int64_t* out_sec, uint32_t* out_nsec) {
    if (plen == 4u) {
        *out_sec  = (int64_t)summa_msgpack__rd_be32(payload);
        *out_nsec = 0u;
        return SUMMA_MSGPACK_OK;
    }
    if (plen == 8u) {
        uint64_t p    = summa_msgpack__rd_be64(payload);
        uint32_t nsec = (uint32_t)(p >> 34);
        if (nsec > SUMMA_MSGPACK__MAX_NSEC) {
            return SUMMA_MSGPACK_ERR_INVALID_FORMAT;
        }
        *out_sec  = (int64_t)(p & 0x00000003ffffffffull);
        *out_nsec = nsec;
        return SUMMA_MSGPACK_OK;
    }
    if (plen == 12u) {
        uint32_t nsec = summa_msgpack__rd_be32(payload);
        if (nsec > SUMMA_MSGPACK__MAX_NSEC) {
            return SUMMA_MSGPACK_ERR_INVALID_FORMAT;
        }
        uint64_t su = summa_msgpack__rd_be64(payload + 4u);
        int64_t  s  = 0;
        memcpy(&s, &su, sizeof(s));
        *out_sec  = s;
        *out_nsec = nsec;
        return SUMMA_MSGPACK_OK;
    }
    return SUMMA_MSGPACK_ERR_INVALID_FORMAT;
}

static SummaMsgpackStatus
summa_msgpack__decode_ext_body(SummaMsgpack__Reader* r, size_t plen, SummaMsgpackValue* out, bool validate_only) {
    if (!summa_msgpack__need(r, 1u + plen)) {
        return SUMMA_MSGPACK_ERR_TRUNCATED;
    }
    int8_t         type    = (int8_t)r->data[r->pos++];
    const uint8_t* payload = r->data + r->pos;
    r->pos += plen;

    if (type == -1) {
        int64_t            sec  = 0;
        uint32_t           nsec = 0u;
        SummaMsgpackStatus st   = summa_msgpack__decode_timestamp(payload, plen, &sec, &nsec);
        if (st != SUMMA_MSGPACK_OK || validate_only) {
            return st;
        }
        return summa_msgpack_timestamp(sec, nsec, out);
    }
    if (validate_only) {
        return SUMMA_MSGPACK_OK;
    }
    return summa_msgpack_ext(type, payload, plen, out);
}

static SummaMsgpackStatus
summa_msgpack__decode_rec(SummaMsgpack__Reader* r, SummaMsgpackValue* out, size_t depth, bool validate_only) {
    if (depth > SUMMA_MSGPACK__MAX_DEPTH) {
        return SUMMA_MSGPACK_ERR_DEPTH_LIMIT;
    }
    if (!summa_msgpack__need(r, 1u)) {
        return SUMMA_MSGPACK_ERR_TRUNCATED;
    }
    uint8_t tag   = r->data[r->pos++];
    size_t  count = 0u;

    /* Positive fixint */
    if (tag <= 0x7fu) {
        if (!validate_only) {
            *out = summa_msgpack_uint(tag);
        }
        return SUMMA_MSGPACK_OK;
    }
    /* Negative fixint */
    if (tag >= 0xe0u) {
        if (!validate_only) {
            *out = summa_msgpack_int((int8_t)tag);
        }
        return SUMMA_MSGPACK_OK;
    }
    /* Fixmap */
    if (tag >= 0x80u && tag <= 0x8fu) {
        count = (size_t)(tag & 0x0fu);
        goto decode_map;
    }
    /* Fixarray */
    if (tag >= 0x90u && tag <= 0x9fu) {
        count = (size_t)(tag & 0x0fu);
        goto decode_array;
    }
    /* Fixstr */
    if (tag >= 0xa0u && tag <= 0xbfu) {
        size_t slen = (size_t)(tag & 0x1fu);
        if (!summa_msgpack__need(r, slen)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        const char* s = (const char*)(r->data + r->pos);
        r->pos += slen;
        return validate_only ? SUMMA_MSGPACK_OK : summa_msgpack_str(s, slen, out);
    }

    switch (tag) {
    case 0xc0u:
        if (!validate_only) {
            *out = summa_msgpack_nil();
        }
        return SUMMA_MSGPACK_OK;
    case 0xc1u:
        return SUMMA_MSGPACK_ERR_INVALID_FORMAT;
    case 0xc2u:
    case 0xc3u:
        if (!validate_only) {
            *out = summa_msgpack_bool(tag == 0xc3u);
        }
        return SUMMA_MSGPACK_OK;
    case 0xc4u:
    case 0xc5u:
    case 0xc6u: {
        size_t hdr = (tag == 0xc4u) ? 1u : ((tag == 0xc5u) ? 2u : 4u);
        if (!summa_msgpack__need(r, hdr)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        size_t blen = (hdr == 1u) ? r->data[r->pos]
                                  : ((hdr == 2u) ? summa_msgpack__rd_be16(r->data + r->pos)
                                                 : summa_msgpack__rd_be32(r->data + r->pos));
        r->pos += hdr;
        if (!summa_msgpack__need(r, blen)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        const uint8_t* bp = r->data + r->pos;
        r->pos += blen;
        return validate_only ? SUMMA_MSGPACK_OK : summa_msgpack_bin(bp, blen, out);
    }
    case 0xc7u:
    case 0xc8u:
    case 0xc9u: {
        size_t hdr = (tag == 0xc7u) ? 1u : ((tag == 0xc8u) ? 2u : 4u);
        if (!summa_msgpack__need(r, hdr)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        size_t plen = (hdr == 1u) ? r->data[r->pos]
                                  : ((hdr == 2u) ? summa_msgpack__rd_be16(r->data + r->pos)
                                                 : summa_msgpack__rd_be32(r->data + r->pos));
        r->pos += hdr;
        return summa_msgpack__decode_ext_body(r, plen, out, validate_only);
    }
    case 0xcau: {
        if (!summa_msgpack__need(r, 4u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        uint32_t bits = summa_msgpack__rd_be32(r->data + r->pos);
        r->pos += 4u;
        if (!validate_only) {
            float f = 0.0f;
            memcpy(&f, &bits, sizeof(f));
            *out = summa_msgpack_float32(f);
        }
        return SUMMA_MSGPACK_OK;
    }
    case 0xcbu: {
        if (!summa_msgpack__need(r, 8u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        uint64_t bits = summa_msgpack__rd_be64(r->data + r->pos);
        r->pos += 8u;
        if (!validate_only) {
            double d = 0.0;
            memcpy(&d, &bits, sizeof(d));
            *out = summa_msgpack_float64(d);
        }
        return SUMMA_MSGPACK_OK;
    }
    case 0xccu:
        if (!summa_msgpack__need(r, 1u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (!validate_only) {
            *out = summa_msgpack_uint(r->data[r->pos]);
        }
        r->pos += 1u;
        return SUMMA_MSGPACK_OK;
    case 0xcdu:
        if (!summa_msgpack__need(r, 2u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (!validate_only) {
            *out = summa_msgpack_uint(summa_msgpack__rd_be16(r->data + r->pos));
        }
        r->pos += 2u;
        return SUMMA_MSGPACK_OK;
    case 0xceu:
        if (!summa_msgpack__need(r, 4u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (!validate_only) {
            *out = summa_msgpack_uint(summa_msgpack__rd_be32(r->data + r->pos));
        }
        r->pos += 4u;
        return SUMMA_MSGPACK_OK;
    case 0xcfu:
        if (!summa_msgpack__need(r, 8u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (!validate_only) {
            *out = summa_msgpack_uint(summa_msgpack__rd_be64(r->data + r->pos));
        }
        r->pos += 8u;
        return SUMMA_MSGPACK_OK;
    case 0xd0u:
        if (!summa_msgpack__need(r, 1u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (!validate_only) {
            *out = summa_msgpack_int((int8_t)r->data[r->pos]);
        }
        r->pos += 1u;
        return SUMMA_MSGPACK_OK;
    case 0xd1u: {
        if (!summa_msgpack__need(r, 2u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        uint16_t u = summa_msgpack__rd_be16(r->data + r->pos);
        r->pos += 2u;
        if (!validate_only) {
            int16_t iv = 0;
            memcpy(&iv, &u, sizeof(iv));
            *out = summa_msgpack_int(iv);
        }
        return SUMMA_MSGPACK_OK;
    }
    case 0xd2u: {
        if (!summa_msgpack__need(r, 4u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        uint32_t u = summa_msgpack__rd_be32(r->data + r->pos);
        r->pos += 4u;
        if (!validate_only) {
            int32_t iv = 0;
            memcpy(&iv, &u, sizeof(iv));
            *out = summa_msgpack_int(iv);
        }
        return SUMMA_MSGPACK_OK;
    }
    case 0xd3u: {
        if (!summa_msgpack__need(r, 8u)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        uint64_t u = summa_msgpack__rd_be64(r->data + r->pos);
        r->pos += 8u;
        if (!validate_only) {
            int64_t iv = 0;
            memcpy(&iv, &u, sizeof(iv));
            *out = summa_msgpack_int(iv);
        }
        return SUMMA_MSGPACK_OK;
    }
    case 0xd4u:
        return summa_msgpack__decode_ext_body(r, 1u, out, validate_only);
    case 0xd5u:
        return summa_msgpack__decode_ext_body(r, 2u, out, validate_only);
    case 0xd6u:
        return summa_msgpack__decode_ext_body(r, 4u, out, validate_only);
    case 0xd7u:
        return summa_msgpack__decode_ext_body(r, 8u, out, validate_only);
    case 0xd8u:
        return summa_msgpack__decode_ext_body(r, 16u, out, validate_only);
    case 0xd9u:
    case 0xdau:
    case 0xdbu: {
        size_t hdr = (tag == 0xd9u) ? 1u : ((tag == 0xdau) ? 2u : 4u);
        if (!summa_msgpack__need(r, hdr)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        size_t slen = (hdr == 1u) ? r->data[r->pos]
                                  : ((hdr == 2u) ? summa_msgpack__rd_be16(r->data + r->pos)
                                                 : summa_msgpack__rd_be32(r->data + r->pos));
        r->pos += hdr;
        if (!summa_msgpack__need(r, slen)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        const char* s = (const char*)(r->data + r->pos);
        r->pos += slen;
        return validate_only ? SUMMA_MSGPACK_OK : summa_msgpack_str(s, slen, out);
    }
    case 0xdcu:
    case 0xddu: {
        size_t hdr = (tag == 0xdcu) ? 2u : 4u;
        if (!summa_msgpack__need(r, hdr)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        count = (hdr == 2u) ? summa_msgpack__rd_be16(r->data + r->pos) : summa_msgpack__rd_be32(r->data + r->pos);
        r->pos += hdr;
    decode_array:
        /* Anti-OOM check: every MessagePack element requires >= 1 byte. */
        if (count > r->len - r->pos) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (validate_only) {
            for (size_t i = 0u; i < count; ++i) {
                SummaMsgpackStatus st = summa_msgpack__decode_rec(r, nullptr, depth + 1u, true);
                if (st != SUMMA_MSGPACK_OK) {
                    return st;
                }
            }
            return SUMMA_MSGPACK_OK;
        }
        SummaMsgpackValue arr = summa_msgpack_array();
        if (count > 0u) {
            arr.as.array.items = (SummaMsgpackValue*)calloc(count, sizeof(SummaMsgpackValue));
            if (!arr.as.array.items) {
                return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
            }
            arr.as.array.cap = count;
        }
        for (size_t i = 0u; i < count; ++i) {
            SummaMsgpackStatus st = summa_msgpack__decode_rec(r, &arr.as.array.items[i], depth + 1u, false);
            if (st != SUMMA_MSGPACK_OK) {
                summa_msgpack_value_free(&arr);
                return st;
            }
            arr.as.array.count += 1u;
        }
        *out = arr;
        return SUMMA_MSGPACK_OK;
    }
    case 0xdeu:
    case 0xdfu: {
        size_t hdr = (tag == 0xdeu) ? 2u : 4u;
        if (!summa_msgpack__need(r, hdr)) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        count = (hdr == 2u) ? summa_msgpack__rd_be16(r->data + r->pos) : summa_msgpack__rd_be32(r->data + r->pos);
        r->pos += hdr;
    decode_map:
        /* Anti-OOM check: every map entry requires >= 2 bytes (key + val). */
        if (count > (r->len - r->pos) / 2u) {
            return SUMMA_MSGPACK_ERR_TRUNCATED;
        }
        if (validate_only) {
            for (size_t i = 0u; i < count; ++i) {
                SummaMsgpackStatus st = summa_msgpack__decode_rec(r, nullptr, depth + 1u, true);
                if (st == SUMMA_MSGPACK_OK) {
                    st = summa_msgpack__decode_rec(r, nullptr, depth + 1u, true);
                }
                if (st != SUMMA_MSGPACK_OK) {
                    return st;
                }
            }
            return SUMMA_MSGPACK_OK;
        }
        SummaMsgpackValue map = summa_msgpack_map();
        if (count > 0u) {
            map.as.map.entries = (SummaMsgpackEntry*)calloc(count, sizeof(SummaMsgpackEntry));
            if (!map.as.map.entries) {
                return SUMMA_MSGPACK_ERR_OUT_OF_MEMORY;
            }
            map.as.map.cap = count;
        }
        for (size_t i = 0u; i < count; ++i) {
            SummaMsgpackStatus st = summa_msgpack__decode_rec(r, &map.as.map.entries[i].key, depth + 1u, false);
            if (st != SUMMA_MSGPACK_OK) {
                summa_msgpack_value_free(&map);
                return st;
            }
            st = summa_msgpack__decode_rec(r, &map.as.map.entries[i].val, depth + 1u, false);
            if (st != SUMMA_MSGPACK_OK) {
                summa_msgpack_value_free(&map.as.map.entries[i].key);
                summa_msgpack_value_free(&map);
                return st;
            }
            map.as.map.count += 1u;
        }
        *out = map;
        return SUMMA_MSGPACK_OK;
    }
    default:
        return SUMMA_MSGPACK_ERR_INVALID_FORMAT;
    }
}

SummaMsgpackStatus
summa_msgpack_decode(const uint8_t* data, size_t len, SummaMsgpackValue* out, size_t* out_consumed) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_MSGPACK_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (len == 0u) {
        return SUMMA_MSGPACK_ERR_TRUNCATED;
    }
    SummaMsgpack__Reader r  = {.data = data, .len = len, .pos = 0u};
    SummaMsgpackStatus   st = summa_msgpack__decode_rec(&r, out, 0u, false);
    if (st != SUMMA_MSGPACK_OK) {
        summa_msgpack_value_free(out);
        return st;
    }
    if (out_consumed) {
        *out_consumed = r.pos;
    } else if (r.pos != len) {
        summa_msgpack_value_free(out);
        return SUMMA_MSGPACK_ERR_TRAILING_DATA;
    }
    return SUMMA_MSGPACK_OK;
}

bool summa_msgpack_validate(const uint8_t* data, size_t len) {
    if (!data || len == 0u) {
        return false;
    }
    SummaMsgpack__Reader r = {.data = data, .len = len, .pos = 0u};
    return summa_msgpack__decode_rec(&r, nullptr, 0u, true) == SUMMA_MSGPACK_OK && r.pos == len;
}

#endif /* SUMMA_MSGPACK_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MSGPACK_IMPLEMENTATION */
