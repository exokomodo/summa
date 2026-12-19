#ifndef SUMMA_BASE_H
#define SUMMA_BASE_H

/*
 * summa/base/base.h — Zero-dependency binary-to-text codec suite in pure ISO C23.
 *
 * Includes:
 *   - Base16 / Hex (RFC 4648 §8)
 *   - Base32 Standard (§6), Base32Hex (§7), and Crockford Base32
 *   - Base64 (§4) and Base64URL (§5) with strict canonical padding/trailing-bit checks
 *   - Bitcoin Base58 (leading zero-byte preservation)
 *   - Adobe Ascii85 (z shorthand, optional <~...~>) & ZeroMQ RFC 32 Z85
 *   - BIP-173 / BIP-350 Bech32 & Bech32m (GF(32) polymod checksum)
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_BASE_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Status & Buffer ──────────────────────────────────────────────────────── */

typedef enum SummaBaseStatus {
    SUMMA_BASE_OK = 0,
    SUMMA_BASE_ERR_INVALID_ARG,
    SUMMA_BASE_ERR_ALLOC,
    SUMMA_BASE_ERR_INVALID_CHAR,
    SUMMA_BASE_ERR_INVALID_LENGTH,
    SUMMA_BASE_ERR_INVALID_PADDING,
    SUMMA_BASE_ERR_CHECKSUM,
} SummaBaseStatus;

const char* summa_base_status_str(SummaBaseStatus status);

typedef struct SummaBaseBuffer {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaBaseBuffer;

void summa_base_buffer_free(SummaBaseBuffer* buf);

/* ── Base16 / Hex ─────────────────────────────────────────────────────────── */

SummaBaseStatus summa_base_hex_encode(const uint8_t* data, size_t len, bool uppercase, SummaBaseBuffer* out);
SummaBaseStatus summa_base_hex_decode(const char* str, size_t len, SummaBaseBuffer* out);

/* ── Base32 ───────────────────────────────────────────────────────────────── */

typedef enum SummaBase32Variant {
    SUMMA_BASE32_STANDARD = 0,
    SUMMA_BASE32_HEX,
    SUMMA_BASE32_CROCKFORD,
} SummaBase32Variant;

SummaBaseStatus
summa_base32_encode(const uint8_t* data, size_t len, SummaBase32Variant variant, bool pad, SummaBaseBuffer* out);
SummaBaseStatus summa_base32_decode(const char* str, size_t len, SummaBase32Variant variant, SummaBaseBuffer* out);

/* ── Base64 ───────────────────────────────────────────────────────────────── */

enum SummaBase64Flags {
    SUMMA_BASE64_STD        = 0u,
    SUMMA_BASE64_URL        = 1u << 0,
    SUMMA_BASE64_NO_PAD     = 1u << 1,
    SUMMA_BASE64_IGNORE_WS  = 1u << 2,
    SUMMA_BASE64_STRICT_PAD = 1u << 3,
};

SummaBaseStatus summa_base64_encode(const uint8_t* data, size_t len, uint32_t flags, SummaBaseBuffer* out);
SummaBaseStatus summa_base64_decode(const char* str, size_t len, uint32_t flags, SummaBaseBuffer* out);

/* ── Base58 (Bitcoin) ─────────────────────────────────────────────────────── */

SummaBaseStatus summa_base58_encode(const uint8_t* data, size_t len, SummaBaseBuffer* out);
SummaBaseStatus summa_base58_decode(const char* str, size_t len, SummaBaseBuffer* out);

/* ── Ascii85 & Z85 ────────────────────────────────────────────────────────── */

SummaBaseStatus summa_base85_encode(const uint8_t* data, size_t len, bool adobe_delims, SummaBaseBuffer* out);
SummaBaseStatus summa_base85_decode(const char* str, size_t len, SummaBaseBuffer* out);
SummaBaseStatus summa_z85_encode(const uint8_t* data, size_t len, SummaBaseBuffer* out);
SummaBaseStatus summa_z85_decode(const char* str, size_t len, SummaBaseBuffer* out);

/* ── Bech32 & Bech32m ─────────────────────────────────────────────────────── */

typedef enum SummaBech32Variant {
    SUMMA_BECH32_ORIG = 1,
    SUMMA_BECH32_M    = 2,
} SummaBech32Variant;

SummaBaseStatus summa_bech32_encode(
    const char* hrp, const uint8_t* data, size_t len, SummaBech32Variant variant, SummaBaseBuffer* out);
SummaBaseStatus summa_bech32_decode(const char*         str,
                                    size_t              len,
                                    char*               out_hrp,
                                    size_t              hrp_cap,
                                    SummaBaseBuffer*    out_data,
                                    SummaBech32Variant* out_variant);

#endif /* SUMMA_BASE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_BASE_IMPLEMENTATION
#ifndef SUMMA_BASE_IMPLEMENTATION_ONCE
#define SUMMA_BASE_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Helpers ──────────────────────────────────────────────────────────────── */

const char* summa_base_status_str(SummaBaseStatus status) {
    switch (status) {
    case SUMMA_BASE_OK:
        return "ok";
    case SUMMA_BASE_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_BASE_ERR_ALLOC:
        return "out of memory";
    case SUMMA_BASE_ERR_INVALID_CHAR:
        return "invalid character";
    case SUMMA_BASE_ERR_INVALID_LENGTH:
        return "invalid length";
    case SUMMA_BASE_ERR_INVALID_PADDING:
        return "invalid padding or trailing bits";
    case SUMMA_BASE_ERR_CHECKSUM:
        return "checksum verification failed";
    }
    return "unknown error";
}

static bool summa_base__buf_reserve(SummaBaseBuffer* buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + extra + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 64u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* grown = (uint8_t*)realloc(buf->data, new_cap);
    if (!grown) {
        return false;
    }
    buf->data = grown;
    buf->cap  = new_cap;
    return true;
}

static bool summa_base__buf_push_b(SummaBaseBuffer* buf, uint8_t b) {
    if (!summa_base__buf_reserve(buf, 1u)) {
        return false;
    }
    buf->data[buf->len++] = b;
    buf->data[buf->len]   = 0u;
    return true;
}

static bool summa_base__buf_push_n(SummaBaseBuffer* buf, const void* data, size_t len) {
    if (!summa_base__buf_reserve(buf, len)) {
        return false;
    }
    if (len > 0u && data) {
        memcpy(buf->data + buf->len, data, len);
        buf->len += len;
    }
    buf->data[buf->len] = 0u;
    return true;
}

static void summa_base__buf_init_empty(SummaBaseBuffer* buf) {
    *buf = (SummaBaseBuffer){0};
    if (summa_base__buf_reserve(buf, 0u)) {
        buf->data[0] = 0u;
    }
}

void summa_base_buffer_free(SummaBaseBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaBaseBuffer){0};
}

