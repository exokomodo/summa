#ifndef SUMMA_CRYPTO_H
#define SUMMA_CRYPTO_H

/*
 * summa/crypto/crypto.h — Zero-dependency C23 cryptography & binary encoding suite
 *
 * Includes:
 *   - Constant-time comparison & explicit memory wipe
 *   - SHA-1 (FIPS 180-4 / RFC 3174), SHA-256 (FIPS 180-4), SHA-512 (FIPS 180-4)
 *   - HMAC-SHA256 & HMAC-SHA512 (RFC 2104)
 *   - HKDF-SHA256 (RFC 5869) & PBKDF2-HMAC-SHA256 (RFC 8018)
 *   - ChaCha20, Poly1305, & ChaCha20-Poly1305 AEAD (RFC 8439)
 *   - X25519 Curve25519 ECDH (RFC 7748)
 *   - Hex, Base64, & Base64URL codecs (RFC 4648)
 *
 * Single-file STB-style ISO C23 library. No external dependencies or heap allocation.
 * Define SUMMA_CRYPTO_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_CRYPTO_SHA1_DIGEST_SIZE 20u
#define SUMMA_CRYPTO_SHA1_BLOCK_SIZE 64u
#define SUMMA_CRYPTO_SHA256_DIGEST_SIZE 32u
#define SUMMA_CRYPTO_SHA256_BLOCK_SIZE 64u
#define SUMMA_CRYPTO_SHA512_DIGEST_SIZE 64u
#define SUMMA_CRYPTO_SHA512_BLOCK_SIZE 128u
#define SUMMA_CRYPTO_CHACHA20_KEY_SIZE 32u
#define SUMMA_CRYPTO_CHACHA20_NONCE_SIZE 12u
#define SUMMA_CRYPTO_POLY1305_KEY_SIZE 32u
#define SUMMA_CRYPTO_POLY1305_TAG_SIZE 16u
#define SUMMA_CRYPTO_X25519_KEY_SIZE 32u
#define SUMMA_CRYPTO_ED25519_SEED_SIZE 32u
#define SUMMA_CRYPTO_ED25519_PUBLIC_KEY_SIZE 32u
#define SUMMA_CRYPTO_ED25519_SIGNATURE_SIZE 64u

/* ── Context Types ────────────────────────────────────────────────────────── */

typedef struct {
    uint32_t state[5];
    uint64_t total_bytes;
    uint8_t  buf[64];
    size_t   buf_len;
} SummaSha1Ctx;

typedef struct {
    uint32_t state[8];
    uint64_t total_bytes;
    uint8_t  buf[64];
    size_t   buf_len;
} SummaSha256Ctx;

typedef struct {
    uint64_t state[8];
    uint64_t total_lo;
    uint64_t total_hi;
    uint8_t  buf[128];
    size_t   buf_len;
} SummaSha512Ctx;

typedef struct {
    SummaSha256Ctx inner;
    uint8_t        opad[64];
} SummaHmacSha256Ctx;

typedef struct {
    SummaSha512Ctx inner;
    uint8_t        opad[128];
} SummaHmacSha512Ctx;

typedef struct {
    uint32_t r[5];
    uint32_t h[5];
    uint32_t pad[4];
    uint8_t  buf[16];
    size_t   buf_len;
    bool     finalized;
} SummaPoly1305Ctx;

/* ── Constant-Time & Hygiene ──────────────────────────────────────────────── */

bool summa_crypto_ct_eq(const void* a, const void* b, size_t len);
void summa_crypto_wipe(void* ptr, size_t len);

/* ── Cryptographic Hash Functions ─────────────────────────────────────────── */

void summa_sha1_init(SummaSha1Ctx* ctx);
void summa_sha1_update(SummaSha1Ctx* ctx, const void* data, size_t len);
void summa_sha1_final(SummaSha1Ctx* ctx, uint8_t out_digest[20]);
void summa_sha1(const void* data, size_t len, uint8_t out_digest[20]);

void summa_sha256_init(SummaSha256Ctx* ctx);
void summa_sha256_update(SummaSha256Ctx* ctx, const void* data, size_t len);
void summa_sha256_final(SummaSha256Ctx* ctx, uint8_t out_digest[32]);
void summa_sha256(const void* data, size_t len, uint8_t out_digest[32]);

void summa_sha512_init(SummaSha512Ctx* ctx);
void summa_sha512_update(SummaSha512Ctx* ctx, const void* data, size_t len);
void summa_sha512_final(SummaSha512Ctx* ctx, uint8_t out_digest[64]);
void summa_sha512(const void* data, size_t len, uint8_t out_digest[64]);

/* ── HMAC & Key Derivation Functions ──────────────────────────────────────── */

void summa_hmac_sha256_init(SummaHmacSha256Ctx* ctx, const void* key, size_t key_len);
void summa_hmac_sha256_update(SummaHmacSha256Ctx* ctx, const void* data, size_t len);
void summa_hmac_sha256_final(SummaHmacSha256Ctx* ctx, uint8_t out_mac[32]);
void summa_hmac_sha256(const void* key, size_t key_len, const void* data, size_t len, uint8_t out_mac[32]);
bool summa_hmac_sha256_verify(
    const void* key, size_t key_len, const void* data, size_t len, const uint8_t expected_mac[32]);

void summa_hmac_sha512_init(SummaHmacSha512Ctx* ctx, const void* key, size_t key_len);
void summa_hmac_sha512_update(SummaHmacSha512Ctx* ctx, const void* data, size_t len);
void summa_hmac_sha512_final(SummaHmacSha512Ctx* ctx, uint8_t out_mac[64]);
void summa_hmac_sha512(const void* key, size_t key_len, const void* data, size_t len, uint8_t out_mac[64]);
bool summa_hmac_sha512_verify(
    const void* key, size_t key_len, const void* data, size_t len, const uint8_t expected_mac[64]);

void summa_hkdf_sha256_extract(
    const void* salt, size_t salt_len, const void* ikm, size_t ikm_len, uint8_t out_prk[32]);
bool summa_hkdf_sha256_expand(
    const uint8_t* prk, size_t prk_len, const void* info, size_t info_len, uint8_t* out_okm, size_t okm_len);
bool summa_hkdf_sha256(const void* salt,
                       size_t      salt_len,
                       const void* ikm,
                       size_t      ikm_len,
                       const void* info,
                       size_t      info_len,
                       uint8_t*    out_okm,
                       size_t      okm_len);

bool summa_pbkdf2_hmac_sha256(const void* password,
                              size_t      password_len,
                              const void* salt,
                              size_t      salt_len,
                              uint32_t    iterations,
                              uint8_t*    out_key,
                              size_t      out_len);

/* ── ChaCha20, Poly1305, & ChaCha20-Poly1305 AEAD (RFC 8439) ─────────────── */

void summa_chacha20_xor(
    const uint8_t key[32], const uint8_t nonce[12], uint32_t counter, const void* src, void* dst, size_t len);

void summa_poly1305_init(SummaPoly1305Ctx* ctx, const uint8_t key[32]);
void summa_poly1305_update(SummaPoly1305Ctx* ctx, const void* data, size_t len);
void summa_poly1305_final(SummaPoly1305Ctx* ctx, uint8_t out_tag[16]);
void summa_poly1305(const uint8_t key[32], const void* data, size_t len, uint8_t out_tag[16]);

bool summa_chacha20_poly1305_encrypt(const uint8_t key[32],
                                     const uint8_t nonce[12],
                                     const void*   aad,
                                     size_t        aad_len,
                                     const void*   plaintext,
                                     size_t        len,
                                     void*         ciphertext,
                                     uint8_t       out_tag[16]);

bool summa_chacha20_poly1305_decrypt(const uint8_t key[32],
                                     const uint8_t nonce[12],
                                     const void*   aad,
                                     size_t        aad_len,
                                     const void*   ciphertext,
                                     size_t        len,
                                     const uint8_t tag[16],
                                     void*         plaintext);

/* ── X25519 Curve25519 ECDH (RFC 7748) ────────────────────────────────────── */

bool summa_x25519(uint8_t out_shared[32], const uint8_t scalar[32], const uint8_t peer_pub[32]);
void summa_x25519_public_key(uint8_t out_pub[32], const uint8_t scalar[32]);

/* ── OS CSPRNG & RFC 8032 Ed25519 Signatures ──────────────────────────────── */

bool summa_crypto_random_bytes(void* out, size_t len);
void summa_ed25519_public_key(uint8_t out_pub[32], const uint8_t seed[32]);
void summa_ed25519_sign(uint8_t out_sig[64], const void* msg, size_t msg_len, const uint8_t seed[32]);
bool summa_ed25519_verify(const uint8_t sig[64], const void* msg, size_t msg_len, const uint8_t pub[32]);

/* ── RFC 4648 Encodings (Hex, Base64, Base64URL) ──────────────────────────── */

size_t summa_crypto_hex_encode(const uint8_t* src, size_t src_len, char* out, size_t out_cap, bool uppercase);
bool   summa_crypto_hex_decode(const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len);

size_t summa_crypto_base64_encode(const uint8_t* src, size_t src_len, char* out, size_t out_cap);
bool   summa_crypto_base64_decode(const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len);

size_t summa_crypto_base64url_encode(const uint8_t* src, size_t src_len, char* out, size_t out_cap, bool pad);
bool   summa_crypto_base64url_decode(const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len);

#endif /* SUMMA_CRYPTO_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CRYPTO_IMPLEMENTATION
#ifndef SUMMA_CRYPTO_IMPLEMENTATION_ONCE
#define SUMMA_CRYPTO_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

#if defined(__linux__) && defined(__has_include)
#if __has_include(<sys/random.h>)
#include <errno.h>
#include <sys/random.h>
#define SUMMA_CRYPTO_HAS_LINUX_GETRANDOM 1
#endif
#endif

/* ── Byte Order & Rotation Helpers ────────────────────────────────────────── */

static uint32_t summa_crypto__rotl32(uint32_t x, unsigned n) {
    return (x << n) | (x >> (32u - n));
}

static uint32_t summa_crypto__rotr32(uint32_t x, unsigned n) {
    return (x >> n) | (x << (32u - n));
}

static uint64_t summa_crypto__rotr64(uint64_t x, unsigned n) {
    return (x >> n) | (x << (64u - n));
}

static uint32_t summa_crypto__load_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) | ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static void summa_crypto__store_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24u);
    p[1] = (uint8_t)(v >> 16u);
    p[2] = (uint8_t)(v >> 8u);
    p[3] = (uint8_t)v;
}

static uint64_t summa_crypto__load_be64(const uint8_t* p) {
    return ((uint64_t)p[0] << 56u) | ((uint64_t)p[1] << 48u) | ((uint64_t)p[2] << 40u) | ((uint64_t)p[3] << 32u) |
           ((uint64_t)p[4] << 24u) | ((uint64_t)p[5] << 16u) | ((uint64_t)p[6] << 8u) | (uint64_t)p[7];
}

static void summa_crypto__store_be64(uint8_t* p, uint64_t v) {
    p[0] = (uint8_t)(v >> 56u);
    p[1] = (uint8_t)(v >> 48u);
    p[2] = (uint8_t)(v >> 40u);
    p[3] = (uint8_t)(v >> 32u);
    p[4] = (uint8_t)(v >> 24u);
    p[5] = (uint8_t)(v >> 16u);
    p[6] = (uint8_t)(v >> 8u);
    p[7] = (uint8_t)v;
}

static uint32_t summa_crypto__load_le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static void summa_crypto__store_le32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8u);
    p[2] = (uint8_t)(v >> 16u);
    p[3] = (uint8_t)(v >> 24u);
}

