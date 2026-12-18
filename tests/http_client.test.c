#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION

#include <summa/http/http_client.h>
#include <summa/http/http_client.h> /* verify include guard */
#include <summa/http/http_router.h>
#include <summa/http/http_stream.h>

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ── Timing Helpers ───────────────────────────────────────────────────────── */

static uint64_t test_now_ms(void) {
    struct timespec ts = {0};
#ifdef CLOCK_MONOTONIC
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void test_sleep_ms(int ms) {
    if (ms <= 0)
        return;
    struct timespec ts = {
        .tv_sec  = ms / 1000,
        .tv_nsec = (long)(ms % 1000) * 1000000L,
    };
    (void)nanosleep(&ts, nullptr);
}

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef char* ScopedStr;
static void   free_scoped_str(ScopedStr s) {
    free(s);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedStr, var, (init), free_scoped_str)

typedef SummaHttpUrl* ScopedUrl;
static ScopedUrl      alloc_scoped_url(void) {
    return calloc(1u, sizeof(SummaHttpUrl));
}
static void free_scoped_url(ScopedUrl u) {
    if (u) {
        summa_http_url_free(u);
        free(u);
    }
}
#define SCOPED_URL(var) SUMMA_TEST_SCOPED_VALUE(ScopedUrl, var, alloc_scoped_url(), free_scoped_url)

typedef SummaHttpServer* ScopedHttpSrv;
static void              destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}
#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

typedef SummaHttpRouter* ScopedRouter;
static void              destroy_scoped_router(ScopedRouter r) {
    summa_http_router_destroy(r);
}
#define SCOPED_ROUTER(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedRouter, var, summa_http_router_create(), destroy_scoped_router)

typedef SummaHttpClient* ScopedClient;
static void              destroy_scoped_client(ScopedClient c) {
    summa_http_client_destroy(c);
}
#define SCOPED_CLIENT(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedClient, var, summa_http_client_create(cfg), destroy_scoped_client)

typedef SummaHttpCookieJar* ScopedCookieJar;
static void                 destroy_scoped_cookie_jar(ScopedCookieJar j) {
    summa_http_cookie_jar_destroy(j);
}
#define SCOPED_COOKIE_JAR(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedCookieJar, var, summa_http_cookie_jar_create(), destroy_scoped_cookie_jar)

typedef SummaHttpClientResponse* ScopedCliResp;
static ScopedCliResp             alloc_scoped_cli_resp(void) {
    SummaHttpClientResponse* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_client_response_init(r);
    return r;
}
static void free_scoped_cli_resp(ScopedCliResp r) {
    if (r) {
        summa_http_client_response_free(r);
        free(r);
    }
}
#define SCOPED_CLI_RESP(var) SUMMA_TEST_SCOPED_VALUE(ScopedCliResp, var, alloc_scoped_cli_resp(), free_scoped_cli_resp)

static void destroy_scoped_deflate_res(SummaDeflateResult r) {
    summa_deflate_result_free(&r);
}
#define SCOPED_DEFLATE_RES(var, expr) \
    SUMMA_TEST_SCOPED_VALUE(SummaDeflateResult, var, (expr), destroy_scoped_deflate_res)

typedef SummaHttpClientRequestHandle* ScopedReqHandle;
static void                           destroy_scoped_req_handle(ScopedReqHandle h) {
    summa_http_client_handle_destroy(h);
}
#define SCOPED_REQ_HANDLE(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedReqHandle, var, (init), destroy_scoped_req_handle)

typedef struct ScopedHandleList {
    SummaHttpClientRequestHandle** items;
    size_t                         count;
} ScopedHandleList;

static ScopedHandleList alloc_scoped_handle_list(size_t n) {
    ScopedHandleList l = {.items = calloc(n, sizeof(*l.items)), .count = n};
    return l;
}
static void free_scoped_handle_list(ScopedHandleList l) {
    if (l.items) {
        for (size_t i = 0u; i < l.count; ++i)
            summa_http_client_handle_destroy(l.items[i]);
        free(l.items);
    }
}
#define SCOPED_HANDLE_LIST(var, n) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHandleList, var, alloc_scoped_handle_list(n), free_scoped_handle_list)

typedef SummaJsonValue* ScopedJsonVal;
static ScopedJsonVal    alloc_scoped_json_obj(void) {
    SummaJsonValue* v = malloc(sizeof(*v));
    if (v)
        *v = summa_json_object();
    return v;
}
static void free_scoped_json_val(ScopedJsonVal v) {
    if (v) {
        summa_json_free(v);
        free(v);
    }
}
#define SCOPED_JSON_OBJ(var) SUMMA_TEST_SCOPED_VALUE(ScopedJsonVal, var, alloc_scoped_json_obj(), free_scoped_json_val)

typedef SummaJsonResult* ScopedJsonRes;
static ScopedJsonRes     alloc_scoped_json_res(void) {
    SummaJsonResult* r = calloc(1u, sizeof(*r));
    if (r)
        r->value = summa_json_null();
    return r;
}
static void free_scoped_json_res(ScopedJsonRes r) {
    if (r) {
        summa_json_free(&r->value);
        free(r);
    }
}
#define SCOPED_JSON_RES(var) SUMMA_TEST_SCOPED_VALUE(ScopedJsonRes, var, alloc_scoped_json_res(), free_scoped_json_res)

typedef SummaHttpSseHub* ScopedSseHub;
static void              destroy_scoped_sse_hub(ScopedSseHub h) {
    summa_http_sse_hub_destroy(h);
}
#define SCOPED_SSE_HUB(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedSseHub, var, summa_http_sse_hub_create(cfg), destroy_scoped_sse_hub)

typedef SummaHttpWsHub* ScopedWsHub;
static void             destroy_scoped_ws_hub(ScopedWsHub h) {
    summa_http_ws_hub_destroy(h);
}
#define SCOPED_WS_HUB(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedWsHub, var, summa_http_ws_hub_create(cfg), destroy_scoped_ws_hub)

typedef SummaHttpClientWs* ScopedWsConn;
static void                destroy_scoped_ws_conn(ScopedWsConn ws) {
    summa_http_client_ws_destroy(ws);
}
#define SCOPED_WS_CONN(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedWsConn, var, (init), destroy_scoped_ws_conn)

typedef SummaHttpClientWsMessage* ScopedWsMsg;
static ScopedWsMsg                alloc_scoped_ws_msg(void) {
    return calloc(1u, sizeof(SummaHttpClientWsMessage));
}
static void free_scoped_ws_msg(ScopedWsMsg m) {
    if (m) {
        summa_http_client_ws_message_free(m);
        free(m);
    }
}
#define SCOPED_WS_MSG(var) SUMMA_TEST_SCOPED_VALUE(ScopedWsMsg, var, alloc_scoped_ws_msg(), free_scoped_ws_msg)

/* ── 1. RFC 3986 URL Parsing & Resolution ─────────────────────────────────── */