static bool summa_base__is_ascii_ws(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static unsigned char summa_base__lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

/* ── Base16 / Hex ─────────────────────────────────────────────────────────── */

static int summa_base__hex_val(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (int)(c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (int)(c - 'A');
    }
    return -1;
}

SummaBaseStatus summa_base_hex_encode(const uint8_t* data, size_t len, bool uppercase, SummaBaseBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    static const char LO[] = "0123456789abcdef";
    static const char HI[] = "0123456789ABCDEF";
    const char*       tbl  = uppercase ? HI : LO;

    *out = (SummaBaseBuffer){0};
    if (len > (SIZE_MAX - 1u) / 2u || !summa_base__buf_reserve(out, len * 2u)) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; ++i) {
        out->data[out->len++] = (uint8_t)tbl[(data[i] >> 4u) & 0x0fu];
        out->data[out->len++] = (uint8_t)tbl[data[i] & 0x0fu];
    }
    out->data[out->len] = 0u;
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_base_hex_decode(const char* str, size_t len, SummaBaseBuffer* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    if ((len & 1u) != 0u) {
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, len / 2u)) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; i += 2u) {
        int hi = summa_base__hex_val((unsigned char)str[i]);
        int lo = summa_base__hex_val((unsigned char)str[i + 1u]);
        if (hi < 0 || lo < 0) {
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        out->data[out->len++] = (uint8_t)((hi << 4) | lo);
    }
    out->data[out->len] = 0u;
    return SUMMA_BASE_OK;
}

/* ── Base32 ───────────────────────────────────────────────────────────────── */