static void summa_crypto__store_le64(uint8_t* p, uint64_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8u);
    p[2] = (uint8_t)(v >> 16u);
    p[3] = (uint8_t)(v >> 24u);
    p[4] = (uint8_t)(v >> 32u);
    p[5] = (uint8_t)(v >> 40u);
    p[6] = (uint8_t)(v >> 48u);
    p[7] = (uint8_t)(v >> 56u);
}

/* ── Constant-Time Comparison & Wipe ──────────────────────────────────────── */

bool summa_crypto_ct_eq(const void* a, const void* b, size_t len) {
    if (len == 0u)
        return true;
    if (!a || !b)
        return false;
    const volatile uint8_t* pa   = a;
    const volatile uint8_t* pb   = b;
    uint8_t                 diff = 0u;
    for (size_t i = 0u; i < len; ++i)
        diff |= (uint8_t)(pa[i] ^ pb[i]);
    return diff == 0u;
}

void summa_crypto_wipe(void* ptr, size_t len) {
    if (!ptr || len == 0u)
        return;
    volatile uint8_t* p = ptr;
    for (size_t i = 0u; i < len; ++i)
        p[i] = 0u;
}

/* ── SHA-1 (FIPS 180-4 / RFC 3174) ────────────────────────────────────────── */

static void summa_crypto__sha1_block(uint32_t state[5], const uint8_t block[64]) {
    uint32_t w[80];
    for (size_t i = 0u; i < 16u; ++i)
        w[i] = summa_crypto__load_be32(block + i * 4u);
    for (size_t i = 16u; i < 80u; ++i)
        w[i] = summa_crypto__rotl32(w[i - 3u] ^ w[i - 8u] ^ w[i - 14u] ^ w[i - 16u], 1u);

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];

    for (size_t i = 0u; i < 80u; ++i) {
        uint32_t f = 0u;
        uint32_t k = 0u;
        if (i < 20u) {
            f = (b & c) | ((~b) & d);
            k = UINT32_C(0x5A827999);
        } else if (i < 40u) {
            f = b ^ c ^ d;
            k = UINT32_C(0x6ED9EBA1);
        } else if (i < 60u) {
            f = (b & c) | (b & d) | (c & d);
            k = UINT32_C(0x8F1BBCDC);
        } else {
            f = b ^ c ^ d;
            k = UINT32_C(0xCA62C1D6);
        }
        uint32_t temp = summa_crypto__rotl32(a, 5u) + f + e + k + w[i];
        e             = d;
        d             = c;
        c             = summa_crypto__rotl32(b, 30u);
        b             = a;
        a             = temp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    summa_crypto_wipe(w, sizeof(w));
}

void summa_sha1_init(SummaSha1Ctx* ctx) {
    if (!ctx)
        return;
    ctx->state[0]    = UINT32_C(0x67452301);
    ctx->state[1]    = UINT32_C(0xEFCDAB89);
    ctx->state[2]    = UINT32_C(0x98BADCFE);
    ctx->state[3]    = UINT32_C(0x10325476);
    ctx->state[4]    = UINT32_C(0xC3D2E1F0);
    ctx->total_bytes = 0u;
    ctx->buf_len     = 0u;
    memset(ctx->buf, 0, sizeof(ctx->buf));
}

void summa_sha1_update(SummaSha1Ctx* ctx, const void* data, size_t len) {
    if (!ctx || (!data && len > 0u) || len == 0u)
        return;
    const uint8_t* p = data;
    ctx->total_bytes += (uint64_t)len;

    if (ctx->buf_len > 0u) {
        size_t need = 64u - ctx->buf_len;
        size_t take = (len < need) ? len : need;
        memcpy(ctx->buf + ctx->buf_len, p, take);
        ctx->buf_len += take;
        p += take;
        len -= take;
        if (ctx->buf_len == 64u) {
            summa_crypto__sha1_block(ctx->state, ctx->buf);
            ctx->buf_len = 0u;
        }
    }
    while (len >= 64u) {
        summa_crypto__sha1_block(ctx->state, p);
        p += 64u;
        len -= 64u;
    }
    if (len > 0u) {
        memcpy(ctx->buf, p, len);
        ctx->buf_len = len;
    }
}

void summa_sha1_final(SummaSha1Ctx* ctx, uint8_t out_digest[20]) {
    if (!ctx || !out_digest)
        return;
    uint64_t total_bits      = ctx->total_bytes << 3u;
    ctx->buf[ctx->buf_len++] = 0x80u;
    if (ctx->buf_len > 56u) {
        while (ctx->buf_len < 64u)
            ctx->buf[ctx->buf_len++] = 0u;
        summa_crypto__sha1_block(ctx->state, ctx->buf);
        ctx->buf_len = 0u;
    }
    while (ctx->buf_len < 56u)
        ctx->buf[ctx->buf_len++] = 0u;
    summa_crypto__store_be64(ctx->buf + 56u, total_bits);
    summa_crypto__sha1_block(ctx->state, ctx->buf);

    for (size_t i = 0u; i < 5u; ++i)
        summa_crypto__store_be32(out_digest + i * 4u, ctx->state[i]);
    summa_crypto_wipe(ctx, sizeof(*ctx));
}

void summa_sha1(const void* data, size_t len, uint8_t out_digest[20]) {
    if (!out_digest)
        return;
    SummaSha1Ctx ctx;
    summa_sha1_init(&ctx);
    if (data && len > 0u)
        summa_sha1_update(&ctx, data, len);
    summa_sha1_final(&ctx, out_digest);
}

/* ── SHA-256 (FIPS 180-4) ─────────────────────────────────────────────────── */

static const uint32_t SUMMA_CRYPTO__SHA256_K[64] = {
    UINT32_C(0x428a2f98), UINT32_C(0x71374491), UINT32_C(0xb5c0fbcf), UINT32_C(0xe9b5dba5), UINT32_C(0x3956c25b),
    UINT32_C(0x59f111f1), UINT32_C(0x923f82a4), UINT32_C(0xab1c5ed5), UINT32_C(0xd807aa98), UINT32_C(0x12835b01),
    UINT32_C(0x243185be), UINT32_C(0x550c7dc3), UINT32_C(0x72be5d74), UINT32_C(0x80deb1fe), UINT32_C(0x9bdc06a7),
    UINT32_C(0xc19bf174), UINT32_C(0xe49b69c1), UINT32_C(0xefbe4786), UINT32_C(0x0fc19dc6), UINT32_C(0x240ca1cc),
    UINT32_C(0x2de92c6f), UINT32_C(0x4a7484aa), UINT32_C(0x5cb0a9dc), UINT32_C(0x76f988da), UINT32_C(0x983e5152),
    UINT32_C(0xa831c66d), UINT32_C(0xb00327c8), UINT32_C(0xbf597fc7), UINT32_C(0xc6e00bf3), UINT32_C(0xd5a79147),
    UINT32_C(0x06ca6351), UINT32_C(0x14292967), UINT32_C(0x27b70a85), UINT32_C(0x2e1b2138), UINT32_C(0x4d2c6dfc),
    UINT32_C(0x53380d13), UINT32_C(0x650a7354), UINT32_C(0x766a0abb), UINT32_C(0x81c2c92e), UINT32_C(0x92722c85),
    UINT32_C(0xa2bfe8a1), UINT32_C(0xa81a664b), UINT32_C(0xc24b8b70), UINT32_C(0xc76c51a3), UINT32_C(0xd192e819),
    UINT32_C(0xd6990624), UINT32_C(0xf40e3585), UINT32_C(0x106aa070), UINT32_C(0x19a4c116), UINT32_C(0x1e376c08),
    UINT32_C(0x2748774c), UINT32_C(0x34b0bcb5), UINT32_C(0x391c0cb3), UINT32_C(0x4ed8aa4a), UINT32_C(0x5b9cca4f),
    UINT32_C(0x682e6ff3), UINT32_C(0x748f82ee), UINT32_C(0x78a5636f), UINT32_C(0x84c87814), UINT32_C(0x8cc70208),
    UINT32_C(0x90befffa), UINT32_C(0xa4506ceb), UINT32_C(0xbef9a3f7), UINT32_C(0xc67178f2),
};

static void summa_crypto__sha256_block(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (size_t i = 0u; i < 16u; ++i)
        w[i] = summa_crypto__load_be32(block + i * 4u);
    for (size_t i = 16u; i < 64u; ++i) {
        uint32_t s0 =
            summa_crypto__rotr32(w[i - 15u], 7u) ^ summa_crypto__rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3u);
        uint32_t s1 = summa_crypto__rotr32(w[i - 2u], 17u) ^ summa_crypto__rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10u);
        w[i]        = w[i - 16u] + s0 + w[i - 7u] + s1;
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];
    uint32_t f = state[5];
    uint32_t g = state[6];
    uint32_t h = state[7];

    for (size_t i = 0u; i < 64u; ++i) {
        uint32_t S1    = summa_crypto__rotr32(e, 6u) ^ summa_crypto__rotr32(e, 11u) ^ summa_crypto__rotr32(e, 25u);
        uint32_t ch    = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + SUMMA_CRYPTO__SHA256_K[i] + w[i];
        uint32_t S0    = summa_crypto__rotr32(a, 2u) ^ summa_crypto__rotr32(a, 13u) ^ summa_crypto__rotr32(a, 22u);
        uint32_t maj   = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
    summa_crypto_wipe(w, sizeof(w));
}

void summa_sha256_init(SummaSha256Ctx* ctx) {
    if (!ctx)
        return;
    ctx->state[0]    = UINT32_C(0x6a09e667);
    ctx->state[1]    = UINT32_C(0xbb67ae85);
    ctx->state[2]    = UINT32_C(0x3c6ef372);
    ctx->state[3]    = UINT32_C(0xa54ff53a);
    ctx->state[4]    = UINT32_C(0x510e527f);
    ctx->state[5]    = UINT32_C(0x9b05688c);
    ctx->state[6]    = UINT32_C(0x1f83d9ab);
    ctx->state[7]    = UINT32_C(0x5be0cd19);
    ctx->total_bytes = 0u;
    ctx->buf_len     = 0u;
    memset(ctx->buf, 0, sizeof(ctx->buf));
}

void summa_sha256_update(SummaSha256Ctx* ctx, const void* data, size_t len) {
    if (!ctx || (!data && len > 0u) || len == 0u)
        return;
    const uint8_t* p = data;
    ctx->total_bytes += (uint64_t)len;

    if (ctx->buf_len > 0u) {
        size_t need = 64u - ctx->buf_len;
        size_t take = (len < need) ? len : need;
        memcpy(ctx->buf + ctx->buf_len, p, take);
        ctx->buf_len += take;
        p += take;
        len -= take;
        if (ctx->buf_len == 64u) {
            summa_crypto__sha256_block(ctx->state, ctx->buf);
            ctx->buf_len = 0u;
        }
    }
    while (len >= 64u) {
        summa_crypto__sha256_block(ctx->state, p);
        p += 64u;
        len -= 64u;
    }
    if (len > 0u) {
        memcpy(ctx->buf, p, len);
        ctx->buf_len = len;
    }
}