void test_http_client_url_parse_and_resolve(void) {
    /* HTTP hostname with default port & dot-segment path normalization */
    SCOPED_URL(u) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("HTTP://Example.COM/a/b/../c/./d?k=1&m=2#ignored", u));
        SUMMA_TEST_ASSERT_EQ_STR("http", u->scheme);
        SUMMA_TEST_ASSERT_NULL(u->userinfo);
        SUMMA_TEST_ASSERT_EQ_STR("Example.COM", u->host);
        SUMMA_TEST_ASSERT(!u->is_ipv6);
        SUMMA_TEST_ASSERT_EQ(80u, u->port);
        SUMMA_TEST_ASSERT(!u->has_explicit_port);
        SUMMA_TEST_ASSERT_EQ_STR("/a/c/d", u->path);
        SUMMA_TEST_ASSERT_EQ_STR("k=1&m=2", u->query);
        SUMMA_TEST_ASSERT_EQ_STR("/a/c/d?k=1&m=2", u->target);

        SCOPED_STR(hh, summa_http_url_host_header(u))
        SCOPED_STR(ok, summa_http_url_origin_key(u))
        SCOPED_STR(fm, summa_http_url_format(u)) {
            SUMMA_TEST_ASSERT_EQ_STR("Example.COM", hh);
            SUMMA_TEST_ASSERT_EQ_STR("http://example.com:80", ok);
            SUMMA_TEST_ASSERT_EQ_STR("http://Example.COM/a/c/d?k=1&m=2", fm);
        }
    }

    /* Userinfo + IPv4 + explicit port */
    SCOPED_URL(u) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("http://alice:p%40ss@127.0.0.1:9090", u));
        SUMMA_TEST_ASSERT_EQ_STR("http", u->scheme);
        SUMMA_TEST_ASSERT_EQ_STR("alice:p%40ss", u->userinfo);
        SUMMA_TEST_ASSERT_EQ_STR("127.0.0.1", u->host);
        SUMMA_TEST_ASSERT(!u->is_ipv6);
        SUMMA_TEST_ASSERT_EQ(9090u, u->port);
        SUMMA_TEST_ASSERT(u->has_explicit_port);
        SUMMA_TEST_ASSERT_EQ_STR("/", u->path);
        SUMMA_TEST_ASSERT_NULL(u->query);
        SUMMA_TEST_ASSERT_EQ_STR("/", u->target);
        SCOPED_STR(hh, summa_http_url_host_header(u)) {
            SUMMA_TEST_ASSERT_EQ_STR("127.0.0.1:9090", hh);
        }
    }

    /* Bracketed IPv6 literal with explicit port, query, and fragment */
    SCOPED_URL(u) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("http://[::1]:8080/p?q=1#frag", u));
        SUMMA_TEST_ASSERT_EQ_STR("http", u->scheme);
        SUMMA_TEST_ASSERT_EQ_STR("::1", u->host);
        SUMMA_TEST_ASSERT(u->is_ipv6);
        SUMMA_TEST_ASSERT_EQ(8080u, u->port);
        SUMMA_TEST_ASSERT(u->has_explicit_port);
        SUMMA_TEST_ASSERT_EQ_STR("/p", u->path);
        SUMMA_TEST_ASSERT_EQ_STR("q=1", u->query);
        SUMMA_TEST_ASSERT_EQ_STR("/p?q=1", u->target);
        SCOPED_STR(hh, summa_http_url_host_header(u))
        SCOPED_STR(ok, summa_http_url_origin_key(u))
        SCOPED_STR(fm, summa_http_url_format(u)) {
            SUMMA_TEST_ASSERT_EQ_STR("[::1]:8080", hh);
            SUMMA_TEST_ASSERT_EQ_STR("http://[::1]:8080", ok);
            SUMMA_TEST_ASSERT_EQ_STR("http://[::1]:8080/p?q=1", fm);
        }
    }

    /* Bracketed IPv6 with default port & WS / WSS / HTTPS schemes */
    SCOPED_URL(u) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("ws://[::1]/chat?room=42", u));
        SUMMA_TEST_ASSERT_EQ_STR("ws", u->scheme);
        SUMMA_TEST_ASSERT_EQ_STR("::1", u->host);
        SUMMA_TEST_ASSERT(u->is_ipv6);
        SUMMA_TEST_ASSERT_EQ(80u, u->port);
        SUMMA_TEST_ASSERT(!u->has_explicit_port);
        SCOPED_STR(hh, summa_http_url_host_header(u)) {
            SUMMA_TEST_ASSERT_EQ_STR("[::1]", hh);
        }
    }
    SCOPED_URL(u) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("wss://ws.example.org/stream", u));
        SUMMA_TEST_ASSERT_EQ_STR("wss", u->scheme);
        SUMMA_TEST_ASSERT_EQ(443u, u->port);
        SUMMA_TEST_ASSERT(!u->has_explicit_port);
    }

    /* Relative URL resolution (RFC 3986 §5.2) */
    SCOPED_URL(base)
    SCOPED_URL(res) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("http://api.local:8080/v1/items/view?old=1", base));

        /* 1. Scheme-relative: //host/path */
        SUMMA_TEST_ASSERT(summa_http_url_resolve(base, "//cdn.local:9000/img/a.png?v=2#top", res));
        SUMMA_TEST_ASSERT_EQ_STR("http", res->scheme);
        SUMMA_TEST_ASSERT_EQ_STR("cdn.local", res->host);
        SUMMA_TEST_ASSERT_EQ(9000u, res->port);
        SUMMA_TEST_ASSERT_EQ_STR("/img/a.png", res->path);
        SUMMA_TEST_ASSERT_EQ_STR("v=2", res->query);
        summa_http_url_free(res);

        /* 2. Root-relative: /abs */
        SUMMA_TEST_ASSERT(summa_http_url_resolve(base, "/abs/../final?ok=true", res));
        SUMMA_TEST_ASSERT_EQ_STR("api.local", res->host);
        SUMMA_TEST_ASSERT_EQ(8080u, res->port);
        SUMMA_TEST_ASSERT_EQ_STR("/final", res->path);
        SUMMA_TEST_ASSERT_EQ_STR("ok=true", res->query);
        summa_http_url_free(res);

        /* 3. Relative path: rel & ../sibling */
        SUMMA_TEST_ASSERT(summa_http_url_resolve(base, "edit/42", res));
        SUMMA_TEST_ASSERT_EQ_STR("/v1/items/edit/42", res->path);
        SUMMA_TEST_ASSERT_NULL(res->query);
        summa_http_url_free(res);

        SUMMA_TEST_ASSERT(summa_http_url_resolve(base, "../users", res));
        SUMMA_TEST_ASSERT_EQ_STR("/v1/users", res->path);
        summa_http_url_free(res);

        /* 4. Query-only: ?query */
        SUMMA_TEST_ASSERT(summa_http_url_resolve(base, "?page=3&sort=asc", res));
        SUMMA_TEST_ASSERT_EQ_STR("/v1/items/view", res->path);
        SUMMA_TEST_ASSERT_EQ_STR("page=3&sort=asc", res->query);
        SUMMA_TEST_ASSERT_EQ_STR("/v1/items/view?page=3&sort=asc", res->target);
        summa_http_url_free(res);

        /* 5. Fragment-only resolves to base */
        SUMMA_TEST_ASSERT(summa_http_url_resolve(base, "#section", res));
        SUMMA_TEST_ASSERT_EQ_STR("/v1/items/view", res->path);
        SUMMA_TEST_ASSERT_EQ_STR("old=1", res->query);
    }

    /* Invalid URL rejection */
    SCOPED_URL(bad) {
        SUMMA_TEST_ASSERT(!summa_http_url_parse(nullptr, bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("", bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("http://host with space/", bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("http://host\r\n/", bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("://no-scheme/", bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("http://::1:8080/", bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("http://example.com:0/", bad));
        SUMMA_TEST_ASSERT(!summa_http_url_parse("http://example.com:70000/", bad));
    }
}

/* ── 2. Pluggable SummaHttpTransport Mock ─────────────────────────────────── */

typedef struct MockTransportCtx {
    const char* canned_resp;
    size_t      canned_len;
    size_t      read_pos;
    size_t      max_read_chunk;
    char        captured_req[2048];
    size_t      captured_len;
    int         dial_calls;
    int         read_calls;
    int         write_calls;
    int         poll_calls;
    int         close_calls;
    ssize_t     force_read_rc; /* 0 = normal, -2 = timeout, -3 = cancelled */
} MockTransportCtx;

static ssize_t mock_t_read(SummaHttpTransport* t, void* dst, size_t cap, int timeout_ms, const atomic_bool* cancel) {
    (void)timeout_ms;
    MockTransportCtx* ctx = t->userdata;
    ctx->read_calls++;
    if (cancel && atomic_load(cancel))
        return -3;
    if (ctx->force_read_rc < 0)
        return ctx->force_read_rc;
    if (ctx->read_pos >= ctx->canned_len)
        return 0;
    size_t rem  = ctx->canned_len - ctx->read_pos;
    size_t step = (ctx->max_read_chunk > 0u && ctx->max_read_chunk < cap) ? ctx->max_read_chunk : cap;
    if (step > rem)
        step = rem;
    memcpy(dst, ctx->canned_resp + ctx->read_pos, step);
    ctx->read_pos += step;
    return (ssize_t)step;
}

static ssize_t
mock_t_write(SummaHttpTransport* t, const void* src, size_t len, int timeout_ms, const atomic_bool* cancel) {
    (void)timeout_ms;
    MockTransportCtx* ctx = t->userdata;
    ctx->write_calls++;
    if (cancel && atomic_load(cancel))
        return -3;
    size_t take = len;
    if (ctx->captured_len + take >= sizeof(ctx->captured_req))
        take = sizeof(ctx->captured_req) - 1u - ctx->captured_len;
    if (take > 0u) {
        memcpy(ctx->captured_req + ctx->captured_len, src, take);
        ctx->captured_len += take;
        ctx->captured_req[ctx->captured_len] = '\0';
    }
    return (ssize_t)len;
}

static int mock_t_poll_wait(SummaHttpTransport* t, int events, int timeout_ms, const atomic_bool* cancel) {
    (void)events;
    (void)timeout_ms;
    MockTransportCtx* ctx = t->userdata;
    ctx->poll_calls++;
    if (cancel && atomic_load(cancel))
        return -3;
    return 1;
}

static void mock_t_close(SummaHttpTransport* t) {
    MockTransportCtx* ctx = t->userdata;
    if (ctx)
        ctx->close_calls++;
}

static const SummaHttpTransportVtable MOCK_TRANSPORT_VTABLE = {
    .read      = mock_t_read,
    .write     = mock_t_write,
    .poll_wait = mock_t_poll_wait,
    .close     = mock_t_close,
};

static SummaHttpClientError mock_dial_fn(const SummaHttpUrl* url,
                                         int                 connect_timeout_ms,
                                         const atomic_bool*  cancel,
                                         void*               dial_ctx,
                                         SummaHttpTransport* out_transport) {
    (void)url;
    (void)connect_timeout_ms;
    if (cancel && atomic_load(cancel))
        return SUMMA_HTTP_CLIENT_ERR_CANCELLED;
    MockTransportCtx* ctx = dial_ctx;
    ctx->dial_calls++;
    ctx->read_pos        = 0u;
    ctx->captured_len    = 0u;
    ctx->captured_req[0] = '\0';
    *out_transport       = (SummaHttpTransport){
        .vtable   = &MOCK_TRANSPORT_VTABLE,
        .userdata = ctx,
        .fd       = -1, /* non-socket mock */
    };
    return SUMMA_HTTP_CLIENT_OK;
}

void test_http_client_pluggable_transport_mock(void) {
    /* 1. Chunked response delivered 7 bytes at a time + Basic auth from URL userinfo */
    static const char CANNED[] = "HTTP/1.1 200 OK\r\n"
                                 "X-Mock: transport-ok\r\n"
                                 "Transfer-Encoding: chunked\r\n"
                                 "\r\n"
                                 "5\r\nHello\r\n"
                                 "7\r\n, Mock!\r\n"
                                 "0\r\n\r\n";
    MockTransportCtx  ctx      = {
        .canned_resp    = CANNED,
        .canned_len     = sizeof(CANNED) - 1u,
        .max_read_chunk = 7u,
    };

    SummaHttpClientRequest req = summa_http_client_request_default();
    req.method                 = "GET";
    req.url                    = "http://alice:secret@[::1]:8080/mock/path?a=1";
    req.dial_fn                = mock_dial_fn;
    req.dial_ctx               = &ctx;

    SCOPED_CLI_RESP(resp) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
        SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
        SUMMA_TEST_ASSERT_EQ_STR("transport-ok", summa_http_client_response_header(resp, "x-mock"));
        SUMMA_TEST_ASSERT_EQ(12u, resp->body_len);
        SUMMA_TEST_ASSERT_EQ_STR("Hello, Mock!", resp->body);
        SUMMA_TEST_ASSERT_EQ_INT(1, ctx.dial_calls);
        SUMMA_TEST_ASSERT(ctx.read_calls > 5);
        SUMMA_TEST_ASSERT(ctx.write_calls >= 1);
        SUMMA_TEST_ASSERT_EQ_INT(1, ctx.close_calls);
        SUMMA_TEST_ASSERT(strstr(ctx.captured_req, "GET /mock/path?a=1 HTTP/1.1\r\n") == ctx.captured_req);
        SUMMA_TEST_ASSERT(strstr(ctx.captured_req, "Host: [::1]:8080\r\n") != nullptr);
        /* Base64("alice:secret") == "YWxpY2U6c2VjcmV0" */
        SUMMA_TEST_ASSERT(strstr(ctx.captured_req, "Authorization: Basic YWxpY2U6c2VjcmV0\r\n") != nullptr);
    }

    /* 2. Timeout error propagation through mock transport */
    MockTransportCtx to_ctx = {
        .force_read_rc = -2,
    };
    req.dial_ctx = &to_ctx;
    SCOPED_CLI_RESP(resp) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_TIMEOUT, summa_http_client_perform(&req, nullptr, nullptr, resp));
        SUMMA_TEST_ASSERT_EQ_INT(1, to_ctx.close_calls);
    }
}

/* ── 3. One-Shot Blocking Client: Methods, QUERY, Redirects, 100-Continue, Chunked ── */

static void
route_echo_method(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    const char* xtag = summa_http_request_header(req, "x-req-tag");
    if (xtag)
        summa_http_response_set_header(resp, "X-Echo-Tag", xtag);
    const char* ct = summa_http_request_header(req, "content-type");
    char        out[512];
    int         n = snprintf(out,
                             sizeof(out),
                             "%s|%s|%s|%s|%.*s",
                             req->method ? req->method : "",
                             req->path ? req->path : "",
                             req->query ? req->query : "",
                             ct ? ct : "",
                             (int)(req->body_len < 200u ? req->body_len : 200u),
                             req->body ? req->body : "");
    summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
}

static void
route_head_resource(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "application/octet-stream");
    summa_http_response_set_header(resp, "X-Resource", "meta-only");
    summa_http_response_set_body_cstr(resp, "0123456789abcdef0123456789abcdef"); /* 32 bytes */
}

static void
route_query_handler(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;
    summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, "text/plain, application/json");
    if (!summa_http_request_validate_query(req)) {
        resp->status = 400;
        summa_http_response_set_body_cstr(resp, "missing content-type");
        return;
    }
    const char* ct = summa_http_request_header(req, "content-type");
    if (!ct || (strstr(ct, "text/plain") == nullptr && strstr(ct, "application/json") == nullptr)) {
        resp->status = 415;
        summa_http_response_set_body_cstr(resp, "unsupported query media type");
        return;
    }
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    char out[256];
    int  n = snprintf(out,
                      sizeof(out),
                      "QUERY_OK|%s|%.*s",
                      ct,
                      (int)(req->body_len < 128u ? req->body_len : 128u),
                      req->body ? req->body : "");
    summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
}

static void
route_redirect_status(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    int code     = *(const int*)userdata;
    resp->status = code;
    if (strcmp(req->path, "/redir/chain1") == 0) {
        summa_http_response_set_header(resp, "Location", "chain2?step=2");
    } else if (strcmp(req->path, "/redir/chain2") == 0) {
        summa_http_response_set_header(resp, "Location", "/echo?from=chain");
    } else if (strcmp(req->path, "/redir/loop") == 0) {
        summa_http_response_set_header(resp, "Location", "/redir/loop");
    } else {
        summa_http_response_set_header(resp, "Location", "/echo");
    }
    summa_http_response_set_body_cstr(resp, "redirecting");
}

void test_http_client_oneshot_methods_and_query(void) {
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT_NOT_NULL(router);
        SUMMA_TEST_ASSERT(summa_http_router_get(router, "/echo", route_echo_method, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/echo", route_echo_method, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_put(router, "/echo", route_echo_method, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_delete(router, "/echo", route_echo_method, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_head(router, "/meta", route_head_resource, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_query(router, "/search", route_query_handler, nullptr, "text/plain"));

        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.handler               = summa_http_router_handler;
        scfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            char     url[128];

            /* GET with custom header */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/echo?a=1", (unsigned)port);
            SummaHttpHeader hdrs[1] = {{.name = "X-Req-Tag", .value = "get-tag"}};
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, hdrs, 1u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("get-tag", summa_http_client_response_header(resp, "x-echo-tag"));
                SUMMA_TEST_ASSERT_EQ_STR("GET|/echo|a=1||", resp->body);
            }

            /* HEAD: Content-Length preserved (32), 0 body bytes read cleanly */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/meta", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_head(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("32", summa_http_client_response_header(resp, "content-length"));
                SUMMA_TEST_ASSERT_EQ_STR("meta-only", summa_http_client_response_header(resp, "x-resource"));
                SUMMA_TEST_ASSERT_EQ(0u, resp->body_len);
            }

            /* POST */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/echo", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post(url, "text/plain", "hello-post", 10u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("POST|/echo||text/plain|hello-post", resp->body);
            }

            /* PUT */
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_put(url, "text/plain", "put-val", 7u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("PUT|/echo||text/plain|put-val", resp->body);
            }

            /* DELETE */
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_delete(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("DELETE|/echo|||", resp->body);
            }

            /* QUERY: 200 OK with valid Content-Type */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/search", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(
                    SUMMA_HTTP_CLIENT_OK,
                    summa_http_client_query(url, "text/plain", "status=active", 13u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("text/plain, application/json",
                                         summa_http_client_response_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY));
                SUMMA_TEST_ASSERT_EQ_STR("QUERY_OK|text/plain|status=active", resp->body);
            }

            /* QUERY: Content-Type supplied via headers array instead of parameter */
            SummaHttpHeader qct[1] = {{.name = "Content-Type", .value = "text/plain"}};
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_query(url, nullptr, "via-hdr", 7u, qct, 1u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("QUERY_OK|text/plain|via-hdr", resp->body);
            }

            /* QUERY: client-side missing/blank Content-Type rejected before dialing */
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE,
                                     summa_http_client_query(url, nullptr, "q", 1u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE, resp->error_code);
            }
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE,
                                     summa_http_client_query(url, "   ", "q", 1u, nullptr, 0u, resp));
            }

            /* QUERY: 415 Unsupported Media Type + Accept-Query header propagation */
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_query(url, "application/xml", "<q/>", 4u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(415, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("text/plain, application/json",
                                         summa_http_client_response_header(resp, "accept-query"));
            }

            summa_http_server_stop(srv);
        }
    }
}

