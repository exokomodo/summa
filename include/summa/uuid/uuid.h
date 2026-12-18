#ifndef SUMMA_UUID_H
#define SUMMA_UUID_H

/*
 * summa/uuid/uuid.h — Zero-dependency C23 RFC 9562 UUID (v4, v5, monotonic v7)
 *                     and Crockford Base32 ULID library.
 *
 * Features:
 *   - RFC 9562 UUIDv4 (OS CSPRNG via summa/crypto)
 *   - RFC 9562 UUIDv5 (deterministic SHA-1 namespace hashing: DNS/URL/OID/X.500)
 *   - RFC 9562 UUIDv7 (48-bit Unix ms + monotonic 12-bit rand_a + 62-bit CSPRNG,
 *     both explicit deterministic generator state and thread-safe global clock)
 *   - Canonical lowercase, uppercase, compact 32-hex, and urn:uuid: codecs;
 *     strict parser supporting canonical, {braced}, urn:uuid:, and compact forms
 *   - 128-bit lexicographically sortable ULID (Crockford Base32 26-char codec,
 *     I/L->1 and O->0 aliases, 128-bit overflow check, monotonic 80-bit counter,
 *     and lossless UUID conversion)
 *
 * Single-file STB-style C23 library. Built on summa/crypto/crypto.h and
 * summa/time/time.h.
 *
 * Define SUMMA_UUID_IMPLEMENTATION in exactly one translation unit before
 * including this header. The linked binary must also compile
 * SUMMA_CRYPTO_IMPLEMENTATION and SUMMA_TIME_IMPLEMENTATION.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/crypto.h>
#include <summa/time/time.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_UUID_BYTE_LEN 16u
#define SUMMA_UUID_STR_LEN 36u
#define SUMMA_UUID_STR_BUF_SIZE 37u
#define SUMMA_UUID_COMPACT_LEN 32u
#define SUMMA_UUID_COMPACT_BUF_SIZE 33u
#define SUMMA_UUID_URN_LEN 45u
#define SUMMA_UUID_URN_BUF_SIZE 46u

#define SUMMA_ULID_BYTE_LEN 16u
#define SUMMA_ULID_STR_LEN 26u
#define SUMMA_ULID_STR_BUF_SIZE 27u

#define SUMMA_UUID_MAX_TS_MS INT64_C(0xFFFFFFFFFFFF)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaUuid {
    uint8_t bytes[16];
} SummaUuid;

typedef struct SummaUlid {
    uint8_t bytes[16];
} SummaUlid;

typedef enum SummaUuidVariant {
    SUMMA_UUID_VARIANT_NCS       = 0,
    SUMMA_UUID_VARIANT_RFC9562   = 1,
    SUMMA_UUID_VARIANT_MICROSOFT = 2,
    SUMMA_UUID_VARIANT_FUTURE    = 3,
} SummaUuidVariant;

typedef struct SummaUuidV7Gen {
    int64_t  last_ts_ms;
    uint16_t last_seq;
    bool     initialized;
} SummaUuidV7Gen;

typedef struct SummaUlidGen {
    int64_t last_ts_ms;
    uint8_t last_rand[10];
    bool    initialized;
} SummaUlidGen;

/* ── Standard RFC 9562 Constants ──────────────────────────────────────────── */

#define SUMMA_UUID_NIL ((SummaUuid){.bytes = {0}})

#define SUMMA_UUID_MAX            \
    ((SummaUuid){.bytes = {0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu, \
                           0xFFu}})

/* RFC 9562 Appendix B / Section 6.5 standard namespaces */
#define SUMMA_UUID_NS_DNS         \
    ((SummaUuid){.bytes = {0x6Bu, \
                           0xA7u, \
                           0xB8u, \
                           0x10u, \
                           0x9Du, \
                           0xADu, \
                           0x11u, \
                           0xD1u, \
                           0x80u, \
                           0xB4u, \
                           0x00u, \
                           0xC0u, \
                           0x4Fu, \
                           0xD4u, \
                           0x30u, \
                           0xC8u}})

#define SUMMA_UUID_NS_URL         \
    ((SummaUuid){.bytes = {0x6Bu, \
                           0xA7u, \
                           0xB8u, \
                           0x11u, \
                           0x9Du, \
                           0xADu, \
                           0x11u, \
                           0xD1u, \
                           0x80u, \
                           0xB4u, \
                           0x00u, \
                           0xC0u, \
                           0x4Fu, \
                           0xD4u, \
                           0x30u, \
                           0xC8u}})

#define SUMMA_UUID_NS_OID         \
    ((SummaUuid){.bytes = {0x6Bu, \
                           0xA7u, \
                           0xB8u, \
                           0x12u, \
                           0x9Du, \
                           0xADu, \
                           0x11u, \
                           0xD1u, \
                           0x80u, \
                           0xB4u, \
                           0x00u, \
                           0xC0u, \
                           0x4Fu, \
                           0xD4u, \
                           0x30u, \
                           0xC8u}})

#define SUMMA_UUID_NS_X500        \
    ((SummaUuid){.bytes = {0x6Bu, \
                           0xA7u, \
                           0xB8u, \
                           0x14u, \
                           0x9Du, \
                           0xADu, \
                           0x11u, \
                           0xD1u, \
                           0x80u, \
                           0xB4u, \
                           0x00u, \
                           0xC0u, \
                           0x4Fu, \
                           0xD4u, \
                           0x30u, \
                           0xC8u}})

/* ── UUID Generation API ──────────────────────────────────────────────────── */

bool summa_uuid_v4(SummaUuid* out);
bool summa_uuid_v5(SummaUuid ns, const void* name, size_t name_len, SummaUuid* out);

void summa_uuid_v7_gen_init(SummaUuidV7Gen* gen);
bool summa_uuid_v7_gen_next(SummaUuidV7Gen* gen, int64_t unix_ts_ms, SummaUuid* out);
bool summa_uuid_v7(SummaUuid* out);
bool summa_uuid_v7_at(int64_t unix_ts_ms, SummaUuid* out);

/* ── UUID Inspection & Comparison API ─────────────────────────────────────── */

uint8_t          summa_uuid_version(SummaUuid u);
SummaUuidVariant summa_uuid_variant(SummaUuid u);
bool             summa_uuid_v7_timestamp_ms(SummaUuid u, int64_t* out_unix_ms);
bool             summa_uuid_is_nil(SummaUuid u);
bool             summa_uuid_is_max(SummaUuid u);
int              summa_uuid_cmp(SummaUuid a, SummaUuid b);
bool             summa_uuid_eq(SummaUuid a, SummaUuid b);

/* ── UUID Formatting & Parsing API ────────────────────────────────────────── */

size_t summa_uuid_format(SummaUuid u, char* out, size_t out_cap);
size_t summa_uuid_format_upper(SummaUuid u, char* out, size_t out_cap);
size_t summa_uuid_format_compact(SummaUuid u, char* out, size_t out_cap);
size_t summa_uuid_format_urn(SummaUuid u, char* out, size_t out_cap);

bool summa_uuid_parse(const char* str, size_t len, SummaUuid* out);
bool summa_uuid_parse_cstr(const char* cstr, SummaUuid* out);

/* ── ULID API & UUID Interop ──────────────────────────────────────────────── */

void summa_ulid_gen_init(SummaUlidGen* gen);
bool summa_ulid_gen_next(SummaUlidGen* gen, int64_t unix_ts_ms, SummaUlid* out);
bool summa_ulid_new(SummaUlid* out);
bool summa_ulid_new_at(int64_t unix_ts_ms, SummaUlid* out);

int64_t summa_ulid_timestamp_ms(SummaUlid u);
int     summa_ulid_cmp(SummaUlid a, SummaUlid b);
bool    summa_ulid_eq(SummaUlid a, SummaUlid b);

size_t summa_ulid_format(SummaUlid u, char* out, size_t out_cap);
bool   summa_ulid_parse(const char* str, size_t len, SummaUlid* out);
bool   summa_ulid_parse_cstr(const char* cstr, SummaUlid* out);

SummaUuid summa_ulid_to_uuid(SummaUlid u);
SummaUlid summa_uuid_to_ulid(SummaUuid u);

#endif /* SUMMA_UUID_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_UUID_IMPLEMENTATION
#ifndef SUMMA_UUID_IMPLEMENTATION_ONCE
#define SUMMA_UUID_IMPLEMENTATION_ONCE

#include <pthread.h>
#include <string.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static void summa_uuid__store_be48(uint8_t dst[6], int64_t ts_ms) {
    uint64_t u = (uint64_t)ts_ms;
    dst[0]     = (uint8_t)((u >> 40u) & 0xFFu);
    dst[1]     = (uint8_t)((u >> 32u) & 0xFFu);
    dst[2]     = (uint8_t)((u >> 24u) & 0xFFu);
    dst[3]     = (uint8_t)((u >> 16u) & 0xFFu);
    dst[4]     = (uint8_t)((u >> 8u) & 0xFFu);
    dst[5]     = (uint8_t)(u & 0xFFu);
}

static int64_t summa_uuid__load_be48(const uint8_t src[6]) {
    uint64_t u = ((uint64_t)src[0] << 40u) | ((uint64_t)src[1] << 32u) | ((uint64_t)src[2] << 24u) |
                 ((uint64_t)src[3] << 16u) | ((uint64_t)src[4] << 8u) | (uint64_t)src[5];
    return (int64_t)u;
}

static void summa_uuid__store_be40(uint8_t dst[5], uint64_t v) {
    dst[0] = (uint8_t)((v >> 32u) & 0xFFu);
    dst[1] = (uint8_t)((v >> 24u) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16u) & 0xFFu);
    dst[3] = (uint8_t)((v >> 8u) & 0xFFu);
    dst[4] = (uint8_t)(v & 0xFFu);
}

static uint64_t summa_uuid__load_be40(const uint8_t src[5]) {
    return ((uint64_t)src[0] << 32u) | ((uint64_t)src[1] << 24u) | ((uint64_t)src[2] << 16u) |
           ((uint64_t)src[3] << 8u) | (uint64_t)src[4];
}

static void summa_uuid__set_ver_variant(uint8_t bytes[16], uint8_t version) {
    bytes[6] = (uint8_t)((bytes[6] & 0x0Fu) | (uint8_t)((version & 0x0Fu) << 4u));
    bytes[8] = (uint8_t)((bytes[8] & 0x3Fu) | 0x80u);
}

static void summa_uuid__v7_pack(int64_t ts_ms, uint16_t seq, const uint8_t rnd[10], SummaUuid* out) {
    summa_uuid__store_be48(out->bytes, ts_ms);
    out->bytes[6] = (uint8_t)(0x70u | (uint8_t)((seq >> 8u) & 0x0Fu));
    out->bytes[7] = (uint8_t)(seq & 0xFFu);
    out->bytes[8] = (uint8_t)(0x80u | (rnd[2] & 0x3Fu));
    memcpy(&out->bytes[9], &rnd[3], 7u);
}

static bool
summa_uuid__v7_gen_next_with_rnd(SummaUuidV7Gen* gen, int64_t unix_ts_ms, const uint8_t rnd[10], SummaUuid* out) {
    if (!gen || !out || unix_ts_ms < 0 || unix_ts_ms > SUMMA_UUID_MAX_TS_MS)
        return false;

    if (!gen->initialized || unix_ts_ms > gen->last_ts_ms) {
        gen->last_ts_ms = unix_ts_ms;
        /* Keep the top bit of rand_a clear on new timestamps for >= 2048 same-ms steps before rollover. */
        gen->last_seq    = (uint16_t)(((uint16_t)(rnd[0] & 0x07u) << 8u) | (uint16_t)rnd[1]);
        gen->initialized = true;
    } else {
        gen->last_seq++;
        if (gen->last_seq > 0x0FFFu) {
            if (gen->last_ts_ms >= SUMMA_UUID_MAX_TS_MS)
                return false;
            gen->last_ts_ms++;
            gen->last_seq = 0u;
        }
    }

    summa_uuid__v7_pack(gen->last_ts_ms, gen->last_seq, rnd, out);
    return true;
}

static bool
summa_ulid__gen_next_with_rnd(SummaUlidGen* gen, int64_t unix_ts_ms, const uint8_t rnd[10], SummaUlid* out) {
    if (!gen || !out || unix_ts_ms < 0 || unix_ts_ms > SUMMA_UUID_MAX_TS_MS)
        return false;

    if (!gen->initialized || unix_ts_ms > gen->last_ts_ms) {
        gen->last_ts_ms = unix_ts_ms;
        memcpy(gen->last_rand, rnd, 10u);
        gen->initialized = true;
    } else {
        bool carry = true;
        for (size_t i = 10u; i-- > 0u && carry;) {
            if (gen->last_rand[i] < 0xFFu) {
                gen->last_rand[i]++;
                carry = false;
            } else {
                gen->last_rand[i] = 0u;
            }
        }
        if (carry) {
            if (gen->last_ts_ms >= SUMMA_UUID_MAX_TS_MS)
                return false;
            gen->last_ts_ms++;
        }
    }

    summa_uuid__store_be48(out->bytes, gen->last_ts_ms);
    memcpy(&out->bytes[6], gen->last_rand, 10u);
    return true;
}

static int summa_uuid__hex_val(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

static bool summa_uuid__parse_hex_pair(char hi, char lo, uint8_t* out_byte) {
    int h = summa_uuid__hex_val(hi);
    int l = summa_uuid__hex_val(lo);
    if (h < 0 || l < 0)
        return false;
    *out_byte = (uint8_t)(((unsigned)h << 4u) | (unsigned)l);
    return true;
}

static size_t summa_uuid__write_hex(const uint8_t bytes[16], char* out, bool upper, bool hyphenated) {
    static const char HEX_LOWER[] = "0123456789abcdef";
    static const char HEX_UPPER[] = "0123456789ABCDEF";
    const char*       hex         = upper ? HEX_UPPER : HEX_LOWER;
    size_t            pos         = 0u;

    for (size_t i = 0u; i < 16u; ++i) {
        if (hyphenated && (i == 4u || i == 6u || i == 8u || i == 10u))
            out[pos++] = '-';
        out[pos++] = hex[(bytes[i] >> 4u) & 0x0Fu];
        out[pos++] = hex[bytes[i] & 0x0Fu];
    }
    out[pos] = '\0';
    return pos;
}

static bool summa_uuid__parse_canonical_36(const char* s, SummaUuid* out) {
    if (s[8] != '-' || s[13] != '-' || s[18] != '-' || s[23] != '-')
        return false;

    size_t byte_idx = 0u;
    for (size_t i = 0u; i < 36u;) {
        if (i == 8u || i == 13u || i == 18u || i == 23u) {
            i++;
            continue;
        }
        if (!summa_uuid__parse_hex_pair(s[i], s[i + 1u], &out->bytes[byte_idx++]))
            return false;
        i += 2u;
    }
    return byte_idx == 16u;
}

static bool summa_uuid__ascii_ieq(const char* a, const char* b, size_t n) {
    for (size_t i = 0u; i < n; ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb + ('a' - 'A'));
        if (ca != cb)
            return false;
    }
    return true;
}

static int summa_ulid__crockford_val(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'z')
        ch = (char)(ch - ('a' - 'A'));
    switch (ch) {
    case 'A':
    case 'B':
    case 'C':
    case 'D':
    case 'E':
    case 'F':
    case 'G':
    case 'H':
        return 10 + (ch - 'A');
    case 'I':
    case 'L':
        return 1;
    case 'O':
        return 0;
    case 'J':
    case 'K':
        return 18 + (ch - 'J');
    case 'M':
    case 'N':
        return 20 + (ch - 'M');
    case 'P':
    case 'Q':
    case 'R':
    case 'S':
    case 'T':
        return 22 + (ch - 'P');
    case 'V':
    case 'W':
    case 'X':
    case 'Y':
    case 'Z':
        return 27 + (ch - 'V');
    default:
        return -1;
    }
}

/* ── Global Monotonic Generator State ─────────────────────────────────────── */

static pthread_mutex_t g_summa_uuid_v7_mu  = PTHREAD_MUTEX_INITIALIZER;
static SummaUuidV7Gen  g_summa_uuid_v7_gen = {0};

static pthread_mutex_t g_summa_ulid_mu  = PTHREAD_MUTEX_INITIALIZER;
static SummaUlidGen    g_summa_ulid_gen = {0};

/* ── UUID Generation ──────────────────────────────────────────────────────── */

bool summa_uuid_v4(SummaUuid* out) {
    if (!out)
        return false;
    if (!summa_crypto_random_bytes(out->bytes, sizeof(out->bytes)))
        return false;
    summa_uuid__set_ver_variant(out->bytes, 4u);
    return true;
}

bool summa_uuid_v5(SummaUuid ns, const void* name, size_t name_len, SummaUuid* out) {
    if (!out || (!name && name_len > 0u))
        return false;

    uint8_t      digest[SUMMA_CRYPTO_SHA1_DIGEST_SIZE];
    SummaSha1Ctx ctx;
    summa_sha1_init(&ctx);
    summa_sha1_update(&ctx, ns.bytes, sizeof(ns.bytes));
    if (name_len > 0u)
        summa_sha1_update(&ctx, name, name_len);
    summa_sha1_final(&ctx, digest);

    memcpy(out->bytes, digest, sizeof(out->bytes));
    summa_crypto_wipe(digest, sizeof(digest));
    summa_uuid__set_ver_variant(out->bytes, 5u);
    return true;
}

void summa_uuid_v7_gen_init(SummaUuidV7Gen* gen) {
    if (!gen)
        return;
    memset(gen, 0, sizeof(*gen));
}

bool summa_uuid_v7_gen_next(SummaUuidV7Gen* gen, int64_t unix_ts_ms, SummaUuid* out) {
    if (!gen || !out || unix_ts_ms < 0 || unix_ts_ms > SUMMA_UUID_MAX_TS_MS)
        return false;

    uint8_t rnd[10];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;
    return summa_uuid__v7_gen_next_with_rnd(gen, unix_ts_ms, rnd, out);
}

bool summa_uuid_v7(SummaUuid* out) {
    if (!out)
        return false;

    uint8_t rnd[10];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;

    pthread_mutex_lock(&g_summa_uuid_v7_mu);
    int64_t now_ms = summa_time_now_ms();
    if (now_ms < 0)
        now_ms = 0;
    else if (now_ms > SUMMA_UUID_MAX_TS_MS)
        now_ms = SUMMA_UUID_MAX_TS_MS;
    bool ok = summa_uuid__v7_gen_next_with_rnd(&g_summa_uuid_v7_gen, now_ms, rnd, out);
    pthread_mutex_unlock(&g_summa_uuid_v7_mu);
    return ok;
}

bool summa_uuid_v7_at(int64_t unix_ts_ms, SummaUuid* out) {
    if (!out || unix_ts_ms < 0 || unix_ts_ms > SUMMA_UUID_MAX_TS_MS)
        return false;

    uint8_t rnd[10];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;

    uint16_t seq = (uint16_t)(((uint16_t)(rnd[0] & 0x0Fu) << 8u) | (uint16_t)rnd[1]);
    summa_uuid__v7_pack(unix_ts_ms, seq, rnd, out);
    return true;
}

/* ── UUID Inspection & Comparison ─────────────────────────────────────────── */

uint8_t summa_uuid_version(SummaUuid u) {
    return (uint8_t)((u.bytes[6] >> 4u) & 0x0Fu);
}

SummaUuidVariant summa_uuid_variant(SummaUuid u) {
    uint8_t b = u.bytes[8];
    if ((b & 0x80u) == 0u)
        return SUMMA_UUID_VARIANT_NCS;
    if ((b & 0xC0u) == 0x80u)
        return SUMMA_UUID_VARIANT_RFC9562;
    if ((b & 0xE0u) == 0xC0u)
        return SUMMA_UUID_VARIANT_MICROSOFT;
    return SUMMA_UUID_VARIANT_FUTURE;
}

bool summa_uuid_v7_timestamp_ms(SummaUuid u, int64_t* out_unix_ms) {
    if (!out_unix_ms)
        return false;
    if (summa_uuid_version(u) != 7u || summa_uuid_variant(u) != SUMMA_UUID_VARIANT_RFC9562)
        return false;
    *out_unix_ms = summa_uuid__load_be48(u.bytes);
    return true;
}

bool summa_uuid_is_nil(SummaUuid u) {
    for (size_t i = 0u; i < 16u; ++i) {
        if (u.bytes[i] != 0u)
            return false;
    }
    return true;
}

