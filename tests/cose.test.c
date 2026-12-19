#define SUMMA_CBOR_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_COSE_IMPLEMENTATION

#include <summa/crypto/cose.h>
#include <summa/crypto/cose.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t* ScopedBytes;
static void      destroy_bytes(ScopedBytes p) {
    free(p);
}
#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, init, destroy_bytes)

static void destroy_cose_res(SummaCoseResult r) {
    summa_cose_result_free(&r);
}
#define SCOPED_COSE_RES(var) SUMMA_TEST_SCOPED_VALUE(SummaCoseResult, var, (SummaCoseResult){0}, destroy_cose_res)

static void destroy_cwt(SummaCwtClaims c) {
    summa_cwt_claims_free(&c);
}
#define SCOPED_CWT(var) SUMMA_TEST_SCOPED_VALUE(SummaCwtClaims, var, (SummaCwtClaims){0}, destroy_cwt)

void test_cose_sign1_ed25519_and_tamper_detection(void) {
    uint8_t seed[32]  = {1, 2, 3, 4};
    uint8_t seed2[32] = {9, 8, 7, 6};
    uint8_t pub[32], pub2[32];
    summa_ed25519_public_key(pub, seed);
    summa_ed25519_public_key(pub2, seed2);

    const uint8_t         payload[] = "hello-cose-sign1";
    const uint8_t         aad[]     = "ctx-v1";
    const uint8_t         kid[]     = "k1";
    SummaCoseHeaderParams p         = {
        .kid               = kid,
        .kid_len           = 2u,
        .content_type_text = "text/plain",
        .tagged            = true,
    };

    uint8_t* raw = nullptr;
    size_t   len = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_sign1_ed25519(payload, 16u, seed, aad, 6u, &p, &raw, &len));

    SCOPED_BYTES(msg, raw) {
        SCOPED_COSE_RES(vr) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_verify1_ed25519(msg, len, pub, aad, 6u, &vr));
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ALG_EDDSA, vr.alg);
            SUMMA_TEST_ASSERT_EQ(16u, vr.len);
            SUMMA_TEST_ASSERT(memcmp(vr.data, payload, 16u) == 0);
            SUMMA_TEST_ASSERT_EQ(2u, vr.kid_len);
            SUMMA_TEST_ASSERT(memcmp(vr.kid, kid, 2u) == 0);
            SUMMA_TEST_ASSERT_EQ_STR("text/plain", vr.content_type);
        }

        /* Wrong key, wrong AAD, tampered signature byte rejected */
        SCOPED_COSE_RES(bad1) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_BAD_SIGNATURE,
                                 summa_cose_verify1_ed25519(msg, len, pub2, aad, 6u, &bad1));
        }
        SCOPED_COSE_RES(bad2) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_BAD_SIGNATURE,
                                 summa_cose_verify1_ed25519(msg, len, pub, (const uint8_t*)"bad", 3u, &bad2));
        }
        msg[len - 1u] ^= 0x01u;
        SCOPED_COSE_RES(bad3) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_BAD_SIGNATURE,
                                 summa_cose_verify1_ed25519(msg, len, pub, aad, 6u, &bad3));
        }
    }

    /* Untagged variant */
    p.tagged    = false;
    uint8_t* ur = nullptr;
    size_t   ul = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_sign1_ed25519(payload, 16u, seed, nullptr, 0u, &p, &ur, &ul));
    SCOPED_BYTES(umsg, ur) {
        SUMMA_TEST_ASSERT(umsg[0] == 0x84u); /* CBOR array of length 4 */
        SCOPED_COSE_RES(vr) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_verify1_ed25519(umsg, ul, pub, nullptr, 0u, &vr));
            SUMMA_TEST_ASSERT_EQ(16u, vr.len);
        }
    }
}

