#ifndef SUMMA_HTTP_TLS_SCHEME_H
#define SUMMA_HTTP_TLS_SCHEME_H

/*
 * summa/http/http_tls_scheme.h — Native TLS 1.3 HTTPS server, HTTPS/WSS client
 *                                dialer hook, and X.509/Ed25519 certificate
 *                                generation & parsing for R7RS Scheme.
 *
 * Single-file STB-style C23 header. Zero external dependencies (C23 + POSIX).
 * Define SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION in one translation unit before
 * including this header.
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

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/http/http_client_scheme.h>
#include <summa/http/http_scheme.h>
#include <summa/http/http_tls.h>

/* ── API ──────────────────────────────────────────────────────────────────── */

/* Registers TLS 1.3 cert/server primitives in `env`, adds itself as an HTTP
 * worker isolate extension, and installs the client TLS dialer hook. */
bool summa_http_tls_scheme_register(SummaSchemeEnvironment env);

/* Stops and destroys any Scheme-managed HTTPS servers still active at shutdown. */
void summa_http_tls_scheme_shutdown_all(void);

#endif /* SUMMA_HTTP_TLS_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE before including scheme.h"
#endif

#include <arpa/inet.h>
#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ── Synchronization & Thread-Local Error Buffer ──────────────────────────── */

#define SUMMA_HTTP_TLS_SCM_MAX_SERVERS 64u

typedef struct SummaHttpTlsScmServer {
    uint64_t                id;
    SummaHttpsServer*       c_srv;
    SummaHttpSchemeIsolate* isolate;
} SummaHttpTlsScmServer;

static SummaHttpTlsScmServer* SUMMA_HTTP_TLS_SCM__SERVERS[SUMMA_HTTP_TLS_SCM_MAX_SERVERS] = {nullptr};
static uint64_t               SUMMA_HTTP_TLS_SCM__NEXT_ID                                 = 1u;
static _Thread_local char     SUMMA_HTTP_TLS_SCM__ERR[512];

#if SUMMA_WP_C11_THREADS
static mtx_t     SUMMA_HTTP_TLS_SCM__MU;
static once_flag SUMMA_HTTP_TLS_SCM__ONCE = ONCE_FLAG_INIT;
static void      summa_http_tls_scm__mu_init(void) {
    mtx_init(&SUMMA_HTTP_TLS_SCM__MU, mtx_plain);
}
static void summa_http_tls_scm__lock(void) {
    call_once(&SUMMA_HTTP_TLS_SCM__ONCE, summa_http_tls_scm__mu_init);
    mtx_lock(&SUMMA_HTTP_TLS_SCM__MU);
}
static void summa_http_tls_scm__unlock(void) {
    mtx_unlock(&SUMMA_HTTP_TLS_SCM__MU);
}
#else
static pthread_mutex_t SUMMA_HTTP_TLS_SCM__MU = PTHREAD_MUTEX_INITIALIZER;
static void            summa_http_tls_scm__lock(void) {
    pthread_mutex_lock(&SUMMA_HTTP_TLS_SCM__MU);
}
static void summa_http_tls_scm__unlock(void) {
    pthread_mutex_unlock(&SUMMA_HTTP_TLS_SCM__MU);
}
#endif

/* ── Helpers ──────────────────────────────────────────────────────────────── */

static bool summa_http_tls_scm__eq_ci(const char* a, const char* b) {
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

static bool summa_http_tls_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k || !target)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_http_tls_scm__eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_tls_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_tls_scm__entry_val(const SummaSchemeValue* entry,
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

static SummaSchemeValue summa_http_tls_scm__unwrap_list_arg(const SummaSchemeValue* entry) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return summa_make_scheme_null();
    SummaSchemeValue cdr = entry->value.pair->cdr;
    if (cdr.type == SummaSchemePairType && cdr.value.pair && cdr.value.pair->cdr.type == SummaSchemeNullType &&
        (cdr.value.pair->car.type == SummaSchemeNullType || cdr.value.pair->car.type == SummaSchemePairType ||
         cdr.value.pair->car.type == SummaSchemeBooleanType)) {
        return cdr.value.pair->car;
    }
    return cdr;
}

static SummaSchemeValue summa_http_tls_scm__make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static char* summa_http_tls_scm__strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = (char*)malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static void summa_http_tls_scm__hex_encode(const uint8_t* src, size_t len, char* dst) {
    static const char HEX[] = "0123456789abcdef";
    for (size_t i = 0u; i < len; ++i) {
        dst[i * 2u]      = HEX[(src[i] >> 4u) & 0x0Fu];
        dst[i * 2u + 1u] = HEX[src[i] & 0x0Fu];
    }
    dst[len * 2u] = '\0';
}

static bool summa_http_tls_scm__read_file(const char* path, uint8_t** out_data, size_t* out_len) {
    *out_data = nullptr;
    *out_len  = 0u;
    if (!path || !*path)
        return false;
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return false;
    size_t   cap  = 4096u;
    size_t   len  = 0u;
    uint8_t* data = (uint8_t*)malloc(cap + 1u);
    if (!data) {
        fclose(fp);
        return false;
    }
    for (;;) {
        if (len == cap) {
            if (cap > (16u * 1024u * 1024u)) {
                summa_crypto_wipe(data, len);
                free(data);
                fclose(fp);
                return false;
            }
            size_t   ncap = cap * 2u;
            uint8_t* np   = (uint8_t*)realloc(data, ncap + 1u);
            if (!np) {
                summa_crypto_wipe(data, len);
                free(data);
                fclose(fp);
                return false;
            }
            data = np;
            cap  = ncap;
        }
        size_t got = fread(data + len, 1u, cap - len, fp);
        len += got;
        if (got == 0u) {
            if (ferror(fp)) {
                summa_crypto_wipe(data, len);
                free(data);
                fclose(fp);
                return false;
            }
            break;
        }
    }
    fclose(fp);
    data[len] = '\0';
    *out_data = data;
    *out_len  = len;
    return true;
}

typedef struct SummaHttpTlsScmDerList {
    uint8_t** ders;
    size_t*   lens;
    size_t    count;
    size_t    cap;
} SummaHttpTlsScmDerList;

static void summa_http_tls_scm__der_list_free(SummaHttpTlsScmDerList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i)
        free(list->ders[i]);
    free(list->ders);
    free(list->lens);
    memset(list, 0, sizeof(*list));
}

static bool summa_http_tls_scm__der_list_push(SummaHttpTlsScmDerList* list, const uint8_t* der, size_t len) {
    if (!der || len == 0u)
        return false;
    if (list->count == list->cap) {
        size_t    ncap = list->cap ? list->cap * 2u : 4u;
        uint8_t** nd   = (uint8_t**)realloc(list->ders, ncap * sizeof(*nd));
        if (!nd)
            return false;
        list->ders = nd;
        size_t* nl = (size_t*)realloc(list->lens, ncap * sizeof(*nl));
        if (!nl)
            return false;
        list->lens = nl;
        list->cap  = ncap;
    }
    uint8_t* copy = (uint8_t*)malloc(len);
    if (!copy)
        return false;
    memcpy(copy, der, len);
    list->ders[list->count] = copy;
    list->lens[list->count] = len;
    list->count++;
    return true;
}

static bool summa_http_tls_scm__append_pem_certs(
    const char* pem, size_t pem_len, SummaHttpTlsScmDerList* out, char* err_buf, size_t err_cap) {
    if (!pem || pem_len == 0u) {
        snprintf(err_buf, err_cap, "empty certificate PEM");
        return false;
    }
    size_t   cursor = 0u;
    size_t   added  = 0u;
    uint8_t* der    = (uint8_t*)malloc(pem_len + 64u);
    if (!der) {
        snprintf(err_buf, err_cap, "out of memory");
        return false;
    }
    char   label[64] = {0};
    size_t der_len   = 0u;
    while (summa_pem_decode_next(pem, pem_len, &cursor, label, sizeof(label), der, pem_len + 64u, &der_len)) {
        if (strcmp(label, "CERTIFICATE") == 0) {
            if (!summa_http_tls_scm__der_list_push(out, der, der_len)) {
                free(der);
                snprintf(err_buf, err_cap, "out of memory");
                return false;
            }
            added++;
        }
    }
    free(der);
    if (added == 0u) {
        snprintf(err_buf, err_cap, "no CERTIFICATE block found in PEM");
        return false;
    }
    return true;
}

static bool summa_http_tls_scm__append_cert_pem_val(const SummaSchemeValue* val,
                                                    SummaHttpTlsScmDerList* out,
                                                    char*                   err_buf,
                                                    size_t                  err_cap) {
    if (!val)
        return false;
    if (val->type == SummaSchemeStringType && val->value.string.value && val->value.string.value->value) {
        return summa_http_tls_scm__append_pem_certs(
            val->value.string.value->value, val->value.string.value->length, out, err_buf, err_cap);
    }
    if (val->type == SummaSchemePairType) {
        SummaSchemeValue cur   = *val;
        size_t           found = 0u;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* item = &cur.value.pair->car;
            if (item->type != SummaSchemeStringType || !item->value.string.value || !item->value.string.value->value) {
                snprintf(err_buf, err_cap, "certificate PEM list elements must be strings");
                return false;
            }
            if (!summa_http_tls_scm__append_pem_certs(
                    item->value.string.value->value, item->value.string.value->length, out, err_buf, err_cap)) {
                return false;
            }
            found++;
            cur = cur.value.pair->cdr;
        }
        return found > 0u;
    }
    snprintf(err_buf, err_cap, "expected PEM string or list of PEM strings");
    return false;
}

static bool summa_http_tls_scm__append_cert_der_val(const SummaSchemeValue* val,
                                                    SummaHttpTlsScmDerList* out,
                                                    char*                   err_buf,
                                                    size_t                  err_cap) {
    if (!val)
        return false;
    if (val->type == SummaSchemeBytevectorType && val->value.bytevector.value) {
        if (!summa_http_tls_scm__der_list_push(
                out, val->value.bytevector.value->data, val->value.bytevector.value->length)) {
            snprintf(err_buf, err_cap, "invalid or empty certificate DER");
            return false;
        }
        return true;
    }
    if (val->type == SummaSchemePairType) {
        SummaSchemeValue cur   = *val;
        size_t           found = 0u;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* item = &cur.value.pair->car;
            if (item->type != SummaSchemeBytevectorType || !item->value.bytevector.value) {
                snprintf(err_buf, err_cap, "certificate DER list elements must be bytevectors");
                return false;
            }
            if (!summa_http_tls_scm__der_list_push(
                    out, item->value.bytevector.value->data, item->value.bytevector.value->length)) {
                snprintf(err_buf, err_cap, "invalid or empty certificate DER");
                return false;
            }
            found++;
            cur = cur.value.pair->cdr;
        }
        return found > 0u;
    }
    snprintf(err_buf, err_cap, "expected DER bytevector or list of DER bytevectors");
    return false;
}

static bool summa_http_tls_scm__decode_key_pem(
    const char* pem, size_t pem_len, uint8_t out_seed[32], char* err_buf, size_t err_cap) {
    if (!pem || pem_len == 0u) {
        snprintf(err_buf, err_cap, "empty private key PEM");
        return false;
    }
    uint8_t* der = (uint8_t*)malloc(pem_len + 64u);
    if (!der) {
        snprintf(err_buf, err_cap, "out of memory");
        return false;
    }
    size_t cursor    = 0u;
    char   label[64] = {0};
    size_t der_len   = 0u;
    bool   found     = false;
    while (summa_pem_decode_next(pem, pem_len, &cursor, label, sizeof(label), der, pem_len + 64u, &der_len)) {
        if (strcmp(label, "PRIVATE KEY") == 0) {
            found = summa_x509_ed25519_decode_pkcs8(der, der_len, out_seed);
            break;
        }
    }
    summa_crypto_wipe(der, pem_len + 64u);
    free(der);
    if (!found) {
        snprintf(err_buf, err_cap, "expected PKCS#8 Ed25519 PRIVATE KEY PEM block");
        return false;
    }
    return true;
}

/* ── Owned TLS Client Dialer Context ──────────────────────────────────────── */

typedef struct SummaHttpTlsScmDialCtx {
    SummaHttpTlsClientConfig cfg; /* MUST be first member for summa_http_tls_dial */
    SummaHttpTlsScmDerList   root_ders;
    SummaX509Cert*           roots;
    size_t                   root_count;
    char*                    sni_override;
} SummaHttpTlsScmDialCtx;

static void summa_http_tls_scm__dial_ctx_free(void* raw) {
    SummaHttpTlsScmDialCtx* ctx = (SummaHttpTlsScmDialCtx*)raw;
    if (!ctx)
        return;
    summa_http_tls_scm__der_list_free(&ctx->root_ders);
    free(ctx->roots);
    free(ctx->sni_override);
    free(ctx);
}

