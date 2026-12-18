#ifndef SUMMA_CRYPTO_SCHEME_H
#define SUMMA_CRYPTO_SCHEME_H

/*
 * summa/crypto/crypto_scheme.h — (summa crypto) R7RS Scheme bindings.
 *
 * Exposes native procedures over bytevectors and strings:
 *   crypto-ct-eq?, crypto-random-bytes,
 *   sha1, sha256, sha512,
 *   hmac-sha256, hmac-sha256-verify?, hmac-sha512, hmac-sha512-verify?,
 *   hkdf-sha256, pbkdf2-hmac-sha256,
 *   chacha20-xor, chacha20-poly1305-encrypt, chacha20-poly1305-decrypt,
 *   x25519-public-key, x25519,
 *   ed25519-public-key, ed25519-sign, ed25519-verify?,
 *   hex-encode, hex-decode,
 *   base64-encode, base64-decode,
 *   base64url-encode, base64url-decode
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CRYPTO_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_CRYPTO_SCHEME_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <summa/crypto/crypto.h>
#include <summa/scheme/scheme.h>

/* Registers (summa crypto) procedures into `env`. */
bool summa_crypto_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_CRYPTO_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CRYPTO_SCHEME_IMPLEMENTATION
#ifndef SUMMA_CRYPTO_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_CRYPTO_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_CRYPTO_SCM_MAX_BYTES 1048576u
#define SUMMA_CRYPTO_SCM_MAX_PBKDF2_ITERS 10000000u

static bool
summa_crypto_scm__bytes(const SummaSchemeValue* val, const uint8_t** out_ptr, size_t* out_len, bool allow_false) {
    if (!val || !out_ptr || !out_len)
        return false;
    if (val->type == SummaSchemeBytevectorType && val->value.bytevector.value) {
        *out_ptr = val->value.bytevector.value->data;
        *out_len = val->value.bytevector.value->length;
        return true;
    }
    if (val->type == SummaSchemeStringType && val->value.string.value) {
        *out_ptr = (const uint8_t*)(val->value.string.value->value ? val->value.string.value->value : "");
        *out_len = val->value.string.value->length;
        return true;
    }
    if (allow_false && val->type == SummaSchemeBooleanType && !summa_scheme_truthy(val)) {
        *out_ptr = nullptr;
        *out_len = 0u;
        return true;
    }
    return false;
}