void test_cose_mac0_hmac256_and_hmac512(void) {
    const uint8_t key[]     = "shared-mac-secret-key-0123456789";
    const uint8_t wrong[]   = "different-secret-key-9876543210!";
    const uint8_t payload[] = "mac-protected-body";
    const uint8_t aad[]     = "hdr-aad";

    int64_t algs[2] = {SUMMA_COSE_ALG_HMAC_256_256, SUMMA_COSE_ALG_HMAC_512_512};
    for (int i = 0; i < 2; ++i) {
        uint8_t* raw = nullptr;
        size_t   len = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK,
                             summa_cose_mac0_create(algs[i], payload, 18u, key, 32u, aad, 7u, nullptr, &raw, &len));
        SCOPED_BYTES(msg, raw) {
            SCOPED_COSE_RES(vr) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_mac0_verify(msg, len, key, 32u, aad, 7u, &vr));
                SUMMA_TEST_ASSERT_EQ(algs[i], vr.alg);
                SUMMA_TEST_ASSERT_EQ(18u, vr.len);
                SUMMA_TEST_ASSERT(memcmp(vr.data, payload, 18u) == 0);
            }
            SCOPED_COSE_RES(bad1) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_BAD_MAC,
                                     summa_cose_mac0_verify(msg, len, wrong, 32u, aad, 7u, &bad1));
            }
            SCOPED_COSE_RES(bad2) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_BAD_MAC,
                                     summa_cose_mac0_verify(msg, len, key, 32u, nullptr, 0u, &bad2));
            }
        }
    }
}

void test_cose_encrypt0_chacha20_poly1305(void) {
    uint8_t       key[32]   = {0x42};
    uint8_t       wrong[32] = {0x99};
    uint8_t       iv[12]    = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const uint8_t pt[]      = "top secret COSE payload";
    const uint8_t aad[]     = "outer-context";

    uint8_t* raw1 = nullptr;
    size_t   len1 = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK,
                         summa_cose_encrypt0_chacha20(pt, 23u, key, iv, aad, 13u, nullptr, &raw1, &len1));
    SCOPED_BYTES(msg, raw1) {
        SCOPED_COSE_RES(dr) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_decrypt0_chacha20(msg, len1, key, aad, 13u, &dr));
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ALG_CHACHA20_POLY1305, dr.alg);
            SUMMA_TEST_ASSERT(dr.has_iv && memcmp(dr.iv, iv, 12u) == 0);
            SUMMA_TEST_ASSERT_EQ(23u, dr.len);
            SUMMA_TEST_ASSERT(memcmp(dr.data, pt, 23u) == 0);
        }
        SCOPED_COSE_RES(bad1) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_DECRYPT_FAILED,
                                 summa_cose_decrypt0_chacha20(msg, len1, wrong, aad, 13u, &bad1));
        }
        SCOPED_COSE_RES(bad2) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_DECRYPT_FAILED,
                                 summa_cose_decrypt0_chacha20(msg, len1, key, nullptr, 0u, &bad2));
        }
        msg[len1 - 1u] ^= 0x80u;
        SCOPED_COSE_RES(bad3) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_DECRYPT_FAILED,
                                 summa_cose_decrypt0_chacha20(msg, len1, key, aad, 13u, &bad3));
        }
    }

    /* Random IV path */
    uint8_t* raw2 = nullptr;
    size_t   len2 = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK,
                         summa_cose_encrypt0_chacha20(pt, 23u, key, nullptr, nullptr, 0u, nullptr, &raw2, &len2));
    SCOPED_BYTES(msg2, raw2) {
        SCOPED_COSE_RES(dr2) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_decrypt0_chacha20(msg2, len2, key, nullptr, 0u, &dr2));
            SUMMA_TEST_ASSERT_EQ(23u, dr2.len);
            SUMMA_TEST_ASSERT(memcmp(dr2.data, pt, 23u) == 0);
        }
    }
}

void test_cose_key_okp_and_symmetric_roundtrip(void) {
    uint8_t       seed[32] = {7};
    uint8_t       pub[32];
    const uint8_t kid[] = "ed-key-1";
    summa_ed25519_public_key(pub, seed);

    uint8_t* kbuf = nullptr;
    size_t   klen = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_key_encode_ed25519(pub, seed, kid, 8u, &kbuf, &klen));
    SCOPED_BYTES(okp_cbor, kbuf) {
        uint8_t  out_pub[32], out_seed[32];
        bool     has_seed = false;
        uint8_t* out_kid  = nullptr;
        size_t   kid_len  = 0u;
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_COSE_OK,
            summa_cose_key_decode_ed25519(okp_cbor, klen, out_pub, out_seed, &has_seed, &out_kid, &kid_len));
        SCOPED_BYTES(okid, out_kid) {
            SUMMA_TEST_ASSERT(has_seed);
            SUMMA_TEST_ASSERT(memcmp(out_pub, pub, 32u) == 0);
            SUMMA_TEST_ASSERT(memcmp(out_seed, seed, 32u) == 0);
            SUMMA_TEST_ASSERT_EQ(8u, kid_len);
            SUMMA_TEST_ASSERT(memcmp(okid, kid, 8u) == 0);
        }
        summa_crypto_wipe(out_seed, sizeof(out_seed));
    }

    uint8_t  sym[32] = {0xAA};
    uint8_t* sbuf    = nullptr;
    size_t   slen    = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cose_key_encode_symmetric(sym, 32u, kid, 8u, &sbuf, &slen));
    SCOPED_BYTES(sym_cbor, sbuf) {
        uint8_t* out_k   = nullptr;
        size_t   out_kl  = 0u;
        uint8_t* out_kid = nullptr;
        size_t   kid_len = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK,
                             summa_cose_key_decode_symmetric(sym_cbor, slen, &out_k, &out_kl, &out_kid, &kid_len));
        SCOPED_BYTES(ok, out_k)
        SCOPED_BYTES(okid, out_kid) {
            SUMMA_TEST_ASSERT_EQ(32u, out_kl);
            SUMMA_TEST_ASSERT(memcmp(ok, sym, 32u) == 0);
            SUMMA_TEST_ASSERT_EQ(8u, kid_len);
            summa_crypto_wipe(ok, out_kl);
        }
    }
}

