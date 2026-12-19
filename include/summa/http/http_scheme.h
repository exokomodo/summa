#ifndef SUMMA_HTTP_SCHEME_H
#define SUMMA_HTTP_SCHEME_H

/*
 * summa/http/http_scheme.h — (summa http) R7RS Scheme configuration, request/response s-expressions,
 *                            and worker-isolate handler runtime built on summa/http + summa/worker_pool.
 */

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/http/http.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif

typedef struct SummaHttpSchemeIsolate SummaHttpSchemeIsolate;

/* Creates a reusable worker-isolate descriptor by serializing a Scheme handler closure
 * or copying a Scheme source expression string. */
SummaHttpSchemeIsolate*
summa_http_scheme_isolate_create(const SummaSchemeValue* handler_arg, char* err_buf, size_t err_cap);
void  summa_http_scheme_isolate_destroy(SummaHttpSchemeIsolate* iso);
void* summa_http_scheme_isolate_worker_start(uint32_t worker_id, void* hook_ctx);
void  summa_http_scheme_isolate_worker_stop(uint32_t worker_id, void* worker_tls, void* hook_ctx);
void  summa_http_scheme_isolate_handle(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata);

typedef bool (*SummaHttpSchemeExtFn)(SummaSchemeEnvironment env);

/* Registers an extension callback invoked at the end of every summa_http_scheme_register()
 * call (including closure serialization probe and worker isolate VMs). Deduplicated, max 64. */
bool summa_http_scheme_register_extension(SummaHttpSchemeExtFn fn);

typedef bool (*SummaHttpSchemeStreamBodyFn)(SummaHttpConn* conn, int* out_err_status);
typedef bool (*SummaHttpSchemeStreamRespFn)(SummaHttpConn*          conn,
                                            const SummaSchemeValue* res_val,
                                            SummaHttpResponse*      resp);

/* Optional streaming hooks for extensions (e.g. summa/http/http_stream.h) so make-web-server
 * can stream file/chunked responses with O(buffer) peak RAM. */
bool summa_http_scheme_set_stream_body_reader(SummaHttpSchemeStreamBodyFn fn);
bool summa_http_scheme_register_stream_response_hook(SummaHttpSchemeStreamRespFn fn);

/* Registers (summa http) procedures and exports cleanly into `env`. */
bool summa_http_scheme_register(SummaSchemeEnvironment env);

/* Stops and frees any Scheme-managed web servers that are still active at process shutdown. */
void summa_http_scheme_shutdown_all(void);

#endif /* SUMMA_HTTP_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_HTTP_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE to be defined before including scheme.h"
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Portable Scheme Value / Closure Serializer ───────────────────────────── */

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpScmStrBuf;

static bool summa_http_sb_append_n(SummaHttpScmStrBuf* sb, const char* s, size_t n) {
    if (sb->len + n + 1u > sb->cap) {
        size_t ncap = sb->cap ? sb->cap * 2u : 512u;
        while (ncap < sb->len + n + 1u)
            ncap *= 2u;
        char* np = realloc(sb->data, ncap);
        if (!np)
            return false;
        sb->data = np;
        sb->cap  = ncap;
    }
    if (n > 0u && s)
        memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

static bool summa_http_sb_append(SummaHttpScmStrBuf* sb, const char* s) {
    return summa_http_sb_append_n(sb, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_http_sb_putc(SummaHttpScmStrBuf* sb, char c) {
    return summa_http_sb_append_n(sb, &c, 1u);
}

static bool summa_http_sym_needs_pipes(const char* s, size_t len) {
    if (!s || len == 0u)
        return true;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x21u || c >= 0x7fu || c == '(' || c == ')' || c == '[' || c == ']' || c == '"' || c == '\'' ||
            c == '`' || c == ',' || c == ';' || c == '|' || c == '\\') {
            return true;
        }
    }
    return false;
}

static bool summa_http_scm_write_sym(SummaHttpScmStrBuf* sb, const char* s, size_t len) {
    if (!summa_http_sym_needs_pipes(s, len))
        return summa_http_sb_append_n(sb, s, len);
    if (!summa_http_sb_putc(sb, '|'))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        char c = s[i];
        if (c == '|' || c == '\\') {
            if (!summa_http_sb_putc(sb, '\\'))
                return false;
        }
        if (!summa_http_sb_putc(sb, c))
            return false;
    }
    return summa_http_sb_putc(sb, '|');
}

static bool summa_http_scm_write_str(SummaHttpScmStrBuf* sb, const char* s, size_t len) {
    if (!summa_http_sb_putc(sb, '"'))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') {
            if (!summa_http_sb_append(sb, "\\\""))
                return false;
        } else if (c == '\\') {
            if (!summa_http_sb_append(sb, "\\\\"))
                return false;
        } else if (c == '\n') {
            if (!summa_http_sb_append(sb, "\\n"))
                return false;
        } else if (c == '\r') {
            if (!summa_http_sb_append(sb, "\\r"))
                return false;
        } else if (c == '\t') {
            if (!summa_http_sb_append(sb, "\\t"))
                return false;
        } else if (c < 0x20u || c == 0x7fu) {
            char hex[16];
            snprintf(hex, sizeof(hex), "\\x%x;", (unsigned)c);
            if (!summa_http_sb_append(sb, hex))
                return false;
        } else {
            if (!summa_http_sb_putc(sb, (char)c))
                return false;
        }
    }
    return summa_http_sb_putc(sb, '"');
}

static bool summa_http_scm_write_char(SummaHttpScmStrBuf* sb, uint32_t cp) {
    if (cp == '\n')
        return summa_http_sb_append(sb, "#\\newline");
    if (cp == '\t')
        return summa_http_sb_append(sb, "#\\tab");
    if (cp == '\r')
        return summa_http_sb_append(sb, "#\\return");
    if (cp == ' ')
        return summa_http_sb_append(sb, "#\\space");
    if (cp > 0x20u && cp < 0x7fu) {
        char buf[4] = {'#', '\\', (char)cp, '\0'};
        return summa_http_sb_append(sb, buf);
    }
    char hex[24];
    snprintf(hex, sizeof(hex), "#\\x%x", (unsigned)cp);
    return summa_http_sb_append(sb, hex);
}

static bool
summa_http_scm_write_val(SummaHttpScmStrBuf* sb, const SummaSchemeValue* val, bool quote_datum, int depth) {
    if (!val || depth > 96)
        return false;

    switch (val->type) {
    case SummaSchemeNullType:
        return summa_http_sb_append(sb, quote_datum ? "'()" : "()");
    case SummaSchemeBooleanType:
        return summa_http_sb_append(sb, val->value.boolean.value ? "#t" : "#f");
    case SummaSchemeCharacterType:
        return summa_http_scm_write_char(sb, val->value.character.value);
    case SummaSchemeIntegerType:
    case SummaSchemeFloatingType:
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType:
    case SummaSchemeComplexType: {
        char* s = summa_scheme_number_to_cstr(val, 10);
        if (!s)
            return false;
        bool ok = summa_http_sb_append(sb, s);
        free(s);
        return ok;
    }
    case SummaSchemeSymbolType: {
        if (!val->value.symbol.value)
            return false;
        if (quote_datum && !summa_http_sb_putc(sb, '\''))
            return false;
        return summa_http_scm_write_sym(sb, val->value.symbol.value->value, val->value.symbol.value->length);
    }
    case SummaSchemeStringType: {
        SummaString str = val->value.string.value;
        return summa_http_scm_write_str(sb, (str && str->value) ? str->value : "", str ? str->length : 0u);
    }
    case SummaSchemeBytevectorType: {
        SummaSchemeBytevectorData bv = val->value.bytevector.value;
        if (!summa_http_sb_append(sb, "#u8("))
            return false;
        for (size_t i = 0u; bv && i < bv->length; ++i) {
            char num[16];
            snprintf(num, sizeof(num), "%s%u", i > 0u ? " " : "", (unsigned)bv->data[i]);
            if (!summa_http_sb_append(sb, num))
                return false;
        }
        return summa_http_sb_putc(sb, ')');
    }
    case SummaSchemeVectorType: {
        SummaList vec = val->value.vector.value;
        if (quote_datum && !summa_http_sb_putc(sb, '\''))
            return false;
        if (!summa_http_sb_append(sb, "#("))
            return false;
        for (size_t i = 0u; vec && i < vec->length; ++i) {
            if (i > 0u && !summa_http_sb_putc(sb, ' '))
                return false;
            if (!summa_http_scm_write_val(sb, &vec->value[i], false, depth + 1))
                return false;
        }
        return summa_http_sb_putc(sb, ')');
    }
    case SummaSchemePairType: {
        if (!val->value.pair)
            return false;
        if (quote_datum && !summa_http_sb_putc(sb, '\''))
            return false;
        if (!summa_http_sb_putc(sb, '('))
            return false;
        const struct SummaSchemePair_t* p = val->value.pair;
        if (!summa_http_scm_write_val(sb, &p->car, false, depth + 1))
            return false;
        SummaSchemeValue cur = p->cdr;
        int              len = 1;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            if (++len > 4096)
                return false;
            if (!summa_http_sb_putc(sb, ' '))
                return false;
            if (!summa_http_scm_write_val(sb, &cur.value.pair->car, false, depth + 1))
                return false;
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            if (!summa_http_sb_append(sb, " . "))
                return false;
            if (!summa_http_scm_write_val(sb, &cur, false, depth + 1))
                return false;
        }
        return summa_http_sb_putc(sb, ')');
    }
    case SummaSchemeProcedureType: {
        SummaSchemeProcedure p = val->value.procedure;
        if (!p || p->is_static || p->native != nullptr || !p->body)
            return false;
        if (!summa_http_sb_append(sb, "(lambda "))
            return false;
        size_t bc = p->bindings ? p->bindings->length : 0u;
        if (p->rest_param && bc == 0u) {
            if (!summa_http_scm_write_sym(sb, p->rest_param->value, p->rest_param->length))
                return false;
        } else {
            if (!summa_http_sb_putc(sb, '('))
                return false;
            for (size_t i = 0u; i < bc; ++i) {
                if (i > 0u && !summa_http_sb_putc(sb, ' '))
                    return false;
                SummaSchemeSymbolName sym = p->bindings->value[i].value;
                if (!summa_http_scm_write_sym(sb, sym->value, sym->length))
                    return false;
            }
            if (p->rest_param) {
                if (!summa_http_sb_append(sb, " . "))
                    return false;
                if (!summa_http_scm_write_sym(sb, p->rest_param->value, p->rest_param->length))
                    return false;
            }
            if (!summa_http_sb_putc(sb, ')'))
                return false;
        }
        for (size_t i = 0u; i < p->body->length; ++i) {
            if (!summa_http_sb_putc(sb, ' '))
                return false;
            if (!summa_http_scm_write_val(sb, &p->body->value[i], false, depth + 1))
                return false;
        }
        return summa_http_sb_putc(sb, ')');
    }
    default:
        return false;
    }
}

static bool
summa_http_scm_serialize_closure(SummaSchemeProcedure handler_proc, char** out_bootstrap, char** out_handler_expr) {
    if (!handler_proc || !handler_proc->body || handler_proc->is_static || handler_proc->native)
        return false;

    /* Collect closure ancestor chain [root (parent == nullptr) ... innermost (handler_proc->closure)]. */
    SummaSchemeEnvironment chain[64];
    size_t                 chain_len = 0u;
    for (SummaSchemeEnvironment e = handler_proc->closure; e && chain_len < 64u; e = e->parent)
        chain[chain_len++] = e;

    SummaSchemeEnvironment probe = summa_scheme_environment_make_global();
    if (!probe)
        return false;
    summa_http_scheme_register(probe);

    SummaHttpScmStrBuf boot = {0};
    if (chain_len > 0u) {
        SummaSchemeEnvironment root = chain[chain_len - 1u];
        /* Emit non-procedure values first, then user helper procedures. */
        for (int pass = 0; pass < 2; ++pass) {
            for (size_t i = 0u; i < root->bindings.length; ++i) {
                const SummaSchemeBinding* b = &root->bindings.value[i];
                if (!b->name)
                    continue;
                bool is_proc = (b->value.type == SummaSchemeProcedureType);
                if ((pass == 0 && is_proc) || (pass == 1 && !is_proc))
                    continue;

                SummaSchemeBinding probe_b = {0};
                SummaSchemeError   ge      = summa_scheme_environment_get_name(probe, b->name, &probe_b);
                if (!ge.had)
                    continue;

                SummaHttpScmStrBuf def = {0};
                if (!summa_http_sb_append(&def, "(define ") ||
                    !summa_http_scm_write_sym(&def, b->name->value, b->name->length) ||
                    !summa_http_sb_putc(&def, ' ') || !summa_http_scm_write_val(&def, &b->value, true, 0) ||
                    !summa_http_sb_append(&def, ")\n")) {
                    free(def.data);
                    continue;
                }
                summa_http_sb_append(&boot, def.data);
                free(def.data);
            }
        }
    }
    summa_scheme_environment_release(probe);
    summa_scheme_collect_cycles();

    /* Wrap inner lexical frames (chain[chain_len - 2] down to chain[0]) around handler lambda. */
    SummaHttpScmStrBuf hexpr = {0};
    size_t             lets  = 0u;
    if (chain_len > 1u) {
        for (size_t idx = chain_len - 1u; idx > 0u; --idx) {
            SummaSchemeEnvironment f         = chain[idx - 1u];
            SummaHttpScmStrBuf     frame_buf = {0};
            summa_http_sb_append(&frame_buf, "(let (");
            size_t emitted = 0u;
            for (size_t j = 0u; j < f->bindings.length; ++j) {
                const SummaSchemeBinding* b = &f->bindings.value[j];
                if (!b->name)
                    continue;
                SummaHttpScmStrBuf one = {0};
                if (!summa_http_sb_putc(&one, '(') ||
                    !summa_http_scm_write_sym(&one, b->name->value, b->name->length) ||
                    !summa_http_sb_putc(&one, ' ') || !summa_http_scm_write_val(&one, &b->value, true, 0) ||
                    !summa_http_sb_putc(&one, ')')) {
                    free(one.data);
                    continue;
                }
                if (emitted > 0u)
                    summa_http_sb_putc(&frame_buf, ' ');
                summa_http_sb_append(&frame_buf, one.data);
                free(one.data);
                emitted++;
            }
            if (emitted > 0u) {
                summa_http_sb_append(&frame_buf, ") ");
                summa_http_sb_append(&hexpr, frame_buf.data);
                lets++;
            }
            free(frame_buf.data);
        }
    }

    SummaSchemeValue hval = {.type = SummaSchemeProcedureType, .value.procedure = handler_proc};
    if (!summa_http_scm_write_val(&hexpr, &hval, false, 0)) {
        free(boot.data);
        free(hexpr.data);
        return false;
    }
    for (size_t i = 0u; i < lets; ++i)
        summa_http_sb_putc(&hexpr, ')');

    *out_bootstrap    = boot.data ? boot.data : strdup("");
    *out_handler_expr = hexpr.data;
    return (*out_bootstrap != nullptr && *out_handler_expr != nullptr);
}

/* ── Server Registry & Worker Isolates ────────────────────────────────────── */

typedef struct SummaHttpWorkerVm {
    SummaSchemeEnvironment env;
    SummaSchemeValue       handler_val;
    bool                   ok;
    char                   init_err[256];
} SummaHttpWorkerVm;

struct SummaHttpSchemeIsolate {
    char* bootstrap_src;
    char* handler_expr;
};

typedef struct SummaHttpScmServer {
    uint64_t                id;
    SummaHttpServer*        c_srv;
    SummaHttpSchemeIsolate* isolate;
} SummaHttpScmServer;

#define SUMMA_HTTP_SCM_MAX_SERVERS 64u
#define SUMMA_HTTP_SCM_MAX_EXTS 64u

static SummaHttpScmServer*         SUMMA_HTTP_SCM_SERVERS[SUMMA_HTTP_SCM_MAX_SERVERS] = {nullptr};
static uint64_t                    SUMMA_HTTP_SCM_NEXT_ID                             = 1u;
static SummaHttpSchemeExtFn        SUMMA_HTTP_SCM_EXTS[SUMMA_HTTP_SCM_MAX_EXTS]       = {nullptr};
static size_t                      SUMMA_HTTP_SCM_EXT_COUNT                           = 0u;
static SummaHttpSchemeStreamBodyFn SUMMA_HTTP_SCM_STREAM_BODY_FN                      = nullptr;
static SummaHttpSchemeStreamRespFn SUMMA_HTTP_SCM_RESP_HOOKS[SUMMA_HTTP_SCM_MAX_EXTS] = {nullptr};
static size_t                      SUMMA_HTTP_SCM_RESP_HOOK_COUNT                     = 0u;

#if SUMMA_WP_C11_THREADS
static mtx_t     SUMMA_HTTP_SCM_MU;
static once_flag SUMMA_HTTP_SCM_ONCE = ONCE_FLAG_INIT;
static void      summa_http_scm_mu_init(void) {
    mtx_init(&SUMMA_HTTP_SCM_MU, mtx_plain);
}
static void summa_http_scm_lock(void) {
    call_once(&SUMMA_HTTP_SCM_ONCE, summa_http_scm_mu_init);
    mtx_lock(&SUMMA_HTTP_SCM_MU);
}
static void summa_http_scm_unlock(void) {
    mtx_unlock(&SUMMA_HTTP_SCM_MU);
}
#else
static pthread_mutex_t SUMMA_HTTP_SCM_MU = PTHREAD_MUTEX_INITIALIZER;
static void            summa_http_scm_lock(void) {
    pthread_mutex_lock(&SUMMA_HTTP_SCM_MU);
}
static void summa_http_scm_unlock(void) {
    pthread_mutex_unlock(&SUMMA_HTTP_SCM_MU);
}
#endif

static SummaHttpScmServer* summa_http_scm_lookup(const SummaSchemeValue* handle_val) {
    if (!handle_val)
        return nullptr;
    int64_t id = -1;
    if (handle_val->type == SummaSchemePairType && handle_val->value.pair) {
        const struct SummaSchemePair_t* p = handle_val->value.pair;
        if (p->car.type == SummaSchemeSymbolType && p->car.value.symbol.value &&
            strcmp(p->car.value.symbol.value->value, "%summa-web-server") == 0 &&
            p->cdr.type == SummaSchemeIntegerType) {
            id = p->cdr.value.integer.value;
        }
    }
    if (id <= 0)
        return nullptr;

    summa_http_scm_lock();
    SummaHttpScmServer* found = nullptr;
    for (size_t i = 0u; i < SUMMA_HTTP_SCM_MAX_SERVERS; ++i) {
        if (SUMMA_HTTP_SCM_SERVERS[i] && SUMMA_HTTP_SCM_SERVERS[i]->id == (uint64_t)id) {
            found = SUMMA_HTTP_SCM_SERVERS[i];
            break;
        }
    }
    summa_http_scm_unlock();
    return found;
}