static bool summa_http_tls_scm__dial_hook(const SummaSchemeValue* tls_opt,
                                          SummaHttpDialFn*        out_dial_fn,
                                          void**                  out_dial_ctx,
                                          void (**out_free_ctx)(void*),
                                          char*  err_buf,
                                          size_t err_cap) {
    SummaHttpTlsScmDialCtx* ctx = (SummaHttpTlsScmDialCtx*)calloc(1u, sizeof(*ctx));
    if (!ctx) {
        snprintf(err_buf, err_cap, "out of memory");
        return false;
    }
    ctx->cfg.now_unix = (int64_t)time(nullptr);

    if (tls_opt && tls_opt->type != SummaSchemeNullType &&
        !(tls_opt->type == SummaSchemeBooleanType && tls_opt->value.boolean.value)) {
        if (tls_opt->type != SummaSchemePairType) {
            summa_http_tls_scm__dial_ctx_free(ctx);
            snprintf(err_buf, err_cap, "'tls option must be an alist, '(), #t, or #f");
            return false;
        }
        SummaSchemeValue cur = *tls_opt;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_tls_scm__entry_val(entry, &tmp);

                if (summa_http_tls_scm__key_matches(key, "ca-pem")) {
                    SummaSchemeValue lv = summa_http_tls_scm__unwrap_list_arg(entry);
                    if (!summa_http_tls_scm__append_cert_pem_val(&lv, &ctx->root_ders, err_buf, err_cap)) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        return false;
                    }
                } else if (v && summa_http_tls_scm__key_matches(key, "ca-file")) {
                    if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        snprintf(err_buf, err_cap, "'ca-file must be a path string");
                        return false;
                    }
                    uint8_t* fdata = nullptr;
                    size_t   flen  = 0u;
                    if (!summa_http_tls_scm__read_file(v->value.string.value->value, &fdata, &flen)) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        snprintf(err_buf, err_cap, "failed reading CA file: %.200s", v->value.string.value->value);
                        return false;
                    }
                    bool ok = summa_http_tls_scm__append_pem_certs(
                        (const char*)fdata, flen, &ctx->root_ders, err_buf, err_cap);
                    free(fdata);
                    if (!ok) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        return false;
                    }
                } else if (summa_http_tls_scm__key_matches(key, "ca-der")) {
                    SummaSchemeValue lv = summa_http_tls_scm__unwrap_list_arg(entry);
                    if (!summa_http_tls_scm__append_cert_der_val(&lv, &ctx->root_ders, err_buf, err_cap)) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        return false;
                    }
                } else if (v && (summa_http_tls_scm__key_matches(key, "sni") ||
                                 summa_http_tls_scm__key_matches(key, "sni-override"))) {
                    if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        snprintf(err_buf, err_cap, "'sni must be a string");
                        return false;
                    }
                    free(ctx->sni_override);
                    ctx->sni_override = summa_http_tls_scm__strdup(v->value.string.value->value);
                    if (!ctx->sni_override) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        snprintf(err_buf, err_cap, "out of memory");
                        return false;
                    }
                } else if (v && (summa_http_tls_scm__key_matches(key, "insecure-skip-verify?") ||
                                 summa_http_tls_scm__key_matches(key, "insecure-skip-verify"))) {
                    ctx->cfg.insecure_skip_verify = summa_scheme_truthy(v);
                } else if (v && summa_http_tls_scm__key_matches(key, "skip-time-check?")) {
                    if (summa_scheme_truthy(v))
                        ctx->cfg.now_unix = INT64_MIN;
                } else if (v && summa_http_tls_scm__key_matches(key, "now-unix")) {
                    int64_t t = 0;
                    if (!summa_scheme_number_to_i64(v, &t)) {
                        summa_http_tls_scm__dial_ctx_free(ctx);
                        snprintf(err_buf, err_cap, "'now-unix must be an integer");
                        return false;
                    }
                    ctx->cfg.now_unix = t;
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    if (ctx->root_ders.count > 0u) {
        ctx->roots = (SummaX509Cert*)calloc(ctx->root_ders.count, sizeof(*ctx->roots));
        if (!ctx->roots) {
            summa_http_tls_scm__dial_ctx_free(ctx);
            snprintf(err_buf, err_cap, "out of memory");
            return false;
        }
        for (size_t i = 0u; i < ctx->root_ders.count; ++i) {
            SummaX509Status st = summa_x509_parse_der(ctx->root_ders.ders[i], ctx->root_ders.lens[i], &ctx->roots[i]);
            if (st != SUMMA_X509_OK) {
                summa_http_tls_scm__dial_ctx_free(ctx);
                snprintf(err_buf, err_cap, "invalid CA certificate: %s", summa_x509_status_str(st));
                return false;
            }
        }
        ctx->root_count = ctx->root_ders.count;
    }

    ctx->cfg.trust_roots      = ctx->roots;
    ctx->cfg.trust_root_count = ctx->root_count;
    ctx->cfg.sni_override     = ctx->sni_override;

    *out_dial_fn  = summa_http_tls_dial;
    *out_dial_ctx = ctx;
    *out_free_ctx = summa_http_tls_scm__dial_ctx_free;
    return true;
}

/* ── X.509 / Ed25519 Certificate Primitives ───────────────────────────────── */