static int summa_base__b32_val(unsigned char c, SummaBase32Variant variant) {
    if (variant == SUMMA_BASE32_STANDARD) {
        if (c >= 'A' && c <= 'Z') {
            return (int)(c - 'A');
        }
        if (c >= 'a' && c <= 'z') {
            return (int)(c - 'a');
        }
        if (c >= '2' && c <= '7') {
            return 26 + (int)(c - '2');
        }
        return -1;
    }
    if (variant == SUMMA_BASE32_HEX) {
        if (c >= '0' && c <= '9') {
            return (int)(c - '0');
        }
        if (c >= 'A' && c <= 'V') {
            return 10 + (int)(c - 'A');
        }
        if (c >= 'a' && c <= 'v') {
            return 10 + (int)(c - 'a');
        }
        return -1;
    }
    /* Crockford Base32 */
    static const char CROCK[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    unsigned char     u       = (c >= 'a' && c <= 'z') ? (unsigned char)(c - ('a' - 'A')) : c;
    if (u == 'O') {
        return 0;
    }
    if (u == 'I' || u == 'L') {
        return 1;
    }
    const char* p = strchr(CROCK, (int)u);
    return p ? (int)(p - CROCK) : -1;
}

SummaBaseStatus
summa_base32_encode(const uint8_t* data, size_t len, SummaBase32Variant variant, bool pad, SummaBaseBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    static const char STD[]   = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    static const char HEX[]   = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
    static const char CROCK[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    const char*       alpha   = (variant == SUMMA_BASE32_STANDARD) ? STD : (variant == SUMMA_BASE32_HEX) ? HEX : CROCK;
    bool              do_pad  = pad && (variant != SUMMA_BASE32_CROCKFORD);

    summa_base__buf_init_empty(out);
    if (!out->data) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; i += 5u) {
        size_t   rem = len - i;
        size_t   n   = rem < 5u ? rem : 5u;
        uint64_t v   = 0u;
        for (size_t j = 0u; j < n; ++j) {
            v = (v << 8u) | (uint64_t)data[i + j];
        }
        v <<= (5u - n) * 8u;
        size_t chars = (n == 1u) ? 2u : (n == 2u) ? 4u : (n == 3u) ? 5u : (n == 4u) ? 7u : 8u;
        for (size_t j = 0u; j < 8u; ++j) {
            if (j < chars) {
                uint8_t idx = (uint8_t)((v >> (35u - j * 5u)) & 0x1fu);
                if (!summa_base__buf_push_b(out, (uint8_t)alpha[idx])) {
                    summa_base_buffer_free(out);
                    return SUMMA_BASE_ERR_ALLOC;
                }
            } else if (do_pad) {
                if (!summa_base__buf_push_b(out, '=')) {
                    summa_base_buffer_free(out);
                    return SUMMA_BASE_ERR_ALLOC;
                }
            }
        }
    }
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_base32_decode(const char* str, size_t len, SummaBase32Variant variant, SummaBaseBuffer* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, len)) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    uint8_t* vals = (uint8_t*)malloc(len > 0u ? len : 1u);
    if (!vals) {
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_ALLOC;
    }
    size_t nvals     = 0u;
    size_t pad_count = 0u;
    bool   in_pad    = false;

    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)str[i];
        if (variant == SUMMA_BASE32_CROCKFORD && c == '-') {
            continue;
        }
        if (c == '=') {
            if (variant == SUMMA_BASE32_CROCKFORD) {
                free(vals);
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_INVALID_CHAR;
            }
            in_pad = true;
            pad_count += 1u;
            continue;
        }
        if (in_pad) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_PADDING;
        }
        int v = summa_base__b32_val(c, variant);
        if (v < 0) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        vals[nvals++] = (uint8_t)v;
    }

    size_t rem = nvals % 8u;
    if (rem == 1u || rem == 3u || rem == 6u) {
        free(vals);
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    size_t expected_pad = (rem == 0u) ? 0u : (8u - rem);
    if (pad_count != 0u && pad_count != expected_pad) {
        free(vals);
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_INVALID_PADDING;
    }

    for (size_t i = 0u; i + 8u <= nvals; i += 8u) {
        uint64_t v = 0u;
        for (size_t j = 0u; j < 8u; ++j) {
            v = (v << 5u) | vals[i + j];
        }
        for (size_t j = 0u; j < 5u; ++j) {
            out->data[out->len++] = (uint8_t)((v >> (32u - j * 8u)) & 0xffu);
        }
    }
    if (rem > 0u) {
        size_t  base = nvals - rem;
        uint8_t last = vals[nvals - 1u];
        uint8_t mask = (rem == 2u) ? 0x03u : (rem == 4u) ? 0x0fu : (rem == 5u) ? 0x01u : 0x07u;
        if ((last & mask) != 0u) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_PADDING;
        }
        uint64_t v = 0u;
        for (size_t j = 0u; j < 8u; ++j) {
            v = (v << 5u) | (j < rem ? vals[base + j] : 0u);
        }
        size_t obytes = (rem == 2u) ? 1u : (rem == 4u) ? 2u : (rem == 5u) ? 3u : 4u;
        for (size_t j = 0u; j < obytes; ++j) {
            out->data[out->len++] = (uint8_t)((v >> (32u - j * 8u)) & 0xffu);
        }
    }
    out->data[out->len] = 0u;
    free(vals);
    return SUMMA_BASE_OK;
}