static void
chunked_and_100_stream_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    if (strcmp(conn->req->path, "/reject-100") == 0) {
        /* Reject before sending 100 Continue! */
        resp->status = 413;
        summa_http_response_set_body_cstr(resp, "too-big-early");
        return;
    }

    if (strcmp(conn->req->path, "/chunked-echo") == 0) {
        const char* expect = summa_http_request_header(conn->req, "expect");
        if (expect && strstr(expect, "100-continue") != nullptr)
            (void)summa_http_conn_send_100_continue(conn);

        SummaHttpBodyReader reader;
        if (!summa_http_body_reader_init(&reader, conn, 1024u * 1024u)) {
            resp->status = reader.err_status ? reader.err_status : 400;
            return;
        }
        char   accum[4096];
        size_t used = 0u;
        int    err  = 0;
        for (;;) {
            char    tmp[256];
            ssize_t n = summa_http_body_read_chunk(&reader, tmp, sizeof(tmp), &err);
            if (n < 0) {
                resp->status = err ? err : 400;
                return;
            }
            if (n == 0)
                break;
            if (used + (size_t)n <= sizeof(accum)) {
                memcpy(accum + used, tmp, (size_t)n);
                used += (size_t)n;
            }
        }

        const char*     te      = summa_http_request_header(conn->req, "transfer-encoding");
        SummaHttpHeader hdrs[2] = {
            {.name = "Content-Type", .value = "text/plain"},
            {.name = "X-Was-Chunked-Req", .value = (te && strstr(te, "chunked")) ? "yes" : "no"},
        };
        SummaHttpBodyWriter writer;
        summa_http_body_writer_init(&writer, conn);
        if (summa_http_body_writer_begin_response(&writer, 200, hdrs, 2u, false, 0u)) {
            /* Emit chunked server response in multiple chunks */
            size_t pos = 0u;
            while (pos < used) {
                size_t step = (used - pos > 17u) ? 17u : (used - pos);
                (void)summa_http_body_writer_write_chunk(&writer, accum + pos, step);
                pos += step;
            }
            (void)summa_http_body_writer_end_response(&writer);
        }
        return;
    }

    resp->status = 404;
}

void test_http_client_redirects_expect100_and_chunked(void) {
    /* Part A: Redirect semantics (301, 302, 303, 307, 308, chain, loop, disable_redirects) */
    static const int CODE_301 = 301;
    static const int CODE_302 = 302;
    static const int CODE_303 = 303;
    static const int CODE_307 = 307;
    static const int CODE_308 = 308;

    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT(summa_http_router_route(router, nullptr, "/echo", route_echo_method, nullptr));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/301", route_redirect_status, (void*)&CODE_301));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/302", route_redirect_status, (void*)&CODE_302));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/303", route_redirect_status, (void*)&CODE_303));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/307", route_redirect_status, (void*)&CODE_307));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/308", route_redirect_status, (void*)&CODE_308));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/chain1", route_redirect_status, (void*)&CODE_302));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/chain2", route_redirect_status, (void*)&CODE_302));
        SUMMA_TEST_ASSERT(
            summa_http_router_route(router, nullptr, "/redir/loop", route_redirect_status, (void*)&CODE_302));

        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.handler               = summa_http_router_handler;
        scfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            char     url[128];

            /* 301: POST -> GET with empty body */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/301", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post(url, "text/plain", "dropme", 6u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_INT(1, resp->redirect_count);
                SUMMA_TEST_ASSERT_EQ_STR("GET|/echo|||", resp->body);
            }

            /* 302: POST -> GET with empty body */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/302", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post(url, "text/plain", "dropme", 6u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("GET|/echo|||", resp->body);
            }

            /* 303: POST -> GET & QUERY -> GET with empty body */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/303", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post(url, "text/plain", "postbody", 8u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("GET|/echo|||", resp->body);
            }
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_query(url, "text/plain", "qbody", 5u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("GET|/echo|||", resp->body);
            }

            /* 307: preserves POST & QUERY method + body + Content-Type */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/307", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post(url, "text/plain", "keep307", 7u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("POST|/echo||text/plain|keep307", resp->body);
            }
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_query(url, "text/plain", "qkeep307", 8u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("QUERY|/echo||text/plain|qkeep307", resp->body);
            }

            /* 308: preserves POST & QUERY method + body */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/308", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post(url, "text/plain", "keep308", 7u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("POST|/echo||text/plain|keep308", resp->body);
            }
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_query(url, "text/plain", "qkeep308", 8u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("QUERY|/echo||text/plain|qkeep308", resp->body);
            }

            /* Multi-hop relative redirect chain */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/chain1", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_INT(2, resp->redirect_count);
                SUMMA_TEST_ASSERT_EQ_STR("GET|/echo|from=chain||", resp->body);
                char expected_eff[128];
                snprintf(expected_eff, sizeof(expected_eff), "http://127.0.0.1:%u/echo?from=chain", (unsigned)port);
                SUMMA_TEST_ASSERT_EQ_STR(expected_eff, resp->effective_url);
            }

            /* Max-hops loop detection */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/redir/loop", (unsigned)port);
            SummaHttpClientRequest loop_req = summa_http_client_request_default();
            loop_req.url                    = url;
            loop_req.max_redirects          = 3;
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_TOO_MANY_REDIRECTS,
                                     summa_http_client_perform(&loop_req, nullptr, nullptr, resp));
            }

            /* disable_redirects returns 302 directly */
            SummaHttpClientRequest noredir_req = summa_http_client_request_default();
            noredir_req.url                    = url;
            noredir_req.disable_redirects      = true;
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_perform(&noredir_req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_INT(302, resp->status);
                SUMMA_TEST_ASSERT_EQ_INT(0, resp->redirect_count);
                SUMMA_TEST_ASSERT_EQ_STR("/redir/loop", summa_http_client_response_header(resp, "location"));
            }

            /* Expect: 100-continue against standard SummaHttpServer handler */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/echo", (unsigned)port);
            SummaHttpHeader        ct_hdr[1] = {{.name = "Content-Type", .value = "text/plain"}};
            SummaHttpClientRequest e100_req  = summa_http_client_request_default();
            e100_req.method                  = "POST";
            e100_req.url                     = url;
            e100_req.headers                 = ct_hdr;
            e100_req.header_count            = 1u;
            e100_req.body                    = "after-100-continue";
            e100_req.body_len                = 18u;
            e100_req.expect_100_continue     = true;
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_perform(&e100_req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("POST|/echo||text/plain|after-100-continue", resp->body);
            }

            summa_http_server_stop(srv);
        }
    }

    /* Part B: Chunked upload + chunked server response + Expect: 100-continue early reject */
    SummaHttpServerConfig scfg = summa_http_server_config_default();
    scfg.port                  = 0u;
    scfg.thread_count          = 2u;
    scfg.stream_handler        = chunked_and_100_stream_handler;

    SCOPED_HTTP_SRV(srv, &scfg) {
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        char     url[128];

        /* Chunked upload + Expect: 100-continue + chunked response decoding */
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/chunked-echo", (unsigned)port);
        static const char      PAYLOAD[] = "The quick brown fox jumps over the lazy dog 0123456789!";
        SummaHttpClientRequest req       = summa_http_client_request_default();
        req.method                       = "POST";
        req.url                          = url;
        req.body                         = PAYLOAD;
        req.body_len                     = sizeof(PAYLOAD) - 1u;
        req.chunked_upload               = true;
        req.expect_100_continue          = true;

        SCOPED_CLI_RESP(resp) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("yes", summa_http_client_response_header(resp, "x-was-chunked-req"));
            SUMMA_TEST_ASSERT_EQ(sizeof(PAYLOAD) - 1u, resp->body_len);
            SUMMA_TEST_ASSERT_EQ_STR(PAYLOAD, resp->body);
        }

        /* Expect: 100-continue early rejection (413 without sending body) */
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/reject-100", (unsigned)port);
        req.url            = url;
        req.chunked_upload = false;
        SCOPED_CLI_RESP(resp) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
            SUMMA_TEST_ASSERT_EQ_INT(413, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("too-big-early", resp->body);
        }

        summa_http_server_stop(srv);
    }
}

/* ── 4. Large Streaming Upload/Download & Early Abort ─────────────────────── */

inline static uint8_t stream_pattern_byte(uint64_t off) {
    return (uint8_t)((off * 131ULL + 17ULL) & 0xFFULL);
}

static const uint64_t LARGE_STREAM_BYTES = 3u * 1024u * 1024u; /* 3 MiB */
static const uint64_t FILE_STREAM_BYTES  = 2u * 1024u * 1024u; /* 2 MiB */

static void
large_stream_server_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    if (strcmp(conn->req->path, "/upload-verify") == 0) {
        SummaHttpBodyReader reader;
        if (!summa_http_body_reader_init(&reader, conn, 8u * 1024u * 1024u)) {
            resp->status = reader.err_status ? reader.err_status : 400;
            return;
        }
        uint8_t  buf[16384];
        uint64_t total    = 0u;
        bool     mismatch = false;
        uint64_t bad_off  = 0u;
        int      err      = 0;
        for (;;) {
            ssize_t n = summa_http_body_read_chunk(&reader, buf, sizeof(buf), &err);
            if (n < 0) {
                resp->status = err ? err : 400;
                return;
            }
            if (n == 0)
                break;
            for (ssize_t i = 0; i < n; ++i) {
                if (!mismatch && buf[i] != stream_pattern_byte(total + (uint64_t)i)) {
                    mismatch = true;
                    bad_off  = total + (uint64_t)i;
                }
            }
            total += (uint64_t)n;
        }
        resp->status = mismatch ? 422 : 200;
        char msg[128];
        if (mismatch)
            snprintf(msg, sizeof(msg), "MISMATCH:%" PRIu64, bad_off);
        else
            snprintf(msg, sizeof(msg), "VERIFIED:%" PRIu64, total);
        summa_http_response_set_body_cstr(resp, msg);
        return;
    }

    if (strcmp(conn->req->path, "/download-fixed") == 0 || strcmp(conn->req->path, "/download-chunked") == 0 ||
        strcmp(conn->req->path, "/download-file") == 0) {
        bool     chunked = (strcmp(conn->req->path, "/download-chunked") == 0);
        uint64_t total   = (strcmp(conn->req->path, "/download-file") == 0) ? FILE_STREAM_BYTES : LARGE_STREAM_BYTES;

        SummaHttpHeader     hdrs[1] = {{.name = "X-Stream-Mode", .value = chunked ? "chunked" : "fixed"}};
        SummaHttpBodyWriter writer;
        summa_http_body_writer_init(&writer, conn);
        if (!summa_http_body_writer_begin_response(&writer, 200, hdrs, 1u, !chunked, chunked ? 0u : total))
            return;

        uint8_t  chunk[32768];
        uint64_t off = 0u;
        while (off < total) {
            if (conn->stop_requested && atomic_load(conn->stop_requested))
                break;
            size_t step = (total - off > sizeof(chunk)) ? sizeof(chunk) : (size_t)(total - off);
            for (size_t i = 0u; i < step; ++i)
                chunk[i] = stream_pattern_byte(off + (uint64_t)i);
            if (!summa_http_body_writer_write_chunk(&writer, chunk, step))
                return; /* client aborted cleanly */
            off += (uint64_t)step;
        }
        (void)summa_http_body_writer_end_response(&writer);
        return;
    }

    resp->status = 404;
}

typedef struct StreamClientCtx {
    uint64_t             upload_total;
    uint64_t             upload_sent;
    uint64_t             download_seen;
    uint64_t             abort_after; /* 0 = no abort */
    bool                 byte_mismatch;
    int                  status_calls;
    int                  last_status;
    int                  header_calls;
    bool                 saw_stream_mode_hdr;
    int                  progress_calls;
    uint64_t             max_ul_now;
    int64_t              last_ul_total;
    uint64_t             max_dl_now;
    int64_t              last_dl_total;
    int                  complete_calls;
    int                  error_calls;
    SummaHttpClientError last_err;
} StreamClientCtx;

static void cb_stream_status(int status, const char* reason, const char* version, void* raw) {
    (void)reason;
    (void)version;
    StreamClientCtx* c = raw;
    c->status_calls++;
    c->last_status = status;
}

static void cb_stream_header(const char* name, const char* value, void* raw) {
    StreamClientCtx* c = raw;
    c->header_calls++;
    if (name && value && strcmp(name, "X-Stream-Mode") == 0)
        c->saw_stream_mode_hdr = true;
}

static bool cb_stream_body_chunk(const char* data, size_t len, void* raw) {
    StreamClientCtx* c = raw;
    const uint8_t*   p = (const uint8_t*)data;
    for (size_t i = 0u; i < len; ++i) {
        if (p[i] != stream_pattern_byte(c->download_seen + (uint64_t)i))
            c->byte_mismatch = true;
    }
    c->download_seen += (uint64_t)len;
    if (c->abort_after > 0u && c->download_seen >= c->abort_after)
        return false;
    return true;
}

static ssize_t cb_stream_upload_read(void* dst, size_t cap, bool* out_eof, void* raw) {
    StreamClientCtx* c = raw;
    if (c->upload_sent >= c->upload_total) {
        *out_eof = true;
        return 0;
    }
    uint64_t rem  = c->upload_total - c->upload_sent;
    size_t   step = (rem > (uint64_t)cap) ? cap : (size_t)rem;
    uint8_t* out  = dst;
    for (size_t i = 0u; i < step; ++i)
        out[i] = stream_pattern_byte(c->upload_sent + (uint64_t)i);
    c->upload_sent += (uint64_t)step;
    *out_eof = (c->upload_sent >= c->upload_total);
    return (ssize_t)step;
}

static void cb_stream_progress(uint64_t dl_now, int64_t dl_total, uint64_t ul_now, int64_t ul_total, void* raw) {
    StreamClientCtx* c = raw;
    c->progress_calls++;
    if (ul_now > c->max_ul_now)
        c->max_ul_now = ul_now;
    c->last_ul_total = ul_total;
    if (dl_now > c->max_dl_now)
        c->max_dl_now = dl_now;
    c->last_dl_total = dl_total;
}

static void cb_stream_complete(const SummaHttpClientResponse* resp, void* raw) {
    (void)resp;
    StreamClientCtx* c = raw;
    c->complete_calls++;
}

static void cb_stream_error(SummaHttpClientError err, const char* msg, void* raw) {
    (void)msg;
    StreamClientCtx* c = raw;
    c->error_calls++;
    c->last_err = err;
}

void test_http_client_streaming_large_and_abort(void) {
    SummaHttpServerConfig scfg = summa_http_server_config_default();
    scfg.port                  = 0u;
    scfg.thread_count          = 4u;
    scfg.max_body_bytes        = 8u * 1024u * 1024u;
    scfg.stream_handler        = large_stream_server_handler;

    SCOPED_HTTP_SRV(srv, &scfg) {
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        char     url[128];

        /* 1. Multi-MB streaming upload (chunked via on_upload_read) */
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/upload-verify", (unsigned)port);
        StreamClientCtx          uctx = {.upload_total = LARGE_STREAM_BYTES};
        SummaHttpClientCallbacks ucbs = {
            .on_status      = cb_stream_status,
            .on_header      = cb_stream_header,
            .on_upload_read = cb_stream_upload_read,
            .on_progress    = cb_stream_progress,
            .on_complete    = cb_stream_complete,
            .on_error       = cb_stream_error,
        };
        SummaHttpClientRequest ureq = summa_http_client_request_default();
        ureq.method                 = "POST";
        ureq.url                    = url;
        ureq.upload_content_length  = -1; /* chunked upload */
        SCOPED_CLI_RESP(resp) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&ureq, &ucbs, &uctx, resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            char exp[64];
            snprintf(exp, sizeof(exp), "VERIFIED:%" PRIu64, LARGE_STREAM_BYTES);
            SUMMA_TEST_ASSERT_EQ_STR(exp, resp->body);
            SUMMA_TEST_ASSERT_EQ(LARGE_STREAM_BYTES, uctx.upload_sent);
            SUMMA_TEST_ASSERT_EQ(LARGE_STREAM_BYTES, uctx.max_ul_now);
            SUMMA_TEST_ASSERT_EQ_INT(1, uctx.status_calls);
            SUMMA_TEST_ASSERT_EQ_INT(200, uctx.last_status);
            SUMMA_TEST_ASSERT(uctx.header_calls > 0);
            SUMMA_TEST_ASSERT(uctx.progress_calls > 10);
            SUMMA_TEST_ASSERT_EQ_INT(1, uctx.complete_calls);
            SUMMA_TEST_ASSERT_EQ_INT(0, uctx.error_calls);
        }

        /* 2. Multi-MB streaming upload (fixed Content-Length via on_upload_read) */
        StreamClientCtx uctx_fixed = {.upload_total = LARGE_STREAM_BYTES};
        ureq.upload_content_length = (int64_t)LARGE_STREAM_BYTES;
        SCOPED_CLI_RESP(resp) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&ureq, &ucbs, &uctx_fixed, resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ((int64_t)LARGE_STREAM_BYTES, uctx_fixed.last_ul_total);
            SUMMA_TEST_ASSERT_EQ(LARGE_STREAM_BYTES, uctx_fixed.max_ul_now);
        }

        /* 3. Multi-MB streaming download (fixed + chunked) with bounded memory (resp->body == nullptr) */
        for (int mode = 0; mode < 2; ++mode) {
            snprintf(url,
                     sizeof(url),
                     "http://127.0.0.1:%u/%s",
                     (unsigned)port,
                     mode == 0 ? "download-fixed" : "download-chunked");
            StreamClientCtx          dctx = {0};
            SummaHttpClientCallbacks dcbs = {
                .on_status     = cb_stream_status,
                .on_header     = cb_stream_header,
                .on_body_chunk = cb_stream_body_chunk,
                .on_progress   = cb_stream_progress,
                .on_complete   = cb_stream_complete,
                .on_error      = cb_stream_error,
            };
            SummaHttpClientRequest dreq  = summa_http_client_request_default();
            dreq.url                     = url;
            dreq.max_response_body_bytes = 1024u; /* ignored when streaming with buffer_body_with_callback == false */
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&dreq, &dcbs, &dctx, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_NULL(resp->body);
                SUMMA_TEST_ASSERT_EQ(0u, resp->body_len);
                SUMMA_TEST_ASSERT(!dctx.byte_mismatch);
                SUMMA_TEST_ASSERT_EQ(LARGE_STREAM_BYTES, dctx.download_seen);
                SUMMA_TEST_ASSERT_EQ(LARGE_STREAM_BYTES, dctx.max_dl_now);
                if (mode == 0)
                    SUMMA_TEST_ASSERT_EQ((int64_t)LARGE_STREAM_BYTES, dctx.last_dl_total);
                else
                    SUMMA_TEST_ASSERT_EQ((int64_t)-1, dctx.last_dl_total);
                SUMMA_TEST_ASSERT(dctx.saw_stream_mode_hdr);
                SUMMA_TEST_ASSERT_EQ_INT(1, dctx.status_calls);
                SUMMA_TEST_ASSERT_EQ_INT(1, dctx.complete_calls);
                SUMMA_TEST_ASSERT_EQ_INT(0, dctx.error_calls);
            }
        }

        /* 4. summa_http_client_download_file (2 MiB byte-for-byte check) */
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/download-file", (unsigned)port);
        SUMMA_TEST_SCOPED_FILE(tf)
        SCOPED_CLI_RESP(resp) {
            SUMMA_TEST_ASSERT_NOT_NULL(tf.file);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                 summa_http_client_download_file(url, tf.file, nullptr, 0u, resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_NULL(resp->body);
            SUMMA_TEST_ASSERT_EQ(0u, resp->body_len);

            rewind(tf.file);
            uint8_t  rbuf[16384];
            uint64_t verified = 0u;
            bool     bad      = false;
            for (;;) {
                size_t n = fread(rbuf, 1u, sizeof(rbuf), tf.file);
                if (n == 0u)
                    break;
                for (size_t i = 0u; i < n; ++i) {
                    if (rbuf[i] != stream_pattern_byte(verified + (uint64_t)i))
                        bad = true;
                }
                verified += (uint64_t)n;
            }
            SUMMA_TEST_ASSERT(!bad);
            SUMMA_TEST_ASSERT_EQ(FILE_STREAM_BYTES, verified);
        }

        /* 5. Returning false from on_body_chunk aborts cleanly (SUMMA_HTTP_CLIENT_ERR_ABORTED) */
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/download-fixed", (unsigned)port);
        StreamClientCtx          actx = {.abort_after = 65536u};
        SummaHttpClientCallbacks acbs = {
            .on_status     = cb_stream_status,
            .on_header     = cb_stream_header,
            .on_body_chunk = cb_stream_body_chunk,
            .on_complete   = cb_stream_complete,
            .on_error      = cb_stream_error,
        };
        SummaHttpClientRequest areq = summa_http_client_request_default();
        areq.url                    = url;
        SCOPED_CLI_RESP(resp) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_ABORTED, summa_http_client_perform(&areq, &acbs, &actx, resp));
            SUMMA_TEST_ASSERT(!actx.byte_mismatch);
            SUMMA_TEST_ASSERT(actx.download_seen >= 65536u);
            SUMMA_TEST_ASSERT(actx.download_seen < LARGE_STREAM_BYTES);
            SUMMA_TEST_ASSERT_EQ_INT(1, actx.status_calls);
            SUMMA_TEST_ASSERT_EQ_INT(0, actx.complete_calls);
            SUMMA_TEST_ASSERT_EQ_INT(1, actx.error_calls);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_ABORTED, actx.last_err);
        }

        summa_http_server_stop(srv);
    }
}

/* ── 5. Threaded Pool Client: Concurrency, Keep-Alive, Stats, Cancel, Cookies ── */

typedef struct KeepAliveSrvState {
    atomic_uint_fast64_t connections;
    atomic_uint_fast64_t requests;
    atomic_bool          stall_entered;
} KeepAliveSrvState;

static bool ka_send_all(int fd, const void* data, size_t len) {
    const char* p    = data;
    size_t      sent = 0u;
    while (sent < len) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        ssize_t n = send(fd, p + sent, len - sent, flags);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        sent += (size_t)n;
    }
    return true;
}

static bool ka_handle_one(int fd, const SummaHttpRequest* req, const atomic_bool* stop, KeepAliveSrvState* st) {
    atomic_fetch_add(&st->requests, 1u);

    if (strcmp(req->path, "/stall") == 0) {
        atomic_store(&st->stall_entered, true);
        uint64_t start = test_now_ms();
        while (test_now_ms() - start < 4000u) {
            if (stop && atomic_load(stop))
                break;
            struct pollfd pfd = {.fd = fd, .events = POLLIN};
            int           pr  = poll(&pfd, 1u, 25);
            if (pr > 0) {
                char    b = 0;
                ssize_t n = recv(fd, &b, 1u, MSG_PEEK);
                if (n <= 0)
                    break; /* client disconnected after cancel */
            }
        }
        return false; /* close stalled connection */
    }

    char out[1024];
    int  len = 0;
    if (strcmp(req->path, "/cookie/login") == 0) {
        len = snprintf(out,
                       sizeof(out),
                       "HTTP/1.1 302 Found\r\n"
                       "Connection: keep-alive\r\n"
                       "Set-Cookie: sid=alpha123; Path=/; HttpOnly\r\n"
                       "Location: /cookie/step2\r\n"
                       "Content-Length: 0\r\n\r\n");
    } else if (strcmp(req->path, "/cookie/step2") == 0) {
        const char* ck   = summa_http_request_header(req, "cookie");
        const char* body = ck ? ck : "(none)";
        len              = snprintf(out,
                                    sizeof(out),
                                    "HTTP/1.1 200 OK\r\n"
                                    "Connection: keep-alive\r\n"
                                    "Set-Cookie: theme=dark; Path=/\r\n"
                                    "Content-Length: %zu\r\n\r\n%s",
                                    strlen(body),
                                    body);
    } else if (strcmp(req->path, "/cookie/check") == 0) {
        const char* ck   = summa_http_request_header(req, "cookie");
        const char* body = ck ? ck : "(none)";
        len              = snprintf(out,
                                    sizeof(out),
                                    "HTTP/1.1 200 OK\r\n"
                                    "Connection: keep-alive\r\n"
                                    "Content-Length: %zu\r\n\r\n%s",
                                    strlen(body),
                                    body);
    } else {
        const char* body = req->path ? req->path : "/";
        len              = snprintf(out,
                                    sizeof(out),
                                    "HTTP/1.1 200 OK\r\n"
                                    "Connection: keep-alive\r\n"
                                    "Content-Length: %zu\r\n\r\n%s",
                                    strlen(body),
                                    body);
    }

    if (len <= 0 || !ka_send_all(fd, out, (size_t)len))
        return false;

    const char* conn_hdr = summa_http_request_header(req, "connection");
    if (conn_hdr && strstr(conn_hdr, "close") != nullptr)
        return false;
    return true;
}

static void
keepalive_stream_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)resp;
    (void)wid;
    (void)tls;
    KeepAliveSrvState* st = userdata;
    atomic_fetch_add(&st->connections, 1u);
    conn->response_sent = true;

    if (!ka_handle_one(conn->client_fd, conn->req, conn->stop_requested, st))
        return;

    /* Serve subsequent keep-alive requests on the same accepted TCP connection. */
    char   buf[4096];
    size_t used = 0u;
    if (conn->body_prefix && conn->body_prefix_len > conn->body_prefix_pos) {
        size_t rem = conn->body_prefix_len - conn->body_prefix_pos;
        if (rem > sizeof(buf))
            rem = sizeof(buf);
        memcpy(buf, conn->body_prefix + conn->body_prefix_pos, rem);
        used = rem;
    }

    uint64_t last_active = test_now_ms();
    for (;;) {
        if (conn->stop_requested && atomic_load(conn->stop_requested))
            break;
        if (test_now_ms() - last_active > 3000u)
            break;

        if (used > 0u) {
            SummaHttpRequest     next_req;
            size_t               consumed = 0u;
            SummaHttpParseStatus pst =
                summa_http_parse_request(buf, used, sizeof(buf), sizeof(buf), &next_req, &consumed);
            if (pst == SUMMA_HTTP_PARSE_OK) {
                last_active = test_now_ms();
                if (consumed < used)
                    memmove(buf, buf + consumed, used - consumed);
                used -= consumed;
                bool keep = ka_handle_one(conn->client_fd, &next_req, conn->stop_requested, st);
                summa_http_request_free(&next_req);
                if (!keep)
                    break;
                continue;
            }
            if (pst != SUMMA_HTTP_PARSE_INCOMPLETE)
                break;
        }

        struct pollfd pfd = {.fd = conn->client_fd, .events = POLLIN};
        int           pr  = poll(&pfd, 1u, 25);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pr == 0)
            continue;
        if (used >= sizeof(buf))
            break;
        ssize_t n = recv(conn->client_fd, buf + used, sizeof(buf) - used, 0);
        if (n <= 0)
            break;
        used += (size_t)n;
    }
}

typedef struct PoolCallerArgs {
    SummaHttpClient* client;
    uint16_t         port;
    int              tid;
    int              count;
    bool             ok;
} PoolCallerArgs;

static SUMMA_TEST_THREAD_RESULT pool_caller_worker(void* raw) {
    PoolCallerArgs* a = raw;
    a->ok             = true;
    SCOPED_HANDLE_LIST(handles, (size_t)a->count) {
        for (int i = 0; i < a->count; ++i) {
            char url[128];
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/echo/%d/%d", (unsigned)a->port, a->tid, i);
            SummaHttpClientRequest req = summa_http_client_request_default();
            req.url                    = url;
            handles.items[i]           = summa_http_client_submit(a->client, &req, nullptr, nullptr);
            if (!handles.items[i]) {
                a->ok = false;
                break;
            }
        }
        for (int i = 0; i < a->count && a->ok; ++i) {
            SCOPED_CLI_RESP(resp) {
                if (summa_http_client_wait(handles.items[i], resp) != SUMMA_HTTP_CLIENT_OK || resp->status != 200) {
                    a->ok = false;
                } else {
                    char exp[64];
                    snprintf(exp, sizeof(exp), "/echo/%d/%d", a->tid, i);
                    if (!resp->body || strcmp(resp->body, exp) != 0)
                        a->ok = false;
                }
            }
        }
    }
    return SUMMA_TEST_THREAD_DONE;
}

void test_http_client_pooled_threaded_keepalive_cancel_cookies(void) {
    KeepAliveSrvState     st   = {0};
    SummaHttpServerConfig scfg = summa_http_server_config_default();
    scfg.port                  = 0u;
    scfg.thread_count          = 16u; /* plenty of room for keep-alive + stall */
    scfg.stream_handler        = keepalive_stream_handler;
    scfg.handler_userdata      = &st;

    SCOPED_HTTP_SRV(srv, &scfg) {
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        SummaHttpClientConfig ccfg = summa_http_client_config_default();
        ccfg.thread_count          = 4u;
        ccfg.max_idle_per_host     = 4u;
        ccfg.enable_cookies        = true;
        ccfg.disable_keepalive     = false;

        SCOPED_CLIENT(client, &ccfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(client);
            SUMMA_TEST_ASSERT_NOT_NULL(summa_http_client_cookie_jar(client));

            /* 1. Concurrent multi-request submission across 4 caller threads into 4 worker threads (24 requests) */
            enum {
                CALLER_THREADS  = 4,
                REQS_PER_THREAD = 6,
                TOTAL_REQS      = CALLER_THREADS * REQS_PER_THREAD
            };
            summa_test_thread_t callers[CALLER_THREADS];
            PoolCallerArgs      cargs[CALLER_THREADS] = {0};
            for (int t = 0; t < CALLER_THREADS; ++t) {
                cargs[t] = (PoolCallerArgs){
                    .client = client,
                    .port   = port,
                    .tid    = t,
                    .count  = REQS_PER_THREAD,
                    .ok     = false,
                };
                summa_test_thread_start(&callers[t], pool_caller_worker, &cargs[t]);
            }
            for (int t = 0; t < CALLER_THREADS; ++t) {
                summa_test_thread_join(&callers[t]);
                SUMMA_TEST_ASSERT(cargs[t].ok);
            }
            summa_http_client_wait_all(client);

            /* 2. Verify keep-alive connection reuse: accepted connections << TOTAL_REQS! */
            uint64_t conns_used = atomic_load(&st.connections);
            uint64_t reqs_done  = atomic_load(&st.requests);
            SUMMA_TEST_ASSERT_EQ((uint64_t)TOTAL_REQS, reqs_done);
            SUMMA_TEST_ASSERT(conns_used >= 1u);
            SUMMA_TEST_ASSERT(conns_used < (uint64_t)TOTAL_REQS);

            SummaHttpClientStats cst = summa_http_client_stats(client);
            SUMMA_TEST_ASSERT_EQ(0u, cst.active);
            SUMMA_TEST_ASSERT_EQ((uint64_t)TOTAL_REQS, cst.completed);
            SUMMA_TEST_ASSERT_EQ(0u, cst.failed);
            SUMMA_TEST_ASSERT(cst.pooled_conns >= 1u);
            SUMMA_TEST_ASSERT(cst.bytes_rx > 0u);
            SUMMA_TEST_ASSERT(cst.bytes_tx > 0u);

            /* 3. Cooperative cancellation unblocks stalled request cleanly & quickly */
            char stall_url[128];
            snprintf(stall_url, sizeof(stall_url), "http://127.0.0.1:%u/stall", (unsigned)port);
            SummaHttpClientRequest sreq = summa_http_client_request_default();
            sreq.url                    = stall_url;
            sreq.read_timeout_ms        = 4000;

            uint64_t cancel_t0 = test_now_ms();
            SCOPED_REQ_HANDLE(sh, summa_http_client_submit(client, &sreq, nullptr, nullptr)) {
                SUMMA_TEST_ASSERT_NOT_NULL(sh);
                for (int w = 0; w < 100 && !atomic_load(&st.stall_entered); ++w)
                    test_sleep_ms(10);
                SUMMA_TEST_ASSERT(summa_http_client_cancel(sh));
                SCOPED_CLI_RESP(resp) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_CANCELLED, summa_http_client_wait(sh, resp));
                }
            }
            uint64_t cancel_elapsed = test_now_ms() - cancel_t0;
            SUMMA_TEST_ASSERT(cancel_elapsed < 1500u);

            SummaHttpClientStats cst2 = summa_http_client_stats(client);
            SUMMA_TEST_ASSERT_EQ(1u, cst2.failed);

            /* 4. Cookie jar persistence across redirects and subsequent requests */
            char login_url[128];
            snprintf(login_url, sizeof(login_url), "http://127.0.0.1:%u/cookie/login", (unsigned)port);
            SummaHttpClientRequest creq = summa_http_client_request_default();
            creq.url                    = login_url;
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_perform_pooled(client, &creq, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_INT(1, resp->redirect_count);
                SUMMA_TEST_ASSERT(strstr(resp->body, "sid=alpha123") != nullptr);
            }

            SUMMA_TEST_ASSERT_EQ(2u, summa_http_cookie_jar_count(summa_http_client_cookie_jar(client)));

            char check_url[128];
            snprintf(check_url, sizeof(check_url), "http://127.0.0.1:%u/cookie/check", (unsigned)port);
            creq.url = check_url;
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_perform_pooled(client, &creq, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT(strstr(resp->body, "sid=alpha123") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp->body, "theme=dark") != nullptr);
            }
        } /* client destroyed first, closing idle keep-alive sockets cleanly */

        summa_http_server_stop(srv);
    }

    /* Standalone cookie jar API sanity check */
    SCOPED_COOKIE_JAR(jar)
    SCOPED_URL(u) {
        SUMMA_TEST_ASSERT(summa_http_url_parse("http://sub.example.com/app/home", u));
        SummaHttpSetCookieOpts opts = {.domain = "example.com", .path = "/app"};
        SUMMA_TEST_ASSERT(summa_http_cookie_jar_set(jar, "example.com", "/app", "k1", "v1", &opts));
        SUMMA_TEST_ASSERT_EQ(1u, summa_http_cookie_jar_count(jar));
        SCOPED_STR(hdr, summa_http_cookie_jar_build_header(jar, u)) {
            SUMMA_TEST_ASSERT_EQ_STR("k1=v1", hdr);
        }
        summa_http_cookie_jar_clear(jar);
        SUMMA_TEST_ASSERT_EQ(0u, summa_http_cookie_jar_count(jar));
    }
}

/* ── 6. JSON & Form/Multipart Helpers ─────────────────────────────────────── */

static void
route_api_json(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;
    SummaJsonResult     parsed;
    SummaHttpJsonStatus jst = summa_http_request_parse_json(req, nullptr, &parsed);
    if (jst != SUMMA_HTTP_JSON_OK) {
        summa_http_response_set_json_error(resp, summa_http_json_status_http_code(jst, req), parsed.error.message);
        summa_json_free(&parsed.value);
        return;
    }
    const SummaJsonValue* name = summa_json_object_get(&parsed.value, "name");
    const SummaJsonValue* n    = summa_json_object_get(&parsed.value, "n");

    SummaJsonValue out = summa_json_object();
    summa_json_object_set(&out, "method", summa_json_string(req->method ? req->method : ""));
    if (name && name->type == SUMMA_JSON_STRING)
        summa_json_object_set(&out, "echo_name", summa_json_string_n(name->as.string.data, name->as.string.len));
    if (n && n->type == SUMMA_JSON_NUMBER)
        summa_json_object_set(&out, "doubled", summa_json_number(n->as.number * 2.0));

    resp->status = 200;
    summa_http_response_set_json(resp, &out);
    summa_json_free(&out);
    summa_json_free(&parsed.value);
}

static void
route_api_form(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;
    SummaHttpFormParams fp;
    summa_http_form_params_init(&fp);
    if (!summa_http_request_form_params(req, 64u, &fp)) {
        resp->status = 400;
        summa_http_form_params_free(&fp);
        return;
    }
    const char* user = summa_http_form_get(&fp, "user");
    const char* note = summa_http_form_get(&fp, "note");
    char        out[256];
    int         n = snprintf(out, sizeof(out), "user=%s|note=%s", user ? user : "", note ? note : "");
    resp->status  = 200;
    summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
    summa_http_form_params_free(&fp);
}

static void
route_api_multipart(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;
    SummaHttpMultipartForm mf;
    summa_http_multipart_form_init(&mf);
    SummaHttpMultipartStatus st = summa_http_request_multipart(req, nullptr, &mf);
    if (st != SUMMA_HTTP_MULTIPART_OK) {
        resp->status = 400;
        summa_http_multipart_form_free(&mf);
        return;
    }
    const SummaHttpMultipartPart* title = summa_http_multipart_find(&mf, "title");
    const SummaHttpMultipartPart* blob  = summa_http_multipart_find(&mf, "blob");
    if (!title || !blob) {
        resp->status = 400;
        summa_http_multipart_form_free(&mf);
        return;
    }
    resp->status = 200;
    summa_http_response_set_header(resp, "X-Part-Title", title->data ? title->data : "");
    summa_http_response_set_header(resp, "X-Part-Filename", blob->filename ? blob->filename : "");
    summa_http_response_set_header(resp, "X-Part-CT", blob->content_type ? blob->content_type : "");
    summa_http_response_set_body(resp, blob->data, blob->data_len);
    summa_http_multipart_form_free(&mf);
}

void test_http_client_json_form_and_multipart(void) {
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/api/json", route_api_json, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_query(router, "/api/query", route_api_json, nullptr, "application/json"));
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/api/form", route_api_form, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/api/upload", route_api_multipart, nullptr));

        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.handler               = summa_http_router_handler;
        scfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            char     url[128];

            /* 1. post_json + response_parse_json */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/api/json", (unsigned)port);
            SCOPED_JSON_OBJ(jreq)
            SCOPED_CLI_RESP(resp)
            SCOPED_JSON_RES(jres) {
                SUMMA_TEST_ASSERT(summa_json_object_set(jreq, "name", summa_json_string("summa")));
                SUMMA_TEST_ASSERT(summa_json_object_set(jreq, "n", summa_json_number(21.0)));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_post_json(url, jreq, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_response_parse_json(resp, nullptr, jres));
                const SummaJsonValue* m = summa_json_object_get(&jres->value, "method");
                const SummaJsonValue* e = summa_json_object_get(&jres->value, "echo_name");
                const SummaJsonValue* d = summa_json_object_get(&jres->value, "doubled");
                SUMMA_TEST_ASSERT_NOT_NULL(m);
                SUMMA_TEST_ASSERT_NOT_NULL(e);
                SUMMA_TEST_ASSERT_NOT_NULL(d);
                SUMMA_TEST_ASSERT_EQ_STR("POST", m->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("summa", e->as.string.data);
                SUMMA_TEST_ASSERT_EQ(42.0, d->as.number);
            }

            /* 2. query_json + response_parse_json */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/api/query", (unsigned)port);
            SCOPED_JSON_OBJ(jreq)
            SCOPED_CLI_RESP(resp)
            SCOPED_JSON_RES(jres) {
                SUMMA_TEST_ASSERT(summa_json_object_set(jreq, "name", summa_json_string("rfc10008")));
                SUMMA_TEST_ASSERT(summa_json_object_set(jreq, "n", summa_json_number(5.0)));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_query_json(url, jreq, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_response_parse_json(resp, nullptr, jres));
                const SummaJsonValue* m = summa_json_object_get(&jres->value, "method");
                const SummaJsonValue* e = summa_json_object_get(&jres->value, "echo_name");
                const SummaJsonValue* d = summa_json_object_get(&jres->value, "doubled");
                SUMMA_TEST_ASSERT_NOT_NULL(m);
                SUMMA_TEST_ASSERT_NOT_NULL(e);
                SUMMA_TEST_ASSERT_NOT_NULL(d);
                SUMMA_TEST_ASSERT_EQ_STR("QUERY", m->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("rfc10008", e->as.string.data);
                SUMMA_TEST_ASSERT_EQ(10.0, d->as.number);
            }

            /* 3. post_form with special chars requiring percent-encoding */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/api/form", (unsigned)port);
            SummaHttpFormField fields[2] = {
                {.name = "user", .name_len = 4u, .value = "alice & bob", .value_len = 11u},
                {.name = "note", .name_len = 4u, .value = "a=b+c/100%", .value_len = 10u},
            };
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post_form(url, fields, 2u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("user=alice & bob|note=a=b+c/100%", resp->body);
            }

            /* 4. post_multipart with text field + binary payload containing embedded NULs */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/api/upload", (unsigned)port);
            uint8_t binary_blob[256];
            for (size_t i = 0u; i < sizeof(binary_blob); ++i)
                binary_blob[i] = (uint8_t)i; /* includes 0x00, \r, \n, 0xFF */

            SummaHttpMultipartPart parts[2] = {
                {
                    .name     = "title",
                    .data     = "binary-test",
                    .data_len = 11u,
                },
                {
                    .name         = "blob",
                    .filename     = "raw.bin",
                    .content_type = "application/octet-stream",
                    .data         = (char*)binary_blob,
                    .data_len     = sizeof(binary_blob),
                },
            };
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                     summa_http_client_post_multipart(url, parts, 2u, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("binary-test", summa_http_client_response_header(resp, "x-part-title"));
                SUMMA_TEST_ASSERT_EQ_STR("raw.bin", summa_http_client_response_header(resp, "x-part-filename"));
                SUMMA_TEST_ASSERT_EQ_STR("application/octet-stream",
                                         summa_http_client_response_header(resp, "x-part-ct"));
                SUMMA_TEST_ASSERT_EQ(sizeof(binary_blob), resp->body_len);
                SUMMA_TEST_ASSERT(memcmp(resp->body, binary_blob, sizeof(binary_blob)) == 0);
            }

            summa_http_server_stop(srv);
        }
    }
}

/* ── 7. SSE Client Loopback (SummaHttpSseWriter & SummaHttpSseHub) ────────── */

typedef struct SseWriterSrvState {
    atomic_int connect_count;
    char       seen_last_id[64];
} SseWriterSrvState;

static void
sse_writer_stream_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)resp;
    (void)wid;
    (void)tls;
    SseWriterSrvState* st  = userdata;
    int                num = atomic_fetch_add(&st->connect_count, 1) + 1;

    SummaHttpSseWriter w;
    if (!summa_http_sse_begin(&w, conn, nullptr, 0u))
        return;

    if (num == 1) {
        (void)summa_http_sse_send_comment(&w, "welcome");
        (void)summa_http_sse_send(&w, "update", "line1\nline2\nline3", "ev-1", 35);
        /* Close connection immediately to force client reconnect with Last-Event-ID + retry: 35 */
        summa_http_sse_close(&w);
        return;
    }

    const char* lid = summa_http_sse_last_event_id(conn->req);
    snprintf(st->seen_last_id, sizeof(st->seen_last_id), "%.63s", lid ? lid : "");
    (void)summa_http_sse_send(&w, "message", "resumed-ok", "ev-2", -1);
    (void)summa_http_sse_send(&w, "done", "stop-now", "ev-3", -1);
    /* Wait briefly for client to unsubscribe cleanly */
    (void)summa_http_sse_wait(&w, 500);
    summa_http_sse_close(&w);
}

typedef struct SseClientCollect {
    int        open_count;
    int        comment_count;
    char       last_comment[64];
    int        event_count;
    char       ev_types[4][32];
    char       ev_data[4][64];
    char       ev_ids[4][32];
    int64_t    ev_retry[4];
    int        stop_on_event_num; /* >0 => return false when event_count reaches this */
    atomic_int atomic_events;
} SseClientCollect;

static void sse_cb_open(int status, const SummaHttpHeader* headers, size_t header_count, void* raw) {
    (void)headers;
    (void)header_count;
    SseClientCollect* c = raw;
    if (status == 200)
        c->open_count++;
}

static void sse_cb_comment(const char* comment, size_t len, void* raw) {
    SseClientCollect* c = raw;
    c->comment_count++;
    snprintf(c->last_comment, sizeof(c->last_comment), "%.*s", (int)(len < 63u ? len : 63u), comment);
}

static bool sse_cb_event(const SummaHttpSseEvent* ev, void* raw) {
    SseClientCollect* c = raw;
    int               i = c->event_count;
    if (i < 4) {
        snprintf(c->ev_types[i], sizeof(c->ev_types[i]), "%.31s", ev->event);
        snprintf(c->ev_data[i], sizeof(c->ev_data[i]), "%.63s", ev->data);
        snprintf(c->ev_ids[i], sizeof(c->ev_ids[i]), "%.31s", ev->last_event_id);
        c->ev_retry[i] = ev->retry_ms;
    }
    c->event_count++;
    atomic_fetch_add(&c->atomic_events, 1);
    if (c->stop_on_event_num > 0 && c->event_count >= c->stop_on_event_num)
        return false;
    return true;
}

static void
sse_hub_stream_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)resp;
    (void)wid;
    (void)tls;
    SummaHttpSseHub* hub = userdata;
    (void)summa_http_sse_hub_accept(hub, conn, nullptr, 0u);
}

typedef struct SseHubThreadArgs {
    SummaHttpClientSseConfig cfg;
    SummaHttpClientError     result;
} SseHubThreadArgs;

static SUMMA_TEST_THREAD_RESULT sse_hub_client_thread(void* raw) {
    SseHubThreadArgs* a = raw;
    a->result           = summa_http_client_sse_connect(&a->cfg);
    return SUMMA_TEST_THREAD_DONE;
}

void test_http_client_sse_loopback(void) {
    /* Part A: Direct SummaHttpSseWriter — multi-line events, retry backoff, Last-Event-ID reconnect, clean unsubscribe
     */
    SseWriterSrvState     wst  = {0};
    SummaHttpServerConfig scfg = summa_http_server_config_default();
    scfg.port                  = 0u;
    scfg.thread_count          = 2u;
    scfg.stream_handler        = sse_writer_stream_handler;
    scfg.handler_userdata      = &wst;

    SCOPED_HTTP_SRV(srv, &scfg) {
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        char     url[128];
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/events", (unsigned)port);

        SseClientCollect         col    = {.stop_on_event_num = 3};
        SummaHttpClientSseConfig ssecfg = {
            .url              = url,
            .read_timeout_ms  = 2000,
            .max_reconnects   = 2,
            .default_retry_ms = 3000, /* server sends retry: 35 which must override this */
            .on_event         = sse_cb_event,
            .on_comment       = sse_cb_comment,
            .on_open          = sse_cb_open,
            .userdata         = &col,
        };

        uint64_t t0 = test_now_ms();
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_sse_connect(&ssecfg));
        uint64_t elapsed = test_now_ms() - t0;

        SUMMA_TEST_ASSERT(elapsed >= 25u);
        SUMMA_TEST_ASSERT(elapsed < 1500u);
        SUMMA_TEST_ASSERT_EQ_INT(2, atomic_load(&wst.connect_count));
        SUMMA_TEST_ASSERT_EQ_STR("ev-1", wst.seen_last_id);
        SUMMA_TEST_ASSERT_EQ_INT(2, col.open_count);
        SUMMA_TEST_ASSERT_EQ_INT(1, col.comment_count);
        SUMMA_TEST_ASSERT_EQ_STR("welcome", col.last_comment);
        SUMMA_TEST_ASSERT_EQ_INT(3, col.event_count);

        SUMMA_TEST_ASSERT_EQ_STR("update", col.ev_types[0]);
        SUMMA_TEST_ASSERT_EQ_STR("line1\nline2\nline3", col.ev_data[0]);
        SUMMA_TEST_ASSERT_EQ_STR("ev-1", col.ev_ids[0]);
        SUMMA_TEST_ASSERT_EQ((int64_t)35, col.ev_retry[0]);

        SUMMA_TEST_ASSERT_EQ_STR("message", col.ev_types[1]);
        SUMMA_TEST_ASSERT_EQ_STR("resumed-ok", col.ev_data[1]);
        SUMMA_TEST_ASSERT_EQ_STR("ev-2", col.ev_ids[1]);

        SUMMA_TEST_ASSERT_EQ_STR("done", col.ev_types[2]);
        SUMMA_TEST_ASSERT_EQ_STR("stop-now", col.ev_data[2]);
        SUMMA_TEST_ASSERT_EQ_STR("ev-3", col.ev_ids[2]);

        summa_http_server_stop(srv);
    }

    /* Part B: SummaHttpSseHub broadcast + cooperative cancellation */
    SummaHttpSseHubConfig hcfg = summa_http_sse_hub_config_default();
    SCOPED_SSE_HUB(hub, &hcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(hub);
        SummaHttpServerConfig hscfg = summa_http_server_config_default();
        hscfg.port                  = 0u;
        hscfg.thread_count          = 2u;
        hscfg.stream_handler        = sse_hub_stream_handler;
        hscfg.handler_userdata      = hub;

        SCOPED_HTTP_SRV(srv, &hscfg) {
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            char     url[128];
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/hub", (unsigned)port);

            atomic_bool      cancel = false;
            SseClientCollect col    = {0};
            SseHubThreadArgs targs  = {
                .cfg =
                    {
                        .url             = url,
                        .read_timeout_ms = 0, /* wait indefinitely, checking cancel */
                        .max_reconnects  = 0,
                        .cancel          = &cancel,
                        .on_event        = sse_cb_event,
                        .on_open         = sse_cb_open,
                        .userdata        = &col,
                    },
                .result = SUMMA_HTTP_CLIENT_OK,
            };

            summa_test_thread_t th;
            summa_test_thread_start(&th, sse_hub_client_thread, &targs);

            /* Wait until hub sees the connected client */
            for (int w = 0; w < 200 && summa_http_sse_hub_client_count(hub) < 1u; ++w)
                test_sleep_ms(10);
            SUMMA_TEST_ASSERT_EQ(1u, summa_http_sse_hub_client_count(hub));

            SUMMA_TEST_ASSERT_EQ(1u, summa_http_sse_hub_broadcast(hub, "alert", "hub-msg\nsecond-line", "h-1", -1));

            for (int w = 0; w < 200 && atomic_load(&col.atomic_events) < 1; ++w)
                test_sleep_ms(10);
            SUMMA_TEST_ASSERT_EQ_INT(1, atomic_load(&col.atomic_events));

            /* Cancel SSE client cleanly */
            atomic_store(&cancel, true);
            summa_test_thread_join(&th);

            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_CANCELLED, targs.result);
            SUMMA_TEST_ASSERT_EQ_STR("alert", col.ev_types[0]);
            SUMMA_TEST_ASSERT_EQ_STR("hub-msg\nsecond-line", col.ev_data[0]);
            SUMMA_TEST_ASSERT_EQ_STR("h-1", col.ev_ids[0]);

            summa_http_sse_hub_stop(hub);
            summa_http_server_stop(srv);
        }
    }
}

/* ── 8. WebSocket Client Loopback (SummaHttpWsHub) ────────────────────────── */

typedef struct WsServerCtx {
    SummaHttpWsHub* hub;
    atomic_int      pong_count;
    char            last_pong[32];
} WsServerCtx;

static void
ws_srv_on_message(SummaHttpWsSession* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* userdata) {
    (void)userdata;
    if (opcode == SUMMA_HTTP_WS_OPCODE_TEXT) {
        if (len == 12u && memcmp(data, "trigger-ping", 12u) == 0) {
            (void)summa_http_ws_send_ping(ws, (const uint8_t*)"hb42", 4u);
            (void)summa_http_ws_send_text(ws, "after-ping", 10u);
            return;
        }
        if (len == 13u && memcmp(data, "trigger-close", 13u) == 0) {
            (void)summa_http_ws_close(ws, SUMMA_HTTP_WS_CLOSE_NORMAL, "server-bye");
            return;
        }
        (void)summa_http_ws_send_text(ws, (const char*)data, len);
    } else if (opcode == SUMMA_HTTP_WS_OPCODE_BINARY) {
        (void)summa_http_ws_send_binary(ws, data, len);
    }
}

static void ws_srv_on_pong(SummaHttpWsSession* ws, const uint8_t* data, size_t len, void* userdata) {
    (void)ws;
    WsServerCtx* ctx = userdata;
    snprintf(ctx->last_pong, sizeof(ctx->last_pong), "%.*s", (int)(len < 31u ? len : 31u), (const char*)data);
    atomic_fetch_add(&ctx->pong_count, 1);
}

static void
ws_stream_upgrade_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    WsServerCtx*             ctx       = userdata;
    static const char* const PROTOS[2] = {"chat.v2", "chat.v1"};
    SummaHttpWsUpgradeOpts   opts      = {
        .protocols      = PROTOS,
        .protocol_count = 2u,
        .callbacks =
            {
                .on_message = ws_srv_on_message,
                .on_pong    = ws_srv_on_pong,
                .userdata   = ctx,
            },
    };
    if (!summa_http_ws_hub_upgrade(ctx->hub, conn, &opts))
        resp->status = 400;
}

typedef struct WsRunCollect {
    int      text_count;
    char     last_text[64];
    int      bin_count;
    uint8_t  last_bin[16];
    size_t   last_bin_len;
    int      ping_count;
    char     last_ping[32];
    int      close_count;
    uint16_t close_code;
    char     close_reason[32];
} WsRunCollect;

static void
ws_cli_on_message(SummaHttpClientWs* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* raw) {
    WsRunCollect* c = raw;
    if (opcode == SUMMA_HTTP_WS_OPCODE_TEXT) {
        c->text_count++;
        snprintf(c->last_text, sizeof(c->last_text), "%.*s", (int)(len < 63u ? len : 63u), (const char*)data);
        if (strcmp(c->last_text, "run-hello") == 0) {
            static const uint8_t BIN[4] = {0xDEu, 0x00u, 0xADu, 0xBEu};
            (void)summa_http_client_ws_send_binary(ws, BIN, sizeof(BIN));
        } else if (strcmp(c->last_text, "after-ping") == 0) {
            (void)summa_http_client_ws_send_text(ws, "trigger-close", 13u);
        }
    } else if (opcode == SUMMA_HTTP_WS_OPCODE_BINARY) {
        c->bin_count++;
        size_t cp       = len < sizeof(c->last_bin) ? len : sizeof(c->last_bin);
        c->last_bin_len = len;
        memcpy(c->last_bin, data, cp);
        (void)summa_http_client_ws_send_text(ws, "trigger-ping", 12u);
    }
}

static void ws_cli_on_ping(SummaHttpClientWs* ws, const uint8_t* data, size_t len, void* raw) {
    (void)ws;
    WsRunCollect* c = raw;
    c->ping_count++;
    snprintf(c->last_ping, sizeof(c->last_ping), "%.*s", (int)(len < 31u ? len : 31u), (const char*)data);
}

static void ws_cli_on_close(SummaHttpClientWs* ws, uint16_t code, const char* reason, size_t reason_len, void* raw) {
    (void)ws;
    WsRunCollect* c = raw;
    c->close_count++;
    c->close_code = code;
    snprintf(c->close_reason, sizeof(c->close_reason), "%.*s", (int)(reason_len < 31u ? reason_len : 31u), reason);
}

void test_http_client_websocket_loopback(void) {
    SummaHttpWsHubConfig whcfg = summa_http_ws_hub_config_default();
    whcfg.poll_timeout_ms      = 20;

    SCOPED_WS_HUB(hub, &whcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(hub);
        SUMMA_TEST_ASSERT(summa_http_ws_hub_start(hub));

        WsServerCtx           sctx = {.hub = hub};
        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.stream_handler        = ws_stream_upgrade_handler;
        scfg.handler_userdata      = &sctx;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            char     url[128];
            snprintf(url, sizeof(url), "ws://127.0.0.1:%u/ws", (unsigned)port);

            /* Part A: Imperative recv + subprotocol negotiation + fragmented frames + auto pong + close handshake */
            static const char* const CLI_PROTOS[2] = {"chat.v1", "chat.v2"};
            SummaHttpClientWsConfig  wcfg          = summa_http_client_ws_config_default();
            wcfg.url                               = url;
            wcfg.protocols                         = CLI_PROTOS;
            wcfg.protocol_count                    = 2u;
            wcfg.read_timeout_ms                   = 2000;

            SummaHttpClientWs* raw_ws = nullptr;
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_connect(&wcfg, &raw_ws));
            SCOPED_WS_CONN(ws, raw_ws) {
                SUMMA_TEST_ASSERT_NOT_NULL(ws);
                SUMMA_TEST_ASSERT(summa_http_client_ws_is_open(ws));
                /* Server prefers chat.v2 over chat.v1 */
                SUMMA_TEST_ASSERT_NOT_NULL(summa_http_client_ws_protocol(ws));
                SUMMA_TEST_ASSERT(strcmp(summa_http_client_ws_protocol(ws), "chat.v2") == 0 ||
                                  strcmp(summa_http_client_ws_protocol(ws), "chat.v1") == 0);

                /* 1. Single masked text frame */
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_text(ws, "hello-ws", 8u));
                SCOPED_WS_MSG(msg) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_recv(ws, 2000, msg));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, msg->kind);
                    SUMMA_TEST_ASSERT_EQ(8u, msg->len);
                    SUMMA_TEST_ASSERT_EQ_STR("hello-ws", (const char*)msg->data);
                }

                /* 2. Fragmented 3-frame text message */
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_frame(
                    ws, false, SUMMA_HTTP_WS_OPCODE_TEXT, (const uint8_t*)"part1-", 6u));
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_frame(
                    ws, false, SUMMA_HTTP_WS_OPCODE_CONT, (const uint8_t*)"part2-", 6u));
                SUMMA_TEST_ASSERT(
                    summa_http_client_ws_send_frame(ws, true, SUMMA_HTTP_WS_OPCODE_CONT, (const uint8_t*)"part3", 5u));
                SCOPED_WS_MSG(msg) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_recv(ws, 2000, msg));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, msg->kind);
                    SUMMA_TEST_ASSERT_EQ(17u, msg->len);
                    SUMMA_TEST_ASSERT_EQ_STR("part1-part2-part3", (const char*)msg->data);
                }

                /* 3. Fragmented 2-frame binary message (with NULs) */
                static const uint8_t BF1[3]  = {0x00u, 0x11u, 0x22u};
                static const uint8_t BF2[3]  = {0x33u, 0x00u, 0xFFu};
                static const uint8_t BEXP[6] = {0x00u, 0x11u, 0x22u, 0x33u, 0x00u, 0xFFu};
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_frame(ws, false, SUMMA_HTTP_WS_OPCODE_BINARY, BF1, 3u));
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_frame(ws, true, SUMMA_HTTP_WS_OPCODE_CONT, BF2, 3u));
                SCOPED_WS_MSG(msg) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_recv(ws, 2000, msg));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_BINARY, msg->kind);
                    SUMMA_TEST_ASSERT_EQ(6u, msg->len);
                    SUMMA_TEST_ASSERT(memcmp(msg->data, BEXP, 6u) == 0);
                }

                /* 4. Server PING -> client auto PONG + seamless delivery of subsequent text */
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_text(ws, "trigger-ping", 12u));
                SCOPED_WS_MSG(msg) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_recv(ws, 2000, msg));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, msg->kind);
                    SUMMA_TEST_ASSERT_EQ_STR("after-ping", (const char*)msg->data);
                }
                for (int w = 0; w < 100 && atomic_load(&sctx.pong_count) < 1; ++w)
                    test_sleep_ms(10);
                SUMMA_TEST_ASSERT_EQ_INT(1, atomic_load(&sctx.pong_count));
                SUMMA_TEST_ASSERT_EQ_STR("hb42", sctx.last_pong);

                /* 5. Client PING -> server PONG */
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_ping(ws, (const uint8_t*)"cp", 2u));
                SCOPED_WS_MSG(msg) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_recv(ws, 2000, msg));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_PONG, msg->kind);
                    SUMMA_TEST_ASSERT_EQ(2u, msg->len);
                    SUMMA_TEST_ASSERT_EQ_STR("cp", (const char*)msg->data);
                }

                /* 6. Client-initiated close handshake */
                SUMMA_TEST_ASSERT(summa_http_client_ws_close(ws, SUMMA_HTTP_WS_CLOSE_NORMAL, "bye-client"));
                SCOPED_WS_MSG(msg) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_recv(ws, 2000, msg));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_CLOSE, msg->kind);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_CLOSE_NORMAL, msg->close_code);
                }
                SUMMA_TEST_ASSERT(!summa_http_client_ws_is_open(ws));
            }

            /* Part B: Callback-driven summa_http_client_ws_run loop */
            SummaHttpClientWs* raw_ws2 = nullptr;
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_connect(&wcfg, &raw_ws2));
            SCOPED_WS_CONN(ws2, raw_ws2) {
                SUMMA_TEST_ASSERT_NOT_NULL(ws2);
                WsRunCollect               rcol = {0};
                SummaHttpClientWsCallbacks rcbs = {
                    .on_message = ws_cli_on_message,
                    .on_ping    = ws_cli_on_ping,
                    .on_close   = ws_cli_on_close,
                    .ctx        = &rcol,
                };
                SUMMA_TEST_ASSERT(summa_http_client_ws_send_text(ws2, "run-hello", 9u));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_ws_run(ws2, &rcbs, nullptr));

                SUMMA_TEST_ASSERT_EQ_INT(2, rcol.text_count);
                SUMMA_TEST_ASSERT_EQ_STR("after-ping", rcol.last_text);
                SUMMA_TEST_ASSERT_EQ_INT(1, rcol.bin_count);
                SUMMA_TEST_ASSERT_EQ(4u, rcol.last_bin_len);
                static const uint8_t EXP_BIN[4] = {0xDEu, 0x00u, 0xADu, 0xBEu};
                SUMMA_TEST_ASSERT(memcmp(rcol.last_bin, EXP_BIN, 4u) == 0);
                SUMMA_TEST_ASSERT_EQ_INT(1, rcol.ping_count);
                SUMMA_TEST_ASSERT_EQ_STR("hb42", rcol.last_ping);
                SUMMA_TEST_ASSERT_EQ_INT(1, rcol.close_count);
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_CLOSE_NORMAL, rcol.close_code);
                SUMMA_TEST_ASSERT_EQ_STR("server-bye", rcol.close_reason);
                SUMMA_TEST_ASSERT(!summa_http_client_ws_is_open(ws2));
            }

            summa_http_ws_hub_stop(hub);
            summa_http_server_stop(srv);
        }
    }
}

static void native_keepalive_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    char buf[256];
    int  n = snprintf(buf, sizeof(buf), "native:%s:%s", req->method ? req->method : "", req->path ? req->path : "");
    summa_http_response_set_body(resp, buf, n > 0 ? (size_t)n : 0u);
}

typedef struct NativePoolCallerArgs {
    SummaHttpClient* client;
    uint16_t         port;
    int              tid;
    int              count;
    bool             ok;
} NativePoolCallerArgs;

static SUMMA_TEST_THREAD_RESULT native_pool_caller_worker(void* raw) {
    NativePoolCallerArgs* a = raw;
    a->ok                   = true;
    for (int i = 0; i < a->count; ++i) {
        char url[128];
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/nat/%d/%d", (unsigned)a->port, a->tid, i);
        SummaHttpClientRequest req = summa_http_client_request_default();
        req.url                    = url;
        SCOPED_CLI_RESP(resp) {
            SummaHttpClientError st = summa_http_client_perform_pooled(a->client, &req, nullptr, nullptr, resp);
            char                 expected[64];
            snprintf(expected, sizeof(expected), "native:GET:/nat/%d/%d", a->tid, i);
            if (st != SUMMA_HTTP_CLIENT_OK || resp->status != 200 || !resp->body || strcmp(resp->body, expected) != 0)
                a->ok = false;
        }
        if (!a->ok)
            break;
    }
    return SUMMA_TEST_THREAD_DONE;
}

void test_http_client_native_server_keepalive_pool(void) {
    SummaHttpServerConfig scfg   = summa_http_server_config_default();
    scfg.port                    = 0u;
    scfg.thread_count            = 2u;
    scfg.keep_alive              = true;
    scfg.keep_alive_timeout_ms   = 5000;
    scfg.keep_alive_max_requests = 100u;
    scfg.handler                 = native_keepalive_handler;

    SCOPED_HTTP_SRV(srv, &scfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        SUMMA_TEST_ASSERT(port > 0u);

        SummaHttpClientConfig ccfg = summa_http_client_config_default();
        ccfg.thread_count          = 2u;
        ccfg.max_idle_per_host     = 2u;
        ccfg.disable_keepalive     = false;

        SCOPED_CLIENT(client, &ccfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(client);

            /* 1. 10 sequential pooled requests reuse 1 connection */
            for (int i = 0; i < 10; ++i) {
                char url[128];
                snprintf(url, sizeof(url), "http://127.0.0.1:%u/seq/%d", (unsigned)port, i);
                SummaHttpClientRequest req = summa_http_client_request_default();
                req.url                    = url;
                SCOPED_CLI_RESP(resp) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                         summa_http_client_perform_pooled(client, &req, nullptr, nullptr, resp));
                    SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                    char expected[64];
                    snprintf(expected, sizeof(expected), "native:GET:/seq/%d", i);
                    SUMMA_TEST_ASSERT_EQ_STR(expected, resp->body);
                }
            }

            /* 2. 10 concurrent pooled requests across 2 caller threads */
            summa_test_thread_t  callers[2];
            NativePoolCallerArgs args[2] = {
                {.client = client, .port = port, .tid = 0, .count = 5, .ok = false},
                {.client = client, .port = port, .tid = 1, .count = 5, .ok = false},
            };
            for (int t = 0; t < 2; ++t)
                summa_test_thread_start(&callers[t], native_pool_caller_worker, &args[t]);
            for (int t = 0; t < 2; ++t) {
                summa_test_thread_join(&callers[t]);
                SUMMA_TEST_ASSERT(args[t].ok);
            }
            summa_http_client_wait_all(client);
        } /* client destroyed first, closing idle keep-alive sockets */

        summa_http_server_stop(srv);
        SummaHttpServerStats st = summa_http_server_stats(srv);
        SUMMA_TEST_ASSERT(st.connections_accepted >= 1ULL);
        SUMMA_TEST_ASSERT(st.connections_accepted <= 4ULL);
        SUMMA_TEST_ASSERT_EQ(20ULL, st.requests_handled);
        SUMMA_TEST_ASSERT(st.keep_alive_reuses >= 16ULL);
        SUMMA_TEST_ASSERT_EQ(0ULL, st.bad_requests);
    }
}

/* ── Compression & Transparent Decompression Test ─────────────────────────── */

static const char* cli_comp_payload(void) {
    static char buf[1200];
    static bool init = false;
    if (!init) {
        static const char PAT[] = "{\"summa\":\"http-compression-test-payload\"}\n";
        for (size_t i = 0u; i < sizeof(buf) - 1u; ++i)
            buf[i] = PAT[i % (sizeof(PAT) - 1u)];
        buf[sizeof(buf) - 1u] = '\0';
        init                  = true;
    }
    return buf;
}

static void
comp_route_text(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    const char* payload = cli_comp_payload();
    resp->status        = 200;
    summa_http_response_set_header(resp, "Content-Type", "application/json");
    summa_http_response_set_body(resp, payload, strlen(payload));
}

static void
comp_route_raw_deflate(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    const char* payload = cli_comp_payload();
    SCOPED_DEFLATE_RES(dr, summa_deflate_compress((const uint8_t*)payload, strlen(payload), nullptr)) {
        resp->status = 200;
        summa_http_response_set_header(resp, "Content-Type", "application/json");
        summa_http_response_set_header(resp, "Content-Encoding", "deflate");
        summa_http_response_set_body(resp, (const char*)dr.data, dr.len);
    }
}

static void
comp_route_stacked(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    const char* payload = cli_comp_payload();
    SCOPED_DEFLATE_RES(inner, summa_zlib_compress((const uint8_t*)payload, strlen(payload), nullptr)) {
        SCOPED_DEFLATE_RES(outer, summa_gzip_compress(inner.data, inner.len, nullptr)) {
            resp->status = 200;
            summa_http_response_set_header(resp, "Content-Type", "application/json");
            summa_http_response_set_header(resp, "Content-Encoding", "deflate, gzip");
            summa_http_response_set_body(resp, (const char*)outer.data, outer.len);
        }
    }
}

static void
comp_route_corrupt(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_header(resp, "Content-Encoding", "gzip");
    summa_http_response_set_body_cstr(resp, "this-is-not-valid-gzip-stream");
}

static void
comp_route_bomb(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    typedef uint8_t* ScopedBytes;
    SUMMA_TEST_SCOPED_VALUE(ScopedBytes, big, calloc(128u * 1024u, 1u), free) {
        if (big) {
            memset(big, 'A', 128u * 1024u);
            SCOPED_DEFLATE_RES(gz, summa_gzip_compress(big, 128u * 1024u, nullptr)) {
                resp->status = 200;
                summa_http_response_set_header(resp, "Content-Type", "text/plain");
                summa_http_response_set_header(resp, "Content-Encoding", "gzip");
                summa_http_response_set_body(resp, (const char*)gz.data, gz.len);
            }
        }
    }
}

static void
comp_route_unknown_enc(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "application/octet-stream");
    summa_http_response_set_header(resp, "Content-Encoding", "br");
    summa_http_response_set_body_cstr(resp, "raw-br-bytes");
}

static void
comp_route_echo_ae(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;
    const char* ae = summa_http_request_header(req, "accept-encoding");
    resp->status   = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, ae ? ae : "");
}

static void comp_route_head_encoded(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_header(resp, "Content-Encoding", "gzip");
    summa_http_response_set_header(resp, "Content-Length", "100");
    summa_http_response_set_body_cstr(resp, "");
}

void test_http_client_compression(void) {
    const char* expected     = cli_comp_payload();
    size_t      expected_len = strlen(expected);

    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT_NOT_NULL(r);
        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_router_compress_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/text", comp_route_text, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/raw-deflate", comp_route_raw_deflate, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/stacked", comp_route_stacked, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/corrupt", comp_route_corrupt, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/bomb", comp_route_bomb, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/unknown-enc", comp_route_unknown_enc, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/echo-ae", comp_route_echo_ae, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_head(r, "/head-encoded", comp_route_head_encoded, nullptr));

        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.keep_alive            = true;
        scfg.handler               = summa_http_router_handler;
        scfg.handler_userdata      = r;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            char url[160];

            /* 1. Default one-shot GET auto-sends Accept-Encoding and decompresses gzip */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/text", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ_STR("gzip", summa_http_client_response_header(resp, "Content-Encoding"));
                SUMMA_TEST_ASSERT_EQ_STR("Accept-Encoding", summa_http_client_response_header(resp, "Vary"));
                SUMMA_TEST_ASSERT_EQ(expected_len, resp->body_len);
                SUMMA_TEST_ASSERT_EQ_STR(expected, resp->body);
            }

            /* 2. Explicit Accept-Encoding: deflate negotiates zlib deflate and decompresses */
            const SummaHttpHeader deflate_hdr[] = {{"Accept-Encoding", "deflate"}};
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, deflate_hdr, 1u, resp));
                SUMMA_TEST_ASSERT_EQ_STR("deflate", summa_http_client_response_header(resp, "Content-Encoding"));
                SUMMA_TEST_ASSERT_EQ(expected_len, resp->body_len);
                SUMMA_TEST_ASSERT_EQ_STR(expected, resp->body);
            }

            /* 3. req.disable_auto_decompress skips auto header and skips decompression */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/echo-ae", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SummaHttpClientRequest req = summa_http_client_request_default();
                req.url                    = url;
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_STR("gzip, deflate", resp->body);
            }
            SCOPED_CLI_RESP(resp) {
                SummaHttpClientRequest req  = summa_http_client_request_default();
                req.url                     = url;
                req.disable_auto_decompress = true;
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ(0u, resp->body_len);
            }
            /* Range request must NOT inject Accept-Encoding */
            SCOPED_CLI_RESP(resp) {
                const SummaHttpHeader range_hdr[] = {{"Range", "bytes=0-10"}};
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, range_hdr, 1u, resp));
                SUMMA_TEST_ASSERT_EQ(0u, resp->body_len);
            }

            snprintf(url, sizeof(url), "http://127.0.0.1:%u/text", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                const SummaHttpHeader  gz_hdr[] = {{"Accept-Encoding", "gzip"}};
                SummaHttpClientRequest req      = summa_http_client_request_default();
                req.url                         = url;
                req.headers                     = gz_hdr;
                req.header_count                = 1u;
                req.disable_auto_decompress     = true;
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_STR("gzip", summa_http_client_response_header(resp, "Content-Encoding"));
                SUMMA_TEST_ASSERT(resp->body_len < expected_len);
                SUMMA_TEST_ASSERT_EQ(0x1fu, (uint8_t)resp->body[0]);
                SUMMA_TEST_ASSERT_EQ(0x8bu, (uint8_t)resp->body[1]);
                SCOPED_DEFLATE_RES(dec, summa_gzip_decompress((const uint8_t*)resp->body, resp->body_len, nullptr)) {
                    SUMMA_TEST_ASSERT_EQ_INT(SUMMA_DEFLATE_OK, dec.error);
                    SUMMA_TEST_ASSERT_EQ(expected_len, dec.len);
                    SUMMA_TEST_ASSERT(memcmp(dec.data, expected, dec.len) == 0);
                }
            }

            /* 4. Raw DEFLATE fallback (RFC 1951 without zlib wrapper) */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/raw-deflate", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_STR("deflate", summa_http_client_response_header(resp, "Content-Encoding"));
                SUMMA_TEST_ASSERT_EQ(expected_len, resp->body_len);
                SUMMA_TEST_ASSERT_EQ_STR(expected, resp->body);
            }

            /* 5. Stacked multi-encoding (deflate, gzip) decoded in reverse order */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/stacked", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_STR("deflate, gzip", summa_http_client_response_header(resp, "Content-Encoding"));
                SUMMA_TEST_ASSERT_EQ(expected_len, resp->body_len);
                SUMMA_TEST_ASSERT_EQ_STR(expected, resp->body);
            }

            /* 6. Corrupt compressed payload returns SUMMA_HTTP_CLIENT_ERR_DECOMPRESS */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/corrupt", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_DECOMPRESS, summa_http_client_get(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_NULL(resp->body);
            }

            /* 7. Zip-bomb protection enforces max_response_body_bytes on decoded stream */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/bomb", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SummaHttpClientRequest req  = summa_http_client_request_default();
                req.url                     = url;
                req.max_response_body_bytes = 4096u;
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE,
                                     summa_http_client_perform(&req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_NULL(resp->body);
            }

            /* 8. Unknown Content-Encoding stays untouched on caller */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/unknown-enc", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_get(url, nullptr, 0u, resp));
                SUMMA_TEST_ASSERT_EQ_STR("br", summa_http_client_response_header(resp, "Content-Encoding"));
                SUMMA_TEST_ASSERT_EQ_STR("raw-br-bytes", resp->body);
            }

            /* 9. HEAD with Content-Encoding + non-zero Content-Length leaves body empty */
            snprintf(url, sizeof(url), "http://127.0.0.1:%u/head-encoded", (unsigned)port);
            SCOPED_CLI_RESP(resp) {
                SummaHttpClientRequest req = summa_http_client_request_default();
                req.method                 = "HEAD";
                req.url                    = url;
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK, summa_http_client_perform(&req, nullptr, nullptr, resp));
                SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
                SUMMA_TEST_ASSERT_EQ(0u, resp->body_len);
            }

            /* 10. Pooled keep-alive client decompresses across reused sockets + honors cfg.disable_auto_decompress */
            SummaHttpClientConfig pool_on = summa_http_client_config_default();
            pool_on.thread_count          = 2u;
            SCOPED_CLIENT(c_on, &pool_on) {
                SUMMA_TEST_ASSERT_NOT_NULL(c_on);
                for (int i = 0; i < 4; ++i) {
                    snprintf(
                        url, sizeof(url), "http://127.0.0.1:%u/%s", (unsigned)port, (i % 2 == 0) ? "text" : "stacked");
                    SummaHttpClientRequest req = summa_http_client_request_default();
                    req.url                    = url;
                    SCOPED_CLI_RESP(resp) {
                        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                             summa_http_client_perform_pooled(c_on, &req, nullptr, nullptr, resp));
                        SUMMA_TEST_ASSERT_EQ(expected_len, resp->body_len);
                        SUMMA_TEST_ASSERT_EQ_STR(expected, resp->body);
                    }
                }
            }

            SummaHttpClientConfig pool_off   = summa_http_client_config_default();
            pool_off.thread_count            = 1u;
            pool_off.disable_auto_decompress = true;
            SCOPED_CLIENT(c_off, &pool_off) {
                SUMMA_TEST_ASSERT_NOT_NULL(c_off);
                snprintf(url, sizeof(url), "http://127.0.0.1:%u/text", (unsigned)port);
                const SummaHttpHeader  gz_hdr[] = {{"Accept-Encoding", "gzip"}};
                SummaHttpClientRequest req      = summa_http_client_request_default();
                req.url                         = url;
                req.headers                     = gz_hdr;
                req.header_count                = 1u;
                SCOPED_CLI_RESP(resp) {
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_CLIENT_OK,
                                         summa_http_client_perform_pooled(c_off, &req, nullptr, nullptr, resp));
                    SUMMA_TEST_ASSERT_EQ(0x1fu, (uint8_t)resp->body[0]);
                    SUMMA_TEST_ASSERT(resp->body_len < expected_len);
                }
            }

            summa_http_server_stop(srv);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_client", argc, argv);
    SUMMA_TEST_RUN(test_http_client_url_parse_and_resolve);
    SUMMA_TEST_RUN(test_http_client_pluggable_transport_mock);
    SUMMA_TEST_RUN(test_http_client_oneshot_methods_and_query);
    SUMMA_TEST_RUN(test_http_client_redirects_expect100_and_chunked);
    SUMMA_TEST_RUN(test_http_client_streaming_large_and_abort);
    SUMMA_TEST_RUN(test_http_client_pooled_threaded_keepalive_cancel_cookies);
    SUMMA_TEST_RUN(test_http_client_json_form_and_multipart);
    SUMMA_TEST_RUN(test_http_client_sse_loopback);
    SUMMA_TEST_RUN(test_http_client_websocket_loopback);
    SUMMA_TEST_RUN(test_http_client_native_server_keepalive_pool);
    SUMMA_TEST_RUN(test_http_client_compression);
    return summa_test_end();
}
