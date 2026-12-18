#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_AUTH_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_auth.h>
#include <summa/http/http_auth.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef char* ScopedCstr;
static void   destroy_scoped_cstr(ScopedCstr p) {
    free(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), destroy_scoped_cstr)

typedef uint8_t* ScopedBytes;
static void      destroy_scoped_bytes(ScopedBytes p) {
    free(p);
}
#define SCOPED_BYTES(var) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, nullptr, destroy_scoped_bytes)

static void destroy_scoped_json(SummaJsonValue v) {
    summa_json_free(&v);
}
#define SCOPED_JSON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaJsonValue, var, (init), destroy_scoped_json)

typedef SummaHttpRouter* ScopedRouter;
static void              destroy_scoped_router(ScopedRouter r) {
    summa_http_router_destroy(r);
}
#define SCOPED_ROUTER(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedRouter, var, summa_http_router_create(), destroy_scoped_router)

typedef SummaHttpServer* ScopedHttpSrv;
static void              destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}
#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_http_scheme_shutdown_all();
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

typedef SummaHttpRequest* ScopedHttpReq;
static SummaHttpRequest*  alloc_http_req(void) {
    SummaHttpRequest* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_request_init(r);
    return r;
}
static void destroy_scoped_req(ScopedHttpReq r) {
    summa_http_request_free(r);
    free(r);
}
#define SCOPED_HTTP_REQ(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpReq, var, alloc_http_req(), destroy_scoped_req)

typedef SummaHttpResponse* ScopedHttpResp;
static SummaHttpResponse*  alloc_http_resp(void) {
    SummaHttpResponse* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_response_init(r);
    return r;
}
static void destroy_scoped_resp(ScopedHttpResp r) {
    summa_http_response_free(r);
    free(r);
}
#define SCOPED_HTTP_RESP(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpResp, var, alloc_http_resp(), destroy_scoped_resp)

static bool
tcp_roundtrip(uint16_t port, const char* req_bytes, size_t req_len, char* out, size_t out_cap, size_t* out_len) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo("127.0.0.1", pstr, &hints, &res) != 0 || !res)
        return false;

    int fd = -1;
    for (struct addrinfo* it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0)
        return false;

    size_t sent = 0u;
    while (sent < req_len) {
        ssize_t n = send(fd, req_bytes + sent, req_len - sent, 0);
        if (n <= 0) {
            close(fd);
            return false;
        }
        sent += (size_t)n;
    }

    size_t used = 0u;
    while (used + 1u < out_cap) {
        ssize_t n = recv(fd, out + used, out_cap - 1u - used, 0);
        if (n <= 0)
            break;
        used += (size_t)n;
    }
    out[used] = '\0';
    if (out_len)
        *out_len = used;
    close(fd);
    return used > 0u;
}

static SummaHttpJwtStatus verify_jwt_status(
    const char* tok, SummaHttpJwtAlg alg, const uint8_t* key, size_t key_len, const SummaHttpJwtVerifyOpts* opts) {
    SummaHttpJwtStatus st = SUMMA_HTTP_JWT_ERR_INVALID_ARG;
    SCOPED_JSON(tmp, summa_json_null()) {
        st = summa_http_jwt_verify(tok, strlen(tok), alg, key, key_len, opts, &tmp, nullptr);
    }
    return st;
}

/* ── Test 1: JWT Signing & Verification (HS256 / HS512 / EdDSA) ───────────── */