void summa_sha256_final(SummaSha256Ctx* ctx, uint8_t out_digest[32]) {
    if (!ctx || !out_digest)
        return;
    uint64_t total_bits      = ctx->total_bytes << 3u;
    ctx->buf[ctx->buf_len++] = 0x80u;
    if (ctx->buf_len > 56u) {
        while (ctx->buf_len < 64u)
            ctx->buf[ctx->buf_len++] = 0u;
        summa_crypto__sha256_block(ctx->state, ctx->buf);
        ctx->buf_len = 0u;
    }
    while (ctx->buf_len < 56u)
        ctx->buf[ctx->buf_len++] = 0u;
    summa_crypto__store_be64(ctx->buf + 56u, total_bits);
    summa_crypto__sha256_block(ctx->state, ctx->buf);

    for (size_t i = 0u; i < 8u; ++i)
        summa_crypto__store_be32(out_digest + i * 4u, ctx->state[i]);
    summa_crypto_wipe(ctx, sizeof(*ctx));
}

void summa_sha256(const void* data, size_t len, uint8_t out_digest[32]) {
    if (!out_digest)
        return;
    SummaSha256Ctx ctx;
    summa_sha256_init(&ctx);
    if (data && len > 0u)
        summa_sha256_update(&ctx, data, len);
    summa_sha256_final(&ctx, out_digest);
}

/* ── SHA-512 (FIPS 180-4) ─────────────────────────────────────────────────── */

static const uint64_t SUMMA_CRYPTO__SHA512_K[80] = {
    UINT64_C(0x428a2f98d728ae22), UINT64_C(0x7137449123ef65cd), UINT64_C(0xb5c0fbcfec4d3b2f),
    UINT64_C(0xe9b5dba58189dbbc), UINT64_C(0x3956c25bf348b538), UINT64_C(0x59f111f1b605d019),
    UINT64_C(0x923f82a4af194f9b), UINT64_C(0xab1c5ed5da6d8118), UINT64_C(0xd807aa98a3030242),
    UINT64_C(0x12835b0145706fbe), UINT64_C(0x243185be4ee4b28c), UINT64_C(0x550c7dc3d5ffb4e2),
    UINT64_C(0x72be5d74f27b896f), UINT64_C(0x80deb1fe3b1696b1), UINT64_C(0x9bdc06a725c71235),
    UINT64_C(0xc19bf174cf692694), UINT64_C(0xe49b69c19ef14ad2), UINT64_C(0xefbe4786384f25e3),
    UINT64_C(0x0fc19dc68b8cd5b5), UINT64_C(0x240ca1cc77ac9c65), UINT64_C(0x2de92c6f592b0275),
    UINT64_C(0x4a7484aa6ea6e483), UINT64_C(0x5cb0a9dcbd41fbd4), UINT64_C(0x76f988da831153b5),
    UINT64_C(0x983e5152ee66dfab), UINT64_C(0xa831c66d2db43210), UINT64_C(0xb00327c898fb213f),
    UINT64_C(0xbf597fc7beef0ee4), UINT64_C(0xc6e00bf33da88fc2), UINT64_C(0xd5a79147930aa725),
    UINT64_C(0x06ca6351e003826f), UINT64_C(0x142929670a0e6e70), UINT64_C(0x27b70a8546d22ffc),
    UINT64_C(0x2e1b21385c26c926), UINT64_C(0x4d2c6dfc5ac42aed), UINT64_C(0x53380d139d95b3df),
    UINT64_C(0x650a73548baf63de), UINT64_C(0x766a0abb3c77b2a8), UINT64_C(0x81c2c92e47edaee6),
    UINT64_C(0x92722c851482353b), UINT64_C(0xa2bfe8a14cf10364), UINT64_C(0xa81a664bbc423001),
    UINT64_C(0xc24b8b70d0f89791), UINT64_C(0xc76c51a30654be30), UINT64_C(0xd192e819d6ef5218),
    UINT64_C(0xd69906245565a910), UINT64_C(0xf40e35855771202a), UINT64_C(0x106aa07032bbd1b8),
    UINT64_C(0x19a4c116b8d2d0c8), UINT64_C(0x1e376c085141ab53), UINT64_C(0x2748774cdf8eeb99),
    UINT64_C(0x34b0bcb5e19b48a8), UINT64_C(0x391c0cb3c5c95a63), UINT64_C(0x4ed8aa4ae3418acb),
    UINT64_C(0x5b9cca4f7763e373), UINT64_C(0x682e6ff3d6b2b8a3), UINT64_C(0x748f82ee5defb2fc),
    UINT64_C(0x78a5636f43172f60), UINT64_C(0x84c87814a1f0ab72), UINT64_C(0x8cc702081a6439ec),
    UINT64_C(0x90befffa23631e28), UINT64_C(0xa4506cebde82bde9), UINT64_C(0xbef9a3f7b2c67915),
    UINT64_C(0xc67178f2e372532b), UINT64_C(0xca273eceea26619c), UINT64_C(0xd186b8c721c0c207),
    UINT64_C(0xeada7dd6cde0eb1e), UINT64_C(0xf57d4f7fee6ed178), UINT64_C(0x06f067aa72176fba),
    UINT64_C(0x0a637dc5a2c898a6), UINT64_C(0x113f9804bef90dae), UINT64_C(0x1b710b35131c471b),
    UINT64_C(0x28db77f523047d84), UINT64_C(0x32caab7b40c72493), UINT64_C(0x3c9ebe0a15c9bebc),
    UINT64_C(0x431d67c49c100d4c), UINT64_C(0x4cc5d4becb3e42b6), UINT64_C(0x597f299cfc657e2a),
    UINT64_C(0x5fcb6fab3ad6faec), UINT64_C(0x6c44198c4a475817),
};