void test_cwt_sign_verify_and_claim_validation(void) {
    uint8_t seed[32] = {0x11, 0x22, 0x33};
    uint8_t pub[32];
    summa_ed25519_public_key(pub, seed);

    uint8_t        cti[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    SummaCwtClaims in     = {
        .iss     = "summa-auth",
        .sub     = "user-42",
        .aud     = "summa-api",
        .exp     = 2000,
        .has_exp = true,
        .nbf     = 1000,
        .has_nbf = true,
        .iat     = 1000,
        .has_iat = true,
        .cti     = cti,
        .cti_len = 4u,
    };

    uint8_t* cwt_raw = nullptr;
    size_t   cwt_len = 0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK,
                         summa_cwt_sign_ed25519(&in, seed, (const uint8_t*)"cwt1", 4u, &cwt_raw, &cwt_len));

    SCOPED_BYTES(tok, cwt_raw) {
        /* Tag 61 header check: major 6, tag 61 => 0xD8 0x3D */
        SUMMA_TEST_ASSERT(cwt_len > 2u && tok[0] == 0xD8u && tok[1] == 61u);

        SummaCwtValidateOpts ok_opts = {
            .now_unix     = 1500,
            .expected_iss = "summa-auth",
            .expected_aud = "summa-api",
        };
        SCOPED_CWT(out) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cwt_verify_ed25519(tok, cwt_len, pub, &ok_opts, &out));
            SUMMA_TEST_ASSERT_EQ_STR("summa-auth", out.iss);
            SUMMA_TEST_ASSERT_EQ_STR("user-42", out.sub);
            SUMMA_TEST_ASSERT_EQ_STR("summa-api", out.aud);
            SUMMA_TEST_ASSERT_EQ(2000, out.exp);
            SUMMA_TEST_ASSERT_EQ(4u, out.cti_len);
            SUMMA_TEST_ASSERT(memcmp(out.cti, cti, 4u) == 0);
        }

        SummaCwtValidateOpts exp_opts = {.now_unix = 2000};
        SCOPED_CWT(c1) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_EXPIRED, summa_cwt_verify_ed25519(tok, cwt_len, pub, &exp_opts, &c1));
        }

        exp_opts.clock_skew_sec = 5;
        SCOPED_CWT(c2) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_OK, summa_cwt_verify_ed25519(tok, cwt_len, pub, &exp_opts, &c2));
        }

        SummaCwtValidateOpts nbf_opts = {.now_unix = 999};
        SCOPED_CWT(c3) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_NOT_YET_VALID,
                                 summa_cwt_verify_ed25519(tok, cwt_len, pub, &nbf_opts, &c3));
        }

        SummaCwtValidateOpts iss_opts = {.now_unix = 1500, .expected_iss = "other"};
        SCOPED_CWT(c4) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_COSE_ERR_CLAIM_MISMATCH,
                                 summa_cwt_verify_ed25519(tok, cwt_len, pub, &iss_opts, &c4));
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cose", argc, argv);
    SUMMA_TEST_RUN(test_cose_sign1_ed25519_and_tamper_detection);
    SUMMA_TEST_RUN(test_cose_mac0_hmac256_and_hmac512);
    SUMMA_TEST_RUN(test_cose_encrypt0_chacha20_poly1305);
    SUMMA_TEST_RUN(test_cose_key_okp_and_symmetric_roundtrip);
    SUMMA_TEST_RUN(test_cwt_sign_verify_and_claim_validation);
    return summa_test_end();
}