static SummaSchemeError summa_crypto_scm__ret_bv(const uint8_t* bytes, size_t len, SummaSchemeValue* out) {
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(bytes, len);
    if (!bv)
        return summa_make_error("crypto - out of memory allocating bytevector");
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm__ret_str(const char* str, size_t len, SummaSchemeValue* out) {
    SummaString s = summa_scheme_string_make_n(str ? str : "", len);
    if (!s)
        return summa_make_error("crypto - out of memory allocating string");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static bool summa_crypto_scm__nonneg_i64(const SummaSchemeValue* v, int64_t* out) {
    return v && v->type == SummaSchemeIntegerType && summa_scheme_number_to_i64(v, out) && *out >= 0;
}

/* ── Constant-Time Compare & OS CSPRNG ────────────────────────────────────── */

static SummaSchemeError summa_crypto_scm_ct_eq([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("crypto-ct-eq? - expects 2 bytevector/string arguments");
    const uint8_t *a = nullptr, *b = nullptr;
    size_t         alen = 0u, blen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &a, &alen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &b, &blen, false)) {
        return summa_make_error("crypto-ct-eq? - arguments must be bytevectors or strings");
    }
    bool eq = (alen == blen) && summa_crypto_ct_eq(a, b, alen);
    *out    = summa_make_scheme_boolean(eq);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_random_bytes([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("crypto-random-bytes - expects 1 integer length argument");
    int64_t len = 0;
    if (!summa_crypto_scm__nonneg_i64(&args->value[0], &len) || len > (int64_t)SUMMA_CRYPTO_SCM_MAX_BYTES)
        return summa_make_error("crypto-random-bytes - length must be an integer in 0..1048576");

    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make((size_t)len, 0u);
    if (!bv)
        return summa_make_error("crypto-random-bytes - out of memory");
    if (!summa_crypto_random_bytes(bv->data, (size_t)len)) {
        summa_scheme_bytevector_release(bv);
        return summa_make_error("crypto-random-bytes - OS CSPRNG failed");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

/* ── Hashes ───────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_crypto_scm_sha1([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sha1 - expects 1 bytevector/string argument");
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("sha1 - expected bytevector or string");
    uint8_t digest[SUMMA_CRYPTO_SHA1_DIGEST_SIZE];
    summa_sha1(ptr, len, digest);
    return summa_crypto_scm__ret_bv(digest, sizeof(digest), out);
}

static SummaSchemeError summa_crypto_scm_sha256([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sha256 - expects 1 bytevector/string argument");
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("sha256 - expected bytevector or string");
    uint8_t digest[SUMMA_CRYPTO_SHA256_DIGEST_SIZE];
    summa_sha256(ptr, len, digest);
    return summa_crypto_scm__ret_bv(digest, sizeof(digest), out);
}

static SummaSchemeError summa_crypto_scm_sha512([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sha512 - expects 1 bytevector/string argument");
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("sha512 - expected bytevector or string");
    uint8_t digest[SUMMA_CRYPTO_SHA512_DIGEST_SIZE];
    summa_sha512(ptr, len, digest);
    return summa_crypto_scm__ret_bv(digest, sizeof(digest), out);
}

/* ── HMAC, HKDF, & PBKDF2 ─────────────────────────────────────────────────── */

static SummaSchemeError summa_crypto_scm_hmac256([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("hmac-sha256 - expects (key data)");
    const uint8_t *key = nullptr, *data = nullptr;
    size_t         klen = 0u, dlen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &data, &dlen, false)) {
        return summa_make_error("hmac-sha256 - arguments must be bytevectors or strings");
    }
    uint8_t mac[SUMMA_CRYPTO_SHA256_DIGEST_SIZE];
    summa_hmac_sha256(key, klen, data, dlen, mac);
    return summa_crypto_scm__ret_bv(mac, sizeof(mac), out);
}

static SummaSchemeError summa_crypto_scm_hmac256_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("hmac-sha256-verify? - expects (key data expected-mac)");
    const uint8_t *key = nullptr, *data = nullptr, *mac = nullptr;
    size_t         klen = 0u, dlen = 0u, mlen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &data, &dlen, false) ||
        !summa_crypto_scm__bytes(&args->value[2], &mac, &mlen, false)) {
        return summa_make_error("hmac-sha256-verify? - arguments must be bytevectors or strings");
    }
    bool ok = (mlen == SUMMA_CRYPTO_SHA256_DIGEST_SIZE) && summa_hmac_sha256_verify(key, klen, data, dlen, mac);
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_hmac512([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("hmac-sha512 - expects (key data)");
    const uint8_t *key = nullptr, *data = nullptr;
    size_t         klen = 0u, dlen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &data, &dlen, false)) {
        return summa_make_error("hmac-sha512 - arguments must be bytevectors or strings");
    }
    uint8_t mac[SUMMA_CRYPTO_SHA512_DIGEST_SIZE];
    summa_hmac_sha512(key, klen, data, dlen, mac);
    return summa_crypto_scm__ret_bv(mac, sizeof(mac), out);
}

static SummaSchemeError summa_crypto_scm_hmac512_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("hmac-sha512-verify? - expects (key data expected-mac)");
    const uint8_t *key = nullptr, *data = nullptr, *mac = nullptr;
    size_t         klen = 0u, dlen = 0u, mlen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &data, &dlen, false) ||
        !summa_crypto_scm__bytes(&args->value[2], &mac, &mlen, false)) {
        return summa_make_error("hmac-sha512-verify? - arguments must be bytevectors or strings");
    }
    bool ok = (mlen == SUMMA_CRYPTO_SHA512_DIGEST_SIZE) && summa_hmac_sha512_verify(key, klen, data, dlen, mac);
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_hkdf256([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 4u)
        return summa_make_error("hkdf-sha256 - expects (salt ikm info out-len)");
    const uint8_t *salt = nullptr, *ikm = nullptr, *info = nullptr;
    size_t         slen = 0u, ilen = 0u, infolen = 0u;
    int64_t        okm_len = 0;
    if (!summa_crypto_scm__bytes(&args->value[0], &salt, &slen, true) ||
        !summa_crypto_scm__bytes(&args->value[1], &ikm, &ilen, false) ||
        !summa_crypto_scm__bytes(&args->value[2], &info, &infolen, true) ||
        !summa_crypto_scm__nonneg_i64(&args->value[3], &okm_len) ||
        okm_len > (int64_t)(255u * SUMMA_CRYPTO_SHA256_DIGEST_SIZE)) {
        return summa_make_error("hkdf-sha256 - invalid arguments or out-len > 8160");
    }

    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make((size_t)okm_len, 0u);
    if (!bv)
        return summa_make_error("hkdf-sha256 - out of memory");
    if (!summa_hkdf_sha256(salt, slen, ikm, ilen, info, infolen, bv->data, (size_t)okm_len)) {
        summa_scheme_bytevector_release(bv);
        return summa_make_error("hkdf-sha256 - key derivation failed");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_pbkdf2([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 4u)
        return summa_make_error("pbkdf2-hmac-sha256 - expects (password salt iterations out-len)");
    const uint8_t *pw = nullptr, *salt = nullptr;
    size_t         pwlen = 0u, slen = 0u;
    int64_t        iters = 0, okm_len = 0;
    if (!summa_crypto_scm__bytes(&args->value[0], &pw, &pwlen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &salt, &slen, true) ||
        !summa_crypto_scm__nonneg_i64(&args->value[2], &iters) || iters < 1 ||
        iters > (int64_t)SUMMA_CRYPTO_SCM_MAX_PBKDF2_ITERS ||
        !summa_crypto_scm__nonneg_i64(&args->value[3], &okm_len) || okm_len > (int64_t)SUMMA_CRYPTO_SCM_MAX_BYTES) {
        return summa_make_error("pbkdf2-hmac-sha256 - invalid arguments");
    }

    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make((size_t)okm_len, 0u);
    if (!bv)
        return summa_make_error("pbkdf2-hmac-sha256 - out of memory");
    if (!summa_pbkdf2_hmac_sha256(pw, pwlen, salt, slen, (uint32_t)iters, bv->data, (size_t)okm_len)) {
        summa_scheme_bytevector_release(bv);
        return summa_make_error("pbkdf2-hmac-sha256 - key derivation failed");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

/* ── ChaCha20 & ChaCha20-Poly1305 AEAD ────────────────────────────────────── */

static SummaSchemeError summa_crypto_scm_chacha20_xor([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 4u)
        return summa_make_error("chacha20-xor - expects (key nonce counter data)");
    const uint8_t *key = nullptr, *nonce = nullptr, *data = nullptr;
    size_t         klen = 0u, nlen = 0u, dlen = 0u;
    int64_t        ctr = 0;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) || klen != SUMMA_CRYPTO_CHACHA20_KEY_SIZE ||
        !summa_crypto_scm__bytes(&args->value[1], &nonce, &nlen, false) || nlen != SUMMA_CRYPTO_CHACHA20_NONCE_SIZE ||
        !summa_crypto_scm__nonneg_i64(&args->value[2], &ctr) || ctr > (int64_t)UINT32_MAX ||
        !summa_crypto_scm__bytes(&args->value[3], &data, &dlen, false)) {
        return summa_make_error("chacha20-xor - expected 32B key, 12B nonce, u32 counter, and bytevector/string data");
    }

    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make(dlen, 0u);
    if (!bv)
        return summa_make_error("chacha20-xor - out of memory");
    if (dlen > 0u)
        summa_chacha20_xor(key, nonce, (uint32_t)ctr, data, bv->data, dlen);
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_aead_encrypt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 4u)
        return summa_make_error("chacha20-poly1305-encrypt - expects (key nonce aad plaintext)");
    const uint8_t *key = nullptr, *nonce = nullptr, *aad = nullptr, *pt = nullptr;
    size_t         klen = 0u, nlen = 0u, alen = 0u, plen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) || klen != SUMMA_CRYPTO_CHACHA20_KEY_SIZE ||
        !summa_crypto_scm__bytes(&args->value[1], &nonce, &nlen, false) || nlen != SUMMA_CRYPTO_CHACHA20_NONCE_SIZE ||
        !summa_crypto_scm__bytes(&args->value[2], &aad, &alen, true) ||
        !summa_crypto_scm__bytes(&args->value[3], &pt, &plen, true)) {
        return summa_make_error("chacha20-poly1305-encrypt - expected 32B key, 12B nonce, aad, and plaintext");
    }

    SummaSchemeBytevectorData ct_bv  = summa_scheme_bytevector_make(plen, 0u);
    SummaSchemeBytevectorData tag_bv = summa_scheme_bytevector_make(SUMMA_CRYPTO_POLY1305_TAG_SIZE, 0u);
    if (!ct_bv || !tag_bv) {
        if (ct_bv)
            summa_scheme_bytevector_release(ct_bv);
        if (tag_bv)
            summa_scheme_bytevector_release(tag_bv);
        return summa_make_error("chacha20-poly1305-encrypt - out of memory");
    }

    if (!summa_chacha20_poly1305_encrypt(key, nonce, aad, alen, pt, plen, ct_bv->data, tag_bv->data)) {
        summa_scheme_bytevector_release(ct_bv);
        summa_scheme_bytevector_release(tag_bv);
        return summa_make_error("chacha20-poly1305-encrypt - encryption failed");
    }

    SummaSchemeValue pair =
        summa_scheme_pair_make(summa_make_scheme_bytevector(ct_bv), summa_make_scheme_bytevector(tag_bv));
    *out = pair;
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_aead_decrypt([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 5u)
        return summa_make_error("chacha20-poly1305-decrypt - expects (key nonce aad ciphertext tag)");
    const uint8_t *key = nullptr, *nonce = nullptr, *aad = nullptr, *ct = nullptr, *tag = nullptr;
    size_t         klen = 0u, nlen = 0u, alen = 0u, clen = 0u, tlen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &key, &klen, false) || klen != SUMMA_CRYPTO_CHACHA20_KEY_SIZE ||
        !summa_crypto_scm__bytes(&args->value[1], &nonce, &nlen, false) || nlen != SUMMA_CRYPTO_CHACHA20_NONCE_SIZE ||
        !summa_crypto_scm__bytes(&args->value[2], &aad, &alen, true) ||
        !summa_crypto_scm__bytes(&args->value[3], &ct, &clen, true) ||
        !summa_crypto_scm__bytes(&args->value[4], &tag, &tlen, false) || tlen != SUMMA_CRYPTO_POLY1305_TAG_SIZE) {
        return summa_make_error("chacha20-poly1305-decrypt - expected 32B key, 12B nonce, aad, ciphertext, 16B tag");
    }

    SummaSchemeBytevectorData pt_bv = summa_scheme_bytevector_make(clen, 0u);
    if (!pt_bv)
        return summa_make_error("chacha20-poly1305-decrypt - out of memory");
    if (!summa_chacha20_poly1305_decrypt(key, nonce, aad, alen, ct, clen, tag, pt_bv->data)) {
        summa_scheme_bytevector_release(pt_bv);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_bytevector(pt_bv);
    return summa_success();
}

