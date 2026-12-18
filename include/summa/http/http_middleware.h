#ifndef SUMMA_HTTP_MIDDLEWARE_H
#define SUMMA_HTTP_MIDDLEWARE_H

/*
 * summa/http/http_middleware.h — Production HTTP middlewares for SummaHttpRouter
 *                                and optional (summa http) Scheme bindings:
 *   - Request-ID generation/propagation (UUIDv7 / ULID, injection-safe)
 *   - Structured access logging via summa/log/log.h
 *   - Thread-safe token-bucket rate limiter (bounded buckets, stale+LRU eviction)
 *   - Server-side KV-backed HTTP sessions (summa/kv, 192-bit CSPRNG IDs, rotate)
 *   - Security hardening headers & 413 body-size limit guard
 *
 * Single-file STB-style C23 library. Zero external dependencies.
 * Built on summa/crypto, summa/http, summa/http/http_headers,
 * summa/http/http_router, summa/kv, summa/log, summa/time, and summa/uuid.
 *
 * Define SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION in one translation unit (plus
 * dependency implementations) before including this header.
 * Optionally define SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION in one
 * translation unit for the (summa http) Scheme extension.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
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
#include <summa/kv/kv.h>
#include <summa/log/log.h>
#include <summa/time/time.h>
#include <summa/uuid/uuid.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_REQUEST_ID_MAX_LEN 128u
#define SUMMA_HTTP_SESSION_ID_BYTES 24u
#define SUMMA_HTTP_SESSION_ID_LEN 48u
#define SUMMA_HTTP_RATE_LIMIT_DEFAULT_MAX_KEYS 4096u
#define SUMMA_HTTP_RATE_LIMIT_DEFAULT_STALE_MS INT64_C(300000)

/* ── Types: Request-ID Middleware ─────────────────────────────────────────── */

typedef struct SummaHttpRequestIdConfig {
    const char* header_name;    /* default "X-Request-Id" */
    bool        trust_incoming; /* validate and reuse incoming header when present */
    bool        use_ulid;       /* false => UUIDv7 (default), true => 26-char ULID */
    bool        echo_response;  /* attach resolved ID header to response */
} SummaHttpRequestIdConfig;

/* ── Types: Structured Access Logging Middleware ──────────────────────────── */

typedef struct SummaHttpStructuredLogConfig {
    SummaLogger*  logger;           /* required destination logger */
    SummaLogLevel info_level;       /* status < 400 (default INFO) */
    SummaLogLevel client_err_level; /* status 400..499 (default WARN) */
    SummaLogLevel server_err_level; /* status >= 500 (default ERROR) */
    bool          log_query;        /* emit non-empty query string */
    bool          trust_proxy;      /* resolve Forwarded/X-Forwarded-For client IP */
    const char*   message;          /* default "http_request" */
} SummaHttpStructuredLogConfig;

/* ── Types: Token-Bucket Rate Limiter ─────────────────────────────────────── */

typedef bool (*SummaHttpRateKeyFn)(const SummaHttpRequest* req, char* out_key, size_t out_cap, void* ctx);
typedef int64_t (*SummaHttpNowMsFn)(void* ctx);

typedef struct SummaHttpRateLimitConfig {
    double             rate_per_sec; /* required sustained refill rate (> 0) */
    double             burst;        /* bucket capacity (<= 0 => ceil(rate_per_sec)) */
    size_t             max_keys;     /* 0 => SUMMA_HTTP_RATE_LIMIT_DEFAULT_MAX_KEYS */
    int64_t            stale_ms;     /* <= 0 => SUMMA_HTTP_RATE_LIMIT_DEFAULT_STALE_MS */
    bool               trust_proxy;  /* honor Forwarded/X-Forwarded-For when deriving key */
    bool               set_headers;  /* emit X-RateLimit-* and Retry-After headers */
    SummaHttpRateKeyFn key_fn;       /* optional custom key derivation override */
    void*              key_ctx;
    SummaHttpNowMsFn   now_ms_fn; /* optional deterministic clock source (ms) */
    void*              now_ms_ctx;
} SummaHttpRateLimitConfig;

typedef struct SummaHttpRateLimitDecision {
    bool     allowed;
    uint32_t limit;
    uint32_t remaining;
    uint32_t retry_after_sec;
    int64_t  reset_ms;
} SummaHttpRateLimitDecision;

typedef struct SummaHttpRateLimiter SummaHttpRateLimiter;

/* ── Types: KV-Backed HTTP Sessions ───────────────────────────────────────── */

typedef struct SummaHttpSessionConfig {
    SummaKv*               kv;          /* caller-owned store; must outlive session store */
    const char*            key_prefix;  /* default "sess:" */
    const char*            cookie_name; /* default "summa_sid" */
    int64_t                ttl_ms;      /* default 3600000 (1 hour); <= 0 => no KV TTL expiry */
    bool                   sliding_ttl; /* refresh KV TTL on session read */
    SummaHttpSetCookieOpts cookie_opts; /* Path=/, HttpOnly, SameSite=Lax by default */
} SummaHttpSessionConfig;

typedef struct SummaHttpSessionStore SummaHttpSessionStore;
typedef struct SummaHttpSession      SummaHttpSession;

/* ── Types: Security Headers & Body-Size Guard ────────────────────────────── */

typedef struct SummaHttpSecurityHeadersConfig {
    const char* content_type_options;      /* default "nosniff" */
    const char* frame_options;             /* default "DENY" */
    const char* referrer_policy;           /* default "strict-origin-when-cross-origin" */
    const char* content_security_policy;   /* optional */
    const char* strict_transport_security; /* optional */
    const char* permissions_policy;        /* optional */
    bool        preserve_existing;         /* do not overwrite headers already set by handler */
} SummaHttpSecurityHeadersConfig;

typedef struct SummaHttpBodyLimitConfig {
    size_t max_bytes;
} SummaHttpBodyLimitConfig;

/* ── API: Request-ID Middleware ───────────────────────────────────────────── */

SummaHttpRequestIdConfig summa_http_request_id_config_default(void);
const char*              summa_http_request_id(const SummaHttpRequest* req);
void                     summa_http_request_id_middleware(const SummaHttpRequest* req,
                                                          SummaHttpResponse*      resp,
                                                          uint32_t                worker_id,
                                                          void*                   worker_tls,
                                                          SummaHttpNextFn         next,
                                                          const SummaHttpNext*    next_ctx,
                                                          void*                   mw_ctx);

/* ── API: Structured Access Logging Middleware ────────────────────────────── */

SummaHttpStructuredLogConfig summa_http_structured_log_config_default(SummaLogger* logger);
void                         summa_http_structured_log_middleware(const SummaHttpRequest* req,
                                                                  SummaHttpResponse*      resp,
                                                                  uint32_t                worker_id,
                                                                  void*                   worker_tls,
                                                                  SummaHttpNextFn         next,
                                                                  const SummaHttpNext*    next_ctx,
                                                                  void*                   mw_ctx);

/* ── API: Token-Bucket Rate Limiter ───────────────────────────────────────── */

SummaHttpRateLimitConfig   summa_http_rate_limit_config_default(double rate_per_sec, double burst);
SummaHttpRateLimiter*      summa_http_rate_limiter_create(const SummaHttpRateLimitConfig* cfg);
void                       summa_http_rate_limiter_destroy(SummaHttpRateLimiter* rl);
SummaHttpRateLimitDecision summa_http_rate_limiter_allow(SummaHttpRateLimiter* rl, const char* key);
size_t                     summa_http_rate_limiter_bucket_count(SummaHttpRateLimiter* rl);
void                       summa_http_rate_limiter_reset(SummaHttpRateLimiter* rl);
void                       summa_http_rate_limit_middleware(const SummaHttpRequest* req,
                                                            SummaHttpResponse*      resp,
                                                            uint32_t                worker_id,
                                                            void*                   worker_tls,
                                                            SummaHttpNextFn         next,
                                                            const SummaHttpNext*    next_ctx,
                                                            void*                   mw_ctx);

/* ── API: KV-Backed HTTP Sessions ─────────────────────────────────────────── */

SummaHttpSessionConfig summa_http_session_config_default(SummaKv* kv);
SummaHttpSessionStore* summa_http_session_store_create(const SummaHttpSessionConfig* cfg);
void                   summa_http_session_store_destroy(SummaHttpSessionStore* store);

SummaHttpSession* summa_http_session(const SummaHttpRequest* req);
const char*       summa_http_session_id(const SummaHttpSession* s);
bool              summa_http_session_is_active(const SummaHttpSession* s);
const uint8_t*    summa_http_session_data(const SummaHttpSession* s, size_t* out_len);
const char*       summa_http_session_data_cstr(const SummaHttpSession* s);
bool              summa_http_session_set(SummaHttpSession* s, const uint8_t* data, size_t len);
bool              summa_http_session_set_cstr(SummaHttpSession* s, const char* cstr);
bool              summa_http_session_rotate(SummaHttpSession* s);
void              summa_http_session_destroy(SummaHttpSession* s);

void summa_http_session_middleware(const SummaHttpRequest* req,
                                   SummaHttpResponse*      resp,
                                   uint32_t                worker_id,
                                   void*                   worker_tls,
                                   SummaHttpNextFn         next,
                                   const SummaHttpNext*    next_ctx,
                                   void*                   mw_ctx);

/* ── API: Security Headers & Body-Size Guard ──────────────────────────────── */

SummaHttpSecurityHeadersConfig summa_http_security_headers_config_default(void);
void                           summa_http_security_headers_middleware(const SummaHttpRequest* req,
                                                                      SummaHttpResponse*      resp,
                                                                      uint32_t                worker_id,
                                                                      void*                   worker_tls,
                                                                      SummaHttpNextFn         next,
                                                                      const SummaHttpNext*    next_ctx,
                                                                      void*                   mw_ctx);

void summa_http_body_limit_middleware(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx);

#endif /* SUMMA_HTTP_MIDDLEWARE_H */

/* ── Optional Scheme Bindings Declaration ─────────────────────────────────── */
#if (defined(SUMMA_SCHEME_H) || defined(SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION)) && \
    !defined(SUMMA_HTTP_MIDDLEWARE_SCHEME_DECL)
#define SUMMA_HTTP_MIDDLEWARE_SCHEME_DECL
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
bool summa_http_middleware_scheme_register(SummaSchemeEnvironment env);
void summa_http_middleware_scheme_shutdown_all(void);
#endif

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION
#ifndef SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION_ONCE

#include <arpa/inet.h>
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Shared Internal Helpers ──────────────────────────────────────────────── */

static char* summa_http_mw__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static bool summa_http_mw__ci_eq(const char* a, const char* b) {
    if (!a || !b)
        return a == b;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_http_mw__resp_has_header(const SummaHttpResponse* resp, const char* name) {
    if (!resp || !name)
        return false;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (resp->headers[i].name && summa_http_mw__ci_eq(resp->headers[i].name, name))
            return true;
    }
    return false;
}

static void summa_http_mw__strip_port(const char* raw, char* out, size_t out_cap) {
    if (!out || out_cap == 0u)
        return;
    if (!raw || !*raw) {
        snprintf(out, out_cap, "unknown");
        return;
    }

    size_t len = strlen(raw);
    if (raw[0] == '[') {
        const char* rb = memchr(raw + 1u, ']', len - 1u);
        if (rb) {
            size_t ip_len = (size_t)(rb - (raw + 1u));
            if (ip_len > 0u && ip_len < out_cap) {
                memcpy(out, raw + 1u, ip_len);
                out[ip_len] = '\0';
                return;
            }
        }
    }

    size_t colons = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (raw[i] == ':')
            colons++;
    }

    if (colons == 1u) {
        const char* colon   = strchr(raw, ':');
        size_t      ip_len  = (size_t)(colon - raw);
        bool        all_dig = true;
        for (const char* p = colon + 1; *p; ++p) {
            if (!isdigit((unsigned char)*p)) {
                all_dig = false;
                break;
            }
        }
        if (all_dig && colon[1] != '\0' && ip_len > 0u) {
            snprintf(out, out_cap, "%.*s", (int)ip_len, raw);
            return;
        }
    } else if (colons >= 2u) {
        struct in6_addr a6;
        if (inet_pton(AF_INET6, raw, &a6) == 1) {
            snprintf(out, out_cap, "%s", raw);
            return;
        }
        const char* last_colon = strrchr(raw, ':');
        if (last_colon && last_colon[1] != '\0') {
            bool all_dig = true;
            for (const char* p = last_colon + 1; *p; ++p) {
                if (!isdigit((unsigned char)*p)) {
                    all_dig = false;
                    break;
                }
            }
            if (all_dig) {
                size_t prefix_len = (size_t)(last_colon - raw);
                if (prefix_len > 0u && prefix_len < 64u) {
                    char cand[64];
                    memcpy(cand, raw, prefix_len);
                    cand[prefix_len] = '\0';
                    if (inet_pton(AF_INET6, cand, &a6) == 1) {
                        snprintf(out, out_cap, "%s", cand);
                        return;
                    }
                }
            }
        }
    }

    snprintf(out, out_cap, "%s", raw);
}

/* ── Request-ID Middleware ────────────────────────────────────────────────── */

typedef struct SummaHttpReqIdSlot {
    const SummaHttpRequest* req;
    char                    id[SUMMA_HTTP_REQUEST_ID_MAX_LEN + 1u];
} SummaHttpReqIdSlot;

static _Thread_local SummaHttpReqIdSlot g_summa_http_req_id_tls = {0};

static bool summa_http_mw__valid_req_id(const char* s) {
    if (!s || !*s)
        return false;
    size_t n = 0u;
    for (; s[n] != '\0'; ++n) {
        unsigned char c = (unsigned char)s[n];
        if (c < 0x21u || c > 0x7Eu || n >= SUMMA_HTTP_REQUEST_ID_MAX_LEN)
            return false;
    }
    return n >= 1u;
}

SummaHttpRequestIdConfig summa_http_request_id_config_default(void) {
    return (SummaHttpRequestIdConfig){
        .header_name    = "X-Request-Id",
        .trust_incoming = true,
        .use_ulid       = false,
        .echo_response  = true,
    };
}

const char* summa_http_request_id(const SummaHttpRequest* req) {
    if (!req || g_summa_http_req_id_tls.req != req || g_summa_http_req_id_tls.id[0] == '\0')
        return nullptr;
    return g_summa_http_req_id_tls.id;
}

void summa_http_request_id_middleware(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx) {
    SummaHttpRequestIdConfig cfg =
        mw_ctx ? *(const SummaHttpRequestIdConfig*)mw_ctx : summa_http_request_id_config_default();
    const char* hdr_name = (cfg.header_name && *cfg.header_name) ? cfg.header_name : "X-Request-Id";

    char        id_buf[SUMMA_HTTP_REQUEST_ID_MAX_LEN + 1u] = {0};
    const char* incoming = (cfg.trust_incoming && req) ? summa_http_request_header(req, hdr_name) : nullptr;
    if (summa_http_mw__valid_req_id(incoming)) {
        snprintf(id_buf, sizeof(id_buf), "%s", incoming);
    } else if (cfg.use_ulid) {
        SummaUlid ul = {0};
        if (summa_ulid_new(&ul))
            summa_ulid_format(ul, id_buf, sizeof(id_buf));
    } else {
        SummaUuid u = {0};
        if (summa_uuid_v7(&u))
            summa_uuid_format(u, id_buf, sizeof(id_buf));
    }

    if (id_buf[0] == '\0')
        snprintf(id_buf, sizeof(id_buf), "req-fallback");

    if (cfg.echo_response && resp)
        summa_http_response_set_header(resp, hdr_name, id_buf);

    SummaHttpReqIdSlot prev     = g_summa_http_req_id_tls;
    g_summa_http_req_id_tls.req = req;
    snprintf(g_summa_http_req_id_tls.id, sizeof(g_summa_http_req_id_tls.id), "%s", id_buf);

    if (next)
        next(req, resp, worker_id, worker_tls, next_ctx);

    g_summa_http_req_id_tls = prev;

    if (cfg.echo_response && resp)
        summa_http_response_set_header(resp, hdr_name, id_buf);
}

/* ── Structured Access Logging Middleware ─────────────────────────────────── */

SummaHttpStructuredLogConfig summa_http_structured_log_config_default(SummaLogger* logger) {
    return (SummaHttpStructuredLogConfig){
        .logger           = logger,
        .info_level       = SUMMA_LOG_INFO,
        .client_err_level = SUMMA_LOG_WARN,
        .server_err_level = SUMMA_LOG_ERROR,
        .log_query        = true,
        .trust_proxy      = false,
        .message          = "http_request",
    };
}