static void summa_crypto__sha512_block(uint64_t state[8], const uint8_t block[128]) {
    uint64_t w[80];
    for (size_t i = 0u; i < 16u; ++i)
        w[i] = summa_crypto__load_be64(block + i * 8u);
    for (size_t i = 16u; i < 80u; ++i) {
        uint64_t s0 = summa_crypto__rotr64(w[i - 15u], 1u) ^ summa_crypto__rotr64(w[i - 15u], 8u) ^ (w[i - 15u] >> 7u);
        uint64_t s1 = summa_crypto__rotr64(w[i - 2u], 19u) ^ summa_crypto__rotr64(w[i - 2u], 61u) ^ (w[i - 2u] >> 6u);
        w[i]        = w[i - 16u] + s0 + w[i - 7u] + s1;
    }

    uint64_t a = state[0];
    uint64_t b = state[1];
    uint64_t c = state[2];
    uint64_t d = state[3];
    uint64_t e = state[4];
    uint64_t f = state[5];
    uint64_t g = state[6];
    uint64_t h = state[7];

    for (size_t i = 0u; i < 80u; ++i) {
        uint64_t S1    = summa_crypto__rotr64(e, 14u) ^ summa_crypto__rotr64(e, 18u) ^ summa_crypto__rotr64(e, 41u);
        uint64_t ch    = (e & f) ^ ((~e) & g);
        uint64_t temp1 = h + S1 + ch + SUMMA_CRYPTO__SHA512_K[i] + w[i];
        uint64_t S0    = summa_crypto__rotr64(a, 28u) ^ summa_crypto__rotr64(a, 34u) ^ summa_crypto__rotr64(a, 39u);
        uint64_t maj   = (a & b) ^ (a & c) ^ (b & c);
        uint64_t temp2 = S0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
    summa_crypto_wipe(w, sizeof(w));
}

void summa_sha512_init(SummaSha512Ctx* ctx) {
    if (!ctx)
        return;
    ctx->state[0] = UINT64_C(0x6a09e667f3bcc908);
    ctx->state[1] = UINT64_C(0xbb67ae8584caa73b);
    ctx->state[2] = UINT64_C(0x3c6ef372fe94f82b);
    ctx->state[3] = UINT64_C(0xa54ff53a5f1d36f1);
    ctx->state[4] = UINT64_C(0x510e527fade682d1);
    ctx->state[5] = UINT64_C(0x9b05688c2b3e6c1f);
    ctx->state[6] = UINT64_C(0x1f83d9abfb41bd6b);
    ctx->state[7] = UINT64_C(0x5be0cd19137e2179);
    ctx->total_lo = 0u;
    ctx->total_hi = 0u;
    ctx->buf_len  = 0u;
    memset(ctx->buf, 0, sizeof(ctx->buf));
}

void summa_sha512_update(SummaSha512Ctx* ctx, const void* data, size_t len) {
    if (!ctx || (!data && len > 0u) || len == 0u)
        return;
    const uint8_t* p   = data;
    uint64_t       add = (uint64_t)len;
    ctx->total_lo += add;
    if (ctx->total_lo < add)
        ctx->total_hi++;

    if (ctx->buf_len > 0u) {
        size_t need = 128u - ctx->buf_len;
        size_t take = (len < need) ? len : need;
        memcpy(ctx->buf + ctx->buf_len, p, take);
        ctx->buf_len += take;
        p += take;
        len -= take;
        if (ctx->buf_len == 128u) {
            summa_crypto__sha512_block(ctx->state, ctx->buf);
            ctx->buf_len = 0u;
        }
    }
    while (len >= 128u) {
        summa_crypto__sha512_block(ctx->state, p);
        p += 128u;
        len -= 128u;
    }
    if (len > 0u) {
        memcpy(ctx->buf, p, len);
        ctx->buf_len = len;
    }
}

void summa_sha512_final(SummaSha512Ctx* ctx, uint8_t out_digest[64]) {
    if (!ctx || !out_digest)
        return;
    uint64_t bits_lo         = ctx->total_lo << 3u;
    uint64_t bits_hi         = (ctx->total_hi << 3u) | (ctx->total_lo >> 61u);
    ctx->buf[ctx->buf_len++] = 0x80u;
    if (ctx->buf_len > 112u) {
        while (ctx->buf_len < 128u)
            ctx->buf[ctx->buf_len++] = 0u;
        summa_crypto__sha512_block(ctx->state, ctx->buf);
        ctx->buf_len = 0u;
    }
    while (ctx->buf_len < 112u)
        ctx->buf[ctx->buf_len++] = 0u;
    summa_crypto__store_be64(ctx->buf + 112u, bits_hi);
    summa_crypto__store_be64(ctx->buf + 120u, bits_lo);
    summa_crypto__sha512_block(ctx->state, ctx->buf);

    for (size_t i = 0u; i < 8u; ++i)
        summa_crypto__store_be64(out_digest + i * 8u, ctx->state[i]);
    summa_crypto_wipe(ctx, sizeof(*ctx));
}

void summa_sha512(const void* data, size_t len, uint8_t out_digest[64]) {
    if (!out_digest)
        return;
    SummaSha512Ctx ctx;
    summa_sha512_init(&ctx);
    if (data && len > 0u)
        summa_sha512_update(&ctx, data, len);
    summa_sha512_final(&ctx, out_digest);
}

/* ── HMAC-SHA256 & HMAC-SHA512 (RFC 2104) ─────────────────────────────────── */

void summa_hmac_sha256_init(SummaHmacSha256Ctx* ctx, const void* key, size_t key_len) {
    if (!ctx)
        return;
    uint8_t k0[64];
    memset(k0, 0, sizeof(k0));
    if (key && key_len > 64u) {
        summa_sha256(key, key_len, k0);
    } else if (key && key_len > 0u) {
        memcpy(k0, key, key_len);
    }

    uint8_t ipad[64];
    for (size_t i = 0u; i < 64u; ++i) {
        ipad[i]      = (uint8_t)(k0[i] ^ 0x36u);
        ctx->opad[i] = (uint8_t)(k0[i] ^ 0x5cu);
    }
    summa_sha256_init(&ctx->inner);
    summa_sha256_update(&ctx->inner, ipad, sizeof(ipad));
    summa_crypto_wipe(k0, sizeof(k0));
    summa_crypto_wipe(ipad, sizeof(ipad));
}

void summa_hmac_sha256_update(SummaHmacSha256Ctx* ctx, const void* data, size_t len) {
    if (!ctx)
        return;
    summa_sha256_update(&ctx->inner, data, len);
}

void summa_hmac_sha256_final(SummaHmacSha256Ctx* ctx, uint8_t out_mac[32]) {
    if (!ctx || !out_mac)
        return;
    uint8_t inner_hash[32];
    summa_sha256_final(&ctx->inner, inner_hash);

    SummaSha256Ctx outer;
    summa_sha256_init(&outer);
    summa_sha256_update(&outer, ctx->opad, sizeof(ctx->opad));
    summa_sha256_update(&outer, inner_hash, sizeof(inner_hash));
    summa_sha256_final(&outer, out_mac);

    summa_crypto_wipe(inner_hash, sizeof(inner_hash));
    summa_crypto_wipe(ctx, sizeof(*ctx));
}

void summa_hmac_sha256(const void* key, size_t key_len, const void* data, size_t len, uint8_t out_mac[32]) {
    if (!out_mac)
        return;
    SummaHmacSha256Ctx ctx;
    summa_hmac_sha256_init(&ctx, key, key_len);
    if (data && len > 0u)
        summa_hmac_sha256_update(&ctx, data, len);
    summa_hmac_sha256_final(&ctx, out_mac);
}

bool summa_hmac_sha256_verify(
    const void* key, size_t key_len, const void* data, size_t len, const uint8_t expected_mac[32]) {
    if (!expected_mac)
        return false;
    uint8_t actual[32];
    summa_hmac_sha256(key, key_len, data, len, actual);
    bool ok = summa_crypto_ct_eq(actual, expected_mac, 32u);
    summa_crypto_wipe(actual, sizeof(actual));
    return ok;
}

void summa_hmac_sha512_init(SummaHmacSha512Ctx* ctx, const void* key, size_t key_len) {
    if (!ctx)
        return;
    uint8_t k0[128];
    memset(k0, 0, sizeof(k0));
    if (key && key_len > 128u) {
        summa_sha512(key, key_len, k0);
    } else if (key && key_len > 0u) {
        memcpy(k0, key, key_len);
    }

    uint8_t ipad[128];
    for (size_t i = 0u; i < 128u; ++i) {
        ipad[i]      = (uint8_t)(k0[i] ^ 0x36u);
        ctx->opad[i] = (uint8_t)(k0[i] ^ 0x5cu);
    }
    summa_sha512_init(&ctx->inner);
    summa_sha512_update(&ctx->inner, ipad, sizeof(ipad));
    summa_crypto_wipe(k0, sizeof(k0));
    summa_crypto_wipe(ipad, sizeof(ipad));
}

void summa_hmac_sha512_update(SummaHmacSha512Ctx* ctx, const void* data, size_t len) {
    if (!ctx)
        return;
    summa_sha512_update(&ctx->inner, data, len);
}

void summa_hmac_sha512_final(SummaHmacSha512Ctx* ctx, uint8_t out_mac[64]) {
    if (!ctx || !out_mac)
        return;
    uint8_t inner_hash[64];
    summa_sha512_final(&ctx->inner, inner_hash);

    SummaSha512Ctx outer;
    summa_sha512_init(&outer);
    summa_sha512_update(&outer, ctx->opad, sizeof(ctx->opad));
    summa_sha512_update(&outer, inner_hash, sizeof(inner_hash));
    summa_sha512_final(&outer, out_mac);

    summa_crypto_wipe(inner_hash, sizeof(inner_hash));
    summa_crypto_wipe(ctx, sizeof(*ctx));
}

void summa_hmac_sha512(const void* key, size_t key_len, const void* data, size_t len, uint8_t out_mac[64]) {
    if (!out_mac)
        return;
    SummaHmacSha512Ctx ctx;
    summa_hmac_sha512_init(&ctx, key, key_len);
    if (data && len > 0u)
        summa_hmac_sha512_update(&ctx, data, len);
    summa_hmac_sha512_final(&ctx, out_mac);
}

bool summa_hmac_sha512_verify(
    const void* key, size_t key_len, const void* data, size_t len, const uint8_t expected_mac[64]) {
    if (!expected_mac)
        return false;
    uint8_t actual[64];
    summa_hmac_sha512(key, key_len, data, len, actual);
    bool ok = summa_crypto_ct_eq(actual, expected_mac, 64u);
    summa_crypto_wipe(actual, sizeof(actual));
    return ok;
}

/* ── HKDF-SHA256 (RFC 5869) & PBKDF2-HMAC-SHA256 (RFC 8018) ───────────────── */

void summa_hkdf_sha256_extract(
    const void* salt, size_t salt_len, const void* ikm, size_t ikm_len, uint8_t out_prk[32]) {
    if (!out_prk)
        return;
    static const uint8_t ZERO_SALT[32] = {0};
    const void*          s             = (salt && salt_len > 0u) ? salt : ZERO_SALT;
    size_t               slen          = (salt && salt_len > 0u) ? salt_len : 32u;
    summa_hmac_sha256(s, slen, ikm, ikm_len, out_prk);
}

bool summa_hkdf_sha256_expand(
    const uint8_t* prk, size_t prk_len, const void* info, size_t info_len, uint8_t* out_okm, size_t okm_len) {
    if (!prk || prk_len < 32u || okm_len > 255u * 32u)
        return false;
    if (okm_len == 0u)
        return true;
    if (!out_okm)
        return false;

    uint8_t            t[32];
    size_t             t_len = 0u;
    size_t             pos   = 0u;
    uint8_t            ctr   = 1u;
    SummaHmacSha256Ctx ctx;

    while (pos < okm_len) {
        summa_hmac_sha256_init(&ctx, prk, prk_len);
        if (t_len > 0u)
            summa_hmac_sha256_update(&ctx, t, t_len);
        if (info && info_len > 0u)
            summa_hmac_sha256_update(&ctx, info, info_len);
        summa_hmac_sha256_update(&ctx, &ctr, 1u);
        summa_hmac_sha256_final(&ctx, t);
        t_len = 32u;

        size_t take = (okm_len - pos < 32u) ? (okm_len - pos) : 32u;
        memcpy(out_okm + pos, t, take);
        pos += take;
        ctr++;
    }
    summa_crypto_wipe(t, sizeof(t));
    return true;
}

bool summa_hkdf_sha256(const void* salt,
                       size_t      salt_len,
                       const void* ikm,
                       size_t      ikm_len,
                       const void* info,
                       size_t      info_len,
                       uint8_t*    out_okm,
                       size_t      okm_len) {
    if (okm_len > 255u * 32u)
        return false;
    if (okm_len > 0u && !out_okm)
        return false;
    uint8_t prk[32];
    summa_hkdf_sha256_extract(salt, salt_len, ikm, ikm_len, prk);
    bool ok = summa_hkdf_sha256_expand(prk, sizeof(prk), info, info_len, out_okm, okm_len);
    summa_crypto_wipe(prk, sizeof(prk));
    return ok;
}

bool summa_pbkdf2_hmac_sha256(const void* password,
                              size_t      password_len,
                              const void* salt,
                              size_t      salt_len,
                              uint32_t    iterations,
                              uint8_t*    out_key,
                              size_t      out_len) {
    if (iterations == 0u || out_len == 0u || !out_key)
        return false;
    if (!password && password_len > 0u)
        return false;
    if (!salt && salt_len > 0u)
        return false;

    uint8_t            u[32];
    uint8_t            t[32];
    uint8_t            be_idx[4];
    SummaHmacSha256Ctx ctx;
    size_t             pos       = 0u;
    uint32_t           block_idx = 1u;

    while (pos < out_len) {
        summa_crypto__store_be32(be_idx, block_idx);
        summa_hmac_sha256_init(&ctx, password, password_len);
        if (salt && salt_len > 0u)
            summa_hmac_sha256_update(&ctx, salt, salt_len);
        summa_hmac_sha256_update(&ctx, be_idx, 4u);
        summa_hmac_sha256_final(&ctx, u);
        memcpy(t, u, 32u);

        for (uint32_t it = 1u; it < iterations; ++it) {
            summa_hmac_sha256(password, password_len, u, 32u, u);
            for (size_t k = 0u; k < 32u; ++k)
                t[k] ^= u[k];
        }

        size_t take = (out_len - pos < 32u) ? (out_len - pos) : 32u;
        memcpy(out_key + pos, t, take);
        pos += take;
        block_idx++;
    }

    summa_crypto_wipe(u, sizeof(u));
    summa_crypto_wipe(t, sizeof(t));
    return true;
}

/* ── ChaCha20 Stream Cipher (RFC 8439 §2.3) ───────────────────────────────── */

#define SUMMA_CRYPTO__CHACHA_QR(a, b, c, d)   \
    do {                                      \
        a += b;                               \
        d = summa_crypto__rotl32(d ^ a, 16u); \
        c += d;                               \
        b = summa_crypto__rotl32(b ^ c, 12u); \
        a += b;                               \
        d = summa_crypto__rotl32(d ^ a, 8u);  \
        c += d;                               \
        b = summa_crypto__rotl32(b ^ c, 7u);  \
    } while (0)

static void summa_crypto__chacha20_block(const uint8_t key[32],
                                         const uint8_t nonce[12],
                                         uint32_t      counter,
                                         uint8_t       out_stream[64]) {
    uint32_t state[16] = {
        UINT32_C(0x61707865),
        UINT32_C(0x3320646e),
        UINT32_C(0x79622d32),
        UINT32_C(0x6b206574),
        summa_crypto__load_le32(key + 0u),
        summa_crypto__load_le32(key + 4u),
        summa_crypto__load_le32(key + 8u),
        summa_crypto__load_le32(key + 12u),
        summa_crypto__load_le32(key + 16u),
        summa_crypto__load_le32(key + 20u),
        summa_crypto__load_le32(key + 24u),
        summa_crypto__load_le32(key + 28u),
        counter,
        summa_crypto__load_le32(nonce + 0u),
        summa_crypto__load_le32(nonce + 4u),
        summa_crypto__load_le32(nonce + 8u),
    };
    uint32_t x[16];
    memcpy(x, state, sizeof(x));

    for (int i = 0; i < 10; ++i) {
        SUMMA_CRYPTO__CHACHA_QR(x[0], x[4], x[8], x[12]);
        SUMMA_CRYPTO__CHACHA_QR(x[1], x[5], x[9], x[13]);
        SUMMA_CRYPTO__CHACHA_QR(x[2], x[6], x[10], x[14]);
        SUMMA_CRYPTO__CHACHA_QR(x[3], x[7], x[11], x[15]);
        SUMMA_CRYPTO__CHACHA_QR(x[0], x[5], x[10], x[15]);
        SUMMA_CRYPTO__CHACHA_QR(x[1], x[6], x[11], x[12]);
        SUMMA_CRYPTO__CHACHA_QR(x[2], x[7], x[8], x[13]);
        SUMMA_CRYPTO__CHACHA_QR(x[3], x[4], x[9], x[14]);
    }

    for (size_t i = 0u; i < 16u; ++i)
        summa_crypto__store_le32(out_stream + i * 4u, x[i] + state[i]);

    summa_crypto_wipe(state, sizeof(state));
    summa_crypto_wipe(x, sizeof(x));
}

void summa_chacha20_xor(
    const uint8_t key[32], const uint8_t nonce[12], uint32_t counter, const void* src, void* dst, size_t len) {
    if (!key || !nonce || !dst || len == 0u)
        return;
    const uint8_t* sp = src;
    uint8_t*       dp = dst;
    uint8_t        block[64];
    size_t         pos = 0u;

    while (pos < len) {
        summa_crypto__chacha20_block(key, nonce, counter, block);
        size_t take = (len - pos < 64u) ? (len - pos) : 64u;
        if (sp) {
            for (size_t i = 0u; i < take; ++i)
                dp[pos + i] = (uint8_t)(sp[pos + i] ^ block[i]);
        } else {
            memcpy(dp + pos, block, take);
        }
        pos += take;
        counter++;
    }
    summa_crypto_wipe(block, sizeof(block));
}

/* ── Poly1305 One-Time MAC (RFC 8439 §2.5, portable 64-bit radix-2^26) ────── */

static void summa_crypto__poly1305_blocks(SummaPoly1305Ctx* ctx, const uint8_t* m, size_t bytes, uint32_t hibit) {
    uint64_t r0 = ctx->r[0];
    uint64_t r1 = ctx->r[1];
    uint64_t r2 = ctx->r[2];
    uint64_t r3 = ctx->r[3];
    uint64_t r4 = ctx->r[4];

    uint64_t s1 = r1 * 5u;
    uint64_t s2 = r2 * 5u;
    uint64_t s3 = r3 * 5u;
    uint64_t s4 = r4 * 5u;

    uint64_t h0 = ctx->h[0];
    uint64_t h1 = ctx->h[1];
    uint64_t h2 = ctx->h[2];
    uint64_t h3 = ctx->h[3];
    uint64_t h4 = ctx->h[4];

    uint64_t hb = ((uint64_t)hibit) << 24u;

    while (bytes >= 16u) {
        uint64_t t0 = summa_crypto__load_le32(m + 0u);
        uint64_t t1 = summa_crypto__load_le32(m + 4u);
        uint64_t t2 = summa_crypto__load_le32(m + 8u);
        uint64_t t3 = summa_crypto__load_le32(m + 12u);

        h0 += t0 & UINT64_C(0x3ffffff);
        h1 += ((t0 >> 26u) | (t1 << 6u)) & UINT64_C(0x3ffffff);
        h2 += ((t1 >> 20u) | (t2 << 12u)) & UINT64_C(0x3ffffff);
        h3 += ((t2 >> 14u) | (t3 << 18u)) & UINT64_C(0x3ffffff);
        h4 += (t3 >> 8u) | hb;

        uint64_t d0 = h0 * r0 + h1 * s4 + h2 * s3 + h3 * s2 + h4 * s1;
        uint64_t d1 = h0 * r1 + h1 * r0 + h2 * s4 + h3 * s3 + h4 * s2;
        uint64_t d2 = h0 * r2 + h1 * r1 + h2 * r0 + h3 * s4 + h4 * s3;
        uint64_t d3 = h0 * r3 + h1 * r2 + h2 * r1 + h3 * r0 + h4 * s4;
        uint64_t d4 = h0 * r4 + h1 * r3 + h2 * r2 + h3 * r1 + h4 * r0;

        uint64_t c;
        c  = d0 >> 26u;
        h0 = d0 & UINT64_C(0x3ffffff);
        d1 += c;
        c  = d1 >> 26u;
        h1 = d1 & UINT64_C(0x3ffffff);
        d2 += c;
        c  = d2 >> 26u;
        h2 = d2 & UINT64_C(0x3ffffff);
        d3 += c;
        c  = d3 >> 26u;
        h3 = d3 & UINT64_C(0x3ffffff);
        d4 += c;
        c  = d4 >> 26u;
        h4 = d4 & UINT64_C(0x3ffffff);
        h0 += c * 5u;
        c = h0 >> 26u;
        h0 &= UINT64_C(0x3ffffff);
        h1 += c;

        m += 16u;
        bytes -= 16u;
    }

    ctx->h[0] = (uint32_t)h0;
    ctx->h[1] = (uint32_t)h1;
    ctx->h[2] = (uint32_t)h2;
    ctx->h[3] = (uint32_t)h3;
    ctx->h[4] = (uint32_t)h4;
}

void summa_poly1305_init(SummaPoly1305Ctx* ctx, const uint8_t key[32]) {
    if (!ctx || !key)
        return;
    uint8_t rc[16];
    memcpy(rc, key, 16u);
    rc[3] &= 15u;
    rc[7] &= 15u;
    rc[11] &= 15u;
    rc[15] &= 15u;
    rc[4] &= 252u;
    rc[8] &= 252u;
    rc[12] &= 252u;

    ctx->r[0] = (summa_crypto__load_le32(rc + 0u)) & UINT32_C(0x3ffffff);
    ctx->r[1] = (summa_crypto__load_le32(rc + 3u) >> 2u) & UINT32_C(0x3ffffff);
    ctx->r[2] = (summa_crypto__load_le32(rc + 6u) >> 4u) & UINT32_C(0x3ffffff);
    ctx->r[3] = (summa_crypto__load_le32(rc + 9u) >> 6u) & UINT32_C(0x3ffffff);
    ctx->r[4] = (summa_crypto__load_le32(rc + 12u) >> 8u) & UINT32_C(0x3ffffff);
    summa_crypto_wipe(rc, sizeof(rc));

    memset(ctx->h, 0, sizeof(ctx->h));
    ctx->pad[0]    = summa_crypto__load_le32(key + 16u);
    ctx->pad[1]    = summa_crypto__load_le32(key + 20u);
    ctx->pad[2]    = summa_crypto__load_le32(key + 24u);
    ctx->pad[3]    = summa_crypto__load_le32(key + 28u);
    ctx->buf_len   = 0u;
    ctx->finalized = false;
    memset(ctx->buf, 0, sizeof(ctx->buf));
}

void summa_poly1305_update(SummaPoly1305Ctx* ctx, const void* data, size_t len) {
    if (!ctx || ctx->finalized || (!data && len > 0u) || len == 0u)
        return;
    const uint8_t* m = data;

    if (ctx->buf_len > 0u) {
        size_t need = 16u - ctx->buf_len;
        size_t take = (len < need) ? len : need;
        memcpy(ctx->buf + ctx->buf_len, m, take);
        ctx->buf_len += take;
        m += take;
        len -= take;
        if (ctx->buf_len == 16u) {
            summa_crypto__poly1305_blocks(ctx, ctx->buf, 16u, 1u);
            ctx->buf_len = 0u;
        }
    }
    if (len >= 16u) {
        size_t bulk = len & ~(size_t)15u;
        summa_crypto__poly1305_blocks(ctx, m, bulk, 1u);
        m += bulk;
        len -= bulk;
    }
    if (len > 0u) {
        memcpy(ctx->buf, m, len);
        ctx->buf_len = len;
    }
}

void summa_poly1305_final(SummaPoly1305Ctx* ctx, uint8_t out_tag[16]) {
    if (!ctx || !out_tag)
        return;
    if (ctx->buf_len > 0u) {
        size_t i      = ctx->buf_len;
        ctx->buf[i++] = 1u;
        while (i < 16u)
            ctx->buf[i++] = 0u;
        summa_crypto__poly1305_blocks(ctx, ctx->buf, 16u, 0u);
    }

    uint32_t h0 = ctx->h[0];
    uint32_t h1 = ctx->h[1];
    uint32_t h2 = ctx->h[2];
    uint32_t h3 = ctx->h[3];
    uint32_t h4 = ctx->h[4];

    uint32_t c;
    c = h1 >> 26u;
    h1 &= UINT32_C(0x3ffffff);
    h2 += c;
    c = h2 >> 26u;
    h2 &= UINT32_C(0x3ffffff);
    h3 += c;
    c = h3 >> 26u;
    h3 &= UINT32_C(0x3ffffff);
    h4 += c;
    c = h4 >> 26u;
    h4 &= UINT32_C(0x3ffffff);
    h0 += c * 5u;
    c = h0 >> 26u;
    h0 &= UINT32_C(0x3ffffff);
    h1 += c;

    /* Compute h - p = h + 5 - 2^130 in constant time */
    uint32_t g0 = h0 + 5u;
    c           = g0 >> 26u;
    g0 &= UINT32_C(0x3ffffff);
    uint32_t g1 = h1 + c;
    c           = g1 >> 26u;
    g1 &= UINT32_C(0x3ffffff);
    uint32_t g2 = h2 + c;
    c           = g2 >> 26u;
    g2 &= UINT32_C(0x3ffffff);
    uint32_t g3 = h3 + c;
    c           = g3 >> 26u;
    g3 &= UINT32_C(0x3ffffff);
    uint32_t g4 = h4 + c - (UINT32_C(1) << 26u);

    /* mask = 0xffffffff if g4 >= 2^26 (borrow occurred, keep h), else 0x00000000 (use g) */
    uint32_t mask = (g4 >> 31u) - 1u; /* g4 bit 31 = 1 if h < p -> mask=0 (keep h); =0 if h >= p -> mask=0xffffffff */
    g0 &= mask;
    g1 &= mask;
    g2 &= mask;
    g3 &= mask;
    g4 &= mask;
    mask = ~mask;
    h0   = (h0 & mask) | g0;
    h1   = (h1 & mask) | g1;
    h2   = (h2 & mask) | g2;
    h3   = (h3 & mask) | g3;
    h4   = (h4 & mask) | g4;

    uint32_t f0 = ((h0) | (h1 << 26u));
    uint32_t f1 = ((h1 >> 6u) | (h2 << 20u));
    uint32_t f2 = ((h2 >> 12u) | (h3 << 14u));
    uint32_t f3 = ((h3 >> 18u) | (h4 << 8u));

    uint64_t sum = (uint64_t)f0 + ctx->pad[0];
    f0           = (uint32_t)sum;
    sum          = (uint64_t)f1 + ctx->pad[1] + (sum >> 32u);
    f1           = (uint32_t)sum;
    sum          = (uint64_t)f2 + ctx->pad[2] + (sum >> 32u);
    f2           = (uint32_t)sum;
    sum          = (uint64_t)f3 + ctx->pad[3] + (sum >> 32u);
    f3           = (uint32_t)sum;

    summa_crypto__store_le32(out_tag + 0u, f0);
    summa_crypto__store_le32(out_tag + 4u, f1);
    summa_crypto__store_le32(out_tag + 8u, f2);
    summa_crypto__store_le32(out_tag + 12u, f3);

    summa_crypto_wipe(ctx, sizeof(*ctx));
    ctx->finalized = true;
}

void summa_poly1305(const uint8_t key[32], const void* data, size_t len, uint8_t out_tag[16]) {
    if (!key || !out_tag)
        return;
    SummaPoly1305Ctx ctx;
    summa_poly1305_init(&ctx, key);
    if (data && len > 0u)
        summa_poly1305_update(&ctx, data, len);
    summa_poly1305_final(&ctx, out_tag);
}

/* ── ChaCha20-Poly1305 AEAD (RFC 8439 §2.8) ───────────────────────────────── */

static void summa_crypto__aead_mac(
    const uint8_t otk[32], const void* aad, size_t aad_len, const void* ct, size_t ct_len, uint8_t out_tag[16]) {
    static const uint8_t ZEROS[16] = {0};
    SummaPoly1305Ctx     pctx;
    summa_poly1305_init(&pctx, otk);

    if (aad && aad_len > 0u) {
        summa_poly1305_update(&pctx, aad, aad_len);
        size_t pad = (16u - (aad_len % 16u)) % 16u;
        if (pad > 0u)
            summa_poly1305_update(&pctx, ZEROS, pad);
    }
    if (ct && ct_len > 0u) {
        summa_poly1305_update(&pctx, ct, ct_len);
        size_t pad = (16u - (ct_len % 16u)) % 16u;
        if (pad > 0u)
            summa_poly1305_update(&pctx, ZEROS, pad);
    }

    uint8_t lens[16];
    summa_crypto__store_le64(lens + 0u, (uint64_t)aad_len);
    summa_crypto__store_le64(lens + 8u, (uint64_t)ct_len);
    summa_poly1305_update(&pctx, lens, sizeof(lens));
    summa_poly1305_final(&pctx, out_tag);
}

bool summa_chacha20_poly1305_encrypt(const uint8_t key[32],
                                     const uint8_t nonce[12],
                                     const void*   aad,
                                     size_t        aad_len,
                                     const void*   plaintext,
                                     size_t        len,
                                     void*         ciphertext,
                                     uint8_t       out_tag[16]) {
    if (!key || !nonce || !out_tag)
        return false;
    if (aad_len > 0u && !aad)
        return false;
    if (len > 0u && (!plaintext || !ciphertext))
        return false;

    uint8_t otk_block[64];
    summa_crypto__chacha20_block(key, nonce, 0u, otk_block);

    if (len > 0u)
        summa_chacha20_xor(key, nonce, 1u, plaintext, ciphertext, len);

    summa_crypto__aead_mac(otk_block, aad, aad_len, ciphertext, len, out_tag);
    summa_crypto_wipe(otk_block, sizeof(otk_block));
    return true;
}

bool summa_chacha20_poly1305_decrypt(const uint8_t key[32],
                                     const uint8_t nonce[12],
                                     const void*   aad,
                                     size_t        aad_len,
                                     const void*   ciphertext,
                                     size_t        len,
                                     const uint8_t tag[16],
                                     void*         plaintext) {
    if (!key || !nonce || !tag)
        return false;
    if (aad_len > 0u && !aad)
        return false;
    if (len > 0u && (!ciphertext || !plaintext))
        return false;

    uint8_t otk_block[64];
    uint8_t expected_tag[16];
    summa_crypto__chacha20_block(key, nonce, 0u, otk_block);
    summa_crypto__aead_mac(otk_block, aad, aad_len, ciphertext, len, expected_tag);
    summa_crypto_wipe(otk_block, sizeof(otk_block));

    bool ok = summa_crypto_ct_eq(expected_tag, tag, 16u);
    summa_crypto_wipe(expected_tag, sizeof(expected_tag));
    if (!ok) {
        if (plaintext && len > 0u)
            summa_crypto_wipe(plaintext, len);
        return false;
    }

    if (len > 0u)
        summa_chacha20_xor(key, nonce, 1u, ciphertext, plaintext, len);
    return true;
}

/* ── X25519 Curve25519 ECDH (RFC 7748, portable constant-time 2^16 limbs) ─── */

static void summa_crypto__car25519(int64_t o[16]) {
    for (int i = 0; i < 16; ++i) {
        o[i] += INT64_C(65536);
        int64_t c    = (o[i] >= 0) ? (o[i] / INT64_C(65536)) : -((-o[i] + INT64_C(65535)) / INT64_C(65536));
        int     next = (i < 15) ? (i + 1) : 0;
        o[next] += (c - 1) + ((i == 15) ? (INT64_C(37) * (c - 1)) : INT64_C(0));
        o[i] -= c * INT64_C(65536);
    }
}

static void summa_crypto__sel25519(int64_t p[16], int64_t q[16], int b) {
    uint64_t mask = UINT64_C(0) - (uint64_t)(b & 1);
    for (int i = 0; i < 16; ++i) {
        uint64_t pu = (uint64_t)p[i];
        uint64_t qu = (uint64_t)q[i];
        uint64_t t  = mask & (pu ^ qu);
        p[i]        = (int64_t)(pu ^ t);
        q[i]        = (int64_t)(qu ^ t);
    }
}

static void summa_crypto__fadd(int64_t o[16], const int64_t a[16], const int64_t b[16]) {
    for (int i = 0; i < 16; ++i)
        o[i] = a[i] + b[i];
}

static void summa_crypto__fsub(int64_t o[16], const int64_t a[16], const int64_t b[16]) {
    for (int i = 0; i < 16; ++i)
        o[i] = a[i] - b[i];
}

static void summa_crypto__fmul(int64_t o[16], const int64_t a[16], const int64_t b[16]) {
    int64_t t[31] = {0};
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j)
            t[i + j] += a[i] * b[j];
    }
    for (int i = 0; i < 15; ++i)
        t[i] += INT64_C(38) * t[i + 16];
    for (int i = 0; i < 16; ++i)
        o[i] = t[i];
    summa_crypto__car25519(o);
    summa_crypto__car25519(o);
}