static SummaSchemeError summa_http_tls_scm__native_gen_cert([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (args && args->length > 1u)
        return summa_make_error("tls-generate-self-signed-cert - expects 0 or 1 opts alist argument");

    char                   cn[128]                        = "localhost";
    char                   org[128]                       = "";
    bool                   has_org                        = false;
    bool                   is_ca                          = false;
    int32_t                path_len                       = -1;
    int64_t                now                            = (int64_t)time(nullptr);
    int64_t                not_before                     = now - 60;
    int64_t                not_after                      = now + 365LL * 86400LL;
    bool                   has_not_after                  = false;
    uint8_t                seed[32]                       = {0};
    bool                   has_seed                       = false;
    uint8_t                issuer_seed[32]                = {0};
    bool                   has_issuer_seed                = false;
    SummaHttpTlsScmDerList issuer_ders                    = {0};
    SummaX509Cert          issuer_cert                    = {0};
    bool                   has_issuer_cert                = false;
    char*                  dns_owned[SUMMA_X509_MAX_SANS] = {nullptr};
    const char*            dns_ptrs[SUMMA_X509_MAX_SANS]  = {nullptr};
    size_t                 dns_count                      = 0u;
    uint8_t                ip4_buf[SUMMA_X509_MAX_SANS][4];
    size_t                 ip4_count = 0u;
    char                   err[256]  = {0};
    SummaSchemeError       scm_err   = summa_success();

    if (args && args->length == 1u) {
        const SummaSchemeValue* opts = &args->value[0];
        if (opts->type != SummaSchemeNullType && opts->type != SummaSchemePairType &&
            !(opts->type == SummaSchemeBooleanType && !opts->value.boolean.value)) {
            return summa_make_error("tls-generate-self-signed-cert - opts must be an alist");
        }
        SummaSchemeValue cur = *opts;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_tls_scm__entry_val(entry, &tmp);

                if (v && (summa_http_tls_scm__key_matches(key, "cn") ||
                          summa_http_tls_scm__key_matches(key, "common-name"))) {
                    if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                        snprintf(cn, sizeof(cn), "%.127s", v->value.string.value->value);
                    }
                } else if (v && (summa_http_tls_scm__key_matches(key, "org") ||
                                 summa_http_tls_scm__key_matches(key, "organization"))) {
                    if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                        snprintf(org, sizeof(org), "%.127s", v->value.string.value->value);
                        has_org = (org[0] != '\0');
                    }
                } else if (v && (summa_http_tls_scm__key_matches(key, "is-ca?") ||
                                 summa_http_tls_scm__key_matches(key, "is-ca"))) {
                    is_ca = summa_scheme_truthy(v);
                } else if (v && summa_http_tls_scm__key_matches(key, "path-len")) {
                    int64_t pl = -1;
                    if (summa_scheme_number_to_i64(v, &pl) && pl >= -1 && pl <= INT32_MAX)
                        path_len = (int32_t)pl;
                } else if (v && summa_http_tls_scm__key_matches(key, "valid-days")) {
                    int64_t vd = 365;
                    if (summa_scheme_number_to_i64(v, &vd) && vd > 0 && !has_not_after)
                        not_after = not_before + 60 + vd * 86400LL;
                } else if (v && summa_http_tls_scm__key_matches(key, "not-before")) {
                    (void)summa_scheme_number_to_i64(v, &not_before);
                } else if (v && summa_http_tls_scm__key_matches(key, "not-after")) {
                    if (summa_scheme_number_to_i64(v, &not_after))
                        has_not_after = true;
                } else if (v && summa_http_tls_scm__key_matches(key, "seed")) {
                    if (v->type != SummaSchemeBytevectorType || !v->value.bytevector.value ||
                        v->value.bytevector.value->length != 32u) {
                        scm_err =
                            summa_make_error("tls-generate-self-signed-cert - 'seed must be a 32-byte bytevector");
                        goto cleanup;
                    }
                    memcpy(seed, v->value.bytevector.value->data, 32u);
                    has_seed = true;
                } else if (v && summa_http_tls_scm__key_matches(key, "issuer-seed")) {
                    if (v->type != SummaSchemeBytevectorType || !v->value.bytevector.value ||
                        v->value.bytevector.value->length != 32u) {
                        scm_err = summa_make_error(
                            "tls-generate-self-signed-cert - 'issuer-seed must be a 32-byte bytevector");
                        goto cleanup;
                    }
                    memcpy(issuer_seed, v->value.bytevector.value->data, 32u);
                    has_issuer_seed = true;
                } else if (v && summa_http_tls_scm__key_matches(key, "issuer-key-pem")) {
                    if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value ||
                        !summa_http_tls_scm__decode_key_pem(v->value.string.value->value,
                                                            v->value.string.value->length,
                                                            issuer_seed,
                                                            err,
                                                            sizeof(err))) {
                        snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                                 sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                                 "tls-generate-self-signed-cert - %s",
                                 err[0] ? err : "invalid 'issuer-key-pem");
                        scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                        goto cleanup;
                    }
                    has_issuer_seed = true;
                } else if (v && summa_http_tls_scm__key_matches(key, "issuer-cert-pem")) {
                    if (!summa_http_tls_scm__append_cert_pem_val(v, &issuer_ders, err, sizeof(err))) {
                        snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                                 sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                                 "tls-generate-self-signed-cert - %s",
                                 err);
                        scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                        goto cleanup;
                    }
                    has_issuer_cert = true;
                } else if (v && summa_http_tls_scm__key_matches(key, "issuer-cert-der")) {
                    if (!summa_http_tls_scm__append_cert_der_val(v, &issuer_ders, err, sizeof(err))) {
                        snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                                 sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                                 "tls-generate-self-signed-cert - %s",
                                 err);
                        scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                        goto cleanup;
                    }
                    has_issuer_cert = true;
                } else if (summa_http_tls_scm__key_matches(key, "dns-sans")) {
                    SummaSchemeValue lv = summa_http_tls_scm__unwrap_list_arg(entry);
                    while (lv.type == SummaSchemePairType && lv.value.pair && dns_count < SUMMA_X509_MAX_SANS) {
                        const SummaSchemeValue* item = &lv.value.pair->car;
                        if (item->type == SummaSchemeStringType && item->value.string.value &&
                            item->value.string.value->value) {
                            char* cp = summa_http_tls_scm__strdup(item->value.string.value->value);
                            if (!cp) {
                                scm_err = summa_make_error("tls-generate-self-signed-cert - out of memory");
                                goto cleanup;
                            }
                            dns_owned[dns_count] = cp;
                            dns_ptrs[dns_count]  = cp;
                            dns_count++;
                        }
                        lv = lv.value.pair->cdr;
                    }
                } else if (summa_http_tls_scm__key_matches(key, "ip4-sans")) {
                    SummaSchemeValue lv = summa_http_tls_scm__unwrap_list_arg(entry);
                    while (lv.type == SummaSchemePairType && lv.value.pair && ip4_count < SUMMA_X509_MAX_SANS) {
                        const SummaSchemeValue* item = &lv.value.pair->car;
                        if (item->type != SummaSchemeStringType || !item->value.string.value ||
                            !item->value.string.value->value ||
                            inet_pton(AF_INET, item->value.string.value->value, ip4_buf[ip4_count]) != 1) {
                            scm_err =
                                summa_make_error("tls-generate-self-signed-cert - invalid IPv4 address in 'ip4-sans");
                            goto cleanup;
                        }
                        ip4_count++;
                        lv = lv.value.pair->cdr;
                    }
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    if (has_issuer_cert != has_issuer_seed) {
        scm_err =
            summa_make_error("tls-generate-self-signed-cert - issuer cert and issuer key/seed must both be provided");
        goto cleanup;
    }
    if (has_issuer_cert) {
        SummaX509Status pst = summa_x509_parse_der(issuer_ders.ders[0], issuer_ders.lens[0], &issuer_cert);
        if (pst != SUMMA_X509_OK) {
            snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                     sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                     "tls-generate-self-signed-cert - invalid issuer cert: %s",
                     summa_x509_status_str(pst));
            scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
            goto cleanup;
        }
    }
    if (!has_seed && !summa_crypto_random_bytes(seed, sizeof(seed))) {
        scm_err = summa_make_error("tls-generate-self-signed-cert - CSPRNG failure");
        goto cleanup;
    }

    uint32_t ku = is_ca ? (SUMMA_X509_KU_KEY_CERT_SIGN | SUMMA_X509_KU_CRL_SIGN) : SUMMA_X509_KU_DIGITAL_SIGNATURE;
    SummaX509BuildParams params = {
        .subject_seed        = seed,
        .common_name         = cn,
        .organization        = has_org ? org : nullptr,
        .issuer_seed         = has_issuer_seed ? issuer_seed : nullptr,
        .issuer_cert         = has_issuer_cert ? &issuer_cert : nullptr,
        .not_before_unix     = not_before,
        .not_after_unix      = not_after,
        .is_ca               = is_ca,
        .path_len_constraint = is_ca ? path_len : -1,
        .key_usage           = ku,
        .dns_sans            = dns_count > 0u ? dns_ptrs : nullptr,
        .dns_san_count       = dns_count,
        .ip4_sans            = ip4_count > 0u ? (const uint8_t (*)[4])ip4_buf : nullptr,
        .ip4_san_count       = ip4_count,
    };

    uint8_t*        cert_der = nullptr;
    size_t          cert_len = 0u;
    SummaX509Status bst      = summa_x509_build_ed25519(&params, &cert_der, &cert_len);
    if (bst != SUMMA_X509_OK || !cert_der) {
        free(cert_der);
        snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                 sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                 "tls-generate-self-signed-cert - build failed: %s",
                 summa_x509_status_str(bst));
        scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
        goto cleanup;
    }

    size_t  cert_pem_cap = cert_len * 2u + 256u;
    char*   cert_pem     = (char*)malloc(cert_pem_cap);
    size_t  cert_pem_len = 0u;
    uint8_t pkcs8[SUMMA_X509_ED25519_PKCS8_SIZE];
    char    key_pem[256];
    size_t  key_pem_len = 0u;
    uint8_t fp[32];
    char    fp_hex[65];

    if (!cert_pem || !summa_pem_encode("CERTIFICATE", cert_der, cert_len, cert_pem, cert_pem_cap, &cert_pem_len) ||
        !summa_x509_ed25519_encode_pkcs8(seed, pkcs8) ||
        !summa_pem_encode("PRIVATE KEY", pkcs8, sizeof(pkcs8), key_pem, sizeof(key_pem), &key_pem_len) ||
        !summa_x509_fingerprint_sha256(cert_der, cert_len, fp)) {
        summa_crypto_wipe(pkcs8, sizeof(pkcs8));
        summa_crypto_wipe(key_pem, sizeof(key_pem));
        free(cert_pem);
        free(cert_der);
        scm_err = summa_make_error("tls-generate-self-signed-cert - PEM encoding failed");
        goto cleanup;
    }
    summa_http_tls_scm__hex_encode(fp, sizeof(fp), fp_hex);

    SummaSchemeValue items[5] = {
        summa_http_tls_scm__make_assoc(
            "cert-pem",
            (SummaSchemeValue){.type               = SummaSchemeStringType,
                               .value.string.value = summa_scheme_string_make_n(cert_pem, cert_pem_len)}),
        summa_http_tls_scm__make_assoc(
            "key-pem",
            (SummaSchemeValue){.type               = SummaSchemeStringType,
                               .value.string.value = summa_scheme_string_make_n(key_pem, key_pem_len)}),
        summa_http_tls_scm__make_assoc(
            "cert-der", summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(cert_der, cert_len))),
        summa_http_tls_scm__make_assoc(
            "seed", summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(seed, sizeof(seed)))),
        summa_http_tls_scm__make_assoc("fingerprint-sha256", summa_make_scheme_string(fp_hex)),
    };
    *out = summa_scheme_list_from_array(items, 5u);

    summa_crypto_wipe(pkcs8, sizeof(pkcs8));
    summa_crypto_wipe(key_pem, sizeof(key_pem));
    free(cert_pem);
    free(cert_der);