void test_jwt_hs256_hs512_eddsa_roundtrip(void) {
    SUMMA_TEST_ASSERT_EQ_STR("HS256", summa_http_jwt_alg_name(SUMMA_HTTP_JWT_ALG_HS256));
    SUMMA_TEST_ASSERT_EQ_STR("HS512", summa_http_jwt_alg_name(SUMMA_HTTP_JWT_ALG_HS512));
    SUMMA_TEST_ASSERT_EQ_STR("EdDSA", summa_http_jwt_alg_name(SUMMA_HTTP_JWT_ALG_EDDSA));
    SUMMA_TEST_ASSERT(summa_http_jwt_alg_name((SummaHttpJwtAlg)99) == nullptr);

    SummaHttpJwtAlg parsed_alg = SUMMA_HTTP_JWT_ALG_HS256;
    SUMMA_TEST_ASSERT(summa_http_jwt_alg_parse("hs512", &parsed_alg));
    SUMMA_TEST_ASSERT(parsed_alg == SUMMA_HTTP_JWT_ALG_HS512);
    SUMMA_TEST_ASSERT(summa_http_jwt_alg_parse("eddsa", &parsed_alg));
    SUMMA_TEST_ASSERT(parsed_alg == SUMMA_HTTP_JWT_ALG_EDDSA);
    SUMMA_TEST_ASSERT(!summa_http_jwt_alg_parse("none", &parsed_alg));

    const uint8_t hmac_key[] = "super-secret-hmac-key-for-summa";
    const size_t  hmac_len   = sizeof(hmac_key) - 1u;

    SCOPED_JSON(claims, summa_json_object()) {
        SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "iss", summa_json_string("summa.auth")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "sub", summa_json_string("user-42")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "exp", summa_json_number(2000000000.0)));
        SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "nbf", summa_json_number(1000.0)));
        SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "admin", summa_json_bool(true)));

        SummaJsonValue aud = summa_json_array();
        SUMMA_TEST_ASSERT(summa_json_array_push(&aud, summa_json_string("web")));
        SUMMA_TEST_ASSERT(summa_json_array_push(&aud, summa_json_string("api")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "aud", aud));

        /* HS256 */
        SCOPED_STR(tok256, summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_HS256, hmac_key, hmac_len, &claims, "k1")) {
            SUMMA_TEST_ASSERT(tok256 != nullptr);
            SUMMA_TEST_ASSERT(strchr(tok256, '=') == nullptr);

            SCOPED_JSON(peek, summa_json_null()) {
                SUMMA_TEST_ASSERT(summa_http_jwt_peek_header(tok256, strlen(tok256), &peek) == SUMMA_HTTP_JWT_OK);
                const SummaJsonValue* kid = summa_json_object_get(&peek, "kid");
                SUMMA_TEST_ASSERT(kid && strcmp(kid->as.string.data, "k1") == 0);
            }

            SummaHttpJwtVerifyOpts opts = summa_http_jwt_verify_opts_default();
            opts.now_epoch              = 1700000000;
            opts.expected_iss           = "summa.auth";
            opts.expected_aud           = "api";
            opts.expected_sub           = "user-42";
            opts.expected_kid           = "k1";

            SCOPED_JSON(out_claims, summa_json_null())
            SCOPED_JSON(out_hdr, summa_json_null()) {
                SummaHttpJwtStatus st = summa_http_jwt_verify(tok256,
                                                              strlen(tok256),
                                                              SUMMA_HTTP_JWT_ALG_HS256,
                                                              hmac_key,
                                                              hmac_len,
                                                              &opts,
                                                              &out_claims,
                                                              &out_hdr);
                SUMMA_TEST_ASSERT(st == SUMMA_HTTP_JWT_OK);
                const SummaJsonValue* sub = summa_json_object_get(&out_claims, "sub");
                SUMMA_TEST_ASSERT(sub && strcmp(sub->as.string.data, "user-42") == 0);
                const SummaJsonValue* alg_h = summa_json_object_get(&out_hdr, "alg");
                SUMMA_TEST_ASSERT(alg_h && strcmp(alg_h->as.string.data, "HS256") == 0);
            }
        }

        /* HS512 */
        SCOPED_STR(tok512, summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_HS512, hmac_key, hmac_len, &claims, nullptr)) {
            SUMMA_TEST_ASSERT(tok512 != nullptr);
            SummaHttpJwtVerifyOpts opts = summa_http_jwt_verify_opts_default();
            opts.now_epoch              = 1700000000;
            SCOPED_JSON(out_claims, summa_json_null()) {
                SUMMA_TEST_ASSERT(summa_http_jwt_verify(tok512,
                                                        strlen(tok512),
                                                        SUMMA_HTTP_JWT_ALG_HS512,
                                                        hmac_key,
                                                        hmac_len,
                                                        &opts,
                                                        &out_claims,
                                                        nullptr) == SUMMA_HTTP_JWT_OK);
            }
        }

        /* EdDSA (Ed25519) */
        uint8_t seed[32];
        uint8_t pub[32];
        uint8_t other_seed[32];
        uint8_t other_pub[32];
        SUMMA_TEST_ASSERT(summa_crypto_random_bytes(seed, sizeof(seed)));
        SUMMA_TEST_ASSERT(summa_crypto_random_bytes(other_seed, sizeof(other_seed)));
        summa_ed25519_public_key(pub, seed);
        summa_ed25519_public_key(other_pub, other_seed);

        SCOPED_STR(tok_ed, summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_EDDSA, seed, sizeof(seed), &claims, "ed-2026")) {
            SUMMA_TEST_ASSERT(tok_ed != nullptr);
            SummaHttpJwtVerifyOpts opts = summa_http_jwt_verify_opts_default();
            opts.now_epoch              = 1700000000;
            opts.expected_kid           = "ed-2026";
            SUMMA_TEST_ASSERT(verify_jwt_status(tok_ed, SUMMA_HTTP_JWT_ALG_EDDSA, pub, sizeof(pub), &opts) ==
                              SUMMA_HTTP_JWT_OK);
            SUMMA_TEST_ASSERT(
                verify_jwt_status(tok_ed, SUMMA_HTTP_JWT_ALG_EDDSA, other_pub, sizeof(other_pub), &opts) ==
                SUMMA_HTTP_JWT_ERR_BAD_SIGNATURE);
        }

        /* RFC 7515 Appendix A.1 known HS256 test vector. */
        const char* rfc_tok =
            "eyJ0eXAiOiJKV1QiLA0KICJhbGciOiJIUzI1NiJ9."
            "eyJpc3MiOiJqb2UiLA0KICJleHAiOjEzMDA4MTkzODAsDQogImh0dHA6Ly9leGFtcGxlLmNvbS9pc19yb290Ijp0cnVlfQ."
            "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
        static const uint8_t RFC_KEY[] = {
            3,   35, 53,  75, 43,  15,  165, 188, 131, 126, 6,   101, 119, 123, 166, 143, 90,  179, 40,  230, 240, 84,
            201, 40, 169, 15, 132, 178, 210, 80,  46,  191, 211, 251, 90,  146, 210, 6,   71,  239, 150, 138, 180, 195,
            119, 98, 61,  34, 61,  46,  33,  114, 5,   46,  79,  8,   192, 205, 154, 245, 103, 208, 128, 163,
        };
        SummaHttpJwtVerifyOpts rfc_opts = summa_http_jwt_verify_opts_default();
        rfc_opts.now_epoch              = 1300819000;
        rfc_opts.expected_iss           = "joe";
        SCOPED_JSON(rfc_claims, summa_json_null()) {
            SUMMA_TEST_ASSERT(summa_http_jwt_verify(rfc_tok,
                                                    strlen(rfc_tok),
                                                    SUMMA_HTTP_JWT_ALG_HS256,
                                                    RFC_KEY,
                                                    sizeof(RFC_KEY),
                                                    &rfc_opts,
                                                    &rfc_claims,
                                                    nullptr) == SUMMA_HTTP_JWT_OK);
            const SummaJsonValue* root_claim = summa_json_object_get(&rfc_claims, "http://example.com/is_root");
            SUMMA_TEST_ASSERT(root_claim && root_claim->type == SUMMA_JSON_BOOL && root_claim->as.boolean);
        }
    }
}

/* ── Test 2: JWT Security Edge Cases & Claims Enforcement ─────────────────── */

void test_jwt_security_and_claims(void) {
    static const uint8_t key32[32] = {
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    };

    /* alg:"none" rejection */
    const char* alg_none = "eyJhbGciOiJub25lIiwidHlwIjoiSldUIn0.eyJzdWIiOiJhZG1pbiJ9.AAAA";
    SUMMA_TEST_ASSERT(verify_jwt_status(alg_none, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), nullptr) ==
                      SUMMA_HTTP_JWT_ERR_ALG_MISMATCH);

    /* crit header fail-closed rejection */
    const char* crit_hdr = "eyJhbGciOiJIUzI1NiIsImNyaXQiOlsiZXhwIl19.eyJzdWIiOiJ1MSJ9."
                           "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
    SUMMA_TEST_ASSERT(verify_jwt_status(crit_hdr, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), nullptr) ==
                      SUMMA_HTTP_JWT_ERR_INVALID_CLAIM);

    SCOPED_JSON(base, summa_json_object()) {
        SUMMA_TEST_ASSERT(summa_json_object_set(&base, "iss", summa_json_string("issuer-a")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&base, "sub", summa_json_string("sub-1")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&base, "aud", summa_json_string("svc-a")));
        SUMMA_TEST_ASSERT(summa_json_object_set(&base, "exp", summa_json_number(2000.0)));
        SUMMA_TEST_ASSERT(summa_json_object_set(&base, "nbf", summa_json_number(1000.0)));

        SCOPED_STR(tok, summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &base, "v1")) {
            SUMMA_TEST_ASSERT(tok != nullptr);

            /* Algorithm confusion: HS256 token checked with HS512 or EdDSA */
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS512, key32, sizeof(key32), nullptr) ==
                              SUMMA_HTTP_JWT_ERR_ALG_MISMATCH);
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_EDDSA, key32, sizeof(key32), nullptr) ==
                              SUMMA_HTTP_JWT_ERR_ALG_MISMATCH);

            /* Malformed tokens (padding, extra dot, truncated, non-b64url) */
            size_t len = strlen(tok);
            SCOPED_STR(padded, malloc(len + 2u)) {
                memcpy(padded, tok, len);
                padded[len]      = '=';
                padded[len + 1u] = '\0';
                SUMMA_TEST_ASSERT(verify_jwt_status(padded, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), nullptr) ==
                                  SUMMA_HTTP_JWT_ERR_MALFORMED);
            }
            SCOPED_STR(extra_dot, malloc(len + 3u)) {
                snprintf(extra_dot, len + 3u, "%s.a", tok);
                SUMMA_TEST_ASSERT(
                    verify_jwt_status(extra_dot, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), nullptr) ==
                    SUMMA_HTTP_JWT_ERR_MALFORMED);
            }
            SUMMA_TEST_ASSERT(verify_jwt_status("abc.def", SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), nullptr) ==
                              SUMMA_HTTP_JWT_ERR_MALFORMED);

            /* Signature bitflip */
            SCOPED_STR(tampered, strdup(tok)) {
                size_t tlen                 = strlen(tampered);
                tampered[tlen - 2u]         = (tampered[tlen - 2u] == 'A') ? 'B' : 'A';
                SummaHttpJwtVerifyOpts opts = summa_http_jwt_verify_opts_default();
                opts.now_epoch              = 1500;
                SUMMA_TEST_ASSERT(verify_jwt_status(tampered, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                                  SUMMA_HTTP_JWT_ERR_BAD_SIGNATURE);
            }

            /* Time checks & leeway boundaries */
            SummaHttpJwtVerifyOpts opts = summa_http_jwt_verify_opts_default();
            opts.now_epoch              = 2000; /* exactly exp -> expired per RFC 7519 §4.1.4 */
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_EXPIRED);

            opts.leeway_sec = 5;
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_OK);

            opts.now_epoch = 2005;
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_EXPIRED);

            opts.skip_time_checks = true;
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_OK);

            opts.skip_time_checks = false;
            opts.leeway_sec       = 0;
            opts.now_epoch        = 999;
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_NOT_YET_VALID);

            opts.leeway_sec = 1;
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_OK);

            /* iss / aud / sub / kid mismatches */
            opts.now_epoch    = 1500;
            opts.leeway_sec   = 0;
            opts.expected_iss = "wrong-iss";
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_INVALID_ISS);
            opts.expected_iss = "issuer-a";
            opts.expected_sub = "wrong-sub";
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_INVALID_SUB);
            opts.expected_sub = "sub-1";
            opts.expected_aud = "wrong-aud";
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_INVALID_AUD);
            opts.expected_aud = "svc-a";
            opts.expected_kid = "v2";
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &opts) ==
                              SUMMA_HTTP_JWT_ERR_INVALID_CLAIM);
        }
    }

    /* Non-numeric exp rejection */
    SCOPED_JSON(bad_claims, summa_json_object()) {
        SUMMA_TEST_ASSERT(summa_json_object_set(&bad_claims, "exp", summa_json_string("not-a-timestamp")));
        SCOPED_STR(tok, summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), &bad_claims, nullptr)) {
            SUMMA_TEST_ASSERT(verify_jwt_status(tok, SUMMA_HTTP_JWT_ALG_HS256, key32, sizeof(key32), nullptr) ==
                              SUMMA_HTTP_JWT_ERR_INVALID_CLAIM);
        }
    }
}

/* ── Test 3: Signed & AEAD-Sealed Cookies ─────────────────────────────────── */

void test_cookies_signed_and_sealed(void) {
    static const uint8_t key32[32] = {
        0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf,
        0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf,
    };
    static const uint8_t wrong32[32] = {
        0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf,
        0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf,
    };
    const char*  payload = "uid=77;role=admin,moderator\nsecret=1";
    const size_t plen    = strlen(payload);

    /* Signed cookie + empty value + transplant protection */
    SCOPED_STR(signed_c, summa_http_cookie_sign(key32, sizeof(key32), "sid", (const uint8_t*)payload, plen)) {
        SUMMA_TEST_ASSERT(signed_c != nullptr);
        SUMMA_TEST_ASSERT(strchr(signed_c, '=') == nullptr);

        SCOPED_BYTES(out) {
            size_t out_len = 0u;
            SUMMA_TEST_ASSERT(summa_http_cookie_verify(key32, sizeof(key32), "sid", signed_c, &out, &out_len));
            SUMMA_TEST_ASSERT(out_len == plen);
            SUMMA_TEST_ASSERT_EQ_STR(payload, (const char*)out);
        }

        /* Cookie name transplant blocked */
        SCOPED_BYTES(out) {
            size_t out_len = 0u;
            SUMMA_TEST_ASSERT(!summa_http_cookie_verify(key32, sizeof(key32), "admin_sid", signed_c, &out, &out_len));
            SUMMA_TEST_ASSERT(out == nullptr);
        }

        /* Wrong key blocked */
        SCOPED_BYTES(out) {
            size_t out_len = 0u;
            SUMMA_TEST_ASSERT(!summa_http_cookie_verify(wrong32, sizeof(wrong32), "sid", signed_c, &out, &out_len));
            SUMMA_TEST_ASSERT(out == nullptr);
        }
    }

    SCOPED_STR(empty_signed, summa_http_cookie_sign(key32, sizeof(key32), "empty", (const uint8_t*)"", 0u)) {
        SUMMA_TEST_ASSERT(empty_signed != nullptr);
        SCOPED_BYTES(out) {
            size_t out_len = 99u;
            SUMMA_TEST_ASSERT(summa_http_cookie_verify(key32, sizeof(key32), "empty", empty_signed, &out, &out_len));
            SUMMA_TEST_ASSERT(out_len == 0u);
            SUMMA_TEST_ASSERT(out != nullptr && out[0] == '\0');
        }
    }

    /* AEAD-sealed cookies: distinct CSPRNG nonces, tamper rejection, AAD transplant protection */
    SCOPED_STR(sealed1, summa_http_cookie_seal(key32, "vault", (const uint8_t*)payload, plen))
    SCOPED_STR(sealed2, summa_http_cookie_seal(key32, "vault", (const uint8_t*)payload, plen)) {
        SUMMA_TEST_ASSERT(sealed1 != nullptr && sealed2 != nullptr);
        SUMMA_TEST_ASSERT(strcmp(sealed1, sealed2) != 0);

        SCOPED_BYTES(out) {
            size_t out_len = 0u;
            SUMMA_TEST_ASSERT(summa_http_cookie_open(key32, "vault", sealed1, &out, &out_len));
            SUMMA_TEST_ASSERT(out_len == plen);
            SUMMA_TEST_ASSERT_EQ_STR(payload, (const char*)out);
        }

        SCOPED_BYTES(out) {
            size_t out_len = 0u;
            SUMMA_TEST_ASSERT(!summa_http_cookie_open(key32, "other", sealed1, &out, &out_len));
            SUMMA_TEST_ASSERT(out == nullptr);
            SUMMA_TEST_ASSERT(!summa_http_cookie_open(wrong32, "vault", sealed1, &out, &out_len));
            SUMMA_TEST_ASSERT(out == nullptr);
        }

        SCOPED_STR(tampered, strdup(sealed1)) {
            tampered[0] = (tampered[0] == 'A') ? 'B' : 'A';
            SCOPED_BYTES(out) {
                size_t out_len = 0u;
                SUMMA_TEST_ASSERT(!summa_http_cookie_open(key32, "vault", tampered, &out, &out_len));
                SUMMA_TEST_ASSERT(out == nullptr);
            }
        }
    }

    /* Full HTTP Set-Cookie -> Cookie request round-trip */
    SCOPED_HTTP_RESP(resp)
    SCOPED_HTTP_REQ(req) {
        SUMMA_TEST_ASSERT(summa_http_response_set_signed_cookie(
            resp, "sig_c", (const uint8_t*)"u=99", 4u, key32, sizeof(key32), nullptr));
        SUMMA_TEST_ASSERT(summa_http_response_set_sealed_cookie(
            resp, "seal_c", (const uint8_t*)"secret-payload", 14u, key32, nullptr));
        SUMMA_TEST_ASSERT(resp->header_count == 2u);

        const char* sc0 = resp->headers[0].value;
        const char* sc1 = resp->headers[1].value;
        SUMMA_TEST_ASSERT(strstr(sc0, "HttpOnly") != nullptr);
        SUMMA_TEST_ASSERT(strstr(sc0, "SameSite=Lax") != nullptr);

        const char* semi0 = strchr(sc0, ';');
        const char* semi1 = strchr(sc1, ';');
        SUMMA_TEST_ASSERT(semi0 != nullptr && semi1 != nullptr);

        char cookie_hdr[1024];
        snprintf(cookie_hdr, sizeof(cookie_hdr), "%.*s; %.*s", (int)(semi0 - sc0), sc0, (int)(semi1 - sc1), sc1);

        char raw_http[1536];
        snprintf(raw_http, sizeof(raw_http), "GET / HTTP/1.1\r\nHost: localhost\r\nCookie: %s\r\n\r\n", cookie_hdr);

        size_t consumed = 0u;
        SUMMA_TEST_ASSERT(summa_http_parse_request(raw_http, strlen(raw_http), 8192u, 8192u, req, &consumed) ==
                          SUMMA_HTTP_PARSE_OK);

        SCOPED_BYTES(v_sig)
        SCOPED_BYTES(v_seal) {
            size_t l_sig = 0u, l_seal = 0u;
            SUMMA_TEST_ASSERT(
                summa_http_request_get_signed_cookie(req, "sig_c", key32, sizeof(key32), &v_sig, &l_sig));
            SUMMA_TEST_ASSERT(l_sig == 4u);
            SUMMA_TEST_ASSERT_EQ_STR("u=99", (const char*)v_sig);

            SUMMA_TEST_ASSERT(summa_http_request_get_sealed_cookie(req, "seal_c", key32, &v_seal, &l_seal));
            SUMMA_TEST_ASSERT(l_seal == 14u);
            SUMMA_TEST_ASSERT_EQ_STR("secret-payload", (const char*)v_seal);
        }
    }
}

/* ── Test 4: Live Loopback Server with Basic / Bearer / JWT Middlewares ──── */

static void h_echo_auth(const SummaHttpRequest*   req,
                        SummaHttpResponse*        resp,
                        [[maybe_unused]] uint32_t worker_id,
                        [[maybe_unused]] void*    worker_tls,
                        [[maybe_unused]] void*    userdata) {
    const SummaHttpAuthContext* auth = summa_http_auth_context(req);
    char                        buf[512];
    if (!auth) {
        snprintf(buf, sizeof(buf), "no-auth-ctx");
    } else if (!auth->authenticated) {
        snprintf(buf, sizeof(buf), "anon=true scheme=%s", auth->scheme ? auth->scheme : "");
    } else {
        const char* role = "";
        if (auth->jwt_claims) {
            const SummaJsonValue* r = summa_json_object_get(auth->jwt_claims, "role");
            if (r && r->type == SUMMA_JSON_STRING && r->as.string.data)
                role = r->as.string.data;
        }
        snprintf(buf,
                 sizeof(buf),
                 "ok scheme=%s sub=%s role=%s",
                 auth->scheme ? auth->scheme : "",
                 auth->subject ? auth->subject : "",
                 role);
    }
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, buf);
}

static bool verify_custom_bearer(
    const char* token, char* out_subject, size_t subject_cap, void** out_principal, [[maybe_unused]] void* userdata) {
    if (strcmp(token, "magic-token-9") == 0) {
        snprintf(out_subject, subject_cap, "svc-worker-9");
        *out_principal = (void*)(uintptr_t)9u;
        return true;
    }
    return false;
}