SummaHttpSchemeIsolate*
summa_http_scheme_isolate_create(const SummaSchemeValue* handler_arg, char* err_buf, size_t err_cap) {
    if (!handler_arg) {
        if (err_buf && err_cap > 0u)
            snprintf(err_buf, err_cap, "config requires 'handler'");
        return nullptr;
    }

    char* bootstrap = nullptr;
    char* hexpr     = nullptr;
    if (handler_arg->type == SummaSchemeProcedureType && handler_arg->value.procedure) {
        if (!summa_http_scm_serialize_closure(handler_arg->value.procedure, &bootstrap, &hexpr)) {
            free(bootstrap);
            free(hexpr);
            if (err_buf && err_cap > 0u)
                snprintf(err_buf, err_cap, "failed serializing Scheme handler closure");
            return nullptr;
        }
    } else if (handler_arg->type == SummaSchemeStringType && handler_arg->value.string.value &&
               handler_arg->value.string.value->value) {
        bootstrap = summa_http_strdup_n("", 0u);
        hexpr = summa_http_strdup_n(handler_arg->value.string.value->value, handler_arg->value.string.value->length);
        if (!bootstrap || !hexpr) {
            free(bootstrap);
            free(hexpr);
            if (err_buf && err_cap > 0u)
                snprintf(err_buf, err_cap, "out of memory");
            return nullptr;
        }
    } else {
        if (err_buf && err_cap > 0u)
            snprintf(err_buf, err_cap, "'handler must be a procedure or Scheme source string");
        return nullptr;
    }

    SummaHttpSchemeIsolate* iso = calloc(1u, sizeof(*iso));
    if (!iso) {
        free(bootstrap);
        free(hexpr);
        if (err_buf && err_cap > 0u)
            snprintf(err_buf, err_cap, "out of memory");
        return nullptr;
    }
    iso->bootstrap_src = bootstrap;
    iso->handler_expr  = hexpr;
    return iso;
}

void summa_http_scheme_isolate_destroy(SummaHttpSchemeIsolate* iso) {
    if (!iso)
        return;
    free(iso->bootstrap_src);
    free(iso->handler_expr);
    free(iso);
}

void* summa_http_scheme_isolate_worker_start(uint32_t worker_id, void* hook_ctx) {
    (void)worker_id;
    SummaHttpSchemeIsolate* iso = hook_ctx;
    SummaHttpWorkerVm*      vm  = calloc(1u, sizeof(*vm));
    if (!vm)
        return nullptr;

    vm->handler_val = summa_make_scheme_unspecified();
    vm->env         = summa_scheme_environment_make_global();
    if (!vm->env || !summa_http_scheme_register(vm->env)) {
        snprintf(vm->init_err, sizeof(vm->init_err), "failed creating worker Scheme environment");
        return vm;
    }

    if (iso && iso->bootstrap_src && *iso->bootstrap_src) {
        SummaSchemeValue tmp = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(vm->env, iso->bootstrap_src, &tmp);
        summa_scheme_value_free(&tmp);
        if (err.had) {
            snprintf(vm->init_err, sizeof(vm->init_err), "bootstrap error: %.200s", err.message ? err.message : "");
            return vm;
        }
    }

    SummaSchemeError herr =
        summa_scheme_eval_cstr(vm->env, (iso && iso->handler_expr) ? iso->handler_expr : "", &vm->handler_val);
    if (herr.had || vm->handler_val.type != SummaSchemeProcedureType || !vm->handler_val.value.procedure) {
        snprintf(vm->init_err,
                 sizeof(vm->init_err),
                 "handler compile error: %.200s",
                 herr.had && herr.message ? herr.message : "handler is not a procedure");
        return vm;
    }

    vm->ok = true;
    return vm;
}

void summa_http_scheme_isolate_worker_stop(uint32_t worker_id, void* worker_tls, void* hook_ctx) {
    (void)worker_id;
    (void)hook_ctx;
    SummaHttpWorkerVm* vm = worker_tls;
    if (!vm)
        return;
    summa_scheme_value_free(&vm->handler_val);
    if (vm->env)
        summa_scheme_environment_release(vm->env);
    summa_scheme_collect_cycles();
    free(vm);
}

static SummaSchemeValue summa_http_make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static SummaSchemeValue summa_http_req_to_scheme(const SummaHttpRequest* req) {
    SummaSchemeValue hdrs = summa_make_scheme_null();
    for (size_t i = req->header_count; i > 0u; --i) {
        const SummaHttpHeader* h     = &req->headers[i - 1u];
        SummaSchemeValue       entry = summa_scheme_pair_make(summa_make_scheme_string(h->name ? h->name : ""),
                                                              summa_make_scheme_string(h->value ? h->value : ""));
        hdrs                         = summa_scheme_pair_make(entry, hdrs);
    }

    SummaSchemeValue body_val = {
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(req->body ? req->body : "", req->body_len),
    };

    SummaSchemeValue items[8] = {
        summa_http_make_assoc("method", summa_make_scheme_string(req->method ? req->method : "")),
        summa_http_make_assoc("path", summa_make_scheme_string(req->path ? req->path : "/")),
        summa_http_make_assoc("query", summa_make_scheme_string(req->query ? req->query : "")),
        summa_http_make_assoc("target", summa_make_scheme_string(req->raw_target ? req->raw_target : "/")),
        summa_http_make_assoc("version", summa_make_scheme_string(req->version ? req->version : "HTTP/1.1")),
        summa_http_make_assoc("headers", hdrs),
        summa_http_make_assoc("body", body_val),
        summa_http_make_assoc("remote", summa_make_scheme_string(req->remote_addr)),
    };
    return summa_scheme_list_from_array(items, 8u);
}