cleanup:
    summa_crypto_wipe(seed, sizeof(seed));
    summa_crypto_wipe(issuer_seed, sizeof(issuer_seed));
    summa_http_tls_scm__der_list_free(&issuer_ders);
    for (size_t i = 0u; i < dns_count; ++i)
        free(dns_owned[i]);
    return scm_err;
}

static SummaSchemeError summa_http_tls_scm__native_parse_cert([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("tls-parse-cert - expects 1 PEM string or DER bytevector argument");

    SummaHttpTlsScmDerList  ders     = {0};
    char                    err[256] = {0};
    const SummaSchemeValue* arg      = &args->value[0];
    if (arg->type == SummaSchemeStringType && arg->value.string.value && arg->value.string.value->value) {
        if (!summa_http_tls_scm__append_pem_certs(
                arg->value.string.value->value, arg->value.string.value->length, &ders, err, sizeof(err))) {
            summa_http_tls_scm__der_list_free(&ders);
            snprintf(SUMMA_HTTP_TLS_SCM__ERR, sizeof(SUMMA_HTTP_TLS_SCM__ERR), "tls-parse-cert - %s", err);
            return summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
        }
    } else if (arg->type == SummaSchemeBytevectorType && arg->value.bytevector.value) {
        if (!summa_http_tls_scm__der_list_push(
                &ders, arg->value.bytevector.value->data, arg->value.bytevector.value->length)) {
            summa_http_tls_scm__der_list_free(&ders);
            return summa_make_error("tls-parse-cert - empty DER bytevector");
        }
    } else {
        return summa_make_error("tls-parse-cert - expected PEM string or DER bytevector");
    }

    SummaX509Cert   cert = {0};
    SummaX509Status st   = summa_x509_parse_der(ders.ders[0], ders.lens[0], &cert);
    if (st != SUMMA_X509_OK) {
        summa_http_tls_scm__der_list_free(&ders);
        snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                 sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                 "tls-parse-cert - %s",
                 summa_x509_status_str(st));
        return summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
    }

    uint8_t fp[32];
    char    fp_hex[65];
    if (!summa_x509_fingerprint_sha256(ders.ders[0], ders.lens[0], fp)) {
        summa_http_tls_scm__der_list_free(&ders);
        return summa_make_error("tls-parse-cert - fingerprint failed");
    }
    summa_http_tls_scm__hex_encode(fp, sizeof(fp), fp_hex);

    SummaSchemeValue dns_list = summa_make_scheme_null();
    SummaSchemeValue ip_list  = summa_make_scheme_null();
    for (size_t i = cert.san_count; i > 0u; --i) {
        const SummaX509San* san = &cert.sans[i - 1u];
        if (san->kind == SUMMA_X509_SAN_DNS) {
            dns_list = summa_scheme_pair_make(summa_make_scheme_string(san->dns), dns_list);
        } else if (san->kind == SUMMA_X509_SAN_IP) {
            char ip_str[INET6_ADDRSTRLEN] = "";
            if (san->ip_len == 4u)
                (void)inet_ntop(AF_INET, san->ip, ip_str, sizeof(ip_str));
            else if (san->ip_len == 16u)
                (void)inet_ntop(AF_INET6, san->ip, ip_str, sizeof(ip_str));
            ip_list = summa_scheme_pair_make(summa_make_scheme_string(ip_str), ip_list);
        }
    }

    SummaSchemeValue items[9] = {
        summa_http_tls_scm__make_assoc("subject-cn", summa_make_scheme_string(cert.subject_cn)),
        summa_http_tls_scm__make_assoc("subject-org", summa_make_scheme_string(cert.subject_org)),
        summa_http_tls_scm__make_assoc("issuer-cn", summa_make_scheme_string(cert.issuer_cn)),
        summa_http_tls_scm__make_assoc("is-ca?", summa_make_scheme_boolean(cert.is_ca)),
        summa_http_tls_scm__make_assoc("not-before", summa_make_scheme_integer(cert.not_before_unix)),
        summa_http_tls_scm__make_assoc("not-after", summa_make_scheme_integer(cert.not_after_unix)),
        summa_http_tls_scm__make_assoc("dns-sans", dns_list),
        summa_http_tls_scm__make_assoc("ip-sans", ip_list),
        summa_http_tls_scm__make_assoc("fingerprint-sha256", summa_make_scheme_string(fp_hex)),
    };
    *out = summa_scheme_list_from_array(items, 9u);
    summa_http_tls_scm__der_list_free(&ders);
    return summa_success();
}