/* ── X25519 & Ed25519 ─────────────────────────────────────────────────────── */

static SummaSchemeError summa_crypto_scm_x25519_pub([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("x25519-public-key - expects 32-byte scalar");
    const uint8_t* scalar = nullptr;
    size_t         slen   = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &scalar, &slen, false) || slen != SUMMA_CRYPTO_X25519_KEY_SIZE)
        return summa_make_error("x25519-public-key - scalar must be 32 bytes");
    uint8_t pub[SUMMA_CRYPTO_X25519_KEY_SIZE];
    summa_x25519_public_key(pub, scalar);
    return summa_crypto_scm__ret_bv(pub, sizeof(pub), out);
}

static SummaSchemeError summa_crypto_scm_x25519([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("x25519 - expects (scalar peer-pub)");
    const uint8_t *scalar = nullptr, *peer = nullptr;
    size_t         slen = 0u, plen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &scalar, &slen, false) || slen != SUMMA_CRYPTO_X25519_KEY_SIZE ||
        !summa_crypto_scm__bytes(&args->value[1], &peer, &plen, false) || plen != SUMMA_CRYPTO_X25519_KEY_SIZE) {
        return summa_make_error("x25519 - expected 32-byte scalar and 32-byte peer public key");
    }
    uint8_t shared[SUMMA_CRYPTO_X25519_KEY_SIZE];
    if (!summa_x25519(shared, scalar, peer)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeError err = summa_crypto_scm__ret_bv(shared, sizeof(shared), out);
    summa_crypto_wipe(shared, sizeof(shared));
    return err;
}