static bool summa_http_key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return strcmp(k->value.symbol.value->value, target) == 0;
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    /* Support both `(key . val)` and `(key val)`! */
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static void summa_http_apply_scheme_response(const SummaSchemeValue* val, SummaHttpResponse* resp) {
    if (!val || val->type != SummaSchemePairType) {
        if (val && val->type == SummaSchemeStringType && val->value.string.value) {
            resp->status = 200;
            summa_http_response_set_body(resp,
                                         val->value.string.value->value ? val->value.string.value->value : "",
                                         val->value.string.value->length);
        } else {
            resp->status = 500;
            summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
            summa_http_response_set_body_cstr(resp, "Handler must return response s-expression alist\n");
        }
        return;
    }

    SummaSchemeValue cur = *val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_entry_val(entry, &tmp);
            if (v && summa_http_key_matches(key, "status")) {
                int64_t code = 200;
                if (summa_scheme_number_to_i64(v, &code) && code >= 100 && code <= 599)
                    resp->status = (int)code;
            } else if (v && summa_http_key_matches(key, "body")) {
                if (v->type == SummaSchemeStringType && v->value.string.value) {
                    summa_http_response_set_body(resp,
                                                 v->value.string.value->value ? v->value.string.value->value : "",
                                                 v->value.string.value->length);
                } else if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
                    summa_http_response_set_body(
                        resp, (const char*)v->value.bytevector.value->data, v->value.bytevector.value->length);
                } else if (v->type == SummaSchemeNullType ||
                           (v->type == SummaSchemeBooleanType && !v->value.boolean.value)) {
                    summa_http_response_set_body_cstr(resp, "");
                }
            } else if (summa_http_key_matches(key, "headers")) {
                SummaSchemeValue hc = entry->value.pair->cdr;
                if (hc.type == SummaSchemePairType && hc.value.pair &&
                    hc.value.pair->cdr.type == SummaSchemeNullType &&
                    (hc.value.pair->car.type == SummaSchemeNullType ||
                     (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
                      hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
                    hc = hc.value.pair->car;
                }
                while (hc.type == SummaSchemePairType && hc.value.pair) {
                    const SummaSchemeValue* he = &hc.value.pair->car;
                    if (he->type == SummaSchemePairType && he->value.pair) {
                        const char*             hk  = nullptr;
                        SummaSchemeValue        hvs = {0};
                        const SummaSchemeValue* hv  = summa_http_entry_val(he, &hvs);
                        const SummaSchemeValue* hke = &he->value.pair->car;
                        if (hke->type == SummaSchemeStringType && hke->value.string.value)
                            hk = hke->value.string.value->value;
                        else if (hke->type == SummaSchemeSymbolType && hke->value.symbol.value)
                            hk = hke->value.symbol.value->value;
                        if (hk && hv) {
                            if (hv->type == SummaSchemeStringType && hv->value.string.value &&
                                hv->value.string.value->value) {
                                summa_http_response_set_header(resp, hk, hv->value.string.value->value);
                            } else {
                                char* ns = summa_scheme_number_to_cstr(hv, 10);
                                if (ns) {
                                    summa_http_response_set_header(resp, hk, ns);
                                    free(ns);
                                }
                            }
                        }
                    }
                    hc = hc.value.pair->cdr;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }
}

static void summa_http_scm_invoke_worker(SummaHttpConn*          conn,
                                         const SummaHttpRequest* req,
                                         SummaHttpResponse*      resp,
                                         void*                   worker_tls) {
    SummaHttpWorkerVm* vm = worker_tls;
    if (!vm || !vm->ok || vm->handler_val.type != SummaSchemeProcedureType || !vm->handler_val.value.procedure) {
        resp->status = 500;
        summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
        summa_http_response_set_body_cstr(resp,
                                          (vm && vm->init_err[0]) ? vm->init_err : "Worker Scheme VM unavailable\n");
        return;
    }

    SummaSchemeValue req_val    = summa_http_req_to_scheme(req);
    SummaSchemeValue arg_arr[1] = {req_val};
    SummaList_t      args       = {.value = arg_arr, .length = 1u, .capacity = 1u};
    SummaSchemeValue res_val    = summa_make_scheme_unspecified();

    SummaSchemeError err = summa_scheme_call_procedure(vm->env, vm->handler_val.value.procedure, &args, &res_val);
    summa_scheme_value_free(&req_val);

    if (err.had) {
        resp->status = 500;
        summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
        char msg[1200];
        snprintf(
            msg, sizeof(msg), "500 Internal Server Error: %.1024s\n", err.message ? err.message : "handler error");
        summa_http_response_set_body_cstr(resp, msg);
    } else {
        bool handled = false;
        if (conn) {
            SummaHttpSchemeStreamRespFn hooks[SUMMA_HTTP_SCM_MAX_EXTS];
            size_t                      hook_count = 0u;
            summa_http_scm_lock();
            hook_count = SUMMA_HTTP_SCM_RESP_HOOK_COUNT;
            for (size_t i = 0u; i < hook_count; ++i)
                hooks[i] = SUMMA_HTTP_SCM_RESP_HOOKS[i];
            summa_http_scm_unlock();
            for (size_t i = 0u; i < hook_count; ++i) {
                if (hooks[i](conn, &res_val, resp)) {
                    handled = true;
                    break;
                }
            }
        }
        if (!handled)
            summa_http_apply_scheme_response(&res_val, resp);
    }
    summa_scheme_value_free(&res_val);
    if (summa_scheme_gc_live_count() > 256u)
        summa_scheme_collect_cycles();
}

void summa_http_scheme_isolate_handle(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)userdata;
    summa_http_scm_invoke_worker(nullptr, req, resp, worker_tls);
}

static void summa_http_scm_c_stream_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)userdata;
    SummaHttpSchemeStreamBodyFn body_fn = nullptr;
    summa_http_scm_lock();
    body_fn = SUMMA_HTTP_SCM_STREAM_BODY_FN;
    summa_http_scm_unlock();

    if (body_fn) {
        int body_err = 0;
        if (!body_fn(conn, &body_err)) {
            resp->status = (body_err >= 400 && body_err <= 599) ? body_err : 400;
            summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
            summa_http_response_set_body_cstr(resp, summa_http_status_reason(resp->status));
            return;
        }
    }
    summa_http_scm_invoke_worker(conn, conn->req, resp, worker_tls);
}

/* ── Native Scheme Primitives for Server Config & Lifecycle ───────────────── */