static void summa_crypto__fsqr(int64_t o[16], const int64_t a[16]) {
    summa_crypto__fmul(o, a, a);
}

static void summa_crypto__inv25519(int64_t o[16], const int64_t i[16]) {
    int64_t c[16];
    for (int a = 0; a < 16; ++a)
        c[a] = i[a];
    for (int a = 253; a >= 0; --a) {
        summa_crypto__fsqr(c, c);
        if (a != 2 && a != 4)
            summa_crypto__fmul(c, c, i);
    }
    for (int a = 0; a < 16; ++a)
        o[a] = c[a];
    summa_crypto_wipe(c, sizeof(c));
}

static void summa_crypto__unpack25519(int64_t o[16], const uint8_t n[32]) {
    for (int i = 0; i < 16; ++i)
        o[i] = (int64_t)n[2 * i] + ((int64_t)n[2 * i + 1] * INT64_C(256));
    o[15] &= INT64_C(0x7fff);
}

static void summa_crypto__pack25519(uint8_t o[32], const int64_t n[16]) {
    int64_t t[16];
    int64_t m[16];
    for (int i = 0; i < 16; ++i)
        t[i] = n[i];
    summa_crypto__car25519(t);
    summa_crypto__car25519(t);
    summa_crypto__car25519(t);

    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - INT64_C(0xffed);
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - INT64_C(0xffff) - ((m[i - 1] < 0) ? 1 : 0);
            m[i - 1] &= INT64_C(0xffff);
        }
        m[15]    = t[15] - INT64_C(0x7fff) - ((m[14] < 0) ? 1 : 0);
        int swap = (m[15] >= 0) ? 1 : 0;
        m[14] &= INT64_C(0xffff);
        summa_crypto__sel25519(t, m, swap);
    }

    for (int i = 0; i < 16; ++i) {
        o[2 * i]     = (uint8_t)(t[i] & 0xff);
        o[2 * i + 1] = (uint8_t)((t[i] / INT64_C(256)) & 0xff);
    }
    summa_crypto_wipe(t, sizeof(t));
    summa_crypto_wipe(m, sizeof(m));
}

