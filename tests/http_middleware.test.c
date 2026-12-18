#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_UUID_IMPLEMENTATION
#define SUMMA_KV_IMPLEMENTATION
#define SUMMA_LOG_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION
#define SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/json/json.h>
#include <summa/http/http_middleware.h>
#include <summa/http/http_middleware.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <netdb.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ── Scoped Cleanup Helpers ───────────────────────────────────────────────── */

typedef char* ScopedCstr;
static void   destroy_scoped_cstr(ScopedCstr p) {
    free(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), destroy_scoped_cstr)

typedef SummaHttpRouter* ScopedRouter;
static void              destroy_scoped_router(ScopedRouter r) {
    summa_http_router_destroy(r);
}
#define SCOPED_ROUTER(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedRouter, var, summa_http_router_create(), destroy_scoped_router)

typedef SummaHttpServer* ScopedServer;
static void              destroy_scoped_server(ScopedServer s) {
    summa_http_server_destroy(s);
}
#define SCOPED_SERVER(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedServer, var, (init), destroy_scoped_server)

typedef SummaLogRing* ScopedLogRing;
static void           destroy_scoped_ring(ScopedLogRing r) {
    summa_log_ring_destroy(r);
}
#define SCOPED_RING(var, cap) \
    SUMMA_TEST_SCOPED_VALUE(ScopedLogRing, var, summa_log_ring_create(cap), destroy_scoped_ring)

typedef SummaLogger* ScopedLogger;
static void          destroy_scoped_logger(ScopedLogger l) {
    summa_log_destroy(l);
}
#define SCOPED_LOGGER(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedLogger, var, (init), destroy_scoped_logger)

typedef SummaKv* ScopedKv;
static void      destroy_scoped_kv(ScopedKv db) {
    summa_kv_close(db);
}
#define SCOPED_KV(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedKv, var, (init), destroy_scoped_kv)

typedef SummaHttpRateLimiter* ScopedLimiter;
static void                   destroy_scoped_limiter(ScopedLimiter rl) {
    summa_http_rate_limiter_destroy(rl);
}
#define SCOPED_LIMITER(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedLimiter, var, summa_http_rate_limiter_create(cfg), destroy_scoped_limiter)

typedef SummaHttpSessionStore* ScopedSessionStore;
static void                    destroy_scoped_sess_store(ScopedSessionStore st) {
    summa_http_session_store_destroy(st);
}
#define SCOPED_SESS_STORE(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedSessionStore, var, summa_http_session_store_create(cfg), destroy_scoped_sess_store)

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

static void destroy_scoped_json_res(SummaJsonResult r) {
    summa_json_free(&r.value);
}
#define SCOPED_JSON_PARSE(var, s, n) \
    SUMMA_TEST_SCOPED_VALUE(SummaJsonResult, var, summa_json_parse((s), (n)), destroy_scoped_json_res)

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

typedef struct ScopedTempPath {
    char path[128];
} ScopedTempPath;

static ScopedTempPath make_temp_wal_path(const char* prefix) {
    ScopedTempPath tp = {0};
    SummaUuid      u  = {0};
    if (!summa_uuid_v4(&u))
        memset(&u, 0, sizeof(u));
    char ubuf[SUMMA_UUID_COMPACT_BUF_SIZE];
    summa_uuid_format_compact(u, ubuf, sizeof(ubuf));
    snprintf(tp.path, sizeof(tp.path), "/tmp/summa_mw_%s_%.16s.kv", prefix, ubuf);
    return tp;
}
static void destroy_temp_wal_path(ScopedTempPath tp) {
    if (tp.path[0])
        unlink(tp.path);
}
#define SCOPED_TEMP_PATH(var, pfx) \
    SUMMA_TEST_SCOPED_VALUE(ScopedTempPath, var, make_temp_wal_path(pfx), destroy_temp_wal_path)

/* ── Test Utilities ───────────────────────────────────────────────────────── */

static const char* find_resp_hdr(const SummaHttpResponse* resp, const char* name) {
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (resp->headers[i].name && summa_http_mw__ci_eq(resp->headers[i].name, name))
            return resp->headers[i].value;
    }
    return nullptr;
}

static bool parse_raw_req(const char* raw, SummaHttpRequest* out) {
    size_t consumed = 0u;
    return summa_http_parse_request(raw, strlen(raw), 16384u, 65536u, out, &consumed) == SUMMA_HTTP_PARSE_OK;
}

static int64_t fake_clock_fn(void* ctx) {
    return *(const int64_t*)ctx;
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
    close(fd);
    if (out_len)
        *out_len = used;
    return used > 0u;
}

static bool extract_header_value(const char* raw_http, const char* name, char* out, size_t out_cap) {
    size_t      nlen = strlen(name);
    const char* p    = raw_http;
    while (p && *p) {
        const char* line_end = strstr(p, "\r\n");
        if (!line_end)
            break;
        if (line_end == p)
            break;
        if ((size_t)(line_end - p) > nlen + 1u && strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
            const char* v = p + nlen + 1u;
            while (v < line_end && (*v == ' ' || *v == '\t'))
                v++;
            size_t vlen = (size_t)(line_end - v);
            if (vlen >= out_cap)
                vlen = out_cap - 1u;
            memcpy(out, v, vlen);
            out[vlen] = '\0';
            return true;
        }
        p = line_end + 2u;
    }
    return false;
}

/* ── Route Handlers ───────────────────────────────────────────────────────── */

static void h_echo_rid(const SummaHttpRequest*   req,
                       SummaHttpResponse*        resp,
                       [[maybe_unused]] uint32_t worker_id,
                       [[maybe_unused]] void*    worker_tls,
                       [[maybe_unused]] void*    userdata) {
    const char* rid = summa_http_request_id(req);
    resp->status    = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, rid ? rid : "none");
}

static void h_500_boom([[maybe_unused]] const SummaHttpRequest* req,
                       SummaHttpResponse*                       resp,
                       [[maybe_unused]] uint32_t                worker_id,
                       [[maybe_unused]] void*                   worker_tls,
                       [[maybe_unused]] void*                   userdata) {
    resp->status = 500;
    summa_http_response_set_body_cstr(resp, "boom");
}

/* ── Test 1: Request-ID & Structured Access Logging ───────────────────────── */

void test_request_id_and_structured_log(void) {
    SummaLogConfig lcfg = summa_log_config_default("http");
    lcfg.min_level      = SUMMA_LOG_TRACE;

    SCOPED_RING(ring, 16u)
    SCOPED_LOGGER(logger, summa_log_create(&lcfg))
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT(ring != nullptr && logger != nullptr && router != nullptr);
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(logger, ring, SUMMA_LOG_TRACE, SUMMA_LOG_FMT_JSON, false));

        SummaHttpRequestIdConfig     rid_cfg = summa_http_request_id_config_default();
        SummaHttpStructuredLogConfig log_cfg = summa_http_structured_log_config_default(logger);
        log_cfg.trust_proxy                  = true;

        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_request_id_middleware, &rid_cfg));
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_structured_log_middleware, &log_cfg));
        SUMMA_TEST_ASSERT(summa_http_router_get(router, "/ok", h_echo_rid, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(router, "/boom", h_500_boom, nullptr));

        /* 1. Auto-generated UUIDv7 request ID */
        SCOPED_HTTP_REQ(req1)
        SCOPED_HTTP_RESP(resp1) {
            SUMMA_TEST_ASSERT(
                parse_raw_req("GET /ok?page=2 HTTP/1.1\r\nHost: x\r\nX-Forwarded-For: 10.0.0.5\r\n\r\n", req1));
            snprintf(req1->remote_addr, sizeof(req1->remote_addr), "127.0.0.1:9999");
            summa_http_router_dispatch(router, req1, resp1, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, resp1->status);
            SUMMA_TEST_ASSERT(summa_http_request_id(req1) == nullptr);
            const char* hdr_rid = find_resp_hdr(resp1, "X-Request-Id");
            SUMMA_TEST_ASSERT(hdr_rid != nullptr);
            SUMMA_TEST_ASSERT_EQ_STR(hdr_rid, resp1->body);
            SummaUuid u = {0};
            SUMMA_TEST_ASSERT(summa_uuid_parse_cstr(hdr_rid, &u) && summa_uuid_version(u) == 7u);
        }

        /* 2. Propagate valid incoming X-Request-Id & reject malformed injection attempt */
        SCOPED_HTTP_REQ(req2)
        SCOPED_HTTP_RESP(resp2) {
            SUMMA_TEST_ASSERT(
                parse_raw_req("GET /ok HTTP/1.1\r\nHost: x\r\nX-Request-Id: trace-abc-123\r\n\r\n", req2));
            summa_http_router_dispatch(router, req2, resp2, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ_STR("trace-abc-123", resp2->body);
            SUMMA_TEST_ASSERT_EQ_STR("trace-abc-123", find_resp_hdr(resp2, "X-Request-Id"));
        }

        SCOPED_HTTP_REQ(req_bad)
        SCOPED_HTTP_RESP(resp_bad) {
            SUMMA_TEST_ASSERT(
                parse_raw_req("GET /ok HTTP/1.1\r\nHost: x\r\nX-Request-Id: bad with space\r\n\r\n", req_bad));
            summa_http_router_dispatch(router, req_bad, resp_bad, 0u, nullptr);
            SUMMA_TEST_ASSERT(strcmp(resp_bad->body, "bad with space") != 0);
            SummaUuid u = {0};
            SUMMA_TEST_ASSERT(summa_uuid_parse_cstr(resp_bad->body, &u));
        }

        /* 3. 404 -> WARN and 500 -> ERROR structured log records */
        SCOPED_HTTP_REQ(req404)
        SCOPED_HTTP_RESP(resp404) {
            SUMMA_TEST_ASSERT(parse_raw_req("GET /missing HTTP/1.1\r\nHost: x\r\n\r\n", req404));
            summa_http_router_dispatch(router, req404, resp404, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(404, resp404->status);
        }

        SCOPED_HTTP_REQ(req500)
        SCOPED_HTTP_RESP(resp500) {
            SUMMA_TEST_ASSERT(parse_raw_req("GET /boom HTTP/1.1\r\nHost: x\r\n\r\n", req500));
            summa_http_router_dispatch(router, req500, resp500, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(500, resp500->status);
        }

        /* Verify NDJSON log ring entries via strict JSON parser */
        SUMMA_TEST_ASSERT_EQ(5u, summa_log_ring_count(ring));
        SCOPED_STR(line0, nullptr) {
            size_t llen = 0u;
            SUMMA_TEST_ASSERT(summa_log_ring_get(ring, 0u, &line0, &llen));
            SCOPED_JSON_PARSE(jr, line0, llen) {
                SUMMA_TEST_ASSERT(jr.ok && jr.value.type == SUMMA_JSON_OBJECT);
                const SummaJsonValue* j = &jr.value;
                SUMMA_TEST_ASSERT_EQ_STR("info", summa_json_object_get(j, "level")->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("GET", summa_json_object_get(j, "method")->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("/ok", summa_json_object_get(j, "path")->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("page=2", summa_json_object_get(j, "query")->as.string.data);
                SUMMA_TEST_ASSERT_EQ_STR("10.0.0.5", summa_json_object_get(j, "remote")->as.string.data);
                SUMMA_TEST_ASSERT_EQ(200, (int)summa_json_object_get(j, "status")->as.number);
                SUMMA_TEST_ASSERT(summa_json_object_get(j, "request_id") != nullptr);
                SUMMA_TEST_ASSERT(summa_json_object_get(j, "duration_ms")->as.number >= 0.0);
            }
        }
        SCOPED_STR(line3, nullptr) {
            SUMMA_TEST_ASSERT(summa_log_ring_get(ring, 3u, &line3, nullptr));
            SUMMA_TEST_ASSERT(strstr(line3, "\"level\":\"warn\"") != nullptr);
            SUMMA_TEST_ASSERT(strstr(line3, "\"status\":404") != nullptr);
        }
        SCOPED_STR(line4, nullptr) {
            SUMMA_TEST_ASSERT(summa_log_ring_get(ring, 4u, &line4, nullptr));
            SUMMA_TEST_ASSERT(strstr(line4, "\"level\":\"error\"") != nullptr);
            SUMMA_TEST_ASSERT(strstr(line4, "\"status\":500") != nullptr);
        }
    }

    /* ULID request-ID mode */
    SCOPED_ROUTER(ulid_router) {
        SummaHttpRequestIdConfig ucfg = summa_http_request_id_config_default();
        ucfg.trust_incoming           = false;
        ucfg.use_ulid                 = true;
        SUMMA_TEST_ASSERT(summa_http_router_use(ulid_router, summa_http_request_id_middleware, &ucfg));
        SUMMA_TEST_ASSERT(summa_http_router_get(ulid_router, "/id", h_echo_rid, nullptr));

        SCOPED_HTTP_REQ(req)
        SCOPED_HTTP_RESP(resp) {
            SUMMA_TEST_ASSERT(parse_raw_req("GET /id HTTP/1.1\r\nHost: x\r\nX-Request-Id: ignore-me\r\n\r\n", req));
            summa_http_router_dispatch(ulid_router, req, resp, 0u, nullptr);
            SummaUlid ul = {0};
            SUMMA_TEST_ASSERT(strcmp(resp->body, "ignore-me") != 0);
            SUMMA_TEST_ASSERT(summa_ulid_parse_cstr(resp->body, &ul));
        }
    }
}

/* ── Test 2: Deterministic Rate Limiter, Eviction & Thread Safety ─────────── */

static bool custom_api_key_extractor(const SummaHttpRequest* req, char* out_key, size_t out_cap, void* ctx) {
    const char* hdr_name = (const char*)ctx;
    const char* val      = summa_http_request_header(req, hdr_name);
    if (!val || !*val)
        return false;
    snprintf(out_key, out_cap, "api:%s", val);
    return true;
}

typedef struct {
    SummaHttpRateLimiter* rl;
    atomic_int*           allowed_count;
} RlThreadArg;

static void* rl_burst_worker(void* arg) {
    RlThreadArg* w = (RlThreadArg*)arg;
    for (int i = 0; i < 50; ++i) {
        SummaHttpRateLimitDecision d = summa_http_rate_limiter_allow(w->rl, "shared-hot-key");
        if (d.allowed)
            atomic_fetch_add(w->allowed_count, 1);
    }
    return nullptr;
}

void test_rate_limiter_deterministic_and_eviction(void) {
    int64_t                  fake_ms = 1000;
    SummaHttpRateLimitConfig cfg     = summa_http_rate_limit_config_default(2.0, 3.0);
    cfg.max_keys                     = 3u;
    cfg.stale_ms                     = 1000;
    cfg.now_ms_fn                    = fake_clock_fn;
    cfg.now_ms_ctx                   = &fake_ms;

    SUMMA_TEST_ASSERT(summa_http_rate_limiter_create(nullptr) == nullptr);
    SummaHttpRateLimitConfig bad = summa_http_rate_limit_config_default(0.0, 1.0);
    SUMMA_TEST_ASSERT(summa_http_rate_limiter_create(&bad) == nullptr);

    SCOPED_LIMITER(rl, &cfg) {
        SUMMA_TEST_ASSERT(rl != nullptr);

        /* Burst 3 consumed at t=1000 */
        SummaHttpRateLimitDecision d = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(d.allowed && d.limit == 3u && d.remaining == 2u && d.retry_after_sec == 0u);
        d = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(d.allowed && d.remaining == 1u);
        d = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(d.allowed && d.remaining == 0u);
        d = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(!d.allowed && d.remaining == 0u && d.retry_after_sec >= 1u && d.reset_ms > 0);

        /* Advance 500 ms @ 2/sec -> 1 token refilled */
        fake_ms = 1500;
        d       = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(d.allowed && d.remaining == 0u);
        d = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(!d.allowed);

        /* Advance 5000 ms -> capped at burst=3 */
        fake_ms = 6500;
        d       = summa_http_rate_limiter_allow(rl, "k1");
        SUMMA_TEST_ASSERT(d.allowed && d.remaining == 2u);

        /* LRU eviction within max_keys = 3 */
        SUMMA_TEST_ASSERT(summa_http_rate_limiter_allow(rl, "k2").allowed);
        SUMMA_TEST_ASSERT(summa_http_rate_limiter_allow(rl, "k3").allowed);
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_rate_limiter_bucket_count(rl));

        /* Touch k1 at t=6600 so k2 (at t=6500) becomes LRU; insert k4 -> k2 evicted */
        fake_ms = 6600;
        SUMMA_TEST_ASSERT(summa_http_rate_limiter_allow(rl, "k1").allowed);
        SUMMA_TEST_ASSERT(summa_http_rate_limiter_allow(rl, "k4").allowed);
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_rate_limiter_bucket_count(rl));
        /* k2 returns at full burst (remaining=2) because its exhausted/old bucket was evicted */
        d = summa_http_rate_limiter_allow(rl, "k2");
        SUMMA_TEST_ASSERT(d.allowed && d.remaining == 2u);

        /* Stale sweep removes all 3 buckets once now - last_seen >= stale_ms */
        fake_ms = 8000;
        SUMMA_TEST_ASSERT(summa_http_rate_limiter_allow(rl, "k5").allowed);
        SUMMA_TEST_ASSERT_EQ(1u, summa_http_rate_limiter_bucket_count(rl));
        summa_http_rate_limiter_reset(rl);
        SUMMA_TEST_ASSERT_EQ(0u, summa_http_rate_limiter_bucket_count(rl));
    }

    /* Port stripping for IPv4 & IPv6 + proxy forwarding + middleware 429 headers */
    SummaHttpRateLimitConfig ip_cfg = summa_http_rate_limit_config_default(0.1, 2.0);
    ip_cfg.now_ms_fn                = fake_clock_fn;
    ip_cfg.now_ms_ctx               = &fake_ms;
    ip_cfg.trust_proxy              = true;

    SCOPED_LIMITER(ip_rl, &ip_cfg)
    SCOPED_ROUTER(r) {
        SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_rate_limit_middleware, ip_rl));
        SUMMA_TEST_ASSERT(summa_http_router_get(r, "/ping", h_echo_rid, nullptr));

        SCOPED_HTTP_REQ(q1)
        SCOPED_HTTP_RESP(p1)
        SCOPED_HTTP_REQ(q2)
        SCOPED_HTTP_RESP(p2)
        SCOPED_HTTP_REQ(q3)
        SCOPED_HTTP_RESP(p3) {
            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\n\r\n", q1));
            snprintf(q1->remote_addr, sizeof(q1->remote_addr), "192.0.2.10:1111");
            summa_http_router_dispatch(r, q1, p1, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, p1->status);
            SUMMA_TEST_ASSERT_EQ_STR("1", find_resp_hdr(p1, "X-RateLimit-Remaining"));

            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\n\r\n", q2));
            snprintf(q2->remote_addr, sizeof(q2->remote_addr), "192.0.2.10:2222");
            summa_http_router_dispatch(r, q2, p2, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, p2->status);
            SUMMA_TEST_ASSERT_EQ_STR("0", find_resp_hdr(p2, "X-RateLimit-Remaining"));

            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\n\r\n", q3));
            snprintf(q3->remote_addr, sizeof(q3->remote_addr), "192.0.2.10:3333");
            summa_http_router_dispatch(r, q3, p3, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(429, p3->status);
            SUMMA_TEST_ASSERT(find_resp_hdr(p3, "Retry-After") != nullptr);
            SUMMA_TEST_ASSERT_EQ_STR("0", find_resp_hdr(p3, "X-RateLimit-Remaining"));
        }

        /* IPv6 [::1]:4000 & unbracketed ::1:54321 share bucket "::1" */
        SCOPED_HTTP_REQ(v6a)
        SCOPED_HTTP_RESP(v6pa)
        SCOPED_HTTP_REQ(v6b)
        SCOPED_HTTP_RESP(v6pb) {
            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\n\r\n", v6a));
            snprintf(v6a->remote_addr, sizeof(v6a->remote_addr), "[::1]:4000");
            summa_http_router_dispatch(r, v6a, v6pa, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, v6pa->status);
            SUMMA_TEST_ASSERT_EQ_STR("1", find_resp_hdr(v6pa, "X-RateLimit-Remaining"));

            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\n\r\n", v6b));
            snprintf(v6b->remote_addr, sizeof(v6b->remote_addr), "::1:54321");
            summa_http_router_dispatch(r, v6b, v6pb, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, v6pb->status);
            SUMMA_TEST_ASSERT_EQ_STR("0", find_resp_hdr(v6pb, "X-RateLimit-Remaining"));
        }

        /* X-Forwarded-For extraction when trust_proxy = true */
        SCOPED_HTTP_REQ(px)
        SCOPED_HTTP_RESP(pxp) {
            SUMMA_TEST_ASSERT(
                parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\nX-Forwarded-For: 203.0.113.9, 10.0.0.1\r\n\r\n", px));
            snprintf(px->remote_addr, sizeof(px->remote_addr), "192.0.2.10:9999");
            summa_http_router_dispatch(r, px, pxp, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, pxp->status);
            SUMMA_TEST_ASSERT_EQ_STR("1", find_resp_hdr(pxp, "X-RateLimit-Remaining"));
        }
    }

    /* Custom key_fn override */
    SummaHttpRateLimitConfig key_cfg = summa_http_rate_limit_config_default(1.0, 1.0);
    key_cfg.key_fn                   = custom_api_key_extractor;
    key_cfg.key_ctx                  = (void*)"X-Api-Key";
    key_cfg.now_ms_fn                = fake_clock_fn;
    key_cfg.now_ms_ctx               = &fake_ms;

    SCOPED_LIMITER(krl, &key_cfg)
    SCOPED_ROUTER(kr) {
        SUMMA_TEST_ASSERT(summa_http_router_use(kr, summa_http_rate_limit_middleware, krl));
        SUMMA_TEST_ASSERT(summa_http_router_get(kr, "/ping", h_echo_rid, nullptr));
        SCOPED_HTTP_REQ(ka)
        SCOPED_HTTP_RESP(pa)
        SCOPED_HTTP_REQ(kb)
        SCOPED_HTTP_RESP(pb) {
            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\nX-Api-Key: tenantA\r\n\r\n", ka));
            summa_http_router_dispatch(kr, ka, pa, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, pa->status);

            SUMMA_TEST_ASSERT(parse_raw_req("GET /ping HTTP/1.1\r\nHost: x\r\nX-Api-Key: tenantB\r\n\r\n", kb));
            summa_http_router_dispatch(kr, kb, pb, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, pb->status);
        }
    }

    /* Multi-threaded burst exactness: 4 threads x 50 attempts @ burst = 100 */
    SummaHttpRateLimitConfig mt_cfg = summa_http_rate_limit_config_default(0.01, 100.0);
    mt_cfg.now_ms_fn                = fake_clock_fn;
    mt_cfg.now_ms_ctx               = &fake_ms;
    SCOPED_LIMITER(mt_rl, &mt_cfg) {
        atomic_int  allowed = 0;
        pthread_t   tids[4];
        RlThreadArg args[4];
        for (int t = 0; t < 4; ++t) {
            args[t] = (RlThreadArg){.rl = mt_rl, .allowed_count = &allowed};
            SUMMA_TEST_ASSERT_EQ(0, pthread_create(&tids[t], nullptr, rl_burst_worker, &args[t]));
        }
        for (int t = 0; t < 4; ++t)
            SUMMA_TEST_ASSERT_EQ(0, pthread_join(tids[t], nullptr));
        SUMMA_TEST_ASSERT_EQ(100, atomic_load(&allowed));
    }
}

/* ── Test 3: Server-Side KV Sessions, Rotation, Sliding TTL & WAL Crypto ──── */

static void h_sess_me(const SummaHttpRequest*   req,
                      SummaHttpResponse*        resp,
                      [[maybe_unused]] uint32_t worker_id,
                      [[maybe_unused]] void*    worker_tls,
                      [[maybe_unused]] void*    userdata) {
    SummaHttpSession* s = summa_http_session(req);
    resp->status        = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    if (!s || !summa_http_session_is_active(s)) {
        summa_http_response_set_body_cstr(resp, "anon");
        return;
    }
    const char* d = summa_http_session_data_cstr(s);
    summa_http_response_set_body_cstr(resp, d ? d : "");
}

static void h_sess_login(const SummaHttpRequest*   req,
                         SummaHttpResponse*        resp,
                         [[maybe_unused]] uint32_t worker_id,
                         [[maybe_unused]] void*    worker_tls,
                         [[maybe_unused]] void*    userdata) {
    SummaHttpSession* s = summa_http_session(req);
    SUMMA_TEST_ASSERT(s != nullptr);
    SUMMA_TEST_ASSERT(summa_http_session_set_cstr(s, "{\"user\":\"alice\"}"));
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, summa_http_session_id(s));
}

static void h_sess_rotate(const SummaHttpRequest*   req,
                          SummaHttpResponse*        resp,
                          [[maybe_unused]] uint32_t worker_id,
                          [[maybe_unused]] void*    worker_tls,
                          [[maybe_unused]] void*    userdata) {
    SummaHttpSession* s = summa_http_session(req);
    SUMMA_TEST_ASSERT(s != nullptr && summa_http_session_is_active(s));
    SUMMA_TEST_ASSERT(summa_http_session_rotate(s));
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, summa_http_session_id(s));
}

static void h_sess_logout(const SummaHttpRequest*   req,
                          SummaHttpResponse*        resp,
                          [[maybe_unused]] uint32_t worker_id,
                          [[maybe_unused]] void*    worker_tls,
                          [[maybe_unused]] void*    userdata) {
    SummaHttpSession* s = summa_http_session(req);
    SUMMA_TEST_ASSERT(s != nullptr);
    summa_http_session_destroy(s);
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, "logged_out");
}