/* ── Base64 ───────────────────────────────────────────────────────────────── */

static int summa_base__b64_val(unsigned char c, bool url) {
    if (c >= 'A' && c <= 'Z') {
        return (int)(c - 'A');
    }
    if (c >= 'a' && c <= 'z') {
        return 26 + (int)(c - 'a');
    }
    if (c >= '0' && c <= '9') {
        return 52 + (int)(c - '0');
    }
    if (url) {
        if (c == '-') {
            return 62;
        }
        if (c == '_') {
            return 63;
        }
    } else {
        if (c == '+') {
            return 62;
        }
        if (c == '/') {
            return 63;
        }
    }
    return -1;
}

SummaBaseStatus summa_base64_encode(const uint8_t* data, size_t len, uint32_t flags, SummaBaseBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    static const char STD[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static const char URL[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const char*       alpha = ((flags & SUMMA_BASE64_URL) != 0u) ? URL : STD;
    bool              pad   = ((flags & SUMMA_BASE64_NO_PAD) == 0u);

    summa_base__buf_init_empty(out);
    if (!out->data) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; i += 3u) {
        uint32_t v = ((uint32_t)data[i]) << 16u;
        if (i + 1u < len) {
            v |= ((uint32_t)data[i + 1u]) << 8u;
        }
        if (i + 2u < len) {
            v |= (uint32_t)data[i + 2u];
        }
        char   quad[4];
        size_t qlen = 4u;
        quad[0]     = alpha[(v >> 18u) & 63u];
        quad[1]     = alpha[(v >> 12u) & 63u];
        if (i + 1u < len) {
            quad[2] = alpha[(v >> 6u) & 63u];
        } else if (pad) {
            quad[2] = '=';
        } else {
            qlen = 2u;
        }
        if (i + 2u < len) {
            quad[3] = alpha[v & 63u];
        } else if (pad) {
            quad[3] = '=';
        } else if (qlen > 3u) {
            qlen = 3u;
        }
        if (!summa_base__buf_push_n(out, quad, qlen)) {
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_ALLOC;
        }
    }
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_base64_decode(const char* str, size_t len, uint32_t flags, SummaBaseBuffer* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    bool url        = (flags & SUMMA_BASE64_URL) != 0u;
    bool ignore_ws  = (flags & SUMMA_BASE64_IGNORE_WS) != 0u;
    bool strict_pad = (flags & SUMMA_BASE64_STRICT_PAD) != 0u;

    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, len)) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    uint8_t* vals = (uint8_t*)malloc(len > 0u ? len : 1u);
    if (!vals) {
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_ALLOC;
    }
    size_t nvals     = 0u;
    size_t pad_count = 0u;
    bool   in_pad    = false;

    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)str[i];
        if (ignore_ws && summa_base__is_ascii_ws(c)) {
            continue;
        }
        if (c == '=') {
            in_pad = true;
            pad_count += 1u;
            continue;
        }
        if (in_pad) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_PADDING;
        }
        int v = summa_base__b64_val(c, url);
        if (v < 0) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        vals[nvals++] = (uint8_t)v;
    }

    size_t rem = nvals % 4u;
    if (rem == 1u) {
        free(vals);
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    size_t expected_pad = (rem == 0u) ? 0u : (4u - rem);
    if ((strict_pad && pad_count != expected_pad) || (!strict_pad && pad_count != 0u && pad_count != expected_pad)) {
        free(vals);
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_INVALID_PADDING;
    }

    for (size_t i = 0u; i + 4u <= nvals; i += 4u) {
        uint32_t v = ((uint32_t)vals[i] << 18u) | ((uint32_t)vals[i + 1u] << 12u) | ((uint32_t)vals[i + 2u] << 6u) |
                     (uint32_t)vals[i + 3u];
        out->data[out->len++] = (uint8_t)((v >> 16u) & 0xffu);
        out->data[out->len++] = (uint8_t)((v >> 8u) & 0xffu);
        out->data[out->len++] = (uint8_t)(v & 0xffu);
    }
    if (rem == 2u) {
        if ((vals[nvals - 1u] & 0x0fu) != 0u) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_PADDING;
        }
        uint32_t v            = ((uint32_t)vals[nvals - 2u] << 18u) | ((uint32_t)vals[nvals - 1u] << 12u);
        out->data[out->len++] = (uint8_t)((v >> 16u) & 0xffu);
    } else if (rem == 3u) {
        if ((vals[nvals - 1u] & 0x03u) != 0u) {
            free(vals);
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_PADDING;
        }
        uint32_t v            = ((uint32_t)vals[nvals - 3u] << 18u) | ((uint32_t)vals[nvals - 2u] << 12u) |
                                ((uint32_t)vals[nvals - 1u] << 6u);
        out->data[out->len++] = (uint8_t)((v >> 16u) & 0xffu);
        out->data[out->len++] = (uint8_t)((v >> 8u) & 0xffu);
    }
    out->data[out->len] = 0u;
    free(vals);
    return SUMMA_BASE_OK;
}