static SummaSchemeError summa_http_native_make_server([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemePairType)
        return summa_make_error("make-web-server - expects 1 config alist argument");

    SummaHttpServerConfig   cfg           = summa_http_server_config_default();
    char                    host_buf[256] = "127.0.0.1";
    const SummaSchemeValue* handler_arg   = nullptr;

    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_entry_val(entry, &tmp);
            if (v) {
                if (summa_http_key_matches(key, "host") || summa_http_key_matches(key, "hostname")) {
                    if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                        snprintf(host_buf, sizeof(host_buf), "%.255s", v->value.string.value->value);
                        cfg.host = host_buf;
                    }
                } else if (summa_http_key_matches(key, "port")) {
                    int64_t p = 8080;
                    if (summa_scheme_number_to_i64(v, &p) && p >= 0 && p <= 65535)
                        cfg.port = (uint16_t)p;
                } else if (summa_http_key_matches(key, "threads") || summa_http_key_matches(key, "thread-count")) {
                    int64_t tc = 4;
                    if (summa_scheme_number_to_i64(v, &tc) && tc > 0 && tc <= 256)
                        cfg.thread_count = (uint32_t)tc;
                } else if (summa_http_key_matches(key, "queue-cap") || summa_http_key_matches(key, "queue-capacity")) {
                    int64_t qc = 256;
                    if (summa_scheme_number_to_i64(v, &qc) && qc > 0)
                        cfg.queue_capacity = (size_t)qc;
                } else if (summa_http_key_matches(key, "backlog")) {
                    int64_t bl = 128;
                    if (summa_scheme_number_to_i64(v, &bl) && bl > 0)
                        cfg.backlog = (int)bl;
                } else if (summa_http_key_matches(key, "max-header-bytes")) {
                    int64_t mh = 65536;
                    if (summa_scheme_number_to_i64(v, &mh) && mh > 0)
                        cfg.max_header_bytes = (size_t)mh;
                } else if (summa_http_key_matches(key, "max-body-bytes")) {
                    int64_t mb = 4 * 1024 * 1024;
                    if (summa_scheme_number_to_i64(v, &mb) && mb >= 0)
                        cfg.max_body_bytes = (size_t)mb;
                } else if (summa_http_key_matches(key, "read-timeout-ms")) {
                    int64_t tm = 5000;
                    if (summa_scheme_number_to_i64(v, &tm) && tm > 0)
                        cfg.read_timeout_ms = (int)tm;
                } else if (summa_http_key_matches(key, "keep-alive") || summa_http_key_matches(key, "keep-alive?")) {
                    if (v->type == SummaSchemeBooleanType)
                        cfg.keep_alive = v->value.boolean.value;
                } else if (summa_http_key_matches(key, "keep-alive-timeout-ms")) {
                    int64_t ka_tm = 5000;
                    if (summa_scheme_number_to_i64(v, &ka_tm) && ka_tm > 0)
                        cfg.keep_alive_timeout_ms = (int)ka_tm;
                } else if (summa_http_key_matches(key, "keep-alive-max-requests")) {
                    int64_t ka_max = 100;
                    if (summa_scheme_number_to_i64(v, &ka_max) && ka_max > 0)
                        cfg.keep_alive_max_requests = (uint32_t)ka_max;
                } else if (summa_http_key_matches(key, "max-idle-connections")) {
                    int64_t mic = 128;
                    if (summa_scheme_number_to_i64(v, &mic) && mic >= 0)
                        cfg.max_idle_connections = (size_t)mic;
                } else if (summa_http_key_matches(key, "handler")) {
                    handler_arg = &entry->value.pair->cdr;
                    /* Unwrap `(handler proc)` 2-element list form if present */
                    if (handler_arg->type == SummaSchemePairType && handler_arg->value.pair &&
                        handler_arg->value.pair->cdr.type == SummaSchemeNullType) {
                        handler_arg = &handler_arg->value.pair->car;
                    }
                }
            }
        }
        cur = cur.value.pair->cdr;
    }

    if (!handler_arg)
        return summa_make_error("make-web-server - config requires 'handler'");

    char                    iso_err[256] = {0};
    SummaHttpSchemeIsolate* iso          = summa_http_scheme_isolate_create(handler_arg, iso_err, sizeof(iso_err));
    if (!iso) {
        static _Thread_local char err_buf[320];
        snprintf(err_buf, sizeof(err_buf), "make-web-server - %s", iso_err[0] ? iso_err : "invalid handler");
        return summa_make_error(err_buf);
    }

    SummaHttpScmServer* sc = calloc(1u, sizeof(*sc));
    if (!sc) {
        summa_http_scheme_isolate_destroy(iso);
        return summa_make_error("make-web-server - out of memory");
    }
    sc->isolate     = iso;
    bool use_stream = false;
    summa_http_scm_lock();
    use_stream = (SUMMA_HTTP_SCM_STREAM_BODY_FN != nullptr && SUMMA_HTTP_SCM_RESP_HOOK_COUNT > 0u);
    summa_http_scm_unlock();
    if (use_stream)
        cfg.stream_handler = summa_http_scm_c_stream_handler;
    else
        cfg.handler = summa_http_scheme_isolate_handle;
    cfg.on_worker_start = summa_http_scheme_isolate_worker_start;
    cfg.on_worker_stop  = summa_http_scheme_isolate_worker_stop;
    cfg.worker_hook_ctx = sc->isolate;
    sc->c_srv           = summa_http_server_create(&cfg);
    if (!sc->c_srv) {
        summa_http_scheme_isolate_destroy(sc->isolate);
        free(sc);
        return summa_make_error("make-web-server - failed initializing HTTP server");
    }

    summa_http_scm_lock();
    size_t slot = SUMMA_HTTP_SCM_MAX_SERVERS;
    for (size_t i = 0u; i < SUMMA_HTTP_SCM_MAX_SERVERS; ++i) {
        if (!SUMMA_HTTP_SCM_SERVERS[i]) {
            slot = i;
            break;
        }
    }
    if (slot == SUMMA_HTTP_SCM_MAX_SERVERS) {
        summa_http_scm_unlock();
        summa_http_server_destroy(sc->c_srv);
        summa_http_scheme_isolate_destroy(sc->isolate);
        free(sc);
        return summa_make_error("make-web-server - too many active servers");
    }
    sc->id                       = SUMMA_HTTP_SCM_NEXT_ID++;
    SUMMA_HTTP_SCM_SERVERS[slot] = sc;
    summa_http_scm_unlock();

    *out = summa_scheme_pair_make(summa_make_scheme_symbol("%summa-web-server"),
                                  summa_make_scheme_integer((int64_t)sc->id));
    return summa_success();
}