void test_kv_sessions_lifecycle_and_rotation(void) {
    int64_t        kv_ms   = 10000;
    SummaKvOptions kv_opts = summa_kv_options_default();
    kv_opts.now_ms_fn      = fake_clock_fn;
    kv_opts.now_ms_ctx     = &kv_ms;

    SummaKv* raw_kv = nullptr;
    SUMMA_TEST_ASSERT_EQ(SUMMA_KV_OK, summa_kv_open(":memory:", &kv_opts, &raw_kv));

    SCOPED_KV(kv, raw_kv) {
        SummaHttpSessionConfig scfg = summa_http_session_config_default(kv);
        scfg.ttl_ms                 = 10000;
        scfg.sliding_ttl            = true;

        SUMMA_TEST_ASSERT(summa_http_session_store_create(nullptr) == nullptr);

        SCOPED_SESS_STORE(store, &scfg)
        SCOPED_ROUTER(r) {
            SUMMA_TEST_ASSERT(store != nullptr);
            SUMMA_TEST_ASSERT(summa_http_router_use(r, summa_http_session_middleware, store));
            SUMMA_TEST_ASSERT(summa_http_router_get(r, "/me", h_sess_me, nullptr));
            SUMMA_TEST_ASSERT(summa_http_router_post(r, "/login", h_sess_login, nullptr));
            SUMMA_TEST_ASSERT(summa_http_router_post(r, "/rotate", h_sess_rotate, nullptr));
            SUMMA_TEST_ASSERT(summa_http_router_post(r, "/logout", h_sess_logout, nullptr));

            /* Anonymous -> no Set-Cookie */
            SCOPED_HTTP_REQ(q0)
            SCOPED_HTTP_RESP(p0) {
                SUMMA_TEST_ASSERT(parse_raw_req("GET /me HTTP/1.1\r\nHost: x\r\n\r\n", q0));
                summa_http_router_dispatch(r, q0, p0, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("anon", p0->body);
                SUMMA_TEST_ASSERT(find_resp_hdr(p0, "Set-Cookie") == nullptr);
            }

            /* Invalid / forged cookie lengths or non-hex are safely ignored */
            SCOPED_HTTP_REQ(qbad)
            SCOPED_HTTP_RESP(pbad) {
                SUMMA_TEST_ASSERT(
                    parse_raw_req("GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=short-bad!\r\n\r\n", qbad));
                summa_http_router_dispatch(r, qbad, pbad, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("anon", pbad->body);
            }

            /* Login mints 48-hex HttpOnly SameSite=Lax cookie */
            char sid1[64] = {0};
            SCOPED_HTTP_REQ(ql)
            SCOPED_HTTP_RESP(pl) {
                SUMMA_TEST_ASSERT(parse_raw_req("POST /login HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n", ql));
                summa_http_router_dispatch(r, ql, pl, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ(48u, strlen(pl->body));
                snprintf(sid1, sizeof(sid1), "%s", pl->body);
                const char* sc = find_resp_hdr(pl, "Set-Cookie");
                SUMMA_TEST_ASSERT(sc != nullptr);
                SUMMA_TEST_ASSERT(strstr(sc, sid1) != nullptr);
                SUMMA_TEST_ASSERT(strstr(sc, "HttpOnly") != nullptr);
                SUMMA_TEST_ASSERT(strstr(sc, "SameSite=Lax") != nullptr);
                SUMMA_TEST_ASSERT(strstr(sc, "Path=/") != nullptr);
            }

            /* Read at t + 6000 refreshes sliding TTL (+10000 => expires at 26000) */
            kv_ms = 16000;
            SCOPED_HTTP_REQ(qm1)
            SCOPED_HTTP_RESP(pm1) {
                char req_txt[256];
                snprintf(
                    req_txt, sizeof(req_txt), "GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\n\r\n", sid1);
                SUMMA_TEST_ASSERT(parse_raw_req(req_txt, qm1));
                summa_http_router_dispatch(r, qm1, pm1, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("{\"user\":\"alice\"}", pm1->body);
                SUMMA_TEST_ASSERT(find_resp_hdr(pm1, "Set-Cookie") == nullptr);
            }

            /* Read at t=22000 (past original t=20000 expiry) still alive due to sliding TTL */
            kv_ms         = 22000;
            char sid2[64] = {0};
            SCOPED_HTTP_REQ(qr)
            SCOPED_HTTP_RESP(pr) {
                char req_txt[256];
                snprintf(req_txt,
                         sizeof(req_txt),
                         "POST /rotate HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\nContent-Length: 0\r\n\r\n",
                         sid1);
                SUMMA_TEST_ASSERT(parse_raw_req(req_txt, qr));
                summa_http_router_dispatch(r, qr, pr, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ(48u, strlen(pr->body));
                snprintf(sid2, sizeof(sid2), "%s", pr->body);
                SUMMA_TEST_ASSERT(strcmp(sid1, sid2) != 0);
                SUMMA_TEST_ASSERT(strstr(find_resp_hdr(pr, "Set-Cookie"), sid2) != nullptr);
            }

            /* Old sid1 is now dead; new sid2 keeps user data */
            SCOPED_HTTP_REQ(qold)
            SCOPED_HTTP_RESP(pold)
            SCOPED_HTTP_REQ(qnew)
            SCOPED_HTTP_RESP(pnew) {
                char req_old[256], req_new[256];
                snprintf(
                    req_old, sizeof(req_old), "GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\n\r\n", sid1);
                snprintf(
                    req_new, sizeof(req_new), "GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\n\r\n", sid2);
                SUMMA_TEST_ASSERT(parse_raw_req(req_old, qold));
                summa_http_router_dispatch(r, qold, pold, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("anon", pold->body);

                SUMMA_TEST_ASSERT(parse_raw_req(req_new, qnew));
                summa_http_router_dispatch(r, qnew, pnew, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("{\"user\":\"alice\"}", pnew->body);
            }

            /* Expiry after TTL invalidates sid2 */
            kv_ms = 35000;
            SCOPED_HTTP_REQ(qexp)
            SCOPED_HTTP_RESP(pexp) {
                char req_txt[256];
                snprintf(
                    req_txt, sizeof(req_txt), "GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\n\r\n", sid2);
                SUMMA_TEST_ASSERT(parse_raw_req(req_txt, qexp));
                summa_http_router_dispatch(r, qexp, pexp, 0u, nullptr);
                SUMMA_TEST_ASSERT_EQ_STR("anon", pexp->body);
            }
        }
    }

    /* ChaCha20-Poly1305 encrypted WAL persistence + explicit destroy clears KV & emits Max-Age=0 */
    SCOPED_TEMP_PATH(wal, "sess") {
        uint8_t key[32] = {0x42u};
        SUMMA_TEST_ASSERT(summa_crypto_random_bytes(key, sizeof(key)));

        SummaKvOptions eopts = summa_kv_options_default();
        eopts.encrypted      = true;
        memcpy(eopts.encryption_key, key, sizeof(key));

        char     sid_wal[64] = {0};
        SummaKv* wal1        = nullptr;
        SUMMA_TEST_ASSERT_EQ(SUMMA_KV_OK, summa_kv_open(wal.path, &eopts, &wal1));
        SCOPED_KV(k1, wal1) {
            SummaHttpSessionConfig sc = summa_http_session_config_default(k1);
            SCOPED_SESS_STORE(st1, &sc)
            SCOPED_ROUTER(r1) {
                SUMMA_TEST_ASSERT(summa_http_router_use(r1, summa_http_session_middleware, st1));
                SUMMA_TEST_ASSERT(summa_http_router_post(r1, "/login", h_sess_login, nullptr));
                SCOPED_HTTP_REQ(ql)
                SCOPED_HTTP_RESP(pl) {
                    SUMMA_TEST_ASSERT(
                        parse_raw_req("POST /login HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n", ql));
                    summa_http_router_dispatch(r1, ql, pl, 0u, nullptr);
                    snprintf(sid_wal, sizeof(sid_wal), "%s", pl->body);
                }
            }
        }

        /* Reopen encrypted WAL and verify persistence + logout deletion */
        SummaKv* wal2 = nullptr;
        SUMMA_TEST_ASSERT_EQ(SUMMA_KV_OK, summa_kv_open(wal.path, &eopts, &wal2));
        SCOPED_KV(k2, wal2) {
            SummaHttpSessionConfig sc = summa_http_session_config_default(k2);
            SCOPED_SESS_STORE(st2, &sc)
            SCOPED_ROUTER(r2) {
                SUMMA_TEST_ASSERT(summa_http_router_use(r2, summa_http_session_middleware, st2));
                SUMMA_TEST_ASSERT(summa_http_router_get(r2, "/me", h_sess_me, nullptr));
                SUMMA_TEST_ASSERT(summa_http_router_post(r2, "/logout", h_sess_logout, nullptr));

                SCOPED_HTTP_REQ(qm)
                SCOPED_HTTP_RESP(pm) {
                    char req_txt[256];
                    snprintf(req_txt,
                             sizeof(req_txt),
                             "GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\n\r\n",
                             sid_wal);
                    SUMMA_TEST_ASSERT(parse_raw_req(req_txt, qm));
                    summa_http_router_dispatch(r2, qm, pm, 0u, nullptr);
                    SUMMA_TEST_ASSERT_EQ_STR("{\"user\":\"alice\"}", pm->body);
                }

                SCOPED_HTTP_REQ(qo)
                SCOPED_HTTP_RESP(po) {
                    char req_txt[256];
                    snprintf(req_txt,
                             sizeof(req_txt),
                             "POST /logout HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\nContent-Length: 0\r\n\r\n",
                             sid_wal);
                    SUMMA_TEST_ASSERT(parse_raw_req(req_txt, qo));
                    summa_http_router_dispatch(r2, qo, po, 0u, nullptr);
                    SUMMA_TEST_ASSERT_EQ_STR("logged_out", po->body);
                    const char* clr = find_resp_hdr(po, "Set-Cookie");
                    SUMMA_TEST_ASSERT(clr != nullptr && strstr(clr, "Max-Age=0") != nullptr);
                }

                SCOPED_HTTP_REQ(qa)
                SCOPED_HTTP_RESP(pa) {
                    char req_txt[256];
                    snprintf(req_txt,
                             sizeof(req_txt),
                             "GET /me HTTP/1.1\r\nHost: x\r\nCookie: summa_sid=%s\r\n\r\n",
                             sid_wal);
                    SUMMA_TEST_ASSERT(parse_raw_req(req_txt, qa));
                    summa_http_router_dispatch(r2, qa, pa, 0u, nullptr);
                    SUMMA_TEST_ASSERT_EQ_STR("anon", pa->body);
                }
            }
        }
    }
}

/* ── Test 4: Security Headers & Body-Size Limit ───────────────────────────── */

static void h_custom_xfo(const SummaHttpRequest*   req,
                         SummaHttpResponse*        resp,
                         [[maybe_unused]] uint32_t worker_id,
                         [[maybe_unused]] void*    worker_tls,
                         [[maybe_unused]] void*    userdata) {
    resp->status = 200;
    summa_http_response_set_header(resp, "X-Frame-Options", "SAMEORIGIN");
    summa_http_response_set_body(resp, req->body ? req->body : "", req->body_len);
}

void test_security_headers_and_body_limit(void) {
    SCOPED_ROUTER(r1) {
        SummaHttpBodyLimitConfig       lim = {.max_bytes = 16u};
        SummaHttpSecurityHeadersConfig sec = summa_http_security_headers_config_default();
        sec.content_security_policy        = "default-src 'self'";
        sec.strict_transport_security      = "max-age=63072000; includeSubDomains";
        sec.permissions_policy             = "geolocation=()";

        SUMMA_TEST_ASSERT(summa_http_router_use(r1, summa_http_security_headers_middleware, &sec));
        SUMMA_TEST_ASSERT(summa_http_router_use(r1, summa_http_body_limit_middleware, &lim));
        SUMMA_TEST_ASSERT(summa_http_router_post(r1, "/up", h_custom_xfo, nullptr));

        /* Exact 16 bytes -> allowed, handler X-Frame-Options preserved */
        SCOPED_HTTP_REQ(qok)
        SCOPED_HTTP_RESP(pok) {
            SUMMA_TEST_ASSERT(
                parse_raw_req("POST /up HTTP/1.1\r\nHost: x\r\nContent-Length: 16\r\n\r\n0123456789abcdef", qok));
            summa_http_router_dispatch(r1, qok, pok, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, pok->status);
            SUMMA_TEST_ASSERT_EQ_STR("nosniff", find_resp_hdr(pok, "X-Content-Type-Options"));
            SUMMA_TEST_ASSERT_EQ_STR("SAMEORIGIN", find_resp_hdr(pok, "X-Frame-Options"));
            SUMMA_TEST_ASSERT_EQ_STR("strict-origin-when-cross-origin", find_resp_hdr(pok, "Referrer-Policy"));
            SUMMA_TEST_ASSERT_EQ_STR("default-src 'self'", find_resp_hdr(pok, "Content-Security-Policy"));
            SUMMA_TEST_ASSERT_EQ_STR("max-age=63072000; includeSubDomains",
                                     find_resp_hdr(pok, "Strict-Transport-Security"));
            SUMMA_TEST_ASSERT_EQ_STR("geolocation=()", find_resp_hdr(pok, "Permissions-Policy"));
        }

        /* 17 bytes -> 413 Content Too Large */
        SCOPED_HTTP_REQ(qbig)
        SCOPED_HTTP_RESP(pbig) {
            SUMMA_TEST_ASSERT(
                parse_raw_req("POST /up HTTP/1.1\r\nHost: x\r\nContent-Length: 17\r\n\r\n0123456789abcdefG", qbig));
            summa_http_router_dispatch(r1, qbig, pbig, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(413, pbig->status);
            SUMMA_TEST_ASSERT_EQ_STR("{\"error\":\"content_too_large\"}", pbig->body);
            SUMMA_TEST_ASSERT_EQ_STR("nosniff", find_resp_hdr(pbig, "X-Content-Type-Options"));
        }
    }

    /* preserve_existing = false overwrites handler header */
    SCOPED_ROUTER(r2) {
        SummaHttpSecurityHeadersConfig sec = summa_http_security_headers_config_default();
        sec.preserve_existing              = false;
        SUMMA_TEST_ASSERT(summa_http_router_use(r2, summa_http_security_headers_middleware, &sec));
        SUMMA_TEST_ASSERT(summa_http_router_post(r2, "/up", h_custom_xfo, nullptr));

        SCOPED_HTTP_REQ(q)
        SCOPED_HTTP_RESP(p) {
            SUMMA_TEST_ASSERT(parse_raw_req("POST /up HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\n\r\nhi", q));
            summa_http_router_dispatch(r2, q, p, 0u, nullptr);
            SUMMA_TEST_ASSERT_EQ(200, p->status);
            SUMMA_TEST_ASSERT_EQ_STR("DENY", find_resp_hdr(p, "X-Frame-Options"));
        }
    }
}

/* ── Test 5: Live Stacked Multi-Threaded SummaHttpServer ──────────────────── */

void test_live_stacked_c_router_server(void) {
    SummaKvOptions kv_opts = summa_kv_options_default();
    SummaKv*       live_kv = nullptr;
    SUMMA_TEST_ASSERT_EQ(SUMMA_KV_OK, summa_kv_open(":memory:", &kv_opts, &live_kv));

    SummaLogConfig lcfg = summa_log_config_default("live-http");
    lcfg.min_level      = SUMMA_LOG_INFO;

    SummaHttpSessionConfig   scfg  = summa_http_session_config_default(live_kv);
    SummaHttpRateLimitConfig rlcfg = summa_http_rate_limit_config_default(1000.0, 20.0);
    rlcfg.key_fn                   = custom_api_key_extractor;
    rlcfg.key_ctx                  = (void*)"X-Rate-Key";

    SCOPED_KV(kv_guard, live_kv)
    SCOPED_RING(lring, 32u)
    SCOPED_LOGGER(llogger, summa_log_create(&lcfg))
    SCOPED_LIMITER(lrl, &rlcfg)
    SCOPED_SESS_STORE(lst, &scfg)
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(llogger, lring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON, false));
        SummaHttpStructuredLogConfig slog = summa_http_structured_log_config_default(llogger);
        SummaHttpBodyLimitConfig     blim = {.max_bytes = 64u};

        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_request_id_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_structured_log_middleware, &slog));
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_security_headers_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_body_limit_middleware, &blim));
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_rate_limit_middleware, lrl));
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_session_middleware, lst));

        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/login", h_sess_login, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(router, "/me", h_sess_me, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/rotate", h_sess_rotate, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/logout", h_sess_logout, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_post(router, "/upload", h_custom_xfo, nullptr));

        SummaHttpServerConfig srv_cfg = summa_http_server_config_default();
        srv_cfg.host                  = "127.0.0.1";
        srv_cfg.port                  = 0u;
        srv_cfg.thread_count          = 2u;
        srv_cfg.handler               = summa_http_router_handler;
        srv_cfg.handler_userdata      = router;

        SCOPED_SERVER(srv, summa_http_server_create(&srv_cfg)) {
            SUMMA_TEST_ASSERT(srv != nullptr);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            char   resp[4096];
            size_t rlen     = 0u;
            char   sid1[64] = {0};
            char   sid2[64] = {0};

            /* Login */
            const char* r_login = "POST /login HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 0\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, r_login, strlen(r_login), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "200 OK") != nullptr);
            char sc_hdr[256] = {0};
            SUMMA_TEST_ASSERT(extract_header_value(resp, "Set-Cookie", sc_hdr, sizeof(sc_hdr)));
            const char* eq = strchr(sc_hdr, '=');
            SUMMA_TEST_ASSERT(eq != nullptr);
            snprintf(sid1, sizeof(sid1), "%.48s", eq + 1);
            SUMMA_TEST_ASSERT_EQ(48u, strlen(sid1));

            /* /me with valid session + explicit X-Request-Id */
            char req[512];
            snprintf(
                req,
                sizeof(req),
                "GET /me HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: summa_sid=%s\r\nX-Request-Id: cli-trace-99\r\n\r\n",
                sid1);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "{\"user\":\"alice\"}") != nullptr);
            char rid_hdr[128] = {0};
            SUMMA_TEST_ASSERT(extract_header_value(resp, "X-Request-Id", rid_hdr, sizeof(rid_hdr)));
            SUMMA_TEST_ASSERT_EQ_STR("cli-trace-99", rid_hdr);

            /* /rotate -> sid2 */
            snprintf(req,
                     sizeof(req),
                     "POST /rotate HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: summa_sid=%s\r\nContent-Length: 0\r\n\r\n",
                     sid1);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(extract_header_value(resp, "Set-Cookie", sc_hdr, sizeof(sc_hdr)));
            eq = strchr(sc_hdr, '=');
            SUMMA_TEST_ASSERT(eq != nullptr);
            snprintf(sid2, sizeof(sid2), "%.48s", eq + 1);
            SUMMA_TEST_ASSERT(strcmp(sid1, sid2) != 0);

            /* Old sid1 -> anon; new sid2 -> authenticated */
            snprintf(req, sizeof(req), "GET /me HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: summa_sid=%s\r\n\r\n", sid1);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "\r\n\r\nanon") != nullptr);

            snprintf(req, sizeof(req), "GET /me HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: summa_sid=%s\r\n\r\n", sid2);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "{\"user\":\"alice\"}") != nullptr);

            /* /logout -> Max-Age=0, /me -> anon */
            snprintf(req,
                     sizeof(req),
                     "POST /logout HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: summa_sid=%s\r\nContent-Length: 0\r\n\r\n",
                     sid2);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "Max-Age=0") != nullptr);

            snprintf(req, sizeof(req), "GET /me HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: summa_sid=%s\r\n\r\n", sid2);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "\r\n\r\nanon") != nullptr);

            /* Oversized /upload (100 bytes > 64) -> 413 */
            char big_body[101];
            memset(big_body, 'A', 100u);
            big_body[100] = '\0';
            snprintf(req,
                     sizeof(req),
                     "POST /upload HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 100\r\n\r\n%s",
                     big_body);
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req, strlen(req), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "413 Content Too Large") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "X-Content-Type-Options: nosniff") != nullptr);

            /* Destroy server inside block so worker threads finish all ring writes before inspection */
            summa_http_server_stop(srv);
        }

        size_t log_cnt = summa_log_ring_count(lring);
        SUMMA_TEST_ASSERT(log_cnt >= 8u);
        bool saw_cli_trace = false;
        for (size_t i = 0u; i < log_cnt; ++i) {
            SCOPED_STR(line, nullptr) {
                if (summa_log_ring_get(lring, i, &line, nullptr) &&
                    strstr(line, "\"request_id\":\"cli-trace-99\"") != nullptr) {
                    saw_cli_trace = true;
                }
            }
        }
        SUMMA_TEST_ASSERT(saw_cli_trace);
    }
}

/* ── Test 6: (summa http) Scheme Middleware Extension + Live Server ───────── */

void test_scheme_middleware_extension_live(void) {
    SUMMA_TEST_ASSERT(summa_http_scheme_register_extension(summa_http_middleware_scheme_register));

    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        SCOPED_SCM_VAL(port_val) {
            const char* setup_expr = "(define lim (http-rate-limiter-create 0.05 2 64)) "
                                     "(define base-handler "
                                     "  (lambda (req) "
                                     "    (http-response 200 "
                                     "                   '((\"Content-Type\" . \"text/plain\")) "
                                     "                   (string-append \"id=\" (http-request-id req) \" body=\" "
                                     "(http-request-body req))))) "
                                     "(define stacked "
                                     "  (wrap-request-id "
                                     "    (wrap-security-headers "
                                     "      (wrap-body-limit "
                                     "        (wrap-rate-limit base-handler lim '((header-key . \"X-Client\"))) "
                                     "        24) "
                                     "      '((csp . \"default-src 'none'\"))))) "
                                     "(define mw-srv "
                                     "  (make-web-server "
                                     "    (list (cons 'port 0) (cons 'threads 2) (cons 'handler stacked)))) "
                                     "(web-server-start! mw-srv) "
                                     "(web-server-port mw-srv)";

            SummaSchemeError err = summa_scheme_eval_cstr(env, setup_expr, &port_val);
            if (err.had)
                printf("  Scheme mw setup error: %s\n", err.message ? err.message : "unknown");
            SUMMA_TEST_ASSERT(!err.had);

            int64_t port_i64 = 0;
            SUMMA_TEST_ASSERT(summa_scheme_number_to_i64(&port_val, &port_i64) && port_i64 > 0);
            uint16_t port = (uint16_t)port_i64;

            char   resp[4096];
            size_t rlen = 0u;

            /* 1. Valid request c1 -> 200, Remaining=1, X-Request-Id echoed, security headers present */
            const char* req1 = "POST / HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Client: c1\r\n"
                               "X-Request-Id: scm-rid-1\r\nContent-Length: 5\r\n\r\nhello";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req1, strlen(req1), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "id=scm-rid-1 body=hello") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "X-Request-Id: scm-rid-1") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "X-Content-Type-Options: nosniff") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Content-Security-Policy: default-src 'none'") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "X-RateLimit-Remaining: 1") != nullptr);

            /* 2. Oversized body (>24B) for c2 -> 413 with security headers + generated UUIDv7 X-Request-Id */
            const char* req2 = "POST / HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Client: c2\r\n"
                               "Content-Length: 30\r\n\r\n012345678901234567890123456789";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req2, strlen(req2), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "413 Content Too Large") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "X-Content-Type-Options: nosniff") != nullptr);
            char gen_rid[128] = {0};
            SUMMA_TEST_ASSERT(extract_header_value(resp, "X-Request-Id", gen_rid, sizeof(gen_rid)));
            SUMMA_TEST_ASSERT_EQ(36u, strlen(gen_rid));

            /* 3. Second allowed request for c1 -> 200, Remaining=0 */
            const char* req3 = "POST / HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Client: c1\r\nContent-Length: 2\r\n\r\nok";
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req3, strlen(req3), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "X-RateLimit-Remaining: 0") != nullptr);

            /* 4. Third request for c1 -> 429 Too Many Requests across worker isolates */
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, req3, strlen(req3), resp, sizeof(resp), &rlen));
            SUMMA_TEST_ASSERT(strstr(resp, "429 Too Many Requests") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Retry-After:") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "{\"error\":\"too_many_requests\"}") != nullptr);

            SCOPED_SCM_VAL(stop_res) {
                SUMMA_TEST_ASSERT(
                    !summa_scheme_eval_cstr(
                         env, "(begin (web-server-destroy! mw-srv) (http-rate-limiter-destroy! lim))", &stop_res)
                         .had);
            }
        }
        summa_http_scheme_shutdown_all();
        summa_http_middleware_scheme_shutdown_all();
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_middleware", argc, argv);
    SUMMA_TEST_RUN(test_request_id_and_structured_log);
    SUMMA_TEST_RUN(test_rate_limiter_deterministic_and_eviction);
    SUMMA_TEST_RUN(test_kv_sessions_lifecycle_and_rotation);
    SUMMA_TEST_RUN(test_security_headers_and_body_limit);
    SUMMA_TEST_RUN(test_live_stacked_c_router_server);
    SUMMA_TEST_RUN(test_scheme_middleware_extension_live);
    return summa_test_end();
}
