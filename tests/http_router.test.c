#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_router.h>
#include <summa/http/http_router.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* ── Scoped Test Helpers ──────────────────────────────────────────────────── */

typedef SummaHttpRouter* ScopedRouter;

static void destroy_scoped_router(ScopedRouter r) {
    summa_http_router_destroy(r);
}

#define SCOPED_ROUTER(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedRouter, var, summa_http_router_create(), destroy_scoped_router)

typedef SummaHttpServer* ScopedHttpSrv;

static void destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}

#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

typedef SummaSchemeEnvironment ScopedScmEnv;

static void destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_http_scheme_shutdown_all();
}

#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_req(SummaHttpRequest* r) {
    summa_http_request_free(r);
    free(r);
}

static SummaHttpRequest* alloc_http_req(void) {
    SummaHttpRequest* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_request_init(r);
    return r;
}

typedef SummaHttpRequest* ScopedHttpReq;
#define SCOPED_HTTP_REQ(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpReq, var, alloc_http_req(), destroy_scoped_req)

static void destroy_scoped_resp(SummaHttpResponse* r) {
    summa_http_response_free(r);
    free(r);
}

static SummaHttpResponse* alloc_http_resp(void) {
    SummaHttpResponse* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_response_init(r);
    return r;
}

typedef SummaHttpResponse* ScopedHttpResp;
#define SCOPED_HTTP_RESP(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpResp, var, alloc_http_resp(), destroy_scoped_resp)

static void destroy_scoped_deflate_res(SummaDeflateResult r) {
    summa_deflate_result_free(&r);
}
#define SCOPED_DEFLATE_RES(var, expr) \
    SUMMA_TEST_SCOPED_VALUE(SummaDeflateResult, var, (expr), destroy_scoped_deflate_res)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

static const char* resp_header(const SummaHttpResponse* resp, const char* name) {
    if (!resp || !name)
        return nullptr;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (resp->headers[i].name && summa_http_router__eq_ci(resp->headers[i].name, name))
            return resp->headers[i].value;
    }
    return nullptr;
}

static bool dispatch_raw(const SummaHttpRouter* r, const char* raw_http, SummaHttpResponse* out_resp) {
    bool ok = false;
    SCOPED_HTTP_REQ(req) {
        size_t consumed = 0u;
        if (summa_http_parse_request(raw_http, strlen(raw_http), 65536u, 65536u, req, &consumed) ==
            SUMMA_HTTP_PARSE_OK) {
            summa_http_router_dispatch(r, req, out_resp, 0u, nullptr);
            ok = true;
        }
    }
    return ok;
}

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

/* ── Test 1: Specificity & Path Parameters ────────────────────────────────── */

static void h_tag_and_params(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    const char*                 tag = userdata ? (const char*)userdata : "none";
    const SummaHttpRouteParams* ps  = summa_http_router_params(req);
    char                        buf[512];
    int                         n = snprintf(buf, sizeof(buf), "%s", tag);
    size_t                      w = (n > 0) ? (size_t)n : 0u;
    if (ps) {
        for (size_t i = 0u; i < ps->count && w + 8u < sizeof(buf); ++i) {
            int k = snprintf(buf + w, sizeof(buf) - w, "|%s=%s", ps->items[i].name, ps->items[i].value);
            if (k > 0)
                w += (size_t)k;
        }
    }
    /* Verify mismatched req lookup returns nullptr even during active dispatch */
    SummaHttpRequest dummy = {0};
    if (summa_http_router_params(&dummy) != nullptr) {
        resp->status = 500;
        return;
    }
    resp->status = 200;
    summa_http_response_set_body(resp, buf, w);
}

void test_router_specificity_and_params(void) {
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT_NOT_NULL(r);

        /* Register in reverse specificity order to verify deterministic ranking */
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/*catchall", h_tag_and_params, (void*)"catchall"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/*rest", h_tag_and_params, (void*)"users-splat"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/:id", h_tag_and_params, (void*)"users-param"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/:id<[0-9]+>", h_tag_and_params, (void*)"users-regex"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/me", h_tag_and_params, (void*)"users-me"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/:id/posts/:slug", h_tag_and_params, (void*)"user-post"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/admin/:section", h_tag_and_params, (void*)"user-admin"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/", h_tag_and_params, (void*)"root"));
        SUMMA_TEST_ASSERT(summa_http_router_route(r, nullptr, "/any", h_tag_and_params, (void*)"any-wildcard"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/any", h_tag_and_params, (void*)"any-get"));

        /* Invalid patterns must be rejected cleanly without leaking */
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "no-leading-slash", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/users/:", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/users/:id<[unclosed>", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/users/:<[0-9]+>", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/users/:id<>", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/a/*mid/b", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/a/*end/", h_tag_and_params, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_router_get(r, "/a//b", h_tag_and_params, nullptr));

        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/me HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("users-me", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/42 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("users-regex|id=42", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/alice HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("users-param|id=alice", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/99/posts/hello-c23 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("user-post|id=99|slug=hello-c23", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/admin/roles HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("user-admin|section=roles", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/a/b/c HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("users-splat|rest=a/b/c", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/ HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("users-splat|rest=", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET / HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("root", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /other/path/here HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("catchall|catchall=other/path/here", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /any HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("any-get", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "POST /any HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("any-wildcard", resp->body);
        }

        /* Verify TLS params are cleared after dispatch */
        SCOPED_HTTP_REQ(req) {
            SUMMA_TEST_ASSERT_NULL(summa_http_router_params(req));
            SUMMA_TEST_ASSERT_NULL(summa_http_router_param(req, "id"));
        }
    }
}

/* ── Test 2: HTTP Semantics (404, 405+Allow, HEAD->GET, OPTIONS+QUERY) ────── */

static void h_custom_404(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)req;
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;
    resp->status = 404;
    summa_http_response_set_body_cstr(resp, "custom-not-found");
}

static void h_custom_405(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)req;
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;
    resp->status = 405;
    summa_http_response_set_body_cstr(resp, "custom-405");
}

void test_router_http_semantics_404_405_head_options_query(void) {
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/items", h_tag_and_params, (void*)"items-get"));
        SUMMA_TEST_ASSERT(summa_http_router_post(r, "/items", h_tag_and_params, (void*)"items-post"));
        SUMMA_TEST_ASSERT(summa_http_router_query(
            r, "/items", h_tag_and_params, (void*)"items-query", "application/json, text/plain"));
        SUMMA_TEST_ASSERT(summa_http_router_put(r, "/items/:id<[0-9]+>", h_tag_and_params, (void*)"item-put"));
        SUMMA_TEST_ASSERT(summa_http_router_delete(r, "/items/:id<[0-9]+>", h_tag_and_params, (void*)"item-del"));

        /* 404 Not Found */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /missing HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(404, resp->status);
        }

        /* 405 Method Not Allowed with computed Allow + Accept-Query */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "DELETE /items HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(405, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("GET, HEAD, POST, OPTIONS, QUERY", resp_header(resp, "Allow"));
            SUMMA_TEST_ASSERT_EQ_STR("application/json, text/plain", resp_header(resp, "Accept-Query"));
        }

        /* Automatic HEAD fallback to GET handler */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "HEAD /items HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("items-get", resp->body);
        }

        /* Automatic OPTIONS emitting Allow + Accept-Query */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "OPTIONS /items HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(204, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("GET, HEAD, POST, OPTIONS, QUERY", resp_header(resp, "Allow"));
            SUMMA_TEST_ASSERT_EQ_STR("application/json, text/plain", resp_header(resp, "Accept-Query"));
        }

        /* QUERY route emits Accept-Query */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(
                r,
                "QUERY /items HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}",
                resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("items-query", resp->body);
            SUMMA_TEST_ASSERT_EQ_STR("application/json, text/plain", resp_header(resp, "Accept-Query"));
        }

        /* Path without GET or QUERY: OPTIONS & 405 omit HEAD & Accept-Query */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "OPTIONS /items/123 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(204, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("PUT, DELETE, OPTIONS", resp_header(resp, "Allow"));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Accept-Query"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /items/123 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(405, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("PUT, DELETE, OPTIONS", resp_header(resp, "Allow"));
        }

        /* Custom 404 & 405 handlers */
        summa_http_router_set_not_found(r, h_custom_404, nullptr);
        summa_http_router_set_method_not_allowed(r, h_custom_405, nullptr);

        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /missing HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(404, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("custom-not-found", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "PATCH /items HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(405, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("custom-405", resp->body);
            SUMMA_TEST_ASSERT_EQ_STR("GET, HEAD, POST, OPTIONS, QUERY", resp_header(resp, "Allow"));
        }

        /* Explicit HEAD, PATCH, OPTIONS handlers override automatic fallbacks */
        SUMMA_TEST_ASSERT(summa_http_router_head(r, "/explicit", h_tag_and_params, (void*)"exp-head"));
        SUMMA_TEST_ASSERT(summa_http_router_patch(r, "/explicit", h_tag_and_params, (void*)"exp-patch"));
        SUMMA_TEST_ASSERT(summa_http_router_options(r, "/explicit", h_tag_and_params, (void*)"exp-options"));
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "HEAD /explicit HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("exp-head", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "PATCH /explicit HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("exp-patch", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "OPTIONS /explicit HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("exp-options", resp->body);
        }
    }
}

/* ── Test 3: Prefix Mounting, Middleware Order & Trailing Slash Policies ──── */

typedef struct {
    char*       trace;
    size_t      cap;
    const char* name;
} MwTraceCtx;

static void trace_append(MwTraceCtx* t, const char* step) {
    size_t cur = strlen(t->trace);
    if (cur > 0u && cur + 1u < t->cap) {
        t->trace[cur++] = '>';
        t->trace[cur]   = '\0';
    }
    snprintf(t->trace + cur, t->cap - cur, "%s", step);
}

static void mw_trace(const SummaHttpRequest* req,
                     SummaHttpResponse*      resp,
                     uint32_t                worker_id,
                     void*                   worker_tls,
                     SummaHttpNextFn         next,
                     const SummaHttpNext*    next_ctx,
                     void*                   mw_ctx) {
    MwTraceCtx* t = mw_ctx;
    char        b[64];
    snprintf(b, sizeof(b), "%s:in", t->name);
    trace_append(t, b);
    next(req, resp, worker_id, worker_tls, next_ctx);
    snprintf(b, sizeof(b), "%s:out", t->name);
    trace_append(t, b);
}

static void h_trace_leaf(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    MwTraceCtx* t  = userdata;
    const char* id = summa_http_router_param(req, "id");
    trace_append(t, id ? id : "leaf");
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, id ? id : "root-leaf");
}

void test_router_mount_and_slash_policies(void) {
    char       trace_buf[512] = {0};
    MwTraceCtx t_root         = {.trace = trace_buf, .cap = sizeof(trace_buf), .name = "root"};
    MwTraceCtx t_api          = {.trace = trace_buf, .cap = sizeof(trace_buf), .name = "api"};
    MwTraceCtx t_v1           = {.trace = trace_buf, .cap = sizeof(trace_buf), .name = "v1"};
    MwTraceCtx t_leaf         = {.trace = trace_buf, .cap = sizeof(trace_buf), .name = "leaf"};

    SCOPED_ROUTER(root) {
        SUMMA_TEST_ASSERT(summa_http_router_use(root, mw_trace, &t_root));

        SCOPED_ROUTER(api) {
            SUMMA_TEST_ASSERT(summa_http_router_use(api, mw_trace, &t_api));

            SCOPED_ROUTER(v1) {
                SUMMA_TEST_ASSERT(summa_http_router_use(v1, mw_trace, &t_v1));
                SUMMA_TEST_ASSERT(summa_http_router_get(v1, "/", h_trace_leaf, &t_leaf));
                SUMMA_TEST_ASSERT(summa_http_router_get(v1, "/users/:id<[0-9]+>", h_trace_leaf, &t_leaf));
                SUMMA_TEST_ASSERT(summa_http_router_mount(api, "/v1", v1));
            }
            /* v1 is already destroyed here — verifies deep copy */
            SUMMA_TEST_ASSERT(summa_http_router_mount(root, "/api/", api));
        }
        /* api is already destroyed here — verifies nested deep copy */

        SCOPED_HTTP_RESP(resp) {
            trace_buf[0] = '\0';
            SUMMA_TEST_ASSERT(dispatch_raw(root, "GET /api/v1/users/77 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("77", resp->body);
            SUMMA_TEST_ASSERT_EQ_STR("root:in>api:in>v1:in>77>v1:out>api:out>root:out", trace_buf);
        }

        SCOPED_HTTP_RESP(resp) {
            trace_buf[0] = '\0';
            SUMMA_TEST_ASSERT(dispatch_raw(root, "GET /api/v1 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("root-leaf", resp->body);
            SUMMA_TEST_ASSERT_EQ_STR("root:in>api:in>v1:in>leaf>v1:out>api:out>root:out", trace_buf);
        }
    }

    /* Trailing-slash policies: EXACT, TRIM, REDIRECT */
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users", h_tag_and_params, (void*)"users"));
        SUMMA_TEST_ASSERT(summa_http_router_post(r, "/users", h_tag_and_params, (void*)"users-post"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/dir/", h_tag_and_params, (void*)"dir"));

        /* EXACT (default) */
        summa_http_router_set_slash_policy(r, SUMMA_HTTP_ROUTER_SLASH_EXACT);
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/ HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(404, resp->status);
        }

        /* TRIM */
        summa_http_router_set_slash_policy(r, SUMMA_HTTP_ROUTER_SLASH_TRIM);
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/ HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("users", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /dir HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("dir", resp->body);
        }

        /* REDIRECT */
        summa_http_router_set_slash_policy(r, SUMMA_HTTP_ROUTER_SLASH_REDIRECT);
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /users/?page=2 HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(301, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("/users?page=2", resp_header(resp, "Location"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "POST /users/ HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(308, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("/users", resp_header(resp, "Location"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /dir HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(301, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("/dir/", resp_header(resp, "Location"));
        }
    }
}

/* ── Test 4: CORS, Access Logger & Static Directory Traversal Protection ──── */

typedef struct {
    int  calls;
    int  last_status;
    char last_method[16];
    char last_path[64];
} LogSpy;

static void
log_spy_cb(const SummaHttpRequest* req, const SummaHttpResponse* resp, uint64_t duration_us, void* user_ctx) {
    (void)duration_us;
    LogSpy* s = user_ctx;
    s->calls++;
    s->last_status = resp->status;
    snprintf(s->last_method, sizeof(s->last_method), "%.15s", req->method ? req->method : "");
    snprintf(s->last_path, sizeof(s->last_path), "%.63s", req->path ? req->path : "");
}

typedef struct {
    char base_dir[256];
    char root_dir[300];
    char sub_dir[320];
    char outside_file[320];
    char index_file[320];
    char css_file[340];
    char js_file[320];
    char link_file[320];
} StaticFixture;

static StaticFixture* create_static_fixture(void) {
    StaticFixture* fx = calloc(1u, sizeof(*fx));
    if (!fx)
        return nullptr;
    snprintf(fx->base_dir, sizeof(fx->base_dir), "/tmp/summa_router_static_%ld", (long)getpid());
    snprintf(fx->root_dir, sizeof(fx->root_dir), "%s/public", fx->base_dir);
    snprintf(fx->sub_dir, sizeof(fx->sub_dir), "%s/sub", fx->root_dir);
    snprintf(fx->outside_file, sizeof(fx->outside_file), "%s/secret.txt", fx->base_dir);
    snprintf(fx->index_file, sizeof(fx->index_file), "%s/index.html", fx->root_dir);
    snprintf(fx->css_file, sizeof(fx->css_file), "%s/style.css", fx->sub_dir);
    snprintf(fx->js_file, sizeof(fx->js_file), "%s/app.js", fx->root_dir);
    snprintf(fx->link_file, sizeof(fx->link_file), "%s/escape.txt", fx->root_dir);

    (void)mkdir(fx->base_dir, 0700);
    (void)mkdir(fx->root_dir, 0700);
    (void)mkdir(fx->sub_dir, 0700);

    FILE* f = fopen(fx->outside_file, "wb");
    if (f) {
        fputs("TOP_SECRET", f);
        fclose(f);
    }
    f = fopen(fx->index_file, "wb");
    if (f) {
        fputs("<h1>Hello</h1>", f);
        fclose(f);
    }
    f = fopen(fx->css_file, "wb");
    if (f) {
        fputs("body{color:red}", f);
        fclose(f);
    }
    f = fopen(fx->js_file, "wb");
    if (f) {
        fputs("console.log(1);", f);
        fclose(f);
    }
    (void)unlink(fx->link_file);
    SUMMA_TEST_ASSERT_EQ_INT(0, symlink(fx->outside_file, fx->link_file));
    return fx;
}

static void destroy_static_fixture(StaticFixture* fx) {
    if (!fx)
        return;
    (void)unlink(fx->link_file);
    (void)unlink(fx->js_file);
    (void)unlink(fx->css_file);
    (void)unlink(fx->index_file);
    (void)unlink(fx->outside_file);
    (void)rmdir(fx->sub_dir);
    (void)rmdir(fx->root_dir);
    (void)rmdir(fx->base_dir);
    free(fx);
}

typedef StaticFixture* ScopedStaticFx;
#define SCOPED_STATIC_FX(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedStaticFx, var, create_static_fixture(), destroy_static_fixture)

static void mw_auth_shortcircuit(const SummaHttpRequest* req,
                                 SummaHttpResponse*      resp,
                                 uint32_t                worker_id,
                                 void*                   worker_tls,
                                 SummaHttpNextFn         next,
                                 const SummaHttpNext*    next_ctx,
                                 void*                   mw_ctx) {
    (void)mw_ctx;
    const char* auth = summa_http_request_header(req, "authorization");
    if (!auth || strcmp(auth, "Bearer secret") != 0) {
        resp->status = 401;
        summa_http_response_set_body_cstr(resp, "unauthorized");
        return;
    }
    next(req, resp, worker_id, worker_tls, next_ctx);
}

void test_router_middleware_cors_logger_and_static(void) {
    SummaHttpCorsConfig cors = summa_http_cors_config_default();
    cors.allow_origin        = "https://app.example";
    cors.expose_headers      = "Accept-Query";
    cors.max_age             = 600;

    LogSpy                spy     = {0};
    SummaHttpLoggerConfig log_cfg = {.callback = log_spy_cb, .user_ctx = &spy};

    SCOPED_STATIC_FX(fx)
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT_NOT_NULL(fx);
        SummaHttpStaticConfig scfg = summa_http_static_config_default(fx->root_dir);

        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_router_logger_middleware, &log_cfg));
        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_router_cors_middleware, &cors));
        SUMMA_TEST_ASSERT(
            summa_http_router_query(r, "/search", h_tag_and_params, (void*)"search-ok", "application/json"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/static/*filepath", summa_http_router_static_handler, &scfg));

        /* CORS Preflight for RFC 10008 QUERY */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r,
                                           "OPTIONS /search HTTP/1.1\r\n"
                                           "Host: localhost\r\n"
                                           "Origin: https://app.example\r\n"
                                           "Access-Control-Request-Method: QUERY\r\n"
                                           "Access-Control-Request-Headers: Content-Type, X-Trace\r\n\r\n",
                                           resp));
            SUMMA_TEST_ASSERT_EQ_INT(204, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("https://app.example", resp_header(resp, "Access-Control-Allow-Origin"));
            SUMMA_TEST_ASSERT(strstr(resp_header(resp, "Access-Control-Allow-Methods"), "QUERY") != nullptr);
            SUMMA_TEST_ASSERT_EQ_STR("Content-Type, X-Trace", resp_header(resp, "Access-Control-Allow-Headers"));
            SUMMA_TEST_ASSERT_EQ_STR("600", resp_header(resp, "Access-Control-Max-Age"));
            SUMMA_TEST_ASSERT_EQ_STR("Origin", resp_header(resp, "Vary"));
        }
        SUMMA_TEST_ASSERT_EQ_INT(1, spy.calls);
        SUMMA_TEST_ASSERT_EQ_INT(204, spy.last_status);
        SUMMA_TEST_ASSERT_EQ_STR("OPTIONS", spy.last_method);

        /* Normal QUERY request gets CORS + Expose-Headers + Accept-Query */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r,
                                           "QUERY /search HTTP/1.1\r\n"
                                           "Host: localhost\r\n"
                                           "Origin: https://app.example\r\n"
                                           "Content-Type: application/json\r\n"
                                           "Content-Length: 2\r\n\r\n{}",
                                           resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("search-ok", resp->body);
            SUMMA_TEST_ASSERT_EQ_STR("https://app.example", resp_header(resp, "Access-Control-Allow-Origin"));
            SUMMA_TEST_ASSERT_EQ_STR("Accept-Query", resp_header(resp, "Access-Control-Expose-Headers"));
            SUMMA_TEST_ASSERT_EQ_STR("application/json", resp_header(resp, "Accept-Query"));
        }
        SUMMA_TEST_ASSERT_EQ_INT(2, spy.calls);
        SUMMA_TEST_ASSERT_EQ_INT(200, spy.last_status);

        /* Valid static files & index */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/ HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("text/html; charset=utf-8", resp_header(resp, "Content-Type"));
            SUMMA_TEST_ASSERT_EQ_STR("nosniff", resp_header(resp, "X-Content-Type-Options"));
            SUMMA_TEST_ASSERT_EQ_STR("<h1>Hello</h1>", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/sub/style.css HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("text/css; charset=utf-8", resp_header(resp, "Content-Type"));
            SUMMA_TEST_ASSERT_EQ_STR("body{color:red}", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/app.js HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("text/javascript; charset=utf-8", resp_header(resp, "Content-Type"));
        }

        /* Path traversal & symlink escape protection */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/../secret.txt HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(403, resp->status);
            SUMMA_TEST_ASSERT(strstr(resp->body, "TOP_SECRET") == nullptr);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/%2e%2e/secret.txt HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(403, resp->status);
            SUMMA_TEST_ASSERT(strstr(resp->body, "TOP_SECRET") == nullptr);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/sub/../../secret.txt HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(403, resp->status);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/..%5csecret.txt HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(403, resp->status);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/escape.txt HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(403, resp->status);
            SUMMA_TEST_ASSERT(strstr(resp->body, "TOP_SECRET") == nullptr);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /static/does-not-exist.txt HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(404, resp->status);
        }
    }

    /* Middleware short-circuiting (auth barrier on mounted group) */
    SCOPED_ROUTER(r) {
        SCOPED_ROUTER(priv) {
            SUMMA_TEST_ASSERT(summa_http_router_use(priv, mw_auth_shortcircuit, nullptr));
            SUMMA_TEST_ASSERT(summa_http_router_get(priv, "/secret", h_tag_and_params, (void*)"ok-secret"));
            SUMMA_TEST_ASSERT(summa_http_router_mount(r, "/admin", priv));
        }
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/public", h_tag_and_params, (void*)"ok-public"));

        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /public HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("ok-public", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /admin/secret HTTP/1.1\r\nHost: x\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(401, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("unauthorized", resp->body);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(
                r, "GET /admin/secret HTTP/1.1\r\nHost: x\r\nAuthorization: Bearer secret\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("ok-secret", resp->body);
        }
    }
}

/* ── Test 5: Live Multi-Threaded C SummaHttpServer + Router Loopback ──────── */

typedef struct {
    uint16_t port;
    int      tid;
    bool     ok;
} CRouterClientArgs;

static SUMMA_TEST_THREAD_RESULT c_router_client_worker(void* raw) {
    CRouterClientArgs* a = raw;
    a->ok                = true;
    for (int i = 0; i < 12; ++i) {
        char   req_buf[256];
        char   resp_buf[1024];
        size_t got = 0u;
        int    id  = a->tid * 100 + i;

        /* 1. Regex param route */
        int n = snprintf(req_buf, sizeof(req_buf), "GET /users/%d HTTP/1.1\r\nHost: localhost\r\n\r\n", id);
        if (!tcp_roundtrip(a->port, req_buf, (size_t)n, resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        char exp[64];
        snprintf(exp, sizeof(exp), "users-regex|id=%d", id);
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !strstr(resp_buf, exp) ||
            !strstr(resp_buf, "Access-Control-Allow-Origin: *")) {
            a->ok = false;
            break;
        }

        /* 2. Automatic HEAD fallback omits wire body while keeping Content-Length */
        n = snprintf(req_buf, sizeof(req_buf), "HEAD /users/%d HTTP/1.1\r\nHost: localhost\r\n\r\n", id);
        if (!tcp_roundtrip(a->port, req_buf, (size_t)n, resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        const char* sep = strstr(resp_buf, "\r\n\r\n");
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !sep || (size_t)((sep + 4) - resp_buf) != got) {
            a->ok = false;
            break;
        }

        /* 3. RFC 10008 QUERY route */
        n = snprintf(req_buf,
                     sizeof(req_buf),
                     "QUERY /search HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n"
                     "Content-Length: 2\r\n\r\n{}");
        if (!tcp_roundtrip(a->port, req_buf, (size_t)n, resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !strstr(resp_buf, "Accept-Query: application/json") ||
            !strstr(resp_buf, "search-q")) {
            a->ok = false;
            break;
        }
    }
    return SUMMA_TEST_THREAD_DONE;
}

void test_router_c_server_concurrent_loopback(void) {
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_router_cors_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/me", h_tag_and_params, (void*)"me"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/:id<[0-9]+>", h_tag_and_params, (void*)"users-regex"));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/users/:id", h_tag_and_params, (void*)"users-param"));
        SUMMA_TEST_ASSERT(
            summa_http_router_query(r, "/search", h_tag_and_params, (void*)"search-q", "application/json"));

        SummaHttpServerConfig cfg = summa_http_server_config_default();
        cfg.port                  = 0u;
        cfg.thread_count          = 4u;
        cfg.handler               = summa_http_router_handler;
        cfg.handler_userdata      = r;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            summa_test_thread_t threads[4];
            CRouterClientArgs   args[4] = {};
            for (int i = 0; i < 4; ++i) {
                args[i].port = port;
                args[i].tid  = i;
                summa_test_thread_start(&threads[i], c_router_client_worker, &args[i]);
            }
            for (int i = 0; i < 4; ++i) {
                summa_test_thread_join(&threads[i]);
                SUMMA_TEST_ASSERT(args[i].ok);
            }

            /* Also verify live OPTIONS + Accept-Query and 405 + Allow */
            char              resp_buf[1024];
            size_t            got       = 0u;
            static const char OPT_REQ[] = "OPTIONS /search HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, OPT_REQ, strlen(OPT_REQ), resp_buf, sizeof(resp_buf), &got));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 204 No Content") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "Allow: OPTIONS, QUERY\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: application/json\r\n") != nullptr);

            static const char DEL_REQ[] = "DELETE /users/me HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, DEL_REQ, strlen(DEL_REQ), resp_buf, sizeof(resp_buf), &got));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 405 Method Not Allowed") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "Allow: GET, HEAD, OPTIONS\r\n") != nullptr);

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 6: Scheme Router & Middleware DSL + Live make-web-server Loopback ─ */

typedef struct {
    uint16_t port;
    int      tid;
    bool     ok;
} ScmRouterClientArgs;

static SUMMA_TEST_THREAD_RESULT scm_router_client_worker(void* raw) {
    ScmRouterClientArgs* a = raw;
    a->ok                  = true;
    for (int i = 0; i < 8; ++i) {
        char   req_buf[256];
        char   resp_buf[1024];
        size_t got = 0u;
        int    uid = a->tid * 100 + i;

        /* 1. Regex param route inside mounted /api subrouter */
        int n = snprintf(req_buf, sizeof(req_buf), "GET /api/users/%d HTTP/1.1\r\nHost: localhost\r\n\r\n", uid);
        if (!tcp_roundtrip(a->port, req_buf, (size_t)n, resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        char exp[64];
        snprintf(exp, sizeof(exp), "num-user:%d", uid);
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !strstr(resp_buf, exp) ||
            !strstr(resp_buf, "Access-Control-Allow-Origin: *")) {
            a->ok = false;
            break;
        }

        /* 2. Static route beats regex/param */
        static const char ME_REQ[] = "GET /api/users/me HTTP/1.1\r\nHost: localhost\r\n\r\n";
        if (!tcp_roundtrip(a->port, ME_REQ, strlen(ME_REQ), resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !strstr(resp_buf, "static-me")) {
            a->ok = false;
            break;
        }

        /* 3. Named param route for non-numeric slug */
        static const char SLUG_REQ[] = "GET /api/users/alice HTTP/1.1\r\nHost: localhost\r\n\r\n";
        if (!tcp_roundtrip(a->port, SLUG_REQ, strlen(SLUG_REQ), resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !strstr(resp_buf, "named-user:alice")) {
            a->ok = false;
            break;
        }

        /* 4. Splat route */
        static const char SPLAT_REQ[] = "GET /api/files/docs/r7rs/spec.pdf HTTP/1.1\r\nHost: localhost\r\n\r\n";
        if (!tcp_roundtrip(a->port, SPLAT_REQ, strlen(SPLAT_REQ), resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        if (!strstr(resp_buf, "HTTP/1.1 200 OK") || !strstr(resp_buf, "file:docs/r7rs/spec.pdf")) {
            a->ok = false;
            break;
        }
    }
    return SUMMA_TEST_THREAD_DONE;
}

void test_router_scheme_dsl_and_live_server(void) {
    SUMMA_TEST_ASSERT(summa_http_scheme_register_extension(summa_http_router_scheme_register));

    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        /* 1. Direct Scheme DSL checks: regex helper, middleware wrappers, params, methods, slash policies */
        static const char DIRECT_CHECK[] =
            "(let* ((logged '())\n"
            "       (r (make-http-router))\n"
            "       (sub (make-http-router))\n"
            "       (r-trim (make-http-router '((slash-policy . trim))))\n"
            "       (r-redir (make-http-router '((slash-policy . redirect)))))\n"
            "  (router-post! sub \"/items\" (lambda (req) (http-response 201 '() \"created\")))\n"
            "  (router-put! sub \"/items/:id\" (lambda (req) (http-response (string-append \"put:\" "
            "(http-request-param req \"id\" \"none\")))))\n"
            "  (router-patch! sub \"/items/:id/tags/:tag\"\n"
            "    (lambda (req)\n"
            "      (let ((ps (http-request-params req)))\n"
            "        (http-response (string-append (cdr (assoc \"id\" ps)) \"/\" (http-request-param req 'tag) \"/\" "
            "(http-request-param req \"missing\" \"def\"))))))\n"
            "  (router-delete! sub \"/items/:id\" (lambda (req) (http-response 204 '() \"\")))\n"
            "  (router-route! sub #f \"/any\" (lambda (req) (http-response (string-append \"any:\" "
            "(http-request-method req)))))\n"
            "  (router-mount! r \"/v1\" sub)\n"
            "  (router-get! r \"/boom\" (lambda (req) (error \"boom-direct\")))\n"
            "  (router-get! r-trim \"/ping\" (lambda (req) (http-response \"pong\")))\n"
            "  (router-get! r-redir \"/ping\" (lambda (req) (http-response \"pong\")))\n"
            "  (let* ((h0 (router->handler r))\n"
            "         (h1 (wrap-logger h0 (lambda (req resp) (set! logged (cons (cdr (assq 'status resp)) "
            "logged)))))\n"
            "         (h2 (wrap-recover h1 (lambda (req exn) (http-response 500 '() (string-append \"caught:\" "
            "(error-object-message exn))))))\n"
            "         (ht (router->handler r-trim))\n"
            "         (hr (router->handler r-redir))\n"
            "         (r-put (h2 '((method . \"PUT\") (path . \"/v1/items/9\") (query . \"\") (headers . ()) (body . "
            "\"\"))))\n"
            "         (r-patch (h2 '((method . \"PATCH\") (path . \"/v1/items/9/tags/c23\") (query . \"\") (headers . "
            "()) (body . \"\"))))\n"
            "         (r-del (h2 '((method . \"DELETE\") (path . \"/v1/items/9\") (query . \"\") (headers . ()) (body "
            ". \"\"))))\n"
            "         (r-post (h2 '((method . \"POST\") (path . \"/v1/items\") (query . \"\") (headers . ()) (body . "
            "\"\"))))\n"
            "         (r-any (h2 '((method . \"PATCH\") (path . \"/v1/any\") (query . \"\") (headers . ()) (body . "
            "\"\"))))\n"
            "         (r-boom (h2 '((method . \"GET\") (path . \"/boom\") (query . \"\") (headers . ()) (body . "
            "\"\"))))\n"
            "         (r-tr (ht '((method . \"GET\") (path . \"/ping/\") (query . \"\") (headers . ()) (body . "
            "\"\"))))\n"
            "         (r-rd (hr '((method . \"GET\") (path . \"/ping/\") (query . \"x=1\") (headers . ()) (body . "
            "\"\")))))\n"
            "    (and (http-regex-match? \"[0-9]+\" \"12345\")\n"
            "         (not (http-regex-match? \"[0-9]+\" \"12a45\"))\n"
            "         (string=? (cdr (assq 'body r-put)) \"put:9\")\n"
            "         (string=? (cdr (assq 'body r-patch)) \"9/c23/def\")\n"
            "         (= (cdr (assq 'status r-del)) 204)\n"
            "         (= (cdr (assq 'status r-post)) 201)\n"
            "         (string=? (cdr (assq 'body r-any)) \"any:PATCH\")\n"
            "         (= (cdr (assq 'status r-boom)) 500)\n"
            "         (string=? (cdr (assq 'body r-boom)) \"caught:boom-direct\")\n"
            "         (= (cdr (assq 'status r-tr)) 200)\n"
            "         (= (cdr (assq 'status r-rd)) 301)\n"
            "         (string=? (cdr (assoc \"Location\" (cdr (assq 'headers r-rd)))) \"/ping?x=1\")\n"
            "         (= (length logged) 5))))\n";

        SummaSchemeValue direct_ok = summa_make_scheme_unspecified();
        SummaSchemeError err       = summa_scheme_eval_cstr(env, DIRECT_CHECK, &direct_ok);
        if (err.had)
            printf("scheme direct router err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(direct_ok.type == SummaSchemeBooleanType && direct_ok.value.boolean.value);
        summa_scheme_value_free(&direct_ok);

        /* 2. Live multi-threaded make-web-server with mounted router + wrap-cors + wrap-logger + wrap-recover */
        static const char LIVE_PROG[] =
            "(define (fmt-user prefix req)\n"
            "  (string-append prefix \":\" (http-request-param req \"id\" \"missing\")))\n"
            "(define api (make-http-router))\n"
            "(router-get! api \"/files/*filepath\" (lambda (req) (http-response (string-append \"file:\" "
            "(http-request-param req \"filepath\")))))\n"
            "(router-get! api \"/users/:id\" (lambda (req) (http-response (fmt-user \"named-user\" req))))\n"
            "(router-get! api \"/users/:id<[0-9]+>\" (lambda (req) (http-response (fmt-user \"num-user\" req))))\n"
            "(router-get! api \"/users/me\" (lambda (req) (http-response \"static-me\")))\n"
            "(router-query! api \"/search\"\n"
            "  (lambda (req) (http-response (string-append \"q:\" (http-request-body req))))\n"
            "  '(\"application/json\" \"text/plain\"))\n"
            "(router-get! api \"/boom\" (lambda (req) (error \"worker-kaboom\")))\n"
            "(define root (make-http-router))\n"
            "(router-mount! root \"/api\" api)\n"
            "(router-not-found! root (lambda (req) (http-response 404 '() (string-append \"nope:\" (http-request-path "
            "req)))))\n"
            "(define app\n"
            "  (wrap-cors\n"
            "    (wrap-recover\n"
            "      (wrap-logger (router->handler root) (lambda (req resp) #t))\n"
            "      (lambda (req exn) (http-response 500 '() (string-append \"recovered:\" (error-object-message "
            "exn)))))\n"
            "    '((origin . \"*\"))))\n"
            "(define srv\n"
            "  (make-web-server\n"
            "    `((hostname . \"127.0.0.1\")\n"
            "      (port . 0)\n"
            "      (thread-count . 4)\n"
            "      (handler . ,app))))\n"
            "(web-server-start! srv)\n"
            "(web-server-port srv)\n";

        SummaSchemeValue port_val = summa_make_scheme_unspecified();
        err                       = summa_scheme_eval_cstr(env, LIVE_PROG, &port_val);
        if (err.had)
            printf("scheme live router err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(port_val.type == SummaSchemeIntegerType && port_val.value.integer.value > 0);
        uint16_t port = (uint16_t)port_val.value.integer.value;
        summa_scheme_value_free(&port_val);

        /* Concurrent multi-thread load against live Scheme worker isolates */
        summa_test_thread_t threads[4];
        ScmRouterClientArgs args[4] = {};
        for (int i = 0; i < 4; ++i) {
            args[i].port = port;
            args[i].tid  = i;
            summa_test_thread_start(&threads[i], scm_router_client_worker, &args[i]);
        }
        for (int i = 0; i < 4; ++i) {
            summa_test_thread_join(&threads[i]);
            SUMMA_TEST_ASSERT(args[i].ok);
        }

        char   resp_buf[1024];
        size_t got = 0u;

        /* HEAD fallback to GET */
        static const char HEAD_REQ[] = "HEAD /api/users/42 HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, HEAD_REQ, strlen(HEAD_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Length: 11\r\n") != nullptr);
        const char* sep = strstr(resp_buf, "\r\n\r\n");
        SUMMA_TEST_ASSERT_NOT_NULL(sep);
        if (sep)
            SUMMA_TEST_ASSERT_EQ((size_t)((sep + 4) - resp_buf), got);

        /* OPTIONS + Accept-Query */
        static const char OPT_REQ[] = "OPTIONS /api/search HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, OPT_REQ, strlen(OPT_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 204 No Content") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Allow: OPTIONS, QUERY\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: application/json, text/plain\r\n") != nullptr);

        /* CORS preflight for QUERY */
        static const char PRE_REQ[] = "OPTIONS /api/search HTTP/1.1\r\n"
                                      "Host: localhost\r\n"
                                      "Origin: https://client.example\r\n"
                                      "Access-Control-Request-Method: QUERY\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, PRE_REQ, strlen(PRE_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 204 No Content") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Access-Control-Allow-Origin: *\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "QUERY") != nullptr);

        /* QUERY execution */
        static const char Q_REQ[] = "QUERY /api/search HTTP/1.1\r\n"
                                    "Host: localhost\r\n"
                                    "Content-Type: text/plain\r\n"
                                    "Content-Length: 5\r\n\r\n"
                                    "hello";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_REQ, strlen(Q_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: application/json, text/plain\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "q:hello") != nullptr);

        /* 405 + Allow */
        static const char MNA_REQ[] = "DELETE /api/users/me HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, MNA_REQ, strlen(MNA_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 405 Method Not Allowed") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Allow: GET, HEAD, OPTIONS\r\n") != nullptr);

        /* wrap-recover catches worker exception + wrap-cors still applies */
        static const char BOOM_REQ[] = "GET /api/boom HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, BOOM_REQ, strlen(BOOM_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 500 Internal Server Error") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Access-Control-Allow-Origin: *\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "recovered:worker-kaboom") != nullptr);

        /* Custom 404 */
        static const char NF_REQ[] = "GET /unknown/x HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, NF_REQ, strlen(NF_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 404 Not Found") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "nope:/unknown/x") != nullptr);

        SummaSchemeValue stop_v = summa_make_scheme_unspecified();
        err = summa_scheme_eval_cstr(env, "(begin (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
        SUMMA_TEST_ASSERT(!err.had);
        summa_scheme_value_free(&stop_v);
    }
}

typedef struct CompressTestPayload {
    int         status;
    const char* content_type;
    const char* content_encoding;
    const char* content_range;
    const char* cache_control;
    const char* etag;
    const char* body;
    size_t      body_len;
} CompressTestPayload;

static void h_compress_payload(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)req;
    (void)worker_id;
    (void)worker_tls;
    const CompressTestPayload* p = userdata;
    resp->status                 = p->status ? p->status : 200;
    if (p->content_type)
        summa_http_response_set_header(resp, "Content-Type", p->content_type);
    if (p->content_encoding)
        summa_http_response_set_header(resp, "Content-Encoding", p->content_encoding);
    if (p->content_range)
        summa_http_response_set_header(resp, "Content-Range", p->content_range);
    if (p->cache_control)
        summa_http_response_set_header(resp, "Cache-Control", p->cache_control);
    if (p->etag)
        summa_http_response_set_header(resp, "ETag", p->etag);
    if (p->body && p->body_len > 0u)
        summa_http_response_set_body(resp, p->body, p->body_len);
    else if (p->body)
        summa_http_response_set_body_cstr(resp, p->body);
}

void test_http_router_compress_middleware(void) {
    /* Prepare deterministic compressible text/json (> 256 B) and incompressible pseudo-random bytes */
    char big_text[1024];
    for (size_t i = 0u; i < sizeof(big_text) - 1u; ++i)
        big_text[i] = "abcdefghij0123456789\n"[i % 21u];
    big_text[sizeof(big_text) - 1u] = '\0';

    char small_text[64];
    memset(small_text, 'x', sizeof(small_text) - 1u);
    small_text[sizeof(small_text) - 1u] = '\0';

    char     incompressible[512];
    uint32_t rng = 0x12345678u;
    for (size_t i = 0u; i < sizeof(incompressible); ++i) {
        rng ^= rng << 13u;
        rng ^= rng >> 17u;
        rng ^= rng << 5u;
        incompressible[i] = (char)(rng & 0xffu);
    }

    CompressTestPayload p_json  = {.status       = 200,
                                   .content_type = "application/json; charset=utf-8",
                                   .etag         = "\"v1\"",
                                   .body         = big_text,
                                   .body_len     = strlen(big_text)};
    CompressTestPayload p_weak  = {.status       = 200,
                                   .content_type = "text/plain",
                                   .etag         = "W/\"v2\"",
                                   .body         = big_text,
                                   .body_len     = strlen(big_text)};
    CompressTestPayload p_small = {
        .status = 200, .content_type = "text/plain", .body = small_text, .body_len = strlen(small_text)};
    CompressTestPayload p_png = {
        .status = 200, .content_type = "image/png", .body = big_text, .body_len = strlen(big_text)};
    CompressTestPayload p_notrans = {.status        = 200,
                                     .content_type  = "text/plain",
                                     .cache_control = "public, no-transform, max-age=60",
                                     .body          = big_text,
                                     .body_len      = strlen(big_text)};
    CompressTestPayload p_preenc  = {.status           = 200,
                                     .content_type     = "text/plain",
                                     .content_encoding = "br",
                                     .body             = big_text,
                                     .body_len         = strlen(big_text)};
    CompressTestPayload p_range   = {.status        = 206,
                                     .content_type  = "text/plain",
                                     .content_range = "bytes 0-1022/1023",
                                     .body          = big_text,
                                     .body_len      = strlen(big_text)};
    CompressTestPayload p_204     = {.status = 204, .content_type = "text/plain", .body = ""};
    CompressTestPayload p_nobloat = {
        .status = 200, .content_type = "text/plain", .body = incompressible, .body_len = sizeof(incompressible)};

    /* 1. Default compression middleware + negotiation & skip semantics */
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_router_compress_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/json", h_compress_payload, &p_json));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/weak", h_compress_payload, &p_weak));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/small", h_compress_payload, &p_small));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/png", h_compress_payload, &p_png));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/notrans", h_compress_payload, &p_notrans));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/preenc", h_compress_payload, &p_preenc));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/range", h_compress_payload, &p_range));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/204", h_compress_payload, &p_204));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/nobloat", h_compress_payload, &p_nobloat));

        /* gzip preferred on Accept-Encoding: gzip, deflate; weakens strong ETag */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip, deflate\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_INT(200, resp->status);
            SUMMA_TEST_ASSERT_EQ_STR("gzip", resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ_STR("Accept-Encoding", resp_header(resp, "Vary"));
            SUMMA_TEST_ASSERT_EQ_STR("W/\"v1\"", resp_header(resp, "ETag"));
            SUMMA_TEST_ASSERT(resp->body_len < strlen(big_text));
            SCOPED_DEFLATE_RES(dec, summa_gzip_decompress((const uint8_t*)resp->body, resp->body_len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_DEFLATE_OK, dec.error);
                SUMMA_TEST_ASSERT_EQ(strlen(big_text), dec.len);
                SUMMA_TEST_ASSERT(memcmp(dec.data, big_text, dec.len) == 0);
            }
        }

        /* x-gzip alias negotiates canonical Content-Encoding: gzip */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: x-gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("gzip", resp_header(resp, "Content-Encoding"));
            SCOPED_DEFLATE_RES(dec, summa_gzip_decompress((const uint8_t*)resp->body, resp->body_len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_DEFLATE_OK, dec.error);
                SUMMA_TEST_ASSERT_EQ(strlen(big_text), dec.len);
            }
        }

        /* deflate higher q-value wins over lower q gzip */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(
                r, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: deflate;q=1.0, gzip;q=0.5\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("deflate", resp_header(resp, "Content-Encoding"));
            SCOPED_DEFLATE_RES(dec, summa_zlib_decompress((const uint8_t*)resp->body, resp->body_len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_DEFLATE_OK, dec.error);
                SUMMA_TEST_ASSERT_EQ(strlen(big_text), dec.len);
                SUMMA_TEST_ASSERT(memcmp(dec.data, big_text, dec.len) == 0);
            }
        }

        /* q=0 exclusion leaves body uncompressed while still adding Vary: Accept-Encoding */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(
                r, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip;q=0, deflate;q=0\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ_STR("Accept-Encoding", resp_header(resp, "Vary"));
            SUMMA_TEST_ASSERT_EQ(strlen(big_text), resp->body_len);
            SUMMA_TEST_ASSERT_EQ_STR("\"v1\"", resp_header(resp, "ETag"));
        }

        /* identity with higher q than gzip wins (stays uncompressed) */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(
                r, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: identity;q=1.0, gzip;q=0.5\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ(strlen(big_text), resp->body_len);
        }

        /* Multiple Accept-Encoding headers are joined cleanly */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(
                r, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: br\r\nAccept-Encoding: deflate\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("deflate", resp_header(resp, "Content-Encoding"));
        }

        /* Weak ETag stays untouched (not double-prefixed W/W/) */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /weak HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("gzip", resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ_STR("W/\"v2\"", resp_header(resp, "ETag"));
        }

        /* Skips: below threshold, incompressible MIME, no-transform, pre-encoded, Content-Range, HEAD, 204, no-bloat
         */
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /small HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Vary"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /png HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Vary"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /notrans HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /preenc HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("br", resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ(strlen(big_text), resp->body_len);
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /range HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "HEAD /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(dispatch_raw(r, "GET /204 HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /nobloat HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_NULL(resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ(sizeof(incompressible), resp->body_len);
        }
    }

    /* 2. Custom config: compress_all_types = true + min_bytes + disable_gzip */
    SummaHttpCompressConfig custom_cfg = summa_http_compress_config_default();
    custom_cfg.min_bytes               = 128u;
    custom_cfg.disable_gzip            = true;
    custom_cfg.compress_all_types      = true;
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_router_compress_middleware, &custom_cfg));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/png", h_compress_payload, &p_png));
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r, "GET /png HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip, deflate\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("deflate", resp_header(resp, "Content-Encoding"));
        }
    }

    /* 3. CORS + Compress composition in BOTH orders merges Vary cleanly without clobbering */
    SummaHttpCorsConfig cors = summa_http_cors_config_default();
    cors.allow_origin        = "https://app.example";

    SCOPED_ROUTER(r1)
    SCOPED_ROUTER(r2) {
        SUMMA_TEST_ASSERT(summa_http_router_use(r1, summa_http_router_cors_middleware, &cors));
        SUMMA_TEST_ASSERT(summa_http_router_use(r1, summa_http_router_compress_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(r1, "/json", h_compress_payload, &p_json));

        SUMMA_TEST_ASSERT(summa_http_router_use(r2, summa_http_router_compress_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_use(r2, summa_http_router_cors_middleware, &cors));
        SUMMA_TEST_ASSERT(summa_http_router_get(r2, "/json", h_compress_payload, &p_json));

        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r1, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("gzip", resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ_STR("Accept-Encoding, Origin", resp_header(resp, "Vary"));
        }
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(
                dispatch_raw(r2, "GET /json HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n", resp));
            SUMMA_TEST_ASSERT_EQ_STR("gzip", resp_header(resp, "Content-Encoding"));
            SUMMA_TEST_ASSERT_EQ_STR("Origin, Accept-Encoding", resp_header(resp, "Vary"));
        }
    }

    /* 4. Scheme (wrap-compress ...) + live make-web-server round-trip */
    summa_http_scheme_register_extension(summa_http_router_scheme_register);
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        SCOPED_SCM_VAL(port_val) {
            static const char SCM_PROG[] =
                "(define r (make-http-router))\n"
                "(router-get! r \"/big\"\n"
                "  (lambda (req)\n"
                "    (let loop ((n 20) (acc \"\"))\n"
                "      (if (= n 0)\n"
                "          (http-response 200 '((\"Content-Type\" . \"application/json\") (\"ETag\" . "
                "\"\\\"s1\\\"\")) acc)\n"
                "          (loop (- n 1) (string-append acc \"{\\\"item\\\":\\\"compress-me\\\"},\"))))))\n"
                "(define app (wrap-cors (wrap-compress (router->handler r)) '((origin . \"https://ui.example\"))))\n"
                "(define srv (make-web-server `((hostname . \"127.0.0.1\") (port . 0) (thread-count . 2) (handler . "
                ",app))))\n"
                "(web-server-start! srv)\n"
                "(web-server-port srv)\n";
            SummaSchemeError err = summa_scheme_eval_cstr(env, SCM_PROG, &port_val);
            if (err.had)
                printf("scheme wrap-compress err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(port_val.type == SummaSchemeIntegerType && port_val.value.integer.value > 0);
            uint16_t port = (uint16_t)port_val.value.integer.value;

            char              resp_buf[2048];
            size_t            got        = 0u;
            static const char GZIP_REQ[] = "GET /big HTTP/1.1\r\nHost: localhost\r\nAccept-Encoding: gzip\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, GZIP_REQ, strlen(GZIP_REQ), resp_buf, sizeof(resp_buf), &got));
            SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Encoding: gzip\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "Vary: Accept-Encoding, Origin\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "ETag: W/\"s1\"\r\n") != nullptr);

            const char* sep = strstr(resp_buf, "\r\n\r\n");
            SUMMA_TEST_ASSERT_NOT_NULL(sep);
            if (sep) {
                const uint8_t* wire_body = (const uint8_t*)(sep + 4);
                size_t         wire_len  = got - (size_t)((sep + 4) - resp_buf);
                SCOPED_DEFLATE_RES(dec, summa_gzip_decompress(wire_body, wire_len, nullptr)) {
                    SUMMA_TEST_ASSERT_EQ_INT(SUMMA_DEFLATE_OK, dec.error);
                    SUMMA_TEST_ASSERT_EQ(20u * 23u, dec.len);
                }
            }

            SCOPED_SCM_VAL(stop_v) {
                err = summa_scheme_eval_cstr(env, "(begin (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
                SUMMA_TEST_ASSERT(!err.had);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_router", argc, argv);
    SUMMA_TEST_RUN(test_router_specificity_and_params);
    SUMMA_TEST_RUN(test_router_http_semantics_404_405_head_options_query);
    SUMMA_TEST_RUN(test_router_mount_and_slash_policies);
    SUMMA_TEST_RUN(test_router_middleware_cors_logger_and_static);
    SUMMA_TEST_RUN(test_router_c_server_concurrent_loopback);
    SUMMA_TEST_RUN(test_router_scheme_dsl_and_live_server);
    SUMMA_TEST_RUN(test_http_router_compress_middleware);
    return summa_test_end();
}