bool summa_uuid_is_max(SummaUuid u) {
    for (size_t i = 0u; i < 16u; ++i) {
        if (u.bytes[i] != 0xFFu)
            return false;
    }
    return true;
}

int summa_uuid_cmp(SummaUuid a, SummaUuid b) {
    int c = memcmp(a.bytes, b.bytes, 16u);
    return (c > 0) - (c < 0);
}

bool summa_uuid_eq(SummaUuid a, SummaUuid b) {
    return memcmp(a.bytes, b.bytes, 16u) == 0;
}

/* ── UUID Formatting & Parsing ────────────────────────────────────────────── */

size_t summa_uuid_format(SummaUuid u, char* out, size_t out_cap) {
    if (!out || out_cap < SUMMA_UUID_STR_BUF_SIZE)
        return 0u;
    return summa_uuid__write_hex(u.bytes, out, false, true);
}

size_t summa_uuid_format_upper(SummaUuid u, char* out, size_t out_cap) {
    if (!out || out_cap < SUMMA_UUID_STR_BUF_SIZE)
        return 0u;
    return summa_uuid__write_hex(u.bytes, out, true, true);
}

size_t summa_uuid_format_compact(SummaUuid u, char* out, size_t out_cap) {
    if (!out || out_cap < SUMMA_UUID_COMPACT_BUF_SIZE)
        return 0u;
    return summa_uuid__write_hex(u.bytes, out, false, false);
}

size_t summa_uuid_format_urn(SummaUuid u, char* out, size_t out_cap) {
    if (!out || out_cap < SUMMA_UUID_URN_BUF_SIZE)
        return 0u;
    memcpy(out, "urn:uuid:", 9u);
    summa_uuid__write_hex(u.bytes, out + 9u, false, true);
    return SUMMA_UUID_URN_LEN;
}

bool summa_uuid_parse(const char* str, size_t len, SummaUuid* out) {
    if (!str || !out)
        return false;

    if (len == SUMMA_UUID_COMPACT_LEN) {
        SummaUuid tmp = {0};
        for (size_t i = 0u; i < 16u; ++i) {
            if (!summa_uuid__parse_hex_pair(str[i * 2u], str[i * 2u + 1u], &tmp.bytes[i]))
                return false;
        }
        *out = tmp;
        return true;
    }

    if (len == SUMMA_UUID_STR_LEN + 2u) {
        if (str[0] != '{' || str[SUMMA_UUID_STR_LEN + 1u] != '}')
            return false;
        str++;
        len = SUMMA_UUID_STR_LEN;
    } else if (len == SUMMA_UUID_URN_LEN) {
        if (!summa_uuid__ascii_ieq(str, "urn:uuid:", 9u))
            return false;
        str += 9u;
        len = SUMMA_UUID_STR_LEN;
    }

    if (len != SUMMA_UUID_STR_LEN)
        return false;

    SummaUuid tmp = {0};
    if (!summa_uuid__parse_canonical_36(str, &tmp))
        return false;
    *out = tmp;
    return true;
}

bool summa_uuid_parse_cstr(const char* cstr, SummaUuid* out) {
    if (!cstr || !out)
        return false;
    return summa_uuid_parse(cstr, strlen(cstr), out);
}

/* ── ULID Implementation & UUID Interop ───────────────────────────────────── */

void summa_ulid_gen_init(SummaUlidGen* gen) {
    if (!gen)
        return;
    memset(gen, 0, sizeof(*gen));
}

bool summa_ulid_gen_next(SummaUlidGen* gen, int64_t unix_ts_ms, SummaUlid* out) {
    if (!gen || !out || unix_ts_ms < 0 || unix_ts_ms > SUMMA_UUID_MAX_TS_MS)
        return false;

    uint8_t rnd[10];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;
    return summa_ulid__gen_next_with_rnd(gen, unix_ts_ms, rnd, out);
}

bool summa_ulid_new(SummaUlid* out) {
    if (!out)
        return false;

    uint8_t rnd[10];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;

    pthread_mutex_lock(&g_summa_ulid_mu);
    int64_t now_ms = summa_time_now_ms();
    if (now_ms < 0)
        now_ms = 0;
    else if (now_ms > SUMMA_UUID_MAX_TS_MS)
        now_ms = SUMMA_UUID_MAX_TS_MS;
    bool ok = summa_ulid__gen_next_with_rnd(&g_summa_ulid_gen, now_ms, rnd, out);
    pthread_mutex_unlock(&g_summa_ulid_mu);
    return ok;
}

bool summa_ulid_new_at(int64_t unix_ts_ms, SummaUlid* out) {
    if (!out || unix_ts_ms < 0 || unix_ts_ms > SUMMA_UUID_MAX_TS_MS)
        return false;

    uint8_t rnd[10];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;

    summa_uuid__store_be48(out->bytes, unix_ts_ms);
    memcpy(&out->bytes[6], rnd, 10u);
    return true;
}

int64_t summa_ulid_timestamp_ms(SummaUlid u) {
    return summa_uuid__load_be48(u.bytes);
}

int summa_ulid_cmp(SummaUlid a, SummaUlid b) {
    int c = memcmp(a.bytes, b.bytes, 16u);
    return (c > 0) - (c < 0);
}

bool summa_ulid_eq(SummaUlid a, SummaUlid b) {
    return memcmp(a.bytes, b.bytes, 16u) == 0;
}

size_t summa_ulid_format(SummaUlid u, char* out, size_t out_cap) {
    static const char CROCKFORD[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    if (!out || out_cap < SUMMA_ULID_STR_BUF_SIZE)
        return 0u;

    uint64_t ts = (uint64_t)summa_uuid__load_be48(u.bytes);
    uint64_t r0 = summa_uuid__load_be40(&u.bytes[6]);
    uint64_t r1 = summa_uuid__load_be40(&u.bytes[11]);

    for (size_t i = 0u; i < 10u; ++i)
        out[i] = CROCKFORD[(ts >> (45u - 5u * i)) & 0x1Fu];
    for (size_t i = 0u; i < 8u; ++i)
        out[10u + i] = CROCKFORD[(r0 >> (35u - 5u * i)) & 0x1Fu];
    for (size_t i = 0u; i < 8u; ++i)
        out[18u + i] = CROCKFORD[(r1 >> (35u - 5u * i)) & 0x1Fu];

    out[SUMMA_ULID_STR_LEN] = '\0';
    return SUMMA_ULID_STR_LEN;
}

bool summa_ulid_parse(const char* str, size_t len, SummaUlid* out) {
    if (!str || !out || len != SUMMA_ULID_STR_LEN)
        return false;

    uint8_t d[SUMMA_ULID_STR_LEN];
    for (size_t i = 0u; i < SUMMA_ULID_STR_LEN; ++i) {
        int v = summa_ulid__crockford_val(str[i]);
        if (v < 0)
            return false;
        d[i] = (uint8_t)v;
    }

    /* Largest valid 128-bit ULID is 7ZZZZZZZZZZZZZZZZZZZZZZZZZ (char 0 <= 7). */
    if (d[0] > 7u)
        return false;

    uint64_t ts = 0u;
    for (size_t i = 0u; i < 10u; ++i)
        ts = (ts << 5u) | (uint64_t)d[i];

    uint64_t r0 = 0u;
    for (size_t i = 0u; i < 8u; ++i)
        r0 = (r0 << 5u) | (uint64_t)d[10u + i];

    uint64_t r1 = 0u;
    for (size_t i = 0u; i < 8u; ++i)
        r1 = (r1 << 5u) | (uint64_t)d[18u + i];

    summa_uuid__store_be48(out->bytes, (int64_t)ts);
    summa_uuid__store_be40(&out->bytes[6], r0);
    summa_uuid__store_be40(&out->bytes[11], r1);
    return true;
}

bool summa_ulid_parse_cstr(const char* cstr, SummaUlid* out) {
    if (!cstr || !out)
        return false;
    return summa_ulid_parse(cstr, strlen(cstr), out);
}

SummaUuid summa_ulid_to_uuid(SummaUlid u) {
    SummaUuid out;
    memcpy(out.bytes, u.bytes, 16u);
    return out;
}

SummaUlid summa_uuid_to_ulid(SummaUuid u) {
    SummaUlid out;
    memcpy(out.bytes, u.bytes, 16u);
    return out;
}

#endif /* SUMMA_UUID_IMPLEMENTATION_ONCE */
#endif /* SUMMA_UUID_IMPLEMENTATION */