static SummaSchemeError summa_crypto_scm_ed25519_pub([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ed25519-public-key - expects 32-byte seed");
    const uint8_t* seed = nullptr;
    size_t         slen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &seed, &slen, false) || slen != SUMMA_CRYPTO_ED25519_SEED_SIZE)
        return summa_make_error("ed25519-public-key - seed must be 32 bytes");
    uint8_t pub[SUMMA_CRYPTO_ED25519_PUBLIC_KEY_SIZE];
    summa_ed25519_public_key(pub, seed);
    return summa_crypto_scm__ret_bv(pub, sizeof(pub), out);
}

static SummaSchemeError summa_crypto_scm_ed25519_sign([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("ed25519-sign - expects (message seed)");
    const uint8_t *msg = nullptr, *seed = nullptr;
    size_t         mlen = 0u, slen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &msg, &mlen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &seed, &slen, false) || slen != SUMMA_CRYPTO_ED25519_SEED_SIZE) {
        return summa_make_error("ed25519-sign - expected message and 32-byte seed");
    }
    uint8_t sig[SUMMA_CRYPTO_ED25519_SIGNATURE_SIZE];
    summa_ed25519_sign(sig, msg, mlen, seed);
    return summa_crypto_scm__ret_bv(sig, sizeof(sig), out);
}

static SummaSchemeError summa_crypto_scm_ed25519_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("ed25519-verify? - expects (sig message pub)");
    const uint8_t *sig = nullptr, *msg = nullptr, *pub = nullptr;
    size_t         slen = 0u, mlen = 0u, plen = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &sig, &slen, false) ||
        !summa_crypto_scm__bytes(&args->value[1], &msg, &mlen, false) ||
        !summa_crypto_scm__bytes(&args->value[2], &pub, &plen, false)) {
        return summa_make_error("ed25519-verify? - arguments must be bytevectors or strings");
    }
    bool ok = (slen == SUMMA_CRYPTO_ED25519_SIGNATURE_SIZE) && (plen == SUMMA_CRYPTO_ED25519_PUBLIC_KEY_SIZE) &&
              summa_ed25519_verify(sig, msg, mlen, pub);
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

/* ── RFC 4648 Hex, Base64, & Base64URL ────────────────────────────────────── */

static SummaSchemeError summa_crypto_scm_hex_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u))
        return summa_make_error("hex-encode - expects (data [uppercase?])");
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("hex-encode - expected bytevector or string");
    bool   upper = (args->length == 2u) && summa_scheme_truthy(&args->value[1]);
    size_t need  = summa_crypto_hex_encode(ptr, len, nullptr, 0u, upper);
    char*  buf   = (char*)malloc(need + 1u);
    if (!buf)
        return summa_make_error("hex-encode - out of memory");
    size_t           n   = summa_crypto_hex_encode(ptr, len, buf, need + 1u, upper);
    SummaSchemeError err = summa_crypto_scm__ret_str(buf, n, out);
    free(buf);
    return err;
}

