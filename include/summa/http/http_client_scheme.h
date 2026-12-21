#ifndef SUMMA_HTTP_CLIENT_SCHEME_H
#define SUMMA_HTTP_CLIENT_SCHEME_H

/*
 * summa/http/http_client_scheme.h — (summa http client) R7RS Scheme API for
 *                                   one-shot HTTP/1.1 requests, RFC 10008 QUERY,
 *                                   JSON/form/download helpers, worker-pool
 *                                   threaded clients, SSE subscriptions, and
 *                                   RFC 6455 WebSocket clients.
 * Single-file STB-style C23 library. Zero external dependencies (C23 + POSIX).
 *
 * Define SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION in exactly one translation unit
 * before including this header.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/http/http_client.h>

/* ── API ──────────────────────────────────────────────────────────────────── */

typedef bool (*SummaHttpClientSchemeTlsHookFn)(const SummaSchemeValue* tls_opt,
                                               SummaHttpDialFn*        out_dial_fn,
                                               void**                  out_dial_ctx,
                                               void (**out_free_ctx)(void*),
                                               char*  err_buf,
                                               size_t err_cap);

/* Registers an optional TLS dialer hook (e.g. from summa/http/http_tls_scheme.h)
 * enabling 'tls options and https:// / wss:// URLs across all client primitives. */
bool summa_http_client_scheme_set_tls_hook(SummaHttpClientSchemeTlsHookFn fn);

/* Registers (summa http client) procedures into `env` (matches SummaHttpSchemeExtFn). */
bool summa_http_client_scheme_register(SummaSchemeEnvironment env);

/* Closes and frees any Scheme-managed HTTP clients, in-flight request handles,
 * and WebSocket client sessions still active at shutdown. */
void summa_http_client_scheme_shutdown_all(void);

#endif /* SUMMA_HTTP_CLIENT_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE before including scheme.h"
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Registry Synchronization & Thread-Local Error Buffer ─────────────────── */

#define SUMMA_HTTP_CLI_SCM_MAX_CLIENTS 64u
#define SUMMA_HTTP_CLI_SCM_MAX_REQS 256u
#define SUMMA_HTTP_CLI_SCM_MAX_WS 64u
#define SUMMA_HTTP_CLI_SCM_JSON_MAX_DEPTH 512u

static _Thread_local char SUMMA_HTTP_CLI_SCM__ERR[512];

#if SUMMA_WP_C11_THREADS
static mtx_t     SUMMA_HTTP_CLI_SCM__MU;
static once_flag SUMMA_HTTP_CLI_SCM__ONCE = ONCE_FLAG_INIT;
static void      summa_http_cli_scm__mu_init(void) {
    mtx_init(&SUMMA_HTTP_CLI_SCM__MU, mtx_plain);
}
static void summa_http_cli_scm__lock(void) {
    call_once(&SUMMA_HTTP_CLI_SCM__ONCE, summa_http_cli_scm__mu_init);
    mtx_lock(&SUMMA_HTTP_CLI_SCM__MU);
}
static void summa_http_cli_scm__unlock(void) {
    mtx_unlock(&SUMMA_HTTP_CLI_SCM__MU);
}
#else
static pthread_mutex_t SUMMA_HTTP_CLI_SCM__MU = PTHREAD_MUTEX_INITIALIZER;
static void            summa_http_cli_scm__lock(void) {
    pthread_mutex_lock(&SUMMA_HTTP_CLI_SCM__MU);
}
static void summa_http_cli_scm__unlock(void) {
    pthread_mutex_unlock(&SUMMA_HTTP_CLI_SCM__MU);
}
#endif

typedef struct SummaHttpCliScmClient {
    uint64_t         id;
    SummaHttpClient* c_client;
    void*            dial_ctx;
    void (*dial_ctx_free)(void*);
} SummaHttpCliScmClient;

typedef struct SummaHttpCliScmReq {
    uint64_t                      id;
    uint64_t                      client_id;
    SummaHttpClientRequestHandle* c_handle;
    void*                         dial_ctx;
    void (*dial_ctx_free)(void*);
    SummaSchemeValue on_complete; /* owned strictly on calling Scheme thread */
    SummaSchemeValue on_error;    /* owned strictly on calling Scheme thread */
    bool             has_on_complete;
    bool             has_on_error;
} SummaHttpCliScmReq;

typedef struct SummaHttpCliScmWs {
    uint64_t           id;
    SummaHttpClientWs* c_ws;
} SummaHttpCliScmWs;

static SummaHttpCliScmClient*         SUMMA_HTTP_CLI_SCM__CLIENTS[SUMMA_HTTP_CLI_SCM_MAX_CLIENTS] = {nullptr};
static SummaHttpCliScmReq*            SUMMA_HTTP_CLI_SCM__REQS[SUMMA_HTTP_CLI_SCM_MAX_REQS]       = {nullptr};
static SummaHttpCliScmWs*             SUMMA_HTTP_CLI_SCM__WS[SUMMA_HTTP_CLI_SCM_MAX_WS]           = {nullptr};
static uint64_t                       SUMMA_HTTP_CLI_SCM__NEXT_CLIENT_ID                          = 1u;
static uint64_t                       SUMMA_HTTP_CLI_SCM__NEXT_REQ_ID                             = 1u;
static uint64_t                       SUMMA_HTTP_CLI_SCM__NEXT_WS_ID                              = 1u;
static SummaHttpClientSchemeTlsHookFn SUMMA_HTTP_CLI_SCM__TLS_HOOK                                = nullptr;

static SummaHttpClientSchemeTlsHookFn summa_http_cli_scm__get_tls_hook(void) {
    summa_http_cli_scm__lock();
    SummaHttpClientSchemeTlsHookFn fn = SUMMA_HTTP_CLI_SCM__TLS_HOOK;
    summa_http_cli_scm__unlock();
    return fn;
}

bool summa_http_client_scheme_set_tls_hook(SummaHttpClientSchemeTlsHookFn fn) {
    summa_http_cli_scm__lock();
    SUMMA_HTTP_CLI_SCM__TLS_HOOK = fn;
    summa_http_cli_scm__unlock();
    return true;
}

/* ── String, Header, & Alist Helpers ──────────────────────────────────────── */

static bool summa_http_cli_scm__eq_ci(const char* a, const char* b) {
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

static bool summa_http_cli_scm__is_blank(const char* s) {
    if (!s)
        return true;
    while (*s == ' ' || *s == '\t')
        ++s;
    return *s == '\0';
}

static char* summa_http_cli_scm__strdup_n(const char* s, size_t n) {
    if (n == SIZE_MAX)
        return nullptr;
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_http_cli_scm__strdup(const char* s) {
    return s ? summa_http_cli_scm__strdup_n(s, strlen(s)) : nullptr;
}

static char* summa_http_cli_scm__strdup_upper(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    for (size_t i = 0u; i < n; ++i)
        p[i] = (char)toupper((unsigned char)s[i]);
    p[n] = '\0';
    return p;
}

static bool summa_http_cli_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k || !target)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_http_cli_scm__eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_cli_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_cli_scm__entry_val(const SummaSchemeValue* entry,
                                                             SummaSchemeValue*       storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    /* Support both `(key . val)` and `(key val)` forms. */
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static SummaSchemeValue summa_http_cli_scm__make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static int64_t summa_http_cli_scm__parse_handle_id(const SummaSchemeValue* val, const char* tag) {
    if (!val || val->type != SummaSchemePairType || !val->value.pair)
        return -1;
    const struct SummaSchemePair_t* p = val->value.pair;
    if (p->car.type == SummaSchemeSymbolType && p->car.value.symbol.value &&
        strcmp(p->car.value.symbol.value->value, tag) == 0 && p->cdr.type == SummaSchemeIntegerType &&
        p->cdr.value.integer.value > 0) {
        return p->cdr.value.integer.value;
    }
    return -1;
}

static const char* summa_http_cli_scm__err_symbol(SummaHttpClientError err) {
    switch (err) {
    case SUMMA_HTTP_CLIENT_OK:
        return "ok";
    case SUMMA_HTTP_CLIENT_ERR_INVALID_ARG:
        return "invalid-arg";
    case SUMMA_HTTP_CLIENT_ERR_INVALID_URL:
        return "invalid-url";
    case SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME:
        return "unsupported-scheme";
    case SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE:
        return "missing-content-type";
    case SUMMA_HTTP_CLIENT_ERR_DNS:
        return "dns";
    case SUMMA_HTTP_CLIENT_ERR_CONNECT:
        return "connect";
    case SUMMA_HTTP_CLIENT_ERR_TIMEOUT:
        return "timeout";
    case SUMMA_HTTP_CLIENT_ERR_IO:
        return "io";
    case SUMMA_HTTP_CLIENT_ERR_PROTOCOL:
        return "protocol";
    case SUMMA_HTTP_CLIENT_ERR_TOO_MANY_REDIRECTS:
        return "too-many-redirects";
    case SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE:
        return "response-too-large";
    case SUMMA_HTTP_CLIENT_ERR_ABORTED:
        return "aborted";
    case SUMMA_HTTP_CLIENT_ERR_CANCELLED:
        return "cancelled";
    case SUMMA_HTTP_CLIENT_ERR_WS_HANDSHAKE:
        return "ws-handshake";
    case SUMMA_HTTP_CLIENT_ERR_WS_PROTOCOL:
        return "ws-protocol";
    case SUMMA_HTTP_CLIENT_ERR_JSON:
        return "json";
    case SUMMA_HTTP_CLIENT_ERR_DECOMPRESS:
        return "decompress";
    case SUMMA_HTTP_CLIENT_ERR_MEM:
        return "mem";
    default:
        return "unknown";
    }
}

static SummaSchemeValue summa_http_cli_scm__extract_alist_from_entry(const SummaSchemeValue* entry) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return summa_make_scheme_null();
    SummaSchemeValue hc = entry->value.pair->cdr;
    if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
        (hc.value.pair->car.type == SummaSchemeNullType || hc.value.pair->car.type == SummaSchemeBooleanType ||
         (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
          hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
        hc = hc.value.pair->car;
    }
    return hc;
}

static bool summa_http_cli_scm__url_is_tls(const char* url) {
    if (!url)
        return false;
    static const char HTTPS_PFX[] = "https://";
    static const char WSS_PFX[]   = "wss://";
    bool              is_https    = true;
    for (size_t i = 0u; i < 8u; ++i) {
        if (!url[i] || tolower((unsigned char)url[i]) != HTTPS_PFX[i]) {
            is_https = false;
            break;
        }
    }
    if (is_https)
        return true;
    for (size_t i = 0u; i < 6u; ++i) {
        if (!url[i] || tolower((unsigned char)url[i]) != WSS_PFX[i])
            return false;
    }
    return true;
}

static bool summa_http_cli_scm__resolve_tls_opt(const SummaSchemeValue* tls_opt,
                                                SummaHttpDialFn*        out_dial_fn,
                                                void**                  out_dial_ctx,
                                                void (**out_free_ctx)(void*),
                                                char*  err_buf,
                                                size_t err_cap) {
    if (tls_opt && tls_opt->type == SummaSchemeBooleanType && !tls_opt->value.boolean.value) {
        *out_dial_fn  = nullptr;
        *out_dial_ctx = nullptr;
        *out_free_ctx = nullptr;
        return true;
    }
    SummaHttpClientSchemeTlsHookFn hook = summa_http_cli_scm__get_tls_hook();
    if (!hook) {
        snprintf(err_buf, err_cap, "TLS support not registered (call summa_http_tls_scheme_register)");
        return false;
    }
    return hook(tls_opt, out_dial_fn, out_dial_ctx, out_free_ctx, err_buf, err_cap);
}

/* ── Plain-C Owned Request Builder (Zero Shared Scheme Values Across Threads) ─ */

typedef struct SummaHttpCliScmOwnedReq {
    char*            url;
    char*            method;
    SummaHttpHeader* headers;
    size_t           header_count;
    size_t           header_cap;
    char*            body;
    size_t           body_len;
    int              connect_timeout_ms;
    int              read_timeout_ms;
    int              total_timeout_ms;
    int              max_redirects;
    bool             disable_redirects;
    size_t           max_response_body_bytes;
    bool             disable_auto_decompress;
    SummaHttpDialFn  dial_fn;
    void*            dial_ctx;
    void (*dial_ctx_free)(void*);
    bool has_tls_opt;
} SummaHttpCliScmOwnedReq;

static void summa_http_cli_scm__owned_req_free(SummaHttpCliScmOwnedReq* r) {
    if (!r)
        return;
    free(r->url);
    free(r->method);
    for (size_t i = 0u; i < r->header_count; ++i) {
        free(r->headers[i].name);
        free(r->headers[i].value);
    }
    free(r->headers);
    free(r->body);
    if (r->dial_ctx && r->dial_ctx_free)
        r->dial_ctx_free(r->dial_ctx);
    memset(r, 0, sizeof(*r));
}

static bool summa_http_cli_scm__headers_has_ci(const SummaHttpHeader* hdrs, size_t count, const char* name) {
    for (size_t i = 0u; i < count; ++i) {
        if (hdrs[i].name && summa_http_cli_scm__eq_ci(hdrs[i].name, name) &&
            !summa_http_cli_scm__is_blank(hdrs[i].value))
            return true;
    }
    return false;
}

static bool summa_http_cli_scm__owned_headers_push(
    SummaHttpHeader** io_hdrs, size_t* io_count, size_t* io_cap, const char* name, const char* value) {
    if (!name || !*name || !value)
        return true;
    if (*io_count == *io_cap) {
        size_t           ncap = *io_cap ? *io_cap * 2u : 8u;
        SummaHttpHeader* nh   = realloc(*io_hdrs, ncap * sizeof(*nh));
        if (!nh)
            return false;
        *io_hdrs = nh;
        *io_cap  = ncap;
    }
    char* nk = summa_http_cli_scm__strdup(name);
    char* nv = summa_http_cli_scm__strdup(value);
    if (!nk || !nv) {
        free(nk);
        free(nv);
        return false;
    }
    (*io_hdrs)[*io_count].name  = nk;
    (*io_hdrs)[*io_count].value = nv;
    (*io_count)++;
    return true;
}

static bool summa_http_cli_scm__extract_headers_from_entry(const SummaSchemeValue* entry,
                                                           SummaHttpHeader**       io_hdrs,
                                                           size_t*                 io_count,
                                                           size_t*                 io_cap) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return true;
    SummaSchemeValue hc = entry->value.pair->cdr;
    if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
        (hc.value.pair->car.type == SummaSchemeNullType ||
         (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
          hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
        hc = hc.value.pair->car;
    }
    while (hc.type == SummaSchemePairType && hc.value.pair) {
        const SummaSchemeValue* he = &hc.value.pair->car;
        if (he->type == SummaSchemePairType && he->value.pair) {
            const SummaSchemeValue* hke = &he->value.pair->car;
            SummaSchemeValue        hvs = {0};
            const SummaSchemeValue* hv  = summa_http_cli_scm__entry_val(he, &hvs);
            const char*             hk  = nullptr;
            if (hke->type == SummaSchemeStringType && hke->value.string.value)
                hk = hke->value.string.value->value;
            else if (hke->type == SummaSchemeSymbolType && hke->value.symbol.value)
                hk = hke->value.symbol.value->value;

            if (hk && hv) {
                if (hv->type == SummaSchemeStringType && hv->value.string.value && hv->value.string.value->value) {
                    if (!summa_http_cli_scm__owned_headers_push(
                            io_hdrs, io_count, io_cap, hk, hv->value.string.value->value)) {
                        return false;
                    }
                } else {
                    char* ns = summa_scheme_number_to_cstr(hv, 10);
                    if (ns) {
                        bool ok = summa_http_cli_scm__owned_headers_push(io_hdrs, io_count, io_cap, hk, ns);
                        free(ns);
                        if (!ok)
                            return false;
                    }
                }
            }
        }
        hc = hc.value.pair->cdr;
    }
    return true;
}

static bool summa_http_cli_scm__extract_body_val(
    const SummaSchemeValue* v, char** out_body, size_t* out_len, char* err_buf, size_t err_cap) {
    if (!v)
        return true;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        const char* s = v->value.string.value->value ? v->value.string.value->value : "";
        size_t      n = v->value.string.value->length;
        char*       p = summa_http_cli_scm__strdup_n(s, n);
        if (!p) {
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
        free(*out_body);
        *out_body = p;
        *out_len  = n;
        return true;
    }
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        const char* s = (const char*)v->value.bytevector.value->data;
        size_t      n = v->value.bytevector.value->length;
        char*       p = summa_http_cli_scm__strdup_n(s ? s : "", n);
        if (!p) {
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
        free(*out_body);
        *out_body = p;
        *out_len  = n;
        return true;
    }
    if (v->type == SummaSchemeNullType || (v->type == SummaSchemeBooleanType && !v->value.boolean.value)) {
        free(*out_body);
        *out_body = nullptr;
        *out_len  = 0u;
        return true;
    }
    snprintf(err_buf, err_cap, "body must be a string, bytevector, '(), or #f");
    return false;
}

static bool summa_http_cli_scm__apply_req_alist(
    const SummaSchemeValue* alist, SummaHttpCliScmOwnedReq* out, char** io_ct_opt, char* err_buf, size_t err_cap) {
    if (!alist || alist->type == SummaSchemeNullType ||
        (alist->type == SummaSchemeBooleanType && !alist->value.boolean.value)) {
        return true;
    }
    if (alist->type != SummaSchemePairType || !alist->value.pair) {
        snprintf(err_buf, err_cap, "options must be an alist");
        return false;
    }

    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_cli_scm__entry_val(entry, &tmp);

            if (summa_http_cli_scm__key_matches(key, "headers")) {
                if (!summa_http_cli_scm__extract_headers_from_entry(
                        entry, &out->headers, &out->header_count, &out->header_cap)) {
                    snprintf(err_buf, err_cap, "out of memory");
                    return false;
                }
            } else if (v && summa_http_cli_scm__key_matches(key, "url")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value) {
                    snprintf(err_buf, err_cap, "'url must be a string");
                    return false;
                }
                char* u = summa_http_cli_scm__strdup(v->value.string.value->value);
                if (!u) {
                    snprintf(err_buf, err_cap, "out of memory");
                    return false;
                }
                free(out->url);
                out->url = u;
            } else if (v && summa_http_cli_scm__key_matches(key, "method")) {
                char* m = nullptr;
                if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value)
                    m = summa_http_cli_scm__strdup(v->value.string.value->value);
                else if (v->type == SummaSchemeSymbolType && v->value.symbol.value)
                    m = summa_http_cli_scm__strdup_upper(v->value.symbol.value->value);
                else {
                    snprintf(err_buf, err_cap, "'method must be a string or symbol");
                    return false;
                }
                if (!m) {
                    snprintf(err_buf, err_cap, "out of memory");
                    return false;
                }
                free(out->method);
                out->method = m;
            } else if (v && summa_http_cli_scm__key_matches(key, "body")) {
                if (!summa_http_cli_scm__extract_body_val(v, &out->body, &out->body_len, err_buf, err_cap))
                    return false;
            } else if (v && summa_http_cli_scm__key_matches(key, "content-type")) {
                if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                    char* ct = summa_http_cli_scm__strdup(v->value.string.value->value);
                    if (!ct) {
                        snprintf(err_buf, err_cap, "out of memory");
                        return false;
                    }
                    free(*io_ct_opt);
                    *io_ct_opt = ct;
                }
            } else if (v && summa_http_cli_scm__key_matches(key, "timeout-ms")) {
                int64_t ms = 0;
                if (summa_scheme_number_to_i64(v, &ms) && ms > 0) {
                    out->total_timeout_ms = (int)ms;
                    if (out->connect_timeout_ms <= 0)
                        out->connect_timeout_ms = (int)ms;
                    if (out->read_timeout_ms <= 0)
                        out->read_timeout_ms = (int)ms;
                }
            } else if (v && summa_http_cli_scm__key_matches(key, "connect-timeout-ms")) {
                int64_t ms = 0;
                if (summa_scheme_number_to_i64(v, &ms) && ms > 0)
                    out->connect_timeout_ms = (int)ms;
            } else if (v && summa_http_cli_scm__key_matches(key, "read-timeout-ms")) {
                int64_t ms = 0;
                if (summa_scheme_number_to_i64(v, &ms) && ms > 0)
                    out->read_timeout_ms = (int)ms;
            } else if (v && summa_http_cli_scm__key_matches(key, "total-timeout-ms")) {
                int64_t ms = 0;
                if (summa_scheme_number_to_i64(v, &ms) && ms >= 0)
                    out->total_timeout_ms = (int)ms;
            } else if (v && summa_http_cli_scm__key_matches(key, "follow-redirects?")) {
                out->disable_redirects = !summa_scheme_truthy(v);
            } else if (v && summa_http_cli_scm__key_matches(key, "max-redirects")) {
                int64_t mr = 0;
                if (summa_scheme_number_to_i64(v, &mr)) {
                    if (mr < 0)
                        out->disable_redirects = true;
                    else
                        out->max_redirects = (int)mr;
                }
            } else if (v && (summa_http_cli_scm__key_matches(key, "auto-decompress?") ||
                             summa_http_cli_scm__key_matches(key, "auto-decompress"))) {
                out->disable_auto_decompress = !summa_scheme_truthy(v);
            } else if (v && summa_http_cli_scm__key_matches(key, "disable-auto-decompress")) {
                out->disable_auto_decompress = summa_scheme_truthy(v);
            } else if (v && summa_http_cli_scm__key_matches(key, "max-response-body-bytes")) {
                int64_t mb = 0;
                if (summa_scheme_number_to_i64(v, &mb) && mb > 0)
                    out->max_response_body_bytes = (size_t)mb;
            } else if (summa_http_cli_scm__key_matches(key, "tls")) {
                SummaSchemeValue tls_val = summa_http_cli_scm__extract_alist_from_entry(entry);
                if (out->dial_ctx && out->dial_ctx_free)
                    out->dial_ctx_free(out->dial_ctx);
                out->dial_fn       = nullptr;
                out->dial_ctx      = nullptr;
                out->dial_ctx_free = nullptr;
                out->has_tls_opt   = true;
                if (!summa_http_cli_scm__resolve_tls_opt(
                        &tls_val, &out->dial_fn, &out->dial_ctx, &out->dial_ctx_free, err_buf, err_cap)) {
                    return false;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

static bool summa_http_cli_scm__build_owned_req(const SummaSchemeValue*  spec_or_url,
                                                const SummaSchemeValue*  opts_or_null,
                                                const char*              default_method,
                                                bool                     auto_tls_if_missing,
                                                SummaHttpCliScmOwnedReq* out,
                                                char*                    err_buf,
                                                size_t                   err_cap) {
    memset(out, 0, sizeof(*out));
    char* ct_opt = nullptr;

    if (spec_or_url && spec_or_url->type == SummaSchemeStringType && spec_or_url->value.string.value &&
        spec_or_url->value.string.value->value) {
        out->url = summa_http_cli_scm__strdup(spec_or_url->value.string.value->value);
        if (!out->url) {
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
    } else if (spec_or_url && spec_or_url->type == SummaSchemePairType) {
        if (!summa_http_cli_scm__apply_req_alist(spec_or_url, out, &ct_opt, err_buf, err_cap)) {
            free(ct_opt);
            summa_http_cli_scm__owned_req_free(out);
            return false;
        }
    } else {
        snprintf(err_buf, err_cap, "expected URL string or request alist");
        return false;
    }

    if (opts_or_null) {
        if (!summa_http_cli_scm__apply_req_alist(opts_or_null, out, &ct_opt, err_buf, err_cap)) {
            free(ct_opt);
            summa_http_cli_scm__owned_req_free(out);
            return false;
        }
    }

    if (ct_opt && !summa_http_cli_scm__is_blank(ct_opt) &&
        !summa_http_cli_scm__headers_has_ci(out->headers, out->header_count, "content-type")) {
        if (!summa_http_cli_scm__owned_headers_push(
                &out->headers, &out->header_count, &out->header_cap, "Content-Type", ct_opt)) {
            free(ct_opt);
            summa_http_cli_scm__owned_req_free(out);
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
    }
    free(ct_opt);

    if (!out->method) {
        out->method = summa_http_cli_scm__strdup(default_method ? default_method : "GET");
        if (!out->method) {
            summa_http_cli_scm__owned_req_free(out);
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
    }

    if (!out->url || !*out->url) {
        summa_http_cli_scm__owned_req_free(out);
        snprintf(err_buf, err_cap, "request requires a non-empty 'url");
        return false;
    }
    if (auto_tls_if_missing && !out->has_tls_opt && summa_http_cli_scm__url_is_tls(out->url)) {
        SummaHttpClientSchemeTlsHookFn hook = summa_http_cli_scm__get_tls_hook();
        if (hook) {
            if (!hook(nullptr, &out->dial_fn, &out->dial_ctx, &out->dial_ctx_free, err_buf, err_cap)) {
                summa_http_cli_scm__owned_req_free(out);
                return false;
            }
        }
    }
    return true;
}

static SummaHttpClientRequest summa_http_cli_scm__to_c_req(const SummaHttpCliScmOwnedReq* owned) {
    SummaHttpClientRequest req  = summa_http_client_request_default();
    req.method                  = owned->method;
    req.url                     = owned->url;
    req.headers                 = owned->headers;
    req.header_count            = owned->header_count;
    req.body                    = owned->body;
    req.body_len                = owned->body_len;
    req.connect_timeout_ms      = owned->connect_timeout_ms;
    req.read_timeout_ms         = owned->read_timeout_ms;
    req.total_timeout_ms        = owned->total_timeout_ms;
    req.max_redirects           = owned->max_redirects;
    req.disable_redirects       = owned->disable_redirects;
    req.max_response_body_bytes = owned->max_response_body_bytes;
    req.disable_auto_decompress = owned->disable_auto_decompress;
    req.dial_fn                 = owned->dial_fn;
    req.dial_ctx                = owned->dial_ctx;
    return req;
}

static SummaSchemeValue
summa_http_cli_scm__resp_to_scheme(const SummaHttpClientResponse* resp, bool has_json, SummaSchemeValue json_val) {
    SummaSchemeValue hdrs = summa_make_scheme_null();
    for (size_t i = resp->header_count; i > 0u; --i) {
        const SummaHttpHeader* h     = &resp->headers[i - 1u];
        SummaSchemeValue       entry = summa_scheme_pair_make(summa_make_scheme_string(h->name ? h->name : ""),
                                                              summa_make_scheme_string(h->value ? h->value : ""));
        hdrs                         = summa_scheme_pair_make(entry, hdrs);
    }

    SummaSchemeValue body_val = {
        .type = SummaSchemeStringType,
        .value.string.value =
            summa_scheme_string_make_n(resp->body ? resp->body : "", resp->body ? resp->body_len : 0u),
    };

    SummaSchemeValue items[8];
    items[0] = summa_http_cli_scm__make_assoc("status", summa_make_scheme_integer((int64_t)resp->status));
    items[1] = summa_http_cli_scm__make_assoc("reason", summa_make_scheme_string(resp->reason ? resp->reason : ""));
    items[2] = summa_http_cli_scm__make_assoc("version",
                                              summa_make_scheme_string(resp->version ? resp->version : "HTTP/1.1"));
    items[3] = summa_http_cli_scm__make_assoc("headers", hdrs);
    items[4] = summa_http_cli_scm__make_assoc("body", body_val);
    items[5] = summa_http_cli_scm__make_assoc(
        "effective-url", summa_make_scheme_string(resp->effective_url ? resp->effective_url : ""));
    items[6] =
        summa_http_cli_scm__make_assoc("redirect-count", summa_make_scheme_integer((int64_t)resp->redirect_count));
    if (has_json) {
        items[7] = summa_http_cli_scm__make_assoc("json", json_val);
        return summa_scheme_list_from_array(items, 8u);
    }
    return summa_scheme_list_from_array(items, 7u);
}

/* ── Self-Contained JSON <-> Scheme Helpers (Zero Link Dep on http_json_scm) ─ */

static bool summa_http_cli_scm__json_to_scheme_depth(const SummaJsonValue* val, SummaSchemeValue* out, size_t depth) {
    if (!val || !out || depth > SUMMA_HTTP_CLI_SCM_JSON_MAX_DEPTH)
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
            if (!summa_http_cli_scm__json_to_scheme_depth(&val->as.array.items[i - 1u], &elem, depth + 1u)) {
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
            if (!summa_http_cli_scm__json_to_scheme_depth(&m->value, &vval, depth + 1u)) {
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

static bool summa_http_cli_scm__json_is_alist(const SummaSchemeValue* val) {
    if (!val || val->type != SummaSchemePairType || !val->value.pair)
        return false;
    SummaSchemeValue cur = *val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemePairType || !elem->value.pair)
            return false;
        const SummaSchemeValue* k = &elem->value.pair->car;
        if (k->type == SummaSchemeStringType && k->value.string.value) {
            /* string key */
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

static bool summa_http_cli_scm__json_from_scheme_depth(
    const SummaSchemeValue* val, SummaJsonValue* out, char* err_buf, size_t err_cap, size_t depth) {
    if (!val || !out) {
        snprintf(err_buf, err_cap, "null argument");
        return false;
    }
    if (depth > SUMMA_HTTP_CLI_SCM_JSON_MAX_DEPTH) {
        snprintf(err_buf, err_cap, "maximum JSON encoding depth exceeded");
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
            snprintf(err_buf, err_cap, "cannot encode non-finite number as JSON");
            return false;
        }
        *out = summa_json_number(val->value.floating.value);
        return true;

    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        if (!summa_scheme_number_to_double(val, &d) || !isfinite(d)) {
            snprintf(err_buf, err_cap, "cannot encode number as finite JSON number");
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
        snprintf(err_buf, err_cap, "unsupported symbol in JSON value (only 'null is allowed)");
        return false;

    case SummaSchemeVectorType: {
        SummaList      vec = val->value.vector.value;
        SummaJsonValue arr = summa_json_array();
        size_t         len = vec ? vec->length : 0u;
        for (size_t i = 0u; i < len; ++i) {
            SummaJsonValue item = summa_json_null();
            if (!summa_http_cli_scm__json_from_scheme_depth(&vec->value[i], &item, err_buf, err_cap, depth + 1u)) {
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
            snprintf(err_buf, err_cap, "cannot encode improper or circular list as JSON");
            return false;
        }
        if (summa_http_cli_scm__json_is_alist(val)) {
            SummaJsonValue   obj = summa_json_object();
            SummaSchemeValue cur = *val;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                const SummaSchemeValue* k     = &entry->value.pair->car;
                const SummaSchemeValue* v     = &entry->value.pair->cdr;
                const char*             kdata = "";
                size_t                  klen  = 0u;
                if (k->type == SummaSchemeStringType && k->value.string.value) {
                    kdata = k->value.string.value->value ? k->value.string.value->value : "";
                    klen  = k->value.string.value->length;
                } else if (k->type == SummaSchemeSymbolType && k->value.symbol.value) {
                    kdata = k->value.symbol.value->value;
                    klen  = k->value.symbol.value->length;
                }
                SummaJsonValue jv = summa_json_null();
                if (!summa_http_cli_scm__json_from_scheme_depth(v, &jv, err_buf, err_cap, depth + 1u)) {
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
            if (!summa_http_cli_scm__json_from_scheme_depth(
                    &cur.value.pair->car, &item, err_buf, err_cap, depth + 1u)) {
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
        snprintf(err_buf, err_cap, "unsupported Scheme value for JSON encoding");
        return false;
    }
}

/* ── One-Shot Native Primitives ───────────────────────────────────────────── */

static SummaSchemeError summa_http_cli_scm__perform_owned(const char*                    fn_name,
                                                          const SummaHttpCliScmOwnedReq* owned,
                                                          bool                           parse_json,
                                                          SummaSchemeValue*              out) {
    if (summa_http_cli_scm__eq_ci(owned->method, "QUERY") &&
        !summa_http_cli_scm__headers_has_ci(owned->headers, owned->header_count, "content-type")) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "%s - QUERY request requires a non-empty Content-Type header (RFC 10008)",
                 fn_name);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaHttpClientRequest  creq = summa_http_cli_scm__to_c_req(owned);
    SummaHttpClientResponse resp;
    summa_http_client_response_init(&resp);
    SummaHttpClientError err = summa_http_client_perform(&creq, nullptr, nullptr, &resp);
    if (err != SUMMA_HTTP_CLIENT_OK) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "%s - %s",
                 fn_name,
                 resp.error_message[0] ? resp.error_message : summa_http_client_error_name(err));
        summa_http_client_response_free(&resp);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaSchemeValue json_val = summa_make_scheme_boolean(false);
    if (parse_json && resp.body && resp.body_len > 0u) {
        SummaJsonResult      jres = {0};
        SummaHttpClientError jerr = summa_http_client_response_parse_json(&resp, nullptr, &jres);
        if (jerr == SUMMA_HTTP_CLIENT_OK && jres.ok) {
            bool ok = summa_http_cli_scm__json_to_scheme_depth(&jres.value, &json_val, 0u);
            summa_json_free(&jres.value);
            if (!ok) {
                summa_http_client_response_free(&resp);
                snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                         sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                         "%s - failed converting JSON response to Scheme",
                         fn_name);
                return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
            }
        } else {
            summa_json_free(&jres.value);
            if (resp.status >= 200 && resp.status < 300) {
                snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                         sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                         "%s - invalid JSON response at line %zu, col %zu: %s",
                         fn_name,
                         jres.error.line,
                         jres.error.col,
                         jres.error.message[0] ? jres.error.message : "parse error");
                summa_http_client_response_free(&resp);
                return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
            }
        }
    }

    *out = summa_http_cli_scm__resp_to_scheme(&resp, parse_json, json_val);
    summa_http_client_response_free(&resp);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_fetch([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("http-fetch - expects (spec-or-url [opts])");

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 2u ? &args->value[1] : nullptr, "GET", true, &owned, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-fetch - %s", err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned("http-fetch", &owned, false, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

static SummaSchemeError summa_http_cli_scm__native_method_no_body(const char*       fn_name,
                                                                  const char*       method,
                                                                  const SummaList   args,
                                                                  SummaSchemeValue* out) {
    if (!args || args->length < 1u || args->length > 2u || args->value[0].type != SummaSchemeStringType) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - expects (url [opts])", fn_name);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 2u ? &args->value[1] : nullptr, method, true, &owned, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - %s", fn_name, err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    free(owned.method);
    owned.method = summa_http_cli_scm__strdup(method);
    if (!owned.method) {
        summa_http_cli_scm__owned_req_free(&owned);
        return summa_make_error("out of memory");
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned(fn_name, &owned, false, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

static SummaSchemeError summa_http_cli_scm__native_method_with_body(const char*       fn_name,
                                                                    const char*       method,
                                                                    const SummaList   args,
                                                                    SummaSchemeValue* out) {
    if (!args || args->length < 2u || args->length > 3u || args->value[0].type != SummaSchemeStringType) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - expects (url body [opts])", fn_name);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 3u ? &args->value[2] : nullptr, method, true, &owned, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - %s", fn_name, err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    free(owned.method);
    owned.method = summa_http_cli_scm__strdup(method);
    if (!owned.method ||
        !summa_http_cli_scm__extract_body_val(&args->value[1], &owned.body, &owned.body_len, err, sizeof(err))) {
        summa_http_cli_scm__owned_req_free(&owned);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "%s - %s",
                 fn_name,
                 err[0] ? err : "out of memory");
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned(fn_name, &owned, false, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

static SummaSchemeError summa_http_cli_scm__native_get([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_method_no_body("http-get", "GET", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_head([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_method_no_body("http-head", "HEAD", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_delete([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_method_no_body("http-delete", "DELETE", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_post([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_method_with_body("http-post", "POST", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_put([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_method_with_body("http-put", "PUT", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_query([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length < 3u || args->length > 4u || args->value[0].type != SummaSchemeStringType ||
        args->value[1].type != SummaSchemeStringType || !args->value[1].value.string.value ||
        summa_http_cli_scm__is_blank(args->value[1].value.string.value->value)) {
        return summa_make_error("http-query - expects (url content-type body [opts]) with non-empty content-type");
    }

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(&args->value[0],
                                             args->length == 4u ? &args->value[3] : nullptr,
                                             "QUERY",
                                             true,
                                             &owned,
                                             err,
                                             sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-query - %s", err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    free(owned.method);
    owned.method = summa_http_cli_scm__strdup("QUERY");
    if (!owned.method ||
        !summa_http_cli_scm__extract_body_val(&args->value[2], &owned.body, &owned.body_len, err, sizeof(err))) {
        summa_http_cli_scm__owned_req_free(&owned);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "http-query - %s",
                 err[0] ? err : "out of memory");
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    if (!summa_http_cli_scm__headers_has_ci(owned.headers, owned.header_count, "content-type")) {
        if (!summa_http_cli_scm__owned_headers_push(&owned.headers,
                                                    &owned.header_count,
                                                    &owned.header_cap,
                                                    "Content-Type",
                                                    args->value[1].value.string.value->value)) {
            summa_http_cli_scm__owned_req_free(&owned);
            return summa_make_error("http-query - out of memory");
        }
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned("http-query", &owned, false, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

static SummaSchemeError summa_http_cli_scm__native_get_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u || args->value[0].type != SummaSchemeStringType)
        return summa_make_error("http-get-json - expects (url [opts])");

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 2u ? &args->value[1] : nullptr, "GET", true, &owned, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-get-json - %s", err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    free(owned.method);
    owned.method = summa_http_cli_scm__strdup("GET");
    if (!owned.method) {
        summa_http_cli_scm__owned_req_free(&owned);
        return summa_make_error("http-get-json - out of memory");
    }
    if (!summa_http_cli_scm__headers_has_ci(owned.headers, owned.header_count, "accept")) {
        if (!summa_http_cli_scm__owned_headers_push(
                &owned.headers, &owned.header_count, &owned.header_cap, "Accept", "application/json")) {
            summa_http_cli_scm__owned_req_free(&owned);
            return summa_make_error("http-get-json - out of memory");
        }
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned("http-get-json", &owned, true, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

static SummaSchemeError summa_http_cli_scm__native_json_with_body(const char*       fn_name,
                                                                  const char*       method,
                                                                  const SummaList   args,
                                                                  SummaSchemeValue* out) {
    if (!args || args->length < 2u || args->length > 3u || args->value[0].type != SummaSchemeStringType) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - expects (url data [opts])", fn_name);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaJsonValue jval     = summa_json_null();
    char           err[256] = {0};
    if (!summa_http_cli_scm__json_from_scheme_depth(&args->value[1], &jval, err, sizeof(err), 0u)) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - %s", fn_name, err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    SummaJsonStringResult sr = summa_json_stringify(&jval, false);
    summa_json_free(&jval);
    if (!sr.ok) {
        summa_json_free_string(&sr);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - failed serializing JSON", fn_name);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaHttpCliScmOwnedReq owned;
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 3u ? &args->value[2] : nullptr, method, true, &owned, err, sizeof(err))) {
        summa_json_free_string(&sr);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s - %s", fn_name, err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    free(owned.method);
    owned.method = summa_http_cli_scm__strdup(method);
    free(owned.body);
    owned.body     = summa_http_cli_scm__strdup_n(sr.data ? sr.data : "", sr.len);
    owned.body_len = sr.len;
    summa_json_free_string(&sr);

    if (!owned.method || !owned.body) {
        summa_http_cli_scm__owned_req_free(&owned);
        return summa_make_error("out of memory");
    }
    if (!summa_http_cli_scm__headers_has_ci(owned.headers, owned.header_count, "content-type")) {
        if (!summa_http_cli_scm__owned_headers_push(&owned.headers,
                                                    &owned.header_count,
                                                    &owned.header_cap,
                                                    "Content-Type",
                                                    SUMMA_HTTP_JSON_CONTENT_TYPE)) {
            summa_http_cli_scm__owned_req_free(&owned);
            return summa_make_error("out of memory");
        }
    }
    if (!summa_http_cli_scm__headers_has_ci(owned.headers, owned.header_count, "accept")) {
        if (!summa_http_cli_scm__owned_headers_push(
                &owned.headers, &owned.header_count, &owned.header_cap, "Accept", "application/json")) {
            summa_http_cli_scm__owned_req_free(&owned);
            return summa_make_error("out of memory");
        }
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned(fn_name, &owned, true, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

static SummaSchemeError summa_http_cli_scm__native_query_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_json_with_body("http-query-json", "QUERY", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_post_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    return summa_http_cli_scm__native_json_with_body("http-post-json", "POST", args, out);
}

static SummaSchemeError summa_http_cli_scm__native_post_form([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u || args->value[0].type != SummaSchemeStringType)
        return summa_make_error("http-post-form - expects (url alist [opts])");

    const SummaSchemeValue* alist = &args->value[1];
    if (alist->type != SummaSchemeNullType && alist->type != SummaSchemePairType)
        return summa_make_error("http-post-form - second argument must be a form alist");

    SummaHttpFormField* fields = nullptr;
    size_t              count  = 0u;
    size_t              cap    = 0u;
    bool                ok     = true;

    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair) {
            ok = false;
            break;
        }
        const SummaSchemeValue* k   = &entry->value.pair->car;
        SummaSchemeValue        tmp = {0};
        const SummaSchemeValue* v   = summa_http_cli_scm__entry_val(entry, &tmp);

        const char* kstr = nullptr;
        size_t      klen = 0u;
        if (k->type == SummaSchemeStringType && k->value.string.value) {
            kstr = k->value.string.value->value ? k->value.string.value->value : "";
            klen = k->value.string.value->length;
        } else if (k->type == SummaSchemeSymbolType && k->value.symbol.value) {
            kstr = k->value.symbol.value->value;
            klen = k->value.symbol.value->length;
        } else {
            ok = false;
            break;
        }

        char*  vowned = nullptr;
        size_t vlen   = 0u;
        if (!v || v->type == SummaSchemeNullType) {
            vowned = summa_http_cli_scm__strdup("");
            vlen   = 0u;
        } else if (v->type == SummaSchemeStringType && v->value.string.value) {
            vlen = v->value.string.value->length;
            vowned =
                summa_http_cli_scm__strdup_n(v->value.string.value->value ? v->value.string.value->value : "", vlen);
        } else if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
            vlen   = v->value.symbol.value->length;
            vowned = summa_http_cli_scm__strdup_n(v->value.symbol.value->value, vlen);
        } else if (v->type == SummaSchemeBooleanType) {
            vowned = summa_http_cli_scm__strdup(v->value.boolean.value ? "true" : "false");
            vlen   = vowned ? strlen(vowned) : 0u;
        } else {
            vowned = summa_scheme_number_to_cstr(v, 10);
            vlen   = vowned ? strlen(vowned) : 0u;
        }
        if (!vowned) {
            ok = false;
            break;
        }

        if (count == cap) {
            size_t              ncap = cap ? cap * 2u : 8u;
            SummaHttpFormField* nf   = realloc(fields, ncap * sizeof(*nf));
            if (!nf) {
                free(vowned);
                ok = false;
                break;
            }
            fields = nf;
            cap    = ncap;
        }
        char* kowned = summa_http_cli_scm__strdup_n(kstr, klen);
        if (!kowned) {
            free(vowned);
            ok = false;
            break;
        }
        fields[count].name      = kowned;
        fields[count].name_len  = klen;
        fields[count].value     = vowned;
        fields[count].value_len = vlen;
        count++;
        cur = cur.value.pair->cdr;
    }

    char*  encoded = nullptr;
    size_t enc_len = 0u;
    if (ok)
        ok = summa_http_form_encode(fields, count, &encoded, &enc_len);
    for (size_t i = 0u; i < count; ++i) {
        free(fields[i].name);
        free(fields[i].value);
    }
    free(fields);
    if (!ok) {
        free(encoded);
        return summa_make_error("http-post-form - invalid form alist or encoding failure");
    }

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 3u ? &args->value[2] : nullptr, "POST", true, &owned, err, sizeof(err))) {
        free(encoded);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-post-form - %s", err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    free(owned.method);
    owned.method = summa_http_cli_scm__strdup("POST");
    free(owned.body);
    owned.body     = encoded;
    owned.body_len = enc_len;
    if (!owned.method) {
        summa_http_cli_scm__owned_req_free(&owned);
        return summa_make_error("http-post-form - out of memory");
    }
    if (!summa_http_cli_scm__headers_has_ci(owned.headers, owned.header_count, "content-type")) {
        if (!summa_http_cli_scm__owned_headers_push(&owned.headers,
                                                    &owned.header_count,
                                                    &owned.header_cap,
                                                    "Content-Type",
                                                    "application/x-www-form-urlencoded")) {
            summa_http_cli_scm__owned_req_free(&owned);
            return summa_make_error("http-post-form - out of memory");
        }
    }

    SummaSchemeError res = summa_http_cli_scm__perform_owned("http-post-form", &owned, false, out);
    summa_http_cli_scm__owned_req_free(&owned);
    return res;
}

typedef struct SummaHttpCliScmDlCtx {
    FILE*    fp;
    uint64_t bytes_written;
    bool     write_failed;
} SummaHttpCliScmDlCtx;

static bool summa_http_cli_scm__dl_chunk_cb(const char* data, size_t len, void* raw) {
    SummaHttpCliScmDlCtx* ctx = raw;
    if (!ctx || !ctx->fp)
        return false;
    if (len > 0u && fwrite(data, 1u, len, ctx->fp) != len) {
        ctx->write_failed = true;
        return false;
    }
    ctx->bytes_written += (uint64_t)len;
    return true;
}

static SummaSchemeError summa_http_cli_scm__native_download([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u || args->value[0].type != SummaSchemeStringType ||
        args->value[1].type != SummaSchemeStringType || !args->value[1].value.string.value ||
        !args->value[1].value.string.value->value) {
        return summa_make_error("http-download - expects (url dest-path [opts])");
    }

    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(
            &args->value[0], args->length == 3u ? &args->value[2] : nullptr, "GET", true, &owned, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-download - %s", err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    const char* dest_path = args->value[1].value.string.value->value;
    FILE*       fp        = fopen(dest_path, "wb");
    if (!fp) {
        summa_http_cli_scm__owned_req_free(&owned);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "http-download - failed opening destination file: %.200s",
                 dest_path);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaHttpCliScmDlCtx     dl   = {.fp = fp, .bytes_written = 0u, .write_failed = false};
    SummaHttpClientCallbacks cbs  = {.on_body_chunk = summa_http_cli_scm__dl_chunk_cb};
    SummaHttpClientRequest   creq = summa_http_cli_scm__to_c_req(&owned);
    SummaHttpClientResponse  resp;
    summa_http_client_response_init(&resp);

    SummaHttpClientError cerr = summa_http_client_perform(&creq, &cbs, &dl, &resp);
    summa_http_cli_scm__owned_req_free(&owned);

    int flush_rc = fflush(fp);
    int close_rc = fclose(fp);

    if (cerr != SUMMA_HTTP_CLIENT_OK || dl.write_failed || flush_rc != 0 || close_rc != 0) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "http-download - %s",
                 dl.write_failed ? "failed writing to destination file"
                                 : (resp.error_message[0] ? resp.error_message : summa_http_client_error_name(cerr)));
        summa_http_client_response_free(&resp);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    *out = summa_http_cli_scm__resp_to_scheme(&resp, false, summa_make_scheme_unspecified());
    summa_http_client_response_free(&resp);
    return summa_success();
}

/* ── Threaded Pool Client Primitives ──────────────────────────────────────── */

static SummaSchemeError summa_http_cli_scm__native_make_client([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (args && args->length > 1u)
        return summa_make_error("make-http-client - expects 0 or 1 config alist argument");

    SummaHttpClientConfig cfg      = summa_http_client_config_default();
    void*                 dial_ctx = nullptr;
    void (*dial_ctx_free)(void*)   = nullptr;
    bool has_tls_opt               = false;
    if (args && args->length == 1u) {
        const SummaSchemeValue* alist = &args->value[0];
        if (alist->type != SummaSchemeNullType && alist->type != SummaSchemePairType &&
            !(alist->type == SummaSchemeBooleanType && !alist->value.boolean.value)) {
            return summa_make_error("make-http-client - config must be an alist");
        }
        SummaSchemeValue cur = *alist;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_cli_scm__entry_val(entry, &tmp);
                int64_t                 iv  = 0;
                if (v && (summa_http_cli_scm__key_matches(key, "thread-count") ||
                          summa_http_cli_scm__key_matches(key, "threads"))) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0 && iv <= 256)
                        cfg.thread_count = (uint32_t)iv;
                } else if (v && (summa_http_cli_scm__key_matches(key, "queue-cap") ||
                                 summa_http_cli_scm__key_matches(key, "queue-capacity"))) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv >= 0)
                        cfg.queue_capacity = (size_t)iv;
                } else if (v && (summa_http_cli_scm__key_matches(key, "cookie-jar?") ||
                                 summa_http_cli_scm__key_matches(key, "enable-cookies?"))) {
                    cfg.enable_cookies = summa_scheme_truthy(v);
                } else if (v && summa_http_cli_scm__key_matches(key, "keep-alive?")) {
                    cfg.disable_keepalive = !summa_scheme_truthy(v);
                } else if (v && (summa_http_cli_scm__key_matches(key, "auto-decompress?") ||
                                 summa_http_cli_scm__key_matches(key, "auto-decompress"))) {
                    cfg.disable_auto_decompress = !summa_scheme_truthy(v);
                } else if (v && summa_http_cli_scm__key_matches(key, "disable-auto-decompress")) {
                    cfg.disable_auto_decompress = summa_scheme_truthy(v);
                } else if (v && summa_http_cli_scm__key_matches(key, "connect-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        cfg.connect_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "read-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        cfg.read_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "total-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv >= 0)
                        cfg.total_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "max-redirects")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv >= 0)
                        cfg.max_redirects = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "max-idle-per-host")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        cfg.max_idle_per_host = (size_t)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "max-idle-total")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        cfg.max_idle_total = (size_t)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "idle-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        cfg.idle_timeout_ms = (int)iv;
                } else if (summa_http_cli_scm__key_matches(key, "tls")) {
                    SummaSchemeValue tls_val   = summa_http_cli_scm__extract_alist_from_entry(entry);
                    char             terr[256] = {0};
                    if (dial_ctx && dial_ctx_free)
                        dial_ctx_free(dial_ctx);
                    cfg.dial_fn   = nullptr;
                    cfg.dial_ctx  = nullptr;
                    dial_ctx      = nullptr;
                    dial_ctx_free = nullptr;
                    has_tls_opt   = true;
                    if (!summa_http_cli_scm__resolve_tls_opt(
                            &tls_val, &cfg.dial_fn, &dial_ctx, &dial_ctx_free, terr, sizeof(terr))) {
                        snprintf(
                            SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "make-http-client - %s", terr);
                        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
                    }
                    cfg.dial_ctx = dial_ctx;
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    if (!has_tls_opt) {
        SummaHttpClientSchemeTlsHookFn hook = summa_http_cli_scm__get_tls_hook();
        if (hook) {
            char terr[256] = {0};
            if (!hook(nullptr, &cfg.dial_fn, &dial_ctx, &dial_ctx_free, terr, sizeof(terr))) {
                snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "make-http-client - %s", terr);
                return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
            }
            cfg.dial_ctx = dial_ctx;
        }
    }

    SummaHttpClient* c_client = summa_http_client_create(&cfg);
    if (!c_client) {
        if (dial_ctx && dial_ctx_free)
            dial_ctx_free(dial_ctx);
        return summa_make_error("make-http-client - failed creating HTTP client pool");
    }

    SummaHttpCliScmClient* slot_obj = calloc(1u, sizeof(*slot_obj));
    if (!slot_obj) {
        summa_http_client_destroy(c_client);
        if (dial_ctx && dial_ctx_free)
            dial_ctx_free(dial_ctx);
        return summa_make_error("make-http-client - out of memory");
    }
    slot_obj->c_client      = c_client;
    slot_obj->dial_ctx      = dial_ctx;
    slot_obj->dial_ctx_free = dial_ctx_free;

    summa_http_cli_scm__lock();
    size_t slot = SUMMA_HTTP_CLI_SCM_MAX_CLIENTS;
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_CLIENTS; ++i) {
        if (!SUMMA_HTTP_CLI_SCM__CLIENTS[i]) {
            slot = i;
            break;
        }
    }
    if (slot == SUMMA_HTTP_CLI_SCM_MAX_CLIENTS) {
        summa_http_cli_scm__unlock();
        summa_http_client_destroy(c_client);
        if (dial_ctx && dial_ctx_free)
            dial_ctx_free(dial_ctx);
        free(slot_obj);
        return summa_make_error("make-http-client - too many active HTTP clients");
    }
    slot_obj->id                      = SUMMA_HTTP_CLI_SCM__NEXT_CLIENT_ID++;
    SUMMA_HTTP_CLI_SCM__CLIENTS[slot] = slot_obj;
    uint64_t id                       = slot_obj->id;
    summa_http_cli_scm__unlock();

    *out =
        summa_scheme_pair_make(summa_make_scheme_symbol("%summa-http-client"), summa_make_scheme_integer((int64_t)id));
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_client_submit([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 [[maybe_unused]] void* userdata,
                                                                 SummaSchemeValue*      out) {
    if (!args || args->length < 2u || args->length > 3u)
        return summa_make_error("http-client-submit! - expects (client req-spec [callbacks-alist])");

    int64_t client_id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-client");
    if (client_id <= 0)
        return summa_make_error("http-client-submit! - invalid HTTP client handle");

    /* Convert Scheme req-spec to plain C allocations on caller thread BEFORE touching worker pool.
     * Pass auto_tls_if_missing=false so requests without an explicit 'tls override inherit the client's dialer. */
    SummaHttpCliScmOwnedReq owned;
    char                    err[256] = {0};
    if (!summa_http_cli_scm__build_owned_req(&args->value[1], nullptr, "GET", false, &owned, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-client-submit! - %s", err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    if (summa_http_cli_scm__eq_ci(owned.method, "QUERY") &&
        !summa_http_cli_scm__headers_has_ci(owned.headers, owned.header_count, "content-type")) {
        summa_http_cli_scm__owned_req_free(&owned);
        return summa_make_error("http-client-submit! - QUERY request requires a non-empty Content-Type (RFC 10008)");
    }

    /* Extract optional Scheme callbacks — stored on caller thread, NEVER invoked from C worker threads. */
    SummaSchemeValue on_complete     = summa_make_scheme_unspecified();
    SummaSchemeValue on_error        = summa_make_scheme_unspecified();
    bool             has_on_complete = false;
    bool             has_on_error    = false;

    if (args->length == 3u) {
        const SummaSchemeValue* cb_arg = &args->value[2];
        if (cb_arg->type != SummaSchemeNullType && cb_arg->type != SummaSchemePairType &&
            !(cb_arg->type == SummaSchemeBooleanType && !cb_arg->value.boolean.value)) {
            summa_http_cli_scm__owned_req_free(&owned);
            return summa_make_error("http-client-submit! - callbacks must be an alist");
        }
        SummaSchemeValue cur = *cb_arg;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_cli_scm__entry_val(entry, &tmp);
                if (v && summa_http_cli_scm__key_matches(key, "on-complete")) {
                    if (v->type != SummaSchemeProcedureType || !v->value.procedure) {
                        summa_scheme_value_free(&on_complete);
                        summa_scheme_value_free(&on_error);
                        summa_http_cli_scm__owned_req_free(&owned);
                        return summa_make_error("http-client-submit! - 'on-complete must be a procedure");
                    }
                    summa_scheme_value_free(&on_complete);
                    SummaSchemeError cerr = summa_scheme_value_copy(&on_complete, v);
                    if (cerr.had) {
                        summa_scheme_value_free(&on_error);
                        summa_http_cli_scm__owned_req_free(&owned);
                        return cerr;
                    }
                    has_on_complete = true;
                } else if (v && summa_http_cli_scm__key_matches(key, "on-error")) {
                    if (v->type != SummaSchemeProcedureType || !v->value.procedure) {
                        summa_scheme_value_free(&on_complete);
                        summa_scheme_value_free(&on_error);
                        summa_http_cli_scm__owned_req_free(&owned);
                        return summa_make_error("http-client-submit! - 'on-error must be a procedure");
                    }
                    summa_scheme_value_free(&on_error);
                    SummaSchemeError cerr = summa_scheme_value_copy(&on_error, v);
                    if (cerr.had) {
                        summa_scheme_value_free(&on_complete);
                        summa_http_cli_scm__owned_req_free(&owned);
                        return cerr;
                    }
                    has_on_error = true;
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    SummaHttpCliScmReq* req_entry = calloc(1u, sizeof(*req_entry));
    if (!req_entry) {
        summa_scheme_value_free(&on_complete);
        summa_scheme_value_free(&on_error);
        summa_http_cli_scm__owned_req_free(&owned);
        return summa_make_error("http-client-submit! - out of memory");
    }

    SummaHttpClientRequest creq = summa_http_cli_scm__to_c_req(&owned);

    summa_http_cli_scm__lock();
    SummaHttpClient* c_client = nullptr;
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_CLIENTS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__CLIENTS[i] && SUMMA_HTTP_CLI_SCM__CLIENTS[i]->id == (uint64_t)client_id) {
            c_client = SUMMA_HTTP_CLI_SCM__CLIENTS[i]->c_client;
            break;
        }
    }
    size_t req_slot = SUMMA_HTTP_CLI_SCM_MAX_REQS;
    if (c_client) {
        for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_REQS; ++i) {
            if (!SUMMA_HTTP_CLI_SCM__REQS[i]) {
                req_slot = i;
                break;
            }
        }
    }

    SummaHttpClientRequestHandle* c_handle = nullptr;
    if (c_client && req_slot < SUMMA_HTTP_CLI_SCM_MAX_REQS) {
        /* Submit with nullptr C callbacks so worker threads never touch Scheme objects. */
        c_handle = summa_http_client_submit(c_client, &creq, nullptr, nullptr);
    }

    uint64_t req_id = 0u;
    if (c_handle) {
        req_id                             = SUMMA_HTTP_CLI_SCM__NEXT_REQ_ID++;
        req_entry->id                      = req_id;
        req_entry->client_id               = (uint64_t)client_id;
        req_entry->c_handle                = c_handle;
        req_entry->dial_ctx                = owned.dial_ctx;
        req_entry->dial_ctx_free           = owned.dial_ctx_free;
        owned.dial_ctx                     = nullptr;
        owned.dial_ctx_free                = nullptr;
        req_entry->on_complete             = on_complete;
        req_entry->on_error                = on_error;
        req_entry->has_on_complete         = has_on_complete;
        req_entry->has_on_error            = has_on_error;
        SUMMA_HTTP_CLI_SCM__REQS[req_slot] = req_entry;
    }
    summa_http_cli_scm__unlock();

    /* `summa_http_client_submit` deep-copied all request fields; free temporary owned C strings now. */
    summa_http_cli_scm__owned_req_free(&owned);

    if (!c_handle) {
        summa_scheme_value_free(&on_complete);
        summa_scheme_value_free(&on_error);
        free(req_entry);
        if (!c_client)
            return summa_make_error("http-client-submit! - client handle is closed or invalid");
        if (req_slot == SUMMA_HTTP_CLI_SCM_MAX_REQS)
            return summa_make_error("http-client-submit! - too many in-flight requests");
        return summa_make_error("http-client-submit! - failed enqueueing request");
    }

    *out = summa_scheme_pair_make(summa_make_scheme_symbol("%summa-http-client-req"),
                                  summa_make_scheme_integer((int64_t)req_id));
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_client_wait(const SummaSchemeEnvironment env,
                                                               const SummaList              args,
                                                               [[maybe_unused]] void*       userdata,
                                                               SummaSchemeValue*            out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-client-wait! - expects 1 request handle argument");

    int64_t req_id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-client-req");
    if (req_id <= 0)
        return summa_make_error("http-client-wait! - invalid request handle");

    /* Detach entry under lock so blocking wait happens unlocked. */
    SummaHttpCliScmReq* entry = nullptr;
    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_REQS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__REQS[i] && SUMMA_HTTP_CLI_SCM__REQS[i]->id == (uint64_t)req_id) {
            entry                       = SUMMA_HTTP_CLI_SCM__REQS[i];
            SUMMA_HTTP_CLI_SCM__REQS[i] = nullptr;
            break;
        }
    }
    summa_http_cli_scm__unlock();

    if (!entry)
        return summa_make_error("http-client-wait! - unknown or already completed request handle");

    SummaHttpClientResponse c_resp;
    summa_http_client_response_init(&c_resp);
    SummaHttpClientError err = summa_http_client_wait(entry->c_handle, &c_resp);
    summa_http_client_handle_destroy(entry->c_handle);
    entry->c_handle = nullptr;

    SummaSchemeError scm_err = summa_success();

    if (err == SUMMA_HTTP_CLIENT_OK) {
        SummaSchemeValue resp_val =
            summa_http_cli_scm__resp_to_scheme(&c_resp, false, summa_make_scheme_unspecified());
        summa_http_client_response_free(&c_resp);

        if (entry->has_on_complete && entry->on_complete.type == SummaSchemeProcedureType &&
            entry->on_complete.value.procedure) {
            SummaSchemeValue arg_arr[1] = {resp_val};
            SummaList_t      call_args  = {.value = arg_arr, .length = 1u, .capacity = 1u};
            SummaSchemeValue cb_res     = summa_make_scheme_unspecified();
            scm_err = summa_scheme_call_procedure(env, entry->on_complete.value.procedure, &call_args, &cb_res);
            summa_scheme_value_free(&cb_res);
        }

        if (scm_err.had) {
            summa_scheme_value_free(&resp_val);
        } else {
            *out = resp_val;
        }
    } else {
        char msg[320];
        snprintf(msg,
                 sizeof(msg),
                 "%s",
                 c_resp.error_message[0] ? c_resp.error_message : summa_http_client_error_name(err));
        summa_http_client_response_free(&c_resp);

        if (entry->has_on_error && entry->on_error.type == SummaSchemeProcedureType &&
            entry->on_error.value.procedure) {
            SummaSchemeProcedure proc      = entry->on_error.value.procedure;
            bool                 wants_one = (!proc->rest_param && proc->bindings && proc->bindings->length == 1u);
            SummaSchemeValue     cb_res    = summa_make_scheme_unspecified();
            if (wants_one) {
                SummaSchemeValue arg_arr[1] = {summa_make_scheme_string(msg)};
                SummaList_t      call_args  = {.value = arg_arr, .length = 1u, .capacity = 1u};
                scm_err                     = summa_scheme_call_procedure(env, proc, &call_args, &cb_res);
                summa_scheme_value_free(&arg_arr[0]);
            } else {
                SummaSchemeValue arg_arr[2] = {
                    summa_make_scheme_symbol(summa_http_cli_scm__err_symbol(err)),
                    summa_make_scheme_string(msg),
                };
                SummaList_t call_args = {.value = arg_arr, .length = 2u, .capacity = 2u};
                scm_err               = summa_scheme_call_procedure(env, proc, &call_args, &cb_res);
                summa_scheme_value_free(&arg_arr[0]);
                summa_scheme_value_free(&arg_arr[1]);
            }
            if (scm_err.had) {
                summa_scheme_value_free(&cb_res);
            } else {
                *out = cb_res;
            }
        } else {
            snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-client-wait! - %s", msg);
            scm_err = summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
        }
    }

    summa_scheme_value_free(&entry->on_complete);
    summa_scheme_value_free(&entry->on_error);
    if (entry->dial_ctx && entry->dial_ctx_free)
        entry->dial_ctx_free(entry->dial_ctx);
    free(entry);
    return scm_err;
}

/* Lets a caller that must not block (an editor, a game loop) poll before http-client-wait!. */
static SummaSchemeError summa_http_cli_scm__native_client_ready([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-client-ready? - expects 1 request handle argument");

    const int64_t req_id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-client-req");
    if (req_id <= 0)
        return summa_make_error("http-client-ready? - invalid request handle");

    bool found = false;
    bool done  = false;
    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_REQS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__REQS[i] && SUMMA_HTTP_CLI_SCM__REQS[i]->id == (uint64_t)req_id) {
            found = true;
            done  = summa_http_client_done(SUMMA_HTTP_CLI_SCM__REQS[i]->c_handle);
            break;
        }
    }
    summa_http_cli_scm__unlock();

    if (!found)
        return summa_make_error("http-client-ready? - unknown or already completed request handle");
    *out = summa_make_scheme_boolean(done);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_client_cancel([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 [[maybe_unused]] void* userdata,
                                                                 SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-client-cancel! - expects 1 request handle argument");

    int64_t req_id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-client-req");
    if (req_id <= 0) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    bool ok = false;
    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_REQS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__REQS[i] && SUMMA_HTTP_CLI_SCM__REQS[i]->id == (uint64_t)req_id) {
            ok = summa_http_client_cancel(SUMMA_HTTP_CLI_SCM__REQS[i]->c_handle);
            break;
        }
    }
    summa_http_cli_scm__unlock();

    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_client_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-client-stats - expects 1 client handle argument");

    int64_t client_id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-client");
    if (client_id <= 0)
        return summa_make_error("http-client-stats - invalid client handle");

    SummaHttpClientStats st    = {0};
    bool                 found = false;
    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_CLIENTS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__CLIENTS[i] && SUMMA_HTTP_CLI_SCM__CLIENTS[i]->id == (uint64_t)client_id) {
            st    = summa_http_client_stats(SUMMA_HTTP_CLI_SCM__CLIENTS[i]->c_client);
            found = true;
            break;
        }
    }
    summa_http_cli_scm__unlock();

    if (!found)
        return summa_make_error("http-client-stats - client handle is closed or invalid");

    SummaSchemeValue items[6] = {
        summa_http_cli_scm__make_assoc("active", summa_make_scheme_integer((int64_t)st.active)),
        summa_http_cli_scm__make_assoc("pooled-conns", summa_make_scheme_integer((int64_t)st.pooled_conns)),
        summa_http_cli_scm__make_assoc("completed", summa_make_scheme_integer((int64_t)st.completed)),
        summa_http_cli_scm__make_assoc("failed", summa_make_scheme_integer((int64_t)st.failed)),
        summa_http_cli_scm__make_assoc("bytes-rx", summa_make_scheme_integer((int64_t)st.bytes_rx)),
        summa_http_cli_scm__make_assoc("bytes-tx", summa_make_scheme_integer((int64_t)st.bytes_tx)),
    };
    *out = summa_scheme_list_from_array(items, 6u);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_client_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-client-close! - expects 1 client handle argument");

    int64_t client_id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-client");
    if (client_id <= 0)
        return summa_make_error("http-client-close! - invalid client handle");

    SummaHttpCliScmClient* target = nullptr;
    SummaHttpCliScmReq*    orphans[SUMMA_HTTP_CLI_SCM_MAX_REQS];
    size_t                 orphan_count = 0u;

    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_CLIENTS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__CLIENTS[i] && SUMMA_HTTP_CLI_SCM__CLIENTS[i]->id == (uint64_t)client_id) {
            target                         = SUMMA_HTTP_CLI_SCM__CLIENTS[i];
            SUMMA_HTTP_CLI_SCM__CLIENTS[i] = nullptr;
            break;
        }
    }
    if (target) {
        for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_REQS; ++i) {
            if (SUMMA_HTTP_CLI_SCM__REQS[i] && SUMMA_HTTP_CLI_SCM__REQS[i]->client_id == (uint64_t)client_id) {
                orphans[orphan_count++]     = SUMMA_HTTP_CLI_SCM__REQS[i];
                SUMMA_HTTP_CLI_SCM__REQS[i] = nullptr;
            }
        }
    }
    summa_http_cli_scm__unlock();

    if (target) {
        for (size_t i = 0u; i < orphan_count; ++i)
            summa_http_client_cancel(orphans[i]->c_handle);
        summa_http_client_destroy(target->c_client);
        for (size_t i = 0u; i < orphan_count; ++i) {
            summa_http_client_handle_destroy(orphans[i]->c_handle);
            if (orphans[i]->dial_ctx && orphans[i]->dial_ctx_free)
                orphans[i]->dial_ctx_free(orphans[i]->dial_ctx);
            summa_scheme_value_free(&orphans[i]->on_complete);
            summa_scheme_value_free(&orphans[i]->on_error);
            free(orphans[i]);
        }
        if (target->dial_ctx && target->dial_ctx_free)
            target->dial_ctx_free(target->dial_ctx);
        free(target);
    }

    *out = summa_make_scheme_boolean(target != nullptr);
    return summa_success();
}

/* ── Streaming SSE Client Primitive ───────────────────────────────────────── */

typedef struct SummaHttpCliScmSseCtx {
    SummaSchemeEnvironment env;
    SummaSchemeProcedure   on_event;
    uint64_t               event_count;
    bool                   stopped_by_cb;
    bool                   had_cb_err;
    char                   cb_err[384];
} SummaHttpCliScmSseCtx;

static bool summa_http_cli_scm__sse_on_event(const SummaHttpSseEvent* ev, void* raw) {
    SummaHttpCliScmSseCtx* ctx = raw;
    if (!ctx || !ctx->on_event)
        return false;

    SummaSchemeValue ev_str = {
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(ev->event ? ev->event : "message", ev->event_len),
    };
    SummaSchemeValue data_str = {
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(ev->data ? ev->data : "", ev->data_len),
    };
    SummaSchemeValue id_str = {
        .type = SummaSchemeStringType,
        .value.string.value =
            summa_scheme_string_make_n(ev->last_event_id ? ev->last_event_id : "", ev->last_event_id_len),
    };
    SummaSchemeValue retry_val =
        (ev->retry_ms >= 0) ? summa_make_scheme_integer(ev->retry_ms) : summa_make_scheme_boolean(false);

    SummaSchemeValue fields[4] = {
        summa_http_cli_scm__make_assoc("event", ev_str),
        summa_http_cli_scm__make_assoc("data", data_str),
        summa_http_cli_scm__make_assoc("id", id_str),
        summa_http_cli_scm__make_assoc("retry", retry_val),
    };
    SummaSchemeValue ev_alist   = summa_scheme_list_from_array(fields, 4u);
    SummaSchemeValue arg_arr[1] = {ev_alist};
    SummaList_t      call_args  = {.value = arg_arr, .length = 1u, .capacity = 1u};
    SummaSchemeValue res        = summa_make_scheme_unspecified();

    ctx->event_count++;
    SummaSchemeError err = summa_scheme_call_procedure(ctx->env, ctx->on_event, &call_args, &res);
    summa_scheme_value_free(&ev_alist);

    if (err.had) {
        ctx->had_cb_err = true;
        snprintf(ctx->cb_err,
                 sizeof(ctx->cb_err),
                 "http-sse-subscribe - callback error: %.300s",
                 err.message ? err.message : "unknown error");
        summa_scheme_value_free(&res);
        return false;
    }

    bool keep_going = summa_scheme_truthy(&res);
    summa_scheme_value_free(&res);
    if (!keep_going) {
        ctx->stopped_by_cb = true;
        return false;
    }
    return true;
}

static SummaSchemeError summa_http_cli_scm__native_sse_subscribe(const SummaSchemeEnvironment env,
                                                                 const SummaList              args,
                                                                 [[maybe_unused]] void*       userdata,
                                                                 SummaSchemeValue*            out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("http-sse-subscribe - expects (url opts on-event) or (url on-event)");
    }

    const SummaSchemeValue* opts_val = (args->length == 3u) ? &args->value[1] : nullptr;
    const SummaSchemeValue* cb_val   = (args->length == 3u) ? &args->value[2] : &args->value[1];

    if (cb_val->type != SummaSchemeProcedureType || !cb_val->value.procedure)
        return summa_make_error("http-sse-subscribe - on-event must be a procedure");

    SummaHttpHeader* headers            = nullptr;
    size_t           header_count       = 0u;
    size_t           header_cap         = 0u;
    char*            last_event_id      = nullptr;
    int              max_reconnects     = 0;
    int              connect_timeout_ms = 0;
    int              read_timeout_ms    = 0;
    int64_t          default_retry_ms   = 0;
    SummaHttpDialFn  dial_fn            = nullptr;
    void*            dial_ctx           = nullptr;
    void (*dial_ctx_free)(void*)        = nullptr;
    bool has_tls_opt                    = false;

    if (opts_val && opts_val->type != SummaSchemeNullType &&
        !(opts_val->type == SummaSchemeBooleanType && !opts_val->value.boolean.value)) {
        if (opts_val->type != SummaSchemePairType)
            return summa_make_error("http-sse-subscribe - opts must be an alist, '(), or #f");

        SummaSchemeValue cur = *opts_val;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_cli_scm__entry_val(entry, &tmp);
                int64_t                 iv  = 0;
                if (summa_http_cli_scm__key_matches(key, "headers")) {
                    if (!summa_http_cli_scm__extract_headers_from_entry(entry, &headers, &header_count, &header_cap)) {
                        for (size_t i = 0u; i < header_count; ++i) {
                            free(headers[i].name);
                            free(headers[i].value);
                        }
                        free(headers);
                        free(last_event_id);
                        if (dial_ctx && dial_ctx_free)
                            dial_ctx_free(dial_ctx);
                        return summa_make_error("http-sse-subscribe - out of memory");
                    }
                } else if (v && summa_http_cli_scm__key_matches(key, "last-event-id")) {
                    if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                        free(last_event_id);
                        last_event_id = summa_http_cli_scm__strdup(v->value.string.value->value);
                    }
                } else if (v && summa_http_cli_scm__key_matches(key, "max-reconnects")) {
                    if (summa_scheme_number_to_i64(v, &iv))
                        max_reconnects = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "connect-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        connect_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "read-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv >= 0)
                        read_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "default-retry-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        default_retry_ms = iv;
                } else if (summa_http_cli_scm__key_matches(key, "tls")) {
                    SummaSchemeValue tls_val   = summa_http_cli_scm__extract_alist_from_entry(entry);
                    char             terr[256] = {0};
                    if (dial_ctx && dial_ctx_free)
                        dial_ctx_free(dial_ctx);
                    dial_fn       = nullptr;
                    dial_ctx      = nullptr;
                    dial_ctx_free = nullptr;
                    has_tls_opt   = true;
                    if (!summa_http_cli_scm__resolve_tls_opt(
                            &tls_val, &dial_fn, &dial_ctx, &dial_ctx_free, terr, sizeof(terr))) {
                        for (size_t i = 0u; i < header_count; ++i) {
                            free(headers[i].name);
                            free(headers[i].value);
                        }
                        free(headers);
                        free(last_event_id);
                        snprintf(
                            SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-sse-subscribe - %s", terr);
                        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
                    }
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    char* url_copy = summa_http_cli_scm__strdup(args->value[0].value.string.value->value);
    if (!url_copy) {
        for (size_t i = 0u; i < header_count; ++i) {
            free(headers[i].name);
            free(headers[i].value);
        }
        free(headers);
        free(last_event_id);
        if (dial_ctx && dial_ctx_free)
            dial_ctx_free(dial_ctx);
        return summa_make_error("http-sse-subscribe - out of memory");
    }
    if (!has_tls_opt && summa_http_cli_scm__url_is_tls(url_copy)) {
        SummaHttpClientSchemeTlsHookFn hook = summa_http_cli_scm__get_tls_hook();
        if (hook) {
            char terr[256] = {0};
            if (!hook(nullptr, &dial_fn, &dial_ctx, &dial_ctx_free, terr, sizeof(terr))) {
                free(url_copy);
                for (size_t i = 0u; i < header_count; ++i) {
                    free(headers[i].name);
                    free(headers[i].value);
                }
                free(headers);
                free(last_event_id);
                snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "http-sse-subscribe - %s", terr);
                return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
            }
        }
    }

    SummaHttpCliScmSseCtx ctx = {
        .env           = env,
        .on_event      = cb_val->value.procedure,
        .event_count   = 0u,
        .stopped_by_cb = false,
        .had_cb_err    = false,
        .cb_err        = {0},
    };

    SummaHttpClientSseConfig scfg = {
        .url                = url_copy,
        .headers            = headers,
        .header_count       = header_count,
        .last_event_id      = last_event_id,
        .connect_timeout_ms = connect_timeout_ms,
        .read_timeout_ms    = read_timeout_ms,
        .max_reconnects     = max_reconnects,
        .default_retry_ms   = default_retry_ms,
        .dial_fn            = dial_fn,
        .dial_ctx           = dial_ctx,
        .on_event           = summa_http_cli_scm__sse_on_event,
        .userdata           = &ctx,
    };

    SummaHttpClientError err = summa_http_client_sse_connect(&scfg);

    if (dial_ctx && dial_ctx_free)
        dial_ctx_free(dial_ctx);
    free(url_copy);
    for (size_t i = 0u; i < header_count; ++i) {
        free(headers[i].name);
        free(headers[i].value);
    }
    free(headers);
    free(last_event_id);

    if (ctx.had_cb_err) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "%s", ctx.cb_err);
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }
    if (err != SUMMA_HTTP_CLIENT_OK && !ctx.stopped_by_cb) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "http-sse-subscribe - %s",
                 summa_http_client_error_name(err));
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaSchemeValue items[2] = {
        summa_http_cli_scm__make_assoc("events", summa_make_scheme_integer((int64_t)ctx.event_count)),
        summa_http_cli_scm__make_assoc("reason",
                                       summa_make_scheme_symbol(ctx.stopped_by_cb ? "callback-stop" : "closed")),
    };
    *out = summa_scheme_list_from_array(items, 2u);
    return summa_success();
}

/* ── WebSocket Client Primitives ──────────────────────────────────────────── */

static SummaSchemeError summa_http_cli_scm__native_ws_connect([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("ws-connect - expects (url [opts])");
    }

    SummaHttpClientWsConfig wcfg         = summa_http_client_ws_config_default();
    SummaHttpHeader*        headers      = nullptr;
    size_t                  header_count = 0u;
    size_t                  header_cap   = 0u;
    char*                   protos[16]   = {nullptr};
    size_t                  proto_count  = 0u;
    void*                   dial_ctx     = nullptr;
    void (*dial_ctx_free)(void*)         = nullptr;
    bool has_tls_opt                     = false;

    if (args->length == 2u) {
        const SummaSchemeValue* opts = &args->value[1];
        if (opts->type != SummaSchemeNullType && opts->type != SummaSchemePairType &&
            !(opts->type == SummaSchemeBooleanType && !opts->value.boolean.value)) {
            return summa_make_error("ws-connect - opts must be an alist");
        }
        SummaSchemeValue cur = *opts;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_cli_scm__entry_val(entry, &tmp);
                int64_t                 iv  = 0;

                if (summa_http_cli_scm__key_matches(key, "headers")) {
                    if (!summa_http_cli_scm__extract_headers_from_entry(entry, &headers, &header_count, &header_cap)) {
                        for (size_t i = 0u; i < header_count; ++i) {
                            free(headers[i].name);
                            free(headers[i].value);
                        }
                        free(headers);
                        for (size_t i = 0u; i < proto_count; ++i)
                            free(protos[i]);
                        if (dial_ctx && dial_ctx_free)
                            dial_ctx_free(dial_ctx);
                        return summa_make_error("ws-connect - out of memory");
                    }
                } else if (summa_http_cli_scm__key_matches(key, "protocols")) {
                    SummaSchemeValue pc = entry->value.pair->cdr;
                    if (pc.type == SummaSchemePairType && pc.value.pair &&
                        pc.value.pair->cdr.type == SummaSchemeNullType &&
                        (pc.value.pair->car.type == SummaSchemeNullType ||
                         pc.value.pair->car.type == SummaSchemePairType)) {
                        pc = pc.value.pair->car;
                    }
                    while (pc.type == SummaSchemePairType && pc.value.pair && proto_count < 16u) {
                        const SummaSchemeValue* item = &pc.value.pair->car;
                        if (item->type == SummaSchemeStringType && item->value.string.value &&
                            item->value.string.value->value) {
                            char* cp = summa_http_cli_scm__strdup(item->value.string.value->value);
                            if (cp)
                                protos[proto_count++] = cp;
                        }
                        pc = pc.value.pair->cdr;
                    }
                } else if (v && summa_http_cli_scm__key_matches(key, "connect-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        wcfg.connect_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "read-timeout-ms")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        wcfg.read_timeout_ms = (int)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "max-frame-bytes")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        wcfg.max_frame_bytes = (size_t)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "max-message-bytes")) {
                    if (summa_scheme_number_to_i64(v, &iv) && iv > 0)
                        wcfg.max_message_bytes = (size_t)iv;
                } else if (v && summa_http_cli_scm__key_matches(key, "auto-pong?")) {
                    wcfg.disable_auto_pong = !summa_scheme_truthy(v);
                } else if (summa_http_cli_scm__key_matches(key, "tls")) {
                    SummaSchemeValue tls_val   = summa_http_cli_scm__extract_alist_from_entry(entry);
                    char             terr[256] = {0};
                    if (dial_ctx && dial_ctx_free)
                        dial_ctx_free(dial_ctx);
                    wcfg.dial_fn  = nullptr;
                    wcfg.dial_ctx = nullptr;
                    dial_ctx      = nullptr;
                    dial_ctx_free = nullptr;
                    has_tls_opt   = true;
                    if (!summa_http_cli_scm__resolve_tls_opt(
                            &tls_val, &wcfg.dial_fn, &dial_ctx, &dial_ctx_free, terr, sizeof(terr))) {
                        for (size_t i = 0u; i < header_count; ++i) {
                            free(headers[i].name);
                            free(headers[i].value);
                        }
                        free(headers);
                        for (size_t i = 0u; i < proto_count; ++i)
                            free(protos[i]);
                        snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "ws-connect - %s", terr);
                        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
                    }
                    wcfg.dial_ctx = dial_ctx;
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    const char* proto_ptrs[16];
    for (size_t i = 0u; i < proto_count; ++i)
        proto_ptrs[i] = protos[i];

    char* url_copy = summa_http_cli_scm__strdup(args->value[0].value.string.value->value);
    if (url_copy && !has_tls_opt && summa_http_cli_scm__url_is_tls(url_copy)) {
        SummaHttpClientSchemeTlsHookFn hook = summa_http_cli_scm__get_tls_hook();
        if (hook) {
            char terr[256] = {0};
            if (!hook(nullptr, &wcfg.dial_fn, &dial_ctx, &dial_ctx_free, terr, sizeof(terr))) {
                free(url_copy);
                for (size_t i = 0u; i < header_count; ++i) {
                    free(headers[i].name);
                    free(headers[i].value);
                }
                free(headers);
                for (size_t i = 0u; i < proto_count; ++i)
                    free(protos[i]);
                snprintf(SUMMA_HTTP_CLI_SCM__ERR, sizeof(SUMMA_HTTP_CLI_SCM__ERR), "ws-connect - %s", terr);
                return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
            }
            wcfg.dial_ctx = dial_ctx;
        }
    }
    wcfg.url            = url_copy;
    wcfg.headers        = headers;
    wcfg.header_count   = header_count;
    wcfg.protocols      = proto_count > 0u ? proto_ptrs : nullptr;
    wcfg.protocol_count = proto_count;

    SummaHttpClientWs*   ws  = nullptr;
    SummaHttpClientError err = url_copy ? summa_http_client_ws_connect(&wcfg, &ws) : SUMMA_HTTP_CLIENT_ERR_MEM;

    if (dial_ctx && dial_ctx_free)
        dial_ctx_free(dial_ctx);
    free(url_copy);
    for (size_t i = 0u; i < header_count; ++i) {
        free(headers[i].name);
        free(headers[i].value);
    }
    free(headers);
    for (size_t i = 0u; i < proto_count; ++i)
        free(protos[i]);

    if (err != SUMMA_HTTP_CLIENT_OK || !ws) {
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "ws-connect - %s",
                 summa_http_client_error_name(err));
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    SummaHttpCliScmWs* entry = calloc(1u, sizeof(*entry));
    if (!entry) {
        summa_http_client_ws_destroy(ws);
        return summa_make_error("ws-connect - out of memory");
    }
    entry->c_ws = ws;

    summa_http_cli_scm__lock();
    size_t slot = SUMMA_HTTP_CLI_SCM_MAX_WS;
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_WS; ++i) {
        if (!SUMMA_HTTP_CLI_SCM__WS[i]) {
            slot = i;
            break;
        }
    }
    if (slot == SUMMA_HTTP_CLI_SCM_MAX_WS) {
        summa_http_cli_scm__unlock();
        summa_http_client_ws_destroy(ws);
        free(entry);
        return summa_make_error("ws-connect - too many open WebSocket client sessions");
    }
    entry->id                    = SUMMA_HTTP_CLI_SCM__NEXT_WS_ID++;
    SUMMA_HTTP_CLI_SCM__WS[slot] = entry;
    uint64_t id                  = entry->id;
    summa_http_cli_scm__unlock();

    *out = summa_scheme_pair_make(summa_make_scheme_symbol("%summa-http-ws-client"),
                                  summa_make_scheme_integer((int64_t)id));
    return summa_success();
}

static SummaHttpClientWs* summa_http_cli_scm__lookup_ws(const SummaSchemeValue* handle_val) {
    int64_t id = summa_http_cli_scm__parse_handle_id(handle_val, "%summa-http-ws-client");
    if (id <= 0)
        return nullptr;
    SummaHttpClientWs* found = nullptr;
    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_WS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__WS[i] && SUMMA_HTTP_CLI_SCM__WS[i]->id == (uint64_t)id) {
            found = SUMMA_HTTP_CLI_SCM__WS[i]->c_ws;
            break;
        }
    }
    summa_http_cli_scm__unlock();
    return found;
}

static SummaSchemeError summa_http_cli_scm__native_ws_send_text([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("ws-client-send-text! - expects (ws text-string)");
    }
    SummaHttpClientWs* ws = summa_http_cli_scm__lookup_ws(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString s  = args->value[1].value.string.value;
    bool        ok = summa_http_client_ws_send_text(ws, s->value ? s->value : "", s->length);
    *out           = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_ws_send_binary([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  [[maybe_unused]] void* userdata,
                                                                  SummaSchemeValue*      out) {
    if (!args || args->length != 2u)
        return summa_make_error("ws-client-send-binary! - expects (ws bytevector-or-string)");

    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (args->value[1].type == SummaSchemeBytevectorType && args->value[1].value.bytevector.value) {
        data = args->value[1].value.bytevector.value->data;
        len  = args->value[1].value.bytevector.value->length;
    } else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
        data = (const uint8_t*)args->value[1].value.string.value->value;
        len  = args->value[1].value.string.value->length;
    } else {
        return summa_make_error("ws-client-send-binary! - payload must be a bytevector or string");
    }

    SummaHttpClientWs* ws = summa_http_cli_scm__lookup_ws(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(summa_http_client_ws_send_binary(ws, data, len));
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_ws_ping([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("ws-client-ping! - expects (ws [data])");

    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (args->length == 2u) {
        if (args->value[1].type == SummaSchemeBytevectorType && args->value[1].value.bytevector.value) {
            data = args->value[1].value.bytevector.value->data;
            len  = args->value[1].value.bytevector.value->length;
        } else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
            data = (const uint8_t*)args->value[1].value.string.value->value;
            len  = args->value[1].value.string.value->length;
        } else {
            return summa_make_error("ws-client-ping! - data must be a bytevector or string");
        }
    }

    SummaHttpClientWs* ws = summa_http_cli_scm__lookup_ws(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(summa_http_client_ws_send_ping(ws, data, len));
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_ws_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ws-client-open? - expects (ws)");
    SummaHttpClientWs* ws = summa_http_cli_scm__lookup_ws(&args->value[0]);
    *out                  = summa_make_scheme_boolean(ws != nullptr && summa_http_client_ws_is_open(ws));
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_ws_protocol([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ws-client-protocol - expects (ws)");
    SummaHttpClientWs* ws    = summa_http_cli_scm__lookup_ws(&args->value[0]);
    const char*        proto = ws ? summa_http_client_ws_protocol(ws) : nullptr;
    *out                     = proto ? summa_make_scheme_string(proto) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_ws_recv([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("ws-client-recv - expects (ws [timeout-ms])");

    int timeout_ms = 0;
    if (args->length == 2u) {
        int64_t tv = 0;
        if (!summa_scheme_number_to_i64(&args->value[1], &tv) || tv < 0)
            return summa_make_error("ws-client-recv - timeout-ms must be a non-negative integer");
        timeout_ms = (int)tv;
    }

    SummaHttpClientWs* ws = summa_http_cli_scm__lookup_ws(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaHttpClientWsMessage msg = {0};
    SummaHttpClientError     err = summa_http_client_ws_recv(ws, timeout_ms, &msg);
    if (err == SUMMA_HTTP_CLIENT_ERR_TIMEOUT || err == SUMMA_HTTP_CLIENT_ERR_IO ||
        err == SUMMA_HTTP_CLIENT_ERR_CANCELLED) {
        summa_http_client_ws_message_free(&msg);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (err != SUMMA_HTTP_CLIENT_OK) {
        summa_http_client_ws_message_free(&msg);
        snprintf(SUMMA_HTTP_CLI_SCM__ERR,
                 sizeof(SUMMA_HTTP_CLI_SCM__ERR),
                 "ws-client-recv - %s",
                 summa_http_client_error_name(err));
        return summa_make_error(SUMMA_HTTP_CLI_SCM__ERR);
    }

    const char*      kind_sym = "text";
    SummaSchemeValue data_val = summa_make_scheme_boolean(false);
    SummaSchemeValue code_val = summa_make_scheme_boolean(false);

    switch (msg.kind) {
    case SUMMA_HTTP_WS_EVENT_TEXT:
        kind_sym = "text";
        data_val = (SummaSchemeValue){
            .type               = SummaSchemeStringType,
            .value.string.value = summa_scheme_string_make_n(msg.data ? (const char*)msg.data : "", msg.len),
        };
        break;
    case SUMMA_HTTP_WS_EVENT_BINARY:
        kind_sym = "binary";
        data_val = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(msg.data, msg.len));
        break;
    case SUMMA_HTTP_WS_EVENT_PING:
        kind_sym = "ping";
        data_val = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(msg.data, msg.len));
        break;
    case SUMMA_HTTP_WS_EVENT_PONG:
        kind_sym = "pong";
        data_val = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(msg.data, msg.len));
        break;
    case SUMMA_HTTP_WS_EVENT_CLOSE:
        kind_sym = "close";
        data_val = (SummaSchemeValue){
            .type               = SummaSchemeStringType,
            .value.string.value = summa_scheme_string_make_n(msg.data ? (const char*)msg.data : "", msg.len),
        };
        code_val = summa_make_scheme_integer((int64_t)msg.close_code);
        break;
    default:
        break;
    }

    summa_http_client_ws_message_free(&msg);

    SummaSchemeValue items[3] = {
        summa_http_cli_scm__make_assoc("kind", summa_make_scheme_symbol(kind_sym)),
        summa_http_cli_scm__make_assoc("data", data_val),
        summa_http_cli_scm__make_assoc("code", code_val),
    };
    *out = summa_scheme_list_from_array(items, 3u);
    return summa_success();
}

static SummaSchemeError summa_http_cli_scm__native_ws_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 3u)
        return summa_make_error("ws-client-close! - expects (ws [code [reason]])");

    uint16_t    code   = SUMMA_HTTP_WS_CLOSE_NORMAL;
    const char* reason = "";
    if (args->length >= 2u) {
        int64_t c = 1000;
        if (!summa_scheme_number_to_i64(&args->value[1], &c) || c < 0 || c > 65535)
            return summa_make_error("ws-client-close! - invalid close code");
        code = (uint16_t)c;
    }
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeStringType || !args->value[2].value.string.value)
            return summa_make_error("ws-client-close! - reason must be a string");
        reason = args->value[2].value.string.value->value ? args->value[2].value.string.value->value : "";
    }

    int64_t id = summa_http_cli_scm__parse_handle_id(&args->value[0], "%summa-http-ws-client");
    if (id <= 0) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaHttpCliScmWs* target = nullptr;
    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_WS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__WS[i] && SUMMA_HTTP_CLI_SCM__WS[i]->id == (uint64_t)id) {
            target                    = SUMMA_HTTP_CLI_SCM__WS[i];
            SUMMA_HTTP_CLI_SCM__WS[i] = nullptr;
            break;
        }
    }
    summa_http_cli_scm__unlock();

    if (target) {
        if (summa_http_client_ws_is_open(target->c_ws))
            (void)summa_http_client_ws_close(target->c_ws, code, reason);
        summa_http_client_ws_destroy(target->c_ws);
        free(target);
    }

    *out = summa_make_scheme_boolean(target != nullptr);
    return summa_success();
}

/* ── Scheme Prelude (Split for -Woverlength-strings Compliance) ───────────── */

static const char* const SUMMA_HTTP_CLIENT_SCHEME_PRELUDES[] = {
    "(define (summa-http-cli-assoc-ref alist key default)\n"
    "  (let ((p (assq key alist)))\n"
    "    (if p (cdr p) default)))\n"
    "\n"
    "(define (http-response-status resp)\n"
    "  (summa-http-cli-assoc-ref resp 'status 0))\n"
    "\n"
    "(define (http-response-reason resp)\n"
    "  (summa-http-cli-assoc-ref resp 'reason \"\"))\n"
    "\n"
    "(define (http-response-version resp)\n"
    "  (summa-http-cli-assoc-ref resp 'version \"HTTP/1.1\"))\n"
    "\n"
    "(define (http-response-headers resp)\n"
    "  (summa-http-cli-assoc-ref resp 'headers '()))\n"
    "\n"
    "(define (http-response-header resp name)\n"
    "  (let loop ((hs (http-response-headers resp)))\n"
    "    (if (null? hs)\n"
    "        #f\n"
    "        (if (string-ci=? (caar hs) name)\n"
    "            (cdar hs)\n"
    "            (loop (cdr hs))))))\n",

    "(define (http-response-body resp)\n"
    "  (summa-http-cli-assoc-ref resp 'body \"\"))\n"
    "\n"
    "(define (http-response-effective-url resp)\n"
    "  (summa-http-cli-assoc-ref resp 'effective-url \"\"))\n"
    "\n"
    "(define (http-response-redirect-count resp)\n"
    "  (summa-http-cli-assoc-ref resp 'redirect-count 0))\n"
    "\n"
    "(define (http-response-data resp)\n"
    "  (summa-http-cli-assoc-ref resp 'json #f))\n",
};

/* ── Public Registration & Shutdown ───────────────────────────────────────── */

bool summa_http_client_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-fetch", summa_http_cli_scm__native_fetch},
        {"http-get", summa_http_cli_scm__native_get},
        {"http-head", summa_http_cli_scm__native_head},
        {"http-post", summa_http_cli_scm__native_post},
        {"http-put", summa_http_cli_scm__native_put},
        {"http-delete", summa_http_cli_scm__native_delete},
        {"http-query", summa_http_cli_scm__native_query},
        {"http-get-json", summa_http_cli_scm__native_get_json},
        {"http-post-json", summa_http_cli_scm__native_post_json},
        {"http-query-json", summa_http_cli_scm__native_query_json},
        {"http-post-form", summa_http_cli_scm__native_post_form},
        {"http-download", summa_http_cli_scm__native_download},
        {"make-http-client", summa_http_cli_scm__native_make_client},
        {"http-client-submit!", summa_http_cli_scm__native_client_submit},
        {"http-client-ready?", summa_http_cli_scm__native_client_ready},
        {"http-client-wait!", summa_http_cli_scm__native_client_wait},
        {"http-client-cancel!", summa_http_cli_scm__native_client_cancel},
        {"http-client-stats", summa_http_cli_scm__native_client_stats},
        {"http-client-close!", summa_http_cli_scm__native_client_close},
        {"http-sse-subscribe", summa_http_cli_scm__native_sse_subscribe},
        {"ws-connect", summa_http_cli_scm__native_ws_connect},
        {"ws-client-send-text!", summa_http_cli_scm__native_ws_send_text},
        {"ws-client-send-binary!", summa_http_cli_scm__native_ws_send_binary},
        {"ws-client-ping!", summa_http_cli_scm__native_ws_ping},
        {"ws-client-open?", summa_http_cli_scm__native_ws_open},
        {"ws-client-protocol", summa_http_cli_scm__native_ws_protocol},
        {"ws-client-recv", summa_http_cli_scm__native_ws_recv},
        {"ws-client-close!", summa_http_cli_scm__native_ws_close},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_CLIENT_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_CLIENT_SCHEME_PRELUDES[0]);
         ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_CLIENT_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

void summa_http_client_scheme_shutdown_all(void) {
    SummaHttpCliScmReq*    reqs[SUMMA_HTTP_CLI_SCM_MAX_REQS];
    size_t                 req_count = 0u;
    SummaHttpCliScmClient* clients[SUMMA_HTTP_CLI_SCM_MAX_CLIENTS];
    size_t                 client_count = 0u;
    SummaHttpCliScmWs*     wss[SUMMA_HTTP_CLI_SCM_MAX_WS];
    size_t                 ws_count = 0u;

    summa_http_cli_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_REQS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__REQS[i]) {
            reqs[req_count++]           = SUMMA_HTTP_CLI_SCM__REQS[i];
            SUMMA_HTTP_CLI_SCM__REQS[i] = nullptr;
        }
    }
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_CLIENTS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__CLIENTS[i]) {
            clients[client_count++]        = SUMMA_HTTP_CLI_SCM__CLIENTS[i];
            SUMMA_HTTP_CLI_SCM__CLIENTS[i] = nullptr;
        }
    }
    for (size_t i = 0u; i < SUMMA_HTTP_CLI_SCM_MAX_WS; ++i) {
        if (SUMMA_HTTP_CLI_SCM__WS[i]) {
            wss[ws_count++]           = SUMMA_HTTP_CLI_SCM__WS[i];
            SUMMA_HTTP_CLI_SCM__WS[i] = nullptr;
        }
    }
    summa_http_cli_scm__unlock();

    for (size_t i = 0u; i < req_count; ++i)
        summa_http_client_cancel(reqs[i]->c_handle);

    for (size_t i = 0u; i < client_count; ++i) {
        summa_http_client_destroy(clients[i]->c_client);
        if (clients[i]->dial_ctx && clients[i]->dial_ctx_free)
            clients[i]->dial_ctx_free(clients[i]->dial_ctx);
        free(clients[i]);
    }

    bool freed_scm = false;
    for (size_t i = 0u; i < req_count; ++i) {
        summa_http_client_handle_destroy(reqs[i]->c_handle);
        if (reqs[i]->dial_ctx && reqs[i]->dial_ctx_free)
            reqs[i]->dial_ctx_free(reqs[i]->dial_ctx);
        if (reqs[i]->has_on_complete || reqs[i]->has_on_error)
            freed_scm = true;
        summa_scheme_value_free(&reqs[i]->on_complete);
        summa_scheme_value_free(&reqs[i]->on_error);
        free(reqs[i]);
    }
    if (freed_scm)
        summa_scheme_collect_cycles();

    for (size_t i = 0u; i < ws_count; ++i) {
        summa_http_client_ws_destroy(wss[i]->c_ws);
        free(wss[i]);
    }
}

#endif /* SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION */
