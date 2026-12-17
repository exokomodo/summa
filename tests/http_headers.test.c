#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_headers.h>
#include <summa/http/http_headers.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <math.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef char* ScopedStr;
static void   free_scoped_str(ScopedStr s) {
    free(s);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedStr, var, (init), free_scoped_str)

typedef uint8_t* ScopedBytes;
static void      free_scoped_bytes(ScopedBytes b) {
    free(b);
}
#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, (init), free_scoped_bytes)

typedef SummaHttpServer* ScopedHttpSrv;
static void              destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}
#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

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

typedef SummaHttpContentType* ScopedCT;
static SummaHttpContentType*  alloc_ct(void) {
    return calloc(1u, sizeof(SummaHttpContentType));
}
static void destroy_ct(ScopedCT ct) {
    summa_http_content_type_free(ct);
    free(ct);
}
#define SCOPED_CT(var) SUMMA_TEST_SCOPED_VALUE(ScopedCT, var, alloc_ct(), destroy_ct)

typedef SummaHttpAcceptList* ScopedAccept;
static SummaHttpAcceptList*  alloc_accept(void) {
    return calloc(1u, sizeof(SummaHttpAcceptList));
}
static void destroy_accept(ScopedAccept a) {
    summa_http_accept_free(a);
    free(a);
}
#define SCOPED_ACCEPT(var) SUMMA_TEST_SCOPED_VALUE(ScopedAccept, var, alloc_accept(), destroy_accept)

typedef SummaHttpTokenList* ScopedTokens;
static SummaHttpTokenList*  alloc_tokens(void) {
    return calloc(1u, sizeof(SummaHttpTokenList));
}
static void destroy_tokens(ScopedTokens t) {
    summa_http_accept_tokens_free(t);
    free(t);
}
#define SCOPED_TOKENS(var) SUMMA_TEST_SCOPED_VALUE(ScopedTokens, var, alloc_tokens(), destroy_tokens)

typedef SummaHttpCookieList* ScopedCookies;
static SummaHttpCookieList*  alloc_cookies(void) {
    return calloc(1u, sizeof(SummaHttpCookieList));
}
static void destroy_cookies(ScopedCookies c) {
    summa_http_cookies_free(c);
    free(c);
}
#define SCOPED_COOKIES(var) SUMMA_TEST_SCOPED_VALUE(ScopedCookies, var, alloc_cookies(), destroy_cookies)

typedef SummaHttpAuthorization* ScopedAuth;
static SummaHttpAuthorization*  alloc_auth(void) {
    return calloc(1u, sizeof(SummaHttpAuthorization));
}
static void destroy_auth(ScopedAuth a) {
    summa_http_authorization_free(a);
    free(a);
}
#define SCOPED_AUTH(var) SUMMA_TEST_SCOPED_VALUE(ScopedAuth, var, alloc_auth(), destroy_auth)

typedef SummaHttpRangeList* ScopedRanges;
static SummaHttpRangeList*  alloc_ranges(void) {
    return calloc(1u, sizeof(SummaHttpRangeList));
}
static void destroy_ranges(ScopedRanges r) {
    summa_http_range_free(r);
    free(r);
}
#define SCOPED_RANGES(var) SUMMA_TEST_SCOPED_VALUE(ScopedRanges, var, alloc_ranges(), destroy_ranges)

typedef SummaHttpCacheControl* ScopedCC;
static SummaHttpCacheControl*  alloc_cc(void) {
    return calloc(1u, sizeof(SummaHttpCacheControl));
}
static void destroy_cc(ScopedCC cc) {
    summa_http_cache_control_free(cc);
    free(cc);
}
#define SCOPED_CC(var) SUMMA_TEST_SCOPED_VALUE(ScopedCC, var, alloc_cc(), destroy_cc)

typedef SummaHttpETag* ScopedETag;
static SummaHttpETag*  alloc_etag(void) {
    return calloc(1u, sizeof(SummaHttpETag));
}
static void destroy_etag(ScopedETag e) {
    summa_http_etag_free(e);
    free(e);
}
#define SCOPED_ETAG(var) SUMMA_TEST_SCOPED_VALUE(ScopedETag, var, alloc_etag(), destroy_etag)

typedef SummaHttpETagList* ScopedETagList;
static SummaHttpETagList*  alloc_etag_list(void) {
    return calloc(1u, sizeof(SummaHttpETagList));
}
static void destroy_etag_list(ScopedETagList l) {
    summa_http_etag_list_free(l);
    free(l);
}
#define SCOPED_ETAG_LIST(var) SUMMA_TEST_SCOPED_VALUE(ScopedETagList, var, alloc_etag_list(), destroy_etag_list)

typedef SummaHttpForwardedList* ScopedFwd;
static SummaHttpForwardedList*  alloc_fwd(void) {
    return calloc(1u, sizeof(SummaHttpForwardedList));
}
static void destroy_fwd(ScopedFwd f) {
    summa_http_forwarded_free(f);
    free(f);
}
#define SCOPED_FWD(var) SUMMA_TEST_SCOPED_VALUE(ScopedFwd, var, alloc_fwd(), destroy_fwd)

typedef SummaHttpStringList* ScopedStrList;
static SummaHttpStringList*  alloc_str_list(void) {
    return calloc(1u, sizeof(SummaHttpStringList));
}
static void destroy_str_list(ScopedStrList l) {
    summa_http_string_list_free(l);
    free(l);
}
#define SCOPED_STR_LIST(var) SUMMA_TEST_SCOPED_VALUE(ScopedStrList, var, alloc_str_list(), destroy_str_list)

typedef SummaHttpClientOrigin* ScopedOrigin;
static SummaHttpClientOrigin*  alloc_origin(void) {
    return calloc(1u, sizeof(SummaHttpClientOrigin));
}
static void destroy_origin(ScopedOrigin o) {
    summa_http_client_origin_free(o);
    free(o);
}
#define SCOPED_ORIGIN(var) SUMMA_TEST_SCOPED_VALUE(ScopedOrigin, var, alloc_origin(), destroy_origin)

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

typedef SummaSchemeValue* ScopedScmVal;
static SummaSchemeValue*  alloc_scm_val(void) {
    SummaSchemeValue* v = calloc(1u, sizeof(*v));
    if (v)
        *v = summa_make_scheme_unspecified();
    return v;
}
static void destroy_scm_val(ScopedScmVal v) {
    if (v) {
        summa_scheme_value_free(v);
        free(v);
    }
}
#define SCOPED_SCM_VAL(var) SUMMA_TEST_SCOPED_VALUE(ScopedScmVal, var, alloc_scm_val(), destroy_scm_val)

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

/* ── 1. Multi-value Header Helpers ────────────────────────────────────────── */

void test_multi_value_headers(void) {
    static const char RAW[] = "GET /multi HTTP/1.1\r\n"
                              "Host: example.com\r\n"
                              "X-Tag: alpha\r\n"
                              "x-tag: beta\r\n"
                              "X-TAG: gamma\r\n"
                              "Accept: text/html\r\n"
                              "Accept: application/json;q=0.9\r\n"
                              "\r\n";

    SCOPED_HTTP_REQ(req) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(RAW, strlen(RAW), 65536u, 65536u, req, nullptr));

        /* Query total count without buffer */
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_headers_find_all(req->headers, req->header_count, "X-Tag", nullptr, 0u));

        /* Partial cap still returns total count */
        const char* partial[2] = {nullptr, nullptr};
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_headers_find_all(req->headers, req->header_count, "x-tag", partial, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("alpha", partial[0]);
        SUMMA_TEST_ASSERT_EQ_STR("beta", partial[1]);

        /* Full capture via request wrapper */
        const char* all[4] = {};
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_request_headers_all(req, "X-TAG", all, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("alpha", all[0]);
        SUMMA_TEST_ASSERT_EQ_STR("beta", all[1]);
        SUMMA_TEST_ASSERT_EQ_STR("gamma", all[2]);

        /* Comma join */
        SCOPED_STR(joined_tags, summa_http_headers_join(req->headers, req->header_count, "x-tag")) {
            SUMMA_TEST_ASSERT_NOT_NULL(joined_tags);
            SUMMA_TEST_ASSERT_EQ_STR("alpha, beta, gamma", joined_tags);
        }
        SCOPED_STR(joined_accept, summa_http_request_header_joined(req, "accept")) {
            SUMMA_TEST_ASSERT_NOT_NULL(joined_accept);
            SUMMA_TEST_ASSERT_EQ_STR("text/html, application/json;q=0.9", joined_accept);
        }
        SCOPED_STR(missing, summa_http_headers_join(req->headers, req->header_count, "x-missing")) {
            SUMMA_TEST_ASSERT_NULL(missing);
        }
    }

    /* Duplicate response headers via summa_http_headers_append */
    SCOPED_HTTP_RESP(resp) {
        SUMMA_TEST_ASSERT(summa_http_headers_append(resp, "Set-Cookie", "a=1; Path=/"));
        SUMMA_TEST_ASSERT(summa_http_headers_append(resp, "Set-Cookie", "b=2; HttpOnly"));
        SUMMA_TEST_ASSERT(summa_http_headers_append(resp, "Vary", "Accept"));
        SUMMA_TEST_ASSERT(summa_http_headers_append(resp, "Vary", "Accept-Encoding"));
        SUMMA_TEST_ASSERT(!summa_http_headers_append(resp, "", "bad"));
        SUMMA_TEST_ASSERT(!summa_http_headers_append(resp, "X-Bad", nullptr));

        const char* sc[4] = {};
        SUMMA_TEST_ASSERT_EQ(2u, summa_http_headers_find_all(resp->headers, resp->header_count, "set-cookie", sc, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("a=1; Path=/", sc[0]);
        SUMMA_TEST_ASSERT_EQ_STR("b=2; HttpOnly", sc[1]);

        char*  wire     = nullptr;
        size_t wire_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_serialize_response(resp, &wire, &wire_len));
        SCOPED_STR(owned, wire) {
            SUMMA_TEST_ASSERT(strstr(owned, "Set-Cookie: a=1; Path=/\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned, "Set-Cookie: b=2; HttpOnly\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned, "Vary: Accept\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned, "Vary: Accept-Encoding\r\n") != nullptr);
        }
    }
}

/* ── 2. Content-Type Parser ───────────────────────────────────────────────── */

void test_content_type_parser(void) {
    SCOPED_CT(ct) {
        SUMMA_TEST_ASSERT(summa_http_content_type_parse("  TEXT/HTML ; Charset=UTF-8 ; version=\"1.0\" ", ct));
        SUMMA_TEST_ASSERT_EQ_STR("text", ct->type);
        SUMMA_TEST_ASSERT_EQ_STR("html", ct->subtype);
        SUMMA_TEST_ASSERT_EQ_STR("text/html", ct->media_type);
        SUMMA_TEST_ASSERT_EQ(2u, ct->param_count);
        SUMMA_TEST_ASSERT_EQ_STR("UTF-8", summa_http_content_type_param(ct, "CHARSET"));
        SUMMA_TEST_ASSERT_EQ_STR("1.0", summa_http_content_type_param(ct, "version"));
        SUMMA_TEST_ASSERT_NULL(summa_http_content_type_param(ct, "boundary"));
    }

    /* Quoted boundary with escaped quotes, backslashes, and semicolons */
    SCOPED_CT(ct) {
        SUMMA_TEST_ASSERT(summa_http_content_type_parse(
            "multipart/form-data; boundary=\"----my;\\\"quoted\\\"\\\\bound\"; charset=utf-8;", ct));
        SUMMA_TEST_ASSERT_EQ_STR("multipart/form-data", ct->media_type);
        SUMMA_TEST_ASSERT_EQ_STR("----my;\"quoted\"\\bound", summa_http_content_type_param(ct, "boundary"));
        SUMMA_TEST_ASSERT_EQ_STR("utf-8", summa_http_content_type_param(ct, "charset"));
    }

    /* Malformed inputs rejected cleanly */
    SCOPED_CT(ct) {
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse(nullptr, ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("application", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("application/", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("/json", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("text/plain; missingeq", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("text/plain; a=\"unterminated", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("text/plain; a=\"trailing\\", ct));
        SUMMA_TEST_ASSERT(!summa_http_content_type_parse("text/plain garbage", ct));
    }
}

/* ── 3. Content Negotiation (Accept, Encoding, Language, Accept-Query) ────── */

void test_content_negotiation(void) {
    /* 3a. Accept parsing & q-weights */
    SCOPED_ACCEPT(al) {
        SUMMA_TEST_ASSERT(summa_http_accept_parse(
            "text/html;level=1;q=0.7;ext=1, application/json;q=0.95, text/*;q=0.5, */*;q=0.1", al));
        SUMMA_TEST_ASSERT_EQ(4u, al->count);
        SUMMA_TEST_ASSERT_EQ_STR("text/html", al->items[0].media_type);
        SUMMA_TEST_ASSERT(fabs(al->items[0].q - 0.7) < 1e-6);
        SUMMA_TEST_ASSERT_EQ(1u, al->items[0].param_count);
        SUMMA_TEST_ASSERT_EQ_STR("level", al->items[0].params[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("1", al->items[0].params[0].value);
        SUMMA_TEST_ASSERT_EQ_STR("application/json", al->items[1].media_type);
        SUMMA_TEST_ASSERT(fabs(al->items[1].q - 0.95) < 1e-6);
        SUMMA_TEST_ASSERT_EQ_STR("text/*", al->items[2].media_type);
        SUMMA_TEST_ASSERT_EQ_STR("*/*", al->items[3].media_type);
    }

    /* Invalid Accept ranges rejected */
    SCOPED_ACCEPT(al) {
        SUMMA_TEST_ASSERT(!summa_http_accept_parse("*/json", al));
        SUMMA_TEST_ASSERT(!summa_http_accept_parse("text/html;q=1.5", al));
        SUMMA_TEST_ASSERT(!summa_http_accept_parse("text/html;q=1.001", al));
        SUMMA_TEST_ASSERT(!summa_http_accept_parse("text/html;q=0.1234", al));
        SUMMA_TEST_ASSERT(!summa_http_accept_parse("text/html;q=abc", al));
        SUMMA_TEST_ASSERT(!summa_http_accept_parse("not-a-media-range", al));
    }

    /* 3b. Negotiation: q-weights, specificity, ties, q=0 exclusion */
    const char* supported_basic[] = {"text/html", "application/json", "text/plain"};
    SUMMA_TEST_ASSERT_EQ_STR(
        "application/json",
        summa_http_negotiate_content_type("text/html;q=0.8, application/json;q=0.95, */*;q=0.1", supported_basic, 3u));

    /* Specificity breaks q tie: text/plain matches text/plain (300) vs text/html matches wildcard subtype (200) */
    const char* tie_spec[] = {"text/html", "text/plain"};
    SUMMA_TEST_ASSERT_EQ_STR("text/plain",
                             summa_http_negotiate_content_type("text/*;q=0.9, text/plain;q=0.9", tie_spec, 2u));

    /* Equal q and equal specificity: server preference (supported order) breaks tie */
    const char* tie_order_a[] = {"application/json", "text/html"};
    const char* tie_order_b[] = {"text/html", "application/json"};
    SUMMA_TEST_ASSERT_EQ_STR(
        "application/json",
        summa_http_negotiate_content_type("text/html;q=0.8, application/json;q=0.8", tie_order_a, 2u));
    SUMMA_TEST_ASSERT_EQ_STR(
        "text/html", summa_http_negotiate_content_type("application/json;q=0.8, text/html;q=0.8", tie_order_b, 2u));

    /* Explicit q=0 overrides wildcard */
    SUMMA_TEST_ASSERT(!summa_http_accepts_media_type("text/html;q=0, */*;q=0.8", "text/html"));
    SUMMA_TEST_ASSERT(summa_http_accepts_media_type("text/html;q=0, */*;q=0.8", "application/json"));
    SUMMA_TEST_ASSERT_EQ_STR("application/json",
                             summa_http_negotiate_content_type("text/html;q=0, */*;q=0.8", tie_order_b, 2u));

    /* Missing or empty Accept implies no preference (* / *) */
    SUMMA_TEST_ASSERT(summa_http_accepts_media_type(nullptr, "application/json"));
    SUMMA_TEST_ASSERT(summa_http_accepts_media_type("   ", "application/json"));
    SUMMA_TEST_ASSERT_EQ_STR("text/html", summa_http_negotiate_content_type(nullptr, supported_basic, 3u));

    /* No acceptable type -> nullptr */
    SUMMA_TEST_ASSERT_NULL(summa_http_negotiate_content_type("application/xml", supported_basic, 3u));

    /* 3c. Accept-Encoding */
    const char* encs[] = {"br", "gzip", "identity"};
    SUMMA_TEST_ASSERT_EQ_STR("gzip", summa_http_negotiate_encoding("gzip, br;q=0.8", encs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("br", summa_http_negotiate_encoding("gzip;q=0, *;q=0.5", encs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("identity", summa_http_negotiate_encoding("deflate", encs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("identity", summa_http_negotiate_encoding(nullptr, encs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("identity", summa_http_negotiate_encoding("", encs, 3u));
    SUMMA_TEST_ASSERT_NULL(summa_http_negotiate_encoding("*;q=0", encs, 3u));
    SUMMA_TEST_ASSERT_NULL(summa_http_negotiate_encoding("identity;q=0", encs, 3u));

    SCOPED_TOKENS(toks) {
        SUMMA_TEST_ASSERT(summa_http_accept_tokens_parse("br;q=1.0, gzip;q=0.8, deflate;q=0", toks));
        SUMMA_TEST_ASSERT_EQ(3u, toks->count);
        SUMMA_TEST_ASSERT_EQ_STR("br", toks->items[0].token);
        SUMMA_TEST_ASSERT(fabs(toks->items[1].q - 0.8) < 1e-6);
        SUMMA_TEST_ASSERT(fabs(toks->items[2].q - 0.0) < 1e-6);
    }

    /* 3d. Accept-Language */
    const char* langs[] = {"en-US", "fr-CA", "de"};
    SUMMA_TEST_ASSERT_EQ_STR("fr-CA", summa_http_negotiate_language("fr;q=0.9, en;q=0.8, *;q=0.5", langs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("en-US", summa_http_negotiate_language("en-US, en;q=0.9", langs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("de", summa_http_negotiate_language("de-DE;q=0.9, es;q=0.8", langs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("fr-CA", summa_http_negotiate_language("en-US;q=0, *;q=0.5", langs, 3u));
    SUMMA_TEST_ASSERT_EQ_STR("en-US", summa_http_negotiate_language(nullptr, langs, 3u));

    /* 3e. RFC 10008 Accept-Query */
    const char* q_supported[] = {"application/sql", "application/json", "text/plain"};
    SUMMA_TEST_ASSERT(summa_http_accept_query_allows("application/sql, text/plain", "application/sql"));
    SUMMA_TEST_ASSERT(summa_http_accept_query_allows("text/*", "text/plain"));
    SUMMA_TEST_ASSERT(!summa_http_accept_query_allows("application/sql, text/plain", "application/xml"));
    SUMMA_TEST_ASSERT(!summa_http_accept_query_allows(nullptr, "text/plain"));
    SUMMA_TEST_ASSERT(!summa_http_accept_query_allows("", "text/plain"));
    SUMMA_TEST_ASSERT_EQ_STR("application/json",
                             summa_http_negotiate_accept_query("text/plain;q=0.5, application/json", q_supported, 3u));
    SCOPED_ACCEPT(aq) {
        SUMMA_TEST_ASSERT(summa_http_accept_query_parse("application/sql, application/json", aq));
        SUMMA_TEST_ASSERT_EQ(2u, aq->count);
    }
}

/* ── 4. Cookie & Set-Cookie ───────────────────────────────────────────────── */

void test_cookies_and_set_cookie(void) {
    SCOPED_COOKIES(cl) {
        SUMMA_TEST_ASSERT(summa_http_cookies_parse("a=1; b=\"two\"; c=\"x\\\"y\\\\z\"; Theme=dark", cl));
        SUMMA_TEST_ASSERT_EQ(4u, cl->count);
        SUMMA_TEST_ASSERT_EQ_STR("1", summa_http_cookies_get(cl, "a"));
        SUMMA_TEST_ASSERT_EQ_STR("two", summa_http_cookies_get(cl, "b"));
        SUMMA_TEST_ASSERT_EQ_STR("x\"y\\z", summa_http_cookies_get(cl, "c"));
        SUMMA_TEST_ASSERT_EQ_STR("dark", summa_http_cookies_get(cl, "Theme"));
        /* Cookie names are case-sensitive per RFC 6265 */
        SUMMA_TEST_ASSERT_NULL(summa_http_cookies_get(cl, "theme"));
    }

    /* Multi-header Cookie request parsing */
    static const char RAW[] = "GET / HTTP/1.1\r\n"
                              "Cookie: sid=abc123\r\n"
                              "Cookie: prefs=\"compact\"\r\n\r\n";
    SCOPED_HTTP_REQ(req)
    SCOPED_COOKIES(cl) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(RAW, strlen(RAW), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(summa_http_cookies_parse_request(req, cl));
        SUMMA_TEST_ASSERT_EQ(2u, cl->count);
        SUMMA_TEST_ASSERT_EQ_STR("abc123", summa_http_cookies_get(cl, "sid"));
        SUMMA_TEST_ASSERT_EQ_STR("compact", summa_http_cookies_get(cl, "prefs"));
    }

    /* Set-Cookie formatting with all options */
    SummaHttpSetCookieOpts opts = {
        .path        = "/api",
        .domain      = "example.com",
        .max_age     = 3600,
        .has_max_age = true,
        .expires     = "Wed, 21 Oct 2026 07:28:00 GMT",
        .http_only   = true,
        .secure      = true,
        .same_site   = SUMMA_HTTP_SAMESITE_STRICT,
    };
    SCOPED_STR(formatted, summa_http_set_cookie_format("session", "tok_42", &opts)) {
        SUMMA_TEST_ASSERT_EQ_STR(
            "session=tok_42; Expires=Wed, 21 Oct 2026 07:28:00 GMT; Max-Age=3600; Domain=example.com; Path=/api; "
            "Secure; HttpOnly; SameSite=Strict",
            formatted);
    }

    SCOPED_STR(minimal, summa_http_set_cookie_format("k", "v", nullptr)) {
        SUMMA_TEST_ASSERT_EQ_STR("k=v", minimal);
    }

    /* Injection / invalid cookie values rejected */
    SCOPED_STR(bad1, summa_http_set_cookie_format("bad name", "v", nullptr)) {
        SUMMA_TEST_ASSERT_NULL(bad1);
    }
    SCOPED_STR(bad2, summa_http_set_cookie_format("k", "v; evil=1", nullptr)) {
        SUMMA_TEST_ASSERT_NULL(bad2);
    }
    SummaHttpSetCookieOpts bad_opts = {.path = "/a\r\nX-Inject: 1"};
    SCOPED_STR(bad3, summa_http_set_cookie_format("k", "v", &bad_opts)) {
        SUMMA_TEST_ASSERT_NULL(bad3);
    }

    /* Multiple Set-Cookie headers appended to response */
    SCOPED_HTTP_RESP(resp) {
        SummaHttpSetCookieOpts lax  = {.path = "/", .same_site = SUMMA_HTTP_SAMESITE_LAX, .http_only = true};
        SummaHttpSetCookieOpts none = {.path = "/", .same_site = SUMMA_HTTP_SAMESITE_NONE, .secure = true};
        SUMMA_TEST_ASSERT(summa_http_response_set_cookie(resp, "c1", "v1", &lax));
        SUMMA_TEST_ASSERT(summa_http_response_set_cookie(resp, "c2", "v2", &none));
        const char* vals[4] = {};
        SUMMA_TEST_ASSERT_EQ(2u,
                             summa_http_headers_find_all(resp->headers, resp->header_count, "Set-Cookie", vals, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("c1=v1; Path=/; HttpOnly; SameSite=Lax", vals[0]);
        SUMMA_TEST_ASSERT_EQ_STR("c2=v2; Path=/; Secure; SameSite=None", vals[1]);
    }
}

/* ── 5. Authorization & Base64 ────────────────────────────────────────────── */

void test_authorization_and_base64(void) {
    /* Base64 decoder vectors */
    uint8_t* raw_b = nullptr;
    size_t   len   = 0u;
    SUMMA_TEST_ASSERT(summa_http_base64_decode("YWxpY2U6c2VjcmV0", 16u, &raw_b, &len));
    SCOPED_BYTES(b1, raw_b) {
        SUMMA_TEST_ASSERT_EQ(12u, len);
        SUMMA_TEST_ASSERT_EQ_STR("alice:secret", (const char*)b1);
    }

    SUMMA_TEST_ASSERT(summa_http_base64_decode("YTo=", 4u, &raw_b, &len));
    SCOPED_BYTES(b2, raw_b) {
        SUMMA_TEST_ASSERT_EQ(2u, len);
        SUMMA_TEST_ASSERT_EQ_STR("a:", (const char*)b2);
    }

    SUMMA_TEST_ASSERT(summa_http_base64_decode("Og==", 4u, &raw_b, &len));
    SCOPED_BYTES(b3, raw_b) {
        SUMMA_TEST_ASSERT_EQ(1u, len);
        SUMMA_TEST_ASSERT_EQ_STR(":", (const char*)b3);
    }

    SUMMA_TEST_ASSERT(summa_http_base64_decode("", 0u, &raw_b, &len));
    SCOPED_BYTES(b4, raw_b) {
        SUMMA_TEST_ASSERT_EQ(0u, len);
    }

    /* Invalid Base64 rejected */
    SUMMA_TEST_ASSERT(!summa_http_base64_decode("abc", 3u, &raw_b, &len));
    SUMMA_TEST_ASSERT(!summa_http_base64_decode("====", 4u, &raw_b, &len));
    SUMMA_TEST_ASSERT(!summa_http_base64_decode("AB=C", 4u, &raw_b, &len));
    SUMMA_TEST_ASSERT(!summa_http_base64_decode("AB==ABCD", 8u, &raw_b, &len));
    SUMMA_TEST_ASSERT(!summa_http_base64_decode("ab$d", 4u, &raw_b, &len));

    /* Bearer token */
    SCOPED_AUTH(a) {
        SUMMA_TEST_ASSERT(summa_http_authorization_parse("Bearer eyJhbGciOiJIUzI1NiJ9.payload.sig", a));
        SUMMA_TEST_ASSERT_EQ_STR("Bearer", a->scheme);
        SUMMA_TEST_ASSERT(a->is_bearer);
        SUMMA_TEST_ASSERT(!a->is_basic);
        SUMMA_TEST_ASSERT_EQ_STR("eyJhbGciOiJIUzI1NiJ9.payload.sig", a->token);
        SUMMA_TEST_ASSERT_NULL(a->basic_user);
        SUMMA_TEST_ASSERT_NULL(a->basic_pass);
    }

    /* Basic auth (case-insensitive scheme, colon in password) */
    SCOPED_AUTH(a) {
        /* "alice:p:a:s:s" -> YWxpY2U6cDphOnM6cw== */
        SUMMA_TEST_ASSERT(summa_http_authorization_parse("basic YWxpY2U6cDphOnM6cw==", a));
        SUMMA_TEST_ASSERT(a->is_basic);
        SUMMA_TEST_ASSERT(!a->is_bearer);
        SUMMA_TEST_ASSERT_EQ_STR("alice", a->basic_user);
        SUMMA_TEST_ASSERT_EQ_STR("p:a:s:s", a->basic_pass);
    }

    /* Basic empty password & custom Digest scheme */
    SCOPED_AUTH(a) {
        SUMMA_TEST_ASSERT(summa_http_authorization_parse("Basic YTo=", a));
        SUMMA_TEST_ASSERT_EQ_STR("a", a->basic_user);
        SUMMA_TEST_ASSERT_EQ_STR("", a->basic_pass);
    }
    SCOPED_AUTH(a) {
        SUMMA_TEST_ASSERT(summa_http_authorization_parse("Digest username=\"bob\", realm=\"api\"", a));
        SUMMA_TEST_ASSERT_EQ_STR("Digest", a->scheme);
        SUMMA_TEST_ASSERT(!a->is_basic && !a->is_bearer);
        SUMMA_TEST_ASSERT_EQ_STR("username=\"bob\", realm=\"api\"", a->token);
    }

    /* Malformed Authorization rejected */
    SCOPED_AUTH(a) {
        SUMMA_TEST_ASSERT(!summa_http_authorization_parse("Bearer", a));
        SUMMA_TEST_ASSERT(!summa_http_authorization_parse("Bearer   ", a));
        SUMMA_TEST_ASSERT(!summa_http_authorization_parse("Basic not_valid_b64!", a));
        SUMMA_TEST_ASSERT(!summa_http_authorization_parse("Basic bm9jb2xvbg==", a)); /* "nocolon" */
        SUMMA_TEST_ASSERT(!summa_http_authorization_parse("Basic YQBiOmM=", a));     /* embedded NUL */
    }
}

/* ── 6. Range & Content-Range ─────────────────────────────────────────────── */

void test_range_and_content_range(void) {
    uint64_t s = 0u, e = 0u;

    /* Explicit, clamped, open, suffix */
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_OK, summa_http_range_parse_and_resolve("bytes=0-99", 1000u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(0ULL, s);
    SUMMA_TEST_ASSERT_EQ(99ULL, e);

    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_OK, summa_http_range_parse_and_resolve("bytes=50-500", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(50ULL, s);
    SUMMA_TEST_ASSERT_EQ(99ULL, e);

    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_OK, summa_http_range_parse_and_resolve("bytes=80-", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(80ULL, s);
    SUMMA_TEST_ASSERT_EQ(99ULL, e);

    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_OK, summa_http_range_parse_and_resolve("bytes=-25", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(75ULL, s);
    SUMMA_TEST_ASSERT_EQ(99ULL, e);

    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_OK, summa_http_range_parse_and_resolve("BYTES=-500", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(0ULL, s);
    SUMMA_TEST_ASSERT_EQ(99ULL, e);

    /* Multi-range parsing */
    SCOPED_RANGES(rl) {
        SUMMA_TEST_ASSERT(summa_http_range_parse("bytes=0-9, 20-29, 50-, -5", rl));
        SUMMA_TEST_ASSERT_EQ(4u, rl->count);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_EXPLICIT, rl->items[0].kind);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_EXPLICIT, rl->items[1].kind);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_OPEN, rl->items[2].kind);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_SUFFIX, rl->items[3].kind);
        SUMMA_TEST_ASSERT_EQ(5ULL, rl->items[3].suffix_len);
    }

    /* Unsatisfiable cases */
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_UNSATISFIABLE, summa_http_range_parse_and_resolve("bytes=0-0", 0u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_UNSATISFIABLE,
                         summa_http_range_parse_and_resolve("bytes=100-150", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_UNSATISFIABLE,
                         summa_http_range_parse_and_resolve("bytes=100-", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_UNSATISFIABLE, summa_http_range_parse_and_resolve("bytes=-0", 100u, &s, &e));

    /* Malformed cases */
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED, summa_http_range_parse_and_resolve("items=0-5", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED, summa_http_range_parse_and_resolve("bytes=", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED, summa_http_range_parse_and_resolve("bytes=-", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED, summa_http_range_parse_and_resolve("bytes=50-10", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED, summa_http_range_parse_and_resolve("bytes=0-1-2", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED, summa_http_range_parse_and_resolve("bytes=0-5,", 100u, &s, &e));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_RANGE_MALFORMED,
                         summa_http_range_parse_and_resolve("bytes=99999999999999999999999999999-", 100u, &s, &e));

    /* Content-Range formatting */
    char buf[64];
    SUMMA_TEST_ASSERT(summa_http_content_range_format(buf, sizeof(buf), 0u, 99u, 1000u, true) > 0u);
    SUMMA_TEST_ASSERT_EQ_STR("bytes 0-99/1000", buf);
    SUMMA_TEST_ASSERT(summa_http_content_range_format(buf, sizeof(buf), 0u, 99u, 0u, false) > 0u);
    SUMMA_TEST_ASSERT_EQ_STR("bytes 0-99/*", buf);
    SUMMA_TEST_ASSERT(summa_http_content_range_format_unsatisfiable(buf, sizeof(buf), 1000u) > 0u);
    SUMMA_TEST_ASSERT_EQ_STR("bytes */1000", buf);
    SUMMA_TEST_ASSERT_EQ(0u, summa_http_content_range_format(buf, sizeof(buf), 10u, 5u, 100u, true));
    SUMMA_TEST_ASSERT_EQ(0u, summa_http_content_range_format(buf, sizeof(buf), 0u, 100u, 100u, true));
}

/* ── 7. Cache-Control ─────────────────────────────────────────────────────── */

void test_cache_control(void) {
    SCOPED_CC(cc) {
        SUMMA_TEST_ASSERT(summa_http_cache_control_parse(
            "public, max-age=3600, s-maxage=600, must-revalidate, immutable, stale-while-revalidate=60, "
            "stale-if-error=300",
            cc));
        SUMMA_TEST_ASSERT(cc->is_public);
        SUMMA_TEST_ASSERT(!cc->is_private);
        SUMMA_TEST_ASSERT(cc->must_revalidate);
        SUMMA_TEST_ASSERT(cc->immutable);
        SUMMA_TEST_ASSERT(cc->has_max_age && cc->max_age == 3600ULL);
        SUMMA_TEST_ASSERT(cc->has_s_maxage && cc->s_maxage == 600ULL);
        SUMMA_TEST_ASSERT(cc->has_stale_while_revalidate && cc->stale_while_revalidate == 60ULL);
        SUMMA_TEST_ASSERT(cc->has_stale_if_error && cc->stale_if_error == 300ULL);
        SUMMA_TEST_ASSERT(summa_http_cache_control_has(cc, "MAX-AGE"));
        SUMMA_TEST_ASSERT_EQ_STR("3600", summa_http_cache_control_get(cc, "max-age"));
    }

    /* Quoted directive values containing commas + request directives */
    SCOPED_CC(cc) {
        SUMMA_TEST_ASSERT(summa_http_cache_control_parse(
            "no-cache=\"Set-Cookie, Authorization\", no-store, private, no-transform, only-if-cached, "
            "proxy-revalidate, max-stale=120, min-fresh=30, x-custom=\"v\"",
            cc));
        SUMMA_TEST_ASSERT(cc->no_cache);
        SUMMA_TEST_ASSERT(cc->no_store);
        SUMMA_TEST_ASSERT(cc->is_private);
        SUMMA_TEST_ASSERT(cc->no_transform);
        SUMMA_TEST_ASSERT(cc->only_if_cached);
        SUMMA_TEST_ASSERT(cc->proxy_revalidate);
        SUMMA_TEST_ASSERT(cc->has_max_stale && cc->max_stale == 120ULL);
        SUMMA_TEST_ASSERT(cc->has_min_fresh && cc->min_fresh == 30ULL);
        SUMMA_TEST_ASSERT_EQ_STR("Set-Cookie, Authorization", summa_http_cache_control_get(cc, "no-cache"));
        SUMMA_TEST_ASSERT_EQ_STR("v", summa_http_cache_control_get(cc, "x-custom"));
    }

    SCOPED_CC(cc) {
        SUMMA_TEST_ASSERT(!summa_http_cache_control_parse("no-cache=\"unterminated", cc));
        SUMMA_TEST_ASSERT(!summa_http_cache_control_parse("max-age=", cc));
    }
}

/* ── 8. ETag / If-Match / If-None-Match ───────────────────────────────────── */

void test_etag_conditionals(void) {
    SCOPED_ETAG(s1)
    SCOPED_ETAG(s2)
    SCOPED_ETAG(w1) {
        SUMMA_TEST_ASSERT(summa_http_etag_parse("\"v1\"", s1));
        SUMMA_TEST_ASSERT(!s1->weak);
        SUMMA_TEST_ASSERT_EQ_STR("v1", s1->tag);

        SUMMA_TEST_ASSERT(summa_http_etag_parse("\"v1\"", s2));
        SUMMA_TEST_ASSERT(summa_http_etag_parse("W/\"v1\"", w1));
        SUMMA_TEST_ASSERT(w1->weak);
        SUMMA_TEST_ASSERT_EQ_STR("v1", w1->tag);

        /* Strong comparison requires both strong; weak ignores weakness */
        SUMMA_TEST_ASSERT(summa_http_etag_strong_eq(s1, s2));
        SUMMA_TEST_ASSERT(!summa_http_etag_strong_eq(s1, w1));
        SUMMA_TEST_ASSERT(!summa_http_etag_strong_eq(w1, w1));
        SUMMA_TEST_ASSERT(summa_http_etag_weak_eq(s1, w1));
        SUMMA_TEST_ASSERT(summa_http_etag_weak_eq(w1, w1));
    }

    /* Case-sensitive W/ and invalid tags rejected */
    SCOPED_ETAG(bad) {
        SUMMA_TEST_ASSERT(!summa_http_etag_parse("w/\"v1\"", bad));
        SUMMA_TEST_ASSERT(!summa_http_etag_parse("v1", bad));
        SUMMA_TEST_ASSERT(!summa_http_etag_parse("\"unclosed", bad));
        SUMMA_TEST_ASSERT(summa_http_etag_parse("\"\"", bad));
        SUMMA_TEST_ASSERT_EQ_STR("", bad->tag);
    }

    /* If-Match (strong) & If-None-Match (weak) & wildcard * & comma inside tag */
    SUMMA_TEST_ASSERT(summa_http_if_match("\"a,b\", \"v1\"", "\"v1\""));
    SUMMA_TEST_ASSERT(summa_http_if_match("\"a,b\", \"v1\"", "\"a,b\""));
    SUMMA_TEST_ASSERT(!summa_http_if_match("W/\"v1\"", "\"v1\""));
    SUMMA_TEST_ASSERT(!summa_http_if_match("\"v1\"", "W/\"v1\""));
    SUMMA_TEST_ASSERT(summa_http_if_match("*", "W/\"anything\""));

    SUMMA_TEST_ASSERT(summa_http_if_none_match("W/\"v1\"", "\"v1\""));
    SUMMA_TEST_ASSERT(summa_http_if_none_match("\"v1\"", "W/\"v1\""));
    SUMMA_TEST_ASSERT(summa_http_if_none_match("\"v0\", W/\"v1\"", "\"v1\""));
    SUMMA_TEST_ASSERT(!summa_http_if_none_match("\"v0\", \"v2\"", "\"v1\""));
    SUMMA_TEST_ASSERT(summa_http_if_none_match("*", "\"v1\""));

    SCOPED_ETAG_LIST(el) {
        SUMMA_TEST_ASSERT(summa_http_etag_list_parse("*", el));
        SUMMA_TEST_ASSERT(el->is_wildcard);
    }
}

/* ── 9. Proxy Forwarding (RFC 7239 & X-Forwarded-*) ───────────────────────── */

void test_proxy_forwarding(void) {
    SCOPED_FWD(fl) {
        SUMMA_TEST_ASSERT(summa_http_forwarded_parse(
            "for=\"[2001:db8:cafe::17]:4711\";proto=https;host=\"api.example.com:8443\";by=203.0.113.43, "
            "for=198.51.100.1;ext=\"a\\\"b\"",
            fl));
        SUMMA_TEST_ASSERT_EQ(2u, fl->count);
        SUMMA_TEST_ASSERT_EQ_STR("[2001:db8:cafe::17]:4711", fl->items[0].for_val);
        SUMMA_TEST_ASSERT_EQ_STR("https", fl->items[0].proto);
        SUMMA_TEST_ASSERT_EQ_STR("api.example.com:8443", fl->items[0].host);
        SUMMA_TEST_ASSERT_EQ_STR("203.0.113.43", fl->items[0].by_val);
        SUMMA_TEST_ASSERT_EQ_STR("198.51.100.1", fl->items[1].for_val);
        SUMMA_TEST_ASSERT_EQ(1u, fl->items[1].extension_count);
        SUMMA_TEST_ASSERT_EQ_STR("ext", fl->items[1].extensions[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("a\"b", fl->items[1].extensions[0].value);
    }

    SCOPED_STR_LIST(xff) {
        SUMMA_TEST_ASSERT(summa_http_x_forwarded_for_parse("203.0.113.195, 70.41.3.18, 150.172.238.178", xff));
        SUMMA_TEST_ASSERT_EQ(3u, xff->count);
        SUMMA_TEST_ASSERT_EQ_STR("203.0.113.195", xff->items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("70.41.3.18", xff->items[1]);
        SUMMA_TEST_ASSERT_EQ_STR("150.172.238.178", xff->items[2]);
    }

    /* Request origin resolution: Forwarded wins over X-Forwarded-* */
    static const char REQ_FWD[] = "GET / HTTP/1.1\r\n"
                                  "Host: internal.local\r\n"
                                  "Forwarded: for=192.0.2.60;proto=https;host=public.example.com\r\n"
                                  "X-Forwarded-For: 10.0.0.1\r\n"
                                  "X-Forwarded-Proto: http\r\n"
                                  "X-Forwarded-Host: wrong.example.com\r\n\r\n";
    SCOPED_HTTP_REQ(req)
    SCOPED_ORIGIN(orig) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(REQ_FWD, strlen(REQ_FWD), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(summa_http_request_forwarded_origin(req, orig));
        SUMMA_TEST_ASSERT_EQ_STR("192.0.2.60", orig->client_ip);
        SUMMA_TEST_ASSERT_EQ_STR("https", orig->proto);
        SUMMA_TEST_ASSERT_EQ_STR("public.example.com", orig->host);
    }

    /* Fallback to X-Forwarded-* */
    static const char REQ_XFF[] = "GET / HTTP/1.1\r\n"
                                  "Host: internal.local\r\n"
                                  "X-Forwarded-For: 198.51.100.2, 10.0.0.5\r\n"
                                  "X-Forwarded-Proto: https\r\n"
                                  "X-Forwarded-Host: edge.example.com\r\n\r\n";
    SCOPED_HTTP_REQ(req)
    SCOPED_ORIGIN(orig) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(REQ_XFF, strlen(REQ_XFF), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(summa_http_request_forwarded_origin(req, orig));
        SUMMA_TEST_ASSERT_EQ_STR("198.51.100.2", orig->client_ip);
        SUMMA_TEST_ASSERT_EQ_STR("https", orig->proto);
        SUMMA_TEST_ASSERT_EQ_STR("edge.example.com", orig->host);
    }
}

/* ── 10. Live C SummaHttpServer Loopback Roundtrip ────────────────────────── */

static void headers_inspect_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;

    char*                tags   = summa_http_request_header_joined(req, "x-tag");
    const char*          ct_raw = summa_http_request_header(req, "content-type");
    SummaHttpContentType ct     = {0};
    bool                 has_ct = ct_raw && summa_http_content_type_parse(ct_raw, &ct);

    char*       acc_raw   = summa_http_request_header_joined(req, "accept");
    const char* offered[] = {"text/html", "application/json", "text/plain"};
    const char* chosen    = summa_http_negotiate_content_type(acc_raw, offered, 3u);

    SummaHttpCookieList cookies = {0};
    summa_http_cookies_parse_request(req, &cookies);
    const char* sid = summa_http_cookies_get(&cookies, "sid");

    const char*            auth_raw = summa_http_request_header(req, "authorization");
    SummaHttpAuthorization auth     = {0};
    bool                   has_auth = auth_raw && summa_http_authorization_parse(auth_raw, &auth);

    const char*          range_raw = summa_http_request_header(req, "range");
    uint64_t             r_start = 0u, r_end = 0u;
    SummaHttpRangeStatus r_st =
        range_raw ? summa_http_range_parse_and_resolve(range_raw, 100u, &r_start, &r_end) : SUMMA_HTTP_RANGE_MALFORMED;

    SummaHttpClientOrigin origin = {0};
    summa_http_request_forwarded_origin(req, &origin);

    resp->status = (r_st == SUMMA_HTTP_RANGE_OK) ? 206 : 200;
    summa_http_response_set_header(resp, "Content-Type", chosen ? chosen : "text/plain");
    if (r_st == SUMMA_HTTP_RANGE_OK) {
        char cr[64];
        summa_http_content_range_format(cr, sizeof(cr), r_start, r_end, 100u, true);
        summa_http_response_set_header(resp, "Content-Range", cr);
    }

    /* Emit duplicate Vary and Set-Cookie headers */
    summa_http_headers_append(resp, "Vary", "Accept");
    summa_http_headers_append(resp, "Vary", "Accept-Encoding");
    SummaHttpSetCookieOpts c1 = {.path = "/", .http_only = true, .same_site = SUMMA_HTTP_SAMESITE_LAX};
    SummaHttpSetCookieOpts c2 = {.path = "/api", .secure = true, .max_age = 60, .has_max_age = true};
    summa_http_response_set_cookie(resp, "s1", "val1", &c1);
    summa_http_response_set_cookie(resp, "s2", "val2", &c2);

    char body[512];
    int  n = snprintf(body,
                      sizeof(body),
                      "tags=%s|mt=%s|b=%s|neg=%s|sid=%s|user=%s|ip=%s",
                      tags ? tags : "",
                      has_ct ? ct.media_type : "",
                      (has_ct && summa_http_content_type_param(&ct, "boundary"))
                          ? summa_http_content_type_param(&ct, "boundary")
                          : "",
                      chosen ? chosen : "",
                      sid ? sid : "",
                      (has_auth && auth.is_basic) ? auth.basic_user : "",
                      origin.client_ip ? origin.client_ip : "");
    summa_http_response_set_body(resp, body, n > 0 ? (size_t)n : 0u);

    free(tags);
    free(acc_raw);
    summa_http_content_type_free(&ct);
    summa_http_cookies_free(&cookies);
    summa_http_authorization_free(&auth);
    summa_http_client_origin_free(&origin);
}

void test_c_server_loopback_roundtrip(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.handler               = headers_inspect_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        SUMMA_TEST_ASSERT(port > 0u);

        static const char REQ[] = "POST /inspect HTTP/1.1\r\n"
                                  "Host: localhost\r\n"
                                  "X-Tag: one\r\n"
                                  "X-Tag: two\r\n"
                                  "Content-Type: multipart/form-data; boundary=\"b\\\"1\"\r\n"
                                  "Accept: text/html;q=0.5, application/json;q=0.9\r\n"
                                  "Cookie: sid=\"sess_99\"\r\n"
                                  "Authorization: Basic YWxpY2U6c2VjcmV0\r\n"
                                  "Range: bytes=10-19\r\n"
                                  "Forwarded: for=203.0.113.9;proto=https\r\n"
                                  "Content-Length: 0\r\n\r\n";

        char   resp_buf[2048];
        size_t got = 0u;
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, REQ, strlen(REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 206 Partial Content\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Type: application/json\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Range: bytes 10-19/100\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Vary: Accept\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Vary: Accept-Encoding\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Set-Cookie: s1=val1; Path=/; HttpOnly; SameSite=Lax\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Set-Cookie: s2=val2; Max-Age=60; Path=/api; Secure\r\n") != nullptr);
        SUMMA_TEST_ASSERT(
            strstr(resp_buf,
                   "tags=one, "
                   "two|mt=multipart/form-data|b=b\"1|neg=application/json|sid=sess_99|user=alice|ip=203.0.113.9") !=
            nullptr);

        summa_http_server_stop(srv);
    }
}

/* ── 11. Scheme Bindings Tests ────────────────────────────────────────────── */

static void assert_scheme_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(val) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, val);
        if (err.had)
            printf("scheme eval err for [%s]: %s\n", expr, err.message ? err.message : "");
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(val->type == SummaSchemeBooleanType && val->value.boolean.value);
    }
}

void test_scheme_header_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
        SUMMA_TEST_ASSERT(summa_http_headers_scheme_register(env));

        /* Setup sample request alists */
        assert_scheme_true(
            env,
            "(begin\n"
            "  (define req-rich\n"
            "    '((method . \"POST\")\n"
            "      (path . \"/api/items\")\n"
            "      (query . \"\")\n"
            "      (target . \"/api/items\")\n"
            "      (version . \"HTTP/1.1\")\n"
            "      (remote . \"127.0.0.1:5000\")\n"
            "      (headers . ((\"x-tag\" . \"first\")\n"
            "                  (\"X-Tag\" . \"second\")\n"
            "                  (\"content-type\" . \"multipart/form-data; boundary=\\\"abc\\\\\\\"def\\\"; "
            "charset=UTF-8\")\n"
            "                  (\"accept\" . \"text/html;q=0.5, application/json;q=0.95\")\n"
            "                  (\"accept-encoding\" . \"gzip;q=0.8, br;q=1.0\")\n"
            "                  (\"accept-language\" . \"fr;q=0.9, en;q=0.7\")\n"
            "                  (\"accept-query\" . \"application/sql, text/plain;q=0.5\")\n"
            "                  (\"cookie\" . \"sid=xyz; theme=\\\"dark\\\"\")\n"
            "                  (\"cookie\" . \"lang=en\")\n"
            "                  (\"authorization\" . \"Bearer tok-secret-123\")\n"
            "                  (\"range\" . \"bytes=10-29\")\n"
            "                  (\"cache-control\" . \"public, max-age=120, no-transform\")\n"
            "                  (\"if-none-match\" . \"W/\\\"etag-1\\\"\")\n"
            "                  (\"if-match\" . \"\\\"etag-1\\\"\")\n"
            "                  (\"forwarded\" . \"for=198.51.100.7;proto=https;host=api.summa.dev\")))\n"
            "      (body . \"\")))\n"
            "  (define req-basic\n"
            "    '((headers . ((\"authorization\" . \"Basic YWxpY2U6c2VjcmV0\")\n"
            "                  (\"range\" . \"bytes=500-\")))))\n"
            "  (define req-empty '((headers . ())))\n"
            "  #t)");

        /* http-request-headers-all */
        assert_scheme_true(env,
                           "(and (equal? (http-request-headers-all req-rich \"x-tag\") '(\"first\" \"second\"))"
                           "     (null? (http-request-headers-all req-rich \"x-none\")))");

        /* http-request-content-type-parsed */
        assert_scheme_true(env,
                           "(let ((ct (http-request-content-type-parsed req-rich)))\n"
                           "  (and (pair? ct)\n"
                           "       (string=? (cdr (assq 'type ct)) \"multipart\")\n"
                           "       (string=? (cdr (assq 'subtype ct)) \"form-data\")\n"
                           "       (string=? (cdr (assq 'media-type ct)) \"multipart/form-data\")\n"
                           "       (string=? (cdr (assoc \"boundary\" (cdr (assq 'params ct)))) \"abc\\\"def\")\n"
                           "       (string=? (cdr (assoc \"charset\" (cdr (assq 'params ct)))) \"UTF-8\")\n"
                           "       (not (http-request-content-type-parsed req-empty))))");

        /* http-request-accepts? & http-request-negotiate */
        assert_scheme_true(
            env,
            "(and (http-request-accepts? req-rich \"application/json\")"
            "     (not (http-request-accepts? req-rich \"application/xml\"))"
            "     (http-request-accepts? req-empty \"application/xml\")"
            "     (string=? (http-request-negotiate req-rich '(\"text/html\" \"application/json\"))"
            "               \"application/json\")"
            "     (not (http-request-negotiate req-rich '(\"application/xml\")))"
            "     (string=? (http-request-negotiate req-rich '(\"gzip\" \"br\") 'encoding) \"br\")"
            "     (string=? (http-request-negotiate req-rich '(\"en-US\" \"fr-CA\") 'language) \"fr-CA\")"
            "     (string=? (http-request-negotiate req-rich '(\"text/plain\" \"application/sql\") 'accept-query)"
            "               \"application/sql\"))");

        /* http-request-cookies & http-request-cookie */
        assert_scheme_true(env,
                           "(let ((cs (http-request-cookies req-rich)))\n"
                           "  (and (= (length cs) 3)\n"
                           "       (string=? (http-request-cookie req-rich \"sid\") \"xyz\")\n"
                           "       (string=? (http-request-cookie req-rich \"theme\") \"dark\")\n"
                           "       (string=? (http-request-cookie req-rich \"lang\") \"en\")\n"
                           "       (not (http-request-cookie req-rich \"SID\"))\n"
                           "       (null? (http-request-cookies req-empty))))");

        /* http-request-bearer-token & http-request-authorization */
        assert_scheme_true(env,
                           "(let ((ab (http-request-authorization req-rich))\n"
                           "      (ba (http-request-authorization req-basic)))\n"
                           "  (and (string=? (http-request-bearer-token req-rich) \"tok-secret-123\")\n"
                           "       (not (http-request-bearer-token req-basic))\n"
                           "       (string=? (cdr (assq 'scheme ab)) \"Bearer\")\n"
                           "       (string=? (cdr (assq 'token ab)) \"tok-secret-123\")\n"
                           "       (string=? (cdr (assq 'scheme ba)) \"Basic\")\n"
                           "       (string=? (cdr (assq 'user ba)) \"alice\")\n"
                           "       (string=? (cdr (assq 'password ba)) \"secret\")\n"
                           "       (not (http-request-authorization req-empty))))");

        /* http-request-range (1-arg and 2-arg ok/unsatisfiable/missing) */
        assert_scheme_true(env,
                           "(let ((r1 (http-request-range req-rich))\n"
                           "      (r2 (http-request-range req-rich 100))\n"
                           "      (ru (http-request-range req-basic 100)))\n"
                           "  (and (= (length r1) 1)\n"
                           "       (eq? (cdr (assq 'kind (car r1))) 'explicit)\n"
                           "       (eq? (cdr (assq 'status r2)) 'ok)\n"
                           "       (= (cdr (assq 'start r2)) 10)\n"
                           "       (= (cdr (assq 'end r2)) 29)\n"
                           "       (= (cdr (assq 'length r2)) 20)\n"
                           "       (string=? (cdr (assq 'content-range r2)) \"bytes 10-29/100\")\n"
                           "       (eq? (cdr (assq 'status ru)) 'unsatisfiable)\n"
                           "       (string=? (cdr (assq 'content-range ru)) \"bytes */100\")\n"
                           "       (not (http-request-range req-empty 100))))");

        /* http-response-add-header & http-response-set-cookie */
        assert_scheme_true(
            env,
            "(let* ((r0 (http-response 200 '() \"ok\"))\n"
            "       (r1 (http-response-add-header r0 \"Vary\" \"Accept\"))\n"
            "       (r2 (http-response-add-header r1 \"Vary\" \"Accept-Encoding\"))\n"
            "       (r3 (http-response-set-cookie r2 \"sid\" \"abc\" '((path . \"/\") (http-only . #t) (same-site . "
            "lax))))\n"
            "       (r4 (http-response-set-cookie r3 \"prefs\" \"1\" '((max-age . 60) (secure . #t))))\n"
            "       (r5 (http-response-set-cookie r4 \"plain\" \"yes\"))\n"
            "       (hs (cdr (assq 'headers r5))))\n"
            "  (and (= (length hs) 5)\n"
            "       (equal? (list-ref hs 0) '(\"Vary\" . \"Accept\"))\n"
            "       (equal? (list-ref hs 1) '(\"Vary\" . \"Accept-Encoding\"))\n"
            "       (equal? (list-ref hs 2) '(\"Set-Cookie\" . \"sid=abc; Path=/; HttpOnly; SameSite=Lax\"))\n"
            "       (equal? (list-ref hs 3) '(\"Set-Cookie\" . \"prefs=1; Max-Age=60; Secure\"))\n"
            "       (equal? (list-ref hs 4) '(\"Set-Cookie\" . \"plain=yes\"))))");

        /* Bonus bindings: cache-control, if-none-match?, if-match?, forwarded */
        assert_scheme_true(env,
                           "(let ((cc (http-request-cache-control req-rich))\n"
                           "      (fw (http-request-forwarded req-rich)))\n"
                           "  (and (equal? (cdr (assoc \"max-age\" cc)) \"120\")\n"
                           "       (eq? (cdr (assoc \"public\" cc)) #t)\n"
                           "       (http-request-if-none-match? req-rich \"\\\"etag-1\\\"\")\n"
                           "       (http-request-if-match? req-rich \"\\\"etag-1\\\"\")\n"
                           "       (not (http-request-if-match? req-rich \"W/\\\"etag-1\\\"\"))\n"
                           "       (string=? (cdr (assq 'client-ip fw)) \"198.51.100.7\")\n"
                           "       (string=? (cdr (assq 'proto fw)) \"https\")\n"
                           "       (string=? (cdr (assq 'host fw)) \"api.summa.dev\")))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_headers", argc, argv);
    SUMMA_TEST_RUN(test_multi_value_headers);
    SUMMA_TEST_RUN(test_content_type_parser);
    SUMMA_TEST_RUN(test_content_negotiation);
    SUMMA_TEST_RUN(test_cookies_and_set_cookie);
    SUMMA_TEST_RUN(test_authorization_and_base64);
    SUMMA_TEST_RUN(test_range_and_content_range);
    SUMMA_TEST_RUN(test_cache_control);
    SUMMA_TEST_RUN(test_etag_conditionals);
    SUMMA_TEST_RUN(test_proxy_forwarding);
    SUMMA_TEST_RUN(test_c_server_loopback_roundtrip);
    SUMMA_TEST_RUN(test_scheme_header_bindings);
    return summa_test_end();
}
