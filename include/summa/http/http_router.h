#ifndef SUMMA_HTTP_ROUTER_H
#define SUMMA_HTTP_ROUTER_H

/*
 * summa/http/http_router.h — Declarative HTTP router with deterministic specificity,
 *                            regex-constrained path parameters, prefix mounting,
 *                            composable middleware, CORS/logger/static helpers, and
 *                            optional R7RS Scheme (summa http) routing DSL.
 * Single-file STB-style C23 library. Zero external dependencies.
 *
 * Define SUMMA_HTTP_ROUTER_IMPLEMENTATION in exactly one translation unit before
 * including this header for the C router API.
 * Optionally define SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION in one translation unit
 * for the Scheme DSL (`summa_http_router_scheme_register`).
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
#include <summa/deflate/deflate.h>
#include <summa/http/http.h>
#include <summa/regex/regex.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_ROUTER_MAX_PARAMS 32u
#define SUMMA_HTTP_ROUTER_DEFAULT_MAX_STATIC_BYTES (16u * 1024u * 1024u)
#define SUMMA_HTTP_COMPRESS_DEFAULT_MIN_BYTES 256u

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaHttpRouter SummaHttpRouter;

typedef enum SummaHttpRouterSlashPolicy {
    SUMMA_HTTP_ROUTER_SLASH_EXACT = 0, /* `/users` and `/users/` are distinct */
    SUMMA_HTTP_ROUTER_SLASH_TRIM,      /* ignore trailing `/` on non-root paths */
    SUMMA_HTTP_ROUTER_SLASH_REDIRECT,  /* 301 (GET/HEAD) or 308 (other methods) when toggling trailing `/` matches */
} SummaHttpRouterSlashPolicy;

typedef struct SummaHttpRouteParam {
    char* name;
    char* value;
} SummaHttpRouteParam;

typedef struct SummaHttpRouteParams {
    SummaHttpRouteParam items[SUMMA_HTTP_ROUTER_MAX_PARAMS];
    size_t              count;
} SummaHttpRouteParams;

typedef struct SummaHttpNext SummaHttpNext;

typedef void (*SummaHttpNextFn)(const SummaHttpRequest* req,
                                SummaHttpResponse*      resp,
                                uint32_t                worker_id,
                                void*                   worker_tls,
                                const SummaHttpNext*    next);

typedef void (*SummaHttpMiddlewareFn)(const SummaHttpRequest* req,
                                      SummaHttpResponse*      resp,
                                      uint32_t                worker_id,
                                      void*                   worker_tls,
                                      SummaHttpNextFn         next,
                                      const SummaHttpNext*    next_ctx,
                                      void*                   mw_ctx);

typedef struct SummaHttpCorsConfig {
    const char* allow_origin;   /* default "*" */
    const char* allow_methods;  /* default "GET, HEAD, POST, PUT, DELETE, PATCH, OPTIONS, QUERY" */
    const char* allow_headers;  /* nullptr => echo Access-Control-Request-Headers or "Content-Type, Authorization" */
    const char* expose_headers; /* optional */
    bool        allow_credentials; /* adds Access-Control-Allow-Credentials: true */
    int         max_age;           /* > 0 => adds Access-Control-Max-Age */
} SummaHttpCorsConfig;

typedef void (*SummaHttpAccessLogFn)(const SummaHttpRequest*  req,
                                     const SummaHttpResponse* resp,
                                     uint64_t                 duration_us,
                                     void*                    user_ctx);

typedef struct SummaHttpLoggerConfig {
    SummaHttpAccessLogFn callback;
    void*                user_ctx;
} SummaHttpLoggerConfig;

typedef struct SummaHttpCompressConfig {
    size_t min_bytes;          /* 0 => SUMMA_HTTP_COMPRESS_DEFAULT_MIN_BYTES (256) */
    int    level;              /* <= 0 => default (6), 1..9 => DEFLATE compression level */
    bool   disable_gzip;       /* false => gzip (RFC 1952) enabled */
    bool   disable_deflate;    /* false => deflate (RFC 1950 zlib) enabled */
    bool   compress_all_types; /* false => only compressible MIME types */
} SummaHttpCompressConfig;

typedef struct SummaHttpStaticConfig {
    const char* root_dir;       /* required filesystem root directory */
    const char* param_name;     /* splat param name (default "filepath") */
    const char* index_file;     /* directory index filename (default "index.html") */
    size_t      max_file_bytes; /* 0 => SUMMA_HTTP_ROUTER_DEFAULT_MAX_STATIC_BYTES */
} SummaHttpStaticConfig;

/* ── API: Router Lifecycle & Configuration ────────────────────────────────── */

SummaHttpRouter* summa_http_router_create(void);
void             summa_http_router_destroy(SummaHttpRouter* r);

void summa_http_router_set_slash_policy(SummaHttpRouter* r, SummaHttpRouterSlashPolicy policy);
void summa_http_router_set_not_found(SummaHttpRouter* r, SummaHttpHandlerFn handler, void* userdata);
void summa_http_router_set_method_not_allowed(SummaHttpRouter* r, SummaHttpHandlerFn handler, void* userdata);

/* ── API: Route Registration & Mounting ───────────────────────────────────── */