void summa_http_structured_log_middleware(const SummaHttpRequest* req,
                                          SummaHttpResponse*      resp,
                                          uint32_t                worker_id,
                                          void*                   worker_tls,
                                          SummaHttpNextFn         next,
                                          const SummaHttpNext*    next_ctx,
                                          void*                   mw_ctx) {
    const SummaHttpStructuredLogConfig* cfg = (const SummaHttpStructuredLogConfig*)mw_ctx;
    if (!cfg || !cfg->logger) {
        if (next)
            next(req, resp, worker_id, worker_tls, next_ctx);
        return;
    }

    SummaStopwatch sw = summa_stopwatch_start();
    if (next)
        next(req, resp, worker_id, worker_tls, next_ctx);
    double elapsed_ms = summa_stopwatch_elapsed_ms(&sw);

    int           status = (resp && resp->status >= 100 && resp->status <= 599) ? resp->status : 200;
    SummaLogLevel lvl    = cfg->info_level;
    if (status >= 500)
        lvl = cfg->server_err_level;
    else if (status >= 400)
        lvl = cfg->client_err_level;

    char remote_buf[128] = "unknown";
    if (cfg->trust_proxy && req) {
        SummaHttpClientOrigin origin = {0};
        if (summa_http_request_forwarded_origin(req, &origin) && origin.client_ip && *origin.client_ip) {
            summa_http_mw__strip_port(origin.client_ip, remote_buf, sizeof(remote_buf));
        } else if (req->remote_addr[0]) {
            summa_http_mw__strip_port(req->remote_addr, remote_buf, sizeof(remote_buf));
        }
        summa_http_client_origin_free(&origin);
    } else if (req && req->remote_addr[0]) {
        summa_http_mw__strip_port(req->remote_addr, remote_buf, sizeof(remote_buf));
    }

    SummaLogField fields[8];
    size_t        fc = 0u;
    fields[fc++]     = SUMMA_LOG_STR("method", (req && req->method) ? req->method : "");
    fields[fc++]     = SUMMA_LOG_STR("path", (req && req->path) ? req->path : "/");
    fields[fc++]     = SUMMA_LOG_I64("status", (int64_t)status);
    fields[fc++]     = SUMMA_LOG_U64("bytes", resp ? (uint64_t)resp->body_len : 0u);
    fields[fc++]     = SUMMA_LOG_F64("duration_ms", elapsed_ms);
    fields[fc++]     = SUMMA_LOG_STR("remote", remote_buf);

    const char* rid = summa_http_request_id(req);
    if (rid && *rid)
        fields[fc++] = SUMMA_LOG_STR("request_id", rid);

    if (cfg->log_query && req && req->query && req->query[0] != '\0')
        fields[fc++] = SUMMA_LOG_STR("query", req->query);

    const char* msg = (cfg->message && *cfg->message) ? cfg->message : "http_request";
    summa_log_emit_loc(cfg->logger, lvl, nullptr, 0, msg, fields, fc);
}

/* ── Thread-Safe Token-Bucket Rate Limiter ────────────────────────────────── */

typedef struct SummaHttpRateBucket {
    char*    key;
    uint64_t hash;
    double   tokens;
    int64_t  last_refill_ms;
    int64_t  last_seen_ms;
    uint64_t seq;
} SummaHttpRateBucket;

struct SummaHttpRateLimiter {
    pthread_mutex_t          mu;
    SummaHttpRateLimitConfig cfg;
    SummaHttpRateBucket*     buckets;
    size_t                   count;
    size_t                   cap;
    int32_t*                 slots; /* -1 = empty, -2 = tombstone, >= 0 = bucket idx */
    size_t                   slots_cap;
    size_t                   tombstones;
    uint64_t                 seq;
};

static uint64_t summa_http_rl__fnv1a(const char* s) {
    uint64_t h = UINT64_C(14695981039346656037);
    for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
        h ^= (uint64_t)(*p);
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static int64_t summa_http_rl__now_ms(const SummaHttpRateLimiter* rl) {
    if (rl->cfg.now_ms_fn)
        return rl->cfg.now_ms_fn(rl->cfg.now_ms_ctx);
    return summa_time_monotonic_ns() / SUMMA_TIME_NS_PER_MS;
}

static bool summa_http_rl__rehash(SummaHttpRateLimiter* rl, size_t min_slots) {
    size_t ncap = 64u;
    while (ncap < min_slots)
        ncap *= 2u;
    int32_t* ns = malloc(ncap * sizeof(int32_t));
    if (!ns)
        return false;
    for (size_t i = 0u; i < ncap; ++i)
        ns[i] = -1;

    size_t mask = ncap - 1u;
    for (size_t i = 0u; i < rl->count; ++i) {
        size_t pos = (size_t)(rl->buckets[i].hash & mask);
        while (ns[pos] != -1)
            pos = (pos + 1u) & mask;
        ns[pos] = (int32_t)i;
    }

    free(rl->slots);
    rl->slots      = ns;
    rl->slots_cap  = ncap;
    rl->tombstones = 0u;
    return true;
}

static ssize_t summa_http_rl__find(const SummaHttpRateLimiter* rl, const char* key, uint64_t h) {
    if (!rl->slots || rl->slots_cap == 0u)
        return -1;
    size_t mask = rl->slots_cap - 1u;
    size_t pos  = (size_t)(h & mask);
    for (size_t step = 0u; step < rl->slots_cap; ++step) {
        int32_t slot = rl->slots[pos];
        if (slot == -1)
            return -1;
        if (slot >= 0) {
            size_t idx = (size_t)slot;
            if (rl->buckets[idx].hash == h && strcmp(rl->buckets[idx].key, key) == 0)
                return (ssize_t)idx;
        }
        pos = (pos + 1u) & mask;
    }
    return -1;
}

static void summa_http_rl__evict_if_full(SummaHttpRateLimiter* rl, int64_t now_ms) {
    if (rl->count < rl->cfg.max_keys)
        return;

    /* Pass 1: sweep all stale buckets past stale_ms. */
    size_t keep = 0u;
    for (size_t i = 0u; i < rl->count; ++i) {
        int64_t age = now_ms - rl->buckets[i].last_seen_ms;
        if (age >= rl->cfg.stale_ms) {
            free(rl->buckets[i].key);
        } else {
            rl->buckets[keep++] = rl->buckets[i];
        }
    }
    if (keep < rl->count) {
        rl->count = keep;
        summa_http_rl__rehash(rl, rl->count * 2u + 8u);
        return;
    }

    /* Pass 2: none stale; evict the single LRU bucket (lowest last_seen_ms, seq tie-break). */
    size_t victim = 0u;
    for (size_t i = 1u; i < rl->count; ++i) {
        if (rl->buckets[i].last_seen_ms < rl->buckets[victim].last_seen_ms ||
            (rl->buckets[i].last_seen_ms == rl->buckets[victim].last_seen_ms &&
             rl->buckets[i].seq < rl->buckets[victim].seq)) {
            victim = i;
        }
    }
    free(rl->buckets[victim].key);
    if (victim + 1u < rl->count)
        rl->buckets[victim] = rl->buckets[rl->count - 1u];
    rl->count--;
    summa_http_rl__rehash(rl, rl->count * 2u + 8u);
}

static bool
summa_http_rl__insert(SummaHttpRateLimiter* rl, const char* key, uint64_t h, int64_t now_ms, size_t* out_idx) {
    summa_http_rl__evict_if_full(rl, now_ms);

    if (rl->count == rl->cap) {
        size_t ncap = rl->cap ? rl->cap * 2u : 64u;
        if (ncap > rl->cfg.max_keys)
            ncap = rl->cfg.max_keys;
        if (ncap <= rl->count)
            ncap = rl->count + 1u;
        SummaHttpRateBucket* nb = realloc(rl->buckets, ncap * sizeof(*nb));
        if (!nb)
            return false;
        rl->buckets = nb;
        rl->cap     = ncap;
    }

    if ((rl->count + rl->tombstones + 1u) * 2u >= rl->slots_cap) {
        if (!summa_http_rl__rehash(rl, (rl->count + 1u) * 4u))
            return false;
    }

    char* kcopy = summa_http_mw__strdup_n(key, strlen(key));
    if (!kcopy)
        return false;

    size_t idx       = rl->count++;
    rl->buckets[idx] = (SummaHttpRateBucket){
        .key            = kcopy,
        .hash           = h,
        .tokens         = rl->cfg.burst,
        .last_refill_ms = now_ms,
        .last_seen_ms   = now_ms,
        .seq            = ++rl->seq,
    };

    size_t mask = rl->slots_cap - 1u;
    size_t pos  = (size_t)(h & mask);
    while (rl->slots[pos] >= 0)
        pos = (pos + 1u) & mask;
    if (rl->slots[pos] == -2)
        rl->tombstones--;
    rl->slots[pos] = (int32_t)idx;

    *out_idx = idx;
    return true;
}

SummaHttpRateLimitConfig summa_http_rate_limit_config_default(double rate_per_sec, double burst) {
    return (SummaHttpRateLimitConfig){
        .rate_per_sec = rate_per_sec,
        .burst        = burst,
        .max_keys     = SUMMA_HTTP_RATE_LIMIT_DEFAULT_MAX_KEYS,
        .stale_ms     = SUMMA_HTTP_RATE_LIMIT_DEFAULT_STALE_MS,
        .trust_proxy  = false,
        .set_headers  = true,
        .key_fn       = nullptr,
        .key_ctx      = nullptr,
        .now_ms_fn    = nullptr,
        .now_ms_ctx   = nullptr,
    };
}

SummaHttpRateLimiter* summa_http_rate_limiter_create(const SummaHttpRateLimitConfig* cfg) {
    if (!cfg || !isfinite(cfg->rate_per_sec) || cfg->rate_per_sec <= 0.0)
        return nullptr;

    SummaHttpRateLimitConfig norm = *cfg;
    if (!isfinite(norm.burst) || norm.burst <= 0.0)
        norm.burst = ceil(norm.rate_per_sec);
    if (norm.burst < 1.0)
        norm.burst = 1.0;
    if (norm.max_keys == 0u)
        norm.max_keys = SUMMA_HTTP_RATE_LIMIT_DEFAULT_MAX_KEYS;
    if (norm.stale_ms <= 0)
        norm.stale_ms = SUMMA_HTTP_RATE_LIMIT_DEFAULT_STALE_MS;

    SummaHttpRateLimiter* rl = calloc(1u, sizeof(*rl));
    if (!rl)
        return nullptr;
    if (pthread_mutex_init(&rl->mu, nullptr) != 0) {
        free(rl);
        return nullptr;
    }
    rl->cfg = norm;

    size_t init_cap = norm.max_keys < 64u ? norm.max_keys : 64u;
    rl->buckets     = calloc(init_cap, sizeof(*rl->buckets));
    rl->cap         = rl->buckets ? init_cap : 0u;
    if (!rl->buckets || !summa_http_rl__rehash(rl, init_cap * 2u)) {
        free(rl->buckets);
        free(rl->slots);
        pthread_mutex_destroy(&rl->mu);
        free(rl);
        return nullptr;
    }
    return rl;
}

void summa_http_rate_limiter_destroy(SummaHttpRateLimiter* rl) {
    if (!rl)
        return;
    pthread_mutex_lock(&rl->mu);
    for (size_t i = 0u; i < rl->count; ++i)
        free(rl->buckets[i].key);
    free(rl->buckets);
    free(rl->slots);
    rl->buckets = nullptr;
    rl->slots   = nullptr;
    rl->count   = 0u;
    pthread_mutex_unlock(&rl->mu);
    pthread_mutex_destroy(&rl->mu);
    free(rl);
}

SummaHttpRateLimitDecision summa_http_rate_limiter_allow(SummaHttpRateLimiter* rl, const char* key) {
    SummaHttpRateLimitDecision out = {0};
    if (!rl || !key || !*key) {
        out.retry_after_sec = 1u;
        return out;
    }

    uint32_t limit = (uint32_t)floor(rl->cfg.burst);
    if (limit == 0u)
        limit = 1u;
    out.limit = limit;

    uint64_t h = summa_http_rl__fnv1a(key);

    pthread_mutex_lock(&rl->mu);
    int64_t now_ms = summa_http_rl__now_ms(rl);
    ssize_t found  = summa_http_rl__find(rl, key, h);
    size_t  idx    = 0u;
    if (found >= 0) {
        idx = (size_t)found;
    } else if (!summa_http_rl__insert(rl, key, h, now_ms, &idx)) {
        pthread_mutex_unlock(&rl->mu);
        out.retry_after_sec = 1u;
        return out;
    }

    SummaHttpRateBucket* b = &rl->buckets[idx];
    if (now_ms > b->last_refill_ms) {
        double elapsed_sec = (double)(now_ms - b->last_refill_ms) / 1000.0;
        b->tokens          = fmin(rl->cfg.burst, b->tokens + elapsed_sec * rl->cfg.rate_per_sec);
        b->last_refill_ms  = now_ms;
    }
    b->last_seen_ms = now_ms;
    b->seq          = ++rl->seq;

    if (b->tokens >= 1.0) {
        b->tokens -= 1.0;
        out.allowed         = true;
        out.remaining       = (uint32_t)floor(b->tokens);
        out.retry_after_sec = 0u;
    } else {
        out.allowed         = false;
        out.remaining       = 0u;
        double wait_sec     = (1.0 - b->tokens) / rl->cfg.rate_per_sec;
        double ceil_sec     = ceil(wait_sec);
        out.retry_after_sec = ceil_sec < 1.0 ? 1u : (uint32_t)ceil_sec;
    }

    double missing = rl->cfg.burst - b->tokens;
    out.reset_ms   = missing > 0.0 ? (int64_t)ceil((missing / rl->cfg.rate_per_sec) * 1000.0) : 0;
    pthread_mutex_unlock(&rl->mu);
    return out;
}

size_t summa_http_rate_limiter_bucket_count(SummaHttpRateLimiter* rl) {
    if (!rl)
        return 0u;
    pthread_mutex_lock(&rl->mu);
    size_t c = rl->count;
    pthread_mutex_unlock(&rl->mu);
    return c;
}

void summa_http_rate_limiter_reset(SummaHttpRateLimiter* rl) {
    if (!rl)
        return;
    pthread_mutex_lock(&rl->mu);
    for (size_t i = 0u; i < rl->count; ++i)
        free(rl->buckets[i].key);
    rl->count = 0u;
    summa_http_rl__rehash(rl, rl->slots_cap ? rl->slots_cap : 64u);
    pthread_mutex_unlock(&rl->mu);
}

void summa_http_rate_limit_middleware(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx) {
    SummaHttpRateLimiter* rl = (SummaHttpRateLimiter*)mw_ctx;
    if (!rl) {
        if (next)
            next(req, resp, worker_id, worker_tls, next_ctx);
        return;
    }

    char key_buf[256] = "unknown";
    bool got_key      = false;
    if (rl->cfg.key_fn && req)
        got_key = rl->cfg.key_fn(req, key_buf, sizeof(key_buf), rl->cfg.key_ctx);

    if (!got_key && rl->cfg.trust_proxy && req) {
        SummaHttpClientOrigin origin = {0};
        if (summa_http_request_forwarded_origin(req, &origin) && origin.client_ip && *origin.client_ip) {
            summa_http_mw__strip_port(origin.client_ip, key_buf, sizeof(key_buf));
            got_key = true;
        }
        summa_http_client_origin_free(&origin);
    }

    if (!got_key && req && req->remote_addr[0]) {
        summa_http_mw__strip_port(req->remote_addr, key_buf, sizeof(key_buf));
        got_key = true;
    }

    if (!got_key || key_buf[0] == '\0')
        snprintf(key_buf, sizeof(key_buf), "unknown");

    SummaHttpRateLimitDecision d = summa_http_rate_limiter_allow(rl, key_buf);

    char hdr_limit[32];
    char hdr_rem[32];
    char hdr_reset[32];
    char hdr_retry[32];
    snprintf(hdr_limit, sizeof(hdr_limit), "%u", d.limit);
    snprintf(hdr_rem, sizeof(hdr_rem), "%u", d.remaining);
    int64_t reset_sec = d.reset_ms > 0 ? (d.reset_ms + 999) / 1000 : 0;
    snprintf(hdr_reset, sizeof(hdr_reset), "%lld", (long long)reset_sec);
    snprintf(hdr_retry, sizeof(hdr_retry), "%u", d.retry_after_sec);

    if (!d.allowed) {
        if (resp) {
            resp->status = 429;
            summa_http_response_set_header(resp, "Content-Type", "application/json; charset=utf-8");
            if (rl->cfg.set_headers) {
                summa_http_response_set_header(resp, "X-RateLimit-Limit", hdr_limit);
                summa_http_response_set_header(resp, "X-RateLimit-Remaining", hdr_rem);
                summa_http_response_set_header(resp, "X-RateLimit-Reset", hdr_reset);
                summa_http_response_set_header(resp, "Retry-After", hdr_retry);
            }
            summa_http_response_set_body_cstr(resp, "{\"error\":\"too_many_requests\"}");
        }
        return;
    }

    if (next)
        next(req, resp, worker_id, worker_tls, next_ctx);

    if (rl->cfg.set_headers && resp) {
        summa_http_response_set_header(resp, "X-RateLimit-Limit", hdr_limit);
        summa_http_response_set_header(resp, "X-RateLimit-Remaining", hdr_rem);
        summa_http_response_set_header(resp, "X-RateLimit-Reset", hdr_reset);
    }
}

/* ── Server-Side KV-Backed HTTP Sessions ──────────────────────────────────── */

struct SummaHttpSessionStore {
    SummaHttpSessionConfig cfg;
    char*                  key_prefix;
    size_t                 key_prefix_len;
    char*                  cookie_name;
    char*                  cookie_path;
    char*                  cookie_domain;
    char*                  cookie_expires;
};

struct SummaHttpSession {
    SummaHttpSessionStore* store;
    char                   id[SUMMA_HTTP_SESSION_ID_LEN + 1u];
    char                   orig_id[SUMMA_HTTP_SESSION_ID_LEN + 1u];
    bool                   active;
    bool                   has_orig_in_kv;
    bool                   dirty;
    bool                   rotated;
    bool                   destroyed;
    bool                   emit_cookie;
    uint8_t*               data;
    size_t                 data_len;
};

static _Thread_local struct {
    const SummaHttpRequest* req;
    SummaHttpSession*       session;
} g_summa_http_session_tls = {0};

static bool summa_http_sess__gen_id(char out_id[SUMMA_HTTP_SESSION_ID_LEN + 1u]) {
    uint8_t rnd[SUMMA_HTTP_SESSION_ID_BYTES];
    if (!summa_crypto_random_bytes(rnd, sizeof(rnd)))
        return false;
    size_t n = summa_crypto_hex_encode(rnd, sizeof(rnd), out_id, SUMMA_HTTP_SESSION_ID_LEN + 1u, false);
    summa_crypto_wipe(rnd, sizeof(rnd));
    return n == SUMMA_HTTP_SESSION_ID_LEN;
}

static bool summa_http_sess__validate_normalize_id(const char* raw, char out_id[SUMMA_HTTP_SESSION_ID_LEN + 1u]) {
    if (!raw)
        return false;
    size_t i = 0u;
    for (; raw[i] != '\0'; ++i) {
        if (i >= SUMMA_HTTP_SESSION_ID_LEN)
            return false;
        unsigned char c = (unsigned char)raw[i];
        if (!isxdigit(c))
            return false;
        out_id[i] = (char)tolower(c);
    }
    if (i != SUMMA_HTTP_SESSION_ID_LEN)
        return false;
    out_id[SUMMA_HTTP_SESSION_ID_LEN] = '\0';
    return true;
}

static bool summa_http_sess__build_kv_key(const SummaHttpSessionStore* store,
                                          const char*                  sid,
                                          char*                        stack_buf,
                                          size_t                       stack_cap,
                                          char**                       out_ptr,
                                          size_t*                      out_len) {
    size_t need = store->key_prefix_len + SUMMA_HTTP_SESSION_ID_LEN;
    if (need + 1u <= stack_cap) {
        if (store->key_prefix_len > 0u)
            memcpy(stack_buf, store->key_prefix, store->key_prefix_len);
        memcpy(stack_buf + store->key_prefix_len, sid, SUMMA_HTTP_SESSION_ID_LEN);
        stack_buf[need] = '\0';
        *out_ptr        = stack_buf;
        *out_len        = need;
        return true;
    }
    char* dyn = malloc(need + 1u);
    if (!dyn)
        return false;
    if (store->key_prefix_len > 0u)
        memcpy(dyn, store->key_prefix, store->key_prefix_len);
    memcpy(dyn + store->key_prefix_len, sid, SUMMA_HTTP_SESSION_ID_LEN);
    dyn[need] = '\0';
    *out_ptr  = dyn;
    *out_len  = need;
    return true;
}

SummaHttpSessionConfig summa_http_session_config_default(SummaKv* kv) {
    return (SummaHttpSessionConfig){
        .kv          = kv,
        .key_prefix  = "sess:",
        .cookie_name = "summa_sid",
        .ttl_ms      = INT64_C(3600000),
        .sliding_ttl = true,
        .cookie_opts =
            {
                .path      = "/",
                .http_only = true,
                .same_site = SUMMA_HTTP_SAMESITE_LAX,
            },
    };
}

SummaHttpSessionStore* summa_http_session_store_create(const SummaHttpSessionConfig* cfg) {
    if (!cfg || !cfg->kv)
        return nullptr;

    SummaHttpSessionStore* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;

    st->cfg         = *cfg;
    const char* pfx = cfg->key_prefix ? cfg->key_prefix : "sess:";
    const char* cnm = (cfg->cookie_name && *cfg->cookie_name) ? cfg->cookie_name : "summa_sid";

    st->key_prefix_len = strlen(pfx);
    st->key_prefix     = summa_http_mw__strdup_n(pfx, st->key_prefix_len);
    st->cookie_name    = summa_http_mw__strdup_n(cnm, strlen(cnm));
    st->cookie_path    = cfg->cookie_opts.path
                             ? summa_http_mw__strdup_n(cfg->cookie_opts.path, strlen(cfg->cookie_opts.path))
                             : summa_http_mw__strdup_n("/", 1u);
    st->cookie_domain  = cfg->cookie_opts.domain
                             ? summa_http_mw__strdup_n(cfg->cookie_opts.domain, strlen(cfg->cookie_opts.domain))
                             : nullptr;
    st->cookie_expires = cfg->cookie_opts.expires
                             ? summa_http_mw__strdup_n(cfg->cookie_opts.expires, strlen(cfg->cookie_opts.expires))
                             : nullptr;

    if (!st->key_prefix || !st->cookie_name || !st->cookie_path || (cfg->cookie_opts.domain && !st->cookie_domain) ||
        (cfg->cookie_opts.expires && !st->cookie_expires)) {
        summa_http_session_store_destroy(st);
        return nullptr;
    }

    st->cfg.key_prefix          = st->key_prefix;
    st->cfg.cookie_name         = st->cookie_name;
    st->cfg.cookie_opts.path    = st->cookie_path;
    st->cfg.cookie_opts.domain  = st->cookie_domain;
    st->cfg.cookie_opts.expires = st->cookie_expires;
    return st;
}

void summa_http_session_store_destroy(SummaHttpSessionStore* store) {
    if (!store)
        return;
    free(store->key_prefix);
    free(store->cookie_name);
    free(store->cookie_path);
    free(store->cookie_domain);
    free(store->cookie_expires);
    free(store);
}

SummaHttpSession* summa_http_session(const SummaHttpRequest* req) {
    if (!req || g_summa_http_session_tls.req != req)
        return nullptr;
    return g_summa_http_session_tls.session;
}

const char* summa_http_session_id(const SummaHttpSession* s) {
    if (!s || !s->active)
        return nullptr;
    return s->id;
}

bool summa_http_session_is_active(const SummaHttpSession* s) {
    return s && s->active && !s->destroyed;
}

const uint8_t* summa_http_session_data(const SummaHttpSession* s, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!s || !s->active || s->destroyed)
        return nullptr;
    if (out_len)
        *out_len = s->data_len;
    return s->data ? s->data : (const uint8_t*)"";
}