static SummaSchemeError summa_crypto_scm_hex_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("hex-decode - expects 1 string/bytevector argument");
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("hex-decode - expected string or bytevector");
    size_t out_len = 0u;
    if (!summa_crypto_hex_decode((const char*)ptr, len, nullptr, 0u, &out_len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make(out_len, 0u);
    if (!bv)
        return summa_make_error("hex-decode - out of memory");
    if (!summa_crypto_hex_decode((const char*)ptr, len, bv->data, out_len, &out_len)) {
        summa_scheme_bytevector_release(bv);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_b64_encode_common(const SummaList args, bool urlsafe, SummaSchemeValue* out) {
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("base64-encode - expected bytevector or string");
    bool   pad  = urlsafe ? ((args->length == 2u) && summa_scheme_truthy(&args->value[1])) : true;
    size_t need = urlsafe ? summa_crypto_base64url_encode(ptr, len, nullptr, 0u, pad)
                          : summa_crypto_base64_encode(ptr, len, nullptr, 0u);
    char*  buf  = (char*)malloc(need + 1u);
    if (!buf)
        return summa_make_error("base64-encode - out of memory");
    size_t           n   = urlsafe ? summa_crypto_base64url_encode(ptr, len, buf, need + 1u, pad)
                                   : summa_crypto_base64_encode(ptr, len, buf, need + 1u);
    SummaSchemeError err = summa_crypto_scm__ret_str(buf, n, out);
    free(buf);
    return err;
}

static SummaSchemeError summa_crypto_scm_b64_decode_common(const SummaList args, bool urlsafe, SummaSchemeValue* out) {
    if (!args || args->length != 1u)
        return summa_make_error("base64-decode - expects 1 string/bytevector argument");
    const uint8_t* ptr = nullptr;
    size_t         len = 0u;
    if (!summa_crypto_scm__bytes(&args->value[0], &ptr, &len, false))
        return summa_make_error("base64-decode - expected string or bytevector");
    size_t out_len = 0u;
    bool   ok      = urlsafe ? summa_crypto_base64url_decode((const char*)ptr, len, nullptr, 0u, &out_len)
                             : summa_crypto_base64_decode((const char*)ptr, len, nullptr, 0u, &out_len);
    if (!ok) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make(out_len, 0u);
    if (!bv)
        return summa_make_error("base64-decode - out of memory");
    ok = urlsafe ? summa_crypto_base64url_decode((const char*)ptr, len, bv->data, out_len, &out_len)
                 : summa_crypto_base64_decode((const char*)ptr, len, bv->data, out_len, &out_len);
    if (!ok) {
        summa_scheme_bytevector_release(bv);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_crypto_scm_base64_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("base64-encode - expects 1 bytevector/string argument");
    return summa_crypto_scm_b64_encode_common(args, false, out);
}

static SummaSchemeError summa_crypto_scm_base64_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    return summa_crypto_scm_b64_decode_common(args, false, out);
}

static SummaSchemeError summa_crypto_scm_base64url_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u))
        return summa_make_error("base64url-encode - expects (data [pad?])");
    return summa_crypto_scm_b64_encode_common(args, true, out);
}

static SummaSchemeError summa_crypto_scm_base64url_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    return summa_crypto_scm_b64_decode_common(args, true, out);
}

/* ── Registration ─────────────────────────────────────────────────────────── */

bool summa_crypto_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"crypto-ct-eq?", summa_crypto_scm_ct_eq},
        {"crypto-random-bytes", summa_crypto_scm_random_bytes},
        {"sha1", summa_crypto_scm_sha1},
        {"sha256", summa_crypto_scm_sha256},
        {"sha512", summa_crypto_scm_sha512},
        {"hmac-sha256", summa_crypto_scm_hmac256},
        {"hmac-sha256-verify?", summa_crypto_scm_hmac256_verify},
        {"hmac-sha512", summa_crypto_scm_hmac512},
        {"hmac-sha512-verify?", summa_crypto_scm_hmac512_verify},
        {"hkdf-sha256", summa_crypto_scm_hkdf256},
        {"pbkdf2-hmac-sha256", summa_crypto_scm_pbkdf2},
        {"chacha20-xor", summa_crypto_scm_chacha20_xor},
        {"chacha20-poly1305-encrypt", summa_crypto_scm_aead_encrypt},
        {"chacha20-poly1305-decrypt", summa_crypto_scm_aead_decrypt},
        {"x25519-public-key", summa_crypto_scm_x25519_pub},
        {"x25519", summa_crypto_scm_x25519},
        {"ed25519-public-key", summa_crypto_scm_ed25519_pub},
        {"ed25519-sign", summa_crypto_scm_ed25519_sign},
        {"ed25519-verify?", summa_crypto_scm_ed25519_verify},
        {"hex-encode", summa_crypto_scm_hex_encode},
        {"hex-decode", summa_crypto_scm_hex_decode},
        {"base64-encode", summa_crypto_scm_base64_encode},
        {"base64-decode", summa_crypto_scm_base64_decode},
        {"base64url-encode", summa_crypto_scm_base64url_encode},
        {"base64url-decode", summa_crypto_scm_base64url_decode},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_CRYPTO_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CRYPTO_SCHEME_IMPLEMENTATION */