bool summa_http_router_route(
    SummaHttpRouter* r, const char* method_or_null, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_route_ex(SummaHttpRouter*   r,
                                const char*        method_or_null,
                                const char*        pattern,
                                const char*        accept_query,
                                SummaHttpHandlerFn handler,
                                void*              userdata);

bool summa_http_router_get(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_head(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_post(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_put(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_delete(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_patch(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_options(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata);
bool summa_http_router_query(
    SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata, const char* accept_query);

/* Deep-copies all routes (and mounted middlewares) from `child` into `parent` under `prefix`.
 * `child` may be destroyed immediately after mounting. */
bool summa_http_router_mount(SummaHttpRouter* parent, const char* prefix, const SummaHttpRouter* child);

/* Appends middleware invoked in registration order around every route handled by `r`. */
bool summa_http_router_use(SummaHttpRouter* r, SummaHttpMiddlewareFn mw, void* ctx);

/* ── API: Dispatch & Path Parameters ──────────────────────────────────────── */

void summa_http_router_dispatch(const SummaHttpRouter*  r,
                                const SummaHttpRequest* req,
                                SummaHttpResponse*      resp,
                                uint32_t                worker_id,
                                void*                   worker_tls);

/* Plugs directly into SummaHttpServerConfig.handler with handler_userdata = router. */
void summa_http_router_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata);

/* Returns extracted route params for the currently active `req` on this thread, or nullptr. */
const SummaHttpRouteParams* summa_http_router_params(const SummaHttpRequest* req);
const char*                 summa_http_router_param(const SummaHttpRequest* req, const char* name);

/* ── API: Built-in Middlewares & Static Helper ────────────────────────────── */

SummaHttpCorsConfig summa_http_cors_config_default(void);
void                summa_http_router_cors_middleware(const SummaHttpRequest* req,
                                                      SummaHttpResponse*      resp,
                                                      uint32_t                worker_id,
                                                      void*                   worker_tls,
                                                      SummaHttpNextFn         next,
                                                      const SummaHttpNext*    next_ctx,
                                                      void*                   mw_ctx);

void summa_http_router_logger_middleware(const SummaHttpRequest* req,
                                         SummaHttpResponse*      resp,
                                         uint32_t                worker_id,
                                         void*                   worker_tls,
                                         SummaHttpNextFn         next,
                                         const SummaHttpNext*    next_ctx,
                                         void*                   mw_ctx);

SummaHttpCompressConfig summa_http_compress_config_default(void);
void                    summa_http_router_compress_middleware(const SummaHttpRequest* req,
                                                              SummaHttpResponse*      resp,
                                                              uint32_t                worker_id,
                                                              void*                   worker_tls,
                                                              SummaHttpNextFn         next,
                                                              const SummaHttpNext*    next_ctx,
                                                              void*                   mw_ctx);

SummaHttpStaticConfig summa_http_static_config_default(const char* root_dir);
const char*           summa_http_router_guess_mime(const char* path);
bool                  summa_http_router_serve_static_file(const char*        root_dir,
                                                          const char*        rel_path,
                                                          const char*        index_file,
                                                          size_t             max_file_bytes,
                                                          SummaHttpResponse* resp);
void                  summa_http_router_static_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata);

#endif /* SUMMA_HTTP_ROUTER_H */

/* ── Optional Scheme Bindings Declaration ─────────────────────────────────── */
#if (defined(SUMMA_SCHEME_H) || defined(SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION)) && \
    !defined(SUMMA_HTTP_ROUTER_SCHEME_DECL)
#define SUMMA_HTTP_ROUTER_SCHEME_DECL
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
/* Registers (summa http) router & middleware DSL into `env` (matches SummaHttpSchemeExtFn). */
bool summa_http_router_scheme_register(SummaSchemeEnvironment env);
#endif

/* ── Shared Compression Negotiation & Header Helpers ──────────────────────── */
#if (defined(SUMMA_HTTP_ROUTER_IMPLEMENTATION) || defined(SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION)) && \
    !defined(SUMMA_HTTP_ROUTER_COMPRESS_HELPERS_ONCE)
#define SUMMA_HTTP_ROUTER_COMPRESS_HELPERS_ONCE

#include <ctype.h>
#include <string.h>

static bool summa_http_router__cmp_eq_ci_n(const char* a, size_t alen, const char* b) {
    if (!a || !b)
        return false;
    size_t blen = strlen(b);
    if (alen != blen)
        return false;
    for (size_t i = 0u; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static bool summa_http_router__header_has_token_ci(const char* val, const char* token) {
    if (!val || !token || !*token)
        return false;
    const char* p = val;
    while (*p != '\0') {
        const char* start = p;
        while (*p != '\0' && *p != ',')
            ++p;
        const char* end = p;
        for (const char* q = start; q < end; ++q) {
            if (*q == ';' || *q == '=') {
                end = q;
                break;
            }
        }
        while (start < end && (*start == ' ' || *start == '\t'))
            ++start;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
            --end;
        if (end > start && summa_http_router__cmp_eq_ci_n(start, (size_t)(end - start), token))
            return true;
        if (*p == ',')
            ++p;
    }
    return false;
}

static bool summa_http_router__is_compressible_mime(const char* content_type) {
    if (!content_type || !*content_type)
        return false;
    const char* start = content_type;
    while (*start == ' ' || *start == '\t')
        ++start;
    const char* end = start;
    while (*end != '\0' && *end != ';')
        ++end;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
        --end;
    size_t len = (size_t)(end - start);
    if (len == 0u)
        return false;

    if (len >= 5u && tolower((unsigned char)start[0]) == 't' && tolower((unsigned char)start[1]) == 'e' &&
        tolower((unsigned char)start[2]) == 'x' && tolower((unsigned char)start[3]) == 't' && start[4] == '/') {
        return true;
    }
    if (len >= 5u && summa_http_router__cmp_eq_ci_n(start + len - 5u, 5u, "+json"))
        return true;
    if (len >= 4u && summa_http_router__cmp_eq_ci_n(start + len - 4u, 4u, "+xml"))
        return true;

    static const char* const COMPRESSIBLE_TYPES[] = {
        "application/json",
        "application/javascript",
        "application/ecmascript",
        "application/xml",
        "application/xhtml+xml",
        "application/rss+xml",
        "application/atom+xml",
        "application/wasm",
        "application/x-www-form-urlencoded",
        "image/svg+xml",
    };
    for (size_t i = 0u; i < sizeof(COMPRESSIBLE_TYPES) / sizeof(COMPRESSIBLE_TYPES[0]); ++i) {
        if (summa_http_router__cmp_eq_ci_n(start, len, COMPRESSIBLE_TYPES[i]))
            return true;
    }
    return false;
}

static bool summa_http_router__parse_qvalue(const char* s, size_t len, int* out_q) {
    if (!s || len == 0u || !out_q)
        return false;
    if (s[0] == '1') {
        if (len == 1u) {
            *out_q = 1000;
            return true;
        }
        if (s[1] != '.' || len > 5u)
            return false;
        for (size_t i = 2u; i < len; ++i) {
            if (s[i] != '0')
                return false;
        }
        *out_q = 1000;
        return true;
    }
    if (s[0] == '0') {
        if (len == 1u) {
            *out_q = 0;
            return true;
        }
        if (s[1] != '.' || len > 5u)
            return false;
        int val   = 0;
        int scale = 100;
        for (size_t i = 2u; i < len; ++i) {
            if (s[i] < '0' || s[i] > '9')
                return false;
            val += (int)(s[i] - '0') * scale;
            scale /= 10;
        }
        *out_q = val;
        return true;
    }
    return false;
}

static const char*
summa_http_router__negotiate_encoding(const char* accept_encoding, bool allow_gzip, bool allow_deflate) {
    if (!accept_encoding || !*accept_encoding || (!allow_gzip && !allow_deflate))
        return nullptr;

    bool has_gzip     = false;
    bool has_deflate  = false;
    bool has_identity = false;
    bool has_star     = false;
    int  q_gzip       = 0;
    int  q_deflate    = 0;
    int  q_identity   = 0;
    int  q_star       = 0;

    const char* p = accept_encoding;
    while (*p != '\0') {
        const char* item_start = p;
        while (*p != '\0' && *p != ',')
            ++p;
        const char* item_end = p;
        if (*p == ',')
            ++p;

        const char* tok_end = item_start;
        while (tok_end < item_end && *tok_end != ';')
            ++tok_end;

        const char* tok_start = item_start;
        while (tok_start < tok_end && (*tok_start == ' ' || *tok_start == '\t'))
            ++tok_start;
        const char* tok_trim_end = tok_end;
        while (tok_trim_end > tok_start && (tok_trim_end[-1] == ' ' || tok_trim_end[-1] == '\t'))
            --tok_trim_end;
        if (tok_trim_end == tok_start)
            continue;

        int         q       = 1000;
        bool        valid_q = true;
        const char* param   = tok_end;
        while (param < item_end) {
            ++param;
            const char* pend = param;
            while (pend < item_end && *pend != ';')
                ++pend;
            const char* ps = param;
            while (ps < pend && (*ps == ' ' || *ps == '\t'))
                ++ps;
            const char* pe = pend;
            while (pe > ps && (pe[-1] == ' ' || pe[-1] == '\t'))
                --pe;
            if ((size_t)(pe - ps) >= 2u && (ps[0] == 'q' || ps[0] == 'Q')) {
                const char* eq = ps + 1;
                while (eq < pe && (*eq == ' ' || *eq == '\t'))
                    ++eq;
                if (eq < pe && *eq == '=') {
                    const char* qs = eq + 1;
                    while (qs < pe && (*qs == ' ' || *qs == '\t'))
                        ++qs;
                    if (!summa_http_router__parse_qvalue(qs, (size_t)(pe - qs), &q))
                        valid_q = false;
                    break;
                }
            }
            param = pend;
        }
        if (!valid_q)
            continue;

        size_t tlen = (size_t)(tok_trim_end - tok_start);
        if (summa_http_router__cmp_eq_ci_n(tok_start, tlen, "gzip") ||
            summa_http_router__cmp_eq_ci_n(tok_start, tlen, "x-gzip")) {
            if (!has_gzip || q > q_gzip)
                q_gzip = q;
            has_gzip = true;
        } else if (summa_http_router__cmp_eq_ci_n(tok_start, tlen, "deflate")) {
            if (!has_deflate || q > q_deflate)
                q_deflate = q;
            has_deflate = true;
        } else if (summa_http_router__cmp_eq_ci_n(tok_start, tlen, "identity")) {
            if (!has_identity || q > q_identity)
                q_identity = q;
            has_identity = true;
        } else if (tlen == 1u && tok_start[0] == '*') {
            if (!has_star || q > q_star)
                q_star = q;
            has_star = true;
        }
    }

    int eff_gzip    = allow_gzip ? (has_gzip ? q_gzip : (has_star ? q_star : 0)) : 0;
    int eff_deflate = allow_deflate ? (has_deflate ? q_deflate : (has_star ? q_star : 0)) : 0;
    int eff_ident   = has_identity ? q_identity : 0;

    const char* best_enc = nullptr;
    int         best_q   = 0;
    if (eff_gzip > 0 && eff_gzip >= eff_deflate) {
        best_enc = "gzip";
        best_q   = eff_gzip;
    } else if (eff_deflate > 0) {
        best_enc = "deflate";
        best_q   = eff_deflate;
    }

    if (!best_enc || best_q <= 0)
        return nullptr;
    if (has_identity && eff_ident > best_q)
        return nullptr;
    return best_enc;
}

#endif /* SUMMA_HTTP_ROUTER_COMPRESS_HELPERS_ONCE */

/* ── C Router Implementation ──────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_ROUTER_IMPLEMENTATION
#ifndef SUMMA_HTTP_ROUTER_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ── Internal Types ───────────────────────────────────────────────────────── */

typedef enum SummaHttpRouterSegKind {
    SUMMA_HTTP_ROUTER_SEG_SPLAT  = 1,
    SUMMA_HTTP_ROUTER_SEG_PARAM  = 2,
    SUMMA_HTTP_ROUTER_SEG_REGEX  = 3,
    SUMMA_HTTP_ROUTER_SEG_STATIC = 4,
} SummaHttpRouterSegKind;

typedef struct SummaHttpRouterSegment {
    SummaHttpRouterSegKind kind;
    char*                  literal;   /* STATIC: segment text; PARAM/REGEX/SPLAT: param name */
    char*                  regex_src; /* REGEX: raw regex source (kept for mount deep-copy) */
    SummaRegex*            regex;     /* REGEX: compiled PikeVM regex */
} SummaHttpRouterSegment;

typedef struct SummaHttpRouterMwEntry {
    SummaHttpMiddlewareFn fn;
    void*                 ctx;
} SummaHttpRouterMwEntry;

typedef struct SummaHttpRouterRoute {
    char*                   method; /* nullptr => wildcard method */
    char*                   pattern;
    char*                   accept_query; /* optional RFC 10008 Accept-Query header value */
    SummaHttpRouterSegment* segs;
    size_t                  seg_count;
    bool                    has_splat;
    bool                    has_trailing_slash;
    SummaHttpHandlerFn      handler;
    void*                   userdata;
    SummaHttpRouterMwEntry* mws;
    size_t                  mw_count;
    size_t                  reg_index;
} SummaHttpRouterRoute;

struct SummaHttpRouter {
    SummaHttpRouterRoute*      routes;
    size_t                     route_count;
    size_t                     route_cap;
    SummaHttpRouterMwEntry*    mws;
    size_t                     mw_count;
    size_t                     mw_cap;
    SummaHttpRouterSlashPolicy slash_policy;
    SummaHttpHandlerFn         not_found_handler;
    void*                      not_found_userdata;
    SummaHttpHandlerFn         method_not_allowed_handler;
    void*                      method_not_allowed_userdata;
};

struct SummaHttpNext {
    const SummaHttpRouterMwEntry* global_mws;
    size_t                        global_count;
    const SummaHttpRouterMwEntry* route_mws;
    size_t                        route_count;
    size_t                        index;
    SummaHttpHandlerFn            final_handler;
    void*                         final_userdata;
};

typedef struct SummaHttpRouterActiveCtx {
    const SummaHttpRequest*          req;
    const SummaHttpRouteParams*      params;
    struct SummaHttpRouterActiveCtx* prev;
} SummaHttpRouterActiveCtx;

static _Thread_local SummaHttpRouterActiveCtx* summa_http_router__tls_ctx = nullptr;

typedef struct SummaHttpRouterSlice {
    const char* ptr;
    size_t      len;
} SummaHttpRouterSlice;

typedef struct SummaHttpRouterSplitPath {
    SummaHttpRouterSlice* segs;
    size_t                count;
    bool                  has_trailing_slash;
    bool                  valid;
} SummaHttpRouterSplitPath;

/* ── Internal String Helpers ──────────────────────────────────────────────── */

static char* summa_http_router__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_http_router__strdup(const char* s) {
    if (!s)
        return nullptr;
    return summa_http_router__strdup_n(s, strlen(s));
}

static bool summa_http_router__eq_ci(const char* a, const char* b) {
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

static void summa_http_router__params_free(SummaHttpRouteParams* params) {
    if (!params)
        return;
    for (size_t i = 0u; i < params->count; ++i) {
        free(params->items[i].name);
        free(params->items[i].value);
        params->items[i].name  = nullptr;
        params->items[i].value = nullptr;
    }
    params->count = 0u;
}

static void summa_http_router__route_free(SummaHttpRouterRoute* rt) {
    if (!rt)
        return;
    free(rt->method);
    free(rt->pattern);
    free(rt->accept_query);
    for (size_t i = 0u; i < rt->seg_count; ++i) {
        free(rt->segs[i].literal);
        free(rt->segs[i].regex_src);
        if (rt->segs[i].regex)
            summa_regex_free(rt->segs[i].regex);
    }
    free(rt->segs);
    free(rt->mws);
    memset(rt, 0, sizeof(*rt));
}

/* ── Pattern & Path Parsing ───────────────────────────────────────────────── */

static bool summa_http_router__split_path(const char* path, SummaHttpRouterSplitPath* out) {
    memset(out, 0, sizeof(*out));
    if (!path || path[0] != '/')
        return false;

    size_t len = strlen(path);
    if (len == 1u) {
        out->valid = true;
        return true;
    }

    size_t end = len;
    if (path[end - 1u] == '/') {
        out->has_trailing_slash = true;
        end--;
    }

    /* Count segments between leading '/' and end. */
    size_t cap   = 8u;
    size_t count = 0u;
    if (end > 1u) {
        out->segs = malloc(cap * sizeof(*out->segs));
        if (!out->segs)
            return false;
        size_t pos = 1u;
        while (pos <= end) {
            size_t next = pos;
            while (next < end && path[next] != '/')
                next++;
            if (count == cap) {
                size_t                ncap = cap * 2u;
                SummaHttpRouterSlice* ns   = realloc(out->segs, ncap * sizeof(*ns));
                if (!ns) {
                    free(out->segs);
                    memset(out, 0, sizeof(*out));
                    return false;
                }
                out->segs = ns;
                cap       = ncap;
            }
            out->segs[count].ptr = path + pos;
            out->segs[count].len = next - pos;
            count++;
            if (next >= end)
                break;
            pos = next + 1u;
        }
    }

    out->count = count;
    out->valid = true;
    return true;
}

static bool summa_http_router__parse_pattern(const char*              pattern,
                                             SummaHttpRouterSegment** out_segs,
                                             size_t*                  out_count,
                                             bool*                    out_has_splat,
                                             bool*                    out_has_trailing_slash) {
    *out_segs               = nullptr;
    *out_count              = 0u;
    *out_has_splat          = false;
    *out_has_trailing_slash = false;

    SummaHttpRouterSplitPath sp;
    if (!summa_http_router__split_path(pattern, &sp))
        return false;

    if (sp.count == 0u) {
        *out_has_trailing_slash = sp.has_trailing_slash;
        free(sp.segs);
        return true;
    }

    SummaHttpRouterSegment* segs = calloc(sp.count, sizeof(*segs));
    if (!segs) {
        free(sp.segs);
        return false;
    }

    size_t param_count = 0u;
    for (size_t i = 0u; i < sp.count; ++i) {
        const char* s = sp.segs[i].ptr;
        size_t      n = sp.segs[i].len;
        if (n == 0u) {
            /* Reject empty segments in route patterns (e.g., `/a//b`). */
            goto fail;
        }

        if (s[0] == '*') {
            if (i + 1u != sp.count || sp.has_trailing_slash)
                goto fail; /* Splat must be the trailing segment */
            if (++param_count > SUMMA_HTTP_ROUTER_MAX_PARAMS)
                goto fail;
            segs[i].kind    = SUMMA_HTTP_ROUTER_SEG_SPLAT;
            segs[i].literal = (n > 1u) ? summa_http_router__strdup_n(s + 1, n - 1u) : summa_http_router__strdup("*");
            if (!segs[i].literal)
                goto fail;
            *out_has_splat = true;
        } else if (s[0] == ':') {
            if (n < 2u)
                goto fail;
            if (++param_count > SUMMA_HTTP_ROUTER_MAX_PARAMS)
                goto fail;
            const char* lt = memchr(s + 1, '<', n - 1u);
            if (!lt) {
                segs[i].kind    = SUMMA_HTTP_ROUTER_SEG_PARAM;
                segs[i].literal = summa_http_router__strdup_n(s + 1, n - 1u);
                if (!segs[i].literal)
                    goto fail;
            } else {
                size_t name_len = (size_t)(lt - (s + 1));
                if (name_len == 0u || s[n - 1u] != '>')
                    goto fail;
                size_t rx_len = (size_t)((s + n - 1u) - (lt + 1));
                if (rx_len == 0u)
                    goto fail;
                segs[i].kind      = SUMMA_HTTP_ROUTER_SEG_REGEX;
                segs[i].literal   = summa_http_router__strdup_n(s + 1, name_len);
                segs[i].regex_src = summa_http_router__strdup_n(lt + 1, rx_len);
                if (!segs[i].literal || !segs[i].regex_src)
                    goto fail;
                SummaRegexError rerr = {0};
                segs[i].regex        = summa_regex_compile(segs[i].regex_src, SUMMA_REGEX_NONE, &rerr);
                if (!segs[i].regex)
                    goto fail;
            }
        } else {
            segs[i].kind    = SUMMA_HTTP_ROUTER_SEG_STATIC;
            segs[i].literal = summa_http_router__strdup_n(s, n);
            if (!segs[i].literal)
                goto fail;
        }
    }

    *out_segs               = segs;
    *out_count              = sp.count;
    *out_has_trailing_slash = sp.has_trailing_slash;
    free(sp.segs);
    return true;

fail:
    for (size_t j = 0u; j < sp.count; ++j) {
        free(segs[j].literal);
        free(segs[j].regex_src);
        if (segs[j].regex)
            summa_regex_free(segs[j].regex);
    }
    free(segs);
    free(sp.segs);
    return false;
}

static bool summa_http_router__match_route(const SummaHttpRouterRoute*     rt,
                                           const char*                     raw_path,
                                           const SummaHttpRouterSplitPath* sp,
                                           bool                            ignore_trailing_slash,
                                           SummaHttpRouteParams*           out_params) {
    if (out_params)
        summa_http_router__params_free(out_params);

    if (rt->has_splat) {
        size_t prefix_n = rt->seg_count - 1u;
        if (prefix_n == 0u) {
            /* Catch-all root splat pattern matches any path starting with '/'. */
            if (out_params) {
                char* k = summa_http_router__strdup(rt->segs[0].literal);
                char* v = summa_http_router__strdup(raw_path + 1);
                if (!k || !v) {
                    free(k);
                    free(v);
                    return false;
                }
                out_params->items[0].name  = k;
                out_params->items[0].value = v;
                out_params->count          = 1u;
            }
            return true;
        }

        if (sp->count < prefix_n)
            return false;
        if (sp->count == prefix_n && !sp->has_trailing_slash)
            return false;

        for (size_t i = 0u; i < prefix_n; ++i) {
            const SummaHttpRouterSegment* seg = &rt->segs[i];
            const char*                   rp  = sp->segs[i].ptr;
            size_t                        rl  = sp->segs[i].len;
            if (seg->kind == SUMMA_HTTP_ROUTER_SEG_STATIC) {
                if (rl != strlen(seg->literal) || memcmp(rp, seg->literal, rl) != 0)
                    goto no_match;
            } else if (seg->kind == SUMMA_HTTP_ROUTER_SEG_REGEX) {
                if (rl == 0u || !summa_regex_full_match(seg->regex, rp, rl, nullptr, 0u, nullptr))
                    goto no_match;
                if (out_params) {
                    if (out_params->count >= SUMMA_HTTP_ROUTER_MAX_PARAMS)
                        goto no_match;
                    char* k = summa_http_router__strdup(seg->literal);
                    char* v = summa_http_router__strdup_n(rp, rl);
                    if (!k || !v) {
                        free(k);
                        free(v);
                        goto no_match;
                    }
                    out_params->items[out_params->count].name  = k;
                    out_params->items[out_params->count].value = v;
                    out_params->count++;
                }
            } else if (seg->kind == SUMMA_HTTP_ROUTER_SEG_PARAM) {
                if (rl == 0u)
                    goto no_match;
                if (out_params) {
                    if (out_params->count >= SUMMA_HTTP_ROUTER_MAX_PARAMS)
                        goto no_match;
                    char* k = summa_http_router__strdup(seg->literal);
                    char* v = summa_http_router__strdup_n(rp, rl);
                    if (!k || !v) {
                        free(k);
                        free(v);
                        goto no_match;
                    }
                    out_params->items[out_params->count].name  = k;
                    out_params->items[out_params->count].value = v;
                    out_params->count++;
                }
            }
        }

        if (out_params) {
            if (out_params->count >= SUMMA_HTTP_ROUTER_MAX_PARAMS)
                goto no_match;
            const char* splat_val = (sp->count > prefix_n) ? sp->segs[prefix_n].ptr : "";
            char*       k         = summa_http_router__strdup(rt->segs[prefix_n].literal);
            char*       v         = summa_http_router__strdup(splat_val);
            if (!k || !v) {
                free(k);
                free(v);
                goto no_match;
            }
            out_params->items[out_params->count].name  = k;
            out_params->items[out_params->count].value = v;
            out_params->count++;
        }
        return true;
    }

    /* Non-splat route */
    if (sp->count != rt->seg_count)
        return false;
    if (!ignore_trailing_slash && sp->has_trailing_slash != rt->has_trailing_slash)
        return false;

    for (size_t i = 0u; i < rt->seg_count; ++i) {
        const SummaHttpRouterSegment* seg = &rt->segs[i];
        const char*                   rp  = sp->segs[i].ptr;
        size_t                        rl  = sp->segs[i].len;
        if (seg->kind == SUMMA_HTTP_ROUTER_SEG_STATIC) {
            if (rl != strlen(seg->literal) || memcmp(rp, seg->literal, rl) != 0)
                goto no_match;
        } else if (seg->kind == SUMMA_HTTP_ROUTER_SEG_REGEX) {
            if (rl == 0u || !summa_regex_full_match(seg->regex, rp, rl, nullptr, 0u, nullptr))
                goto no_match;
            if (out_params) {
                if (out_params->count >= SUMMA_HTTP_ROUTER_MAX_PARAMS)
                    goto no_match;
                char* k = summa_http_router__strdup(seg->literal);
                char* v = summa_http_router__strdup_n(rp, rl);
                if (!k || !v) {
                    free(k);
                    free(v);
                    goto no_match;
                }
                out_params->items[out_params->count].name  = k;
                out_params->items[out_params->count].value = v;
                out_params->count++;
            }
        } else if (seg->kind == SUMMA_HTTP_ROUTER_SEG_PARAM) {
            if (rl == 0u)
                goto no_match;
            if (out_params) {
                if (out_params->count >= SUMMA_HTTP_ROUTER_MAX_PARAMS)
                    goto no_match;
                char* k = summa_http_router__strdup(seg->literal);
                char* v = summa_http_router__strdup_n(rp, rl);
                if (!k || !v) {
                    free(k);
                    free(v);
                    goto no_match;
                }
                out_params->items[out_params->count].name  = k;
                out_params->items[out_params->count].value = v;
                out_params->count++;
            }
        }
    }
    return true;

no_match:
    if (out_params)
        summa_http_router__params_free(out_params);
    return false;
}

/* Returns > 0 if route `a` has strictly higher specificity than `b`, < 0 if `b` wins. */
static int summa_http_router__compare_specificity(const SummaHttpRouterRoute* a, const SummaHttpRouterRoute* b) {
    size_t min_n = (a->seg_count < b->seg_count) ? a->seg_count : b->seg_count;
    for (size_t i = 0u; i < min_n; ++i) {
        int ra = (int)a->segs[i].kind;
        int rb = (int)b->segs[i].kind;
        if (ra != rb)
            return ra - rb;
    }
    if (a->has_splat != b->has_splat)
        return a->has_splat ? -1 : 1;
    if (a->seg_count != b->seg_count)
        return (a->seg_count > b->seg_count) ? 1 : -1;
    bool a_exact = (a->method != nullptr);
    bool b_exact = (b->method != nullptr);
    if (a_exact != b_exact)
        return a_exact ? 1 : -1;
    return (a->reg_index < b->reg_index) ? 1 : -1;
}

/* ── Router Lifecycle & Registration ──────────────────────────────────────── */

SummaHttpRouter* summa_http_router_create(void) {
    return calloc(1u, sizeof(SummaHttpRouter));
}

void summa_http_router_destroy(SummaHttpRouter* r) {
    if (!r)
        return;
    for (size_t i = 0u; i < r->route_count; ++i)
        summa_http_router__route_free(&r->routes[i]);
    free(r->routes);
    free(r->mws);
    free(r);
}

void summa_http_router_set_slash_policy(SummaHttpRouter* r, SummaHttpRouterSlashPolicy policy) {
    if (!r)
        return;
    r->slash_policy = policy;
}

void summa_http_router_set_not_found(SummaHttpRouter* r, SummaHttpHandlerFn handler, void* userdata) {
    if (!r)
        return;
    r->not_found_handler  = handler;
    r->not_found_userdata = userdata;
}

void summa_http_router_set_method_not_allowed(SummaHttpRouter* r, SummaHttpHandlerFn handler, void* userdata) {
    if (!r)
        return;
    r->method_not_allowed_handler  = handler;
    r->method_not_allowed_userdata = userdata;
}

static bool summa_http_router__append_route(SummaHttpRouter*              r,
                                            const char*                   method_or_null,
                                            const char*                   pattern,
                                            const char*                   accept_query,
                                            SummaHttpHandlerFn            handler,
                                            void*                         userdata,
                                            const SummaHttpRouterMwEntry* extra_mws,
                                            size_t                        extra_mw_count) {
    if (!r || !pattern || !handler)
        return false;

    SummaHttpRouterSegment* segs               = nullptr;
    size_t                  seg_count          = 0u;
    bool                    has_splat          = false;
    bool                    has_trailing_slash = false;
    if (!summa_http_router__parse_pattern(pattern, &segs, &seg_count, &has_splat, &has_trailing_slash))
        return false;

    char* method_copy = nullptr;
    if (method_or_null && *method_or_null && strcmp(method_or_null, "*") != 0) {
        method_copy = summa_http_router__strdup(method_or_null);
        if (!method_copy)
            goto fail;
    }

    char* pattern_copy = summa_http_router__strdup(pattern);
    if (!pattern_copy)
        goto fail;

    char* aq_copy = nullptr;
    if (accept_query && *accept_query) {
        aq_copy = summa_http_router__strdup(accept_query);
        if (!aq_copy) {
            free(pattern_copy);
            goto fail;
        }
    }

    SummaHttpRouterMwEntry* mws_copy = nullptr;
    if (extra_mw_count > 0u && extra_mws) {
        mws_copy = malloc(extra_mw_count * sizeof(*mws_copy));
        if (!mws_copy) {
            free(aq_copy);
            free(pattern_copy);
            goto fail;
        }
        memcpy(mws_copy, extra_mws, extra_mw_count * sizeof(*mws_copy));
    }

    if (r->route_count == r->route_cap) {
        size_t                ncap = r->route_cap ? r->route_cap * 2u : 16u;
        SummaHttpRouterRoute* nr   = realloc(r->routes, ncap * sizeof(*nr));
        if (!nr) {
            free(mws_copy);
            free(aq_copy);
            free(pattern_copy);
            goto fail;
        }
        r->routes    = nr;
        r->route_cap = ncap;
    }

    SummaHttpRouterRoute* rt = &r->routes[r->route_count];
    *rt                      = (SummaHttpRouterRoute){
        .method             = method_copy,
        .pattern            = pattern_copy,
        .accept_query       = aq_copy,
        .segs               = segs,
        .seg_count          = seg_count,
        .has_splat          = has_splat,
        .has_trailing_slash = has_trailing_slash,
        .handler            = handler,
        .userdata           = userdata,
        .mws                = mws_copy,
        .mw_count           = extra_mw_count,
        .reg_index          = r->route_count,
    };
    r->route_count++;
    return true;

fail:
    free(method_copy);
    for (size_t i = 0u; i < seg_count; ++i) {
        free(segs[i].literal);
        free(segs[i].regex_src);
        if (segs[i].regex)
            summa_regex_free(segs[i].regex);
    }
    free(segs);
    return false;
}

bool summa_http_router_route_ex(SummaHttpRouter*   r,
                                const char*        method_or_null,
                                const char*        pattern,
                                const char*        accept_query,
                                SummaHttpHandlerFn handler,
                                void*              userdata) {
    return summa_http_router__append_route(r, method_or_null, pattern, accept_query, handler, userdata, nullptr, 0u);
}

bool summa_http_router_route(
    SummaHttpRouter* r, const char* method_or_null, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route_ex(r, method_or_null, pattern, nullptr, handler, userdata);
}

bool summa_http_router_get(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "GET", pattern, handler, userdata);
}

bool summa_http_router_head(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "HEAD", pattern, handler, userdata);
}

bool summa_http_router_post(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "POST", pattern, handler, userdata);
}

bool summa_http_router_put(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "PUT", pattern, handler, userdata);
}

bool summa_http_router_delete(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "DELETE", pattern, handler, userdata);
}

bool summa_http_router_patch(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "PATCH", pattern, handler, userdata);
}

bool summa_http_router_options(SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata) {
    return summa_http_router_route(r, "OPTIONS", pattern, handler, userdata);
}

bool summa_http_router_query(
    SummaHttpRouter* r, const char* pattern, SummaHttpHandlerFn handler, void* userdata, const char* accept_query) {
    return summa_http_router_route_ex(r, "QUERY", pattern, accept_query, handler, userdata);
}

bool summa_http_router_use(SummaHttpRouter* r, SummaHttpMiddlewareFn mw, void* ctx) {
    if (!r || !mw)
        return false;
    if (r->mw_count == r->mw_cap) {
        size_t                  ncap = r->mw_cap ? r->mw_cap * 2u : 8u;
        SummaHttpRouterMwEntry* nm   = realloc(r->mws, ncap * sizeof(*nm));
        if (!nm)
            return false;
        r->mws    = nm;
        r->mw_cap = ncap;
    }
    r->mws[r->mw_count].fn  = mw;
    r->mws[r->mw_count].ctx = ctx;
    r->mw_count++;
    return true;
}

static char* summa_http_router__join_prefix(const char* prefix, const char* sub_pattern) {
    if (!prefix || !*prefix || strcmp(prefix, "/") == 0)
        return summa_http_router__strdup(sub_pattern);

    bool   need_lead = (prefix[0] != '/');
    size_t plen      = strlen(prefix);
    while (plen > 0u && prefix[plen - 1u] == '/')
        plen--;

    if (plen == 0u)
        return summa_http_router__strdup(sub_pattern);

    bool   sub_is_root = (strcmp(sub_pattern, "/") == 0);
    size_t slen        = sub_is_root ? 0u : strlen(sub_pattern);
    size_t total       = (need_lead ? 1u : 0u) + plen + slen;
    char*  out         = malloc(total + 1u);
    if (!out)
        return nullptr;

    size_t w = 0u;
    if (need_lead)
        out[w++] = '/';
    memcpy(out + w, prefix, plen);
    w += plen;
    if (slen > 0u) {
        memcpy(out + w, sub_pattern, slen);
        w += slen;
    }
    out[w] = '\0';
    return out;
}

bool summa_http_router_mount(SummaHttpRouter* parent, const char* prefix, const SummaHttpRouter* child) {
    if (!parent || !child || parent == child)
        return false;
    if (!prefix)
        prefix = "";

    for (size_t i = 0u; i < child->route_count; ++i) {
        const SummaHttpRouterRoute* rt     = &child->routes[i];
        char*                       joined = summa_http_router__join_prefix(prefix, rt->pattern);
        if (!joined)
            return false;

        size_t                  comb_count = child->mw_count + rt->mw_count;
        SummaHttpRouterMwEntry* comb_mws   = nullptr;
        if (comb_count > 0u) {
            comb_mws = malloc(comb_count * sizeof(*comb_mws));
            if (!comb_mws) {
                free(joined);
                return false;
            }
            if (child->mw_count > 0u)
                memcpy(comb_mws, child->mws, child->mw_count * sizeof(*comb_mws));
            if (rt->mw_count > 0u)
                memcpy(comb_mws + child->mw_count, rt->mws, rt->mw_count * sizeof(*comb_mws));
        }

        bool ok = summa_http_router__append_route(
            parent, rt->method, joined, rt->accept_query, rt->handler, rt->userdata, comb_mws, comb_count);
        free(comb_mws);
        free(joined);
        if (!ok)
            return false;
    }
    return true;
}

/* ── Allow / Accept-Query Synthesis & Built-in Dispatch Leaf Handlers ─────── */

static bool summa_http_router__allow_append(char* buf, size_t cap, size_t* io_len, const char* item) {
    size_t ilen = strlen(item);
    size_t sep  = (*io_len > 0u) ? 2u : 0u;
    if (*io_len + sep + ilen + 1u > cap)
        return false;
    if (sep > 0u) {
        buf[(*io_len)++] = ',';
        buf[(*io_len)++] = ' ';
    }
    memcpy(buf + *io_len, item, ilen);
    *io_len += ilen;
    buf[*io_len] = '\0';
    return true;
}

static void summa_http_router__build_allow_and_aq(const SummaHttpRouter*          r,
                                                  const char*                     path,
                                                  const SummaHttpRouterSplitPath* sp,
                                                  bool                            ignore_trailing_slash,
                                                  char*                           allow_buf,
                                                  size_t                          allow_cap,
                                                  char*                           aq_buf,
                                                  size_t                          aq_cap) {
    static const char* const CANONICAL[] = {
        "GET",
        "HEAD",
        "POST",
        "PUT",
        "DELETE",
        "PATCH",
        "OPTIONS",
        "QUERY",
    };
    bool        present[8] = {false};
    const char* custom[16] = {nullptr};
    size_t      custom_cnt = 0u;
    size_t      aq_len     = 0u;
    allow_buf[0]           = '\0';
    aq_buf[0]              = '\0';

    for (size_t i = 0u; i < r->route_count; ++i) {
        const SummaHttpRouterRoute* rt = &r->routes[i];
        if (!summa_http_router__match_route(rt, path, sp, ignore_trailing_slash, nullptr))
            continue;
        if (!rt->method) {
            for (size_t c = 0u; c < 8u; ++c)
                present[c] = true;
        } else {
            bool matched_canon = false;
            for (size_t c = 0u; c < 8u; ++c) {
                if (strcmp(rt->method, CANONICAL[c]) == 0) {
                    present[c]    = true;
                    matched_canon = true;
                    break;
                }
            }
            if (!matched_canon) {
                bool dup = false;
                for (size_t k = 0u; k < custom_cnt; ++k) {
                    if (strcmp(custom[k], rt->method) == 0) {
                        dup = true;
                        break;
                    }
                }
                if (!dup && custom_cnt < 16u)
                    custom[custom_cnt++] = rt->method;
            }
        }
        if (rt->accept_query && *rt->accept_query) {
            /* Append non-duplicate Accept-Query value */
            if (strstr(aq_buf, rt->accept_query) == nullptr)
                summa_http_router__allow_append(aq_buf, aq_cap, &aq_len, rt->accept_query);
        }
    }

    /* Implicit HEAD if GET is registered; OPTIONS is always advertised on matched paths. */
    if (present[0])
        present[1] = true;
    present[6] = true;

    size_t alen = 0u;
    for (size_t c = 0u; c < 8u; ++c) {
        if (present[c])
            summa_http_router__allow_append(allow_buf, allow_cap, &alen, CANONICAL[c]);
    }
    for (size_t k = 0u; k < custom_cnt; ++k)
        summa_http_router__allow_append(allow_buf, allow_cap, &alen, custom[k]);
}

typedef struct SummaHttpRouterLeafCtx {
    int                         kind; /* 0=route, 1=404, 2=405, 3=OPTIONS, 4=redirect */
    const SummaHttpRouterRoute* route;
    const SummaHttpRouter*      router;
    const char*                 allow_hdr;
    const char*                 accept_query_hdr;
    const char*                 redirect_loc;
    int                         redirect_status;
} SummaHttpRouterLeafCtx;

static void summa_http_router__leaf_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    const SummaHttpRouterLeafCtx* lc = userdata;
    switch (lc->kind) {
    case 0:
        if (lc->route->accept_query && *lc->route->accept_query)
            summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, lc->route->accept_query);
        lc->route->handler(req, resp, worker_id, worker_tls, lc->route->userdata);
        break;
    case 1:
        if (lc->router->not_found_handler) {
            lc->router->not_found_handler(req, resp, worker_id, worker_tls, lc->router->not_found_userdata);
        } else {
            resp->status = 404;
            summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
            summa_http_response_set_body_cstr(resp, "404 Not Found\n");
        }
        break;
    case 2:
        if (lc->allow_hdr && *lc->allow_hdr)
            summa_http_response_set_header(resp, "Allow", lc->allow_hdr);
        if (lc->accept_query_hdr && *lc->accept_query_hdr)
            summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, lc->accept_query_hdr);
        if (lc->router->method_not_allowed_handler) {
            lc->router->method_not_allowed_handler(
                req, resp, worker_id, worker_tls, lc->router->method_not_allowed_userdata);
        } else {
            resp->status = 405;
            summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
            summa_http_response_set_body_cstr(resp, "405 Method Not Allowed\n");
        }
        break;
    case 3:
        resp->status = 204;
        if (lc->allow_hdr && *lc->allow_hdr)
            summa_http_response_set_header(resp, "Allow", lc->allow_hdr);
        if (lc->accept_query_hdr && *lc->accept_query_hdr)
            summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, lc->accept_query_hdr);
        summa_http_response_set_body_cstr(resp, "");
        break;
    case 4:
        resp->status = lc->redirect_status;
        if (lc->redirect_loc)
            summa_http_response_set_header(resp, "Location", lc->redirect_loc);
        summa_http_response_set_body_cstr(resp, "");
        break;
    default:
        break;
    }
}