/* ── Base58 (Bitcoin) ─────────────────────────────────────────────────────── */

static const char SUMMA_BASE__B58_ALPHA[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";

SummaBaseStatus summa_base58_encode(const uint8_t* data, size_t len, SummaBaseBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    size_t zeros = 0u;
    while (zeros < len && data[zeros] == 0u) {
        zeros += 1u;
    }
    size_t   cap = (len - zeros) * 138u / 100u + 1u;
    uint8_t* b58 = (uint8_t*)calloc(cap, 1u);
    if (!b58) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    size_t high = 0u;
    for (size_t i = zeros; i < len; ++i) {
        unsigned carry = data[i];
        size_t   j     = 0u;
        for (; j < high || carry != 0u; ++j) {
            carry += 256u * (unsigned)b58[j];
            b58[j] = (uint8_t)(carry % 58u);
            carry /= 58u;
        }
        high = j;
    }
    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, zeros + high)) {
        free(b58);
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < zeros; ++i) {
        out->data[out->len++] = '1';
    }
    for (size_t i = high; i > 0u; --i) {
        out->data[out->len++] = (uint8_t)SUMMA_BASE__B58_ALPHA[b58[i - 1u]];
    }
    out->data[out->len] = 0u;
    free(b58);
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_base58_decode(const char* str, size_t len, SummaBaseBuffer* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    size_t ones = 0u;
    while (ones < len && str[ones] == '1') {
        ones += 1u;
    }
    size_t   cap = (len - ones) * 733u / 1000u + 1u;
    uint8_t* bin = (uint8_t*)calloc(cap, 1u);
    if (!bin) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    size_t high = 0u;
    for (size_t i = ones; i < len; ++i) {
        if (str[i] == '\0') {
            free(bin);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        const char* p = strchr(SUMMA_BASE__B58_ALPHA, str[i]);
        if (!p) {
            free(bin);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        unsigned carry = (unsigned)(p - SUMMA_BASE__B58_ALPHA);
        size_t   j     = 0u;
        for (; j < high || carry != 0u; ++j) {
            carry += 58u * (unsigned)bin[j];
            bin[j] = (uint8_t)(carry & 0xffu);
            carry >>= 8u;
        }
        high = j;
    }
    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, ones + high)) {
        free(bin);
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < ones; ++i) {
        out->data[out->len++] = 0u;
    }
    for (size_t i = high; i > 0u; --i) {
        out->data[out->len++] = bin[i - 1u];
    }
    out->data[out->len] = 0u;
    free(bin);
    return SUMMA_BASE_OK;
}

/* ── Ascii85 & Z85 ────────────────────────────────────────────────────────── */