static SummaSchemeError summa_http_native_server_start([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("web-server-start! - expects 1 server argument");
    SummaHttpScmServer* sc = summa_http_scm_lookup(&args->value[0]);
    if (!sc)
        return summa_make_error("web-server-start! - invalid or destroyed server handle");
    if (!summa_http_server_start(sc->c_srv))
        return summa_make_error("web-server-start! - failed binding or starting server");
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_http_native_server_stop([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("web-server-stop! - expects 1 server argument");
    SummaHttpScmServer* sc = summa_http_scm_lookup(&args->value[0]);
    if (!sc)
        return summa_make_error("web-server-stop! - invalid or destroyed server handle");
    summa_http_server_stop(sc->c_srv);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_http_native_server_port([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("web-server-port - expects 1 server argument");
    SummaHttpScmServer* sc = summa_http_scm_lookup(&args->value[0]);
    if (!sc)
        return summa_make_error("web-server-port - invalid or destroyed server handle");
    *out = summa_make_scheme_integer((int64_t)summa_http_server_port(sc->c_srv));
    return summa_success();
}

static SummaSchemeError summa_http_native_server_running([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("web-server-running? - expects 1 server argument");
    SummaHttpScmServer* sc = summa_http_scm_lookup(&args->value[0]);
    if (!sc)
        return summa_make_error("web-server-running? - invalid or destroyed server handle");
    *out = summa_make_scheme_boolean(summa_http_server_is_running(sc->c_srv));
    return summa_success();
}

static SummaSchemeError summa_http_native_server_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("web-server-stats - expects 1 server argument");
    SummaHttpScmServer* sc = summa_http_scm_lookup(&args->value[0]);
    if (!sc)
        return summa_make_error("web-server-stats - invalid or destroyed server handle");
    SummaHttpServerStats st        = summa_http_server_stats(sc->c_srv);
    SummaSchemeValue     items[11] = {
        summa_http_make_assoc("port", summa_make_scheme_integer((int64_t)st.port)),
        summa_http_make_assoc("threads", summa_make_scheme_integer((int64_t)st.thread_count)),
        summa_http_make_assoc("accepted", summa_make_scheme_integer((int64_t)st.connections_accepted)),
        summa_http_make_assoc("handled", summa_make_scheme_integer((int64_t)st.requests_handled)),
        summa_http_make_assoc("bad-requests", summa_make_scheme_integer((int64_t)st.bad_requests)),
        summa_http_make_assoc("overloaded", summa_make_scheme_integer((int64_t)st.overloaded_503)),
        summa_http_make_assoc("submitted", summa_make_scheme_integer((int64_t)st.pool.submitted)),
        summa_http_make_assoc("completed", summa_make_scheme_integer((int64_t)st.pool.completed)),
        summa_http_make_assoc("rejected", summa_make_scheme_integer((int64_t)st.pool.rejected)),
        summa_http_make_assoc("keep-alive-reuses", summa_make_scheme_integer((int64_t)st.keep_alive_reuses)),
        summa_http_make_assoc("idle-keep-alive", summa_make_scheme_integer((int64_t)st.active_idle_keepalive)),
    };
    *out = summa_scheme_list_from_array(items, 11u);
    return summa_success();
}

static SummaSchemeError summa_http_native_server_destroy([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("web-server-destroy! - expects 1 server argument");

    const SummaSchemeValue* h  = &args->value[0];
    int64_t                 id = -1;
    if (h->type == SummaSchemePairType && h->value.pair && h->value.pair->car.type == SummaSchemeSymbolType &&
        h->value.pair->car.value.symbol.value &&
        strcmp(h->value.pair->car.value.symbol.value->value, "%summa-web-server") == 0 &&
        h->value.pair->cdr.type == SummaSchemeIntegerType) {
        id = h->value.pair->cdr.value.integer.value;
    }
    if (id <= 0)
        return summa_make_error("web-server-destroy! - invalid server handle");

    SummaHttpScmServer* target = nullptr;
    summa_http_scm_lock();
    for (size_t i = 0u; i < SUMMA_HTTP_SCM_MAX_SERVERS; ++i) {
        if (SUMMA_HTTP_SCM_SERVERS[i] && SUMMA_HTTP_SCM_SERVERS[i]->id == (uint64_t)id) {
            target                    = SUMMA_HTTP_SCM_SERVERS[i];
            SUMMA_HTTP_SCM_SERVERS[i] = nullptr;
            break;
        }
    }
    summa_http_scm_unlock();

    if (target) {
        summa_http_server_destroy(target->c_srv);
        summa_http_scheme_isolate_destroy(target->isolate);
        free(target);
    }
    *out = summa_make_scheme_boolean(target != nullptr);
    return summa_success();
}

static const char* const SUMMA_HTTP_SCHEME_PRELUDES[] = {
    "(define (summa-http-assoc-ref alist key default)\n"
    "  (let ((p (assq key alist)))\n"
    "    (if p (cdr p) default)))\n"
    "(define (http-request-method req) (summa-http-assoc-ref req 'method \"\"))\n"
    "(define (http-request-path req) (summa-http-assoc-ref req 'path \"/\"))\n"
    "(define (http-request-query req) (summa-http-assoc-ref req 'query \"\"))\n"
    "(define (http-request-target req) (summa-http-assoc-ref req 'target \"/\"))\n"
    "(define (http-request-version req) (summa-http-assoc-ref req 'version \"HTTP/1.1\"))\n"
    "(define (http-request-headers req) (summa-http-assoc-ref req 'headers '()))\n"
    "(define (http-request-body req) (summa-http-assoc-ref req 'body \"\"))\n"
    "(define (http-request-remote req) (summa-http-assoc-ref req 'remote \"\"))\n"
    "(define (http-request-header req name)\n"
    "  (let loop ((hs (http-request-headers req)))\n"
    "    (if (null? hs)\n"
    "        #f\n"
    "        (if (string-ci=? (caar hs) name)\n"
    "            (cdar hs)\n"
    "            (loop (cdr hs))))))\n"
    "\n"
    "(define (http-response . args)\n"
    "  (cond\n"
    "    ((null? args) (list (cons 'status 200) (cons 'headers '()) (cons 'body \"\")))\n"
    "    ((null? (cdr args)) (list (cons 'status 200) (cons 'headers '()) (cons 'body (car args))))\n"
    "    ((null? (cddr args)) (list (cons 'status (car args)) (cons 'headers '()) (cons 'body (cadr args))))\n"
    "    (else (list (cons 'status (car args)) (cons 'headers (cadr args)) (cons 'body (caddr args))))))\n"
    "\n"
    "(define (http-response-with-status resp status)\n"
    "  (list (cons 'status status)\n"
    "        (cons 'headers (summa-http-assoc-ref resp 'headers '()))\n"
    "        (cons 'body (summa-http-assoc-ref resp 'body \"\"))))\n"
    "\n"
    "(define (http-response-with-body resp body)\n"
    "  (list (cons 'status (summa-http-assoc-ref resp 'status 200))\n"
    "        (cons 'headers (summa-http-assoc-ref resp 'headers '()))\n"
    "        (cons 'body body)))\n"
    "\n"
    "(define (summa-http-upsert-header hdrs name value)\n"
    "  (let loop ((rest hdrs) (acc '()) (replaced #f))\n"
    "    (if (null? rest)\n"
    "        (reverse (if replaced acc (cons (cons name value) acc)))\n"
    "        (let ((h (car rest)))\n"
    "          (if (string-ci=? (car h) name)\n"
    "              (loop (cdr rest) (cons (cons name value) acc) #t)\n"
    "              (loop (cdr rest) (cons h acc) replaced))))))\n"
    "\n"
    "(define (http-response-with-header resp name value)\n"
    "  (list (cons 'status (summa-http-assoc-ref resp 'status 200))\n"
    "        (cons 'headers (summa-http-upsert-header (summa-http-assoc-ref resp 'headers '()) name value))\n"
    "        (cons 'body (summa-http-assoc-ref resp 'body \"\"))))\n"
    "\n"
    "(define (http-response-with-headers resp extra)\n"
    "  (let loop ((rem extra) (cur resp))\n"
    "    (if (null? rem)\n"
    "        cur\n"
    "        (let ((h (car rem)))\n"
    "          (loop (cdr rem)\n"
    "                (http-response-with-header cur (car h)\n"
    "                  (if (and (pair? (cdr h)) (null? (cddr h))) (cadr h) (cdr h))))))))\n",

    "(define (http-method-safe? method)\n"
    "  (and (string? method)\n"
    "       (or (string=? method \"GET\")\n"
    "           (string=? method \"HEAD\")\n"
    "           (string=? method \"OPTIONS\")\n"
    "           (string=? method \"TRACE\")\n"
    "           (string=? method \"QUERY\"))))\n"
    "\n"
    "(define (http-method-idempotent? method)\n"
    "  (and (string? method)\n"
    "       (or (http-method-safe? method)\n"
    "           (string=? method \"PUT\")\n"
    "           (string=? method \"DELETE\"))))\n"
    "\n"
    "(define (http-method-cacheable? method)\n"
    "  (and (string? method)\n"
    "       (or (string=? method \"GET\")\n"
    "           (string=? method \"HEAD\")\n"
    "           (string=? method \"POST\")\n"
    "           (string=? method \"QUERY\"))))\n"
    "\n"
    "(define (http-request-query-method? req)\n"
    "  (string=? (http-request-method req) \"QUERY\"))\n"
    "\n"
    "(define (http-request-content-type req)\n"
    "  (http-request-header req \"content-type\"))\n"
    "\n"
    "(define (summa-http-join-comma items)\n"
    "  (let loop ((rest items) (acc \"\"))\n"
    "    (if (not (pair? rest))\n"
    "        acc\n"
    "        (let ((next (if (string=? acc \"\") (car rest) (string-append acc \", \" (car rest)))))\n"
    "          (loop (cdr rest) next)))))\n"
    "\n"
    "(define (http-response-with-accept-query resp media-types)\n"
    "  (let ((val (if (string? media-types) media-types (summa-http-join-comma media-types))))\n"
    "    (http-response-with-header resp \"Accept-Query\" val)))\n"
    "\n"
    "(define (http-response-unsupported-query-media-type accept-query)\n"
    "  (let* ((base (http-response 415\n"
    "                 '((\"Content-Type\" . \"text/plain; charset=utf-8\"))\n"
    "                 \"415 Unsupported Media Type\\n\"))\n"
    "         (hdr (cond\n"
    "                ((or (not accept-query) (null? accept-query)) #f)\n"
    "                ((string? accept-query) (if (string=? accept-query \"\") #f accept-query))\n"
    "                ((pair? accept-query)\n"
    "                 (let ((joined (summa-http-join-comma accept-query)))\n"
    "                   (if (string=? joined \"\") #f joined)))\n"
    "                (else #f))))\n"
    "    (if hdr\n"
    "        (http-response-with-header base \"Accept-Query\" hdr)\n"
    "        base)))\n"
    "\n"
    "(define (http-response-query-redirect location)\n"
    "  (http-response 303 (list (cons \"Location\" location)) \"\"))\n",
};

bool summa_http_scheme_register_extension(SummaHttpSchemeExtFn fn) {
    if (!fn)
        return false;
    summa_http_scm_lock();
    for (size_t i = 0u; i < SUMMA_HTTP_SCM_EXT_COUNT; ++i) {
        if (SUMMA_HTTP_SCM_EXTS[i] == fn) {
            summa_http_scm_unlock();
            return true;
        }
    }
    if (SUMMA_HTTP_SCM_EXT_COUNT >= SUMMA_HTTP_SCM_MAX_EXTS) {
        summa_http_scm_unlock();
        return false;
    }
    SUMMA_HTTP_SCM_EXTS[SUMMA_HTTP_SCM_EXT_COUNT++] = fn;
    summa_http_scm_unlock();
    return true;
}

bool summa_http_scheme_set_stream_body_reader(SummaHttpSchemeStreamBodyFn fn) {
    summa_http_scm_lock();
    SUMMA_HTTP_SCM_STREAM_BODY_FN = fn;
    summa_http_scm_unlock();
    return true;
}

bool summa_http_scheme_register_stream_response_hook(SummaHttpSchemeStreamRespFn fn) {
    if (!fn)
        return false;
    summa_http_scm_lock();
    for (size_t i = 0u; i < SUMMA_HTTP_SCM_RESP_HOOK_COUNT; ++i) {
        if (SUMMA_HTTP_SCM_RESP_HOOKS[i] == fn) {
            summa_http_scm_unlock();
            return true;
        }
    }
    if (SUMMA_HTTP_SCM_RESP_HOOK_COUNT >= SUMMA_HTTP_SCM_MAX_EXTS) {
        summa_http_scm_unlock();
        return false;
    }
    SUMMA_HTTP_SCM_RESP_HOOKS[SUMMA_HTTP_SCM_RESP_HOOK_COUNT++] = fn;
    summa_http_scm_unlock();
    return true;
}

bool summa_http_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"make-web-server", summa_http_native_make_server},
        {"web-server-start!", summa_http_native_server_start},
        {"web-server-stop!", summa_http_native_server_stop},
        {"web-server-port", summa_http_native_server_port},
        {"web-server-running?", summa_http_native_server_running},
        {"web-server-stats", summa_http_native_server_stats},
        {"web-server-destroy!", summa_http_native_server_destroy},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_SCHEME_PRELUDES[0]); ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }

    SummaHttpSchemeExtFn exts[SUMMA_HTTP_SCM_MAX_EXTS];
    size_t               ext_count = 0u;
    summa_http_scm_lock();
    ext_count = SUMMA_HTTP_SCM_EXT_COUNT;
    for (size_t i = 0u; i < ext_count; ++i)
        exts[i] = SUMMA_HTTP_SCM_EXTS[i];
    summa_http_scm_unlock();

    for (size_t i = 0u; i < ext_count; ++i) {
        if (!exts[i](env))
            return false;
    }
    return true;
}

void summa_http_scheme_shutdown_all(void) {
    for (size_t i = 0u; i < SUMMA_HTTP_SCM_MAX_SERVERS; ++i) {
        summa_http_scm_lock();
        SummaHttpScmServer* target = SUMMA_HTTP_SCM_SERVERS[i];
        SUMMA_HTTP_SCM_SERVERS[i]  = nullptr;
        summa_http_scm_unlock();
        if (target) {
            summa_http_server_destroy(target->c_srv);
            summa_http_scheme_isolate_destroy(target->isolate);
            free(target);
        }
    }
}

#endif /* SUMMA_HTTP_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_SCHEME_IMPLEMENTATION */