/* ── HTTPS Server Scheme Primitives ───────────────────────────────────────── */

static SummaHttpTlsScmServer* summa_http_tls_scm__lookup_server(const SummaSchemeValue* handle_val) {
    if (!handle_val || handle_val->type != SummaSchemePairType || !handle_val->value.pair)
        return nullptr;
    const struct SummaSchemePair_t* p = handle_val->value.pair;
    if (p->car.type != SummaSchemeSymbolType || !p->car.value.symbol.value ||
        strcmp(p->car.value.symbol.value->value, "%summa-https-server") != 0 ||
        p->cdr.type != SummaSchemeIntegerType || p->cdr.value.integer.value <= 0) {
        return nullptr;
    }
    int64_t                id    = p->cdr.value.integer.value;
    SummaHttpTlsScmServer* found = nullptr;
    summa_http_tls_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_TLS_SCM_MAX_SERVERS; ++i) {
        if (SUMMA_HTTP_TLS_SCM__SERVERS[i] && SUMMA_HTTP_TLS_SCM__SERVERS[i]->id == (uint64_t)id) {
            found = SUMMA_HTTP_TLS_SCM__SERVERS[i];
            break;
        }
    }
    summa_http_tls_scm__unlock();
    return found;
}

static SummaSchemeError summa_http_tls_scm__native_make_server([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemePairType)
        return summa_make_error("make-https-server - expects 1 config alist argument");

    SummaHttpsServerConfig  cfg           = summa_https_server_config_default();
    char                    host_buf[256] = "127.0.0.1";
    const SummaSchemeValue* handler_arg   = nullptr;
    SummaHttpTlsScmDerList  certs         = {0};
    uint8_t                 seed[32]      = {0};
    bool                    has_seed      = false;
    char                    err[256]      = {0};
    SummaSchemeError        scm_err       = summa_success();

    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_tls_scm__entry_val(entry, &tmp);

            if (v &&
                (summa_http_tls_scm__key_matches(key, "host") || summa_http_tls_scm__key_matches(key, "hostname"))) {
                if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                    snprintf(host_buf, sizeof(host_buf), "%.255s", v->value.string.value->value);
                    cfg.host = host_buf;
                }
            } else if (v && summa_http_tls_scm__key_matches(key, "port")) {
                int64_t p = 0;
                if (summa_scheme_number_to_i64(v, &p) && p >= 0 && p <= 65535)
                    cfg.port = (uint16_t)p;
            } else if (v && (summa_http_tls_scm__key_matches(key, "threads") ||
                             summa_http_tls_scm__key_matches(key, "thread-count"))) {
                int64_t tc = 4;
                if (summa_scheme_number_to_i64(v, &tc) && tc > 0 && tc <= 256)
                    cfg.thread_count = (uint32_t)tc;
            } else if (v && (summa_http_tls_scm__key_matches(key, "queue-cap") ||
                             summa_http_tls_scm__key_matches(key, "queue-capacity"))) {
                int64_t qc = 0;
                if (summa_scheme_number_to_i64(v, &qc) && qc >= 0)
                    cfg.queue_capacity = (size_t)qc;
            } else if (v && summa_http_tls_scm__key_matches(key, "backlog")) {
                int64_t bl = 64;
                if (summa_scheme_number_to_i64(v, &bl) && bl > 0)
                    cfg.backlog = (int)bl;
            } else if (v && summa_http_tls_scm__key_matches(key, "max-header-bytes")) {
                int64_t mh = 65536;
                if (summa_scheme_number_to_i64(v, &mh) && mh > 0)
                    cfg.max_header_bytes = (size_t)mh;
            } else if (v && summa_http_tls_scm__key_matches(key, "max-body-bytes")) {
                int64_t mb = 16 * 1024 * 1024;
                if (summa_scheme_number_to_i64(v, &mb) && mb >= 0)
                    cfg.max_body_bytes = (size_t)mb;
            } else if (v && summa_http_tls_scm__key_matches(key, "read-timeout-ms")) {
                int64_t tm = 5000;
                if (summa_scheme_number_to_i64(v, &tm) && tm > 0)
                    cfg.read_timeout_ms = (int)tm;
            } else if (v && (summa_http_tls_scm__key_matches(key, "keep-alive") ||
                             summa_http_tls_scm__key_matches(key, "keep-alive?"))) {
                cfg.keep_alive = summa_scheme_truthy(v);
            } else if (v && summa_http_tls_scm__key_matches(key, "keep-alive-max-requests")) {
                int64_t km = 100;
                if (summa_scheme_number_to_i64(v, &km) && km > 0)
                    cfg.keep_alive_max_requests = (uint32_t)km;
            } else if (summa_http_tls_scm__key_matches(key, "cert-pem")) {
                SummaSchemeValue lv = summa_http_tls_scm__unwrap_list_arg(entry);
                if (!summa_http_tls_scm__append_cert_pem_val(&lv, &certs, err, sizeof(err))) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR, sizeof(SUMMA_HTTP_TLS_SCM__ERR), "make-https-server - %s", err);
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
            } else if (v && summa_http_tls_scm__key_matches(key, "cert-file")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value) {
                    scm_err = summa_make_error("make-https-server - 'cert-file must be a path string");
                    goto cleanup;
                }
                uint8_t* fdata = nullptr;
                size_t   flen  = 0u;
                if (!summa_http_tls_scm__read_file(v->value.string.value->value, &fdata, &flen)) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                             sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                             "make-https-server - failed reading cert file: %.200s",
                             v->value.string.value->value);
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
                bool ok = summa_http_tls_scm__append_pem_certs((const char*)fdata, flen, &certs, err, sizeof(err));
                free(fdata);
                if (!ok) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR, sizeof(SUMMA_HTTP_TLS_SCM__ERR), "make-https-server - %s", err);
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
            } else if (summa_http_tls_scm__key_matches(key, "cert-der")) {
                SummaSchemeValue lv = summa_http_tls_scm__unwrap_list_arg(entry);
                if (!summa_http_tls_scm__append_cert_der_val(&lv, &certs, err, sizeof(err))) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR, sizeof(SUMMA_HTTP_TLS_SCM__ERR), "make-https-server - %s", err);
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
            } else if (v && summa_http_tls_scm__key_matches(key, "key-pem")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value ||
                    !summa_http_tls_scm__decode_key_pem(
                        v->value.string.value->value, v->value.string.value->length, seed, err, sizeof(err))) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                             sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                             "make-https-server - %s",
                             err[0] ? err : "invalid 'key-pem");
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
                has_seed = true;
            } else if (v && summa_http_tls_scm__key_matches(key, "key-file")) {
                if (v->type != SummaSchemeStringType || !v->value.string.value || !v->value.string.value->value) {
                    scm_err = summa_make_error("make-https-server - 'key-file must be a path string");
                    goto cleanup;
                }
                uint8_t* fdata = nullptr;
                size_t   flen  = 0u;
                if (!summa_http_tls_scm__read_file(v->value.string.value->value, &fdata, &flen)) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                             sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                             "make-https-server - failed reading key file: %.200s",
                             v->value.string.value->value);
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
                bool ok = summa_http_tls_scm__decode_key_pem((const char*)fdata, flen, seed, err, sizeof(err));
                summa_crypto_wipe(fdata, flen);
                free(fdata);
                if (!ok) {
                    snprintf(SUMMA_HTTP_TLS_SCM__ERR, sizeof(SUMMA_HTTP_TLS_SCM__ERR), "make-https-server - %s", err);
                    scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
                    goto cleanup;
                }
                has_seed = true;
            } else if (v && (summa_http_tls_scm__key_matches(key, "ed25519-seed") ||
                             summa_http_tls_scm__key_matches(key, "seed"))) {
                if (v->type != SummaSchemeBytevectorType || !v->value.bytevector.value ||
                    v->value.bytevector.value->length != 32u) {
                    scm_err = summa_make_error("make-https-server - 'ed25519-seed must be a 32-byte bytevector");
                    goto cleanup;
                }
                memcpy(seed, v->value.bytevector.value->data, 32u);
                has_seed = true;
            } else if (summa_http_tls_scm__key_matches(key, "handler")) {
                handler_arg = &entry->value.pair->cdr;
                if (handler_arg->type == SummaSchemePairType && handler_arg->value.pair &&
                    handler_arg->value.pair->cdr.type == SummaSchemeNullType) {
                    handler_arg = &handler_arg->value.pair->car;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }

    if (certs.count == 0u) {
        scm_err = summa_make_error("make-https-server - requires 'cert-pem, 'cert-file, or 'cert-der");
        goto cleanup;
    }
    if (!has_seed) {
        scm_err = summa_make_error("make-https-server - requires 'key-pem, 'key-file, or 'ed25519-seed");
        goto cleanup;
    }

    SummaHttpSchemeIsolate* iso = summa_http_scheme_isolate_create(handler_arg, err, sizeof(err));
    if (!iso) {
        snprintf(SUMMA_HTTP_TLS_SCM__ERR,
                 sizeof(SUMMA_HTTP_TLS_SCM__ERR),
                 "make-https-server - %s",
                 err[0] ? err : "invalid handler");
        scm_err = summa_make_error(SUMMA_HTTP_TLS_SCM__ERR);
        goto cleanup;
    }

    SummaHttpTlsScmServer* sc = (SummaHttpTlsScmServer*)calloc(1u, sizeof(*sc));
    if (!sc) {
        summa_http_scheme_isolate_destroy(iso);
        scm_err = summa_make_error("make-https-server - out of memory");
        goto cleanup;
    }
    sc->isolate = iso;

    cfg.cert_chain_der   = (const uint8_t* const*)certs.ders;
    cfg.cert_chain_lens  = certs.lens;
    cfg.cert_chain_count = certs.count;
    cfg.ed25519_seed     = seed;
    cfg.handler          = summa_http_scheme_isolate_handle;
    cfg.on_worker_start  = summa_http_scheme_isolate_worker_start;
    cfg.on_worker_stop   = summa_http_scheme_isolate_worker_stop;
    cfg.worker_hook_ctx  = sc->isolate;

    sc->c_srv = summa_https_server_create(&cfg);
    if (!sc->c_srv) {
        summa_http_scheme_isolate_destroy(sc->isolate);
        free(sc);
        scm_err = summa_make_error("make-https-server - failed initializing HTTPS server");
        goto cleanup;
    }

    summa_http_tls_scm__lock();
    size_t slot = SUMMA_HTTP_TLS_SCM_MAX_SERVERS;
    for (size_t i = 0u; i < SUMMA_HTTP_TLS_SCM_MAX_SERVERS; ++i) {
        if (!SUMMA_HTTP_TLS_SCM__SERVERS[i]) {
            slot = i;
            break;
        }
    }
    if (slot == SUMMA_HTTP_TLS_SCM_MAX_SERVERS) {
        summa_http_tls_scm__unlock();
        summa_https_server_destroy(sc->c_srv);
        summa_http_scheme_isolate_destroy(sc->isolate);
        free(sc);
        scm_err = summa_make_error("make-https-server - too many active HTTPS servers");
        goto cleanup;
    }
    sc->id                            = SUMMA_HTTP_TLS_SCM__NEXT_ID++;
    SUMMA_HTTP_TLS_SCM__SERVERS[slot] = sc;
    uint64_t id                       = sc->id;
    summa_http_tls_scm__unlock();

    *out = summa_scheme_pair_make(summa_make_scheme_symbol("%summa-https-server"),
                                  summa_make_scheme_integer((int64_t)id));

cleanup:
    summa_crypto_wipe(seed, sizeof(seed));
    summa_http_tls_scm__der_list_free(&certs);
    return scm_err;
}