static void summa_http_router__next_step(const SummaHttpRequest* req,
                                         SummaHttpResponse*      resp,
                                         uint32_t                worker_id,
                                         void*                   worker_tls,
                                         const SummaHttpNext*    next) {
    if (!next)
        return;
    size_t total = next->global_count + next->route_count;
    if (next->index < total) {
        const SummaHttpRouterMwEntry* mw    = (next->index < next->global_count)
                                                  ? &next->global_mws[next->index]
                                                  : &next->route_mws[next->index - next->global_count];
        SummaHttpNext                 child = *next;
        child.index                         = next->index + 1u;
        mw->fn(req, resp, worker_id, worker_tls, summa_http_router__next_step, &child, mw->ctx);
    } else if (next->final_handler) {
        next->final_handler(req, resp, worker_id, worker_tls, next->final_userdata);
    }
}

/* ── Dispatch & Thread-Local Route Params Lookup ──────────────────────────── */

void summa_http_router_dispatch(const SummaHttpRouter*  r,
                                const SummaHttpRequest* req,
                                SummaHttpResponse*      resp,
                                uint32_t                worker_id,
                                void*                   worker_tls) {
    if (!r || !req || !resp)
        return;

    const char* req_path   = (req->path && *req->path) ? req->path : "/";
    const char* req_method = (req->method && *req->method) ? req->method : "GET";
    bool        ignore_ts  = (r->slash_policy == SUMMA_HTTP_ROUTER_SLASH_TRIM);

    SummaHttpRouteParams          params         = {0};
    SummaHttpRouterLeafCtx        leaf           = {.kind = 1, .router = r};
    char                          allow_buf[256] = {0};
    char                          aq_buf[256]    = {0};
    char*                         redirect_loc   = nullptr;
    const SummaHttpRouterMwEntry* route_mws      = nullptr;
    size_t                        route_mw_ct    = 0u;

    SummaHttpRouterSplitPath sp;
    if (summa_http_router__split_path(req_path, &sp)) {
        const SummaHttpRouterRoute* best_direct   = nullptr;
        const SummaHttpRouterRoute* best_head_get = nullptr;
        bool                        any_path_hit  = false;
        bool                        is_head       = (strcmp(req_method, "HEAD") == 0);
        bool                        is_options    = (strcmp(req_method, "OPTIONS") == 0);

        for (size_t i = 0u; i < r->route_count; ++i) {
            const SummaHttpRouterRoute* rt = &r->routes[i];
            if (!summa_http_router__match_route(rt, req_path, &sp, ignore_ts, nullptr))
                continue;
            any_path_hit = true;

            if (!rt->method || strcmp(rt->method, req_method) == 0) {
                if (!best_direct || summa_http_router__compare_specificity(rt, best_direct) > 0)
                    best_direct = rt;
            } else if (is_head && strcmp(rt->method, "GET") == 0) {
                if (!best_head_get || summa_http_router__compare_specificity(rt, best_head_get) > 0)
                    best_head_get = rt;
            }
        }

        const SummaHttpRouterRoute* chosen = best_direct ? best_direct : best_head_get;
        if (chosen) {
            (void)summa_http_router__match_route(chosen, req_path, &sp, ignore_ts, &params);
            leaf.kind   = 0;
            leaf.route  = chosen;
            route_mws   = chosen->mws;
            route_mw_ct = chosen->mw_count;
        } else if (any_path_hit) {
            summa_http_router__build_allow_and_aq(
                r, req_path, &sp, ignore_ts, allow_buf, sizeof(allow_buf), aq_buf, sizeof(aq_buf));
            leaf.allow_hdr        = allow_buf;
            leaf.accept_query_hdr = aq_buf;
            leaf.kind             = is_options ? 3 : 2;
        } else if (r->slash_policy == SUMMA_HTTP_ROUTER_SLASH_REDIRECT && strcmp(req_path, "/") != 0) {
            size_t plen = strlen(req_path);
            char*  alt  = nullptr;
            if (req_path[plen - 1u] == '/') {
                alt = summa_http_router__strdup_n(req_path, plen - 1u);
            } else {
                alt = malloc(plen + 2u);
                if (alt) {
                    memcpy(alt, req_path, plen);
                    alt[plen]      = '/';
                    alt[plen + 1u] = '\0';
                }
            }
            if (alt) {
                SummaHttpRouterSplitPath alt_sp;
                if (summa_http_router__split_path(alt, &alt_sp)) {
                    bool alt_hit = false;
                    for (size_t i = 0u; i < r->route_count; ++i) {
                        if (summa_http_router__match_route(&r->routes[i], alt, &alt_sp, false, nullptr)) {
                            alt_hit = true;
                            break;
                        }
                    }
                    free(alt_sp.segs);
                    if (alt_hit) {
                        if (req->query && *req->query) {
                            size_t alen  = strlen(alt);
                            size_t qlen  = strlen(req->query);
                            redirect_loc = malloc(alen + 1u + qlen + 1u);
                            if (redirect_loc) {
                                memcpy(redirect_loc, alt, alen);
                                redirect_loc[alen] = '?';
                                memcpy(redirect_loc + alen + 1u, req->query, qlen + 1u);
                            }
                            free(alt);
                        } else {
                            redirect_loc = alt;
                        }
                        if (redirect_loc) {
                            leaf.kind         = 4;
                            leaf.redirect_loc = redirect_loc;
                            leaf.redirect_status =
                                (strcmp(req_method, "GET") == 0 || strcmp(req_method, "HEAD") == 0) ? 301 : 308;
                        }
                    } else {
                        free(alt);
                    }
                } else {
                    free(alt);
                }
            }
        }
        free(sp.segs);
    }

    SummaHttpRouterActiveCtx active = {
        .req    = req,
        .params = &params,
        .prev   = summa_http_router__tls_ctx,
    };
    summa_http_router__tls_ctx = &active;

    SummaHttpNext chain = {
        .global_mws     = r->mws,
        .global_count   = r->mw_count,
        .route_mws      = route_mws,
        .route_count    = route_mw_ct,
        .index          = 0u,
        .final_handler  = summa_http_router__leaf_handler,
        .final_userdata = &leaf,
    };
    summa_http_router__next_step(req, resp, worker_id, worker_tls, &chain);

    summa_http_router__tls_ctx = active.prev;
    summa_http_router__params_free(&params);
    free(redirect_loc);
}

void summa_http_router_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    const SummaHttpRouter* r = userdata;
    if (!r) {
        if (resp) {
            resp->status = 500;
            summa_http_response_set_body_cstr(resp, "Router userdata is null\n");
        }
        return;
    }
    summa_http_router_dispatch(r, req, resp, worker_id, worker_tls);
}

const SummaHttpRouteParams* summa_http_router_params(const SummaHttpRequest* req) {
    if (!req)
        return nullptr;
    for (SummaHttpRouterActiveCtx* c = summa_http_router__tls_ctx; c; c = c->prev) {
        if (c->req == req)
            return c->params;
    }
    return nullptr;
}

const char* summa_http_router_param(const SummaHttpRequest* req, const char* name) {
    if (!req || !name || !*name)
        return nullptr;
    const SummaHttpRouteParams* p = summa_http_router_params(req);
    if (!p)
        return nullptr;
    for (size_t i = 0u; i < p->count; ++i) {
        if (p->items[i].name && strcmp(p->items[i].name, name) == 0)
            return p->items[i].value;
    }
    return nullptr;
}

/* ── Built-in CORS Middleware ─────────────────────────────────────────────── */

static const char* summa_http_router__resp_get_header(const SummaHttpResponse* resp, const char* name) {
    if (!resp || !name)
        return nullptr;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (resp->headers[i].name && summa_http_router__eq_ci(resp->headers[i].name, name))
            return resp->headers[i].value;
    }
    return nullptr;
}

static void summa_http_router__resp_append_vary(SummaHttpResponse* resp, const char* token) {
    if (!resp || !token || !*token)
        return;
    const char* existing = summa_http_router__resp_get_header(resp, "vary");
    if (!existing || !*existing) {
        (void)summa_http_response_set_header(resp, "Vary", token);
        return;
    }
    const char* s = existing;
    while (*s == ' ' || *s == '\t')
        ++s;
    if (strcmp(s, "*") == 0 || summa_http_router__header_has_token_ci(existing, token))
        return;

    size_t elen   = strlen(existing);
    size_t tlen   = strlen(token);
    char*  merged = malloc(elen + 2u + tlen + 1u);
    if (!merged)
        return;
    memcpy(merged, existing, elen);
    merged[elen]      = ',';
    merged[elen + 1u] = ' ';
    memcpy(merged + elen + 2u, token, tlen + 1u);
    (void)summa_http_response_set_header(resp, "Vary", merged);
    free(merged);
}

SummaHttpCorsConfig summa_http_cors_config_default(void) {
    return (SummaHttpCorsConfig){
        .allow_origin      = "*",
        .allow_methods     = "GET, HEAD, POST, PUT, DELETE, PATCH, OPTIONS, QUERY",
        .allow_headers     = nullptr,
        .expose_headers    = nullptr,
        .allow_credentials = false,
        .max_age           = 0,
    };
}

void summa_http_router_cors_middleware(const SummaHttpRequest* req,
                                       SummaHttpResponse*      resp,
                                       uint32_t                worker_id,
                                       void*                   worker_tls,
                                       SummaHttpNextFn         next,
                                       const SummaHttpNext*    next_ctx,
                                       void*                   mw_ctx) {
    SummaHttpCorsConfig        def_cfg = summa_http_cors_config_default();
    const SummaHttpCorsConfig* cfg     = mw_ctx ? (const SummaHttpCorsConfig*)mw_ctx : &def_cfg;

    const char* req_origin  = summa_http_request_header(req, "origin");
    const char* req_acrm    = summa_http_request_header(req, "access-control-request-method");
    const char* req_acrh    = summa_http_request_header(req, "access-control-request-headers");
    const char* origin_out  = (cfg->allow_origin && *cfg->allow_origin) ? cfg->allow_origin : "*";
    bool        vary_origin = false;

    if (cfg->allow_credentials && strcmp(origin_out, "*") == 0 && req_origin && *req_origin) {
        origin_out  = req_origin;
        vary_origin = true;
    } else if (strcmp(origin_out, "*") != 0) {
        vary_origin = true;
    }

    bool is_preflight = (req->method && strcmp(req->method, "OPTIONS") == 0 && req_acrm && *req_acrm);
    if (is_preflight) {
        resp->status = 204;
        summa_http_response_set_header(resp, "Access-Control-Allow-Origin", origin_out);
        if (vary_origin)
            summa_http_router__resp_append_vary(resp, "Origin");
        const char* methods = (cfg->allow_methods && *cfg->allow_methods)
                                  ? cfg->allow_methods
                                  : "GET, HEAD, POST, PUT, DELETE, PATCH, OPTIONS, QUERY";
        summa_http_response_set_header(resp, "Access-Control-Allow-Methods", methods);
        const char* hdrs = (cfg->allow_headers && *cfg->allow_headers)
                               ? cfg->allow_headers
                               : ((req_acrh && *req_acrh) ? req_acrh : "Content-Type, Authorization");
        summa_http_response_set_header(resp, "Access-Control-Allow-Headers", hdrs);
        if (cfg->allow_credentials)
            summa_http_response_set_header(resp, "Access-Control-Allow-Credentials", "true");
        if (cfg->max_age > 0) {
            char age_buf[32];
            snprintf(age_buf, sizeof(age_buf), "%d", cfg->max_age);
            summa_http_response_set_header(resp, "Access-Control-Max-Age", age_buf);
        }
        summa_http_response_set_body_cstr(resp, "");
        return;
    }

    next(req, resp, worker_id, worker_tls, next_ctx);

    summa_http_response_set_header(resp, "Access-Control-Allow-Origin", origin_out);
    if (vary_origin)
        summa_http_router__resp_append_vary(resp, "Origin");
    if (cfg->expose_headers && *cfg->expose_headers)
        summa_http_response_set_header(resp, "Access-Control-Expose-Headers", cfg->expose_headers);
    if (cfg->allow_credentials)
        summa_http_response_set_header(resp, "Access-Control-Allow-Credentials", "true");
}

/* ── Built-in Access Logger Middleware ────────────────────────────────────── */

static uint64_t summa_http_router__now_us(void) {
    struct timespec ts = {0};
    if (timespec_get(&ts, TIME_UTC) == 0)
        return 0u;
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

void summa_http_router_logger_middleware(const SummaHttpRequest* req,
                                         SummaHttpResponse*      resp,
                                         uint32_t                worker_id,
                                         void*                   worker_tls,
                                         SummaHttpNextFn         next,
                                         const SummaHttpNext*    next_ctx,
                                         void*                   mw_ctx) {
    uint64_t t0 = summa_http_router__now_us();
    next(req, resp, worker_id, worker_tls, next_ctx);
    uint64_t t1 = summa_http_router__now_us();
    uint64_t dt = (t1 >= t0) ? (t1 - t0) : 0u;

    const SummaHttpLoggerConfig* cfg = mw_ctx;
    if (cfg && cfg->callback) {
        cfg->callback(req, resp, dt, cfg->user_ctx);
    } else if (!cfg) {
        fprintf(stderr,
                "[summa-http] %s %s -> %d (%llu us)\n",
                (req && req->method) ? req->method : "-",
                (req && req->path) ? req->path : "/",
                resp ? resp->status : 0,
                (unsigned long long)dt);
    }
}

/* ── Built-in Gzip / Deflate Compression Middleware ───────────────────────── */

SummaHttpCompressConfig summa_http_compress_config_default(void) {
    return (SummaHttpCompressConfig){
        .min_bytes          = SUMMA_HTTP_COMPRESS_DEFAULT_MIN_BYTES,
        .level              = SUMMA_DEFLATE_LEVEL_BALANCED,
        .disable_gzip       = false,
        .disable_deflate    = false,
        .compress_all_types = false,
    };
}

void summa_http_router_compress_middleware(const SummaHttpRequest* req,
                                           SummaHttpResponse*      resp,
                                           uint32_t                worker_id,
                                           void*                   worker_tls,
                                           SummaHttpNextFn         next,
                                           const SummaHttpNext*    next_ctx,
                                           void*                   mw_ctx) {
    next(req, resp, worker_id, worker_tls, next_ctx);

    if (!req || !resp)
        return;

    SummaHttpCompressConfig cfg =
        mw_ctx ? *(const SummaHttpCompressConfig*)mw_ctx : summa_http_compress_config_default();
    if (cfg.disable_gzip && cfg.disable_deflate)
        return;

    if (req->method && strcmp(req->method, "HEAD") == 0)
        return;
    if (resp->status < 200 || resp->status == 204 || resp->status == 205 || resp->status == 304)
        return;

    const char* existing_ce = summa_http_router__resp_get_header(resp, "content-encoding");
    if (existing_ce && *existing_ce)
        return;
    const char* content_range = summa_http_router__resp_get_header(resp, "content-range");
    if (content_range && *content_range)
        return;
    const char* cache_ctrl = summa_http_router__resp_get_header(resp, "cache-control");
    if (cache_ctrl && summa_http_router__header_has_token_ci(cache_ctrl, "no-transform"))
        return;

    size_t min_bytes = (cfg.min_bytes > 0u) ? cfg.min_bytes : SUMMA_HTTP_COMPRESS_DEFAULT_MIN_BYTES;
    if (!resp->body || resp->body_len < min_bytes)
        return;

    if (!cfg.compress_all_types) {
        const char* ct = summa_http_router__resp_get_header(resp, "content-type");
        if (!summa_http_router__is_compressible_mime(ct))
            return;
    }

    summa_http_router__resp_append_vary(resp, "Accept-Encoding");

    const char* ae_vals[16];
    size_t      ae_count = summa_http_request_header_all(req, "accept-encoding", ae_vals, 16u);
    if (ae_count == 0u)
        return;
    size_t ae_cap = (ae_count < 16u) ? ae_count : 16u;

    const char* chosen_ae = ae_vals[0];
    char*       joined_ae = nullptr;
    if (ae_cap > 1u) {
        size_t total = 1u;
        for (size_t i = 0u; i < ae_cap; ++i) {
            if (ae_vals[i] && *ae_vals[i])
                total += strlen(ae_vals[i]) + 2u;
        }
        joined_ae = malloc(total);
        if (!joined_ae)
            return;
        size_t pos = 0u;
        for (size_t i = 0u; i < ae_cap; ++i) {
            if (!ae_vals[i] || !*ae_vals[i])
                continue;
            size_t len = strlen(ae_vals[i]);
            if (pos > 0u) {
                joined_ae[pos++] = ',';
                joined_ae[pos++] = ' ';
            }
            memcpy(joined_ae + pos, ae_vals[i], len);
            pos += len;
        }
        joined_ae[pos] = '\0';
        chosen_ae      = joined_ae;
    }

    const char* enc = summa_http_router__negotiate_encoding(chosen_ae, !cfg.disable_gzip, !cfg.disable_deflate);
    free(joined_ae);
    if (!enc)
        return;

    int level = cfg.level;
    if (level <= 0)
        level = SUMMA_DEFLATE_LEVEL_BALANCED;
    else if (level > 9)
        level = 9;
    SummaDeflateCompressOptions dopts = {.level = level};

    SummaDeflateResult cres = (strcmp(enc, "gzip") == 0)
                                  ? summa_gzip_compress((const uint8_t*)resp->body, resp->body_len, &dopts)
                                  : summa_zlib_compress((const uint8_t*)resp->body, resp->body_len, &dopts);

    if (cres.error == SUMMA_DEFLATE_OK && cres.data && cres.len < resp->body_len) {
        if (summa_http_response_set_body(resp, (const char*)cres.data, cres.len)) {
            (void)summa_http_response_set_header(resp, "Content-Encoding", enc);
            const char* etag = summa_http_router__resp_get_header(resp, "etag");
            if (etag) {
                while (*etag == ' ' || *etag == '\t')
                    ++etag;
                if (etag[0] == '"') {
                    size_t elen  = strlen(etag);
                    char*  wetag = malloc(elen + 3u);
                    if (wetag) {
                        wetag[0] = 'W';
                        wetag[1] = '/';
                        memcpy(wetag + 2u, etag, elen + 1u);
                        (void)summa_http_response_set_header(resp, "ETag", wetag);
                        free(wetag);
                    }
                }
            }
        }
    }
    summa_deflate_result_free(&cres);
}

/* ── Built-in Static Directory Responder Helper ───────────────────────────── */

SummaHttpStaticConfig summa_http_static_config_default(const char* root_dir) {
    return (SummaHttpStaticConfig){
        .root_dir       = root_dir,
        .param_name     = "filepath",
        .index_file     = "index.html",
        .max_file_bytes = SUMMA_HTTP_ROUTER_DEFAULT_MAX_STATIC_BYTES,
    };
}

const char* summa_http_router_guess_mime(const char* path) {
    if (!path)
        return "application/octet-stream";
    const char* dot = strrchr(path, '.');
    if (!dot || dot[1] == '\0')
        return "application/octet-stream";
    const char* ext = dot + 1;
    if (summa_http_router__eq_ci(ext, "html") || summa_http_router__eq_ci(ext, "htm"))
        return "text/html; charset=utf-8";
    if (summa_http_router__eq_ci(ext, "css"))
        return "text/css; charset=utf-8";
    if (summa_http_router__eq_ci(ext, "js") || summa_http_router__eq_ci(ext, "mjs"))
        return "text/javascript; charset=utf-8";
    if (summa_http_router__eq_ci(ext, "json"))
        return "application/json; charset=utf-8";
    if (summa_http_router__eq_ci(ext, "txt"))
        return "text/plain; charset=utf-8";
    if (summa_http_router__eq_ci(ext, "xml"))
        return "application/xml; charset=utf-8";
    if (summa_http_router__eq_ci(ext, "svg"))
        return "image/svg+xml";
    if (summa_http_router__eq_ci(ext, "png"))
        return "image/png";
    if (summa_http_router__eq_ci(ext, "jpg") || summa_http_router__eq_ci(ext, "jpeg"))
        return "image/jpeg";
    if (summa_http_router__eq_ci(ext, "gif"))
        return "image/gif";
    if (summa_http_router__eq_ci(ext, "webp"))
        return "image/webp";
    if (summa_http_router__eq_ci(ext, "ico"))
        return "image/x-icon";
    if (summa_http_router__eq_ci(ext, "wasm"))
        return "application/wasm";
    if (summa_http_router__eq_ci(ext, "pdf"))
        return "application/pdf";
    if (summa_http_router__eq_ci(ext, "csv"))
        return "text/csv; charset=utf-8";
    return "application/octet-stream";
}

static int summa_http_router__hex_val(char c) {
    if (c >= '0' && c <= '9')
        return (int)(c - '0');
    if (c >= 'a' && c <= 'f')
        return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F')
        return (int)(c - 'A' + 10);
    return -1;
}

static bool summa_http_router__decode_rel_path(const char* raw, char** out_decoded) {
    *out_decoded = nullptr;
    if (!raw)
        return false;
    size_t len = strlen(raw);
    char*  buf = malloc(len + 1u);
    if (!buf)
        return false;

    size_t w = 0u;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '\\') {
            free(buf);
            return false;
        }
        if (c == '%') {
            if (i + 2u >= len) {
                free(buf);
                return false;
            }
            int hi = summa_http_router__hex_val(raw[i + 1u]);
            int lo = summa_http_router__hex_val(raw[i + 2u]);
            if (hi < 0 || lo < 0) {
                free(buf);
                return false;
            }
            unsigned char dec = (unsigned char)((hi << 4) | lo);
            if (dec == '\0' || dec == '\\') {
                free(buf);
                return false;
            }
            buf[w++] = (char)dec;
            i += 2u;
        } else {
            buf[w++] = (char)c;
        }
    }
    buf[w]       = '\0';
    *out_decoded = buf;
    return true;
}

static void summa_http_router__set_text_err(SummaHttpResponse* resp, int status, const char* msg) {
    resp->status = status;
    summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
    summa_http_response_set_body_cstr(resp, msg);
}

bool summa_http_router_serve_static_file(const char*        root_dir,
                                         const char*        rel_path,
                                         const char*        index_file,
                                         size_t             max_file_bytes,
                                         SummaHttpResponse* resp) {
    if (!resp)
        return false;
    if (!root_dir || !*root_dir || !rel_path) {
        summa_http_router__set_text_err(resp, 404, "404 Not Found\n");
        return false;
    }
    if (max_file_bytes == 0u)
        max_file_bytes = SUMMA_HTTP_ROUTER_DEFAULT_MAX_STATIC_BYTES;

    char* decoded = nullptr;
    if (!summa_http_router__decode_rel_path(rel_path, &decoded)) {
        summa_http_router__set_text_err(resp, 403, "403 Forbidden\n");
        return false;
    }

    if (decoded[0] == '/') {
        free(decoded);
        summa_http_router__set_text_err(resp, 403, "403 Forbidden\n");
        return false;
    }

    /* Validate every segment: reject ".", "..", empty internal segments. */
    size_t dlen      = strlen(decoded);
    bool   wants_dir = (dlen == 0u || decoded[dlen - 1u] == '/');
    size_t scan_end  = (dlen > 0u && decoded[dlen - 1u] == '/') ? (dlen - 1u) : dlen;

    const char* seg_ptrs[64];
    size_t      seg_lens[64];
    size_t      seg_cnt = 0u;

    size_t pos = 0u;
    while (pos < scan_end) {
        size_t next = pos;
        while (next < scan_end && decoded[next] != '/')
            next++;
        size_t slen = next - pos;
        if (slen == 0u || (slen == 1u && decoded[pos] == '.') ||
            (slen == 2u && decoded[pos] == '.' && decoded[pos + 1u] == '.')) {
            free(decoded);
            summa_http_router__set_text_err(resp, 403, "403 Forbidden\n");
            return false;
        }
        if (seg_cnt >= 64u) {
            free(decoded);
            summa_http_router__set_text_err(resp, 403, "403 Forbidden\n");
            return false;
        }
        seg_ptrs[seg_cnt] = decoded + pos;
        seg_lens[seg_cnt] = slen;
        seg_cnt++;
        pos = (next < scan_end) ? (next + 1u) : scan_end;
    }

    int dir_fd = open(root_dir, O_RDONLY | O_DIRECTORY);
    if (dir_fd < 0) {
        free(decoded);
        summa_http_router__set_text_err(resp, 404, "404 Not Found\n");
        return false;
    }

    /* Traverse directories component-by-component with O_NOFOLLOW to prevent symlink escapes. */
    size_t dir_steps = wants_dir ? seg_cnt : (seg_cnt > 0u ? seg_cnt - 1u : 0u);
    for (size_t i = 0u; i < dir_steps; ++i) {
        char* comp = summa_http_router__strdup_n(seg_ptrs[i], seg_lens[i]);
        if (!comp) {
            close(dir_fd);
            free(decoded);
            summa_http_router__set_text_err(resp, 500, "500 Internal Server Error\n");
            return false;
        }
        int next_fd = openat(dir_fd, comp, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        int saved   = errno;
        free(comp);
        close(dir_fd);
        if (next_fd < 0) {
            free(decoded);
            if (saved == ELOOP || saved == EACCES)
                summa_http_router__set_text_err(resp, 403, "403 Forbidden\n");
            else
                summa_http_router__set_text_err(resp, 404, "404 Not Found\n");
            return false;
        }
        dir_fd = next_fd;
    }

    char* target_name = nullptr;
    if (wants_dir) {
        if (!index_file || !*index_file || strchr(index_file, '/') || strchr(index_file, '\\') ||
            strcmp(index_file, ".") == 0 || strcmp(index_file, "..") == 0) {
            close(dir_fd);
            free(decoded);
            summa_http_router__set_text_err(resp, 404, "404 Not Found\n");
            return false;
        }
        target_name = summa_http_router__strdup(index_file);
    } else {
        target_name = summa_http_router__strdup_n(seg_ptrs[seg_cnt - 1u], seg_lens[seg_cnt - 1u]);
    }
    free(decoded);
    if (!target_name) {
        close(dir_fd);
        summa_http_router__set_text_err(resp, 500, "500 Internal Server Error\n");
        return false;
    }

    int file_fd = openat(dir_fd, target_name, O_RDONLY | O_NOFOLLOW);
    int saved   = errno;
    if (file_fd >= 0) {
        struct stat st;
        if (fstat(file_fd, &st) == 0 && S_ISDIR(st.st_mode) && index_file && *index_file && !strchr(index_file, '/') &&
            !strchr(index_file, '\\') && strcmp(index_file, ".") != 0 && strcmp(index_file, "..") != 0) {
            int sub_fd = openat(file_fd, index_file, O_RDONLY | O_NOFOLLOW);
            saved      = errno;
            close(file_fd);
            file_fd = sub_fd;
            free(target_name);
            target_name = summa_http_router__strdup(index_file);
        }
    }
    close(dir_fd);

    if (file_fd < 0 || !target_name) {
        if (file_fd >= 0)
            close(file_fd);
        free(target_name);
        if (saved == ELOOP || saved == EACCES)
            summa_http_router__set_text_err(resp, 403, "403 Forbidden\n");
        else
            summa_http_router__set_text_err(resp, 404, "404 Not Found\n");
        return false;
    }

    struct stat st;
    if (fstat(file_fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(file_fd);
        free(target_name);
        summa_http_router__set_text_err(resp, 404, "404 Not Found\n");
        return false;
    }

    if (st.st_size < 0 || (uint64_t)st.st_size > (uint64_t)max_file_bytes) {
        close(file_fd);
        free(target_name);
        summa_http_router__set_text_err(resp, 413, "413 Content Too Large\n");
        return false;
    }

    size_t fsz = (size_t)st.st_size;
    char*  buf = malloc(fsz + 1u);
    if (!buf) {
        close(file_fd);
        free(target_name);
        summa_http_router__set_text_err(resp, 500, "500 Internal Server Error\n");
        return false;
    }

    size_t got = 0u;
    while (got < fsz) {
        ssize_t n = read(file_fd, buf + got, fsz - got);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            free(buf);
            close(file_fd);
            free(target_name);
            summa_http_router__set_text_err(resp, 500, "500 Internal Server Error\n");
            return false;
        }
        if (n == 0)
            break;
        got += (size_t)n;
    }
    buf[got] = '\0';
    close(file_fd);

    const char* mime = summa_http_router_guess_mime(target_name);
    free(target_name);

    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", mime);
    summa_http_response_set_header(resp, "X-Content-Type-Options", "nosniff");
    bool ok = summa_http_response_set_body(resp, buf, got);
    free(buf);
    return ok;
}

void summa_http_router_static_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    const SummaHttpStaticConfig* cfg = userdata;
    if (!cfg || !cfg->root_dir || !resp) {
        if (resp)
            summa_http_router__set_text_err(resp, 500, "500 Internal Server Error\n");
        return;
    }
    if (req && req->method && strcmp(req->method, "GET") != 0 && strcmp(req->method, "HEAD") != 0) {
        summa_http_response_set_header(resp, "Allow", "GET, HEAD");
        summa_http_router__set_text_err(resp, 405, "405 Method Not Allowed\n");
        return;
    }
    const char* pname    = (cfg->param_name && *cfg->param_name) ? cfg->param_name : "filepath";
    const char* rel_path = summa_http_router_param(req, pname);
    if (!rel_path)
        rel_path = "";
    const char* idx = cfg->index_file ? cfg->index_file : "index.html";
    (void)summa_http_router_serve_static_file(cfg->root_dir, rel_path, idx, cfg->max_file_bytes, resp);
}

#endif /* SUMMA_HTTP_ROUTER_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_ROUTER_IMPLEMENTATION */

/* ── Optional Scheme (summa http) Router & Middleware DSL Implementation ──── */
#ifdef SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SummaSchemeError summa_http_router_scm__native_regex_match([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  [[maybe_unused]] void* userdata,
                                                                  SummaSchemeValue*      out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-regex-match? - expects 2 string arguments (pattern text)");
    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value ||
        !args->value[0].value.string.value->value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value || !args->value[1].value.string.value->value) {
        return summa_make_error("http-regex-match? - pattern and text must be strings");
    }

    const char*     pat  = args->value[0].value.string.value->value;
    const char*     text = args->value[1].value.string.value->value;
    size_t          tlen = args->value[1].value.string.value->length;
    SummaRegexError rerr = {0};
    SummaRegex*     re   = summa_regex_compile(pat, SUMMA_REGEX_NONE, &rerr);
    if (!re) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool matched = summa_regex_full_match(re, text, tlen, nullptr, 0u, nullptr);
    summa_regex_free(re);
    *out = summa_make_scheme_boolean(matched);
    return summa_success();
}

static SummaSchemeError summa_http_router_scm__native_regex_valid([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  [[maybe_unused]] void* userdata,
                                                                  SummaSchemeValue*      out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaRegexError rerr = {0};
    SummaRegex*     re   = summa_regex_compile(args->value[0].value.string.value->value, SUMMA_REGEX_NONE, &rerr);
    if (re) {
        summa_regex_free(re);
        *out = summa_make_scheme_boolean(true);
    } else {
        *out = summa_make_scheme_boolean(false);
    }
    return summa_success();
}

static SummaSchemeError
summa_http_router_scm__native_compressible_type([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out =
        summa_make_scheme_boolean(summa_http_router__is_compressible_mime(args->value[0].value.string.value->value));
    return summa_success();
}

static SummaSchemeError
summa_http_router_scm__native_header_has_token([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value ||
        args->value[1].type != SummaSchemeStringType || !args->value[1].value.string.value ||
        !args->value[1].value.string.value->value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(summa_http_router__header_has_token_ci(args->value[0].value.string.value->value,
                                                                            args->value[1].value.string.value->value));
    return summa_success();
}

static SummaSchemeError
summa_http_router_scm__native_compress_negotiate([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 3u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool        allow_gzip    = summa_scheme_truthy(&args->value[1]);
    bool        allow_deflate = summa_scheme_truthy(&args->value[2]);
    const char* enc =
        summa_http_router__negotiate_encoding(args->value[0].value.string.value->value, allow_gzip, allow_deflate);
    *out = enc ? summa_make_scheme_string(enc) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_http_router_scm__native_compress_body([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                    const SummaList                               args,
                                                                    [[maybe_unused]] void* userdata,
                                                                    SummaSchemeValue*      out) {
    if (!args || args->length != 4u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const char*    enc  = args->value[0].value.string.value->value;
    const uint8_t* src  = nullptr;
    size_t         slen = 0u;
    if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
        src  = (const uint8_t*)args->value[1].value.string.value->value;
        slen = args->value[1].value.string.value->length;
    } else if (args->value[1].type == SummaSchemeBytevectorType && args->value[1].value.bytevector.value) {
        src  = args->value[1].value.bytevector.value->data;
        slen = args->value[1].value.bytevector.value->length;
    } else {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    int64_t lvl64 = 6;
    int64_t min64 = (int64_t)SUMMA_HTTP_COMPRESS_DEFAULT_MIN_BYTES;
    (void)summa_scheme_number_to_i64(&args->value[2], &lvl64);
    (void)summa_scheme_number_to_i64(&args->value[3], &min64);
    size_t min_bytes = (min64 > 0) ? (size_t)min64 : SUMMA_HTTP_COMPRESS_DEFAULT_MIN_BYTES;
    if (!src || slen < min_bytes) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    int                         level = (lvl64 <= 0) ? SUMMA_DEFLATE_LEVEL_BALANCED : (lvl64 > 9 ? 9 : (int)lvl64);
    SummaDeflateCompressOptions dopts = {.level = level};
    SummaDeflateResult          cres  = {0};
    if (strcmp(enc, "gzip") == 0)
        cres = summa_gzip_compress(src, slen, &dopts);
    else if (strcmp(enc, "deflate") == 0)
        cres = summa_zlib_compress(src, slen, &dopts);
    else {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    if (cres.error == SUMMA_DEFLATE_OK && cres.data && cres.len < slen) {
        *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(cres.data, cres.len));
    } else {
        *out = summa_make_scheme_boolean(false);
    }
    summa_deflate_result_free(&cres);
    return summa_success();
}

/* Split into chunks well under the ISO C 4095-byte string literal limit (-Woverlength-strings). */
static const char* const SUMMA_HTTP_ROUTER_SCHEME_PRELUDES[] = {
    /* Chunk 1: Basic alist / request / response helpers + path splitting */
    "(define (summa-http-router-assoc-ref alist key default)\n"
    "  (let ((p (and (pair? alist) (assq key alist))))\n"
    "    (if p (cdr p) default)))\n"
    "\n"
    "(define (summa-http-router-opt-ref opts key default)\n"
    "  (let loop ((cur opts))\n"
    "    (if (not (pair? cur))\n"
    "        default\n"
    "        (let ((e (car cur)))\n"
    "          (if (and (pair? e)\n"
    "                   (or (eq? (car e) key)\n"
    "                       (and (string? (car e))\n"
    "                            (string-ci=? (car e) (symbol->string key)))))\n"
    "              (if (and (pair? (cdr e)) (null? (cddr e))) (cadr e) (cdr e))\n"
    "              (loop (cdr cur)))))))\n"
    "\n"
    "(define (summa-http-router-req-method req) (summa-http-router-assoc-ref req 'method \"GET\"))\n"
    "(define (summa-http-router-req-path req) (summa-http-router-assoc-ref req 'path \"/\"))\n"
    "(define (summa-http-router-req-query req) (summa-http-router-assoc-ref req 'query \"\"))\n"
    "(define (summa-http-router-req-header req name)\n"
    "  (let loop ((hs (summa-http-router-assoc-ref req 'headers '())))\n"
    "    (if (not (pair? hs))\n"
    "        #f\n"
    "        (if (and (pair? (car hs)) (string? (caar hs)) (string-ci=? (caar hs) name))\n"
    "            (cdar hs)\n"
    "            (loop (cdr hs))))))\n"
    "\n"
    "(define (summa-http-router-upsert-hdr hdrs name val)\n"
    "  (let loop ((rest hdrs) (acc '()) (done #f))\n"
    "    (if (not (pair? rest))\n"
    "        (reverse (if done acc (cons (cons name val) acc)))\n"
    "        (let ((h (car rest)))\n"
    "          (if (and (pair? h) (string? (car h)) (string-ci=? (car h) name))\n"
    "              (loop (cdr rest) (cons (cons name val) acc) #t)\n"
    "              (loop (cdr rest) (cons h acc) done))))))\n"
    "\n"
    "(define (summa-http-router-resp-with-hdr resp name val)\n"
    "  (let ((st (summa-http-router-assoc-ref resp 'status 200))\n"
    "        (hs (summa-http-router-assoc-ref resp 'headers '()))\n"
    "        (bd (summa-http-router-assoc-ref resp 'body \"\")))\n"
    "    (list (cons 'status st)\n"
    "          (cons 'headers (summa-http-router-upsert-hdr hs name val))\n"
    "          (cons 'body bd))))\n"
    "\n"
    "(define (summa-http-router-resp-has-hdr? resp name)\n"
    "  (let loop ((hs (summa-http-router-assoc-ref resp 'headers '())))\n"
    "    (if (not (pair? hs))\n"
    "        #f\n"
    "        (if (and (pair? (car hs)) (string? (caar hs)) (string-ci=? (caar hs) name))\n"
    "            #t\n"
    "            (loop (cdr hs))))))\n"
    "\n"
    "(define (summa-http-router-resp-hdr resp name)\n"
    "  (let loop ((hs (summa-http-router-assoc-ref resp 'headers '())))\n"
    "    (if (not (pair? hs))\n"
    "        #f\n"
    "        (if (and (pair? (car hs)) (string? (caar hs)) (string-ci=? (caar hs) name))\n"
    "            (cdar hs)\n"
    "            (loop (cdr hs))))))\n"
    "\n"
    "(define (summa-http-router-resp-add-vary resp token)\n"
    "  (let ((cur (summa-http-router-resp-hdr resp \"Vary\")))\n"
    "    (cond ((or (not cur) (string=? cur \"\"))\n"
    "           (summa-http-router-resp-with-hdr resp \"Vary\" token))\n"
    "          ((or (string=? cur \"*\") (%summa-http-header-has-token? cur token))\n"
    "           resp)\n"
    "          (else\n"
    "           (summa-http-router-resp-with-hdr resp \"Vary\" (string-append cur \", \" token))))))\n"
    "\n"
    "(define (summa-http-router-req-headers-joined req name)\n"
    "  (let loop ((hs (summa-http-router-assoc-ref req 'headers '())) (acc '()))\n"
    "    (if (not (pair? hs))\n"
    "        (if (null? acc) #f (summa-http-router-join-comma (reverse acc)))\n"
    "        (let ((h (car hs)))\n"
    "          (if (and (pair? h) (string? (car h)) (string-ci=? (car h) name) (string? (cdr h)) (> (string-length "
    "(cdr h)) 0))\n"
    "              (loop (cdr hs) (cons (cdr h) acc))\n"
    "              (loop (cdr hs) acc))))))\n"
    "\n"
    "(define (summa-http-router-join-comma items)\n"
    "  (let loop ((rest items) (acc \"\"))\n"
    "    (if (not (pair? rest))\n"
    "        acc\n"
    "        (loop (cdr rest)\n"
    "              (if (string=? acc \"\") (car rest) (string-append acc \", \" (car rest)))))))\n"
    "\n"
    "(define (summa-http-router-ensure-proc fn)\n"
    "  (if (procedure? fn) fn (eval fn (interaction-environment))))\n",

    /* Chunk 2: Request param accessors + path & pattern parser */
    "(define (http-request-params req)\n"
    "  (summa-http-router-assoc-ref req 'params '()))\n"
    "\n"
    "(define (http-request-param req name . rest)\n"
    "  (let* ((default (if (pair? rest) (car rest) #f))\n"
    "         (key (if (symbol? name) (symbol->string name) name))\n"
    "         (ps (http-request-params req))\n"
    "         (found (assoc key ps)))\n"
    "    (if found (cdr found) default)))\n"
    "\n"
    "(define (summa-http-router-with-params req params)\n"
    "  (let loop ((cur req) (acc '()))\n"
    "    (if (not (pair? cur))\n"
    "        (cons (cons 'params params) (reverse acc))\n"
    "        (if (and (pair? (car cur)) (eq? (caar cur) 'params))\n"
    "            (loop (cdr cur) acc)\n"
    "            (loop (cdr cur) (cons (car cur) acc))))))\n"
    "\n"
    "(define (summa-http-router-str-index s ch start)\n"
    "  (let ((n (string-length s)))\n"
    "    (let loop ((i start))\n"
    "      (cond ((>= i n) #f)\n"
    "            ((char=? (string-ref s i) ch) i)\n"
    "            (else (loop (+ i 1)))))))\n"
    "\n"
    "(define (summa-http-router-split-path path)\n"
    "  (let ((len (string-length path)))\n"
    "    (cond\n"
    "      ((or (= len 0) (not (char=? (string-ref path 0) #\\/))) #f)\n"
    "      ((= len 1) (list '() #f))\n"
    "      (else\n"
    "       (let* ((ts (char=? (string-ref path (- len 1)) #\\/))\n"
    "              (end (if ts (- len 1) len)))\n"
    "         (let loop ((pos 1) (acc '()))\n"
    "           (if (> pos end)\n"
    "               (list (reverse acc) ts)\n"
    "               (let ((sl (summa-http-router-str-index path #\\/ pos)))\n"
    "                 (if (or (not sl) (>= sl end))\n"
    "                     (list (reverse (cons (substring path pos end) acc)) ts)\n"
    "                     (loop (+ sl 1) (cons (substring path pos sl) acc)))))))))))\n"
    "\n"
    "(define (summa-http-router-parse-seg s is-last ts)\n"
    "  (let ((n (string-length s)))\n"
    "    (cond\n"
    "      ((= n 0) (error \"http-router - empty path segment in pattern\"))\n"
    "      ((char=? (string-ref s 0) #\\*)\n"
    "       (when (or (not is-last) ts)\n"
    "         (error \"http-router - splat segment must be last without trailing slash\"))\n"
    "       (list 'splat (if (> n 1) (substring s 1 n) \"*\")))\n"
    "      ((char=? (string-ref s 0) #\\:)\n"
    "       (when (< n 2) (error \"http-router - empty parameter name\"))\n"
    "       (let ((lt (summa-http-router-str-index s #\\< 1)))\n"
    "         (if (not lt)\n"
    "             (list 'param (substring s 1 n))\n"
    "             (let* ((nm (substring s 1 lt))\n"
    "                    (ok-close (char=? (string-ref s (- n 1)) #\\>))\n"
    "                    (rx (if (and ok-close (> (- n 1) (+ lt 1))) (substring s (+ lt 1) (- n 1)) \"\")))\n"
    "               (when (or (= (string-length nm) 0) (not ok-close) (= (string-length rx) 0)\n"
    "                         (not (%summa-http-regex-valid? rx)))\n"
    "                 (error \"http-router - invalid regex parameter segment\"))\n"
    "               (list 'regex nm rx)))))\n"
    "      (else (list 'static s)))))\n"
    "\n"
    "(define (summa-http-router-parse-pattern pat)\n"
    "  (let ((sp (summa-http-router-split-path pat)))\n"
    "    (unless sp (error \"http-router - pattern must start with '/'\"))\n"
    "    (let ((raw-segs (car sp)) (ts (cadr sp)))\n"
    "      (let loop ((rem raw-segs) (acc '()))\n"
    "        (if (null? rem)\n"
    "            (let* ((segs (reverse acc))\n"
    "                   (has-splat (and (pair? segs) (eq? (car (car (reverse segs))) 'splat))))\n"
    "              (list segs has-splat ts))\n"
    "            (loop (cdr rem)\n"
    "                  (cons (summa-http-router-parse-seg (car rem) (null? (cdr rem)) ts) acc)))))))\n",

    /* Chunk 3: Matching, specificity ranking, and Allow / Accept-Query computation */
    "(define (summa-http-router-seg-rank seg)\n"
    "  (let ((k (car seg)))\n"
    "    (cond ((eq? k 'static) 4)\n"
    "          ((eq? k 'regex) 3)\n"
    "          ((eq? k 'param) 2)\n"
    "          (else 1))))\n"
    "\n"
    "(define (summa-http-router-join-segs segs ts)\n"
    "  (let loop ((rem segs) (acc \"\"))\n"
    "    (if (null? rem)\n"
    "        (if ts (string-append acc \"/\") acc)\n"
    "        (loop (cdr rem)\n"
    "              (if (string=? acc \"\") (car rem) (string-append acc \"/\" (car rem)))))))\n"
    "\n"
    "(define (summa-http-router-match-route rt raw-path req-segs req-ts ignore-ts)\n"
    "  (let* ((psegs (list-ref rt 2))\n"
    "         (has-splat (list-ref rt 3))\n"
    "         (pat-ts (list-ref rt 4)))\n"
    "    (if has-splat\n"
    "        (let loop ((ps psegs) (rs req-segs) (params '()))\n"
    "          (cond\n"
    "            ((eq? (caar ps) 'splat)\n"
    "             (cond\n"
    "               ((and (null? (cdr ps)) (= (length psegs) 1))\n"
    "                (reverse (cons (cons (cadar ps) (substring raw-path 1 (string-length raw-path))) params)))\n"
    "               ((and (null? rs) (not req-ts)) #f)\n"
    "               (else\n"
    "                (reverse (cons (cons (cadar ps) (summa-http-router-join-segs rs req-ts)) params)))))\n"
    "            ((null? rs) #f)\n"
    "            (else\n"
    "             (let ((seg (car ps)) (val (car rs)))\n"
    "               (cond\n"
    "                 ((eq? (car seg) 'static)\n"
    "                  (if (string=? (cadr seg) val) (loop (cdr ps) (cdr rs) params) #f))\n"
    "                 ((eq? (car seg) 'regex)\n"
    "                  (if (and (> (string-length val) 0) (http-regex-match? (caddr seg) val))\n"
    "                      (loop (cdr ps) (cdr rs) (cons (cons (cadr seg) val) params))\n"
    "                      #f))\n"
    "                 (else\n"
    "                  (if (> (string-length val) 0)\n"
    "                      (loop (cdr ps) (cdr rs) (cons (cons (cadr seg) val) params))\n"
    "                      #f)))))))\n"
    "        (if (or (not (= (length psegs) (length req-segs)))\n"
    "                (and (not ignore-ts) (not (eq? pat-ts req-ts))))\n"
    "            #f\n"
    "            (let loop ((ps psegs) (rs req-segs) (params '()))\n"
    "              (if (null? ps)\n"
    "                  (reverse params)\n"
    "                  (let ((seg (car ps)) (val (car rs)))\n"
    "                    (cond\n"
    "                      ((eq? (car seg) 'static)\n"
    "                       (if (string=? (cadr seg) val) (loop (cdr ps) (cdr rs) params) #f))\n"
    "                      ((eq? (car seg) 'regex)\n"
    "                       (if (and (> (string-length val) 0) (http-regex-match? (caddr seg) val))\n"
    "                           (loop (cdr ps) (cdr rs) (cons (cons (cadr seg) val) params))\n"
    "                           #f))\n"
    "                      (else\n"
    "                       (if (> (string-length val) 0)\n"
    "                           (loop (cdr ps) (cdr rs) (cons (cons (cadr seg) val) params))\n"
    "                           #f))))))))))\n"
    "\n"
    "(define (summa-http-router-better? a b)\n"
    "  (let loop ((sa (list-ref a 2)) (sb (list-ref b 2)))\n"
    "    (cond\n"
    "      ((and (pair? sa) (pair? sb))\n"
    "       (let ((ra (summa-http-router-seg-rank (car sa)))\n"
    "             (rb (summa-http-router-seg-rank (car sb))))\n"
    "         (if (not (= ra rb)) (> ra rb) (loop (cdr sa) (cdr sb)))))\n"
    "      ((not (eq? (list-ref a 3) (list-ref b 3))) (not (list-ref a 3)))\n"
    "      ((not (= (length (list-ref a 2)) (length (list-ref b 2))))\n"
    "       (> (length (list-ref a 2)) (length (list-ref b 2))))\n"
    "      ((not (eq? (not (list-ref a 0)) (not (list-ref b 0))))\n"
    "       (and (list-ref a 0) #t))\n"
    "      (else #f))))\n",

    /* Chunk 4: Router construction, registration, mounting, and dispatch */
    "(define (make-http-router . rest)\n"
    "  (let* ((opts (if (pair? rest) (car rest) '()))\n"
    "         (sp (summa-http-router-opt-ref opts 'slash-policy 'exact)))\n"
    "    (vector '%summa-http-router '() #f #f sp)))\n"
    "\n"
    "(define (summa-http-router-norm-aq aq)\n"
    "  (cond ((not aq) #f)\n"
    "        ((string? aq) (if (string=? aq \"\") #f aq))\n"
    "        ((pair? aq) (let ((j (summa-http-router-join-comma aq))) (if (string=? j \"\") #f j)))\n"
    "        (else #f)))\n"
    "\n"
    "(define (router-route! r method pattern handler . rest)\n"
    "  (let* ((m (cond ((or (not method) (and (string? method) (or (string=? method \"\") (string=? method \"*\")))) "
    "#f)\n"
    "                  ((symbol? method) (string-upcase (symbol->string method)))\n"
    "                  (else method)))\n"
    "         (parsed (summa-http-router-parse-pattern pattern))\n"
    "         (aq (if (pair? rest) (summa-http-router-norm-aq (car rest)) #f))\n"
    "         (entry (list m pattern (car parsed) (cadr parsed) (caddr parsed) handler aq)))\n"
    "    (vector-set! r 1 (append (vector-ref r 1) (list entry)))\n"
    "    r))\n"
    "\n"
    "(define (router-get! r pattern handler) (router-route! r \"GET\" pattern handler))\n"
    "(define (router-head! r pattern handler) (router-route! r \"HEAD\" pattern handler))\n"
    "(define (router-post! r pattern handler) (router-route! r \"POST\" pattern handler))\n"
    "(define (router-put! r pattern handler) (router-route! r \"PUT\" pattern handler))\n"
    "(define (router-delete! r pattern handler) (router-route! r \"DELETE\" pattern handler))\n"
    "(define (router-patch! r pattern handler) (router-route! r \"PATCH\" pattern handler))\n"
    "(define (router-options! r pattern handler) (router-route! r \"OPTIONS\" pattern handler))\n"
    "(define (router-query! r pattern handler . rest)\n"
    "  (if (pair? rest)\n"
    "      (router-route! r \"QUERY\" pattern handler (car rest))\n"
    "      (router-route! r \"QUERY\" pattern handler)))\n"
    "\n"
    "(define (router-not-found! r handler) (vector-set! r 2 handler) r)\n"
    "(define (router-method-not-allowed! r handler) (vector-set! r 3 handler) r)\n"
    "\n"
    "(define (summa-http-router-join-prefix prefix pat)\n"
    "  (let* ((p0 (if (or (= (string-length prefix) 0) (string=? prefix \"/\")) \"\" prefix))\n"
    "         (p1 (if (and (> (string-length p0) 0) (not (char=? (string-ref p0 0) #\\/)))\n"
    "                 (string-append \"/\" p0)\n"
    "                 p0))\n"
    "         (p2 (let loop ((n (string-length p1)))\n"
    "               (if (and (> n 0) (char=? (string-ref p1 (- n 1)) #\\/))\n"
    "                   (loop (- n 1))\n"
    "                   (substring p1 0 n)))))\n"
    "    (cond ((= (string-length p2) 0) pat)\n"
    "          ((string=? pat \"/\") p2)\n"
    "          (else (string-append p2 pat)))))\n"
    "\n"
    "(define (router-mount! r prefix subrouter)\n"
    "  (let loop ((rem (vector-ref subrouter 1)))\n"
    "    (if (null? rem)\n"
    "        r\n"
    "        (let* ((rt (car rem))\n"
    "               (joined (summa-http-router-join-prefix prefix (list-ref rt 1))))\n"
    "          (router-route! r (list-ref rt 0) joined (list-ref rt 5) (list-ref rt 6))\n"
    "          (loop (cdr rem))))))\n",

    /* Chunk 5: Allow/Accept-Query + Dispatcher + router->handler */
    "(define (summa-http-router-collect-allow routes raw-path req-segs req-ts ignore-ts)\n"
    "  (let ((canon '(\"GET\" \"HEAD\" \"POST\" \"PUT\" \"DELETE\" \"PATCH\" \"OPTIONS\" \"QUERY\"))\n"
    "        (found '())\n"
    "        (aqs '()))\n"
    "    (let loop ((rem routes))\n"
    "      (when (pair? rem)\n"
    "        (let ((rt (car rem)))\n"
    "          (when (summa-http-router-match-route rt raw-path req-segs req-ts ignore-ts)\n"
    "            (let ((m (list-ref rt 0))\n"
    "                  (aq (list-ref rt 6)))\n"
    "              (if (not m)\n"
    "                  (set! found (append canon found))\n"
    "                  (unless (member m found) (set! found (cons m found))))\n"
    "              (when (and aq (not (member aq aqs))) (set! aqs (cons aq aqs))))))\n"
    "        (loop (cdr rem))))\n"
    "    (when (and (member \"GET\" found) (not (member \"HEAD\" found)))\n"
    "      (set! found (cons \"HEAD\" found)))\n"
    "    (unless (member \"OPTIONS\" found) (set! found (cons \"OPTIONS\" found)))\n"
    "    (let* ((ordered (let loop ((c canon) (acc '()))\n"
    "                      (if (null? c)\n"
    "                          (reverse acc)\n"
    "                          (loop (cdr c) (if (member (car c) found) (cons (car c) acc) acc)))))\n"
    "           (extras (let loop ((f (reverse found)) (acc '()))\n"
    "                     (if (null? f)\n"
    "                         (reverse acc)\n"
    "                         (loop (cdr f) (if (member (car f) canon) acc (cons (car f) acc)))))))\n"
    "      (list (summa-http-router-join-comma (append ordered extras))\n"
    "            (if (null? aqs) #f (summa-http-router-join-comma (reverse aqs)))))))\n",

    /* Chunk 5b: Dispatcher helpers */
    "(define (summa-http-router-default-404)\n"
    "  (list (cons 'status 404)\n"
    "        (cons 'headers '((\"Content-Type\" . \"text/plain; charset=utf-8\")))\n"
    "        (cons 'body \"404 Not Found\\n\")))\n"
    "\n"
    "(define (summa-http-router-call-404 nf req)\n"
    "  (if nf ((summa-http-router-ensure-proc nf) req) (summa-http-router-default-404)))\n"
    "\n"
    "(define (summa-http-router-handle-redirect routes raw-path req-ts method req nf)\n"
    "  (let* ((alt (if req-ts\n"
    "                  (substring raw-path 0 (- (string-length raw-path) 1))\n"
    "                  (string-append raw-path \"/\")))\n"
    "         (asp (summa-http-router-split-path alt))\n"
    "         (hit (and asp\n"
    "                   (let loop ((rem routes))\n"
    "                     (and (pair? rem)\n"
    "                          (or (and (summa-http-router-match-route (car rem) alt (car asp) (cadr asp) #f) #t)\n"
    "                              (loop (cdr rem))))))))\n"
    "    (if hit\n"
    "        (let* ((q (summa-http-router-req-query req))\n"
    "               (loc (if (> (string-length q) 0) (string-append alt \"?\" q) alt))\n"
    "               (code (if (or (string=? method \"GET\") (string=? method \"HEAD\")) 301 308)))\n"
    "          (list (cons 'status code) (cons 'headers (list (cons \"Location\" loc))) (cons 'body \"\")))\n"
    "        (summa-http-router-call-404 nf req))))\n",

    /* Chunk 5c: Main dispatcher + router->handler */
    "(define (summa-http-router-dispatch r req)\n"
    "  (let* ((routes (vector-ref r 1))\n"
    "         (nf (vector-ref r 2))\n"
    "         (mna (vector-ref r 3))\n"
    "         (policy (vector-ref r 4))\n"
    "         (ignore-ts (eq? policy 'trim))\n"
    "         (method (summa-http-router-req-method req))\n"
    "         (raw-path (summa-http-router-req-path req))\n"
    "         (sp (summa-http-router-split-path raw-path)))\n"
    "    (if (not sp)\n"
    "        (summa-http-router-call-404 nf req)\n"
    "        (let ((req-segs (car sp))\n"
    "              (req-ts (cadr sp))\n"
    "              (best-direct #f) (best-direct-params #f)\n"
    "              (best-head #f) (best-head-params #f)\n"
    "              (any-hit #f))\n"
    "          (let loop ((rem routes))\n"
    "            (when (pair? rem)\n"
    "              (let* ((rt (car rem))\n"
    "                     (ps (summa-http-router-match-route rt raw-path req-segs req-ts ignore-ts)))\n"
    "                (when ps\n"
    "                  (set! any-hit #t)\n"
    "                  (let ((rm (list-ref rt 0)))\n"
    "                    (cond\n"
    "                      ((or (not rm) (string=? rm method))\n"
    "                       (when (or (not best-direct) (summa-http-router-better? rt best-direct))\n"
    "                         (set! best-direct rt) (set! best-direct-params ps)))\n"
    "                      ((and (string=? method \"HEAD\") (string=? rm \"GET\"))\n"
    "                       (when (or (not best-head) (summa-http-router-better? rt best-head))\n"
    "                         (set! best-head rt) (set! best-head-params ps)))))))\n"
    "              (loop (cdr rem))))\n"
    "          (cond\n"
    "            ((or best-direct best-head)\n"
    "             (let* ((rt (if best-direct best-direct best-head))\n"
    "                    (ps (if best-direct best-direct-params best-head-params))\n"
    "                    (aq (list-ref rt 6))\n"
    "                    (fn (summa-http-router-ensure-proc (list-ref rt 5)))\n"
    "                    (resp (fn (summa-http-router-with-params req ps))))\n"
    "               (if (and aq (not (summa-http-router-resp-has-hdr? resp \"Accept-Query\")))\n"
    "                   (summa-http-router-resp-with-hdr resp \"Accept-Query\" aq)\n"
    "                   resp)))\n"
    "            (any-hit\n"
    "             (let* ((info (summa-http-router-collect-allow routes raw-path req-segs req-ts ignore-ts))\n"
    "                    (allow (car info))\n"
    "                    (aq (cadr info)))\n"
    "               (if (string=? method \"OPTIONS\")\n"
    "                   (let ((r0 (list (cons 'status 204) (cons 'headers (list (cons \"Allow\" allow))) (cons 'body "
    "\"\"))))\n"
    "                     (if aq (summa-http-router-resp-with-hdr r0 \"Accept-Query\" aq) r0))\n"
    "                   (let* ((base (if mna ((summa-http-router-ensure-proc mna) req)\n"
    "                                    (list (cons 'status 405)\n"
    "                                          (cons 'headers '((\"Content-Type\" . \"text/plain; charset=utf-8\")))\n"
    "                                          (cons 'body \"405 Method Not Allowed\\n\"))))\n"
    "                          (r1 (if (summa-http-router-resp-has-hdr? base \"Allow\")\n"
    "                                  base\n"
    "                                  (summa-http-router-resp-with-hdr base \"Allow\" allow))))\n"
    "                     (if (and aq (not (summa-http-router-resp-has-hdr? r1 \"Accept-Query\")))\n"
    "                         (summa-http-router-resp-with-hdr r1 \"Accept-Query\" aq)\n"
    "                         r1)))))\n"
    "            ((and (eq? policy 'redirect) (not (string=? raw-path \"/\")))\n"
    "             (summa-http-router-handle-redirect routes raw-path req-ts method req nf))\n"
    "            (else (summa-http-router-call-404 nf req)))))))\n"
    "\n"
    "(define (router->handler r)\n"
    "  (eval (list 'lambda '(req) (list 'summa-http-router-dispatch (list 'quote r) 'req))\n"
    "        (interaction-environment)))\n",

    /* Chunk 6: Middleware wrappers (wrap-cors, wrap-logger, wrap-recover) */
    "(define (summa-http-router-opt-list-str opts key default)\n"
    "  (let ((v (summa-http-router-opt-ref opts key default)))\n"
    "    (cond ((not v) #f)\n"
    "          ((string? v) v)\n"
    "          ((pair? v) (summa-http-router-join-comma v))\n"
    "          (else default))))\n"
    "\n"
    "(define (summa-http-router-mw-cors handler opts req)\n"
    "  (let* ((origin-cfg (or (summa-http-router-opt-ref opts 'origin #f)\n"
    "                         (summa-http-router-opt-ref opts 'allow-origin \"*\")))\n"
    "         (methods-cfg (or (summa-http-router-opt-list-str opts 'methods #f)\n"
    "                          (summa-http-router-opt-list-str opts 'allow-methods #f)\n"
    "                          \"GET, HEAD, POST, PUT, DELETE, PATCH, OPTIONS, QUERY\"))\n"
    "         (headers-cfg (or (summa-http-router-opt-list-str opts 'headers #f)\n"
    "                          (summa-http-router-opt-list-str opts 'allow-headers #f)))\n"
    "         (expose-cfg (summa-http-router-opt-list-str opts 'expose-headers #f))\n"
    "         (creds (or (summa-http-router-opt-ref opts 'credentials #f)\n"
    "                    (summa-http-router-opt-ref opts 'allow-credentials #f)))\n"
    "         (max-age (summa-http-router-opt-ref opts 'max-age #f))\n"
    "         (req-origin (summa-http-router-req-header req \"origin\"))\n"
    "         (req-acrm (summa-http-router-req-header req \"access-control-request-method\"))\n"
    "         (req-acrh (summa-http-router-req-header req \"access-control-request-headers\"))\n"
    "         (origin-out (if (and creds (string=? origin-cfg \"*\") req-origin) req-origin origin-cfg))\n"
    "         (vary? (not (string=? origin-out \"*\"))))\n"
    "    (if (and (string=? (summa-http-router-req-method req) \"OPTIONS\") req-acrm)\n"
    "        (let* ((r0 (list (cons 'status 204) (cons 'headers '()) (cons 'body \"\")))\n"
    "               (r1 (summa-http-router-resp-with-hdr r0 \"Access-Control-Allow-Origin\" origin-out))\n"
    "               (r2 (if vary? (summa-http-router-resp-add-vary r1 \"Origin\") r1))\n"
    "               (r3 (summa-http-router-resp-with-hdr r2 \"Access-Control-Allow-Methods\" methods-cfg))\n"
    "               (ah (or headers-cfg req-acrh \"Content-Type, Authorization\"))\n"
    "               (r4 (summa-http-router-resp-with-hdr r3 \"Access-Control-Allow-Headers\" ah))\n"
    "               (r5 (if creds (summa-http-router-resp-with-hdr r4 \"Access-Control-Allow-Credentials\" \"true\") "
    "r4)))\n"
    "          (if (and (integer? max-age) (> max-age 0))\n"
    "              (summa-http-router-resp-with-hdr r5 \"Access-Control-Max-Age\" (number->string max-age))\n"
    "              r5))\n"
    "        (let* ((resp ((summa-http-router-ensure-proc handler) req))\n"
    "               (r1 (summa-http-router-resp-with-hdr resp \"Access-Control-Allow-Origin\" origin-out))\n"
    "               (r2 (if vary? (summa-http-router-resp-add-vary r1 \"Origin\") r1))\n"
    "               (r3 (if expose-cfg (summa-http-router-resp-with-hdr r2 \"Access-Control-Expose-Headers\" "
    "expose-cfg) r2)))\n"
    "          (if creds (summa-http-router-resp-with-hdr r3 \"Access-Control-Allow-Credentials\" \"true\") r3)))))\n"
    "\n"
    "(define (wrap-cors handler . rest)\n"
    "  (let ((opts (if (pair? rest) (car rest) '())))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-router-mw-cors (list 'quote handler) (list 'quote opts) 'req))\n"
    "          (interaction-environment))))\n",

    /* Chunk 7: Logger & Recover middleware wrappers */
    "(define (summa-http-router-mw-logger handler log-fn req)\n"
    "  (let ((resp ((summa-http-router-ensure-proc handler) req)))\n"
    "    (when log-fn ((summa-http-router-ensure-proc log-fn) req resp))\n"
    "    resp))\n"
    "\n"
    "(define (wrap-logger handler . rest)\n"
    "  (let ((log-fn (if (pair? rest) (car rest) #f)))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-router-mw-logger (list 'quote handler) (list 'quote log-fn) 'req))\n"
    "          (interaction-environment))))\n"
    "\n"
    "(define (summa-http-router-mw-recover handler on-err req)\n"
    "  (guard (exn\n"
    "          (else\n"
    "           (if on-err\n"
    "               ((summa-http-router-ensure-proc on-err) req exn)\n"
    "               (let ((msg (if (error-object? exn) (error-object-message exn) \"error\")))\n"
    "                 (list (cons 'status 500)\n"
    "                       (cons 'headers '((\"Content-Type\" . \"text/plain; charset=utf-8\")))\n"
    "                       (cons 'body (string-append \"500 Internal Server Error: \" msg \"\\n\")))))))\n"
    "    ((summa-http-router-ensure-proc handler) req)))\n"
    "\n"
    "(define (wrap-recover handler . rest)\n"
    "  (let ((on-err (if (pair? rest) (car rest) #f)))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-router-mw-recover (list 'quote handler) (list 'quote on-err) 'req))\n"
    "          (interaction-environment))))\n",

    /* Chunk 8a: Compression response helpers */
    "(define (summa-http-router-resp-set-body resp new-body)\n"
    "  (list (cons 'status (summa-http-router-assoc-ref resp 'status 200))\n"
    "        (cons 'headers (summa-http-router-assoc-ref resp 'headers '()))\n"
    "        (cons 'body new-body)))\n"
    "\n"
    "(define (summa-http-router-weaken-etag resp)\n"
    "  (let ((etag (summa-http-router-resp-hdr resp \"ETag\")))\n"
    "    (if (and etag (> (string-length etag) 0))\n"
    "        (let ((trimmed (let loop ((i 0))\n"
    "                         (if (and (< i (string-length etag))\n"
    "                                  (or (char=? (string-ref etag i) #\\space)\n"
    "                                      (char=? (string-ref etag i) #\\tab)))\n"
    "                             (loop (+ i 1))\n"
    "                             (substring etag i (string-length etag))))))\n"
    "          (if (and (> (string-length trimmed) 0) (char=? (string-ref trimmed 0) #\\\"))\n"
    "              (summa-http-router-resp-with-hdr resp \"ETag\" (string-append \"W/\" trimmed))\n"
    "              resp))\n"
    "        resp)))\n",

    /* Chunk 8b: Compression middleware wrapper (wrap-compress) */
    "(define (summa-http-router-mw-compress handler opts req)\n"
    "  (let* ((raw-resp ((summa-http-router-ensure-proc handler) req))\n"
    "         (resp (if (string? raw-resp)\n"
    "                   (list (cons 'status 200) (cons 'headers '()) (cons 'body raw-resp))\n"
    "                   raw-resp))\n"
    "         (min-bytes (let ((m (summa-http-router-opt-ref opts 'min-bytes 256)))\n"
    "                      (if (and (integer? m) (> m 0)) m 256)))\n"
    "         (level (let ((l (summa-http-router-opt-ref opts 'level 6)))\n"
    "                  (if (integer? l) l 6)))\n"
    "         (allow-gzip (summa-http-router-opt-ref opts 'gzip? #t))\n"
    "         (allow-deflate (summa-http-router-opt-ref opts 'deflate? #t))\n"
    "         (all-types (summa-http-router-opt-ref opts 'compress-all? #f))\n"
    "         (method (summa-http-router-req-method req))\n"
    "         (st (summa-http-router-assoc-ref resp 'status 200))\n"
    "         (ce (summa-http-router-resp-hdr resp \"Content-Encoding\"))\n"
    "         (cr (summa-http-router-resp-hdr resp \"Content-Range\"))\n"
    "         (cc (summa-http-router-resp-hdr resp \"Cache-Control\"))\n"
    "         (ct (summa-http-router-resp-hdr resp \"Content-Type\"))\n"
    "         (bd (summa-http-router-assoc-ref resp 'body \"\"))\n"
    "         (blen (cond ((bytevector? bd) (bytevector-length bd))\n"
    "                     ((string? bd) (bytevector-length (string->utf8 bd)))\n"
    "                     (else 0))))\n"
    "    (if (or (string=? method \"HEAD\")\n"
    "            (< st 200) (= st 204) (= st 205) (= st 304)\n"
    "            (and (not allow-gzip) (not allow-deflate))\n"
    "            (and ce (> (string-length ce) 0))\n"
    "            (and cr (> (string-length cr) 0))\n"
    "            (and cc (%summa-http-header-has-token? cc \"no-transform\"))\n"
    "            (< blen min-bytes)\n"
    "            (and (not all-types) (or (not ct) (not (%summa-http-compressible-type? ct)))))\n"
    "        resp\n"
    "        (let* ((resp-v (summa-http-router-resp-add-vary resp \"Accept-Encoding\"))\n"
    "               (ae (summa-http-router-req-headers-joined req \"Accept-Encoding\"))\n"
    "               (enc (and ae (%summa-http-compress-negotiate ae allow-gzip allow-deflate)))\n"
    "               (compressed (and enc (%summa-http-compress-body enc bd level min-bytes))))\n"
    "          (if compressed\n"
    "              (summa-http-router-weaken-etag\n"
    "                (summa-http-router-resp-with-hdr\n"
    "                  (summa-http-router-resp-set-body resp-v compressed)\n"
    "                  \"Content-Encoding\" enc))\n"
    "              resp-v)))))\n"
    "\n"
    "(define (wrap-compress handler . rest)\n"
    "  (let ((opts (if (pair? rest) (car rest) '())))\n"
    "    (eval (list 'lambda '(req)\n"
    "                (list 'summa-http-router-mw-compress (list 'quote handler) (list 'quote opts) 'req))\n"
    "          (interaction-environment))))\n",
};

bool summa_http_router_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-regex-match?", summa_http_router_scm__native_regex_match},
        {"%summa-http-regex-valid?", summa_http_router_scm__native_regex_valid},
        {"%summa-http-compressible-type?", summa_http_router_scm__native_compressible_type},
        {"%summa-http-header-has-token?", summa_http_router_scm__native_header_has_token},
        {"%summa-http-compress-negotiate", summa_http_router_scm__native_compress_negotiate},
        {"%summa-http-compress-body", summa_http_router_scm__native_compress_body},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_ROUTER_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_ROUTER_SCHEME_PRELUDES[0]);
         ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_ROUTER_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_ROUTER_SCHEME_IMPLEMENTATION */