void test_router_auth_middlewares_live(void) {
    uint8_t ed_seed[32];
    uint8_t ed_pub[32];
    SUMMA_TEST_ASSERT(summa_crypto_random_bytes(ed_seed, sizeof(ed_seed)));
    summa_ed25519_public_key(ed_pub, ed_seed);

    SCOPED_ROUTER(root)
    SCOPED_ROUTER(r_basic)
    SCOPED_ROUTER(r_bearer)
    SCOPED_ROUTER(r_jwt)
    SCOPED_ROUTER(r_opt) {
        SummaHttpBasicAuthConfig basic_cfg = {
            .username = "alice",
            .password = "s3cr3t",
            .realm    = "Admin",
        };
        summa_http_router_use(r_basic, summa_http_auth_basic_middleware, &basic_cfg);
        summa_http_router_get(r_basic, "/me", h_echo_auth, nullptr);

        SummaHttpBearerAuthConfig bearer_cfg = {
            .verify = verify_custom_bearer,
            .realm  = "Workers",
        };
        summa_http_router_use(r_bearer, summa_http_auth_bearer_middleware, &bearer_cfg);
        summa_http_router_get(r_bearer, "/me", h_echo_auth, nullptr);

        SummaHttpJwtAuthConfig jwt_cfg = {
            .alg         = SUMMA_HTTP_JWT_ALG_EDDSA,
            .key         = ed_pub,
            .key_len     = sizeof(ed_pub),
            .verify_opts = summa_http_jwt_verify_opts_default(),
            .cookie_name = "jwt_sess",
            .realm       = "JWTRealm",
        };
        jwt_cfg.verify_opts.expected_iss = "summa.live";
        summa_http_router_use(r_jwt, summa_http_auth_jwt_middleware, &jwt_cfg);
        summa_http_router_get(r_jwt, "/me", h_echo_auth, nullptr);

        SummaHttpBearerAuthConfig opt_cfg = {
            .expected_token = "opt-tok",
            .realm          = "OptRealm",
            .optional       = true,
        };
        summa_http_router_use(r_opt, summa_http_auth_bearer_middleware, &opt_cfg);
        summa_http_router_get(r_opt, "/me", h_echo_auth, nullptr);

        SUMMA_TEST_ASSERT(summa_http_router_mount(root, "/basic", r_basic));
        SUMMA_TEST_ASSERT(summa_http_router_mount(root, "/bearer", r_bearer));
        SUMMA_TEST_ASSERT(summa_http_router_mount(root, "/jwt", r_jwt));
        SUMMA_TEST_ASSERT(summa_http_router_mount(root, "/opt", r_opt));

        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.thread_count          = 2u;
        scfg.handler               = summa_http_router_handler;
        scfg.handler_userdata      = root;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            char   resp_buf[4096];
            size_t rlen = 0u;

            /* 1. Basic unauth -> 401 + WWW-Authenticate: Basic realm="Admin" */
            const char* req_b0 = "GET /basic/me HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_b0, strlen(req_b0), resp_buf, sizeof(resp_buf), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "401 Unauthorized") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "Basic realm=\"Admin\"") != nullptr);

            /* 2. Basic valid ("alice:s3cr3t" -> YWxpY2U6czNjcjN0) */
            const char* req_b1 =
                "GET /basic/me HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Basic YWxpY2U6czNjcjN0\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_b1, strlen(req_b1), resp_buf, sizeof(resp_buf), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "ok scheme=Basic sub=alice") != nullptr);

            /* 3. Bearer callback valid & invalid */
            const char* req_br0 = "GET /bearer/me HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer wrong\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_br0, strlen(req_br0), resp_buf, sizeof(resp_buf), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "401 Unauthorized") != nullptr);

            const char* req_br1 =
                "GET /bearer/me HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer magic-token-9\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_br1, strlen(req_br1), resp_buf, sizeof(resp_buf), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "ok scheme=Bearer sub=svc-worker-9") != nullptr);

            /* 4. JWT Bearer + Cookie fallback + expired rejection */
            int64_t now = (int64_t)time(nullptr);
            SCOPED_JSON(claims, summa_json_object())
            SCOPED_JSON(exp_claims, summa_json_object()) {
                SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "iss", summa_json_string("summa.live")));
                SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "sub", summa_json_string("pilot-1")));
                SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "role", summa_json_string("commander")));
                SUMMA_TEST_ASSERT(summa_json_object_set(&claims, "exp", summa_json_number((double)(now + 300))));

                SUMMA_TEST_ASSERT(summa_json_object_set(&exp_claims, "iss", summa_json_string("summa.live")));
                SUMMA_TEST_ASSERT(summa_json_object_set(&exp_claims, "sub", summa_json_string("pilot-1")));
                SUMMA_TEST_ASSERT(summa_json_object_set(&exp_claims, "exp", summa_json_number((double)(now - 60))));

                SCOPED_STR(jwt_ok,
                           summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_EDDSA, ed_seed, sizeof(ed_seed), &claims, nullptr))
                SCOPED_STR(
                    jwt_old,
                    summa_http_jwt_sign(SUMMA_HTTP_JWT_ALG_EDDSA, ed_seed, sizeof(ed_seed), &exp_claims, nullptr)) {
                    char req_j[2048];
                    snprintf(req_j,
                             sizeof(req_j),
                             "GET /jwt/me HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer %s\r\n\r\n",
                             jwt_ok);
                    SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_j, strlen(req_j), resp_buf, sizeof(resp_buf), &rlen));
                    SUMMA_TEST_ASSERT(strstr(resp_buf, "ok scheme=JWT sub=pilot-1 role=commander") != nullptr);

                    /* Cookie fallback */
                    snprintf(req_j,
                             sizeof(req_j),
                             "GET /jwt/me HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: jwt_sess=%s\r\n\r\n",
                             jwt_ok);
                    SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_j, strlen(req_j), resp_buf, sizeof(resp_buf), &rlen));
                    SUMMA_TEST_ASSERT(strstr(resp_buf, "ok scheme=JWT sub=pilot-1 role=commander") != nullptr);

                    /* Expired -> 401 */
                    snprintf(req_j,
                             sizeof(req_j),
                             "GET /jwt/me HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer %s\r\n\r\n",
                             jwt_old);
                    SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_j, strlen(req_j), resp_buf, sizeof(resp_buf), &rlen));
                    SUMMA_TEST_ASSERT(strstr(resp_buf, "401 Unauthorized") != nullptr);
                    SUMMA_TEST_ASSERT(strstr(resp_buf, "token_expired") != nullptr);
                }
            }

            /* 5. Optional bearer middleware: absent -> anon, invalid -> 401, valid -> ok */
            const char* req_o0 = "GET /opt/me HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_o0, strlen(req_o0), resp_buf, sizeof(resp_buf), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "anon=true scheme=Bearer") != nullptr);

            const char* req_o1 = "GET /opt/me HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer bad\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req_o1, strlen(req_o1), resp_buf, sizeof(resp_buf), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "401 Unauthorized") != nullptr);

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 5: Scheme (summa http) Auth Bindings & Multi-Threaded Live Server ─ */

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        if (err.had) {
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
        }
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res));
    }
}

void test_http_auth_scheme_and_live_server(void) {
    SUMMA_TEST_ASSERT(summa_http_scheme_register_extension(summa_http_auth_scheme_register));

    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        /* Direct JWT HS256/HS512 + Signed/Sealed Cookie Scheme API */
        assert_scm_true(env,
                        "(let* ((tok (jwt-sign 'hs256 \"scm-k\" "
                        "                      '((\"iss\" . \"summa\") (\"sub\" . \"u9\") (\"exp\" . 2000000000)) "
                        "                      \"kid-1\")) "
                        "       (hdr (jwt-peek-header tok)) "
                        "       (claims (jwt-verify tok 'hs256 \"scm-k\" "
                        "                           '((iss . \"summa\") (sub . \"u9\") (now . 1700000000)))) "
                        "       (bad-alg (jwt-verify-result tok 'hs512 \"scm-k\"))) "
                        "  (and (string? tok) "
                        "       (string=? (cdr (assoc \"kid\" hdr)) \"kid-1\") "
                        "       (string=? (cdr (assoc \"sub\" claims)) \"u9\") "
                        "       (not (car bad-alg)) "
                        "       (string=? (cdr bad-alg) \"algorithm_mismatch\")))");

        assert_scm_true(env,
                        "(let* ((k32 #u8(1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 "
                        "                17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32)) "
                        "       (sig (http-cookie-sign \"hmac-k\" \"sess\" \"v=42\")) "
                        "       (seal (http-cookie-seal k32 \"vault\" \"top-secret\"))) "
                        "  (and (string=? (http-cookie-verify \"hmac-k\" \"sess\" sig) \"v=42\") "
                        "       (not (http-cookie-verify \"hmac-k\" \"other\" sig)) "
                        "       (string=? (http-cookie-open k32 \"vault\" seal) \"top-secret\") "
                        "       (not (http-cookie-open k32 \"other\" seal))))");

        /* Multi-threaded Scheme web server protected by wrap-jwt-auth */
        SCOPED_SCM_VAL(port_val) {
            const char* setup_srv =
                "(define auth-srv "
                "  (make-web-server "
                "    (list (cons 'port 0) "
                "          (cons 'threads 2) "
                "          (cons 'handler "
                "                (wrap-jwt-auth "
                "                  (lambda (req) "
                "                    (let ((claims (http-request-auth req))) "
                "                      (http-response 200 "
                "                                     '((\"Content-Type\" . \"text/plain\")) "
                "                                     (string-append \"sub=\" (cdr (assoc \"sub\" claims)))))) "
                "                  'hs256 "
                "                  \"live-scm-jwt-secret\" "
                "                  '((issuer . \"scm-auth\") (cookie . \"sid\") (realm . \"ScmAPI\"))))))) "
                "(web-server-start! auth-srv) "
                "(web-server-port auth-srv)";
            SummaSchemeError err = summa_scheme_eval_cstr(env, setup_srv, &port_val);
            if (err.had)
                printf("  Scheme server start error: %s\n", err.message ? err.message : "unknown");
            SUMMA_TEST_ASSERT(!err.had);
            int64_t port_i64 = 0;
            SUMMA_TEST_ASSERT(summa_scheme_number_to_i64(&port_val, &port_i64) && port_i64 > 0);
            uint16_t port = (uint16_t)port_i64;

            /* Mint valid JWT from Scheme so we exercise full Scheme sign -> TCP -> worker VM verify */
            SCOPED_SCM_VAL(tok_val) {
                char mint_expr[512];
                snprintf(
                    mint_expr,
                    sizeof(mint_expr),
                    "(jwt-sign 'hs256 \"live-scm-jwt-secret\" '((\"iss\" . \"scm-auth\") (\"sub\" . \"lambda-1\") "
                    "(\"exp\" . %lld)))",
                    (long long)time(nullptr) + 300LL);
                SummaSchemeError merr = summa_scheme_eval_cstr(env, mint_expr, &tok_val);
                SUMMA_TEST_ASSERT(!merr.had);
                SUMMA_TEST_ASSERT(tok_val.type == SummaSchemeStringType && tok_val.value.string.value);
                const char* tok = tok_val.value.string.value->value;

                char   resp_buf[4096];
                size_t rlen = 0u;

                /* Unauthenticated -> 401 */
                const char* r0 = "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_roundtrip(port, r0, strlen(r0), resp_buf, sizeof(resp_buf), &rlen));
                SUMMA_TEST_ASSERT(strstr(resp_buf, "401 Unauthorized") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp_buf, "Bearer realm=\"ScmAPI\"") != nullptr);

                /* Forged Bearer -> 401 */
                const char* r1 = "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer a.b.c\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_roundtrip(port, r1, strlen(r1), resp_buf, sizeof(resp_buf), &rlen));
                SUMMA_TEST_ASSERT(strstr(resp_buf, "401 Unauthorized") != nullptr);

                /* Valid Bearer -> 200 sub=lambda-1 */
                char r2[1024];
                snprintf(r2, sizeof(r2), "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer %s\r\n\r\n", tok);
                SUMMA_TEST_ASSERT(tcp_roundtrip(port, r2, strlen(r2), resp_buf, sizeof(resp_buf), &rlen));
                SUMMA_TEST_ASSERT(strstr(resp_buf, "200 OK") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp_buf, "sub=lambda-1") != nullptr);

                /* Valid Cookie fallback -> 200 sub=lambda-1 */
                snprintf(r2, sizeof(r2), "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: sid=%s\r\n\r\n", tok);
                SUMMA_TEST_ASSERT(tcp_roundtrip(port, r2, strlen(r2), resp_buf, sizeof(resp_buf), &rlen));
                SUMMA_TEST_ASSERT(strstr(resp_buf, "200 OK") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp_buf, "sub=lambda-1") != nullptr);
            }

            SCOPED_SCM_VAL(stop_res) {
                SUMMA_TEST_ASSERT(!summa_scheme_eval_cstr(env, "(web-server-destroy! auth-srv)", &stop_res).had);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_auth", argc, argv);
    SUMMA_TEST_RUN(test_jwt_hs256_hs512_eddsa_roundtrip);
    SUMMA_TEST_RUN(test_jwt_security_and_claims);
    SUMMA_TEST_RUN(test_cookies_signed_and_sealed);
    SUMMA_TEST_RUN(test_router_auth_middlewares_live);
    SUMMA_TEST_RUN(test_http_auth_scheme_and_live_server);
    return summa_test_end();
}