bool summa_x25519(uint8_t out_shared[32], const uint8_t scalar[32], const uint8_t peer_pub[32]) {
    if (!out_shared || !scalar || !peer_pub)
        return false;

    static const int64_t A24[16] = {0xdb41, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    uint8_t z[32];
    memcpy(z, scalar, 32u);
    z[0] &= 248u;
    z[31] = (uint8_t)((z[31] & 127u) | 64u);

    int64_t x[16];
    summa_crypto__unpack25519(x, peer_pub);

    int64_t a[16] = {1};
    int64_t b[16] = {0};
    int64_t c[16] = {0};
    int64_t d[16] = {1};
    int64_t e[16] = {0};
    int64_t f[16] = {0};
    for (int i = 0; i < 16; ++i)
        b[i] = x[i];

    for (int i = 254; i >= 0; --i) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        summa_crypto__sel25519(a, b, r);
        summa_crypto__sel25519(c, d, r);
        summa_crypto__fadd(e, a, c);
        summa_crypto__fsub(a, a, c);
        summa_crypto__fadd(c, b, d);
        summa_crypto__fsub(b, b, d);
        summa_crypto__fsqr(d, e);
        summa_crypto__fsqr(f, a);
        summa_crypto__fmul(a, c, a);
        summa_crypto__fmul(c, b, e);
        summa_crypto__fadd(e, a, c);
        summa_crypto__fsub(a, a, c);
        summa_crypto__fsqr(b, a);
        summa_crypto__fsub(c, d, f);
        summa_crypto__fmul(a, c, A24);
        summa_crypto__fadd(a, a, d);
        summa_crypto__fmul(c, c, a);
        summa_crypto__fmul(a, d, f);
        summa_crypto__fmul(d, b, x);
        summa_crypto__fsqr(b, e);
        summa_crypto__sel25519(a, b, r);
        summa_crypto__sel25519(c, d, r);
    }

    summa_crypto__inv25519(c, c);
    summa_crypto__fmul(a, a, c);
    summa_crypto__pack25519(out_shared, a);

    summa_crypto_wipe(z, sizeof(z));
    summa_crypto_wipe(x, sizeof(x));
    summa_crypto_wipe(a, sizeof(a));
    summa_crypto_wipe(b, sizeof(b));
    summa_crypto_wipe(c, sizeof(c));
    summa_crypto_wipe(d, sizeof(d));
    summa_crypto_wipe(e, sizeof(e));
    summa_crypto_wipe(f, sizeof(f));

    static const uint8_t ZEROS[32] = {0};
    return !summa_crypto_ct_eq(out_shared, ZEROS, 32u);
}

void summa_x25519_public_key(uint8_t out_pub[32], const uint8_t scalar[32]) {
    static const uint8_t BASE[32] = {9u};
    (void)summa_x25519(out_pub, scalar, BASE);
}

/* ── OS CSPRNG ────────────────────────────────────────────────────────────── */

bool summa_crypto_random_bytes(void* out, size_t len) {
    if (len == 0u)
        return true;
    if (!out)
        return false;

    uint8_t* dst = (uint8_t*)out;
    size_t   off = 0u;
#ifdef SUMMA_CRYPTO_HAS_LINUX_GETRANDOM
    while (off < len) {
        size_t  chunk = len - off;
        ssize_t got   = getrandom(dst + off, chunk, 0u);
        if (got > 0) {
            off += (size_t)got;
            continue;
        }
        if (got < 0 && errno == EINTR)
            continue;
        if (got < 0 && errno == ENOSYS)
            break;
        summa_crypto_wipe(out, len);
        return false;
    }
    if (off == len)
        return true;
#endif

    FILE* f = fopen("/dev/urandom", "rb");
    if (!f) {
        summa_crypto_wipe(out, len);
        return false;
    }
    (void)setvbuf(f, nullptr, _IONBF, 0u);
    while (off < len) {
        size_t got = fread(dst + off, 1u, len - off, f);
        if (got == 0u) {
            fclose(f);
            summa_crypto_wipe(out, len);
            return false;
        }
        off += got;
    }
    fclose(f);
    return true;
}

/* ── RFC 8032 Ed25519 Digital Signatures ──────────────────────────────────── */

static const int64_t SUMMA_CRYPTO__ED_D[16] = {
    0x78a3,
    0x1359,
    0x4dca,
    0x75eb,
    0xd8ab,
    0x4141,
    0x0a4d,
    0x0070,
    0xe898,
    0x7779,
    0x4079,
    0x8cc7,
    0xfe73,
    0x2b6f,
    0x6cee,
    0x5203,
};
static const int64_t SUMMA_CRYPTO__ED_D2[16] = {
    0xf159,
    0x26b2,
    0x9b94,
    0xebd6,
    0xb156,
    0x8283,
    0x149a,
    0x00e0,
    0xd130,
    0xeef3,
    0x80f2,
    0x198e,
    0xfce7,
    0x56df,
    0xd9dc,
    0x2406,
};
static const int64_t SUMMA_CRYPTO__ED_I[16] = {
    0xa0b0,
    0x4a0e,
    0x1b27,
    0xc4ee,
    0xe478,
    0xad2f,
    0x1806,
    0x2f43,
    0xd7a7,
    0x3dfb,
    0x0099,
    0x2b4d,
    0xdf0b,
    0x4fc1,
    0x2480,
    0x2b83,
};
static const int64_t SUMMA_CRYPTO__ED_BX[16] = {
    0xd51a,
    0x8f25,
    0x2d60,
    0xc956,
    0xa7b2,
    0x9525,
    0xc760,
    0x692c,
    0xdc5c,
    0xfdd6,
    0xe231,
    0xc0a4,
    0x53fe,
    0xcd6e,
    0x36d3,
    0x2169,
};
static const int64_t SUMMA_CRYPTO__ED_BY[16] = {
    0x6658,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
    0x6666,
};
static const uint8_t SUMMA_CRYPTO__ED_L[32] = {
    0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
};

static uint8_t summa_crypto__ed_par25519(const int64_t a[16]) {
    uint8_t d[32];
    summa_crypto__pack25519(d, a);
    uint8_t par = (uint8_t)(d[0] & 1u);
    summa_crypto_wipe(d, sizeof(d));
    return par;
}

static bool summa_crypto__ed_is_zero(const int64_t a[16]) {
    static const uint8_t ZEROS[32] = {0};
    uint8_t              d[32];
    summa_crypto__pack25519(d, a);
    bool z = summa_crypto_ct_eq(d, ZEROS, 32u);
    summa_crypto_wipe(d, sizeof(d));
    return z;
}

static void summa_crypto__ed_pow2523(int64_t o[16], const int64_t i[16]) {
    int64_t c[16];
    for (int a = 0; a < 16; ++a)
        c[a] = i[a];
    for (int a = 250; a >= 0; --a) {
        summa_crypto__fsqr(c, c);
        if (a != 1)
            summa_crypto__fmul(c, c, i);
    }
    for (int a = 0; a < 16; ++a)
        o[a] = c[a];
    summa_crypto_wipe(c, sizeof(c));
}

static void summa_crypto__ed_cswap(int64_t p[4][16], int64_t q[4][16], int b) {
    for (int i = 0; i < 4; ++i)
        summa_crypto__sel25519(p[i], q[i], b);
}

static void summa_crypto__ed_add(int64_t p[4][16], const int64_t q[4][16]) {
    int64_t a[16], b[16], c[16], d[16], t[16], u[16], e[16], f[16], g[16], h[16];

    summa_crypto__fsub(t, p[1], p[0]);
    summa_crypto__fsub(u, q[1], q[0]);
    summa_crypto__fmul(a, t, u);

    summa_crypto__fadd(t, p[1], p[0]);
    summa_crypto__fadd(u, q[1], q[0]);
    summa_crypto__fmul(b, t, u);

    summa_crypto__fmul(t, p[3], q[3]);
    summa_crypto__fmul(c, t, SUMMA_CRYPTO__ED_D2);

    summa_crypto__fmul(t, p[2], q[2]);
    summa_crypto__fadd(d, t, t);

    summa_crypto__fsub(e, b, a);
    summa_crypto__fsub(f, d, c);
    summa_crypto__fadd(g, d, c);
    summa_crypto__fadd(h, b, a);

    summa_crypto__fmul(p[0], e, f);
    summa_crypto__fmul(p[1], h, g);
    summa_crypto__fmul(p[2], g, f);
    summa_crypto__fmul(p[3], e, h);
}

static void summa_crypto__ed_scalarmult(int64_t p[4][16], const int64_t base[4][16], const uint8_t s[32]) {
    int64_t acc[4][16] = {{0}, {1}, {1}, {0}};
    int64_t q[4][16];
    memcpy(q, base, sizeof(q));

    for (int i = 255; i >= 0; --i) {
        int b = (int)((s[i / 8] >> (i & 7)) & 1u);
        summa_crypto__ed_cswap(acc, q, b);
        summa_crypto__ed_add(q, acc);
        summa_crypto__ed_add(acc, acc);
        summa_crypto__ed_cswap(acc, q, b);
    }
    memcpy(p, acc, sizeof(acc));
    summa_crypto_wipe(acc, sizeof(acc));
    summa_crypto_wipe(q, sizeof(q));
}

static void summa_crypto__ed_scalarmult_base(int64_t p[4][16], const uint8_t s[32]) {
    int64_t base[4][16] = {{0}};
    for (int i = 0; i < 16; ++i) {
        base[0][i] = SUMMA_CRYPTO__ED_BX[i];
        base[1][i] = SUMMA_CRYPTO__ED_BY[i];
    }
    base[2][0] = 1;
    summa_crypto__fmul(base[3], base[0], base[1]);
    summa_crypto__ed_scalarmult(p, base, s);
}

static void summa_crypto__ed_pack(uint8_t r[32], const int64_t p[4][16]) {
    int64_t zi[16], tx[16], ty[16];
    summa_crypto__inv25519(zi, p[2]);
    summa_crypto__fmul(tx, p[0], zi);
    summa_crypto__fmul(ty, p[1], zi);
    summa_crypto__pack25519(r, ty);
    r[31] ^= (uint8_t)(summa_crypto__ed_par25519(tx) << 7u);
    summa_crypto_wipe(zi, sizeof(zi));
    summa_crypto_wipe(tx, sizeof(tx));
    summa_crypto_wipe(ty, sizeof(ty));
}

static bool summa_crypto__ed_unpack_neg(int64_t r[4][16], const uint8_t enc[32]) {
    static const int64_t GF0[16] = {0};
    static const int64_t GF1[16] = {1};

    int64_t t[16], chk[16], num[16], den[16], den2[16], den4[16], den6[16];
    memset(r, 0, sizeof(int64_t[4][16]));
    r[2][0] = 1;
    summa_crypto__unpack25519(r[1], enc);

    /* Enforce canonical y < p (RFC 8032 Section 5.1.3). */
    uint8_t ycheck[32];
    uint8_t enc_y[32];
    memcpy(enc_y, enc, 32u);
    enc_y[31] &= 0x7fu;
    summa_crypto__pack25519(ycheck, r[1]);
    if (!summa_crypto_ct_eq(ycheck, enc_y, 32u))
        return false;

    summa_crypto__fsqr(t, r[1]);
    summa_crypto__fmul(den, t, SUMMA_CRYPTO__ED_D);
    summa_crypto__fsub(num, t, GF1);
    summa_crypto__fadd(den, den, GF1);

    summa_crypto__fsqr(den2, den);
    summa_crypto__fsqr(den4, den2);
    summa_crypto__fmul(den6, den4, den2);
    summa_crypto__fmul(t, den6, num);
    summa_crypto__fmul(t, t, den);

    summa_crypto__ed_pow2523(t, t);
    summa_crypto__fmul(t, t, num);
    summa_crypto__fmul(t, t, den2);
    summa_crypto__fmul(r[0], t, den);

    summa_crypto__fsqr(chk, r[0]);
    summa_crypto__fmul(chk, chk, den);
    summa_crypto__fsub(chk, chk, num);
    if (!summa_crypto__ed_is_zero(chk)) {
        summa_crypto__fmul(r[0], r[0], SUMMA_CRYPTO__ED_I);
        summa_crypto__fsqr(chk, r[0]);
        summa_crypto__fmul(chk, chk, den);
        summa_crypto__fsub(chk, chk, num);
        if (!summa_crypto__ed_is_zero(chk))
            return false;
    }

    uint8_t sign_bit = (uint8_t)((enc[31] >> 7u) & 1u);
    if (summa_crypto__ed_is_zero(r[0]) && sign_bit != 0u)
        return false;

    if (summa_crypto__ed_par25519(r[0]) == sign_bit)
        summa_crypto__fsub(r[0], GF0, r[0]);

    summa_crypto__fmul(r[3], r[0], r[1]);
    return true;
}

static int64_t summa_crypto__ed_fdiv(int64_t v, int64_t d) {
    return (v >= 0) ? (v / d) : -((-v + d - 1) / d);
}

static void summa_crypto__ed_modL(uint8_t r[32], int64_t x[64]) {
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        int     k     = i - 32;
        for (int j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * (int64_t)SUMMA_CRYPTO__ED_L[j - (i - 32)];
            carry = summa_crypto__ed_fdiv(x[j] + 128, 256);
            x[j] -= carry * 256;
            k = j;
        }
        x[k + 1] += carry;
        x[i] = 0;
    }

    for (int pass = 0; pass < 3; ++pass) {
        for (int j = 0; j < 31; ++j) {
            int64_t c = summa_crypto__ed_fdiv(x[j], 256);
            x[j] -= c * 256;
            x[j + 1] += c;
        }
        int64_t q = summa_crypto__ed_fdiv(x[31], 16);
        for (int j = 0; j < 32; ++j)
            x[j] -= q * (int64_t)SUMMA_CRYPTO__ED_L[j];
    }

    for (int j = 0; j < 31; ++j) {
        int64_t c = summa_crypto__ed_fdiv(x[j], 256);
        x[j] -= c * 256;
        x[j + 1] += c;
    }

    int64_t need_add = (int64_t)(((uint64_t)x[31]) >> 63u);
    int64_t carry    = 0;
    for (int j = 0; j < 32; ++j) {
        int64_t s = x[j] + need_add * (int64_t)SUMMA_CRYPTO__ED_L[j] + carry;
        x[j]      = s & 255;
        carry     = summa_crypto__ed_fdiv(s, 256);
    }

    uint8_t diff[32];
    int32_t borrow = 0;
    for (int j = 0; j < 32; ++j) {
        int32_t d = (int32_t)x[j] - (int32_t)SUMMA_CRYPTO__ED_L[j] - borrow;
        borrow    = (int32_t)(((uint32_t)d >> 31u) & 1u);
        diff[j]   = (uint8_t)((uint32_t)d & 0xffu);
    }
    uint8_t mask = (uint8_t)(0u - (uint32_t)borrow);
    for (int j = 0; j < 32; ++j)
        r[j] = (uint8_t)((diff[j] & (uint8_t)~mask) | ((uint8_t)x[j] & mask));
}

static void summa_crypto__ed_reduce(uint8_t r[64]) {
    int64_t x[64];
    for (int i = 0; i < 64; ++i)
        x[i] = (int64_t)r[i];
    memset(r, 0, 64u);
    summa_crypto__ed_modL(r, x);
    summa_crypto_wipe(x, sizeof(x));
}

static bool summa_crypto__ed_is_lt_L(const uint8_t s[32]) {
    int32_t borrow = 0;
    for (int j = 0; j < 32; ++j) {
        int32_t d = (int32_t)s[j] - (int32_t)SUMMA_CRYPTO__ED_L[j] - borrow;
        borrow    = (int32_t)(((uint32_t)d >> 31u) & 1u);
    }
    return borrow != 0;
}

void summa_ed25519_public_key(uint8_t out_pub[32], const uint8_t seed[32]) {
    if (!out_pub || !seed)
        return;

    uint8_t az[64];
    summa_sha512(seed, 32u, az);
    az[0] &= 248u;
    az[31] = (uint8_t)((az[31] & 127u) | 64u);

    int64_t A[4][16];
    summa_crypto__ed_scalarmult_base(A, az);
    summa_crypto__ed_pack(out_pub, A);

    summa_crypto_wipe(az, sizeof(az));
    summa_crypto_wipe(A, sizeof(A));
}

void summa_ed25519_sign(uint8_t out_sig[64], const void* msg, size_t msg_len, const uint8_t seed[32]) {
    if (!out_sig || !seed || (msg_len > 0u && !msg))
        return;

    uint8_t az[64];
    summa_sha512(seed, 32u, az);
    az[0] &= 248u;
    az[31] = (uint8_t)((az[31] & 127u) | 64u);

    int64_t A[4][16];
    summa_crypto__ed_scalarmult_base(A, az);
    uint8_t pub[32];
    summa_crypto__ed_pack(pub, A);

    SummaSha512Ctx ctx;
    uint8_t        nonce[64];
    summa_sha512_init(&ctx);
    summa_sha512_update(&ctx, az + 32u, 32u);
    if (msg_len > 0u)
        summa_sha512_update(&ctx, msg, msg_len);
    summa_sha512_final(&ctx, nonce);
    summa_crypto__ed_reduce(nonce);

    int64_t R[4][16];
    summa_crypto__ed_scalarmult_base(R, nonce);
    summa_crypto__ed_pack(out_sig, R);

    uint8_t hram[64];
    summa_sha512_init(&ctx);
    summa_sha512_update(&ctx, out_sig, 32u);
    summa_sha512_update(&ctx, pub, 32u);
    if (msg_len > 0u)
        summa_sha512_update(&ctx, msg, msg_len);
    summa_sha512_final(&ctx, hram);
    summa_crypto__ed_reduce(hram);

    int64_t x[64] = {0};
    for (int i = 0; i < 32; ++i)
        x[i] = (int64_t)nonce[i];
    for (int i = 0; i < 32; ++i) {
        for (int j = 0; j < 32; ++j)
            x[i + j] += (int64_t)hram[i] * (int64_t)az[j];
    }
    summa_crypto__ed_modL(out_sig + 32u, x);

    summa_crypto_wipe(az, sizeof(az));
    summa_crypto_wipe(pub, sizeof(pub));
    summa_crypto_wipe(nonce, sizeof(nonce));
    summa_crypto_wipe(hram, sizeof(hram));
    summa_crypto_wipe(x, sizeof(x));
    summa_crypto_wipe(A, sizeof(A));
    summa_crypto_wipe(R, sizeof(R));
    summa_crypto_wipe(&ctx, sizeof(ctx));
}

bool summa_ed25519_verify(const uint8_t sig[64], const void* msg, size_t msg_len, const uint8_t pub[32]) {
    if (!sig || !pub || (msg_len > 0u && !msg))
        return false;
    if (!summa_crypto__ed_is_lt_L(sig + 32u))
        return false;

    int64_t negA[4][16];
    if (!summa_crypto__ed_unpack_neg(negA, pub))
        return false;

    SummaSha512Ctx ctx;
    uint8_t        h[64];
    summa_sha512_init(&ctx);
    summa_sha512_update(&ctx, sig, 32u);
    summa_sha512_update(&ctx, pub, 32u);
    if (msg_len > 0u)
        summa_sha512_update(&ctx, msg, msg_len);
    summa_sha512_final(&ctx, h);
    summa_crypto__ed_reduce(h);

    int64_t p1[4][16], p2[4][16];
    summa_crypto__ed_scalarmult_base(p1, sig + 32u);
    summa_crypto__ed_scalarmult(p2, negA, h);
    summa_crypto__ed_add(p1, p2);

    uint8_t rcheck[32];
    summa_crypto__ed_pack(rcheck, p1);
    return summa_crypto_ct_eq(rcheck, sig, 32u);
}

/* ── RFC 4648 Hex, Base64, & Base64URL Codecs ─────────────────────────────── */

size_t summa_crypto_hex_encode(const uint8_t* src, size_t src_len, char* out, size_t out_cap, bool uppercase) {
    if (src_len > (SIZE_MAX - 1u) / 2u)
        return 0u;
    size_t needed = src_len * 2u;
    if (!out)
        return needed;
    if (out_cap < needed + 1u || (src_len > 0u && !src)) {
        if (out_cap > 0u)
            out[0] = '\0';
        return 0u;
    }

    const char* alpha = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    for (size_t i = 0u; i < src_len; ++i) {
        out[i * 2u + 0u] = alpha[(src[i] >> 4u) & 0x0fu];
        out[i * 2u + 1u] = alpha[src[i] & 0x0fu];
    }
    out[needed] = '\0';
    return needed;
}

static int summa_crypto__hex_nibble(char c) {
    if (c >= '0' && c <= '9')
        return (int)(c - '0');
    if (c >= 'a' && c <= 'f')
        return 10 + (int)(c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (int)(c - 'A');
    return -1;
}

bool summa_crypto_hex_decode(const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len) {
    if (src_len == 0u) {
        if (out_len)
            *out_len = 0u;
        return true;
    }
    if (!src || (src_len & 1u) != 0u)
        return false;

    size_t dec_len = src_len / 2u;
    for (size_t i = 0u; i < src_len; ++i) {
        if (summa_crypto__hex_nibble(src[i]) < 0)
            return false;
    }
    if (out_len)
        *out_len = dec_len;
    if (!out)
        return true;
    if (out_cap < dec_len)
        return false;

    for (size_t i = 0u; i < dec_len; ++i) {
        int hi = summa_crypto__hex_nibble(src[i * 2u + 0u]);
        int lo = summa_crypto__hex_nibble(src[i * 2u + 1u]);
        out[i] = (uint8_t)((hi << 4u) | lo);
    }
    return true;
}

static size_t summa_crypto__b64_encode_impl(
    const uint8_t* src, size_t src_len, char* out, size_t out_cap, const char* alpha, bool pad) {
    if (src_len > ((SIZE_MAX - 4u) / 4u) * 3u)
        return 0u;
    size_t full_groups = src_len / 3u;
    size_t rem         = src_len % 3u;
    size_t needed      = full_groups * 4u + (rem ? (pad ? 4u : rem + 1u) : 0u);
    if (!out)
        return needed;
    if (out_cap < needed + 1u || (src_len > 0u && !src)) {
        if (out_cap > 0u)
            out[0] = '\0';
        return 0u;
    }

    size_t pos = 0u;
    for (size_t i = 0u; i < src_len; i += 3u) {
        size_t   avail = src_len - i;
        uint32_t b0    = src[i];
        uint32_t b1    = (avail > 1u) ? src[i + 1u] : 0u;
        uint32_t b2    = (avail > 2u) ? src[i + 2u] : 0u;
        uint32_t v     = (b0 << 16u) | (b1 << 8u) | b2;

        out[pos++] = alpha[(v >> 18u) & 0x3fu];
        out[pos++] = alpha[(v >> 12u) & 0x3fu];
        if (avail > 1u)
            out[pos++] = alpha[(v >> 6u) & 0x3fu];
        else if (pad)
            out[pos++] = '=';
        if (avail > 2u)
            out[pos++] = alpha[v & 0x3fu];
        else if (pad)
            out[pos++] = '=';
    }
    out[pos] = '\0';
    return pos;
}

static int summa_crypto__b64_val(unsigned char c, bool urlsafe) {
    if (c >= 'A' && c <= 'Z')
        return (int)(c - 'A');
    if (c >= 'a' && c <= 'z')
        return 26 + (int)(c - 'a');
    if (c >= '0' && c <= '9')
        return 52 + (int)(c - '0');
    if (!urlsafe) {
        if (c == '+')
            return 62;
        if (c == '/')
            return 63;
    } else {
        if (c == '-')
            return 62;
        if (c == '_')
            return 63;
    }
    return -1;
}

static bool summa_crypto__b64_decode_impl(
    const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len, bool urlsafe) {
    if (src_len == 0u) {
        if (out_len)
            *out_len = 0u;
        return true;
    }
    if (!src)
        return false;

    size_t eff_len = src_len;
    if (!urlsafe) {
        if ((src_len & 3u) != 0u)
            return false;
        if (src[src_len - 1u] == '=') {
            eff_len--;
            if (src[src_len - 2u] == '=')
                eff_len--;
        }
    } else {
        if ((src_len & 3u) == 0u) {
            if (src[src_len - 1u] == '=') {
                eff_len--;
                if (src[src_len - 2u] == '=')
                    eff_len--;
            }
        }
        if ((eff_len & 3u) == 1u)
            return false;
    }

    size_t rem = eff_len & 3u;
    if (rem == 1u)
        return false;

    for (size_t i = 0u; i < eff_len; ++i) {
        if (summa_crypto__b64_val((unsigned char)src[i], urlsafe) < 0)
            return false;
    }

    /* RFC 4648 §3.5: non-significant trailing bits before '=' must be zero. */
    if (rem == 2u) {
        int v1 = summa_crypto__b64_val((unsigned char)src[eff_len - 1u], urlsafe);
        if ((v1 & 0x0f) != 0)
            return false;
    } else if (rem == 3u) {
        int v2 = summa_crypto__b64_val((unsigned char)src[eff_len - 1u], urlsafe);
        if ((v2 & 0x03) != 0)
            return false;
    }

    size_t dec_len = (eff_len / 4u) * 3u + (rem ? (rem - 1u) : 0u);
    if (out_len)
        *out_len = dec_len;
    if (!out)
        return true;
    if (out_cap < dec_len)
        return false;

    size_t ipos = 0u;
    size_t opos = 0u;
    while (ipos + 4u <= eff_len) {
        uint32_t v0 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 0u], urlsafe);
        uint32_t v1 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 1u], urlsafe);
        uint32_t v2 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 2u], urlsafe);
        uint32_t v3 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 3u], urlsafe);
        uint32_t w  = (v0 << 18u) | (v1 << 12u) | (v2 << 6u) | v3;
        out[opos++] = (uint8_t)(w >> 16u);
        out[opos++] = (uint8_t)(w >> 8u);
        out[opos++] = (uint8_t)w;
        ipos += 4u;
    }
    if (rem == 2u) {
        uint32_t v0 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 0u], urlsafe);
        uint32_t v1 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 1u], urlsafe);
        out[opos++] = (uint8_t)((v0 << 2u) | (v1 >> 4u));
    } else if (rem == 3u) {
        uint32_t v0 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 0u], urlsafe);
        uint32_t v1 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 1u], urlsafe);
        uint32_t v2 = (uint32_t)summa_crypto__b64_val((unsigned char)src[ipos + 2u], urlsafe);
        out[opos++] = (uint8_t)((v0 << 2u) | (v1 >> 4u));
        out[opos++] = (uint8_t)(((v1 & 0x0fu) << 4u) | (v2 >> 2u));
    }
    return true;
}

size_t summa_crypto_base64_encode(const uint8_t* src, size_t src_len, char* out, size_t out_cap) {
    static const char ALPHA[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return summa_crypto__b64_encode_impl(src, src_len, out, out_cap, ALPHA, true);
}

bool summa_crypto_base64_decode(const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len) {
    return summa_crypto__b64_decode_impl(src, src_len, out, out_cap, out_len, false);
}

size_t summa_crypto_base64url_encode(const uint8_t* src, size_t src_len, char* out, size_t out_cap, bool pad) {
    static const char ALPHA[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    return summa_crypto__b64_encode_impl(src, src_len, out, out_cap, ALPHA, pad);
}

bool summa_crypto_base64url_decode(const char* src, size_t src_len, uint8_t* out, size_t out_cap, size_t* out_len) {
    return summa_crypto__b64_decode_impl(src, src_len, out, out_cap, out_len, true);
}

#endif /* SUMMA_CRYPTO_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CRYPTO_IMPLEMENTATION */