const char* summa_http_session_data_cstr(const SummaHttpSession* s) {
    if (!s || !s->active || s->destroyed)
        return nullptr;
    return s->data ? (const char*)s->data : "";
}

bool summa_http_session_set(SummaHttpSession* s, const uint8_t* data, size_t len) {
    if (!s || (len > 0u && !data))
        return false;

    uint8_t* copy = malloc(len + 1u);
    if (!copy)
        return false;
    if (len > 0u)
        memcpy(copy, data, len);
    copy[len] = '\0';

    if (!s->active) {
        if (!summa_http_sess__gen_id(s->id)) {
            free(copy);
            return false;
        }
        s->active      = true;
        s->emit_cookie = true;
    }
    s->destroyed = false;
    s->dirty     = true;

    free(s->data);
    s->data     = copy;
    s->data_len = len;
    return true;
}

bool summa_http_session_set_cstr(SummaHttpSession* s, const char* cstr) {
    if (!cstr)
        return summa_http_session_set(s, nullptr, 0u);
    return summa_http_session_set(s, (const uint8_t*)cstr, strlen(cstr));
}

bool summa_http_session_rotate(SummaHttpSession* s) {
    if (!s || s->destroyed)
        return false;
    char next_id[SUMMA_HTTP_SESSION_ID_LEN + 1u];
    if (!summa_http_sess__gen_id(next_id))
        return false;
    memcpy(s->id, next_id, sizeof(next_id));
    s->active      = true;
    s->rotated     = true;
    s->dirty       = true;
    s->emit_cookie = true;
    return true;
}

void summa_http_session_destroy(SummaHttpSession* s) {
    if (!s)
        return;
    s->destroyed = true;
    s->active    = false;
    s->dirty     = false;
    free(s->data);
    s->data     = nullptr;
    s->data_len = 0u;
}

void summa_http_session_middleware(const SummaHttpRequest* req,
                                   SummaHttpResponse*      resp,
                                   uint32_t                worker_id,
                                   void*                   worker_tls,
                                   SummaHttpNextFn         next,
                                   const SummaHttpNext*    next_ctx,
                                   void*                   mw_ctx) {
    SummaHttpSessionStore* store = (SummaHttpSessionStore*)mw_ctx;
    if (!store || !store->cfg.kv) {
        if (next)
            next(req, resp, worker_id, worker_tls, next_ctx);
        return;
    }

    SummaHttpSession sess = {.store = store};

    if (req) {
        SummaHttpCookieList cookies = {0};
        if (summa_http_cookies_parse_request(req, &cookies)) {
            const char* raw_cid = summa_http_cookies_get(&cookies, store->cfg.cookie_name);
            char        norm_id[SUMMA_HTTP_SESSION_ID_LEN + 1u];
            if (summa_http_sess__validate_normalize_id(raw_cid, norm_id)) {
                char   kstack[128];
                char*  kptr = nullptr;
                size_t klen = 0u;
                if (summa_http_sess__build_kv_key(store, norm_id, kstack, sizeof(kstack), &kptr, &klen)) {
                    uint8_t* val     = nullptr;
                    size_t   val_len = 0u;
                    if (summa_kv_get(store->cfg.kv, (const uint8_t*)kptr, klen, &val, &val_len) == SUMMA_KV_OK) {
                        memcpy(sess.id, norm_id, sizeof(norm_id));
                        memcpy(sess.orig_id, norm_id, sizeof(norm_id));
                        sess.active         = true;
                        sess.has_orig_in_kv = true;
                        sess.data           = val;
                        sess.data_len       = val_len;
                    }
                    if (kptr != kstack)
                        free(kptr);
                }
            }
            summa_http_cookies_free(&cookies);
        }
    }

    const SummaHttpRequest* prev_req  = g_summa_http_session_tls.req;
    SummaHttpSession*       prev_sess = g_summa_http_session_tls.session;
    g_summa_http_session_tls.req      = req;
    g_summa_http_session_tls.session  = &sess;

    if (next)
        next(req, resp, worker_id, worker_tls, next_ctx);

    g_summa_http_session_tls.req     = prev_req;
    g_summa_http_session_tls.session = prev_sess;

    char   kstack[128];
    char*  kptr = nullptr;
    size_t klen = 0u;

    if (sess.destroyed) {
        if (sess.has_orig_in_kv &&
            summa_http_sess__build_kv_key(store, sess.orig_id, kstack, sizeof(kstack), &kptr, &klen)) {
            (void)summa_kv_delete(store->cfg.kv, (const uint8_t*)kptr, klen);
            if (kptr != kstack)
                free(kptr);
        }
        if (resp) {
            SummaHttpSetCookieOpts clr = store->cfg.cookie_opts;
            clr.has_max_age            = true;
            clr.max_age                = 0;
            summa_http_response_set_cookie(resp, store->cfg.cookie_name, "", &clr);
        }
    } else if (sess.active) {
        if (sess.rotated && sess.has_orig_in_kv &&
            summa_http_sess__build_kv_key(store, sess.orig_id, kstack, sizeof(kstack), &kptr, &klen)) {
            (void)summa_kv_delete(store->cfg.kv, (const uint8_t*)kptr, klen);
            if (kptr != kstack)
                free(kptr);
        }

        bool need_kv_write = sess.dirty || (store->cfg.sliding_ttl && store->cfg.ttl_ms > 0 && sess.has_orig_in_kv);
        if (need_kv_write && summa_http_sess__build_kv_key(store, sess.id, kstack, sizeof(kstack), &kptr, &klen)) {
            (void)summa_kv_put_ttl(store->cfg.kv,
                                   (const uint8_t*)kptr,
                                   klen,
                                   sess.data ? sess.data : (const uint8_t*)"",
                                   sess.data_len,
                                   store->cfg.ttl_ms);
            if (kptr != kstack)
                free(kptr);
        }

        if (sess.emit_cookie && resp) {
            SummaHttpSetCookieOpts copts = store->cfg.cookie_opts;
            if (!copts.has_max_age && store->cfg.ttl_ms > 0) {
                copts.has_max_age = true;
                copts.max_age     = store->cfg.ttl_ms >= 1000 ? (store->cfg.ttl_ms / 1000) : 1;
            }
            summa_http_response_set_cookie(resp, store->cfg.cookie_name, sess.id, &copts);
        }
    }

    free(sess.data);
}

/* ── Security Headers & Body-Size Guard Middlewares ───────────────────────── */

SummaHttpSecurityHeadersConfig summa_http_security_headers_config_default(void) {
    return (SummaHttpSecurityHeadersConfig){
        .content_type_options      = "nosniff",
        .frame_options             = "DENY",
        .referrer_policy           = "strict-origin-when-cross-origin",
        .content_security_policy   = nullptr,
        .strict_transport_security = nullptr,
        .permissions_policy        = nullptr,
        .preserve_existing         = true,
    };
}

static void
summa_http_mw__apply_sec_header(SummaHttpResponse* resp, const char* name, const char* value, bool preserve_existing) {
    if (!resp || !name || !value || !*value)
        return;
    if (preserve_existing && summa_http_mw__resp_has_header(resp, name))
        return;
    summa_http_response_set_header(resp, name, value);
}

void summa_http_security_headers_middleware(const SummaHttpRequest* req,
                                            SummaHttpResponse*      resp,
                                            uint32_t                worker_id,
                                            void*                   worker_tls,
                                            SummaHttpNextFn         next,
                                            const SummaHttpNext*    next_ctx,
                                            void*                   mw_ctx) {
    if (next)
        next(req, resp, worker_id, worker_tls, next_ctx);

    SummaHttpSecurityHeadersConfig cfg =
        mw_ctx ? *(const SummaHttpSecurityHeadersConfig*)mw_ctx : summa_http_security_headers_config_default();

    summa_http_mw__apply_sec_header(resp, "X-Content-Type-Options", cfg.content_type_options, cfg.preserve_existing);
    summa_http_mw__apply_sec_header(resp, "X-Frame-Options", cfg.frame_options, cfg.preserve_existing);
    summa_http_mw__apply_sec_header(resp, "Referrer-Policy", cfg.referrer_policy, cfg.preserve_existing);
    summa_http_mw__apply_sec_header(
        resp, "Content-Security-Policy", cfg.content_security_policy, cfg.preserve_existing);
    summa_http_mw__apply_sec_header(
        resp, "Strict-Transport-Security", cfg.strict_transport_security, cfg.preserve_existing);
    summa_http_mw__apply_sec_header(resp, "Permissions-Policy", cfg.permissions_policy, cfg.preserve_existing);
}

void summa_http_body_limit_middleware(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx) {
    const SummaHttpBodyLimitConfig* cfg = (const SummaHttpBodyLimitConfig*)mw_ctx;
    if (cfg && req && req->body_len > cfg->max_bytes) {
        if (resp) {
            resp->status = 413;
            summa_http_response_set_header(resp, "Content-Type", "application/json; charset=utf-8");
            summa_http_response_set_body_cstr(resp, "{\"error\":\"content_too_large\"}");
        }
        return;
    }

    if (next)
        next(req, resp, worker_id, worker_tls, next_ctx);
}

#endif /* SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_MIDDLEWARE_IMPLEMENTATION */

/* ── Optional (summa http) Scheme Bindings ────────────────────────────────── */
#ifdef SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE before including scheme.h"
#endif

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_HTTP_MW_SCM_MAX_LIMITERS 64u

typedef struct SummaHttpMwScmLimiterSlot {
    bool                  used;
    bool                  closing;
    uint32_t              gen;
    uint32_t              active;
    SummaHttpRateLimiter* rl;
} SummaHttpMwScmLimiterSlot;

static pthread_mutex_t           SUMMA_HTTP_MW_SCM_MU = PTHREAD_MUTEX_INITIALIZER;
static SummaHttpMwScmLimiterSlot SUMMA_HTTP_MW_SCM_LIMITERS[SUMMA_HTTP_MW_SCM_MAX_LIMITERS] = {0};

static int64_t summa_http_mw_scm__make_handle(size_t idx, uint32_t gen) {
    return (int64_t)(((uint64_t)(gen & 0x7fffu) << 16u) | (uint64_t)(idx + 1u));
}

static bool summa_http_mw_scm__alloc(SummaHttpRateLimiter* rl, int64_t* out_handle) {
    bool ok = false;
    pthread_mutex_lock(&SUMMA_HTTP_MW_SCM_MU);
    for (size_t i = 0u; i < SUMMA_HTTP_MW_SCM_MAX_LIMITERS; ++i) {
        if (!SUMMA_HTTP_MW_SCM_LIMITERS[i].used) {
            SUMMA_HTTP_MW_SCM_LIMITERS[i].used    = true;
            SUMMA_HTTP_MW_SCM_LIMITERS[i].closing = false;
            SUMMA_HTTP_MW_SCM_LIMITERS[i].active  = 0u;
            SUMMA_HTTP_MW_SCM_LIMITERS[i].gen     = (SUMMA_HTTP_MW_SCM_LIMITERS[i].gen + 1u) & 0x7fffu;
            SUMMA_HTTP_MW_SCM_LIMITERS[i].rl      = rl;
            *out_handle = summa_http_mw_scm__make_handle(i, SUMMA_HTTP_MW_SCM_LIMITERS[i].gen);
            ok          = true;
            break;
        }
    }
    pthread_mutex_unlock(&SUMMA_HTTP_MW_SCM_MU);
    return ok;
}

static bool summa_http_mw_scm__acquire(const SummaSchemeValue* hv, SummaHttpRateLimiter** out_rl, size_t* out_slot) {
    int64_t id = 0;
    if (!hv || hv->type != SummaSchemeIntegerType || !summa_scheme_number_to_i64(hv, &id) || id <= 0)
        return false;
    size_t   idx = (size_t)((uint64_t)id & 0xffffu);
    uint32_t gen = (uint32_t)(((uint64_t)id >> 16u) & 0x7fffu);
    if (idx == 0u || idx > SUMMA_HTTP_MW_SCM_MAX_LIMITERS)
        return false;
    size_t slot_idx = idx - 1u;

    pthread_mutex_lock(&SUMMA_HTTP_MW_SCM_MU);
    SummaHttpMwScmLimiterSlot* s = &SUMMA_HTTP_MW_SCM_LIMITERS[slot_idx];
    if (!s->used || s->closing || !s->rl || s->gen != gen) {
        pthread_mutex_unlock(&SUMMA_HTTP_MW_SCM_MU);
        return false;
    }
    s->active++;
    *out_rl   = s->rl;
    *out_slot = slot_idx;
    pthread_mutex_unlock(&SUMMA_HTTP_MW_SCM_MU);
    return true;
}

static void summa_http_mw_scm__release(size_t slot_idx) {
    SummaHttpRateLimiter* to_destroy = nullptr;
    pthread_mutex_lock(&SUMMA_HTTP_MW_SCM_MU);
    SummaHttpMwScmLimiterSlot* s = &SUMMA_HTTP_MW_SCM_LIMITERS[slot_idx];
    if (s->active > 0u)
        s->active--;
    if (s->closing && s->active == 0u && s->rl) {
        to_destroy = s->rl;
        s->rl      = nullptr;
        s->used    = false;
        s->closing = false;
    }
    pthread_mutex_unlock(&SUMMA_HTTP_MW_SCM_MU);
    if (to_destroy)
        summa_http_rate_limiter_destroy(to_destroy);
}

static bool summa_http_mw_scm__eq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static SummaSchemeError summa_http_mw_scm_req_id_gen([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length > 1u)
        return summa_make_error("http-request-id-generate - expects ([kind])");

    bool use_ulid = false;
    if (args->length == 1u) {
        const char* kind = nullptr;
        if (args->value[0].type == SummaSchemeSymbolType && args->value[0].value.symbol.value)
            kind = args->value[0].value.symbol.value->value;
        else if (args->value[0].type == SummaSchemeStringType && args->value[0].value.string.value)
            kind = args->value[0].value.string.value->value;
        if (!kind)
            return summa_make_error("http-request-id-generate - kind must be 'uuid-v7 or 'ulid");
        if (summa_http_mw_scm__eq_ci(kind, "ulid")) {
            use_ulid = true;
        } else if (!summa_http_mw_scm__eq_ci(kind, "uuid-v7") && !summa_http_mw_scm__eq_ci(kind, "uuidv7")) {
            return summa_make_error("http-request-id-generate - kind must be 'uuid-v7 or 'ulid");
        }
    }

    char   buf[SUMMA_UUID_STR_BUF_SIZE];
    size_t len = 0u;
    if (use_ulid) {
        SummaUlid ul = {0};
        if (!summa_ulid_new(&ul))
            return summa_make_error("http-request-id-generate - ULID generation failed");
        len = summa_ulid_format(ul, buf, sizeof(buf));
    } else {
        SummaUuid u = {0};
        if (!summa_uuid_v7(&u))
            return summa_make_error("http-request-id-generate - UUIDv7 generation failed");
        len = summa_uuid_format(u, buf, sizeof(buf));
    }

    SummaString ss = summa_scheme_string_make_n(buf, len);
    if (!ss)
        return summa_make_error("http-request-id-generate - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_http_mw_scm_rl_create([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u)
        return summa_make_error("http-rate-limiter-create - expects (rate-per-sec burst [max-keys])");

    double  rate     = 0.0;
    double  burst    = 0.0;
    int64_t max_keys = (int64_t)SUMMA_HTTP_RATE_LIMIT_DEFAULT_MAX_KEYS;
    if (!summa_scheme_number_to_double(&args->value[0], &rate) || rate <= 0.0 ||
        !summa_scheme_number_to_double(&args->value[1], &burst) || burst <= 0.0) {
        return summa_make_error("http-rate-limiter-create - rate-per-sec and burst must be > 0");
    }
    if (args->length == 3u && (!summa_scheme_number_to_i64(&args->value[2], &max_keys) || max_keys <= 0))
        return summa_make_error("http-rate-limiter-create - max-keys must be a positive integer");

    SummaHttpRateLimitConfig cfg = summa_http_rate_limit_config_default(rate, burst);
    cfg.max_keys                 = (size_t)max_keys;
    SummaHttpRateLimiter* rl     = summa_http_rate_limiter_create(&cfg);
    if (!rl)
        return summa_make_error("http-rate-limiter-create - out of memory");

    int64_t handle = 0;
    if (!summa_http_mw_scm__alloc(rl, &handle)) {
        summa_http_rate_limiter_destroy(rl);
        return summa_make_error("http-rate-limiter-create - limiter handle table full");
    }

    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_http_mw_scm_rl_allow([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-rate-limiter-allow! - expects (handle key)");
    if (args->value[1].type != SummaSchemeStringType || !args->value[1].value.string.value ||
        !args->value[1].value.string.value->value || args->value[1].value.string.value->value[0] == '\0') {
        return summa_make_error("http-rate-limiter-allow! - key must be a non-empty string");
    }

    SummaHttpRateLimiter* rl   = nullptr;
    size_t                slot = 0u;
    if (!summa_http_mw_scm__acquire(&args->value[0], &rl, &slot))
        return summa_make_error("http-rate-limiter-allow! - invalid or destroyed limiter handle");

    SummaHttpRateLimitDecision d = summa_http_rate_limiter_allow(rl, args->value[1].value.string.value->value);
    summa_http_mw_scm__release(slot);

    int64_t          reset_sec = d.reset_ms > 0 ? (d.reset_ms + 999) / 1000 : 0;
    SummaSchemeValue items[5]  = {
        summa_scheme_pair_make(summa_make_scheme_symbol("allowed"), summa_make_scheme_boolean(d.allowed)),
        summa_scheme_pair_make(summa_make_scheme_symbol("limit"), summa_make_scheme_integer((int64_t)d.limit)),
        summa_scheme_pair_make(summa_make_scheme_symbol("remaining"), summa_make_scheme_integer((int64_t)d.remaining)),
        summa_scheme_pair_make(summa_make_scheme_symbol("retry-after"),
                               summa_make_scheme_integer((int64_t)d.retry_after_sec)),
        summa_scheme_pair_make(summa_make_scheme_symbol("reset"), summa_make_scheme_integer(reset_sec)),
    };
    *out = summa_scheme_list_from_array(items, 5u);
    return summa_success();
}

static SummaSchemeError summa_http_mw_scm_rl_destroy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-rate-limiter-destroy! - expects 1 handle argument");
    int64_t id = 0;
    if (args->value[0].type != SummaSchemeIntegerType || !summa_scheme_number_to_i64(&args->value[0], &id) ||
        id <= 0) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    size_t   idx = (size_t)((uint64_t)id & 0xffffu);
    uint32_t gen = (uint32_t)(((uint64_t)id >> 16u) & 0x7fffu);
    if (idx == 0u || idx > SUMMA_HTTP_MW_SCM_MAX_LIMITERS) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    size_t                slot_idx   = idx - 1u;
    SummaHttpRateLimiter* to_destroy = nullptr;
    bool                  matched    = false;

    pthread_mutex_lock(&SUMMA_HTTP_MW_SCM_MU);
    SummaHttpMwScmLimiterSlot* s = &SUMMA_HTTP_MW_SCM_LIMITERS[slot_idx];
    if (s->used && !s->closing && s->gen == gen) {
        matched = true;
        if (s->active == 0u) {
            to_destroy = s->rl;
            s->rl      = nullptr;
            s->used    = false;
        } else {
            s->closing = true;
        }
    }
    pthread_mutex_unlock(&SUMMA_HTTP_MW_SCM_MU);

    if (to_destroy)
        summa_http_rate_limiter_destroy(to_destroy);

    *out = summa_make_scheme_boolean(matched);
    return summa_success();
}

static const char* const SUMMA_HTTP_MW_SCHEME_PRELUDES[] = {
    "(define (summa-http-mw-assoc-ref lst key default)\n"
    "  (let ((found (assoc key lst)))\n"
    "    (if found (cdr found) default)))\n"
    "\n"
    "(define (summa-http-mw-opt-ref opts key default)\n"
    "  (if (not (pair? opts))\n"
    "      default\n"
    "      (let ((found (assoc key opts)))\n"
    "        (if found\n"
    "            (if (and (pair? (cdr found)) (null? (cddr found)))\n"
    "                (cadr found)\n"
    "                (cdr found))\n"
    "            default))))\n"
    "\n"
    "(define (summa-http-mw-ensure-proc fn)\n"
    "  (if (procedure? fn) fn (eval fn (interaction-environment))))\n"
    "\n"
    "(define (summa-http-mw-with-prop req key val)\n"
    "  (let loop ((cur req) (acc '()))\n"
    "    (if (not (pair? cur))\n"
    "        (cons (cons key val) (reverse acc))\n"
    "        (if (and (pair? (car cur)) (eq? (caar cur) key))\n"
    "            (loop (cdr cur) acc)\n"
    "            (loop (cdr cur) (cons (car cur) acc))))))\n",

    "(define (http-request-id req)\n"
    "  (let ((p (assq 'request-id req)))\n"
    "    (if p (cdr p) (http-request-header req \"x-request-id\"))))\n"
    "\n"
    "(define (summa-http-mw-valid-id? s)\n"
    "  (and (string? s)\n"
    "       (let ((n (string-length s)))\n"
    "         (and (>= n 1) (<= n 128)\n"
    "              (let loop ((i 0))\n"
    "                (if (>= i n)\n"
    "                    #t\n"
    "                    (let ((c (char->integer (string-ref s i))))\n"
    "                      (if (and (>= c 33) (<= c 126))\n"
    "                          (loop (+ i 1))\n"
    "                          #f))))))))\n"
    "\n"
    "(define (summa-http-mw-exec-req-id handler opts req)\n"
    "  (let* ((hdr (summa-http-mw-opt-ref opts 'header \"X-Request-Id\"))\n"
    "         (trust? (summa-http-mw-opt-ref opts 'trust-incoming? #t))\n"
    "         (ulid? (summa-http-mw-opt-ref opts 'ulid? #f))\n"
    "         (echo? (summa-http-mw-opt-ref opts 'echo-response? #t))\n"
    "         (inc (if trust? (http-request-header req hdr) #f))\n"
    "         (rid (if (summa-http-mw-valid-id? inc)\n"
    "                  inc\n"
    "                  (http-request-id-generate (if ulid? 'ulid 'uuid-v7))))\n"
    "         (resp ((summa-http-mw-ensure-proc handler) (summa-http-mw-with-prop req 'request-id rid))))\n"
    "    (if echo? (http-response-with-header resp hdr rid) resp)))\n"
    "\n"
    "(define (wrap-request-id handler . rest)\n"
    "  (let ((opts (if (pair? rest) (car rest) '())))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-mw-exec-req-id (list 'quote handler) (list 'quote opts) 'req))\n"
    "          (interaction-environment))))\n",

    "(define (summa-http-mw-resp-has-hdr? resp name)\n"
    "  (let loop ((hs (summa-http-mw-assoc-ref resp 'headers '())))\n"
    "    (if (not (pair? hs))\n"
    "        #f\n"
    "        (let ((h (car hs)))\n"
    "          (if (and (pair? h) (string? (car h)) (string-ci=? (car h) name))\n"
    "              #t\n"
    "              (loop (cdr hs)))))))\n"
    "\n"
    "(define (summa-http-mw-maybe-set-hdr resp name val preserve?)\n"
    "  (if (and (string? val) (> (string-length val) 0)\n"
    "           (or (not preserve?) (not (summa-http-mw-resp-has-hdr? resp name))))\n"
    "      (http-response-with-header resp name val)\n"
    "      resp))\n"
    "\n"
    "(define (summa-http-mw-exec-sec handler opts req)\n"
    "  (let* ((cto (summa-http-mw-opt-ref opts 'content-type-options \"nosniff\"))\n"
    "         (xfo (summa-http-mw-opt-ref opts 'frame-options \"DENY\"))\n"
    "         (ref (summa-http-mw-opt-ref opts 'referrer-policy \"strict-origin-when-cross-origin\"))\n"
    "         (csp (summa-http-mw-opt-ref opts 'csp #f))\n"
    "         (hsts (summa-http-mw-opt-ref opts 'hsts #f))\n"
    "         (perm (summa-http-mw-opt-ref opts 'permissions-policy #f))\n"
    "         (pres? (summa-http-mw-opt-ref opts 'preserve-existing? #t))\n"
    "         (r0 ((summa-http-mw-ensure-proc handler) req))\n"
    "         (r1 (summa-http-mw-maybe-set-hdr r0 \"X-Content-Type-Options\" cto pres?))\n"
    "         (r2 (summa-http-mw-maybe-set-hdr r1 \"X-Frame-Options\" xfo pres?))\n"
    "         (r3 (summa-http-mw-maybe-set-hdr r2 \"Referrer-Policy\" ref pres?))\n"
    "         (r4 (summa-http-mw-maybe-set-hdr r3 \"Content-Security-Policy\" csp pres?))\n"
    "         (r5 (summa-http-mw-maybe-set-hdr r4 \"Strict-Transport-Security\" hsts pres?)))\n"
    "    (summa-http-mw-maybe-set-hdr r5 \"Permissions-Policy\" perm pres?)))\n"
    "\n"
    "(define (wrap-security-headers handler . rest)\n"
    "  (let ((opts (if (pair? rest) (car rest) '())))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-mw-exec-sec (list 'quote handler) (list 'quote opts) 'req))\n"
    "          (interaction-environment))))\n",

    "(define (summa-http-mw-exec-body-limit handler max-bytes req)\n"
    "  (let* ((body (http-request-body req))\n"
    "         (len (cond ((string? body) (string-length body))\n"
    "                    ((bytevector? body) (bytevector-length body))\n"
    "                    (else 0))))\n"
    "    (if (> len max-bytes)\n"
    "        (http-response 413\n"
    "                       '((\"Content-Type\" . \"application/json; charset=utf-8\"))\n"
    "                       \"{\\\"error\\\":\\\"content_too_large\\\"}\")\n"
    "        ((summa-http-mw-ensure-proc handler) req))))\n"
    "\n"
    "(define (wrap-body-limit handler max-bytes)\n"
    "  (eval (list 'lambda '(req)\n"
    "              (list 'summa-http-mw-exec-body-limit (list 'quote handler) max-bytes 'req))\n"
    "        (interaction-environment)))\n",

    "(define (summa-http-mw-strip-port raw)\n"
    "  (if (not (and (string? raw) (> (string-length raw) 0)))\n"
    "      \"unknown\"\n"
    "      (let ((n (string-length raw)))\n"
    "        (if (char=? (string-ref raw 0) #\\[)\n"
    "            (let loop ((i 1))\n"
    "              (cond ((>= i n) raw)\n"
    "                    ((char=? (string-ref raw i) #\\]) (substring raw 1 i))\n"
    "                    (else (loop (+ i 1)))))\n"
    "            (let loop ((i 0) (colons 0) (last-colon -1))\n"
    "              (if (< i n)\n"
    "                  (if (char=? (string-ref raw i) #\\:)\n"
    "                      (loop (+ i 1) (+ colons 1) i)\n"
    "                      (loop (+ i 1) colons last-colon))\n"
    "                  (if (and (= colons 1) (> last-colon 0))\n"
    "                      (substring raw 0 last-colon)\n"
    "                      raw)))))))\n"
    "\n"
    "(define (summa-http-mw-exec-rate handler limiter opts req)\n"
    "  (let* ((hk (summa-http-mw-opt-ref opts 'header-key #f))\n"
    "         (hdrs? (summa-http-mw-opt-ref opts 'set-headers? #t))\n"
    "         (hv (if hk (http-request-header req hk) #f))\n"
    "         (rkey (if (and (string? hv) (> (string-length hv) 0))\n"
    "                   hv\n"
    "                   (summa-http-mw-strip-port (http-request-remote req))))\n"
    "         (dec (http-rate-limiter-allow! limiter rkey))\n"
    "         (allowed? (cdr (assq 'allowed dec)))\n"
    "         (lim-s (number->string (cdr (assq 'limit dec))))\n"
    "         (rem-s (number->string (cdr (assq 'remaining dec))))\n"
    "         (rst-s (number->string (cdr (assq 'reset dec))))\n"
    "         (ra-s (number->string (cdr (assq 'retry-after dec)))))\n"
    "    (if allowed?\n"
    "        (let ((resp ((summa-http-mw-ensure-proc handler) req)))\n"
    "          (if hdrs?\n"
    "              (http-response-with-headers resp\n"
    "                (list (cons \"X-RateLimit-Limit\" lim-s)\n"
    "                      (cons \"X-RateLimit-Remaining\" rem-s)\n"
    "                      (cons \"X-RateLimit-Reset\" rst-s)))\n"
    "              resp))\n"
    "        (http-response 429\n"
    "                       (if hdrs?\n"
    "                           (list (cons \"Content-Type\" \"application/json; charset=utf-8\")\n"
    "                                 (cons \"X-RateLimit-Limit\" lim-s)\n"
    "                                 (cons \"X-RateLimit-Remaining\" rem-s)\n"
    "                                 (cons \"X-RateLimit-Reset\" rst-s)\n"
    "                                 (cons \"Retry-After\" ra-s))\n"
    "                           '((\"Content-Type\" . \"application/json; charset=utf-8\")))\n"
    "                       \"{\\\"error\\\":\\\"too_many_requests\\\"}\"))))\n"
    "\n"
    "(define (wrap-rate-limit handler limiter . rest)\n"
    "  (let ((opts (if (pair? rest) (car rest) '())))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-mw-exec-rate (list 'quote handler) limiter (list 'quote opts) 'req))\n"
    "          (interaction-environment))))\n",
};

bool summa_http_middleware_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-request-id-generate", summa_http_mw_scm_req_id_gen},
        {"http-rate-limiter-create", summa_http_mw_scm_rl_create},
        {"http-rate-limiter-allow!", summa_http_mw_scm_rl_allow},
        {"http-rate-limiter-destroy!", summa_http_mw_scm_rl_destroy},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_MW_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_MW_SCHEME_PRELUDES[0]); ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_MW_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

void summa_http_middleware_scheme_shutdown_all(void) {
    for (size_t i = 0u; i < SUMMA_HTTP_MW_SCM_MAX_LIMITERS; ++i) {
        SummaHttpRateLimiter* target = nullptr;
        pthread_mutex_lock(&SUMMA_HTTP_MW_SCM_MU);
        SummaHttpMwScmLimiterSlot* s = &SUMMA_HTTP_MW_SCM_LIMITERS[i];
        if (s->used) {
            target     = s->rl;
            s->rl      = nullptr;
            s->used    = false;
            s->closing = false;
            s->active  = 0u;
        }
        pthread_mutex_unlock(&SUMMA_HTTP_MW_SCM_MU);
        if (target)
            summa_http_rate_limiter_destroy(target);
    }
}

#endif /* SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_MIDDLEWARE_SCHEME_IMPLEMENTATION */
