#ifndef SUMMA_OTP_H
#define SUMMA_OTP_H

/*
 * summa/otp/otp.h — zero-dependency RFC 4226 HOTP & RFC 6238 TOTP library.
 *
 * Layered directly on <summa/crypto/crypto.h>. Includes:
 *   - RFC 4226 HOTP (HMAC-SHA1/256/512, 6..9 digits, constant-time lookahead)
 *   - RFC 6238 TOTP (constant-time +/- skew verification, remaining seconds)
 *   - RFC 4648 Base32 secret encoder/decoder (padded/unpadded, case-insensitive)
 *   - otpauth:// URI parser & builder with secret wiping on free
 *
 * Zero external dependencies. No <math.h>. C23.
 * Define SUMMA_CRYPTO_IMPLEMENTATION and SUMMA_OTP_IMPLEMENTATION in one
 * translation unit before including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/crypto.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaOtpStatus {
    SUMMA_OTP_OK = 0,
    SUMMA_OTP_ERR_INVALID_ARG,
    SUMMA_OTP_ERR_INVALID_SECRET,
    SUMMA_OTP_ERR_INVALID_DIGITS,
    SUMMA_OTP_ERR_INVALID_URI,
    SUMMA_OTP_ERR_BUFFER_TOO_SMALL,
    SUMMA_OTP_ERR_OUT_OF_MEMORY,
} SummaOtpStatus;

typedef enum SummaOtpAlg {
    SUMMA_OTP_SHA1   = 0,
    SUMMA_OTP_SHA256 = 1,
    SUMMA_OTP_SHA512 = 2,
} SummaOtpAlg;

typedef enum SummaOtpKind {
    SUMMA_OTP_TOTP = 0,
    SUMMA_OTP_HOTP = 1,
} SummaOtpKind;

typedef struct SummaOtpUri {
    SummaOtpKind kind;
    char*        label;
    char*        issuer;
    char*        account;
    uint8_t*     secret;
    size_t       secret_len;
    SummaOtpAlg  alg;
    uint32_t     digits;
    uint32_t     period;
    uint64_t     counter;
    bool         has_counter;
} SummaOtpUri;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_otp_status_str(SummaOtpStatus status);
const char* summa_otp_alg_name(SummaOtpAlg alg);
bool        summa_otp_alg_parse(const char* name, SummaOtpAlg* out);

/* HOTP (RFC 4226) */
SummaOtpStatus summa_otp_hotp_u32(
    const uint8_t* secret, size_t secret_len, uint64_t counter, SummaOtpAlg alg, uint32_t digits, uint32_t* out_code);
SummaOtpStatus summa_otp_hotp_str(const uint8_t* secret,
                                  size_t         secret_len,
                                  uint64_t       counter,
                                  SummaOtpAlg    alg,
                                  uint32_t       digits,
                                  char*          out_buf,
                                  size_t         out_cap);
SummaOtpStatus summa_otp_hotp_verify(const uint8_t* secret,
                                     size_t         secret_len,
                                     uint64_t       counter,
                                     uint64_t       lookahead,
                                     SummaOtpAlg    alg,
                                     uint32_t       digits,
                                     const char*    code,
                                     bool*          out_valid,
                                     uint64_t*      out_matched_counter);

/* TOTP (RFC 6238) */
SummaOtpStatus summa_otp_totp_u32(const uint8_t* secret,
                                  size_t         secret_len,
                                  int64_t        unix_time,
                                  int64_t        t0,
                                  uint32_t       period,
                                  SummaOtpAlg    alg,
                                  uint32_t       digits,
                                  uint32_t*      out_code);
SummaOtpStatus summa_otp_totp_str(const uint8_t* secret,
                                  size_t         secret_len,
                                  int64_t        unix_time,
                                  int64_t        t0,
                                  uint32_t       period,
                                  SummaOtpAlg    alg,
                                  uint32_t       digits,
                                  char*          out_buf,
                                  size_t         out_cap);
SummaOtpStatus summa_otp_totp_verify(const uint8_t* secret,
                                     size_t         secret_len,
                                     int64_t        unix_time,
                                     int64_t        t0,
                                     uint32_t       period,
                                     uint32_t       skew_steps,
                                     SummaOtpAlg    alg,
                                     uint32_t       digits,
                                     const char*    code,
                                     bool*          out_valid,
                                     int64_t*       out_matched_step_offset);
uint32_t       summa_otp_totp_remaining(int64_t unix_time, int64_t t0, uint32_t period);

/* Base32 secret codec (RFC 4648) */
SummaOtpStatus summa_otp_secret_encode_base32(
    const uint8_t* secret, size_t secret_len, bool pad, char* out_buf, size_t out_cap, size_t* out_len);
SummaOtpStatus
summa_otp_secret_decode_base32(const char* b32, size_t b32_len, uint8_t* out_buf, size_t out_cap, size_t* out_len);

/* otpauth:// URI parser & builder */
void           summa_otp_uri_init(SummaOtpUri* uri);
void           summa_otp_uri_free(SummaOtpUri* uri);
SummaOtpStatus summa_otp_uri_parse(const char* str, size_t len, SummaOtpUri* out);
SummaOtpStatus summa_otp_uri_build(const SummaOtpUri* uri, char** out_uri, size_t* out_len);

#endif /* SUMMA_OTP_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_OTP_IMPLEMENTATION
#ifndef SUMMA_OTP_IMPLEMENTATION_ONCE
#define SUMMA_OTP_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Status & Algorithm Helpers ───────────────────────────────────────────── */

const char* summa_otp_status_str(SummaOtpStatus status) {
    switch (status) {
    case SUMMA_OTP_OK:
        return "ok";
    case SUMMA_OTP_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_OTP_ERR_INVALID_SECRET:
        return "invalid secret";
    case SUMMA_OTP_ERR_INVALID_DIGITS:
        return "digits must be between 6 and 9";
    case SUMMA_OTP_ERR_INVALID_URI:
        return "invalid otpauth URI";
    case SUMMA_OTP_ERR_BUFFER_TOO_SMALL:
        return "output buffer too small";
    case SUMMA_OTP_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

const char* summa_otp_alg_name(SummaOtpAlg alg) {
    switch (alg) {
    case SUMMA_OTP_SHA1:
        return "SHA1";
    case SUMMA_OTP_SHA256:
        return "SHA256";
    case SUMMA_OTP_SHA512:
        return "SHA512";
    }
    return "SHA1";
}

static char summa_otp__ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static bool summa_otp__ieq(const char* a, const char* b) {
    while (*a && *b) {
        if (summa_otp__ascii_lower(*a) != summa_otp__ascii_lower(*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool summa_otp_alg_parse(const char* name, SummaOtpAlg* out) {
    if (!name || !out) {
        return false;
    }
    if (summa_otp__ieq(name, "sha1") || summa_otp__ieq(name, "sha-1")) {
        *out = SUMMA_OTP_SHA1;
        return true;
    }
    if (summa_otp__ieq(name, "sha256") || summa_otp__ieq(name, "sha-256")) {
        *out = SUMMA_OTP_SHA256;
        return true;
    }
    if (summa_otp__ieq(name, "sha512") || summa_otp__ieq(name, "sha-512")) {
        *out = SUMMA_OTP_SHA512;
        return true;
    }
    return false;
}

/* ── HMAC-SHA1 Helper (on summa_sha1_*) ───────────────────────────────────── */

static void
summa_otp__hmac_sha1(const uint8_t* key, size_t key_len, const uint8_t* msg, size_t msg_len, uint8_t out_mac[20]) {
    uint8_t key_block[64];
    uint8_t ipad[64];
    uint8_t opad[64];
    uint8_t inner[20];
    memset(key_block, 0, sizeof(key_block));
    if (key_len > 64u) {
        summa_sha1(key, key_len, key_block);
    } else if (key_len > 0u) {
        memcpy(key_block, key, key_len);
    }
    for (size_t i = 0u; i < 64u; ++i) {
        ipad[i] = (uint8_t)(key_block[i] ^ 0x36u);
        opad[i] = (uint8_t)(key_block[i] ^ 0x5cu);
    }
    SummaSha1Ctx ctx;
    summa_sha1_init(&ctx);
    summa_sha1_update(&ctx, ipad, 64u);
    summa_sha1_update(&ctx, msg, msg_len);
    summa_sha1_final(&ctx, inner);

    summa_sha1_init(&ctx);
    summa_sha1_update(&ctx, opad, 64u);
    summa_sha1_update(&ctx, inner, 20u);
    summa_sha1_final(&ctx, out_mac);

    summa_crypto_wipe(key_block, sizeof(key_block));
    summa_crypto_wipe(ipad, sizeof(ipad));
    summa_crypto_wipe(opad, sizeof(opad));
    summa_crypto_wipe(inner, sizeof(inner));
    summa_crypto_wipe(&ctx, sizeof(ctx));
}

/* ── HOTP (RFC 4226) ──────────────────────────────────────────────────────── */

static bool summa_otp__all_digits(const char* s, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
    }
    return true;
}

static void summa_otp__format_digits(uint32_t code, uint32_t digits, char* out_buf) {
    for (uint32_t i = digits; i > 0u; --i) {
        out_buf[i - 1u] = (char)('0' + (code % 10u));
        code /= 10u;
    }
    out_buf[digits] = '\0';
}

SummaOtpStatus summa_otp_hotp_u32(
    const uint8_t* secret, size_t secret_len, uint64_t counter, SummaOtpAlg alg, uint32_t digits, uint32_t* out_code) {
    if (!out_code) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    if (!secret || secret_len == 0u) {
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (digits < 6u || digits > 9u) {
        return SUMMA_OTP_ERR_INVALID_DIGITS;
    }

    uint8_t msg[8] = {
        (uint8_t)(counter >> 56),
        (uint8_t)((counter >> 48) & 0xffu),
        (uint8_t)((counter >> 40) & 0xffu),
        (uint8_t)((counter >> 32) & 0xffu),
        (uint8_t)((counter >> 24) & 0xffu),
        (uint8_t)((counter >> 16) & 0xffu),
        (uint8_t)((counter >> 8) & 0xffu),
        (uint8_t)(counter & 0xffu),
    };
    uint8_t digest[64];
    size_t  dlen = 0u;
    switch (alg) {
    case SUMMA_OTP_SHA1:
        summa_otp__hmac_sha1(secret, secret_len, msg, sizeof(msg), digest);
        dlen = 20u;
        break;
    case SUMMA_OTP_SHA256:
        summa_hmac_sha256(secret, secret_len, msg, sizeof(msg), digest);
        dlen = 32u;
        break;
    case SUMMA_OTP_SHA512:
        summa_hmac_sha512(secret, secret_len, msg, sizeof(msg), digest);
        dlen = 64u;
        break;
    default:
        return SUMMA_OTP_ERR_INVALID_ARG;
    }

    size_t   off = (size_t)(digest[dlen - 1u] & 0x0fu);
    uint32_t bin = (((uint32_t)(digest[off] & 0x7fu)) << 24) | (((uint32_t)digest[off + 1u]) << 16) |
                   (((uint32_t)digest[off + 2u]) << 8) | ((uint32_t)digest[off + 3u]);
    summa_crypto_wipe(digest, sizeof(digest));

    static const uint32_t POW10[4] = {1000000u, 10000000u, 100000000u, 1000000000u};
    *out_code                      = bin % POW10[digits - 6u];
    return SUMMA_OTP_OK;
}

SummaOtpStatus summa_otp_hotp_str(const uint8_t* secret,
                                  size_t         secret_len,
                                  uint64_t       counter,
                                  SummaOtpAlg    alg,
                                  uint32_t       digits,
                                  char*          out_buf,
                                  size_t         out_cap) {
    if (!out_buf) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    if (digits < 6u || digits > 9u) {
        return SUMMA_OTP_ERR_INVALID_DIGITS;
    }
    if (out_cap < (size_t)digits + 1u) {
        return SUMMA_OTP_ERR_BUFFER_TOO_SMALL;
    }
    uint32_t       code = 0u;
    SummaOtpStatus st   = summa_otp_hotp_u32(secret, secret_len, counter, alg, digits, &code);
    if (st != SUMMA_OTP_OK) {
        return st;
    }
    summa_otp__format_digits(code, digits, out_buf);
    return SUMMA_OTP_OK;
}

SummaOtpStatus summa_otp_hotp_verify(const uint8_t* secret,
                                     size_t         secret_len,
                                     uint64_t       counter,
                                     uint64_t       lookahead,
                                     SummaOtpAlg    alg,
                                     uint32_t       digits,
                                     const char*    code,
                                     bool*          out_valid,
                                     uint64_t*      out_matched_counter) {
    if (!out_valid || !code) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    *out_valid = false;
    if (!secret || secret_len == 0u) {
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (digits < 6u || digits > 9u) {
        return SUMMA_OTP_ERR_INVALID_DIGITS;
    }
    if (strlen(code) != (size_t)digits || !summa_otp__all_digits(code, (size_t)digits)) {
        return SUMMA_OTP_OK;
    }

    bool     found   = false;
    uint64_t matched = 0u;
    char     cand[16];
    for (uint64_t off = 0u; off <= lookahead; ++off) {
        uint64_t       c  = counter + off;
        SummaOtpStatus st = summa_otp_hotp_str(secret, secret_len, c, alg, digits, cand, sizeof(cand));
        if (st != SUMMA_OTP_OK) {
            summa_crypto_wipe(cand, sizeof(cand));
            return st;
        }
        bool eq = summa_crypto_ct_eq(cand, code, (size_t)digits);
        if (eq && !found) {
            found   = true;
            matched = c;
        }
        if (off == UINT64_MAX - counter || off == UINT64_MAX) {
            break;
        }
    }
    summa_crypto_wipe(cand, sizeof(cand));
    *out_valid = found;
    if (found && out_matched_counter) {
        *out_matched_counter = matched;
    }
    return SUMMA_OTP_OK;
}

/* ── TOTP (RFC 6238) ──────────────────────────────────────────────────────── */

SummaOtpStatus summa_otp_totp_u32(const uint8_t* secret,
                                  size_t         secret_len,
                                  int64_t        unix_time,
                                  int64_t        t0,
                                  uint32_t       period,
                                  SummaOtpAlg    alg,
                                  uint32_t       digits,
                                  uint32_t*      out_code) {
    if (period == 0u || unix_time < t0) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    uint64_t step = (uint64_t)(unix_time - t0) / (uint64_t)period;
    return summa_otp_hotp_u32(secret, secret_len, step, alg, digits, out_code);
}

SummaOtpStatus summa_otp_totp_str(const uint8_t* secret,
                                  size_t         secret_len,
                                  int64_t        unix_time,
                                  int64_t        t0,
                                  uint32_t       period,
                                  SummaOtpAlg    alg,
                                  uint32_t       digits,
                                  char*          out_buf,
                                  size_t         out_cap) {
    if (period == 0u || unix_time < t0) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    uint64_t step = (uint64_t)(unix_time - t0) / (uint64_t)period;
    return summa_otp_hotp_str(secret, secret_len, step, alg, digits, out_buf, out_cap);
}

SummaOtpStatus summa_otp_totp_verify(const uint8_t* secret,
                                     size_t         secret_len,
                                     int64_t        unix_time,
                                     int64_t        t0,
                                     uint32_t       period,
                                     uint32_t       skew_steps,
                                     SummaOtpAlg    alg,
                                     uint32_t       digits,
                                     const char*    code,
                                     bool*          out_valid,
                                     int64_t*       out_matched_step_offset) {
    if (!out_valid || !code || period == 0u || unix_time < t0) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    *out_valid = false;
    if (!secret || secret_len == 0u) {
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (digits < 6u || digits > 9u) {
        return SUMMA_OTP_ERR_INVALID_DIGITS;
    }
    if (strlen(code) != (size_t)digits || !summa_otp__all_digits(code, (size_t)digits)) {
        return SUMMA_OTP_OK;
    }

    uint64_t base_step = (uint64_t)(unix_time - t0) / (uint64_t)period;
    int64_t  lo        = -(int64_t)skew_steps;
    int64_t  hi        = (int64_t)skew_steps;
    bool     found     = false;
    int64_t  best_d    = 0;
    uint64_t best_abs  = UINT64_MAX;
    char     cand[16];

    for (int64_t d = lo; d <= hi; ++d) {
        uint64_t step = 0u;
        if (d < 0) {
            uint64_t back = (uint64_t)(-d);
            if (back > base_step) {
                continue;
            }
            step = base_step - back;
        } else {
            uint64_t fwd = (uint64_t)d;
            if (fwd > UINT64_MAX - base_step) {
                continue;
            }
            step = base_step + fwd;
        }
        SummaOtpStatus st = summa_otp_hotp_str(secret, secret_len, step, alg, digits, cand, sizeof(cand));
        if (st != SUMMA_OTP_OK) {
            summa_crypto_wipe(cand, sizeof(cand));
            return st;
        }
        bool     eq    = summa_crypto_ct_eq(cand, code, (size_t)digits);
        uint64_t abs_d = d < 0 ? (uint64_t)(-d) : (uint64_t)d;
        if (eq && (!found || abs_d < best_abs || (abs_d == best_abs && d < best_d))) {
            found    = true;
            best_d   = d;
            best_abs = abs_d;
        }
    }
    summa_crypto_wipe(cand, sizeof(cand));
    *out_valid = found;
    if (found && out_matched_step_offset) {
        *out_matched_step_offset = best_d;
    }
    return SUMMA_OTP_OK;
}

uint32_t summa_otp_totp_remaining(int64_t unix_time, int64_t t0, uint32_t period) {
    if (period == 0u || unix_time < t0) {
        return 0u;
    }
    uint64_t rem = (uint64_t)(unix_time - t0) % (uint64_t)period;
    return period - (uint32_t)rem;
}

/* ── RFC 4648 Base32 Secret Codec ─────────────────────────────────────────── */

static int summa_otp__b32_val(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a';
    }
    if (c >= '2' && c <= '7') {
        return 26 + (c - '2');
    }
    return -1;
}

SummaOtpStatus summa_otp_secret_encode_base32(
    const uint8_t* secret, size_t secret_len, bool pad, char* out_buf, size_t out_cap, size_t* out_len) {
    static const char ALPH[33] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    if (secret_len > 0u && !secret) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    size_t groups = (secret_len + 4u) / 5u;
    size_t raw    = (secret_len * 8u + 4u) / 5u;
    size_t needed = pad ? (groups * 8u) : raw;
    if (out_len) {
        *out_len = needed;
    }
    if (!out_buf || out_cap < needed + 1u) {
        return SUMMA_OTP_ERR_BUFFER_TOO_SMALL;
    }

    size_t   pos  = 0u;
    uint32_t acc  = 0u;
    int      bits = 0;
    for (size_t i = 0u; i < secret_len; ++i) {
        acc = (acc << 8) | secret[i];
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out_buf[pos++] = ALPH[(acc >> bits) & 0x1fu];
        }
    }
    if (bits > 0) {
        out_buf[pos++] = ALPH[(acc << (5 - bits)) & 0x1fu];
    }
    if (pad) {
        while (pos < needed) {
            out_buf[pos++] = '=';
        }
    }
    out_buf[pos] = '\0';
    return SUMMA_OTP_OK;
}

SummaOtpStatus
summa_otp_secret_decode_base32(const char* b32, size_t b32_len, uint8_t* out_buf, size_t out_cap, size_t* out_len) {
    if (b32_len > 0u && !b32) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    size_t   data_chars = 0u;
    bool     seen_pad   = false;
    uint32_t acc        = 0u;
    int      bits       = 0;
    size_t   pos        = 0u;

    for (size_t i = 0u; i < b32_len; ++i) {
        char c = b32[i];
        if (c == ' ' || c == '\t' || c == '-') {
            continue;
        }
        if (c == '=') {
            seen_pad = true;
            continue;
        }
        if (seen_pad) {
            return SUMMA_OTP_ERR_INVALID_SECRET;
        }
        int v = summa_otp__b32_val(c);
        if (v < 0) {
            return SUMMA_OTP_ERR_INVALID_SECRET;
        }
        data_chars += 1u;
        acc = (acc << 5) | (uint32_t)v;
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            if (out_buf && pos < out_cap) {
                out_buf[pos] = (uint8_t)((acc >> bits) & 0xffu);
            }
            pos += 1u;
        }
    }
    if (data_chars == 0u || pos == 0u) {
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (bits > 0 && (acc & ((1u << bits) - 1u)) != 0u) {
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (out_len) {
        *out_len = pos;
    }
    if (!out_buf || out_cap < pos) {
        return SUMMA_OTP_ERR_BUFFER_TOO_SMALL;
    }
    return SUMMA_OTP_OK;
}

/* ── otpauth:// URI Parser & Builder ──────────────────────────────────────── */

static int summa_otp__hex_val(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

static char* summa_otp__pct_decode(const char* s, size_t len, size_t* out_len) {
    char* out = (char*)malloc(len + 1u);
    if (!out) {
        return nullptr;
    }
    size_t j = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == '%') {
            if (i + 2u >= len) {
                free(out);
                return nullptr;
            }
            int hi = summa_otp__hex_val(s[i + 1u]);
            int lo = summa_otp__hex_val(s[i + 2u]);
            if (hi < 0 || lo < 0) {
                free(out);
                return nullptr;
            }
            out[j++] = (char)((hi << 4) | lo);
            i += 2u;
        } else {
            out[j++] = s[i];
        }
    }
    out[j] = '\0';
    if (out_len) {
        *out_len = j;
    }
    return out;
}

static char* summa_otp__strdup_n(const char* s, size_t len) {
    char* out = (char*)malloc(len + 1u);
    if (!out) {
        return nullptr;
    }
    if (len > 0u) {
        memcpy(out, s, len);
    }
    out[len] = '\0';
    return out;
}

static bool summa_otp__is_unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~';
}

static bool summa_otp__append_str(char** buf, size_t* len, size_t* cap, const char* s, size_t n) {
    if (*len + n + 1u > *cap) {
        size_t ncap = *cap == 0u ? 128u : *cap;
        while (ncap < *len + n + 1u) {
            ncap *= 2u;
        }
        char* grown = (char*)realloc(*buf, ncap);
        if (!grown) {
            return false;
        }
        *buf = grown;
        *cap = ncap;
    }
    if (n > 0u) {
        memcpy(*buf + *len, s, n);
        *len += n;
    }
    (*buf)[*len] = '\0';
    return true;
}

static bool summa_otp__append_pct_encoded(char** buf, size_t* len, size_t* cap, const char* s) {
    static const char HEX[17] = "0123456789ABCDEF";
    for (size_t i = 0u; s[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (summa_otp__is_unreserved(c)) {
            char ch = (char)c;
            if (!summa_otp__append_str(buf, len, cap, &ch, 1u)) {
                return false;
            }
        } else {
            char esc[3] = {'%', HEX[c >> 4], HEX[c & 0x0fu]};
            if (!summa_otp__append_str(buf, len, cap, esc, 3u)) {
                return false;
            }
        }
    }
    return true;
}

static bool summa_otp__parse_u64(const char* s, uint64_t* out) {
    if (!s || s[0] == '\0') {
        return false;
    }
    uint64_t v = 0u;
    for (size_t i = 0u; s[i] != '\0'; ++i) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        uint64_t d = (uint64_t)(s[i] - '0');
        if (v > (UINT64_MAX - d) / 10u) {
            return false;
        }
        v = v * 10u + d;
    }
    *out = v;
    return true;
}

void summa_otp_uri_init(SummaOtpUri* uri) {
    if (!uri) {
        return;
    }
    memset(uri, 0, sizeof(*uri));
    uri->alg    = SUMMA_OTP_SHA1;
    uri->digits = 6u;
    uri->period = 30u;
}

void summa_otp_uri_free(SummaOtpUri* uri) {
    if (!uri) {
        return;
    }
    free(uri->label);
    free(uri->issuer);
    free(uri->account);
    if (uri->secret) {
        summa_crypto_wipe(uri->secret, uri->secret_len);
        free(uri->secret);
    }
    memset(uri, 0, sizeof(*uri));
}

SummaOtpStatus summa_otp_uri_parse(const char* str, size_t len, SummaOtpUri* out) {
    if (!str || !out) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    summa_otp_uri_init(out);

    static const char SCHEME[] = "otpauth://";
    const size_t      slen     = sizeof(SCHEME) - 1u;
    if (len <= slen) {
        return SUMMA_OTP_ERR_INVALID_URI;
    }
    for (size_t i = 0u; i < slen; ++i) {
        if (summa_otp__ascii_lower(str[i]) != SCHEME[i]) {
            return SUMMA_OTP_ERR_INVALID_URI;
        }
    }

    size_t pos = slen;
    if (len - pos >= 5u && summa_otp__ascii_lower(str[pos]) == 't' && summa_otp__ascii_lower(str[pos + 1u]) == 'o' &&
        summa_otp__ascii_lower(str[pos + 2u]) == 't' && summa_otp__ascii_lower(str[pos + 3u]) == 'p' &&
        str[pos + 4u] == '/') {
        out->kind = SUMMA_OTP_TOTP;
        pos += 5u;
    } else if (len - pos >= 5u && summa_otp__ascii_lower(str[pos]) == 'h' &&
               summa_otp__ascii_lower(str[pos + 1u]) == 'o' && summa_otp__ascii_lower(str[pos + 2u]) == 't' &&
               summa_otp__ascii_lower(str[pos + 3u]) == 'p' && str[pos + 4u] == '/') {
        out->kind = SUMMA_OTP_HOTP;
        pos += 5u;
    } else {
        return SUMMA_OTP_ERR_INVALID_URI;
    }

    const char* qmark = (const char*)memchr(str + pos, '?', len - pos);
    if (!qmark) {
        return SUMMA_OTP_ERR_INVALID_URI;
    }
    size_t label_raw_len = (size_t)(qmark - (str + pos));
    out->label           = summa_otp__pct_decode(str + pos, label_raw_len, nullptr);
    if (!out->label) {
        summa_otp_uri_free(out);
        return SUMMA_OTP_ERR_INVALID_URI;
    }

    const char* colon = strchr(out->label, ':');
    if (colon) {
        out->issuer     = summa_otp__strdup_n(out->label, (size_t)(colon - out->label));
        const char* acc = colon + 1;
        while (*acc == ' ') {
            ++acc;
        }
        out->account = summa_otp__strdup_n(acc, strlen(acc));
    } else {
        out->account = summa_otp__strdup_n(out->label, strlen(out->label));
    }
    if (!out->account || (colon && !out->issuer)) {
        summa_otp_uri_free(out);
        return SUMMA_OTP_ERR_OUT_OF_MEMORY;
    }

    const char* q    = qmark + 1;
    const char* qend = str + len;
    while (q < qend) {
        const char* amp = (const char*)memchr(q, '&', (size_t)(qend - q));
        const char* end = amp ? amp : qend;
        const char* eq  = (const char*)memchr(q, '=', (size_t)(end - q));
        if (!eq) {
            summa_otp_uri_free(out);
            return SUMMA_OTP_ERR_INVALID_URI;
        }
        char* key = summa_otp__strdup_n(q, (size_t)(eq - q));
        char* val = summa_otp__pct_decode(eq + 1, (size_t)(end - (eq + 1)), nullptr);
        if (!key || !val) {
            free(key);
            free(val);
            summa_otp_uri_free(out);
            return SUMMA_OTP_ERR_INVALID_URI;
        }

        SummaOtpStatus pst = SUMMA_OTP_OK;
        if (summa_otp__ieq(key, "secret")) {
            if (out->secret) {
                summa_crypto_wipe(out->secret, out->secret_len);
                free(out->secret);
                out->secret     = nullptr;
                out->secret_len = 0u;
            }
            size_t   needed = 0u;
            size_t   vlen   = strlen(val);
            uint8_t* tmp    = (uint8_t*)malloc(vlen > 0u ? vlen : 1u);
            if (!tmp) {
                pst = SUMMA_OTP_ERR_OUT_OF_MEMORY;
            } else {
                pst = summa_otp_secret_decode_base32(val, vlen, tmp, vlen, &needed);
                if (pst == SUMMA_OTP_OK) {
                    out->secret     = tmp;
                    out->secret_len = needed;
                } else {
                    summa_crypto_wipe(tmp, vlen);
                    free(tmp);
                }
            }
        } else if (summa_otp__ieq(key, "issuer")) {
            free(out->issuer);
            out->issuer = summa_otp__strdup_n(val, strlen(val));
            if (!out->issuer) {
                pst = SUMMA_OTP_ERR_OUT_OF_MEMORY;
            }
        } else if (summa_otp__ieq(key, "algorithm")) {
            if (!summa_otp_alg_parse(val, &out->alg)) {
                pst = SUMMA_OTP_ERR_INVALID_URI;
            }
        } else if (summa_otp__ieq(key, "digits")) {
            uint64_t d = 0u;
            if (!summa_otp__parse_u64(val, &d) || d < 6u || d > 9u) {
                pst = SUMMA_OTP_ERR_INVALID_DIGITS;
            } else {
                out->digits = (uint32_t)d;
            }
        } else if (summa_otp__ieq(key, "period")) {
            uint64_t p = 0u;
            if (!summa_otp__parse_u64(val, &p) || p == 0u || p > UINT32_MAX) {
                pst = SUMMA_OTP_ERR_INVALID_URI;
            } else {
                out->period = (uint32_t)p;
            }
        } else if (summa_otp__ieq(key, "counter")) {
            if (!summa_otp__parse_u64(val, &out->counter)) {
                pst = SUMMA_OTP_ERR_INVALID_URI;
            } else {
                out->has_counter = true;
            }
        }
        summa_crypto_wipe(val, strlen(val));
        free(key);
        free(val);
        if (pst != SUMMA_OTP_OK) {
            summa_otp_uri_free(out);
            return pst;
        }
        q = amp ? amp + 1 : qend;
    }

    if (!out->secret || out->secret_len == 0u) {
        summa_otp_uri_free(out);
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (out->kind == SUMMA_OTP_HOTP && !out->has_counter) {
        summa_otp_uri_free(out);
        return SUMMA_OTP_ERR_INVALID_URI;
    }
    return SUMMA_OTP_OK;
}

SummaOtpStatus summa_otp_uri_build(const SummaOtpUri* uri, char** out_uri, size_t* out_len) {
    if (!uri || !out_uri) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }
    *out_uri = nullptr;
    if (out_len) {
        *out_len = 0u;
    }
    if (!uri->secret || uri->secret_len == 0u) {
        return SUMMA_OTP_ERR_INVALID_SECRET;
    }
    if (uri->digits < 6u || uri->digits > 9u) {
        return SUMMA_OTP_ERR_INVALID_DIGITS;
    }
    if (uri->kind == SUMMA_OTP_TOTP && uri->period == 0u) {
        return SUMMA_OTP_ERR_INVALID_ARG;
    }

    size_t b32_cap = ((uri->secret_len * 8u + 4u) / 5u) + 1u;
    char*  b32     = (char*)malloc(b32_cap);
    if (!b32) {
        return SUMMA_OTP_ERR_OUT_OF_MEMORY;
    }
    SummaOtpStatus st = summa_otp_secret_encode_base32(uri->secret, uri->secret_len, false, b32, b32_cap, nullptr);
    if (st != SUMMA_OTP_OK) {
        summa_crypto_wipe(b32, b32_cap);
        free(b32);
        return st;
    }

    char*  buf = nullptr;
    size_t len = 0u;
    size_t cap = 0u;
    bool   ok  = summa_otp__append_str(
        &buf, &len, &cap, uri->kind == SUMMA_OTP_HOTP ? "otpauth://hotp/" : "otpauth://totp/", 15u);
    if (ok) {
        if (uri->issuer && uri->issuer[0] != '\0' && uri->account && uri->account[0] != '\0') {
            ok = summa_otp__append_pct_encoded(&buf, &len, &cap, uri->issuer) &&
                 summa_otp__append_str(&buf, &len, &cap, ":", 1u) &&
                 summa_otp__append_pct_encoded(&buf, &len, &cap, uri->account);
        } else if (uri->account && uri->account[0] != '\0') {
            ok = summa_otp__append_pct_encoded(&buf, &len, &cap, uri->account);
        } else if (uri->label && uri->label[0] != '\0') {
            ok = summa_otp__append_pct_encoded(&buf, &len, &cap, uri->label);
        }
    }
    char tail[128];
    if (ok) {
        int n = 0;
        if (uri->kind == SUMMA_OTP_HOTP) {
            n = snprintf(tail,
                         sizeof(tail),
                         "&algorithm=%s&digits=%u&counter=%llu",
                         summa_otp_alg_name(uri->alg),
                         uri->digits,
                         (unsigned long long)uri->counter);
        } else {
            n = snprintf(tail,
                         sizeof(tail),
                         "&algorithm=%s&digits=%u&period=%u",
                         summa_otp_alg_name(uri->alg),
                         uri->digits,
                         uri->period);
        }
        ok = n > 0 && summa_otp__append_str(&buf, &len, &cap, "?secret=", 8u) &&
             summa_otp__append_str(&buf, &len, &cap, b32, strlen(b32)) &&
             summa_otp__append_str(&buf, &len, &cap, tail, (size_t)n);
    }
    if (ok && uri->issuer && uri->issuer[0] != '\0') {
        ok = summa_otp__append_str(&buf, &len, &cap, "&issuer=", 8u) &&
             summa_otp__append_pct_encoded(&buf, &len, &cap, uri->issuer);
    }

    summa_crypto_wipe(b32, b32_cap);
    free(b32);
    if (!ok) {
        if (buf) {
            summa_crypto_wipe(buf, len);
            free(buf);
        }
        return SUMMA_OTP_ERR_OUT_OF_MEMORY;
    }
    *out_uri = buf;
    if (out_len) {
        *out_len = len;
    }
    return SUMMA_OTP_OK;
}

#endif /* SUMMA_OTP_IMPLEMENTATION_ONCE */
#endif /* SUMMA_OTP_IMPLEMENTATION */