static SummaSchemeError summa_http_tls_scm__native_server_start([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("https-server-start! - expects 1 HTTPS server argument");
    SummaHttpTlsScmServer* sc = summa_http_tls_scm__lookup_server(&args->value[0]);
    if (!sc)
        return summa_make_error("https-server-start! - invalid or destroyed server handle");
    if (!summa_https_server_start(sc->c_srv))
        return summa_make_error("https-server-start! - failed binding or starting HTTPS server");
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_http_tls_scm__native_server_stop([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("https-server-stop! - expects 1 HTTPS server argument");
    SummaHttpTlsScmServer* sc = summa_http_tls_scm__lookup_server(&args->value[0]);
    if (!sc)
        return summa_make_error("https-server-stop! - invalid or destroyed server handle");
    summa_https_server_stop(sc->c_srv);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_http_tls_scm__native_server_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("https-server-port - expects 1 HTTPS server argument");
    SummaHttpTlsScmServer* sc = summa_http_tls_scm__lookup_server(&args->value[0]);
    if (!sc)
        return summa_make_error("https-server-port - invalid or destroyed server handle");
    *out = summa_make_scheme_integer((int64_t)summa_https_server_port(sc->c_srv));
    return summa_success();
}

static SummaSchemeError summa_http_tls_scm__native_server_running([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  [[maybe_unused]] void* userdata,
                                                                  SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("https-server-running? - expects 1 HTTPS server argument");
    SummaHttpTlsScmServer* sc = summa_http_tls_scm__lookup_server(&args->value[0]);
    if (!sc)
        return summa_make_error("https-server-running? - invalid or destroyed server handle");
    *out = summa_make_scheme_boolean(summa_https_server_is_running(sc->c_srv));
    return summa_success();
}

static SummaSchemeError summa_http_tls_scm__native_server_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("https-server-stats - expects 1 HTTPS server argument");
    SummaHttpTlsScmServer* sc = summa_http_tls_scm__lookup_server(&args->value[0]);
    if (!sc)
        return summa_make_error("https-server-stats - invalid or destroyed server handle");
    SummaHttpsServerStats st       = summa_https_server_stats(sc->c_srv);
    SummaSchemeValue      items[8] = {
        summa_http_tls_scm__make_assoc("port", summa_make_scheme_integer((int64_t)st.port)),
        summa_http_tls_scm__make_assoc("threads", summa_make_scheme_integer((int64_t)st.thread_count)),
        summa_http_tls_scm__make_assoc("accepted", summa_make_scheme_integer((int64_t)st.connections_accepted)),
        summa_http_tls_scm__make_assoc("tls-handshakes-ok", summa_make_scheme_integer((int64_t)st.tls_handshakes_ok)),
        summa_http_tls_scm__make_assoc("tls-handshakes-failed",
                                       summa_make_scheme_integer((int64_t)st.tls_handshakes_failed)),
        summa_http_tls_scm__make_assoc("handled", summa_make_scheme_integer((int64_t)st.requests_handled)),
        summa_http_tls_scm__make_assoc("keep-alive-reuses", summa_make_scheme_integer((int64_t)st.keep_alive_reuses)),
        summa_http_tls_scm__make_assoc("bad-requests", summa_make_scheme_integer((int64_t)st.bad_requests)),
    };
    *out = summa_scheme_list_from_array(items, 8u);
    return summa_success();
}

static SummaSchemeError summa_http_tls_scm__native_server_destroy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  [[maybe_unused]] void* userdata,
                                                                  SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("https-server-destroy! - expects 1 HTTPS server argument");

    const SummaSchemeValue* h  = &args->value[0];
    int64_t                 id = -1;
    if (h->type == SummaSchemePairType && h->value.pair && h->value.pair->car.type == SummaSchemeSymbolType &&
        h->value.pair->car.value.symbol.value &&
        strcmp(h->value.pair->car.value.symbol.value->value, "%summa-https-server") == 0 &&
        h->value.pair->cdr.type == SummaSchemeIntegerType) {
        id = h->value.pair->cdr.value.integer.value;
    }
    if (id <= 0)
        return summa_make_error("https-server-destroy! - invalid HTTPS server handle");

    SummaHttpTlsScmServer* target = nullptr;
    summa_http_tls_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_TLS_SCM_MAX_SERVERS; ++i) {
        if (SUMMA_HTTP_TLS_SCM__SERVERS[i] && SUMMA_HTTP_TLS_SCM__SERVERS[i]->id == (uint64_t)id) {
            target                         = SUMMA_HTTP_TLS_SCM__SERVERS[i];
            SUMMA_HTTP_TLS_SCM__SERVERS[i] = nullptr;
            break;
        }
    }
    summa_http_tls_scm__unlock();

    if (target) {
        summa_https_server_destroy(target->c_srv);
        summa_http_scheme_isolate_destroy(target->isolate);
        free(target);
    }
    *out = summa_make_scheme_boolean(target != nullptr);
    return summa_success();
}

/* ── Public Registration & Shutdown ───────────────────────────────────────── */

bool summa_http_tls_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"tls-generate-self-signed-cert", summa_http_tls_scm__native_gen_cert},
        {"tls-parse-cert", summa_http_tls_scm__native_parse_cert},
        {"make-https-server", summa_http_tls_scm__native_make_server},
        {"https-server-start!", summa_http_tls_scm__native_server_start},
        {"https-server-stop!", summa_http_tls_scm__native_server_stop},
        {"https-server-port", summa_http_tls_scm__native_server_port},
        {"https-server-running?", summa_http_tls_scm__native_server_running},
        {"https-server-stats", summa_http_tls_scm__native_server_stats},
        {"https-server-destroy!", summa_http_tls_scm__native_server_destroy},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    if (!summa_http_scheme_register_extension(summa_http_tls_scheme_register))
        return false;
    return summa_http_client_scheme_set_tls_hook(summa_http_tls_scm__dial_hook);
}

void summa_http_tls_scheme_shutdown_all(void) {
    for (size_t i = 0u; i < SUMMA_HTTP_TLS_SCM_MAX_SERVERS; ++i) {
        summa_http_tls_scm__lock();
        SummaHttpTlsScmServer* target  = SUMMA_HTTP_TLS_SCM__SERVERS[i];
        SUMMA_HTTP_TLS_SCM__SERVERS[i] = nullptr;
        summa_http_tls_scm__unlock();
        if (target) {
            summa_https_server_destroy(target->c_srv);
            summa_http_scheme_isolate_destroy(target->isolate);
            free(target);
        }
    }
}

#endif /* SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION */
