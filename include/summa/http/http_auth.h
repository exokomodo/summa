#ifndef SUMMA_HTTP_AUTH_H
#define SUMMA_HTTP_AUTH_H

/*
 * summa/http/http_auth.h — RFC 7519 JWT (HS256, HS512, EdDSA), HMAC-signed and
 *                          ChaCha20-Poly1305 AEAD-sealed cookies, composable
 *                          SummaHttpRouter authentication middleware, and optional
 *                          (summa http) Scheme bindings.
 *
 * Single-file STB-style C23 library. Zero external dependencies.
 * Built on summa/crypto, summa/json, summa/http, summa/http/http_headers, and
 * summa/http/http_router.
 *
 * Define SUMMA_HTTP_AUTH_IMPLEMENTATION in exactly one translation unit before
 * including this header for the C implementation.
 * Optionally define SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION in one translation
 * unit for the (summa http) Scheme extension (`summa_http_auth_scheme_register`).
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/crypto.h>
#include <summa/http/http.h>
#include <summa/http/http_headers.h>
#include <summa/http/http_router.h>
#include <summa/json/json.h>

/* ── JWT Types ────────────────────────────────────────────────────────────── */

typedef enum SummaHttpJwtAlg {
    SUMMA_HTTP_JWT_ALG_HS256 = 0, /* HMAC-SHA-256 */
    SUMMA_HTTP_JWT_ALG_HS512,     /* HMAC-SHA-512 */
    SUMMA_HTTP_JWT_ALG_EDDSA,     /* Ed25519 (RFC 8037); key is 32B seed (sign) / 32B pub (verify) */
} SummaHttpJwtAlg;

typedef enum SummaHttpJwtStatus {
    SUMMA_HTTP_JWT_OK = 0,
    SUMMA_HTTP_JWT_ERR_INVALID_ARG,
    SUMMA_HTTP_JWT_ERR_MALFORMED,
    SUMMA_HTTP_JWT_ERR_ALG_MISMATCH,
    SUMMA_HTTP_JWT_ERR_BAD_SIGNATURE,
    SUMMA_HTTP_JWT_ERR_EXPIRED,
    SUMMA_HTTP_JWT_ERR_NOT_YET_VALID,
    SUMMA_HTTP_JWT_ERR_INVALID_ISS,
    SUMMA_HTTP_JWT_ERR_INVALID_AUD,
    SUMMA_HTTP_JWT_ERR_INVALID_SUB,
    SUMMA_HTTP_JWT_ERR_INVALID_CLAIM,
    SUMMA_HTTP_JWT_ERR_MEM,
} SummaHttpJwtStatus;

typedef struct SummaHttpJwtVerifyOpts {
    int64_t     now_epoch;        /* <= 0 => current time(nullptr) */
    int64_t     leeway_sec;       /* non-negative clock-skew tolerance in seconds */
    const char* expected_iss;     /* optional exact "iss" string match */
    const char* expected_aud;     /* optional "aud" match (string or array element) */
    const char* expected_sub;     /* optional exact "sub" string match */
    const char* expected_kid;     /* optional exact JWS header "kid" match */
    bool        skip_time_checks; /* when true, skips exp/nbf enforcement (type check still runs) */
} SummaHttpJwtVerifyOpts;

/* ── Middleware Types ─────────────────────────────────────────────────────── */

typedef struct SummaHttpAuthContext {
    const SummaHttpRequest* req;
    bool                    authenticated;
    const char*             scheme;     /* e.g. "Basic", "Bearer", "JWT" */
    const char*             subject;    /* authenticated user/subject, or "" */
    const char*             token;      /* raw credential token (if Bearer/JWT) */
    const SummaJsonValue*   jwt_claims; /* verified JWT claims object during JWT next(), or nullptr */
    void*                   principal;  /* optional user-supplied principal from verify callback */
} SummaHttpAuthContext;

typedef void (*SummaHttpAuthUnauthorizedFn)(const SummaHttpRequest* req,
                                            SummaHttpResponse*      resp,
                                            const char*             reason,
                                            void*                   userdata);

typedef bool (*SummaHttpBasicVerifyFn)(const char* user, const char* pass, void** out_principal, void* userdata);

typedef struct SummaHttpBasicAuthConfig {
    const char*                 username;        /* optional static expected username */
    const char*                 password;        /* optional static expected password */
    SummaHttpBasicVerifyFn      verify;          /* overrides static username/password when set */
    const char*                 realm;           /* WWW-Authenticate realm (default "Restricted") */
    bool                        optional;        /* pass through anonymous when Authorization absent */
    SummaHttpAuthUnauthorizedFn on_unauthorized; /* optional custom 401 handler */
    void*                       userdata;
} SummaHttpBasicAuthConfig;

typedef bool (*SummaHttpBearerVerifyFn)(
    const char* token, char* out_subject, size_t subject_cap, void** out_principal, void* userdata);

typedef struct SummaHttpBearerAuthConfig {
    const char*                 expected_token;  /* optional static expected Bearer token */
    SummaHttpBearerVerifyFn     verify;          /* overrides static token when set */
    const char*                 realm;           /* WWW-Authenticate realm (default "Restricted") */
    bool                        optional;        /* pass through anonymous when Authorization absent */
    SummaHttpAuthUnauthorizedFn on_unauthorized; /* optional custom 401 handler */
    void*                       userdata;
} SummaHttpBearerAuthConfig;

typedef struct SummaHttpJwtAuthConfig {
    SummaHttpJwtAlg             alg; /* required expected algorithm */
    const uint8_t*              key; /* HMAC secret or 32B Ed25519 public key */
    size_t                      key_len;
    SummaHttpJwtVerifyOpts      verify_opts;
    const char*                 cookie_name;     /* optional Cookie fallback when Bearer header absent */
    const char*                 realm;           /* WWW-Authenticate realm (default "Restricted") */
    bool                        optional;        /* pass through anonymous when neither Bearer nor cookie present */
    SummaHttpAuthUnauthorizedFn on_unauthorized; /* optional custom 401 handler */
    void*                       userdata;
} SummaHttpJwtAuthConfig;

/* ── API: RFC 7519 JWT (HS256, HS512, EdDSA) ──────────────────────────────── */

const char*            summa_http_jwt_alg_name(SummaHttpJwtAlg alg);
bool                   summa_http_jwt_alg_parse(const char* name, SummaHttpJwtAlg* out_alg);
const char*            summa_http_jwt_status_str(SummaHttpJwtStatus status);
SummaHttpJwtVerifyOpts summa_http_jwt_verify_opts_default(void);

/* Signs `claims` (SUMMA_JSON_OBJECT) into compact JWT `<hdr>.<payload>.<sig>`.
 * For `SUMMA_HTTP_JWT_ALG_EDDSA`, `key` must be a 32-byte Ed25519 seed (`key_len == 32`).
 * Caller frees the returned string. Returns nullptr on invalid args or OOM. */
char* summa_http_jwt_sign(
    SummaHttpJwtAlg alg, const uint8_t* key, size_t key_len, const SummaJsonValue* claims, const char* kid_or_null);

/* Validates JWT compact structure and parses the protected header JSON object without
 * verifying the signature. Caller must free `*out_header` with `summa_json_free`. */
SummaHttpJwtStatus summa_http_jwt_peek_header(const char* token, size_t token_len, SummaJsonValue* out_header);

/* Strictly validates protected header `alg == expected_alg`, verifies cryptographic signature
 * BEFORE decoding/trusting payload claims, and enforces registered/expected claims.
 * For `SUMMA_HTTP_JWT_ALG_EDDSA`, `key` must be a 32-byte Ed25519 public key (`key_len == 32`).
 * Caller must free `*out_claims` (and `*out_header_or_null` if non-null) via `summa_json_free`. */
SummaHttpJwtStatus summa_http_jwt_verify(const char*                   token,
                                         size_t                        token_len,
                                         SummaHttpJwtAlg               expected_alg,
                                         const uint8_t*                key,
                                         size_t                        key_len,
                                         const SummaHttpJwtVerifyOpts* opts,
                                         SummaJsonValue*               out_claims,
                                         SummaJsonValue*               out_header_or_null);

/* ── API: Signed & AEAD-Sealed Cookies ────────────────────────────────────── */

/* Produces RFC 6265-safe `<b64url(value)>.<b64url(hmac_sha256(key, name || 0 || value))>`.
 * Caller frees returned string. */
char* summa_http_cookie_sign(
    const uint8_t* key, size_t key_len, const char* cookie_name, const uint8_t* value, size_t value_len);

/* Verifies HMAC-SHA256 tag in constant time bound to `cookie_name`.
 * On success allocates `*out_value` (`*out_len + 1` bytes, NUL-terminated; caller frees). */
bool summa_http_cookie_verify(const uint8_t* key,
                              size_t         key_len,
                              const char*    cookie_name,
                              const char*    signed_cookie,
                              uint8_t**      out_value,
                              size_t*        out_len);

/* AEAD-seals `plaintext` with ChaCha20-Poly1305 using a fresh CSPRNG 12B nonce and binding
 * `cookie_name` as AAD -> `<b64url(nonce12 || ciphertext || tag16)>`. Caller frees returned string. */
char* summa_http_cookie_seal(const uint8_t  key[32],
                             const char*    cookie_name,
                             const uint8_t* plaintext,
                             size_t         plaintext_len);

/* Opens AEAD-sealed cookie and authenticates against `cookie_name` AAD.
 * On success allocates `*out_plaintext` (`*out_len + 1` bytes, NUL-terminated; caller frees). */
bool summa_http_cookie_open(const uint8_t key[32],
                            const char*   cookie_name,
                            const char*   sealed_cookie,
                            uint8_t**     out_plaintext,
                            size_t*       out_len);

/* Returns sensible HTTP cookie defaults (`path = "/"`, `http_only = true`, `same_site = Lax`). */
SummaHttpSetCookieOpts summa_http_auth_cookie_opts_default(void);

bool summa_http_response_set_signed_cookie(SummaHttpResponse*            resp,
                                           const char*                   name,
                                           const uint8_t*                value,
                                           size_t                        value_len,
                                           const uint8_t*                key,
                                           size_t                        key_len,
                                           const SummaHttpSetCookieOpts* opts);

bool summa_http_request_get_signed_cookie(const SummaHttpRequest* req,
                                          const char*             name,
                                          const uint8_t*          key,
                                          size_t                  key_len,
                                          uint8_t**               out_value,
                                          size_t*                 out_len);

bool summa_http_response_set_sealed_cookie(SummaHttpResponse*            resp,
                                           const char*                   name,
                                           const uint8_t*                plaintext,
                                           size_t                        plaintext_len,
                                           const uint8_t                 key[32],
                                           const SummaHttpSetCookieOpts* opts);

bool summa_http_request_get_sealed_cookie(
    const SummaHttpRequest* req, const char* name, const uint8_t key[32], uint8_t** out_plaintext, size_t* out_len);

/* ── API: Router Auth Helpers & Middlewares ───────────────────────────────── */

/* Returns the thread-local auth context active during `req`'s downstream handler, or nullptr. */
const SummaHttpAuthContext* summa_http_auth_context(const SummaHttpRequest* req);

/* Extracts raw Bearer token from `Authorization: Bearer <token>`. Caller frees `*out_token`. */
bool summa_http_auth_extract_bearer(const SummaHttpRequest* req, char** out_token);

/* Writes 401 JSON error response and RFC 7617/6750 `WWW-Authenticate` header. */
void summa_http_auth_send_unauthorized(
    SummaHttpResponse* resp, const char* scheme, const char* realm, const char* error_code, const char* error_desc);

void summa_http_auth_basic_middleware(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx);

void summa_http_auth_bearer_middleware(const SummaHttpRequest* req,
                                       SummaHttpResponse*      resp,
                                       uint32_t                worker_id,
                                       void*                   worker_tls,
                                       SummaHttpNextFn         next,
                                       const SummaHttpNext*    next_ctx,
                                       void*                   mw_ctx);

void summa_http_auth_jwt_middleware(const SummaHttpRequest* req,
                                    SummaHttpResponse*      resp,
                                    uint32_t                worker_id,
                                    void*                   worker_tls,
                                    SummaHttpNextFn         next,
                                    const SummaHttpNext*    next_ctx,
                                    void*                   mw_ctx);

#endif /* SUMMA_HTTP_AUTH_H */

/* ── Optional Scheme Bindings Declaration ─────────────────────────────────── */
#if (defined(SUMMA_SCHEME_H) || defined(SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION)) && \
    !defined(SUMMA_HTTP_AUTH_SCHEME_DECL)
#define SUMMA_HTTP_AUTH_SCHEME_DECL
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
/* Registers `(summa http)` JWT, signed/sealed cookie, and auth middleware bindings into `env`. */
bool summa_http_auth_scheme_register(SummaSchemeEnvironment env);
#endif

/* ── C Implementation ─────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_AUTH_IMPLEMENTATION
#ifndef SUMMA_HTTP_AUTH_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_AUTH_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static _Thread_local const SummaHttpAuthContext* summa_http_auth__tls_ctx = nullptr;

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static bool summa_http_auth__ct_str_eq(const char* a, const char* b) {
    if (!a || !b)
        return false;
    uint8_t ha[32], hb[32];
    summa_sha256(a, strlen(a), ha);
    summa_sha256(b, strlen(b), hb);
    bool eq = summa_crypto_ct_eq(ha, hb, 32u);
    summa_crypto_wipe(ha, sizeof(ha));
    summa_crypto_wipe(hb, sizeof(hb));
    return eq;
}

static bool summa_http_auth__eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_http_auth__is_b64url_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

static char* summa_http_auth__b64url_encode_alloc(const uint8_t* src, size_t len, size_t* out_len) {
    if (len > 0u && !src)
        return nullptr;
    size_t needed = summa_crypto_base64url_encode(src, len, nullptr, 0u, false);
    if (len > 0u && needed == 0u)
        return nullptr;
    char* out = malloc(needed + 1u);
    if (!out)
        return nullptr;
    if (len == 0u) {
        out[0] = '\0';
    } else {
        size_t written = summa_crypto_base64url_encode(src, len, out, needed + 1u, false);
        if (written != needed) {
            free(out);
            return nullptr;
        }
    }
    if (out_len)
        *out_len = needed;
    return out;
}

static bool
summa_http_auth__b64url_decode_unpadded(const char* src, size_t len, uint8_t** out_bytes, size_t* out_len) {
    if (!out_bytes)
        return false;
    *out_bytes = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!src)
        return false;

    for (size_t i = 0u; i < len; ++i) {
        if (!summa_http_auth__is_b64url_char((unsigned char)src[i]))
            return false;
    }

    size_t dec_len = 0u;
    if (!summa_crypto_base64url_decode(src, len, nullptr, 0u, &dec_len))
        return false;

    uint8_t* buf = malloc(dec_len + 1u);
    if (!buf)
        return false;
    if (dec_len > 0u && !summa_crypto_base64url_decode(src, len, buf, dec_len + 1u, &dec_len)) {
        summa_crypto_wipe(buf, dec_len + 1u);
        free(buf);
        return false;
    }
    buf[dec_len] = '\0';
    *out_bytes   = buf;
    if (out_len)
        *out_len = dec_len;
    return true;
}

static bool summa_http_auth__json_str_eq(const SummaJsonValue* v, const char* expected) {
    if (!v || v->type != SUMMA_JSON_STRING || !expected)
        return false;
    size_t      elen = strlen(expected);
    const char* s    = v->as.string.data ? v->as.string.data : "";
    return v->as.string.len == elen && summa_crypto_ct_eq(s, expected, elen);
}

static void summa_http_auth__json_append_escaped(char* dst, size_t cap, size_t* pos, const char* s) {
    if (!s || !dst || !pos || *pos + 1u >= cap)
        return;
    for (const char* p = s; *p != '\0' && *pos + 2u < cap; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\') {
            if (*pos + 3u >= cap)
                break;
            dst[(*pos)++] = '\\';
            dst[(*pos)++] = (char)c;
        } else if (c < 0x20u || c == 0x7fu) {
            dst[(*pos)++] = ' ';
        } else {
            dst[(*pos)++] = (char)c;
        }
    }
    dst[*pos] = '\0';
}

/* ── JWT Implementation ───────────────────────────────────────────────────── */

const char* summa_http_jwt_alg_name(SummaHttpJwtAlg alg) {
    switch (alg) {
    case SUMMA_HTTP_JWT_ALG_HS256:
        return "HS256";
    case SUMMA_HTTP_JWT_ALG_HS512:
        return "HS512";
    case SUMMA_HTTP_JWT_ALG_EDDSA:
        return "EdDSA";
    default:
        return nullptr;
    }
}

bool summa_http_jwt_alg_parse(const char* name, SummaHttpJwtAlg* out_alg) {
    if (!name || !out_alg)
        return false;
    if (summa_http_auth__eq_ci(name, "HS256")) {
        *out_alg = SUMMA_HTTP_JWT_ALG_HS256;
        return true;
    }
    if (summa_http_auth__eq_ci(name, "HS512")) {
        *out_alg = SUMMA_HTTP_JWT_ALG_HS512;
        return true;
    }
    if (summa_http_auth__eq_ci(name, "EdDSA")) {
        *out_alg = SUMMA_HTTP_JWT_ALG_EDDSA;
        return true;
    }
    return false;
}

const char* summa_http_jwt_status_str(SummaHttpJwtStatus status) {
    switch (status) {
    case SUMMA_HTTP_JWT_OK:
        return "ok";
    case SUMMA_HTTP_JWT_ERR_INVALID_ARG:
        return "invalid_argument";
    case SUMMA_HTTP_JWT_ERR_MALFORMED:
        return "malformed_token";
    case SUMMA_HTTP_JWT_ERR_ALG_MISMATCH:
        return "algorithm_mismatch";
    case SUMMA_HTTP_JWT_ERR_BAD_SIGNATURE:
        return "invalid_signature";
    case SUMMA_HTTP_JWT_ERR_EXPIRED:
        return "token_expired";
    case SUMMA_HTTP_JWT_ERR_NOT_YET_VALID:
        return "token_not_yet_valid";
    case SUMMA_HTTP_JWT_ERR_INVALID_ISS:
        return "invalid_issuer";
    case SUMMA_HTTP_JWT_ERR_INVALID_AUD:
        return "invalid_audience";
    case SUMMA_HTTP_JWT_ERR_INVALID_SUB:
        return "invalid_subject";
    case SUMMA_HTTP_JWT_ERR_INVALID_CLAIM:
        return "invalid_claim";
    case SUMMA_HTTP_JWT_ERR_MEM:
        return "out_of_memory";
    default:
        return "unknown_error";
    }
}

SummaHttpJwtVerifyOpts summa_http_jwt_verify_opts_default(void) {
    return (SummaHttpJwtVerifyOpts){
        .now_epoch        = 0,
        .leeway_sec       = 0,
        .expected_iss     = nullptr,
        .expected_aud     = nullptr,
        .expected_sub     = nullptr,
        .expected_kid     = nullptr,
        .skip_time_checks = false,
    };
}

static size_t summa_http_jwt__sig_len(SummaHttpJwtAlg alg) {
    switch (alg) {
    case SUMMA_HTTP_JWT_ALG_HS256:
        return 32u;
    case SUMMA_HTTP_JWT_ALG_HS512:
        return 64u;
    case SUMMA_HTTP_JWT_ALG_EDDSA:
        return 64u;
    default:
        return 0u;
    }
}

static SummaHttpJwtStatus
summa_http_jwt__split(const char* token, size_t token_len, size_t* out_dot1, size_t* out_dot2) {
    if (!token || token_len == 0u)
        return SUMMA_HTTP_JWT_ERR_MALFORMED;

    const char* d1 = memchr(token, '.', token_len);
    if (!d1)
        return SUMMA_HTTP_JWT_ERR_MALFORMED;
    size_t dot1 = (size_t)(d1 - token);
    if (dot1 == 0u || dot1 + 1u >= token_len)
        return SUMMA_HTTP_JWT_ERR_MALFORMED;

    const char* d2 = memchr(token + dot1 + 1u, '.', token_len - (dot1 + 1u));
    if (!d2)
        return SUMMA_HTTP_JWT_ERR_MALFORMED;
    size_t dot2 = (size_t)(d2 - token);
    if (dot2 == dot1 + 1u || dot2 + 1u >= token_len)
        return SUMMA_HTTP_JWT_ERR_MALFORMED;

    /* Reject extra dots (> 3 segments). */
    if (memchr(token + dot2 + 1u, '.', token_len - (dot2 + 1u)) != nullptr)
        return SUMMA_HTTP_JWT_ERR_MALFORMED;

    /* Validate all 3 segments strictly contain unpadded base64url chars. */
    for (size_t i = 0u; i < token_len; ++i) {
        if (i == dot1 || i == dot2)
            continue;
        if (!summa_http_auth__is_b64url_char((unsigned char)token[i]))
            return SUMMA_HTTP_JWT_ERR_MALFORMED;
    }

    *out_dot1 = dot1;
    *out_dot2 = dot2;
    return SUMMA_HTTP_JWT_OK;
}

static SummaHttpJwtStatus summa_http_jwt__decode_json_obj(const char* seg, size_t seg_len, SummaJsonValue* out_obj) {
    *out_obj       = summa_json_null();
    uint8_t* bytes = nullptr;
    size_t   len   = 0u;
    if (!summa_http_auth__b64url_decode_unpadded(seg, seg_len, &bytes, &len))
        return SUMMA_HTTP_JWT_ERR_MALFORMED;

    SummaJsonResult parsed = summa_json_parse_opts((const char*)bytes, len, nullptr);
    free(bytes);
    if (!parsed.ok) {
        summa_json_free(&parsed.value);
        if (strcmp(parsed.error.message, "out of memory") == 0)
            return SUMMA_HTTP_JWT_ERR_MEM;
        return SUMMA_HTTP_JWT_ERR_MALFORMED;
    }
    if (parsed.value.type != SUMMA_JSON_OBJECT) {
        summa_json_free(&parsed.value);
        return SUMMA_HTTP_JWT_ERR_MALFORMED;
    }
    *out_obj = parsed.value;
    return SUMMA_HTTP_JWT_OK;
}

char* summa_http_jwt_sign(
    SummaHttpJwtAlg alg, const uint8_t* key, size_t key_len, const SummaJsonValue* claims, const char* kid_or_null) {
    const char* alg_name = summa_http_jwt_alg_name(alg);
    if (!alg_name || !key || key_len == 0u || !claims || claims->type != SUMMA_JSON_OBJECT)
        return nullptr;
    if (alg == SUMMA_HTTP_JWT_ALG_EDDSA && key_len != 32u)
        return nullptr;

    SummaJsonValue hdr = summa_json_object();
    if (hdr.type != SUMMA_JSON_OBJECT)
        return nullptr;
    if (!summa_json_object_set(&hdr, "alg", summa_json_string(alg_name)) ||
        !summa_json_object_set(&hdr, "typ", summa_json_string("JWT")) ||
        (kid_or_null && *kid_or_null && !summa_json_object_set(&hdr, "kid", summa_json_string(kid_or_null)))) {
        summa_json_free(&hdr);
        return nullptr;
    }

    SummaJsonStringResult hdr_json = summa_json_stringify(&hdr, false);
    summa_json_free(&hdr);
    if (!hdr_json.ok) {
        summa_json_free_string(&hdr_json);
        return nullptr;
    }

    SummaJsonStringResult pay_json = summa_json_stringify(claims, false);
    if (!pay_json.ok) {
        summa_json_free_string(&hdr_json);
        summa_json_free_string(&pay_json);
        return nullptr;
    }

    size_t b64_hdr_len = 0u, b64_pay_len = 0u;
    char*  b64_hdr = summa_http_auth__b64url_encode_alloc((const uint8_t*)hdr_json.data, hdr_json.len, &b64_hdr_len);
    char*  b64_pay = summa_http_auth__b64url_encode_alloc((const uint8_t*)pay_json.data, pay_json.len, &b64_pay_len);
    summa_json_free_string(&hdr_json);
    summa_json_free_string(&pay_json);
    if (!b64_hdr || !b64_pay) {
        free(b64_hdr);
        free(b64_pay);
        return nullptr;
    }

    size_t signing_len   = b64_hdr_len + 1u + b64_pay_len;
    char*  signing_input = malloc(signing_len + 1u);
    if (!signing_input) {
        free(b64_hdr);
        free(b64_pay);
        return nullptr;
    }
    memcpy(signing_input, b64_hdr, b64_hdr_len);
    signing_input[b64_hdr_len] = '.';
    memcpy(signing_input + b64_hdr_len + 1u, b64_pay, b64_pay_len);
    signing_input[signing_len] = '\0';
    free(b64_hdr);
    free(b64_pay);

    uint8_t sig_buf[64] = {0};
    size_t  sig_len     = summa_http_jwt__sig_len(alg);
    if (alg == SUMMA_HTTP_JWT_ALG_HS256) {
        summa_hmac_sha256(key, key_len, signing_input, signing_len, sig_buf);
    } else if (alg == SUMMA_HTTP_JWT_ALG_HS512) {
        summa_hmac_sha512(key, key_len, signing_input, signing_len, sig_buf);
    } else {
        summa_ed25519_sign(sig_buf, signing_input, signing_len, key);
    }

    size_t b64_sig_len = 0u;
    char*  b64_sig     = summa_http_auth__b64url_encode_alloc(sig_buf, sig_len, &b64_sig_len);
    summa_crypto_wipe(sig_buf, sizeof(sig_buf));
    if (!b64_sig) {
        free(signing_input);
        return nullptr;
    }

    char* jwt = malloc(signing_len + 1u + b64_sig_len + 1u);
    if (!jwt) {
        free(signing_input);
        free(b64_sig);
        return nullptr;
    }
    memcpy(jwt, signing_input, signing_len);
    jwt[signing_len] = '.';
    memcpy(jwt + signing_len + 1u, b64_sig, b64_sig_len);
    jwt[signing_len + 1u + b64_sig_len] = '\0';

    free(signing_input);
    free(b64_sig);
    return jwt;
}

SummaHttpJwtStatus summa_http_jwt_peek_header(const char* token, size_t token_len, SummaJsonValue* out_header) {
    if (!out_header)
        return SUMMA_HTTP_JWT_ERR_INVALID_ARG;
    *out_header = summa_json_null();

    size_t             dot1 = 0u, dot2 = 0u;
    SummaHttpJwtStatus st = summa_http_jwt__split(token, token_len, &dot1, &dot2);
    if (st != SUMMA_HTTP_JWT_OK)
        return st;

    return summa_http_jwt__decode_json_obj(token, dot1, out_header);
}

static bool summa_http_jwt__aud_matches(const SummaJsonValue* aud, const char* expected_aud) {
    if (!aud || !expected_aud)
        return false;
    if (aud->type == SUMMA_JSON_STRING)
        return summa_http_auth__json_str_eq(aud, expected_aud);
    if (aud->type == SUMMA_JSON_ARRAY) {
        for (size_t i = 0u; i < aud->as.array.len; ++i) {
            if (summa_http_auth__json_str_eq(&aud->as.array.items[i], expected_aud))
                return true;
        }
    }
    return false;
}

SummaHttpJwtStatus summa_http_jwt_verify(const char*                   token,
                                         size_t                        token_len,
                                         SummaHttpJwtAlg               expected_alg,
                                         const uint8_t*                key,
                                         size_t                        key_len,
                                         const SummaHttpJwtVerifyOpts* opts,
                                         SummaJsonValue*               out_claims,
                                         SummaJsonValue*               out_header_or_null) {
    if (out_claims)
        *out_claims = summa_json_null();
    if (out_header_or_null)
        *out_header_or_null = summa_json_null();

    const char* alg_name = summa_http_jwt_alg_name(expected_alg);
    if (!alg_name || !token || !key || key_len == 0u || !out_claims)
        return SUMMA_HTTP_JWT_ERR_INVALID_ARG;
    if (expected_alg == SUMMA_HTTP_JWT_ALG_EDDSA && key_len != 32u)
        return SUMMA_HTTP_JWT_ERR_INVALID_ARG;

    size_t             dot1 = 0u, dot2 = 0u;
    SummaHttpJwtStatus st = summa_http_jwt__split(token, token_len, &dot1, &dot2);
    if (st != SUMMA_HTTP_JWT_OK)
        return st;

    /* Step 1: Parse and validate protected header BEFORE trusting payload. */
    SummaJsonValue hdr = summa_json_null();
    st                 = summa_http_jwt__decode_json_obj(token, dot1, &hdr);
    if (st != SUMMA_HTTP_JWT_OK)
        return st;

    const SummaJsonValue* alg_val = summa_json_object_get(&hdr, "alg");
    if (!summa_http_auth__json_str_eq(alg_val, alg_name)) {
        summa_json_free(&hdr);
        return SUMMA_HTTP_JWT_ERR_ALG_MISMATCH;
    }

    /* RFC 7515 §4.1.11: fail closed if unsupported critical extensions are marked. */
    const SummaJsonValue* crit_val = summa_json_object_get(&hdr, "crit");
    if (crit_val) {
        summa_json_free(&hdr);
        return SUMMA_HTTP_JWT_ERR_INVALID_CLAIM;
    }

    if (opts && opts->expected_kid) {
        const SummaJsonValue* kid_val = summa_json_object_get(&hdr, "kid");
        if (!summa_http_auth__json_str_eq(kid_val, opts->expected_kid)) {
            summa_json_free(&hdr);
            return SUMMA_HTTP_JWT_ERR_INVALID_CLAIM;
        }
    }

    /* Step 2: Decode signature and verify cryptographically BEFORE parsing payload claims. */
    uint8_t* sig_bytes = nullptr;
    size_t   sig_len   = 0u;
    if (!summa_http_auth__b64url_decode_unpadded(token + dot2 + 1u, token_len - (dot2 + 1u), &sig_bytes, &sig_len)) {
        summa_json_free(&hdr);
        return SUMMA_HTTP_JWT_ERR_MALFORMED;
    }

    bool sig_ok = false;
    if (sig_len == summa_http_jwt__sig_len(expected_alg)) {
        if (expected_alg == SUMMA_HTTP_JWT_ALG_HS256) {
            sig_ok = summa_hmac_sha256_verify(key, key_len, token, dot2, sig_bytes);
        } else if (expected_alg == SUMMA_HTTP_JWT_ALG_HS512) {
            sig_ok = summa_hmac_sha512_verify(key, key_len, token, dot2, sig_bytes);
        } else {
            sig_ok = summa_ed25519_verify(sig_bytes, token, dot2, key);
        }
    }
    free(sig_bytes);

    if (!sig_ok) {
        summa_json_free(&hdr);
        return SUMMA_HTTP_JWT_ERR_BAD_SIGNATURE;
    }

    /* Step 3: Decode payload and enforce registered/expected claims. */
    SummaJsonValue claims = summa_json_null();
    st                    = summa_http_jwt__decode_json_obj(token + dot1 + 1u, dot2 - (dot1 + 1u), &claims);
    if (st != SUMMA_HTTP_JWT_OK) {
        summa_json_free(&hdr);
        return st;
    }

    int64_t now_epoch  = (opts && opts->now_epoch > 0) ? opts->now_epoch : (int64_t)time(nullptr);
    int64_t leeway_sec = (opts && opts->leeway_sec > 0) ? opts->leeway_sec : 0;
    bool    skip_time  = opts ? opts->skip_time_checks : false;

    const SummaJsonValue* exp_val = summa_json_object_get(&claims, "exp");
    if (exp_val) {
        if (exp_val->type != SUMMA_JSON_NUMBER || !isfinite(exp_val->as.number)) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_INVALID_CLAIM;
        }
        if (!skip_time && (double)now_epoch >= exp_val->as.number + (double)leeway_sec) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_EXPIRED;
        }
    }

    const SummaJsonValue* nbf_val = summa_json_object_get(&claims, "nbf");
    if (nbf_val) {
        if (nbf_val->type != SUMMA_JSON_NUMBER || !isfinite(nbf_val->as.number)) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_INVALID_CLAIM;
        }
        if (!skip_time && (double)now_epoch + (double)leeway_sec < nbf_val->as.number) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_NOT_YET_VALID;
        }
    }

    const SummaJsonValue* iat_val = summa_json_object_get(&claims, "iat");
    if (iat_val && (iat_val->type != SUMMA_JSON_NUMBER || !isfinite(iat_val->as.number))) {
        summa_json_free(&hdr);
        summa_json_free(&claims);
        return SUMMA_HTTP_JWT_ERR_INVALID_CLAIM;
    }

    if (opts && opts->expected_iss) {
        const SummaJsonValue* iss_val = summa_json_object_get(&claims, "iss");
        if (!summa_http_auth__json_str_eq(iss_val, opts->expected_iss)) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_INVALID_ISS;
        }
    }

    if (opts && opts->expected_sub) {
        const SummaJsonValue* sub_val = summa_json_object_get(&claims, "sub");
        if (!summa_http_auth__json_str_eq(sub_val, opts->expected_sub)) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_INVALID_SUB;
        }
    }

    if (opts && opts->expected_aud) {
        const SummaJsonValue* aud_val = summa_json_object_get(&claims, "aud");
        if (!summa_http_jwt__aud_matches(aud_val, opts->expected_aud)) {
            summa_json_free(&hdr);
            summa_json_free(&claims);
            return SUMMA_HTTP_JWT_ERR_INVALID_AUD;
        }
    }

    *out_claims = claims;
    if (out_header_or_null) {
        *out_header_or_null = hdr;
    } else {
        summa_json_free(&hdr);
    }
    return SUMMA_HTTP_JWT_OK;
}

/* ── Signed & AEAD-Sealed Cookie Implementation ───────────────────────────── */

static void summa_http_auth__cookie_mac(
    const uint8_t* key, size_t key_len, const char* cookie_name, const uint8_t* val, size_t val_len, uint8_t mac[32]) {
    SummaHmacSha256Ctx ctx;
    uint8_t            sep = '\0';
    summa_hmac_sha256_init(&ctx, key, key_len);
    summa_hmac_sha256_update(&ctx, cookie_name, strlen(cookie_name));
    summa_hmac_sha256_update(&ctx, &sep, 1u);
    if (val_len > 0u && val)
        summa_hmac_sha256_update(&ctx, val, val_len);
    summa_hmac_sha256_final(&ctx, mac);
    summa_crypto_wipe(&ctx, sizeof(ctx));
}

char* summa_http_cookie_sign(
    const uint8_t* key, size_t key_len, const char* cookie_name, const uint8_t* value, size_t value_len) {
    if (!key || key_len == 0u || !cookie_name || !*cookie_name || (value_len > 0u && !value))
        return nullptr;

    uint8_t mac[32] = {0};
    summa_http_auth__cookie_mac(key, key_len, cookie_name, value, value_len, mac);

    size_t b64_val_len = 0u, b64_mac_len = 0u;
    char*  b64_val = summa_http_auth__b64url_encode_alloc(value ? value : (const uint8_t*)"", value_len, &b64_val_len);
    char*  b64_mac = summa_http_auth__b64url_encode_alloc(mac, sizeof(mac), &b64_mac_len);
    summa_crypto_wipe(mac, sizeof(mac));
    if (!b64_val || !b64_mac) {
        free(b64_val);
        free(b64_mac);
        return nullptr;
    }

    char* out = malloc(b64_val_len + 1u + b64_mac_len + 1u);
    if (!out) {
        free(b64_val);
        free(b64_mac);
        return nullptr;
    }
    if (b64_val_len > 0u)
        memcpy(out, b64_val, b64_val_len);
    out[b64_val_len] = '.';
    memcpy(out + b64_val_len + 1u, b64_mac, b64_mac_len);
    out[b64_val_len + 1u + b64_mac_len] = '\0';

    free(b64_val);
    free(b64_mac);
    return out;
}

bool summa_http_cookie_verify(const uint8_t* key,
                              size_t         key_len,
                              const char*    cookie_name,
                              const char*    signed_cookie,
                              uint8_t**      out_value,
                              size_t*        out_len) {
    if (out_value)
        *out_value = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!key || key_len == 0u || !cookie_name || !*cookie_name || !signed_cookie || !out_value)
        return false;

    size_t      total_len = strlen(signed_cookie);
    const char* dot       = memchr(signed_cookie, '.', total_len);
    if (!dot)
        return false;
    size_t val_seg_len = (size_t)(dot - signed_cookie);
    size_t mac_seg_len = total_len - val_seg_len - 1u;
    if (mac_seg_len == 0u || memchr(dot + 1u, '.', mac_seg_len) != nullptr)
        return false;

    uint8_t* mac_bytes = nullptr;
    size_t   mac_len   = 0u;
    if (!summa_http_auth__b64url_decode_unpadded(dot + 1u, mac_seg_len, &mac_bytes, &mac_len) || mac_len != 32u) {
        if (mac_bytes) {
            summa_crypto_wipe(mac_bytes, mac_len);
            free(mac_bytes);
        }
        return false;
    }

    uint8_t* val_bytes = nullptr;
    size_t   val_len   = 0u;
    if (!summa_http_auth__b64url_decode_unpadded(signed_cookie, val_seg_len, &val_bytes, &val_len)) {
        summa_crypto_wipe(mac_bytes, mac_len);
        free(mac_bytes);
        return false;
    }

    uint8_t expected[32] = {0};
    summa_http_auth__cookie_mac(key, key_len, cookie_name, val_bytes, val_len, expected);
    bool ok = summa_crypto_ct_eq(mac_bytes, expected, 32u);
    summa_crypto_wipe(expected, sizeof(expected));
    summa_crypto_wipe(mac_bytes, mac_len);
    free(mac_bytes);

    if (!ok) {
        summa_crypto_wipe(val_bytes, val_len);
        free(val_bytes);
        return false;
    }

    *out_value = val_bytes;
    if (out_len)
        *out_len = val_len;
    return true;
}

char* summa_http_cookie_seal(const uint8_t  key[32],
                             const char*    cookie_name,
                             const uint8_t* plaintext,
                             size_t         plaintext_len) {
    if (!key || !cookie_name || !*cookie_name || (plaintext_len > 0u && !plaintext))
        return nullptr;
    if (plaintext_len > SIZE_MAX - 28u)
        return nullptr;

    uint8_t nonce[12] = {0};
    if (!summa_crypto_random_bytes(nonce, sizeof(nonce)))
        return nullptr;

    size_t   raw_len = 12u + plaintext_len + 16u;
    uint8_t* raw     = malloc(raw_len);
    if (!raw) {
        summa_crypto_wipe(nonce, sizeof(nonce));
        return nullptr;
    }
    memcpy(raw, nonce, 12u);

    bool ok = summa_chacha20_poly1305_encrypt(key,
                                              nonce,
                                              cookie_name,
                                              strlen(cookie_name),
                                              plaintext ? plaintext : (const uint8_t*)"",
                                              plaintext_len,
                                              raw + 12u,
                                              raw + 12u + plaintext_len);
    summa_crypto_wipe(nonce, sizeof(nonce));
    if (!ok) {
        summa_crypto_wipe(raw, raw_len);
        free(raw);
        return nullptr;
    }

    char* encoded = summa_http_auth__b64url_encode_alloc(raw, raw_len, nullptr);
    summa_crypto_wipe(raw, raw_len);
    free(raw);
    return encoded;
}

bool summa_http_cookie_open(const uint8_t key[32],
                            const char*   cookie_name,
                            const char*   sealed_cookie,
                            uint8_t**     out_plaintext,
                            size_t*       out_len) {
    if (out_plaintext)
        *out_plaintext = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!key || !cookie_name || !*cookie_name || !sealed_cookie || !out_plaintext)
        return false;

    uint8_t* raw     = nullptr;
    size_t   raw_len = 0u;
    if (!summa_http_auth__b64url_decode_unpadded(sealed_cookie, strlen(sealed_cookie), &raw, &raw_len))
        return false;

    if (raw_len < 28u) {
        summa_crypto_wipe(raw, raw_len);
        free(raw);
        return false;
    }

    size_t   pt_len = raw_len - 28u;
    uint8_t* pt     = malloc(pt_len + 1u);
    if (!pt) {
        summa_crypto_wipe(raw, raw_len);
        free(raw);
        return false;
    }

    bool ok = summa_chacha20_poly1305_decrypt(
        key, raw, cookie_name, strlen(cookie_name), raw + 12u, pt_len, raw + 12u + pt_len, pt);
    summa_crypto_wipe(raw, raw_len);
    free(raw);

    if (!ok) {
        summa_crypto_wipe(pt, pt_len + 1u);
        free(pt);
        return false;
    }

    pt[pt_len]     = '\0';
    *out_plaintext = pt;
    if (out_len)
        *out_len = pt_len;
    return true;
}

SummaHttpSetCookieOpts summa_http_auth_cookie_opts_default(void) {
    return (SummaHttpSetCookieOpts){
        .path        = "/",
        .domain      = nullptr,
        .max_age     = 0,
        .has_max_age = false,
        .expires     = nullptr,
        .http_only   = true,
        .secure      = false,
        .same_site   = SUMMA_HTTP_SAMESITE_LAX,
    };
}

bool summa_http_response_set_signed_cookie(SummaHttpResponse*            resp,
                                           const char*                   name,
                                           const uint8_t*                value,
                                           size_t                        value_len,
                                           const uint8_t*                key,
                                           size_t                        key_len,
                                           const SummaHttpSetCookieOpts* opts) {
    if (!resp || !name || !*name)
        return false;
    char* tok = summa_http_cookie_sign(key, key_len, name, value, value_len);
    if (!tok)
        return false;
    SummaHttpSetCookieOpts def = summa_http_auth_cookie_opts_default();
    bool                   ok  = summa_http_response_set_cookie(resp, name, tok, opts ? opts : &def);
    free(tok);
    return ok;
}

bool summa_http_request_get_signed_cookie(const SummaHttpRequest* req,
                                          const char*             name,
                                          const uint8_t*          key,
                                          size_t                  key_len,
                                          uint8_t**               out_value,
                                          size_t*                 out_len) {
    if (out_value)
        *out_value = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!req || !name || !*name || !out_value)
        return false;

    SummaHttpCookieList cookies = {0};
    if (!summa_http_cookies_parse_request(req, &cookies))
        return false;
    const char* raw = summa_http_cookies_get(&cookies, name);
    bool        ok  = raw ? summa_http_cookie_verify(key, key_len, name, raw, out_value, out_len) : false;
    summa_http_cookies_free(&cookies);
    return ok;
}

bool summa_http_response_set_sealed_cookie(SummaHttpResponse*            resp,
                                           const char*                   name,
                                           const uint8_t*                plaintext,
                                           size_t                        plaintext_len,
                                           const uint8_t                 key[32],
                                           const SummaHttpSetCookieOpts* opts) {
    if (!resp || !name || !*name)
        return false;
    char* tok = summa_http_cookie_seal(key, name, plaintext, plaintext_len);
    if (!tok)
        return false;
    SummaHttpSetCookieOpts def = summa_http_auth_cookie_opts_default();
    bool                   ok  = summa_http_response_set_cookie(resp, name, tok, opts ? opts : &def);
    free(tok);
    return ok;
}

bool summa_http_request_get_sealed_cookie(
    const SummaHttpRequest* req, const char* name, const uint8_t key[32], uint8_t** out_plaintext, size_t* out_len) {
    if (out_plaintext)
        *out_plaintext = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!req || !name || !*name || !out_plaintext)
        return false;

    SummaHttpCookieList cookies = {0};
    if (!summa_http_cookies_parse_request(req, &cookies))
        return false;
    const char* raw = summa_http_cookies_get(&cookies, name);
    bool        ok  = raw ? summa_http_cookie_open(key, name, raw, out_plaintext, out_len) : false;
    summa_http_cookies_free(&cookies);
    return ok;
}

/* ── Router Auth Helpers & Middleware Implementation ──────────────────────── */

const SummaHttpAuthContext* summa_http_auth_context(const SummaHttpRequest* req) {
    if (!req || !summa_http_auth__tls_ctx || summa_http_auth__tls_ctx->req != req)
        return nullptr;
    return summa_http_auth__tls_ctx;
}

bool summa_http_auth_extract_bearer(const SummaHttpRequest* req, char** out_token) {
    if (out_token)
        *out_token = nullptr;
    if (!req || !out_token)
        return false;
    const char* hdr = summa_http_request_header(req, "Authorization");
    if (!hdr)
        return false;

    SummaHttpAuthorization auth = {0};
    if (!summa_http_authorization_parse(hdr, &auth) || !auth.is_bearer || !auth.token || !*auth.token) {
        summa_http_authorization_free(&auth);
        return false;
    }

    size_t len = strlen(auth.token);
    char*  dup = malloc(len + 1u);
    if (!dup) {
        summa_http_authorization_free(&auth);
        return false;
    }
    memcpy(dup, auth.token, len + 1u);
    summa_http_authorization_free(&auth);
    *out_token = dup;
    return true;
}

void summa_http_auth_send_unauthorized(
    SummaHttpResponse* resp, const char* scheme, const char* realm, const char* error_code, const char* error_desc) {
    if (!resp)
        return;

    const char* eff_scheme = (scheme && *scheme) ? scheme : "Bearer";
    const char* eff_realm  = (realm && *realm) ? realm : "Restricted";

    char   www_buf[512] = {0};
    size_t pos          = 0u;
    int    n            = snprintf(www_buf, sizeof(www_buf), "%s realm=\"", eff_scheme);
    if (n > 0)
        pos = ((size_t)n < sizeof(www_buf)) ? (size_t)n : sizeof(www_buf) - 1u;
    summa_http_auth__json_append_escaped(www_buf, sizeof(www_buf), &pos, eff_realm);
    if (pos + 1u < sizeof(www_buf)) {
        www_buf[pos++] = '"';
        www_buf[pos]   = '\0';
    }
    if (error_code && *error_code && pos + 16u < sizeof(www_buf)) {
        int m = snprintf(www_buf + pos, sizeof(www_buf) - pos, ", error=\"");
        if (m > 0)
            pos += ((size_t)m < sizeof(www_buf) - pos) ? (size_t)m : sizeof(www_buf) - pos - 1u;
        summa_http_auth__json_append_escaped(www_buf, sizeof(www_buf), &pos, error_code);
        if (pos + 1u < sizeof(www_buf)) {
            www_buf[pos++] = '"';
            www_buf[pos]   = '\0';
        }
    }

    const char* desc = (error_desc && *error_desc) ? error_desc : "unauthorized";
    char        body_buf[512];
    size_t      bpos = 0u;
    int         bn   = snprintf(body_buf, sizeof(body_buf), "{\"error\":\"unauthorized\",\"message\":\"");
    if (bn > 0)
        bpos = ((size_t)bn < sizeof(body_buf)) ? (size_t)bn : sizeof(body_buf) - 1u;
    summa_http_auth__json_append_escaped(body_buf, sizeof(body_buf), &bpos, desc);
    if (bpos + 2u < sizeof(body_buf)) {
        body_buf[bpos++] = '"';
        body_buf[bpos++] = '}';
        body_buf[bpos]   = '\0';
    }

    resp->status = 401;
    (void)summa_http_response_set_header(resp, "WWW-Authenticate", www_buf);
    (void)summa_http_response_set_header(resp, "Content-Type", "application/json; charset=utf-8");
    (void)summa_http_response_set_body(resp, body_buf, bpos);
}

static void summa_http_auth__reject(const SummaHttpRequest*     req,
                                    SummaHttpResponse*          resp,
                                    SummaHttpAuthUnauthorizedFn hook,
                                    void*                       userdata,
                                    const char*                 scheme,
                                    const char*                 realm,
                                    const char*                 error_code,
                                    const char*                 reason) {
    if (hook) {
        hook(req, resp, reason ? reason : "unauthorized", userdata);
    } else {
        summa_http_auth_send_unauthorized(resp, scheme, realm, error_code, reason);
    }
}

void summa_http_auth_basic_middleware(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx) {
    const SummaHttpBasicAuthConfig* cfg   = (const SummaHttpBasicAuthConfig*)mw_ctx;
    const char*                     realm = (cfg && cfg->realm) ? cfg->realm : "Restricted";
    const char*                     hdr   = summa_http_request_header(req, "Authorization");

    if (!hdr) {
        if (cfg && cfg->optional) {
            SummaHttpAuthContext anon = {
                .req = req, .authenticated = false, .scheme = "Basic", .subject = "", .token = nullptr};
            const SummaHttpAuthContext* prev = summa_http_auth__tls_ctx;
            summa_http_auth__tls_ctx         = &anon;
            next(req, resp, worker_id, worker_tls, next_ctx);
            summa_http_auth__tls_ctx = prev;
            return;
        }
        summa_http_auth__reject(req,
                                resp,
                                cfg ? cfg->on_unauthorized : nullptr,
                                cfg ? cfg->userdata : nullptr,
                                "Basic",
                                realm,
                                nullptr,
                                "missing Authorization header");
        return;
    }

    SummaHttpAuthorization auth = {0};
    if (!summa_http_authorization_parse(hdr, &auth) || !auth.is_basic || !auth.basic_user || !auth.basic_pass) {
        summa_http_authorization_free(&auth);
        summa_http_auth__reject(req,
                                resp,
                                cfg ? cfg->on_unauthorized : nullptr,
                                cfg ? cfg->userdata : nullptr,
                                "Basic",
                                realm,
                                "invalid_request",
                                "invalid Basic credentials");
        return;
    }

    bool  ok        = false;
    void* principal = nullptr;
    if (cfg && cfg->verify) {
        ok = cfg->verify(auth.basic_user, auth.basic_pass, &principal, cfg->userdata);
    } else if (cfg && cfg->username && cfg->password) {
        bool user_ok = summa_http_auth__ct_str_eq(auth.basic_user, cfg->username);
        bool pass_ok = summa_http_auth__ct_str_eq(auth.basic_pass, cfg->password);
        ok           = user_ok & pass_ok;
    }

    if (!ok) {
        summa_http_authorization_free(&auth);
        summa_http_auth__reject(req,
                                resp,
                                cfg ? cfg->on_unauthorized : nullptr,
                                cfg ? cfg->userdata : nullptr,
                                "Basic",
                                realm,
                                "invalid_credentials",
                                "invalid username or password");
        return;
    }

    SummaHttpAuthContext ctx = {
        .req           = req,
        .authenticated = true,
        .scheme        = "Basic",
        .subject       = auth.basic_user,
        .token         = auth.token,
        .jwt_claims    = nullptr,
        .principal     = principal,
    };
    const SummaHttpAuthContext* prev = summa_http_auth__tls_ctx;
    summa_http_auth__tls_ctx         = &ctx;
    next(req, resp, worker_id, worker_tls, next_ctx);
    summa_http_auth__tls_ctx = prev;
    summa_http_authorization_free(&auth);
}

void summa_http_auth_bearer_middleware(const SummaHttpRequest* req,
                                       SummaHttpResponse*      resp,
                                       uint32_t                worker_id,
                                       void*                   worker_tls,
                                       SummaHttpNextFn         next,
                                       const SummaHttpNext*    next_ctx,
                                       void*                   mw_ctx) {
    const SummaHttpBearerAuthConfig* cfg   = (const SummaHttpBearerAuthConfig*)mw_ctx;
    const char*                      realm = (cfg && cfg->realm) ? cfg->realm : "Restricted";
    const char*                      hdr   = summa_http_request_header(req, "Authorization");

    if (!hdr) {
        if (cfg && cfg->optional) {
            SummaHttpAuthContext anon = {
                .req = req, .authenticated = false, .scheme = "Bearer", .subject = "", .token = nullptr};
            const SummaHttpAuthContext* prev = summa_http_auth__tls_ctx;
            summa_http_auth__tls_ctx         = &anon;
            next(req, resp, worker_id, worker_tls, next_ctx);
            summa_http_auth__tls_ctx = prev;
            return;
        }
        summa_http_auth__reject(req,
                                resp,
                                cfg ? cfg->on_unauthorized : nullptr,
                                cfg ? cfg->userdata : nullptr,
                                "Bearer",
                                realm,
                                nullptr,
                                "missing Authorization header");
        return;
    }

    char* token = nullptr;
    if (!summa_http_auth_extract_bearer(req, &token)) {
        summa_http_auth__reject(req,
                                resp,
                                cfg ? cfg->on_unauthorized : nullptr,
                                cfg ? cfg->userdata : nullptr,
                                "Bearer",
                                realm,
                                "invalid_request",
                                "invalid Bearer Authorization header");
        return;
    }

    char  subject[256] = {0};
    void* principal    = nullptr;
    bool  ok           = false;
    if (cfg && cfg->verify) {
        ok = cfg->verify(token, subject, sizeof(subject), &principal, cfg->userdata);
    } else if (cfg && cfg->expected_token) {
        ok = summa_http_auth__ct_str_eq(token, cfg->expected_token);
    }

    if (!ok) {
        summa_crypto_wipe(token, strlen(token));
        free(token);
        summa_http_auth__reject(req,
                                resp,
                                cfg ? cfg->on_unauthorized : nullptr,
                                cfg ? cfg->userdata : nullptr,
                                "Bearer",
                                realm,
                                "invalid_token",
                                "invalid bearer token");
        return;
    }

    SummaHttpAuthContext ctx = {
        .req           = req,
        .authenticated = true,
        .scheme        = "Bearer",
        .subject       = subject,
        .token         = token,
        .jwt_claims    = nullptr,
        .principal     = principal,
    };
    const SummaHttpAuthContext* prev = summa_http_auth__tls_ctx;
    summa_http_auth__tls_ctx         = &ctx;
    next(req, resp, worker_id, worker_tls, next_ctx);
    summa_http_auth__tls_ctx = prev;
    summa_crypto_wipe(token, strlen(token));
    free(token);
}

void summa_http_auth_jwt_middleware(const SummaHttpRequest* req,
                                    SummaHttpResponse*      resp,
                                    uint32_t                worker_id,
                                    void*                   worker_tls,
                                    SummaHttpNextFn         next,
                                    const SummaHttpNext*    next_ctx,
                                    void*                   mw_ctx) {
    const SummaHttpJwtAuthConfig* cfg   = (const SummaHttpJwtAuthConfig*)mw_ctx;
    const char*                   realm = (cfg && cfg->realm) ? cfg->realm : "Restricted";

    if (!cfg || !cfg->key || cfg->key_len == 0u) {
        resp->status = 500;
        (void)summa_http_response_set_header(resp, "Content-Type", "application/json; charset=utf-8");
        (void)summa_http_response_set_body_cstr(resp, "{\"error\":\"misconfigured_jwt_auth\"}");
        return;
    }

    char*       token         = nullptr;
    const char* auth_hdr      = summa_http_request_header(req, "Authorization");
    bool        malformed_hdr = false;
    if (auth_hdr) {
        if (!summa_http_auth_extract_bearer(req, &token))
            malformed_hdr = true;
    } else if (cfg->cookie_name && *cfg->cookie_name) {
        SummaHttpCookieList cookies = {0};
        if (summa_http_cookies_parse_request(req, &cookies)) {
            const char* cval = summa_http_cookies_get(&cookies, cfg->cookie_name);
            if (cval && *cval) {
                size_t clen = strlen(cval);
                token       = malloc(clen + 1u);
                if (token)
                    memcpy(token, cval, clen + 1u);
            }
            summa_http_cookies_free(&cookies);
        }
    }

    if (malformed_hdr) {
        summa_http_auth__reject(req,
                                resp,
                                cfg->on_unauthorized,
                                cfg->userdata,
                                "Bearer",
                                realm,
                                "invalid_request",
                                "invalid Bearer header");
        return;
    }

    if (!token) {
        if (cfg->optional) {
            SummaHttpAuthContext        anon = {.req = req, .authenticated = false, .scheme = "JWT", .subject = ""};
            const SummaHttpAuthContext* prev = summa_http_auth__tls_ctx;
            summa_http_auth__tls_ctx         = &anon;
            next(req, resp, worker_id, worker_tls, next_ctx);
            summa_http_auth__tls_ctx = prev;
            return;
        }
        summa_http_auth__reject(
            req, resp, cfg->on_unauthorized, cfg->userdata, "Bearer", realm, nullptr, "missing JWT credentials");
        return;
    }

    SummaJsonValue     claims = summa_json_null();
    SummaHttpJwtStatus st     = summa_http_jwt_verify(
        token, strlen(token), cfg->alg, cfg->key, cfg->key_len, &cfg->verify_opts, &claims, nullptr);
    if (st != SUMMA_HTTP_JWT_OK) {
        summa_crypto_wipe(token, strlen(token));
        free(token);
        summa_json_free(&claims);
        summa_http_auth__reject(req,
                                resp,
                                cfg->on_unauthorized,
                                cfg->userdata,
                                "Bearer",
                                realm,
                                "invalid_token",
                                summa_http_jwt_status_str(st));
        return;
    }

    const SummaJsonValue* sub_val = summa_json_object_get(&claims, "sub");
    const char*           sub_str =
        (sub_val && sub_val->type == SUMMA_JSON_STRING && sub_val->as.string.data) ? sub_val->as.string.data : "";

    SummaHttpAuthContext ctx = {
        .req           = req,
        .authenticated = true,
        .scheme        = "JWT",
        .subject       = sub_str,
        .token         = token,
        .jwt_claims    = &claims,
        .principal     = nullptr,
    };
    const SummaHttpAuthContext* prev = summa_http_auth__tls_ctx;
    summa_http_auth__tls_ctx         = &ctx;
    next(req, resp, worker_id, worker_tls, next_ctx);
    summa_http_auth__tls_ctx = prev;

    summa_json_free(&claims);
    summa_crypto_wipe(token, strlen(token));
    free(token);
}

#endif /* SUMMA_HTTP_AUTH_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_AUTH_IMPLEMENTATION */

/* ── Optional Scheme Implementation ───────────────────────────────────────── */
#ifdef SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_HTTP_AUTH_SCM_MAX_DEPTH 512u

static _Thread_local char SUMMA_HTTP_AUTH_SCM_ERR[512];

static bool summa_http_auth_scm__eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_http_auth_scm__bytes(const SummaSchemeValue* v, const uint8_t** out_ptr, size_t* out_len) {
    if (!v || !out_ptr || !out_len)
        return false;
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *out_ptr = v->value.bytevector.value->data;
        *out_len = v->value.bytevector.value->length;
        return true;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_ptr = (const uint8_t*)(v->value.string.value->value ? v->value.string.value->value : "");
        *out_len = v->value.string.value->length;
        return true;
    }
    return false;
}

static bool summa_http_auth_scm__str_or_sym(const SummaSchemeValue* v, const char** out_str, size_t* out_len) {
    if (!v || !out_str)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_str = v->value.string.value->value ? v->value.string.value->value : "";
        if (out_len)
            *out_len = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_str = v->value.symbol.value->value;
        if (out_len)
            *out_len = v->value.symbol.value->length;
        return true;
    }
    return false;
}

static bool summa_http_auth_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    const char* s = nullptr;
    return summa_http_auth_scm__str_or_sym(k, &s, nullptr) && summa_http_auth_scm__eq_ci(s, target);
}

static const SummaSchemeValue* summa_http_auth_scm__entry_val(const SummaSchemeValue* entry,
                                                              SummaSchemeValue*       storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static bool summa_http_auth_scm__req_header(const SummaSchemeValue* req, const char* hdr_name, const char** out_val) {
    *out_val = nullptr;
    if (!req || req->type != SummaSchemePairType || !req->value.pair)
        return false;

    SummaSchemeValue cur = *req;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_auth_scm__key_matches(&entry->value.pair->car, "headers")) {
            SummaSchemeValue hc = entry->value.pair->cdr;
            if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
                (hc.value.pair->car.type == SummaSchemeNullType ||
                 (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
                  hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
                hc = hc.value.pair->car;
            }
            while (hc.type == SummaSchemePairType && hc.value.pair) {
                const SummaSchemeValue* he = &hc.value.pair->car;
                if (he->type == SummaSchemePairType && he->value.pair &&
                    summa_http_auth_scm__key_matches(&he->value.pair->car, hdr_name)) {
                    SummaSchemeValue        hvs = {0};
                    const SummaSchemeValue* hv  = summa_http_auth_scm__entry_val(he, &hvs);
                    if (hv && hv->type == SummaSchemeStringType && hv->value.string.value &&
                        hv->value.string.value->value) {
                        *out_val = hv->value.string.value->value;
                        return true;
                    }
                }
                hc = hc.value.pair->cdr;
            }
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

/* ── Self-Contained JSON <-> Scheme Value Conversion ──────────────────────── */

static bool summa_http_auth_scm__json_to_scheme(const SummaJsonValue* val, SummaSchemeValue* out, size_t depth) {
    if (!val || !out || depth > SUMMA_HTTP_AUTH_SCM_MAX_DEPTH)
        return false;

    switch (val->type) {
    case SUMMA_JSON_NULL:
        *out = summa_make_scheme_symbol("null");
        return true;

    case SUMMA_JSON_BOOL:
        *out = summa_make_scheme_boolean(val->as.boolean);
        return true;

    case SUMMA_JSON_NUMBER: {
        double d = val->as.number;
        if (isfinite(d) && trunc(d) == d && !(d == 0.0 && signbit(d)) && d >= -9223372036854775808.0 &&
            d < 9223372036854775808.0) {
            int64_t iv = (int64_t)d;
            if ((double)iv == d) {
                *out = summa_make_scheme_integer(iv);
                return true;
            }
        }
        *out = summa_make_scheme_floating(d);
        return true;
    }

    case SUMMA_JSON_STRING: {
        SummaString s = summa_scheme_string_make_n(val->as.string.data ? val->as.string.data : "", val->as.string.len);
        if (!s)
            return false;
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
        return true;
    }

    case SUMMA_JSON_ARRAY: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.array.len; i > 0u; --i) {
            SummaSchemeValue elem = summa_make_scheme_null();
            if (!summa_http_auth_scm__json_to_scheme(&val->as.array.items[i - 1u], &elem, depth + 1u)) {
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(elem, list);
        }
        *out = list;
        return true;
    }

    case SUMMA_JSON_OBJECT: {
        SummaSchemeValue alist = summa_make_scheme_null();
        for (size_t i = val->as.object.len; i > 0u; --i) {
            const SummaJsonMember* m    = &val->as.object.entries[i - 1u];
            SummaString            kstr = summa_scheme_string_make_n(m->key ? m->key : "", m->key_len);
            if (!kstr) {
                summa_scheme_value_free(&alist);
                return false;
            }
            SummaSchemeValue vval = summa_make_scheme_null();
            if (!summa_http_auth_scm__json_to_scheme(&m->value, &vval, depth + 1u)) {
                summa_scheme_string_release(kstr);
                summa_scheme_value_free(&alist);
                return false;
            }
            SummaSchemeValue kval  = {.type = SummaSchemeStringType, .value.string = {.value = kstr}};
            SummaSchemeValue entry = summa_scheme_pair_make(kval, vval);
            alist                  = summa_scheme_pair_make(entry, alist);
        }
        *out = alist;
        return true;
    }
    }
    return false;
}

static bool summa_http_auth_scm__is_alist(const SummaSchemeValue* val) {
    if (!val || val->type != SummaSchemePairType || !val->value.pair)
        return false;
    SummaSchemeValue cur = *val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemePairType || !elem->value.pair)
            return false;
        const SummaSchemeValue* k = &elem->value.pair->car;
        if (k->type == SummaSchemeStringType && k->value.string.value) {
            /* valid */
        } else if (k->type == SummaSchemeSymbolType && k->value.symbol.value) {
            if (strcmp(k->value.symbol.value->value, "null") == 0 &&
                summa_scheme_is_proper_list(&elem->value.pair->cdr, nullptr)) {
                return false;
            }
        } else {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool summa_http_auth_scm__scheme_to_json(
    const SummaSchemeValue* val, SummaJsonValue* out, char* err_buf, size_t err_cap, size_t depth) {
    if (!val || !out || depth > SUMMA_HTTP_AUTH_SCM_MAX_DEPTH) {
        snprintf(err_buf, err_cap, "invalid argument or max depth exceeded");
        return false;
    }

    switch (val->type) {
    case SummaSchemeNullType:
        *out = summa_json_array();
        return true;

    case SummaSchemeBooleanType:
        *out = summa_json_bool(val->value.boolean.value);
        return true;

    case SummaSchemeIntegerType:
        *out = summa_json_number((double)val->value.integer.value);
        return true;

    case SummaSchemeFloatingType:
        if (!isfinite(val->value.floating.value)) {
            snprintf(err_buf, err_cap, "non-finite floating value in JWT claims");
            return false;
        }
        *out = summa_json_number(val->value.floating.value);
        return true;

    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        if (!summa_scheme_number_to_double(val, &d) || !isfinite(d)) {
            snprintf(err_buf, err_cap, "non-finite numeric value in JWT claims");
            return false;
        }
        *out = summa_json_number(d);
        return true;
    }

    case SummaSchemeStringType: {
        SummaString    s    = val->value.string.value;
        SummaJsonValue jstr = summa_json_string_n((s && s->value) ? s->value : "", s ? s->length : 0u);
        if (jstr.type != SUMMA_JSON_STRING) {
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
        *out = jstr;
        return true;
    }

    case SummaSchemeSymbolType:
        if (val->value.symbol.value && strcmp(val->value.symbol.value->value, "null") == 0) {
            *out = summa_json_null();
            return true;
        }
        snprintf(err_buf, err_cap, "unsupported symbol in JSON claims (only 'null)");
        return false;

    case SummaSchemeVectorType: {
        SummaList      vec = val->value.vector.value;
        SummaJsonValue arr = summa_json_array();
        size_t         len = vec ? vec->length : 0u;
        for (size_t i = 0u; i < len; ++i) {
            SummaJsonValue item = summa_json_null();
            if (!summa_http_auth_scm__scheme_to_json(&vec->value[i], &item, err_buf, err_cap, depth + 1u)) {
                summa_json_free(&arr);
                return false;
            }
            if (!summa_json_array_push(&arr, item)) {
                summa_json_free(&item);
                summa_json_free(&arr);
                snprintf(err_buf, err_cap, "out of memory");
                return false;
            }
        }
        *out = arr;
        return true;
    }

    case SummaSchemePairType: {
        if (!summa_scheme_is_proper_list(val, nullptr)) {
            snprintf(err_buf, err_cap, "improper or cyclic list in JWT claims");
            return false;
        }
        if (summa_http_auth_scm__is_alist(val)) {
            SummaJsonValue   obj = summa_json_object();
            SummaSchemeValue cur = *val;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                const char*             kdata = "";
                size_t                  klen  = 0u;
                (void)summa_http_auth_scm__str_or_sym(&entry->value.pair->car, &kdata, &klen);
                SummaJsonValue jv = summa_json_null();
                if (!summa_http_auth_scm__scheme_to_json(&entry->value.pair->cdr, &jv, err_buf, err_cap, depth + 1u)) {
                    summa_json_free(&obj);
                    return false;
                }
                if (!summa_json_object_set_n(&obj, kdata, klen, jv)) {
                    summa_json_free(&jv);
                    summa_json_free(&obj);
                    snprintf(err_buf, err_cap, "out of memory");
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = obj;
            return true;
        }

        SummaJsonValue   arr = summa_json_array();
        SummaSchemeValue cur = *val;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaJsonValue item = summa_json_null();
            if (!summa_http_auth_scm__scheme_to_json(&cur.value.pair->car, &item, err_buf, err_cap, depth + 1u)) {
                summa_json_free(&arr);
                return false;
            }
            if (!summa_json_array_push(&arr, item)) {
                summa_json_free(&item);
                summa_json_free(&arr);
                snprintf(err_buf, err_cap, "out of memory");
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        *out = arr;
        return true;
    }

    default:
        snprintf(err_buf, err_cap, "unsupported Scheme value in JWT claims");
        return false;
    }
}

static bool summa_http_auth_scm__parse_alg(const SummaSchemeValue* v, SummaHttpJwtAlg* out_alg) {
    const char* name = nullptr;
    if (!summa_http_auth_scm__str_or_sym(v, &name, nullptr))
        return false;
    return summa_http_jwt_alg_parse(name, out_alg);
}

static bool summa_http_auth_scm__parse_verify_opts(const SummaSchemeValue* v, SummaHttpJwtVerifyOpts* out_opts) {
    *out_opts = summa_http_jwt_verify_opts_default();
    if (!v || v->type == SummaSchemeNullType || (v->type == SummaSchemeBooleanType && !summa_scheme_truthy(v)))
        return true;
    if (v->type != SummaSchemePairType || !summa_scheme_is_proper_list(v, nullptr))
        return false;

    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair)
            return false;
        const SummaSchemeValue* key = &entry->value.pair->car;
        SummaSchemeValue        tmp = {0};
        const SummaSchemeValue* val = summa_http_auth_scm__entry_val(entry, &tmp);
        if (!val)
            return false;

        if (summa_http_auth_scm__key_matches(key, "now")) {
            int64_t iv = 0;
            if (!summa_scheme_number_to_i64(val, &iv))
                return false;
            out_opts->now_epoch = iv;
        } else if (summa_http_auth_scm__key_matches(key, "leeway")) {
            int64_t iv = 0;
            if (!summa_scheme_number_to_i64(val, &iv) || iv < 0)
                return false;
            out_opts->leeway_sec = iv;
        } else if (summa_http_auth_scm__key_matches(key, "iss") || summa_http_auth_scm__key_matches(key, "issuer")) {
            const char* s = nullptr;
            if (!summa_http_auth_scm__str_or_sym(val, &s, nullptr))
                return false;
            out_opts->expected_iss = s;
        } else if (summa_http_auth_scm__key_matches(key, "aud") || summa_http_auth_scm__key_matches(key, "audience")) {
            const char* s = nullptr;
            if (!summa_http_auth_scm__str_or_sym(val, &s, nullptr))
                return false;
            out_opts->expected_aud = s;
        } else if (summa_http_auth_scm__key_matches(key, "sub") || summa_http_auth_scm__key_matches(key, "subject")) {
            const char* s = nullptr;
            if (!summa_http_auth_scm__str_or_sym(val, &s, nullptr))
                return false;
            out_opts->expected_sub = s;
        } else if (summa_http_auth_scm__key_matches(key, "kid")) {
            const char* s = nullptr;
            if (!summa_http_auth_scm__str_or_sym(val, &s, nullptr))
                return false;
            out_opts->expected_kid = s;
        } else if (summa_http_auth_scm__key_matches(key, "skip-time-checks") ||
                   summa_http_auth_scm__key_matches(key, "skip-time-checks?")) {
            out_opts->skip_time_checks = summa_scheme_truthy(val);
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

/* ── Native Scheme Procedures ─────────────────────────────────────────────── */

static SummaSchemeError summa_http_auth_scm_jwt_sign([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u))
        return summa_make_error("jwt-sign - expects 3 or 4 arguments (alg key claims [kid])");

    SummaHttpJwtAlg alg = SUMMA_HTTP_JWT_ALG_HS256;
    if (!summa_http_auth_scm__parse_alg(&args->value[0], &alg))
        return summa_make_error("jwt-sign - alg must be 'hs256, 'hs512, or 'eddsa");

    const uint8_t* key     = nullptr;
    size_t         key_len = 0u;
    if (!summa_http_auth_scm__bytes(&args->value[1], &key, &key_len) || key_len == 0u)
        return summa_make_error("jwt-sign - key must be a non-empty string or bytevector");
    if (alg == SUMMA_HTTP_JWT_ALG_EDDSA && key_len != 32u)
        return summa_make_error("jwt-sign - EdDSA key must be a 32-byte seed");

    const char* kid = nullptr;
    if (args->length == 4u && args->value[3].type != SummaSchemeBooleanType) {
        if (!summa_http_auth_scm__str_or_sym(&args->value[3], &kid, nullptr))
            return summa_make_error("jwt-sign - optional kid must be a string, symbol, or #f");
    }

    SummaJsonValue claims = summa_json_null();
    if (args->value[2].type == SummaSchemeNullType) {
        claims = summa_json_object();
    } else {
        char err[256] = {0};
        if (!summa_http_auth_scm__scheme_to_json(&args->value[2], &claims, err, sizeof(err), 0u) ||
            claims.type != SUMMA_JSON_OBJECT) {
            summa_json_free(&claims);
            snprintf(SUMMA_HTTP_AUTH_SCM_ERR,
                     sizeof(SUMMA_HTTP_AUTH_SCM_ERR),
                     "jwt-sign - claims must be an alist: %s",
                     err);
            return summa_make_error(SUMMA_HTTP_AUTH_SCM_ERR);
        }
    }

    char* tok = summa_http_jwt_sign(alg, key, key_len, &claims, kid);
    summa_json_free(&claims);
    if (!tok)
        return summa_make_error("jwt-sign - failed signing JWT");

    SummaString s = summa_scheme_string_make_n(tok, strlen(tok));
    free(tok);
    if (!s)
        return summa_make_error("jwt-sign - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError
summa_http_auth_scm__jwt_verify_common(const SummaList args, bool return_result_pair, SummaSchemeValue* out) {
    const char* fn = return_result_pair ? "jwt-verify-result" : "jwt-verify";
    if (!args || (args->length != 3u && args->length != 4u)) {
        snprintf(SUMMA_HTTP_AUTH_SCM_ERR,
                 sizeof(SUMMA_HTTP_AUTH_SCM_ERR),
                 "%s - expects 3 or 4 arguments (token alg key [opts])",
                 fn);
        return summa_make_error(SUMMA_HTTP_AUTH_SCM_ERR);
    }

    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value) {
        if (return_result_pair) {
            *out =
                summa_scheme_pair_make(summa_make_scheme_boolean(false), summa_make_scheme_string("malformed_token"));
            return summa_success();
        }
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaHttpJwtAlg alg = SUMMA_HTTP_JWT_ALG_HS256;
    if (!summa_http_auth_scm__parse_alg(&args->value[1], &alg)) {
        snprintf(SUMMA_HTTP_AUTH_SCM_ERR,
                 sizeof(SUMMA_HTTP_AUTH_SCM_ERR),
                 "%s - alg must be 'hs256, 'hs512, or 'eddsa",
                 fn);
        return summa_make_error(SUMMA_HTTP_AUTH_SCM_ERR);
    }

    const uint8_t* key     = nullptr;
    size_t         key_len = 0u;
    if (!summa_http_auth_scm__bytes(&args->value[2], &key, &key_len) || key_len == 0u) {
        snprintf(SUMMA_HTTP_AUTH_SCM_ERR,
                 sizeof(SUMMA_HTTP_AUTH_SCM_ERR),
                 "%s - key must be a non-empty string or bytevector",
                 fn);
        return summa_make_error(SUMMA_HTTP_AUTH_SCM_ERR);
    }
    if (alg == SUMMA_HTTP_JWT_ALG_EDDSA && key_len != 32u) {
        snprintf(
            SUMMA_HTTP_AUTH_SCM_ERR, sizeof(SUMMA_HTTP_AUTH_SCM_ERR), "%s - EdDSA public key must be 32 bytes", fn);
        return summa_make_error(SUMMA_HTTP_AUTH_SCM_ERR);
    }

    SummaHttpJwtVerifyOpts opts = summa_http_jwt_verify_opts_default();
    if (args->length == 4u && !summa_http_auth_scm__parse_verify_opts(&args->value[3], &opts)) {
        snprintf(SUMMA_HTTP_AUTH_SCM_ERR, sizeof(SUMMA_HTTP_AUTH_SCM_ERR), "%s - invalid options alist", fn);
        return summa_make_error(SUMMA_HTTP_AUTH_SCM_ERR);
    }

    SummaString        tok_s  = args->value[0].value.string.value;
    SummaJsonValue     claims = summa_json_null();
    SummaHttpJwtStatus st     = summa_http_jwt_verify(
        tok_s->value ? tok_s->value : "", tok_s->length, alg, key, key_len, &opts, &claims, nullptr);

    if (st != SUMMA_HTTP_JWT_OK) {
        summa_json_free(&claims);
        if (return_result_pair) {
            *out = summa_scheme_pair_make(summa_make_scheme_boolean(false),
                                          summa_make_scheme_string(summa_http_jwt_status_str(st)));
        } else {
            *out = summa_make_scheme_boolean(false);
        }
        return summa_success();
    }

    SummaSchemeValue scm_claims = summa_make_scheme_null();
    bool             ok         = summa_http_auth_scm__json_to_scheme(&claims, &scm_claims, 0u);
    summa_json_free(&claims);
    if (!ok)
        return summa_make_error("jwt-verify - out of memory converting claims");

    *out = return_result_pair ? summa_scheme_pair_make(summa_make_scheme_boolean(true), scm_claims) : scm_claims;
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_jwt_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    return summa_http_auth_scm__jwt_verify_common(args, false, out);
}

static SummaSchemeError summa_http_auth_scm_jwt_verify_result([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    return summa_http_auth_scm__jwt_verify_common(args, true, out);
}

static SummaSchemeError summa_http_auth_scm_jwt_peek_header([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("jwt-peek-header - expects 1 token string argument");
    }
    SummaString        s   = args->value[0].value.string.value;
    SummaJsonValue     hdr = summa_json_null();
    SummaHttpJwtStatus st  = summa_http_jwt_peek_header(s->value ? s->value : "", s->length, &hdr);
    if (st != SUMMA_HTTP_JWT_OK) {
        summa_json_free(&hdr);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeValue scm = summa_make_scheme_null();
    bool             ok  = summa_http_auth_scm__json_to_scheme(&hdr, &scm, 0u);
    summa_json_free(&hdr);
    if (!ok)
        return summa_make_error("jwt-peek-header - out of memory");
    *out = scm;
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_cookie_sign([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("http-cookie-sign - expects 3 arguments (key name value)");
    const uint8_t* key     = nullptr;
    size_t         key_len = 0u;
    const char*    name    = nullptr;
    const uint8_t* val     = nullptr;
    size_t         val_len = 0u;
    if (!summa_http_auth_scm__bytes(&args->value[0], &key, &key_len) || key_len == 0u ||
        !summa_http_auth_scm__str_or_sym(&args->value[1], &name, nullptr) || !*name ||
        !summa_http_auth_scm__bytes(&args->value[2], &val, &val_len)) {
        return summa_make_error("http-cookie-sign - expects non-empty key, cookie name, and value");
    }

    char* signed_str = summa_http_cookie_sign(key, key_len, name, val, val_len);
    if (!signed_str)
        return summa_make_error("http-cookie-sign - failed signing cookie");
    SummaString s = summa_scheme_string_make_n(signed_str, strlen(signed_str));
    free(signed_str);
    if (!s)
        return summa_make_error("http-cookie-sign - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_cookie_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("http-cookie-verify - expects 3 arguments (key name signed-cookie)");
    const uint8_t* key     = nullptr;
    size_t         key_len = 0u;
    const char*    name    = nullptr;
    if (!summa_http_auth_scm__bytes(&args->value[0], &key, &key_len) || key_len == 0u ||
        !summa_http_auth_scm__str_or_sym(&args->value[1], &name, nullptr) || !*name ||
        args->value[2].type != SummaSchemeStringType || !args->value[2].value.string.value) {
        return summa_make_error("http-cookie-verify - expects non-empty key, cookie name, and string cookie");
    }

    const char* signed_str = args->value[2].value.string.value->value ? args->value[2].value.string.value->value : "";
    uint8_t*    val        = nullptr;
    size_t      val_len    = 0u;
    if (!summa_http_cookie_verify(key, key_len, name, signed_str, &val, &val_len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaString s = summa_scheme_string_make_n((const char*)val, val_len);
    summa_crypto_wipe(val, val_len);
    free(val);
    if (!s)
        return summa_make_error("http-cookie-verify - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_cookie_seal([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("http-cookie-seal - expects 3 arguments (key32 name plaintext)");
    const uint8_t* key     = nullptr;
    size_t         key_len = 0u;
    const char*    name    = nullptr;
    const uint8_t* pt      = nullptr;
    size_t         pt_len  = 0u;
    if (!summa_http_auth_scm__bytes(&args->value[0], &key, &key_len) || key_len != 32u ||
        !summa_http_auth_scm__str_or_sym(&args->value[1], &name, nullptr) || !*name ||
        !summa_http_auth_scm__bytes(&args->value[2], &pt, &pt_len)) {
        return summa_make_error("http-cookie-seal - expects 32-byte key, cookie name, and plaintext");
    }

    char* sealed = summa_http_cookie_seal(key, name, pt, pt_len);
    if (!sealed)
        return summa_make_error("http-cookie-seal - failed sealing cookie");
    SummaString s = summa_scheme_string_make_n(sealed, strlen(sealed));
    free(sealed);
    if (!s)
        return summa_make_error("http-cookie-seal - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_cookie_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 3u)
        return summa_make_error("http-cookie-open - expects 3 arguments (key32 name sealed-cookie)");
    const uint8_t* key     = nullptr;
    size_t         key_len = 0u;
    const char*    name    = nullptr;
    if (!summa_http_auth_scm__bytes(&args->value[0], &key, &key_len) || key_len != 32u ||
        !summa_http_auth_scm__str_or_sym(&args->value[1], &name, nullptr) || !*name ||
        args->value[2].type != SummaSchemeStringType || !args->value[2].value.string.value) {
        return summa_make_error("http-cookie-open - expects 32-byte key, cookie name, and string cookie");
    }

    const char* sealed = args->value[2].value.string.value->value ? args->value[2].value.string.value->value : "";
    uint8_t*    pt     = nullptr;
    size_t      pt_len = 0u;
    if (!summa_http_cookie_open(key, name, sealed, &pt, &pt_len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaString s = summa_scheme_string_make_n((const char*)pt, pt_len);
    summa_crypto_wipe(pt, pt_len);
    free(pt);
    if (!s)
        return summa_make_error("http-cookie-open - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_bearer_token([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-bearer-token - expects 1 request argument");
    const char* auth_hdr = nullptr;
    if (!summa_http_auth_scm__req_header(&args->value[0], "authorization", &auth_hdr) || !auth_hdr) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaHttpAuthorization auth = {0};
    if (!summa_http_authorization_parse(auth_hdr, &auth) || !auth.is_bearer || !auth.token || !*auth.token) {
        summa_http_authorization_free(&auth);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaString s = summa_scheme_string_make_n(auth.token, strlen(auth.token));
    summa_http_authorization_free(&auth);
    if (!s)
        return summa_make_error("http-bearer-token - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_http_auth_scm_cookie_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-cookie-ref - expects 2 arguments (req cookie-name)");
    const char* name = nullptr;
    if (!summa_http_auth_scm__str_or_sym(&args->value[1], &name, nullptr) || !*name)
        return summa_make_error("http-cookie-ref - cookie name must be non-empty string or symbol");

    const char* cookie_hdr = nullptr;
    if (!summa_http_auth_scm__req_header(&args->value[0], "cookie", &cookie_hdr) || !cookie_hdr) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaHttpCookieList list = {0};
    if (!summa_http_cookies_parse(cookie_hdr, &list)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const char* val = summa_http_cookies_get(&list, name);
    if (!val) {
        summa_http_cookies_free(&list);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaString s = summa_scheme_string_make_n(val, strlen(val));
    summa_http_cookies_free(&list);
    if (!s)
        return summa_make_error("http-cookie-ref - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static const char* const SUMMA_HTTP_AUTH_SCHEME_PRELUDES[] = {
    "(define (summa-http-auth-assoc-ref lst key default)\n"
    "  (let ((found (assoc key lst)))\n"
    "    (if found (cdr found) default)))\n"
    "\n"
    "(define (summa-http-auth-opt-ref opts key default)\n"
    "  (if (not (pair? opts))\n"
    "      default\n"
    "      (let ((found (assoc key opts)))\n"
    "        (if found\n"
    "            (if (and (pair? (cdr found)) (null? (cddr found)))\n"
    "                (cadr found)\n"
    "                (cdr found))\n"
    "            default))))\n"
    "\n"
    "(define (summa-http-auth-ensure-proc fn)\n"
    "  (if (procedure? fn) fn (eval fn (interaction-environment))))\n"
    "\n"
    "(define (summa-http-auth-with-auth req claims)\n"
    "  (let loop ((cur req) (acc '()))\n"
    "    (if (not (pair? cur))\n"
    "        (cons (cons 'auth claims) (reverse acc))\n"
    "        (if (and (pair? (car cur)) (eq? (caar cur) 'auth))\n"
    "            (loop (cdr cur) acc)\n"
    "            (loop (cdr cur) (cons (car cur) acc))))))\n"
    "\n"
    "(define (http-request-auth req)\n"
    "  (summa-http-auth-assoc-ref req 'auth #f))\n",

    "(define (summa-http-auth-401 realm msg)\n"
    "  (list (cons 'status 401)\n"
    "        (cons 'headers (list (cons \"WWW-Authenticate\" (string-append \"Bearer realm=\\\"\" realm \"\\\"\"))\n"
    "                             (cons \"Content-Type\" \"application/json; charset=utf-8\")))\n"
    "        (cons 'body (string-append \"{\\\"error\\\":\\\"unauthorized\\\",\\\"message\\\":\\\"\" msg "
    "\"\\\"}\"))))\n"
    "\n"
    "(define (summa-http-auth-mw-jwt handler alg key opts req)\n"
    "  (let* ((realm (summa-http-auth-opt-ref opts 'realm \"Restricted\"))\n"
    "         (cname (summa-http-auth-opt-ref opts 'cookie #f))\n"
    "         (opt? (summa-http-auth-opt-ref opts 'optional? #f))\n"
    "         (auth-hdr (let loop ((hs (summa-http-auth-assoc-ref req 'headers '())))\n"
    "                     (cond ((not (pair? hs)) #f)\n"
    "                           ((and (pair? (car hs)) (string? (caar hs)) (string-ci=? (caar hs) "
    "\"authorization\"))\n"
    "                            (cdar hs))\n"
    "                           (else (loop (cdr hs))))))\n"
    "         (tok (cond ((and auth-hdr (http-bearer-token req)) => (lambda (t) t))\n"
    "                    (auth-hdr 'malformed)\n"
    "                    (cname (http-cookie-ref req cname))\n"
    "                    (else #f))))\n"
    "    (cond\n"
    "      ((eq? tok 'malformed)\n"
    "       (summa-http-auth-401 realm \"invalid_bearer_header\"))\n"
    "      ((not tok)\n"
    "       (if opt?\n"
    "           ((summa-http-auth-ensure-proc handler) (summa-http-auth-with-auth req #f))\n"
    "           (summa-http-auth-401 realm \"missing_credentials\")))\n"
    "      (else\n"
    "       (let ((res (jwt-verify-result tok alg key opts)))\n"
    "         (if (car res)\n"
    "             ((summa-http-auth-ensure-proc handler) (summa-http-auth-with-auth req (cdr res)))\n"
    "             (summa-http-auth-401 realm (cdr res))))))))\n"
    "\n"
    "(define (wrap-jwt-auth handler alg key . rest)\n"
    "  (let ((opts (if (pair? rest) (car rest) '())))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-auth-mw-jwt\n"
    "                      (list 'quote handler)\n"
    "                      (list 'quote alg)\n"
    "                      (list 'quote key)\n"
    "                      (list 'quote opts)\n"
    "                      'req))\n"
    "          (interaction-environment))))\n",
};

bool summa_http_auth_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"jwt-sign", summa_http_auth_scm_jwt_sign},
        {"jwt-verify", summa_http_auth_scm_jwt_verify},
        {"jwt-verify-result", summa_http_auth_scm_jwt_verify_result},
        {"jwt-peek-header", summa_http_auth_scm_jwt_peek_header},
        {"http-cookie-sign", summa_http_auth_scm_cookie_sign},
        {"http-cookie-verify", summa_http_auth_scm_cookie_verify},
        {"http-cookie-seal", summa_http_auth_scm_cookie_seal},
        {"http-cookie-open", summa_http_auth_scm_cookie_open},
        {"http-bearer-token", summa_http_auth_scm_bearer_token},
        {"http-cookie-ref", summa_http_auth_scm_cookie_ref},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_AUTH_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_AUTH_SCHEME_PRELUDES[0]);
         ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_AUTH_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_AUTH_SCHEME_IMPLEMENTATION */