SummaBaseStatus summa_base85_encode(const uint8_t* data, size_t len, bool adobe_delims, SummaBaseBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    summa_base__buf_init_empty(out);
    if (!out->data) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    if (adobe_delims && !summa_base__buf_push_n(out, "<~", 2u)) {
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; i += 4u) {
        size_t   rem = len - i;
        size_t   n   = rem < 4u ? rem : 4u;
        uint32_t v   = 0u;
        for (size_t j = 0u; j < n; ++j) {
            v = (v << 8u) | (uint32_t)data[i + j];
        }
        v <<= (4u - n) * 8u;
        if (n == 4u && v == 0u) {
            if (!summa_base__buf_push_b(out, 'z')) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_ALLOC;
            }
            continue;
        }
        char grp[5];
        for (int j = 4; j >= 0; --j) {
            grp[j] = (char)('!' + (v % 85u));
            v /= 85u;
        }
        if (!summa_base__buf_push_n(out, grp, n + 1u)) {
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_ALLOC;
        }
    }
    if (adobe_delims && !summa_base__buf_push_n(out, "~>", 2u)) {
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_ALLOC;
    }
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_base85_decode(const char* str, size_t len, SummaBaseBuffer* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    size_t start = 0u;
    size_t end   = len;
    while (start < end && summa_base__is_ascii_ws((unsigned char)str[start])) {
        start += 1u;
    }
    while (end > start && summa_base__is_ascii_ws((unsigned char)str[end - 1u])) {
        end -= 1u;
    }
    if (end - start >= 2u && str[start] == '<' && str[start + 1u] == '~') {
        if (end - start < 4u || str[end - 2u] != '~' || str[end - 1u] != '>') {
            return SUMMA_BASE_ERR_INVALID_LENGTH;
        }
        start += 2u;
        end -= 2u;
    }

    summa_base__buf_init_empty(out);
    if (!out->data) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    uint64_t acc = 0u;
    size_t   g   = 0u;
    for (size_t i = start; i < end; ++i) {
        unsigned char c = (unsigned char)str[i];
        if (summa_base__is_ascii_ws(c)) {
            continue;
        }
        if (c == 'z') {
            if (g != 0u) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_INVALID_CHAR;
            }
            static const uint8_t ZEROS[4] = {0u, 0u, 0u, 0u};
            if (!summa_base__buf_push_n(out, ZEROS, 4u)) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_ALLOC;
            }
            continue;
        }
        if (c < '!' || c > 'u') {
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        acc = acc * 85u + (uint64_t)(c - '!');
        g += 1u;
        if (g == 5u) {
            if (acc > 0xffffffffULL) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_INVALID_CHAR;
            }
            uint8_t b4[4] = {
                (uint8_t)((acc >> 24u) & 0xffu),
                (uint8_t)((acc >> 16u) & 0xffu),
                (uint8_t)((acc >> 8u) & 0xffu),
                (uint8_t)(acc & 0xffu),
            };
            if (!summa_base__buf_push_n(out, b4, 4u)) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_ALLOC;
            }
            acc = 0u;
            g   = 0u;
        }
    }
    if (g == 1u) {
        summa_base_buffer_free(out);
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    if (g > 1u) {
        for (size_t k = g; k < 5u; ++k) {
            acc = acc * 85u + 84u;
        }
        if (acc > 0xffffffffULL) {
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        for (size_t k = 0u; k < g - 1u; ++k) {
            if (!summa_base__buf_push_b(out, (uint8_t)((acc >> (24u - k * 8u)) & 0xffu))) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_ALLOC;
            }
        }
    }
    return SUMMA_BASE_OK;
}

static const char SUMMA_BASE__Z85_ALPHA[] =
    "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:+=^!/*?&<>()[]{}@%$#";

SummaBaseStatus summa_z85_encode(const uint8_t* data, size_t len, SummaBaseBuffer* out) {
    if (!out || (!data && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    if (len % 4u != 0u) {
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, (len / 4u) * 5u)) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; i += 4u) {
        uint32_t v = ((uint32_t)data[i] << 24u) | ((uint32_t)data[i + 1u] << 16u) | ((uint32_t)data[i + 2u] << 8u) |
                     (uint32_t)data[i + 3u];
        char     grp[5];
        for (int j = 4; j >= 0; --j) {
            grp[j] = SUMMA_BASE__Z85_ALPHA[v % 85u];
            v /= 85u;
        }
        memcpy(out->data + out->len, grp, 5u);
        out->len += 5u;
    }
    out->data[out->len] = 0u;
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_z85_decode(const char* str, size_t len, SummaBaseBuffer* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    if (len % 5u != 0u) {
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, (len / 5u) * 4u)) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < len; i += 5u) {
        uint64_t acc = 0u;
        for (size_t j = 0u; j < 5u; ++j) {
            if (str[i + j] == '\0') {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_INVALID_CHAR;
            }
            const char* p = strchr(SUMMA_BASE__Z85_ALPHA, str[i + j]);
            if (!p) {
                summa_base_buffer_free(out);
                return SUMMA_BASE_ERR_INVALID_CHAR;
            }
            acc = acc * 85u + (uint64_t)(p - SUMMA_BASE__Z85_ALPHA);
        }
        if (acc > 0xffffffffULL) {
            summa_base_buffer_free(out);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        out->data[out->len++] = (uint8_t)((acc >> 24u) & 0xffu);
        out->data[out->len++] = (uint8_t)((acc >> 16u) & 0xffu);
        out->data[out->len++] = (uint8_t)((acc >> 8u) & 0xffu);
        out->data[out->len++] = (uint8_t)(acc & 0xffu);
    }
    out->data[out->len] = 0u;
    return SUMMA_BASE_OK;
}

/* ── Bech32 & Bech32m (BIP-173 / BIP-350) ─────────────────────────────────── */

static const char SUMMA_BASE__BECH32_CHARSET[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";

static uint32_t summa_base__bech32_polymod(const uint8_t* values, size_t len) {
    static constexpr uint32_t GEN[5] = {0x3b6a57b2u, 0x26508e6du, 0x1ea119fau, 0x3d4233ddu, 0x2a1462b3u};
    uint32_t                  chk    = 1u;
    for (size_t i = 0u; i < len; ++i) {
        uint8_t b = (uint8_t)(chk >> 25u);
        chk       = ((chk & 0x1ffffffu) << 5u) ^ (uint32_t)values[i];
        for (int j = 0; j < 5; ++j) {
            if (((b >> (unsigned)j) & 1u) != 0u) {
                chk ^= GEN[j];
            }
        }
    }
    return chk;
}

static uint32_t summa_base__bech32_hrp_polymod(const char* hrp, size_t hrp_len, const uint8_t* data, size_t data_len) {
    size_t   total = hrp_len * 2u + 1u + data_len;
    uint8_t* buf   = (uint8_t*)malloc(total);
    if (!buf) {
        return 0u;
    }
    for (size_t i = 0u; i < hrp_len; ++i) {
        buf[i] = (uint8_t)(((unsigned char)hrp[i]) >> 5u);
    }
    buf[hrp_len] = 0u;
    for (size_t i = 0u; i < hrp_len; ++i) {
        buf[hrp_len + 1u + i] = (uint8_t)(((unsigned char)hrp[i]) & 0x1fu);
    }
    if (data_len > 0u) {
        memcpy(buf + hrp_len * 2u + 1u, data, data_len);
    }
    uint32_t mod = summa_base__bech32_polymod(buf, total);
    free(buf);
    return mod;
}

SummaBaseStatus summa_bech32_encode(
    const char* hrp, const uint8_t* data, size_t len, SummaBech32Variant variant, SummaBaseBuffer* out) {
    if (!hrp || !out || (!data && len > 0u) || (variant != SUMMA_BECH32_ORIG && variant != SUMMA_BECH32_M)) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    size_t hrp_len = strlen(hrp);
    if (hrp_len == 0u || hrp_len > 83u) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    char hrp_lo[84];
    for (size_t i = 0u; i < hrp_len; ++i) {
        unsigned char c = (unsigned char)hrp[i];
        if (c < 33u || c > 126u) {
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        hrp_lo[i] = (char)summa_base__lower(c);
    }
    hrp_lo[hrp_len] = '\0';

    /* Convert 8-bit bytes to 5-bit groups + 6 checksum slots. */
    size_t   d5_cap = (len * 8u + 4u) / 5u + 6u;
    uint8_t* d5     = (uint8_t*)calloc(d5_cap, 1u);
    if (!d5) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    size_t   d5_len = 0u;
    uint32_t acc    = 0u;
    unsigned bits   = 0u;
    for (size_t i = 0u; i < len; ++i) {
        acc = (acc << 8u) | data[i];
        bits += 8u;
        while (bits >= 5u) {
            bits -= 5u;
            d5[d5_len++] = (uint8_t)((acc >> bits) & 0x1fu);
        }
    }
    if (bits > 0u) {
        d5[d5_len++] = (uint8_t)((acc << (5u - bits)) & 0x1fu);
    }
    uint32_t target = (variant == SUMMA_BECH32_M) ? 0x2bc830a3u : 1u;
    uint32_t polym  = summa_base__bech32_hrp_polymod(hrp_lo, hrp_len, d5, d5_len + 6u) ^ target;
    for (size_t i = 0u; i < 6u; ++i) {
        d5[d5_len + i] = (uint8_t)((polym >> (5u * (5u - (unsigned)i))) & 0x1fu);
    }
    d5_len += 6u;

    *out = (SummaBaseBuffer){0};
    if (!summa_base__buf_reserve(out, hrp_len + 1u + d5_len)) {
        free(d5);
        return SUMMA_BASE_ERR_ALLOC;
    }
    memcpy(out->data, hrp_lo, hrp_len);
    out->len              = hrp_len;
    out->data[out->len++] = '1';
    for (size_t i = 0u; i < d5_len; ++i) {
        out->data[out->len++] = (uint8_t)SUMMA_BASE__BECH32_CHARSET[d5[i]];
    }
    out->data[out->len] = 0u;
    free(d5);
    return SUMMA_BASE_OK;
}

SummaBaseStatus summa_bech32_decode(const char*         str,
                                    size_t              len,
                                    char*               out_hrp,
                                    size_t              hrp_cap,
                                    SummaBaseBuffer*    out_data,
                                    SummaBech32Variant* out_variant) {
    if (!str || !out_data || len < 8u) {
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    bool   has_lower = false;
    bool   has_upper = false;
    size_t sep       = SIZE_MAX;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)str[i];
        if (c < 33u || c > 126u) {
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        if (c >= 'a' && c <= 'z') {
            has_lower = true;
        } else if (c >= 'A' && c <= 'Z') {
            has_upper = true;
        }
        if (c == '1') {
            sep = i;
        }
    }
    if (has_lower && has_upper) {
        return SUMMA_BASE_ERR_INVALID_CHAR;
    }
    if (sep == SIZE_MAX || sep == 0u || sep > 83u || sep + 7u > len) {
        return SUMMA_BASE_ERR_INVALID_LENGTH;
    }
    if (out_hrp && hrp_cap < sep + 1u) {
        return SUMMA_BASE_ERR_INVALID_ARG;
    }
    char hrp_lo[84];
    for (size_t i = 0u; i < sep; ++i) {
        hrp_lo[i] = (char)summa_base__lower((unsigned char)str[i]);
    }
    hrp_lo[sep] = '\0';

    size_t   d5_len = len - sep - 1u;
    uint8_t* d5     = (uint8_t*)malloc(d5_len);
    if (!d5) {
        return SUMMA_BASE_ERR_ALLOC;
    }
    for (size_t i = 0u; i < d5_len; ++i) {
        char        ch = (char)summa_base__lower((unsigned char)str[sep + 1u + i]);
        const char* p  = strchr(SUMMA_BASE__BECH32_CHARSET, ch);
        if (!p) {
            free(d5);
            return SUMMA_BASE_ERR_INVALID_CHAR;
        }
        d5[i] = (uint8_t)(p - SUMMA_BASE__BECH32_CHARSET);
    }
    uint32_t           polym = summa_base__bech32_hrp_polymod(hrp_lo, sep, d5, d5_len);
    SummaBech32Variant var;
    if (polym == 1u) {
        var = SUMMA_BECH32_ORIG;
    } else if (polym == 0x2bc830a3u) {
        var = SUMMA_BECH32_M;
    } else {
        free(d5);
        return SUMMA_BASE_ERR_CHECKSUM;
    }

    size_t payload_d5 = d5_len - 6u;
    summa_base__buf_init_empty(out_data);
    if (!out_data->data) {
        free(d5);
        return SUMMA_BASE_ERR_ALLOC;
    }
    uint32_t acc  = 0u;
    unsigned bits = 0u;
    for (size_t i = 0u; i < payload_d5; ++i) {
        acc = (acc << 5u) | d5[i];
        bits += 5u;
        while (bits >= 8u) {
            bits -= 8u;
            if (!summa_base__buf_push_b(out_data, (uint8_t)((acc >> bits) & 0xffu))) {
                summa_base_buffer_free(out_data);
                free(d5);
                return SUMMA_BASE_ERR_ALLOC;
            }
        }
    }
    free(d5);
    if (bits >= 5u || ((acc << (8u - bits)) & 0xffu) != 0u) {
        summa_base_buffer_free(out_data);
        return SUMMA_BASE_ERR_INVALID_PADDING;
    }
    if (out_hrp) {
        memcpy(out_hrp, hrp_lo, sep + 1u);
    }
    if (out_variant) {
        *out_variant = var;
    }
    return SUMMA_BASE_OK;
}

#endif /* SUMMA_BASE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_BASE_IMPLEMENTATION */
