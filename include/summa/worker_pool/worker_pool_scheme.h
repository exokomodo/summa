#ifndef SUMMA_WORKER_POOL_SCHEME_H
#define SUMMA_WORKER_POOL_SCHEME_H

/*
 * summa/worker_pool/worker_pool_scheme.h — (summa worker-pool) R7RS Scheme bindings.
 *
 * Exposes:
 *   make-worker-pool, worker-pool-submit, worker-pool-submit-thunk, worker-pool-map,
 *   make-worker-strand, worker-pool-submit-on-strand, make-worker-fence, worker-pool-wait,
 *   future-get, future-ready?, future-cancel!, worker-pool-drain, worker-pool-shutdown!,
 *   worker-pool-stats, worker-pool?, worker-future?, worker-strand?, worker-fence?
 *
 * Worker threads (and optional mq/shm IPC worker processes) execute inside isolated
 * worker-local Scheme VMs with clean datum/closure serialization so mutable Scheme state
 * is never shared across threads or processes.
 *
 * Zero external dependencies. C23.
 *
 * Define SUMMA_SCHEME_THREADSAFE, SUMMA_WORKER_POOL_IMPLEMENTATION,
 * SUMMA_SCHEME_IMPLEMENTATION, and SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION in
 * exactly one translation unit before including this header.
 * Optionally also define SUMMA_DRON_IMPLEMENTATION and SUMMA_WORKER_POOL_IPC_IMPLEMENTATION
 * (and include worker_pool_ipc.h) to enable 'mq and 'shm IPC backends from Scheme.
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
#include <summa/scheme/scheme.h>
#include <summa/worker_pool/worker_pool.h>
#include <summa/worker_pool/worker_pool_ipc.h>

/* ── API ──────────────────────────────────────────────────────────────────── */

/* Registers (summa worker-pool) procedures into `env`. */
bool summa_worker_pool_scheme_register(SummaSchemeEnvironment env);

/* Shuts down and frees all Scheme-managed worker pools, strands, fences, and futures. */
void summa_worker_pool_scheme_shutdown_all(void);

#endif /* SUMMA_WORKER_POOL_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION
#ifndef SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE before including scheme.h"
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Thread-Local Error Buffer & Registry Synchronization ─────────────────── */

static _Thread_local char SUMMA_WP_SCM_ERR[512];

static SummaSchemeError summa_wp_scm_err(const char* msg) {
    snprintf(SUMMA_WP_SCM_ERR, sizeof(SUMMA_WP_SCM_ERR), "%.500s", msg ? msg : "worker-pool error");
    return summa_make_error(SUMMA_WP_SCM_ERR);
}

#if SUMMA_WP_C11_THREADS
static mtx_t     SUMMA_WP_SCM_MU;
static once_flag SUMMA_WP_SCM_ONCE = ONCE_FLAG_INIT;
static void      summa_wp_scm_mu_init(void) {
    mtx_init(&SUMMA_WP_SCM_MU, mtx_plain);
}
static void summa_wp_scm_lock(void) {
    call_once(&SUMMA_WP_SCM_ONCE, summa_wp_scm_mu_init);
    mtx_lock(&SUMMA_WP_SCM_MU);
}
static void summa_wp_scm_unlock(void) {
    mtx_unlock(&SUMMA_WP_SCM_MU);
}
#else
static pthread_mutex_t SUMMA_WP_SCM_MU = PTHREAD_MUTEX_INITIALIZER;
static void            summa_wp_scm_lock(void) {
    pthread_mutex_lock(&SUMMA_WP_SCM_MU);
}
static void summa_wp_scm_unlock(void) {
    pthread_mutex_unlock(&SUMMA_WP_SCM_MU);
}
#endif

static char* summa_wp_scm_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static char* summa_wp_scm_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

/* ── Portable Scheme Value & Closure Serializer ───────────────────────────── */

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaWpScmStrBuf;

static bool summa_wp_sb_append_n(SummaWpScmStrBuf* sb, const char* s, size_t n) {
    if (sb->len + n + 1u > sb->cap) {
        size_t ncap = sb->cap ? sb->cap * 2u : 256u;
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

static bool summa_wp_sb_append(SummaWpScmStrBuf* sb, const char* s) {
    return summa_wp_sb_append_n(sb, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_wp_sb_putc(SummaWpScmStrBuf* sb, char c) {
    return summa_wp_sb_append_n(sb, &c, 1u);
}

static bool summa_wp_sym_needs_pipes(const char* s, size_t len) {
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

static bool summa_wp_scm_write_sym(SummaWpScmStrBuf* sb, const char* s, size_t len) {
    if (!summa_wp_sym_needs_pipes(s, len))
        return summa_wp_sb_append_n(sb, s, len);
    if (!summa_wp_sb_putc(sb, '|'))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        char c = s[i];
        if (c == '|' || c == '\\') {
            if (!summa_wp_sb_putc(sb, '\\'))
                return false;
        }
        if (!summa_wp_sb_putc(sb, c))
            return false;
    }
    return summa_wp_sb_putc(sb, '|');
}

static bool summa_wp_scm_write_str(SummaWpScmStrBuf* sb, const char* s, size_t len) {
    if (!summa_wp_sb_putc(sb, '"'))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') {
            if (!summa_wp_sb_append(sb, "\\\""))
                return false;
        } else if (c == '\\') {
            if (!summa_wp_sb_append(sb, "\\\\"))
                return false;
        } else if (c == '\n') {
            if (!summa_wp_sb_append(sb, "\\n"))
                return false;
        } else if (c == '\r') {
            if (!summa_wp_sb_append(sb, "\\r"))
                return false;
        } else if (c == '\t') {
            if (!summa_wp_sb_append(sb, "\\t"))
                return false;
        } else if (c < 0x20u || c == 0x7fu) {
            char hex[16];
            snprintf(hex, sizeof(hex), "\\x%x;", (unsigned)c);
            if (!summa_wp_sb_append(sb, hex))
                return false;
        } else {
            if (!summa_wp_sb_putc(sb, (char)c))
                return false;
        }
    }
    return summa_wp_sb_putc(sb, '"');
}

static bool summa_wp_scm_write_char(SummaWpScmStrBuf* sb, uint32_t cp) {
    if (cp == '\n')
        return summa_wp_sb_append(sb, "#\\newline");
    if (cp == '\t')
        return summa_wp_sb_append(sb, "#\\tab");
    if (cp == '\r')
        return summa_wp_sb_append(sb, "#\\return");
    if (cp == ' ')
        return summa_wp_sb_append(sb, "#\\space");
    if (cp > 0x20u && cp < 0x7fu) {
        char buf[4] = {'#', '\\', (char)cp, '\0'};
        return summa_wp_sb_append(sb, buf);
    }
    char hex[24];
    snprintf(hex, sizeof(hex), "#\\x%x", (unsigned)cp);
    return summa_wp_sb_append(sb, hex);
}

static bool summa_wp_scm_write_val(SummaWpScmStrBuf* sb, const SummaSchemeValue* val, bool quote_datum, int depth) {
    if (!val || depth > 96)
        return false;

    switch (val->type) {
    case SummaSchemeNullType:
        return summa_wp_sb_append(sb, quote_datum ? "'()" : "()");
    case SummaSchemeUnspecifiedType:
        return summa_wp_sb_append(sb, "(if #f #f)");
    case SummaSchemeBooleanType:
        return summa_wp_sb_append(sb, val->value.boolean.value ? "#t" : "#f");
    case SummaSchemeCharacterType:
        return summa_wp_scm_write_char(sb, val->value.character.value);
    case SummaSchemeIntegerType:
    case SummaSchemeFloatingType:
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType:
    case SummaSchemeComplexType: {
        char* s = summa_scheme_number_to_cstr(val, 10);
        if (!s)
            return false;
        bool ok = summa_wp_sb_append(sb, s);
        free(s);
        return ok;
    }
    case SummaSchemeSymbolType: {
        if (!val->value.symbol.value)
            return false;
        if (quote_datum && !summa_wp_sb_putc(sb, '\''))
            return false;
        return summa_wp_scm_write_sym(sb, val->value.symbol.value->value, val->value.symbol.value->length);
    }
    case SummaSchemeStringType: {
        SummaString str = val->value.string.value;
        return summa_wp_scm_write_str(sb, (str && str->value) ? str->value : "", str ? str->length : 0u);
    }
    case SummaSchemeBytevectorType: {
        SummaSchemeBytevectorData bv = val->value.bytevector.value;
        if (!summa_wp_sb_append(sb, "#u8("))
            return false;
        for (size_t i = 0u; bv && i < bv->length; ++i) {
            char num[16];
            snprintf(num, sizeof(num), "%s%u", i > 0u ? " " : "", (unsigned)bv->data[i]);
            if (!summa_wp_sb_append(sb, num))
                return false;
        }
        return summa_wp_sb_putc(sb, ')');
    }
    case SummaSchemeVectorType: {
        SummaList vec = val->value.vector.value;
        if (quote_datum && !summa_wp_sb_putc(sb, '\''))
            return false;
        if (!summa_wp_sb_append(sb, "#("))
            return false;
        for (size_t i = 0u; vec && i < vec->length; ++i) {
            if (i > 0u && !summa_wp_sb_putc(sb, ' '))
                return false;
            if (!summa_wp_scm_write_val(sb, &vec->value[i], false, depth + 1))
                return false;
        }
        return summa_wp_sb_putc(sb, ')');
    }
    case SummaSchemePairType: {
        if (!val->value.pair)
            return false;
        if (quote_datum && !summa_wp_sb_putc(sb, '\''))
            return false;
        if (!summa_wp_sb_putc(sb, '('))
            return false;
        const struct SummaSchemePair_t* p = val->value.pair;
        if (!summa_wp_scm_write_val(sb, &p->car, false, depth + 1))
            return false;
        SummaSchemeValue cur = p->cdr;
        int              len = 1;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            if (++len > 8192)
                return false;
            if (!summa_wp_sb_putc(sb, ' '))
                return false;
            if (!summa_wp_scm_write_val(sb, &cur.value.pair->car, false, depth + 1))
                return false;
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            if (!summa_wp_sb_append(sb, " . "))
                return false;
            if (!summa_wp_scm_write_val(sb, &cur, false, depth + 1))
                return false;
        }
        return summa_wp_sb_putc(sb, ')');
    }
    case SummaSchemeProcedureType: {
        SummaSchemeProcedure p = val->value.procedure;
        if (!p)
            return false;
        if (p->is_static || p->native != nullptr) {
            if (p->name && p->name->length > 0u)
                return summa_wp_scm_write_sym(sb, p->name->value, p->name->length);
            return false;
        }
        if (!p->body)
            return false;
        if (!summa_wp_sb_append(sb, "(lambda "))
            return false;
        size_t bc = p->bindings ? p->bindings->length : 0u;
        if (p->rest_param && bc == 0u) {
            if (!summa_wp_scm_write_sym(sb, p->rest_param->value, p->rest_param->length))
                return false;
        } else {
            if (!summa_wp_sb_putc(sb, '('))
                return false;
            for (size_t i = 0u; i < bc; ++i) {
                if (i > 0u && !summa_wp_sb_putc(sb, ' '))
                    return false;
                SummaSchemeSymbolName sym = p->bindings->value[i].value;
                if (!summa_wp_scm_write_sym(sb, sym->value, sym->length))
                    return false;
            }
            if (p->rest_param) {
                if (!summa_wp_sb_append(sb, " . "))
                    return false;
                if (!summa_wp_scm_write_sym(sb, p->rest_param->value, p->rest_param->length))
                    return false;
            }
            if (!summa_wp_sb_putc(sb, ')'))
                return false;
        }
        for (size_t i = 0u; i < p->body->length; ++i) {
            if (!summa_wp_sb_putc(sb, ' '))
                return false;
            if (!summa_wp_scm_write_val(sb, &p->body->value[i], false, depth + 1))
                return false;
        }
        return summa_wp_sb_putc(sb, ')');
    }
    default:
        return false;
    }
}

/* ── Standard Name Cache (avoids recreating global env on every submit) ───── */

typedef struct SummaWpScmNameSet {
    char** names;
    size_t count;
} SummaWpScmNameSet;

static int summa_wp_scm_cmp_cstr(const void* a, const void* b) {
    const char* sa = *(const char* const*)a;
    const char* sb = *(const char* const*)b;
    return strcmp(sa, sb);
}

static bool summa_wp_scm_nameset_init(SummaWpScmNameSet* ns) {
    memset(ns, 0, sizeof(*ns));
    SummaSchemeEnvironment probe = summa_scheme_environment_make_global();
    if (!probe)
        return false;
    summa_worker_pool_scheme_register(probe);

    size_t n = probe->bindings.length;
    if (n > 0u) {
        ns->names = calloc(n, sizeof(char*));
        if (!ns->names) {
            summa_scheme_environment_release(probe);
            summa_scheme_collect_cycles();
            return false;
        }
        size_t k = 0u;
        for (size_t i = 0u; i < n; ++i) {
            const SummaSchemeBinding* b = &probe->bindings.value[i];
            if (b->name && b->name->length > 0u) {
                char* cp = summa_wp_scm_strdup(b->name->value);
                if (cp)
                    ns->names[k++] = cp;
            }
        }
        ns->count = k;
        qsort(ns->names, ns->count, sizeof(char*), summa_wp_scm_cmp_cstr);
    }

    summa_scheme_environment_release(probe);
    summa_scheme_collect_cycles();
    return true;
}

static bool summa_wp_scm_nameset_contains(const SummaWpScmNameSet* ns, const char* name) {
    if (!ns || !ns->names || ns->count == 0u || !name)
        return false;
    const char* key = name;
    return bsearch(&key, ns->names, ns->count, sizeof(char*), summa_wp_scm_cmp_cstr) != nullptr;
}

static void summa_wp_scm_nameset_free(SummaWpScmNameSet* ns) {
    if (!ns)
        return;
    for (size_t i = 0u; i < ns->count; ++i)
        free(ns->names[i]);
    free(ns->names);
    ns->names = nullptr;
    ns->count = 0u;
}

static bool summa_wp_scm_serialize_proc(const SummaWpScmNameSet* std_names,
                                        const SummaSchemeValue*  proc_val,
                                        char**                   out_bootstrap,
                                        char**                   out_proc_expr) {
    if (!proc_val)
        return false;

    if (proc_val->type == SummaSchemeStringType && proc_val->value.string.value &&
        proc_val->value.string.value->value) {
        *out_bootstrap = summa_wp_scm_strdup("");
        *out_proc_expr =
            summa_wp_scm_strdup_n(proc_val->value.string.value->value, proc_val->value.string.value->length);
        return (*out_bootstrap != nullptr && *out_proc_expr != nullptr);
    }

    if (proc_val->type != SummaSchemeProcedureType || !proc_val->value.procedure)
        return false;

    SummaSchemeProcedure proc = proc_val->value.procedure;
    if (proc->is_static || proc->native != nullptr) {
        if (!proc->name || proc->name->length == 0u)
            return false;
        SummaWpScmStrBuf pe = {0};
        if (!summa_wp_scm_write_sym(&pe, proc->name->value, proc->name->length)) {
            free(pe.data);
            return false;
        }
        *out_bootstrap = summa_wp_scm_strdup("");
        *out_proc_expr = pe.data;
        return (*out_bootstrap != nullptr && *out_proc_expr != nullptr);
    }

    if (!proc->body)
        return false;

    SummaSchemeEnvironment chain[64];
    size_t                 chain_len = 0u;
    for (SummaSchemeEnvironment e = proc->closure; e && chain_len < 64u; e = e->parent)
        chain[chain_len++] = e;

    SummaWpScmStrBuf boot = {0};
    if (chain_len > 0u) {
        SummaSchemeEnvironment root = chain[chain_len - 1u];
        for (int pass = 0; pass < 2; ++pass) {
            for (size_t i = 0u; i < root->bindings.length; ++i) {
                const SummaSchemeBinding* b = &root->bindings.value[i];
                if (!b->name || b->name->length == 0u)
                    continue;
                bool is_proc = (b->value.type == SummaSchemeProcedureType);
                if ((pass == 0 && is_proc) || (pass == 1 && !is_proc))
                    continue;
                if (summa_wp_scm_nameset_contains(std_names, b->name->value))
                    continue;
                /* A native the host added has no counterpart in the worker, and defining it by
                 * name there would fail the whole task even when the task never calls it. */
                const SummaSchemeProcedure native = is_proc ? b->value.value.procedure : nullptr;
                if (native && native->native && native->name &&
                    !summa_wp_scm_nameset_contains(std_names, native->name->value))
                    continue;

                SummaWpScmStrBuf def = {0};
                if (!summa_wp_sb_append(&def, "(define ") ||
                    !summa_wp_scm_write_sym(&def, b->name->value, b->name->length) || !summa_wp_sb_putc(&def, ' ') ||
                    !summa_wp_scm_write_val(&def, &b->value, true, 0) || !summa_wp_sb_append(&def, ")\n")) {
                    free(def.data);
                    continue;
                }
                summa_wp_sb_append(&boot, def.data);
                free(def.data);
            }
        }
    }

    SummaWpScmStrBuf pexpr = {0};
    size_t           lets  = 0u;
    if (chain_len > 1u) {
        for (size_t idx = chain_len - 1u; idx > 0u; --idx) {
            SummaSchemeEnvironment f        = chain[idx - 1u];
            bool                   has_proc = false;
            for (size_t j = 0u; j < f->bindings.length; ++j) {
                if (f->bindings.value[j].value.type == SummaSchemeProcedureType) {
                    has_proc = true;
                    break;
                }
            }
            SummaWpScmStrBuf frame_buf = {0};
            summa_wp_sb_append(&frame_buf, has_proc ? "(letrec (" : "(let (");
            size_t emitted = 0u;
            for (size_t j = 0u; j < f->bindings.length; ++j) {
                const SummaSchemeBinding* b = &f->bindings.value[j];
                if (!b->name)
                    continue;
                SummaWpScmStrBuf one = {0};
                if (!summa_wp_sb_putc(&one, '(') || !summa_wp_scm_write_sym(&one, b->name->value, b->name->length) ||
                    !summa_wp_sb_putc(&one, ' ') || !summa_wp_scm_write_val(&one, &b->value, true, 0) ||
                    !summa_wp_sb_putc(&one, ')')) {
                    free(one.data);
                    continue;
                }
                if (emitted > 0u)
                    summa_wp_sb_putc(&frame_buf, ' ');
                summa_wp_sb_append(&frame_buf, one.data);
                free(one.data);
                emitted++;
            }
            if (emitted > 0u) {
                summa_wp_sb_append(&frame_buf, ") ");
                summa_wp_sb_append(&pexpr, frame_buf.data);
                lets++;
            }
            free(frame_buf.data);
        }
    }

    if (!summa_wp_scm_write_val(&pexpr, proc_val, false, 0)) {
        free(boot.data);
        free(pexpr.data);
        return false;
    }
    for (size_t i = 0u; i < lets; ++i)
        summa_wp_sb_putc(&pexpr, ')');

    *out_bootstrap = boot.data ? boot.data : summa_wp_scm_strdup("");
    *out_proc_expr = pexpr.data;
    return (*out_bootstrap != nullptr && *out_proc_expr != nullptr);
}

static char* summa_wp_scm_build_call_expr(const char* proc_expr, const SummaSchemeValue* argv, size_t argc) {
    SummaWpScmStrBuf sb = {0};
    if (!summa_wp_sb_putc(&sb, '(') || !summa_wp_sb_append(&sb, proc_expr)) {
        free(sb.data);
        return nullptr;
    }
    for (size_t i = 0u; i < argc; ++i) {
        if (!summa_wp_sb_putc(&sb, ' ') || !summa_wp_scm_write_val(&sb, &argv[i], true, 0)) {
            free(sb.data);
            return nullptr;
        }
    }
    if (!summa_wp_sb_putc(&sb, ')')) {
        free(sb.data);
        return nullptr;
    }
    return sb.data;
}

/* ── Worker Isolate VM Execution ──────────────────────────────────────────── */

typedef struct SummaWpScmWorkerVm {
    SummaSchemeEnvironment env;
} SummaWpScmWorkerVm;

typedef struct SummaWpScmJob {
    char* bootstrap;
    char* call_expr;
} SummaWpScmJob;

typedef struct SummaWpScmResult {
    bool  ok;
    bool  is_unspecified;
    char* result_expr;
    char* error_msg;
} SummaWpScmResult;

static void summa_wp_scm_job_free(SummaWpScmJob* job) {
    if (!job)
        return;
    free(job->bootstrap);
    free(job->call_expr);
    free(job);
}

static void summa_wp_scm_result_free(SummaWpScmResult* r) {
    if (!r)
        return;
    free(r->result_expr);
    free(r->error_msg);
    free(r);
}

static void* summa_wp_scm_worker_start(uint32_t worker_id, void* hook_ctx) {
    (void)worker_id;
    (void)hook_ctx;
    SummaWpScmWorkerVm* vm = calloc(1u, sizeof(*vm));
    if (!vm)
        return nullptr;
    vm->env = summa_scheme_environment_make_global();
    if (vm->env)
        summa_worker_pool_scheme_register(vm->env);
    return vm;
}

static void summa_wp_scm_worker_stop(uint32_t worker_id, void* worker_tls, void* hook_ctx) {
    (void)worker_id;
    (void)hook_ctx;
    SummaWpScmWorkerVm* vm = worker_tls;
    if (!vm)
        return;
    if (vm->env)
        summa_scheme_environment_release(vm->env);
    summa_scheme_collect_cycles();
    free(vm);
}

static SummaWpScmResult*
summa_wp_scm_eval_in_vm(SummaWpScmWorkerVm* vm, const char* bootstrap, const char* call_expr) {
    SummaWpScmResult* res = calloc(1u, sizeof(*res));
    if (!res)
        return nullptr;
    if (!vm || !vm->env) {
        res->ok        = false;
        res->error_msg = summa_wp_scm_strdup("worker Scheme VM isolate unavailable");
        return res;
    }

    SummaSchemeEnvironment call_env = summa_scheme_environment_make(vm->env);
    if (!call_env) {
        res->ok        = false;
        res->error_msg = summa_wp_scm_strdup("out of memory creating worker call environment");
        return res;
    }

    if (bootstrap && *bootstrap) {
        SummaSchemeValue btmp = summa_make_scheme_unspecified();
        SummaSchemeError berr = summa_scheme_eval_cstr(call_env, bootstrap, &btmp);
        summa_scheme_value_free(&btmp);
        if (berr.had) {
            res->ok        = false;
            res->error_msg = summa_wp_scm_strdup(berr.message ? berr.message : "bootstrap evaluation error");
            summa_scheme_environment_release(call_env);
            if (summa_scheme_gc_live_count() > 256u)
                summa_scheme_collect_cycles();
            return res;
        }
    }

    SummaSchemeValue out_val = summa_make_scheme_unspecified();
    SummaSchemeError err     = summa_scheme_eval_cstr(call_env, call_expr ? call_expr : "(if #f #f)", &out_val);
    if (err.had) {
        res->ok        = false;
        res->error_msg = summa_wp_scm_strdup(err.message ? err.message : "worker task error");
    } else if (out_val.type == SummaSchemeUnspecifiedType) {
        res->ok             = true;
        res->is_unspecified = true;
    } else {
        SummaWpScmStrBuf sb = {0};
        if (summa_wp_scm_write_val(&sb, &out_val, true, 0)) {
            res->ok          = true;
            res->result_expr = sb.data;
        } else {
            free(sb.data);
            res->ok        = false;
            res->error_msg = summa_wp_scm_strdup("worker returned non-serializable Scheme value");
        }
    }

    summa_scheme_value_free(&out_val);
    summa_scheme_environment_release(call_env);
    if (summa_scheme_gc_live_count() > 256u)
        summa_scheme_collect_cycles();
    return res;
}

static void* summa_wp_scm_thread_task_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    const SummaWpScmJob* job = userdata;
    SummaWpScmWorkerVm*  vm  = worker_tls;
    if (!job)
        return nullptr;
    return summa_wp_scm_eval_in_vm(vm, job->bootstrap, job->call_expr);
}

#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
static void* summa_wp_scm_ipc_worker_start(uint32_t worker_id, void* hook_ctx) {
    return summa_wp_scm_worker_start(worker_id, hook_ctx);
}

static void summa_wp_scm_ipc_worker_stop(uint32_t worker_id, void* worker_ctx, void* hook_ctx) {
    summa_wp_scm_worker_stop(worker_id, worker_ctx, hook_ctx);
}

static SummaDron summa_wp_scm_ipc_handler(const char*      op,
                                          const SummaDron* payload,
                                          uint32_t         worker_id,
                                          void*            worker_ctx,
                                          bool*            out_ok,
                                          char*            err_buf,
                                          size_t           err_cap) {
    (void)worker_id;
    SummaWpScmWorkerVm* vm = worker_ctx;
    if (!op || strcmp(op, "eval") != 0 || !payload || payload->type != SummaDronMap) {
        *out_ok = false;
        snprintf(err_buf, err_cap, "unknown IPC Scheme op");
        return summa_dron_make_nil();
    }
    const SummaDron* boot_v = summa_dron_map_get_keyword(payload, "bootstrap");
    const SummaDron* expr_v = summa_dron_map_get_keyword(payload, "expr");
    const char*      boot   = (boot_v && boot_v->type == SummaDronString) ? boot_v->as.slice.data : "";
    const char*      expr   = (expr_v && expr_v->type == SummaDronString) ? expr_v->as.slice.data : "";

    SummaWpScmResult* r = summa_wp_scm_eval_in_vm(vm, boot, expr);
    if (!r) {
        *out_ok = false;
        snprintf(err_buf, err_cap, "out of memory in IPC worker");
        return summa_dron_make_nil();
    }
    if (!r->ok) {
        *out_ok = false;
        snprintf(err_buf, err_cap, "%.240s", r->error_msg ? r->error_msg : "IPC eval error");
        summa_wp_scm_result_free(r);
        return summa_dron_make_nil();
    }
    SummaDron out_map = summa_dron_make_map();
    summa_dron_map_set(&out_map, summa_dron_make_keyword("unspecified"), summa_dron_make_bool(r->is_unspecified));
    summa_dron_map_set(
        &out_map, summa_dron_make_keyword("expr"), summa_dron_make_string(r->result_expr ? r->result_expr : ""));
    summa_wp_scm_result_free(r);
    *out_ok = true;
    return out_map;
}
#endif

/* ── Handle Registries (Pools, Strands, Fences, Futures) ──────────────────── */

typedef enum {
    SUMMA_WP_SCM_BACKEND_THREADS = 0,
    SUMMA_WP_SCM_BACKEND_MQ,
    SUMMA_WP_SCM_BACKEND_SHM,
} SummaWpScmBackendKind;

typedef struct SummaWpScmPool {
    uint64_t              id;
    SummaWpScmBackendKind backend;
    SummaWorkerPool*      thread_pool;
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    SummaWorkerIpcPool* ipc_pool;
#endif
    SummaWpScmNameSet std_names;
    bool              destroyed;
} SummaWpScmPool;

typedef struct SummaWpScmStrand {
    uint64_t           id;
    uint64_t           pool_id;
    SummaWorkerStrand* c_strand;
    uint64_t           last_ipc_job_id;
    bool               destroyed;
} SummaWpScmStrand;

typedef struct SummaWpScmFence {
    uint64_t         id;
    uint64_t         pool_id;
    SummaWorkerFence c_fence;
    uint64_t*        ipc_job_ids;
    size_t           ipc_job_len;
    size_t           ipc_job_cap;
    bool             destroyed;
} SummaWpScmFence;

typedef struct SummaWpScmFuture {
    uint64_t           id;
    uint64_t           pool_id;
    SummaWorkerFuture* c_fut;
    SummaWpScmJob*     job;
    uint64_t           ipc_job_id;
    bool               fetched;
    bool               cancelled;
    SummaWpScmResult*  cached_res;
} SummaWpScmFuture;

static SummaWpScmPool**   SUMMA_WP_SCM_POOLS   = nullptr;
static size_t             SUMMA_WP_SCM_NPOOLS  = 0u;
static size_t             SUMMA_WP_SCM_CPOOLS  = 0u;
static SummaWpScmStrand** SUMMA_WP_SCM_STRANDS = nullptr;
static size_t             SUMMA_WP_SCM_NSTRAND = 0u;
static size_t             SUMMA_WP_SCM_CSTRAND = 0u;
static SummaWpScmFence**  SUMMA_WP_SCM_FENCES  = nullptr;
static size_t             SUMMA_WP_SCM_NFENCE  = 0u;
static size_t             SUMMA_WP_SCM_CFENCE  = 0u;
static SummaWpScmFuture** SUMMA_WP_SCM_FUTURES = nullptr;
static size_t             SUMMA_WP_SCM_NFUT    = 0u;
static size_t             SUMMA_WP_SCM_CFUT    = 0u;
static uint64_t           SUMMA_WP_SCM_NEXT_ID = 1u;

static SummaSchemeValue summa_wp_scm_make_handle(const char* tag, uint64_t id) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(tag), summa_make_scheme_integer((int64_t)id));
}

static bool summa_wp_scm_extract_handle(const SummaSchemeValue* val, const char* tag, uint64_t* out_id) {
    if (!val || val->type != SummaSchemePairType || !val->value.pair)
        return false;
    const struct SummaSchemePair_t* p = val->value.pair;
    if (p->car.type == SummaSchemeSymbolType && p->car.value.symbol.value &&
        strcmp(p->car.value.symbol.value->value, tag) == 0 && p->cdr.type == SummaSchemeIntegerType &&
        p->cdr.value.integer.value > 0) {
        if (out_id)
            *out_id = (uint64_t)p->cdr.value.integer.value;
        return true;
    }
    return false;
}

static SummaWpScmPool* summa_wp_scm_find_pool_by_id_locked(uint64_t id) {
    for (size_t i = 0u; i < SUMMA_WP_SCM_NPOOLS; ++i) {
        if (SUMMA_WP_SCM_POOLS[i] && SUMMA_WP_SCM_POOLS[i]->id == id)
            return SUMMA_WP_SCM_POOLS[i];
    }
    return nullptr;
}

static SummaWpScmPool* summa_wp_scm_lookup_pool(const SummaSchemeValue* v) {
    uint64_t id = 0u;
    if (!summa_wp_scm_extract_handle(v, "%summa-worker-pool", &id))
        return nullptr;
    summa_wp_scm_lock();
    SummaWpScmPool* p = summa_wp_scm_find_pool_by_id_locked(id);
    if (p && p->destroyed)
        p = nullptr;
    summa_wp_scm_unlock();
    return p;
}

static SummaWpScmStrand* summa_wp_scm_lookup_strand(const SummaSchemeValue* v) {
    uint64_t id = 0u;
    if (!summa_wp_scm_extract_handle(v, "%summa-worker-strand", &id))
        return nullptr;
    summa_wp_scm_lock();
    SummaWpScmStrand* found = nullptr;
    for (size_t i = 0u; i < SUMMA_WP_SCM_NSTRAND; ++i) {
        if (SUMMA_WP_SCM_STRANDS[i] && SUMMA_WP_SCM_STRANDS[i]->id == id && !SUMMA_WP_SCM_STRANDS[i]->destroyed) {
            found = SUMMA_WP_SCM_STRANDS[i];
            break;
        }
    }
    summa_wp_scm_unlock();
    return found;
}

static SummaWpScmFence* summa_wp_scm_lookup_fence(const SummaSchemeValue* v) {
    uint64_t id = 0u;
    if (!summa_wp_scm_extract_handle(v, "%summa-worker-fence", &id))
        return nullptr;
    summa_wp_scm_lock();
    SummaWpScmFence* found = nullptr;
    for (size_t i = 0u; i < SUMMA_WP_SCM_NFENCE; ++i) {
        if (SUMMA_WP_SCM_FENCES[i] && SUMMA_WP_SCM_FENCES[i]->id == id && !SUMMA_WP_SCM_FENCES[i]->destroyed) {
            found = SUMMA_WP_SCM_FENCES[i];
            break;
        }
    }
    summa_wp_scm_unlock();
    return found;
}

static SummaWpScmFuture* summa_wp_scm_lookup_future(const SummaSchemeValue* v) {
    uint64_t id = 0u;
    if (!summa_wp_scm_extract_handle(v, "%summa-worker-future", &id))
        return nullptr;
    summa_wp_scm_lock();
    SummaWpScmFuture* found = nullptr;
    for (size_t i = 0u; i < SUMMA_WP_SCM_NFUT; ++i) {
        if (SUMMA_WP_SCM_FUTURES[i] && SUMMA_WP_SCM_FUTURES[i]->id == id) {
            found = SUMMA_WP_SCM_FUTURES[i];
            break;
        }
    }
    summa_wp_scm_unlock();
    return found;
}

static bool summa_wp_scm_reg_pool(SummaWpScmPool* p) {
    summa_wp_scm_lock();
    if (SUMMA_WP_SCM_NPOOLS == SUMMA_WP_SCM_CPOOLS) {
        size_t           nc = SUMMA_WP_SCM_CPOOLS ? SUMMA_WP_SCM_CPOOLS * 2u : 16u;
        SummaWpScmPool** np = realloc(SUMMA_WP_SCM_POOLS, nc * sizeof(*np));
        if (!np) {
            summa_wp_scm_unlock();
            return false;
        }
        SUMMA_WP_SCM_POOLS  = np;
        SUMMA_WP_SCM_CPOOLS = nc;
    }
    p->id                                     = SUMMA_WP_SCM_NEXT_ID++;
    SUMMA_WP_SCM_POOLS[SUMMA_WP_SCM_NPOOLS++] = p;
    summa_wp_scm_unlock();
    return true;
}

static bool summa_wp_scm_reg_strand(SummaWpScmStrand* s) {
    summa_wp_scm_lock();
    if (SUMMA_WP_SCM_NSTRAND == SUMMA_WP_SCM_CSTRAND) {
        size_t             nc = SUMMA_WP_SCM_CSTRAND ? SUMMA_WP_SCM_CSTRAND * 2u : 16u;
        SummaWpScmStrand** np = realloc(SUMMA_WP_SCM_STRANDS, nc * sizeof(*np));
        if (!np) {
            summa_wp_scm_unlock();
            return false;
        }
        SUMMA_WP_SCM_STRANDS = np;
        SUMMA_WP_SCM_CSTRAND = nc;
    }
    s->id                                        = SUMMA_WP_SCM_NEXT_ID++;
    SUMMA_WP_SCM_STRANDS[SUMMA_WP_SCM_NSTRAND++] = s;
    summa_wp_scm_unlock();
    return true;
}

static bool summa_wp_scm_reg_fence(SummaWpScmFence* f) {
    summa_wp_scm_lock();
    if (SUMMA_WP_SCM_NFENCE == SUMMA_WP_SCM_CFENCE) {
        size_t            nc = SUMMA_WP_SCM_CFENCE ? SUMMA_WP_SCM_CFENCE * 2u : 16u;
        SummaWpScmFence** np = realloc(SUMMA_WP_SCM_FENCES, nc * sizeof(*np));
        if (!np) {
            summa_wp_scm_unlock();
            return false;
        }
        SUMMA_WP_SCM_FENCES = np;
        SUMMA_WP_SCM_CFENCE = nc;
    }
    f->id                                      = SUMMA_WP_SCM_NEXT_ID++;
    SUMMA_WP_SCM_FENCES[SUMMA_WP_SCM_NFENCE++] = f;
    summa_wp_scm_unlock();
    return true;
}

static bool summa_wp_scm_reg_future(SummaWpScmFuture* f) {
    summa_wp_scm_lock();
    if (SUMMA_WP_SCM_NFUT == SUMMA_WP_SCM_CFUT) {
        size_t             nc = SUMMA_WP_SCM_CFUT ? SUMMA_WP_SCM_CFUT * 2u : 32u;
        SummaWpScmFuture** np = realloc(SUMMA_WP_SCM_FUTURES, nc * sizeof(*np));
        if (!np) {
            summa_wp_scm_unlock();
            return false;
        }
        SUMMA_WP_SCM_FUTURES = np;
        SUMMA_WP_SCM_CFUT    = nc;
    }
    f->id                                     = SUMMA_WP_SCM_NEXT_ID++;
    SUMMA_WP_SCM_FUTURES[SUMMA_WP_SCM_NFUT++] = f;
    summa_wp_scm_unlock();
    return true;
}

[[maybe_unused]] static void summa_wp_scm_fence_track_ipc(SummaWpScmFence* f, uint64_t job_id) {
    if (!f || job_id == 0u)
        return;
    summa_wp_scm_lock();
    if (f->ipc_job_len == f->ipc_job_cap) {
        size_t    nc = f->ipc_job_cap ? f->ipc_job_cap * 2u : 8u;
        uint64_t* np = realloc(f->ipc_job_ids, nc * sizeof(*np));
        if (np) {
            f->ipc_job_ids = np;
            f->ipc_job_cap = nc;
        }
    }
    if (f->ipc_job_len < f->ipc_job_cap)
        f->ipc_job_ids[f->ipc_job_len++] = job_id;
    summa_wp_scm_unlock();
}

static bool summa_wp_scm_key_eq(const SummaSchemeValue* k, const char* target) {
    const char* s = nullptr;
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        s = k->value.symbol.value->value;
    else if (k->type == SummaSchemeStringType && k->value.string.value)
        s = k->value.string.value->value;
    if (!s)
        return false;
    if (*s == ':')
        s++;
    return strcmp(s, target) == 0;
}

static SummaSchemeValue summa_wp_scm_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static SummaSchemeError
summa_wp_scm_deserialize_result(SummaSchemeEnvironment env, const SummaWpScmResult* res, SummaSchemeValue* out) {
    if (!res) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (!res->ok)
        return summa_wp_scm_err(res->error_msg ? res->error_msg : "worker task failed");
    if (res->is_unspecified) {
        *out = summa_make_scheme_unspecified();
        return summa_success();
    }
    SummaSchemeValue val = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_scheme_eval_cstr(env, res->result_expr ? res->result_expr : "'()", &val);
    if (err.had) {
        summa_scheme_value_free(&val);
        return err;
    }
    *out = val;
    return summa_success();
}

/* ── Option Parsing for make-worker-pool ──────────────────────────────────── */

typedef struct SummaWpScmPoolOpts {
    uint32_t                workers;
    size_t                  queue_cap;
    size_t                  max_payload_bytes;
    SummaWorkerBackpressure backpressure;
    SummaWpScmBackendKind   backend;
} SummaWpScmPoolOpts;

static bool summa_wp_scm_apply_opt(SummaWpScmPoolOpts* opts, const SummaSchemeValue* k, const SummaSchemeValue* v) {
    if (!k || !v)
        return true;
    if (summa_wp_scm_key_eq(k, "workers") || summa_wp_scm_key_eq(k, "threads") ||
        summa_wp_scm_key_eq(k, "thread-count")) {
        int64_t n = 0;
        if (!summa_scheme_number_to_i64(v, &n) || n <= 0 || n > 256)
            return false;
        opts->workers = (uint32_t)n;
    } else if (summa_wp_scm_key_eq(k, "queue-cap") || summa_wp_scm_key_eq(k, "queue-capacity")) {
        int64_t n = 0;
        if (!summa_scheme_number_to_i64(v, &n) || n < 0)
            return false;
        opts->queue_cap = (size_t)n;
    } else if (summa_wp_scm_key_eq(k, "max-payload-bytes")) {
        int64_t n = 0;
        if (!summa_scheme_number_to_i64(v, &n) || n <= 0)
            return false;
        opts->max_payload_bytes = (size_t)n;
    } else if (summa_wp_scm_key_eq(k, "backend")) {
        if (summa_wp_scm_key_eq(v, "threads"))
            opts->backend = SUMMA_WP_SCM_BACKEND_THREADS;
        else if (summa_wp_scm_key_eq(v, "mq"))
            opts->backend = SUMMA_WP_SCM_BACKEND_MQ;
        else if (summa_wp_scm_key_eq(v, "shm"))
            opts->backend = SUMMA_WP_SCM_BACKEND_SHM;
        else
            return false;
    } else if (summa_wp_scm_key_eq(k, "backpressure")) {
        if (summa_wp_scm_key_eq(v, "block"))
            opts->backpressure = SUMMA_WP_BLOCK;
        else if (summa_wp_scm_key_eq(v, "try-fail"))
            opts->backpressure = SUMMA_WP_TRY_FAIL;
        else if (summa_wp_scm_key_eq(v, "drop-oldest"))
            opts->backpressure = SUMMA_WP_DROP_OLDEST;
        else
            return false;
    }
    return true;
}

static bool summa_wp_scm_apply_alist(SummaWpScmPoolOpts* opts, const SummaSchemeValue* alist) {
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* k   = &entry->value.pair->car;
            const SummaSchemeValue* cdr = &entry->value.pair->cdr;
            const SummaSchemeValue* v   = cdr;
            if (cdr->type == SummaSchemePairType && cdr->value.pair &&
                cdr->value.pair->cdr.type == SummaSchemeNullType) {
                v = &cdr->value.pair->car;
            }
            if (!summa_wp_scm_apply_opt(opts, k, v))
                return false;
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

/* ── Native Scheme Procedures ─────────────────────────────────────────────── */

static SummaSchemeError summa_wp_native_make_pool([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    SummaWpScmPoolOpts opts = {
        .workers           = 4u,
        .queue_cap         = 0u,
        .max_payload_bytes = 0u,
        .backpressure      = SUMMA_WP_BLOCK,
        .backend           = SUMMA_WP_SCM_BACKEND_THREADS,
    };

    size_t idx = 0u;
    if (args && args->length > 0u) {
        int64_t w = 0;
        if (summa_scheme_number_to_i64(&args->value[0], &w)) {
            if (w <= 0 || w > 256)
                return summa_wp_scm_err("make-worker-pool - worker count must be in 1..256");
            opts.workers = (uint32_t)w;
            idx          = 1u;
        } else if (args->value[0].type == SummaSchemePairType) {
            if (!summa_wp_scm_apply_alist(&opts, &args->value[0]))
                return summa_wp_scm_err("make-worker-pool - invalid config alist option");
            idx = 1u;
        } else if (args->value[0].type == SummaSchemeNullType) {
            idx = 1u;
        }
    }

    while (args && idx < args->length) {
        if (args->value[idx].type == SummaSchemePairType) {
            if (!summa_wp_scm_apply_alist(&opts, &args->value[idx]))
                return summa_wp_scm_err("make-worker-pool - invalid config alist option");
            idx++;
        } else if (idx + 1u < args->length) {
            if (!summa_wp_scm_apply_opt(&opts, &args->value[idx], &args->value[idx + 1u]))
                return summa_wp_scm_err("make-worker-pool - invalid keyword option value");
            idx += 2u;
        } else {
            return summa_wp_scm_err("make-worker-pool - trailing option key without value");
        }
    }

    SummaWpScmPool* sp = calloc(1u, sizeof(*sp));
    if (!sp)
        return summa_wp_scm_err("make-worker-pool - out of memory");
    sp->backend = opts.backend;
    if (!summa_wp_scm_nameset_init(&sp->std_names)) {
        free(sp);
        return summa_wp_scm_err("make-worker-pool - failed initializing standard name cache");
    }

    if (opts.backend == SUMMA_WP_SCM_BACKEND_THREADS) {
        SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
        cfg.thread_count          = opts.workers;
        cfg.queue_capacity        = opts.queue_cap;
        cfg.backpressure          = opts.backpressure;
        cfg.on_worker_start       = summa_wp_scm_worker_start;
        cfg.on_worker_stop        = summa_wp_scm_worker_stop;
        cfg.hook_ctx              = sp;
        sp->thread_pool           = summa_worker_pool_create(&cfg);
        if (!sp->thread_pool) {
            summa_wp_scm_nameset_free(&sp->std_names);
            free(sp);
            return summa_wp_scm_err("make-worker-pool - failed creating thread pool");
        }
    } else {
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
        SummaWorkerIpcConfig icfg = summa_worker_ipc_config_default();
        icfg.backend              = (opts.backend == SUMMA_WP_SCM_BACKEND_MQ) ? SUMMA_WP_IPC_MQ : SUMMA_WP_IPC_SHM;
        icfg.worker_count         = opts.workers;
        icfg.queue_capacity       = opts.queue_cap ? opts.queue_cap : 32u;
        icfg.max_payload_bytes =
            opts.max_payload_bytes ? opts.max_payload_bytes : (icfg.backend == SUMMA_WP_IPC_SHM ? 65536u : 8192u);
        icfg.handler         = summa_wp_scm_ipc_handler;
        icfg.on_worker_start = summa_wp_scm_ipc_worker_start;
        icfg.on_worker_stop  = summa_wp_scm_ipc_worker_stop;
        icfg.hook_ctx        = sp;
        sp->ipc_pool         = summa_worker_ipc_pool_create(&icfg);
        if (!sp->ipc_pool) {
            summa_wp_scm_nameset_free(&sp->std_names);
            free(sp);
            return summa_wp_scm_err("make-worker-pool - failed creating IPC worker pool");
        }
#else
        summa_wp_scm_nameset_free(&sp->std_names);
        free(sp);
        return summa_wp_scm_err("make-worker-pool - IPC backends require SUMMA_WORKER_POOL_IPC_IMPLEMENTATION");
#endif
    }

    if (!summa_wp_scm_reg_pool(sp)) {
        if (sp->thread_pool)
            summa_worker_pool_destroy(sp->thread_pool);
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
        if (sp->ipc_pool)
            summa_worker_ipc_pool_destroy(sp->ipc_pool);
#endif
        summa_wp_scm_nameset_free(&sp->std_names);
        free(sp);
        return summa_wp_scm_err("make-worker-pool - out of memory registering pool");
    }

    *out = summa_wp_scm_make_handle("%summa-worker-pool", sp->id);
    return summa_success();
}

static SummaSchemeError summa_wp_scm_submit_impl(SummaWpScmPool*         sp,
                                                 SummaWpScmStrand*       strand,
                                                 SummaWpScmFence*        fence,
                                                 const SummaSchemeValue* proc_val,
                                                 const SummaSchemeValue* argv,
                                                 size_t                  argc,
                                                 SummaSchemeValue*       out) {
    char* boot      = nullptr;
    char* proc_expr = nullptr;
    if (!summa_wp_scm_serialize_proc(&sp->std_names, proc_val, &boot, &proc_expr)) {
        free(boot);
        free(proc_expr);
        return summa_wp_scm_err("worker-pool-submit - failed serializing Scheme procedure or closure");
    }
    char* call_expr = summa_wp_scm_build_call_expr(proc_expr, argv, argc);
    free(proc_expr);
    if (!call_expr) {
        free(boot);
        return summa_wp_scm_err("worker-pool-submit - failed serializing call arguments");
    }

    SummaWpScmFuture* sf = calloc(1u, sizeof(*sf));
    if (!sf) {
        free(boot);
        free(call_expr);
        return summa_wp_scm_err("worker-pool-submit - out of memory");
    }
    sf->pool_id = sp->id;

    if (sp->backend == SUMMA_WP_SCM_BACKEND_THREADS) {
        SummaWpScmJob* job = calloc(1u, sizeof(*job));
        if (!job) {
            free(boot);
            free(call_expr);
            free(sf);
            return summa_wp_scm_err("worker-pool-submit - out of memory");
        }
        job->bootstrap = boot;
        job->call_expr = call_expr;
        sf->job        = job;

        SummaWorkerFence* cf = fence ? &fence->c_fence : nullptr;
        if (strand && strand->c_strand) {
            sf->c_fut = summa_worker_strand_submit_future_fenced(
                strand->c_strand, summa_wp_scm_thread_task_fn, job, cf, SUMMA_WP_PRIO_NORMAL);
        } else {
            sf->c_fut = summa_worker_pool_submit_future_fenced(
                sp->thread_pool, summa_wp_scm_thread_task_fn, job, cf, SUMMA_WP_PRIO_NORMAL);
        }
        if (!sf->c_fut) {
            summa_wp_scm_job_free(job);
            free(sf);
            return summa_wp_scm_err("worker-pool-submit - pool rejected task");
        }
    } else {
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
        /* For IPC strands, ensure strict FIFO ordering by awaiting prior strand job if pending. */
        if (strand && strand->last_ipc_job_id != 0u) {
            SummaWorkerIpcReply prev = {0};
            if (summa_worker_ipc_recv_id(sp->ipc_pool, strand->last_ipc_job_id, 0, &prev)) {
                /* Stash into any future waiting for that job_id */
                summa_wp_scm_lock();
                for (size_t i = 0u; i < SUMMA_WP_SCM_NFUT; ++i) {
                    SummaWpScmFuture* pf = SUMMA_WP_SCM_FUTURES[i];
                    if (pf && pf->pool_id == sp->id && pf->ipc_job_id == strand->last_ipc_job_id && !pf->fetched) {
                        SummaWpScmResult* r = calloc(1u, sizeof(*r));
                        if (r) {
                            r->ok = prev.ok;
                            if (prev.ok && prev.payload.type == SummaDronMap) {
                                const SummaDron* uv = summa_dron_map_get_keyword(&prev.payload, "unspecified");
                                const SummaDron* ev = summa_dron_map_get_keyword(&prev.payload, "expr");
                                r->is_unspecified   = (uv && uv->type == SummaDronBool) ? uv->as.boolean : false;
                                r->result_expr      = (ev && ev->type == SummaDronString && ev->as.slice.data)
                                                          ? summa_wp_scm_strdup(ev->as.slice.data)
                                                          : summa_wp_scm_strdup("'()");
                            } else {
                                r->error_msg = summa_wp_scm_strdup(prev.error ? prev.error : "IPC job failed");
                            }
                            pf->cached_res = r;
                            pf->fetched    = true;
                        }
                        break;
                    }
                }
                summa_wp_scm_unlock();
                summa_worker_ipc_reply_free(&prev);
            }
        }

        SummaDron pl = summa_dron_make_map();
        summa_dron_map_set(&pl, summa_dron_make_keyword("bootstrap"), summa_dron_make_string(boot));
        summa_dron_map_set(&pl, summa_dron_make_keyword("expr"), summa_dron_make_string(call_expr));
        free(boot);
        free(call_expr);

        uint64_t jid = summa_worker_ipc_submit(sp->ipc_pool, "eval", &pl);
        summa_dron_free(&pl);
        if (jid == 0u) {
            free(sf);
            return summa_wp_scm_err("worker-pool-submit - IPC pool rejected task");
        }
        sf->ipc_job_id = jid;
        if (strand)
            strand->last_ipc_job_id = jid;
        if (fence)
            summa_wp_scm_fence_track_ipc(fence, jid);
#else
        free(boot);
        free(call_expr);
        free(sf);
        return summa_wp_scm_err("worker-pool-submit - IPC backend unavailable");
#endif
    }

    if (!summa_wp_scm_reg_future(sf)) {
        if (sf->c_fut) {
            void* raw = summa_worker_future_get(sf->c_fut);
            summa_wp_scm_result_free(raw);
            summa_worker_future_destroy(sf->c_fut);
        }
        summa_wp_scm_job_free(sf->job);
        free(sf);
        return summa_wp_scm_err("worker-pool-submit - out of memory registering future");
    }

    *out = summa_wp_scm_make_handle("%summa-worker-future", sf->id);
    return summa_success();
}

static SummaSchemeError summa_wp_native_submit([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length < 2u)
        return summa_wp_scm_err("worker-pool-submit - expects (worker-pool-submit pool [fence] proc arg ...)");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp)
        return summa_wp_scm_err("worker-pool-submit - invalid or shut-down worker pool handle");

    size_t           proc_idx = 1u;
    SummaWpScmFence* fence    = summa_wp_scm_lookup_fence(&args->value[1]);
    if (fence) {
        if (args->length < 3u)
            return summa_wp_scm_err("worker-pool-submit - expected procedure after fence");
        proc_idx = 2u;
    }

    const SummaSchemeValue* argv = (args->length > proc_idx + 1u) ? &args->value[proc_idx + 1u] : nullptr;
    size_t                  argc = (args->length > proc_idx + 1u) ? (args->length - proc_idx - 1u) : 0u;
    return summa_wp_scm_submit_impl(sp, nullptr, fence, &args->value[proc_idx], argv, argc, out);
}

static SummaSchemeError summa_wp_native_submit_thunk([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u)
        return summa_wp_scm_err("worker-pool-submit-thunk - expects (worker-pool-submit-thunk pool [fence] thunk)");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp)
        return summa_wp_scm_err("worker-pool-submit-thunk - invalid or shut-down worker pool handle");

    SummaWpScmFence* fence    = nullptr;
    size_t           proc_idx = 1u;
    if (args->length == 3u) {
        fence = summa_wp_scm_lookup_fence(&args->value[1]);
        if (!fence)
            return summa_wp_scm_err("worker-pool-submit-thunk - 2nd argument must be a worker fence");
        proc_idx = 2u;
    }

    return summa_wp_scm_submit_impl(sp, nullptr, fence, &args->value[proc_idx], nullptr, 0u, out);
}

static SummaSchemeError summa_wp_native_map(const SummaSchemeEnvironment env,
                                            const SummaList              args,
                                            [[maybe_unused]] void*       userdata,
                                            SummaSchemeValue*            out) {
    if (!args || args->length != 3u)
        return summa_wp_scm_err("worker-pool-map - expects (worker-pool-map pool proc list)");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp)
        return summa_wp_scm_err("worker-pool-map - invalid or shut-down worker pool handle");

    size_t count = 0u;
    if (!summa_scheme_is_proper_list(&args->value[2], &count))
        return summa_wp_scm_err("worker-pool-map - 3rd argument must be a proper list");
    if (count == 0u) {
        *out = summa_make_scheme_null();
        return summa_success();
    }

    char* boot      = nullptr;
    char* proc_expr = nullptr;
    if (!summa_wp_scm_serialize_proc(&sp->std_names, &args->value[1], &boot, &proc_expr)) {
        free(boot);
        free(proc_expr);
        return summa_wp_scm_err("worker-pool-map - failed serializing Scheme procedure");
    }

    if (sp->backend == SUMMA_WP_SCM_BACKEND_THREADS) {
        SummaWpScmJob**     jobs = calloc(count, sizeof(*jobs));
        SummaWorkerFuture** futs = calloc(count, sizeof(*futs));
        SummaSchemeValue*   vals = calloc(count, sizeof(*vals));
        if (!jobs || !futs || !vals) {
            free(jobs);
            free(futs);
            free(vals);
            free(boot);
            free(proc_expr);
            return summa_wp_scm_err("worker-pool-map - out of memory");
        }

        SummaSchemeValue cur       = args->value[2];
        bool             submit_ok = true;
        size_t           submitted = 0u;
        for (size_t i = 0u; i < count; ++i) {
            const SummaSchemeValue* item = &cur.value.pair->car;
            jobs[i]                      = calloc(1u, sizeof(*jobs[i]));
            if (!jobs[i]) {
                submit_ok = false;
                break;
            }
            jobs[i]->bootstrap = summa_wp_scm_strdup(boot);
            jobs[i]->call_expr = summa_wp_scm_build_call_expr(proc_expr, item, 1u);
            if (!jobs[i]->bootstrap || !jobs[i]->call_expr) {
                submit_ok = false;
                break;
            }
            futs[i] = summa_worker_pool_submit_future(
                sp->thread_pool, summa_wp_scm_thread_task_fn, jobs[i], SUMMA_WP_PRIO_NORMAL);
            if (!futs[i]) {
                submit_ok = false;
                break;
            }
            submitted++;
            cur = cur.value.pair->cdr;
        }
        free(boot);
        free(proc_expr);

        SummaSchemeError first_err = summa_success();
        size_t           filled    = 0u;
        for (size_t i = 0u; i < submitted; ++i) {
            SummaWpScmResult* r = summa_worker_future_get(futs[i]);
            if (submit_ok && !first_err.had) {
                SummaSchemeError derr = summa_wp_scm_deserialize_result(env, r, &vals[i]);
                if (derr.had)
                    first_err = derr;
                else
                    filled++;
            }
            summa_wp_scm_result_free(r);
            summa_worker_future_destroy(futs[i]);
        }
        for (size_t i = 0u; i < count; ++i)
            summa_wp_scm_job_free(jobs[i]);
        free(jobs);
        free(futs);

        if (!submit_ok || first_err.had) {
            for (size_t i = 0u; i < filled; ++i)
                summa_scheme_value_free(&vals[i]);
            free(vals);
            return first_err.had ? first_err : summa_wp_scm_err("worker-pool-map - task submission failed");
        }

        *out = summa_scheme_list_from_array(vals, count);
        free(vals);
        return summa_success();
    }

#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    uint64_t*         jids = calloc(count, sizeof(*jids));
    SummaSchemeValue* vals = calloc(count, sizeof(*vals));
    if (!jids || !vals) {
        free(jids);
        free(vals);
        free(boot);
        free(proc_expr);
        return summa_wp_scm_err("worker-pool-map - out of memory");
    }

    SummaSchemeValue cur       = args->value[2];
    bool             submit_ok = true;
    size_t           submitted = 0u;
    for (size_t i = 0u; i < count; ++i) {
        const SummaSchemeValue* item = &cur.value.pair->car;
        char*                   cex  = summa_wp_scm_build_call_expr(proc_expr, item, 1u);
        if (!cex) {
            submit_ok = false;
            break;
        }
        SummaDron pl = summa_dron_make_map();
        summa_dron_map_set(&pl, summa_dron_make_keyword("bootstrap"), summa_dron_make_string(boot));
        summa_dron_map_set(&pl, summa_dron_make_keyword("expr"), summa_dron_make_string(cex));
        free(cex);

        jids[i] = summa_worker_ipc_submit(sp->ipc_pool, "eval", &pl);
        summa_dron_free(&pl);
        if (jids[i] == 0u) {
            submit_ok = false;
            break;
        }
        submitted++;
        cur = cur.value.pair->cdr;
    }
    free(boot);
    free(proc_expr);

    SummaSchemeError first_err = summa_success();
    size_t           filled    = 0u;
    for (size_t i = 0u; i < submitted; ++i) {
        SummaWorkerIpcReply rep = {0};
        if (!summa_worker_ipc_recv_id(sp->ipc_pool, jids[i], 0, &rep)) {
            if (!first_err.had)
                first_err = summa_wp_scm_err("worker-pool-map - IPC timeout or error receiving result");
            continue;
        }
        if (submit_ok && !first_err.had) {
            if (!rep.ok) {
                first_err = summa_wp_scm_err(rep.error ? rep.error : "IPC task failed");
            } else if (rep.payload.type == SummaDronMap) {
                const SummaDron* uv = summa_dron_map_get_keyword(&rep.payload, "unspecified");
                const SummaDron* ev = summa_dron_map_get_keyword(&rep.payload, "expr");
                SummaWpScmResult tr = {
                    .ok             = true,
                    .is_unspecified = (uv && uv->type == SummaDronBool) ? uv->as.boolean : false,
                    .result_expr    = (ev && ev->type == SummaDronString) ? ev->as.slice.data : "'()",
                    .error_msg      = nullptr,
                };
                SummaSchemeError derr = summa_wp_scm_deserialize_result(env, &tr, &vals[i]);
                if (derr.had)
                    first_err = derr;
                else
                    filled++;
            } else {
                first_err = summa_wp_scm_err("worker-pool-map - malformed IPC result payload");
            }
        }
        summa_worker_ipc_reply_free(&rep);
    }
    free(jids);

    if (!submit_ok || first_err.had) {
        for (size_t i = 0u; i < filled; ++i)
            summa_scheme_value_free(&vals[i]);
        free(vals);
        return first_err.had ? first_err : summa_wp_scm_err("worker-pool-map - IPC submission failed");
    }

    *out = summa_scheme_list_from_array(vals, count);
    free(vals);
    return summa_success();
#else
    free(boot);
    free(proc_expr);
    return summa_wp_scm_err("worker-pool-map - IPC backend unavailable");
#endif
}

static SummaSchemeError summa_wp_native_make_strand([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_wp_scm_err("make-worker-strand - expects 1 pool argument");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp)
        return summa_wp_scm_err("make-worker-strand - invalid or shut-down worker pool handle");

    SummaWpScmStrand* st = calloc(1u, sizeof(*st));
    if (!st)
        return summa_wp_scm_err("make-worker-strand - out of memory");
    st->pool_id = sp->id;

    if (sp->backend == SUMMA_WP_SCM_BACKEND_THREADS) {
        st->c_strand = summa_worker_strand_create(sp->thread_pool);
        if (!st->c_strand) {
            free(st);
            return summa_wp_scm_err("make-worker-strand - failed creating C worker strand");
        }
    }

    if (!summa_wp_scm_reg_strand(st)) {
        if (st->c_strand)
            summa_worker_strand_destroy(st->c_strand);
        free(st);
        return summa_wp_scm_err("make-worker-strand - out of memory registering strand");
    }

    *out = summa_wp_scm_make_handle("%summa-worker-strand", st->id);
    return summa_success();
}

static SummaSchemeError summa_wp_native_submit_on_strand([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length < 2u)
        return summa_wp_scm_err(
            "worker-pool-submit-on-strand - expects (worker-pool-submit-on-strand pool strand [fence] proc arg ...)");

    SummaWpScmPool*   sp       = nullptr;
    SummaWpScmStrand* st       = nullptr;
    size_t            next_idx = 0u;

    /* Support both (worker-pool-submit-on-strand pool strand proc ...) and (worker-pool-submit-on-strand strand proc
     * ...) */
    st = summa_wp_scm_lookup_strand(&args->value[0]);
    if (st) {
        summa_wp_scm_lock();
        sp = summa_wp_scm_find_pool_by_id_locked(st->pool_id);
        if (sp && sp->destroyed)
            sp = nullptr;
        summa_wp_scm_unlock();
        next_idx = 1u;
    } else {
        if (args->length < 3u)
            return summa_wp_scm_err("worker-pool-submit-on-strand - expects (worker-pool-submit-on-strand pool strand "
                                    "[fence] proc arg ...)");
        sp = summa_wp_scm_lookup_pool(&args->value[0]);
        st = summa_wp_scm_lookup_strand(&args->value[1]);
        if (!sp)
            return summa_wp_scm_err("worker-pool-submit-on-strand - invalid or shut-down pool handle");
        if (!st)
            return summa_wp_scm_err("worker-pool-submit-on-strand - invalid strand handle");
        if (st->pool_id != sp->id)
            return summa_wp_scm_err("worker-pool-submit-on-strand - strand does not belong to pool");
        next_idx = 2u;
    }

    if (!sp)
        return summa_wp_scm_err("worker-pool-submit-on-strand - backing pool is shut down");

    SummaWpScmFence* fence = summa_wp_scm_lookup_fence(&args->value[next_idx]);
    if (fence) {
        next_idx++;
        if (next_idx >= args->length)
            return summa_wp_scm_err("worker-pool-submit-on-strand - expected procedure after fence");
    }

    const SummaSchemeValue* argv = (args->length > next_idx + 1u) ? &args->value[next_idx + 1u] : nullptr;
    size_t                  argc = (args->length > next_idx + 1u) ? (args->length - next_idx - 1u) : 0u;
    return summa_wp_scm_submit_impl(sp, st, fence, &args->value[next_idx], argv, argc, out);
}

static SummaSchemeError summa_wp_native_make_fence([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (args && args->length > 1u)
        return summa_wp_scm_err("make-worker-fence - expects 0 or 1 optional pool argument");

    SummaWpScmPool* sp = nullptr;
    if (args && args->length == 1u) {
        sp = summa_wp_scm_lookup_pool(&args->value[0]);
        if (!sp)
            return summa_wp_scm_err("make-worker-fence - optional argument must be a valid worker pool");
    }

    SummaWpScmFence* f = calloc(1u, sizeof(*f));
    if (!f)
        return summa_wp_scm_err("make-worker-fence - out of memory");
    if (sp) {
        f->pool_id = sp->id;
        summa_worker_fence_init_pool(&f->c_fence, sp->thread_pool);
    } else {
        summa_worker_fence_init(&f->c_fence);
    }

    if (!summa_wp_scm_reg_fence(f)) {
        summa_worker_fence_destroy(&f->c_fence);
        free(f);
        return summa_wp_scm_err("make-worker-fence - out of memory registering fence");
    }

    *out = summa_wp_scm_make_handle("%summa-worker-fence", f->id);
    return summa_success();
}

static SummaSchemeError summa_wp_scm_fetch_future(SummaWpScmFuture* sf) {
    if (sf->fetched)
        return summa_success();

    if (sf->c_fut) {
        SummaWpScmResult* r = summa_worker_future_get(sf->c_fut);
        sf->cached_res      = r;
        sf->fetched         = true;
        if (!r)
            sf->cancelled = true;
        return summa_success();
    }

#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    if (sf->ipc_job_id != 0u) {
        summa_wp_scm_lock();
        SummaWpScmPool*     sp = summa_wp_scm_find_pool_by_id_locked(sf->pool_id);
        SummaWorkerIpcPool* ip = (sp && !sp->destroyed) ? sp->ipc_pool : nullptr;
        summa_wp_scm_unlock();
        if (!ip)
            return summa_wp_scm_err("future-get - IPC pool is shut down");

        SummaWorkerIpcReply rep = {0};
        if (!summa_worker_ipc_recv_id(ip, sf->ipc_job_id, 0, &rep))
            return summa_wp_scm_err("future-get - IPC timeout or error receiving result");

        SummaWpScmResult* r = calloc(1u, sizeof(*r));
        if (!r) {
            summa_worker_ipc_reply_free(&rep);
            return summa_wp_scm_err("future-get - out of memory");
        }
        r->ok = rep.ok;
        if (rep.ok && rep.payload.type == SummaDronMap) {
            const SummaDron* uv = summa_dron_map_get_keyword(&rep.payload, "unspecified");
            const SummaDron* ev = summa_dron_map_get_keyword(&rep.payload, "expr");
            r->is_unspecified   = (uv && uv->type == SummaDronBool) ? uv->as.boolean : false;
            r->result_expr      = (ev && ev->type == SummaDronString && ev->as.slice.data)
                                      ? summa_wp_scm_strdup(ev->as.slice.data)
                                      : summa_wp_scm_strdup("'()");
        } else {
            r->error_msg = summa_wp_scm_strdup(rep.error ? rep.error : "IPC task failed");
        }
        summa_worker_ipc_reply_free(&rep);
        sf->cached_res = r;
        sf->fetched    = true;
        return summa_success();
    }
#endif

    sf->fetched = true;
    return summa_success();
}

static SummaSchemeError summa_wp_native_wait(const SummaSchemeEnvironment env,
                                             const SummaList              args,
                                             [[maybe_unused]] void*       userdata,
                                             SummaSchemeValue*            out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_wp_scm_err("worker-pool-wait - expects (worker-pool-wait fence [pool])");

    SummaWpScmFence* f = summa_wp_scm_lookup_fence(&args->value[0]);
    if (f) {
        SummaWorkerPool* steal_pool = f->c_fence.pool;
        if (args->length == 2u) {
            SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[1]);
            if (sp && sp->thread_pool)
                steal_pool = sp->thread_pool;
        }
        if (steal_pool)
            summa_worker_fence_wait_steal(&f->c_fence, steal_pool);
        else
            summa_worker_fence_wait(&f->c_fence);

#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
        /* Also wait for any IPC jobs attached to this fence. */
        summa_wp_scm_lock();
        size_t    n_ipc = f->ipc_job_len;
        uint64_t* ids   = nullptr;
        if (n_ipc > 0u) {
            ids = malloc(n_ipc * sizeof(*ids));
            if (ids)
                memcpy(ids, f->ipc_job_ids, n_ipc * sizeof(*ids));
            f->ipc_job_len = 0u;
        }
        summa_wp_scm_unlock();
        if (ids) {
            for (size_t i = 0u; i < n_ipc; ++i) {
                summa_wp_scm_lock();
                SummaWpScmFuture* target = nullptr;
                for (size_t k = 0u; k < SUMMA_WP_SCM_NFUT; ++k) {
                    if (SUMMA_WP_SCM_FUTURES[k] && SUMMA_WP_SCM_FUTURES[k]->ipc_job_id == ids[i]) {
                        target = SUMMA_WP_SCM_FUTURES[k];
                        break;
                    }
                }
                summa_wp_scm_unlock();
                if (target) {
                    SummaSchemeError ferr = summa_wp_scm_fetch_future(target);
                    if (ferr.had) {
                        free(ids);
                        return ferr;
                    }
                }
            }
            free(ids);
        }
#endif

        *out = summa_make_scheme_boolean(true);
        return summa_success();
    }

    /* Convenience: also allow waiting directly on a future handle. */
    SummaWpScmFuture* sf = summa_wp_scm_lookup_future(&args->value[0]);
    if (sf) {
        SummaSchemeError ferr = summa_wp_scm_fetch_future(sf);
        if (ferr.had)
            return ferr;
        return summa_wp_scm_deserialize_result(env, sf->cached_res, out);
    }

    return summa_wp_scm_err("worker-pool-wait - invalid fence handle");
}

static SummaSchemeError summa_wp_native_future_get(const SummaSchemeEnvironment env,
                                                   const SummaList              args,
                                                   [[maybe_unused]] void*       userdata,
                                                   SummaSchemeValue*            out) {
    if (!args || args->length != 1u)
        return summa_wp_scm_err("future-get - expects 1 future argument");

    SummaWpScmFuture* sf = summa_wp_scm_lookup_future(&args->value[0]);
    if (!sf)
        return summa_wp_scm_err("future-get - invalid future handle");

    SummaSchemeError ferr = summa_wp_scm_fetch_future(sf);
    if (ferr.had)
        return ferr;

    if (sf->cancelled && !sf->cached_res) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_wp_scm_deserialize_result(env, sf->cached_res, out);
}

static SummaSchemeError summa_wp_native_future_ready([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_wp_scm_err("future-ready? - expects 1 future argument");

    SummaWpScmFuture* sf = summa_wp_scm_lookup_future(&args->value[0]);
    if (!sf)
        return summa_wp_scm_err("future-ready? - invalid future handle");

    if (sf->fetched) {
        *out = summa_make_scheme_boolean(true);
        return summa_success();
    }
    if (sf->c_fut) {
        *out = summa_make_scheme_boolean(summa_worker_future_ready(sf->c_fut));
        return summa_success();
    }
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    if (sf->ipc_job_id != 0u) {
        summa_wp_scm_lock();
        SummaWpScmPool*     sp = summa_wp_scm_find_pool_by_id_locked(sf->pool_id);
        SummaWorkerIpcPool* ip = (sp && !sp->destroyed) ? sp->ipc_pool : nullptr;
        summa_wp_scm_unlock();
        if (ip) {
            SummaWorkerIpcReply rep = {0};
            if (summa_worker_ipc_recv_id(ip, sf->ipc_job_id, -1, &rep)) {
                SummaWpScmResult* r = calloc(1u, sizeof(*r));
                if (r) {
                    r->ok = rep.ok;
                    if (rep.ok && rep.payload.type == SummaDronMap) {
                        const SummaDron* uv = summa_dron_map_get_keyword(&rep.payload, "unspecified");
                        const SummaDron* ev = summa_dron_map_get_keyword(&rep.payload, "expr");
                        r->is_unspecified   = (uv && uv->type == SummaDronBool) ? uv->as.boolean : false;
                        r->result_expr      = (ev && ev->type == SummaDronString && ev->as.slice.data)
                                                  ? summa_wp_scm_strdup(ev->as.slice.data)
                                                  : summa_wp_scm_strdup("'()");
                    } else {
                        r->error_msg = summa_wp_scm_strdup(rep.error ? rep.error : "IPC task failed");
                    }
                    sf->cached_res = r;
                    sf->fetched    = true;
                }
                summa_worker_ipc_reply_free(&rep);
                *out = summa_make_scheme_boolean(true);
                return summa_success();
            }
        }
    }
#endif
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_wp_native_future_cancel([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_wp_scm_err("future-cancel! - expects 1 future argument");

    SummaWpScmFuture* sf = summa_wp_scm_lookup_future(&args->value[0]);
    if (!sf)
        return summa_wp_scm_err("future-cancel! - invalid future handle");

    bool ok = false;
    if (sf->c_fut) {
        ok = summa_worker_future_cancel(sf->c_fut);
        if (ok)
            sf->cancelled = true;
    }
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_wp_native_drain([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_wp_scm_err("worker-pool-drain - expects 1 pool argument");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp)
        return summa_wp_scm_err("worker-pool-drain - invalid or shut-down worker pool handle");

    if (sp->thread_pool)
        summa_worker_pool_drain(sp->thread_pool);
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    if (sp->ipc_pool) {
        /* Collect any still-unfetched futures belonging to this IPC pool. */
        for (;;) {
            SummaWpScmFuture* pending = nullptr;
            summa_wp_scm_lock();
            for (size_t i = 0u; i < SUMMA_WP_SCM_NFUT; ++i) {
                SummaWpScmFuture* f = SUMMA_WP_SCM_FUTURES[i];
                if (f && f->pool_id == sp->id && f->ipc_job_id != 0u && !f->fetched) {
                    pending = f;
                    break;
                }
            }
            summa_wp_scm_unlock();
            if (!pending)
                break;
            SummaSchemeError ferr = summa_wp_scm_fetch_future(pending);
            if (ferr.had)
                break;
        }
    }
#endif

    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static void summa_wp_scm_destroy_pool_resources(SummaWpScmPool* sp, bool cancel_pending) {
    if (!sp || sp->destroyed)
        return;

    /* Destroy any strands attached to this pool before shutting down the pool. */
    for (size_t i = 0u; i < SUMMA_WP_SCM_NSTRAND; ++i) {
        summa_wp_scm_lock();
        SummaWpScmStrand* st = SUMMA_WP_SCM_STRANDS[i];
        if (st && st->pool_id == sp->id && !st->destroyed)
            st->destroyed = true;
        else
            st = nullptr;
        summa_wp_scm_unlock();
        if (st && st->c_strand) {
            if (!cancel_pending)
                summa_worker_strand_drain(st->c_strand);
            summa_worker_strand_destroy(st->c_strand);
            st->c_strand = nullptr;
        }
    }

    /* Detach fences pointing at this pool so future waits don't touch freed pool. */
    summa_wp_scm_lock();
    for (size_t i = 0u; i < SUMMA_WP_SCM_NFENCE; ++i) {
        SummaWpScmFence* f = SUMMA_WP_SCM_FENCES[i];
        if (f && f->pool_id == sp->id)
            f->c_fence.pool = nullptr;
    }
    sp->destroyed = true;
    summa_wp_scm_unlock();

    if (sp->thread_pool) {
        summa_worker_pool_shutdown(sp->thread_pool, cancel_pending);
        summa_worker_pool_destroy(sp->thread_pool);
        sp->thread_pool = nullptr;
    }
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    if (sp->ipc_pool) {
        summa_worker_ipc_pool_destroy(sp->ipc_pool);
        sp->ipc_pool = nullptr;
    }
#endif
    summa_wp_scm_nameset_free(&sp->std_names);
}

static SummaSchemeError summa_wp_native_shutdown([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length < 1u)
        return summa_wp_scm_err("worker-pool-shutdown! - expects (worker-pool-shutdown! pool [cancel?])");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    bool cancel_pending = false;
    if (args->length == 2u) {
        if (args->value[1].type == SummaSchemeBooleanType) {
            cancel_pending = args->value[1].value.boolean.value;
        } else if (args->value[1].type == SummaSchemePairType) {
            SummaSchemeValue cur = args->value[1];
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* e = &cur.value.pair->car;
                if (e->type == SummaSchemePairType && e->value.pair &&
                    (summa_wp_scm_key_eq(&e->value.pair->car, "cancel?") ||
                     summa_wp_scm_key_eq(&e->value.pair->car, "cancel"))) {
                    const SummaSchemeValue* v = &e->value.pair->cdr;
                    if (v->type == SummaSchemePairType && v->value.pair &&
                        v->value.pair->cdr.type == SummaSchemeNullType)
                        v = &v->value.pair->car;
                    cancel_pending = !(v->type == SummaSchemeBooleanType && !v->value.boolean.value);
                }
                cur = cur.value.pair->cdr;
            }
        }
    } else if (args->length == 3u &&
               (summa_wp_scm_key_eq(&args->value[1], "cancel?") || summa_wp_scm_key_eq(&args->value[1], "cancel"))) {
        cancel_pending = !(args->value[2].type == SummaSchemeBooleanType && !args->value[2].value.boolean.value);
    }

    summa_wp_scm_destroy_pool_resources(sp, cancel_pending);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_wp_native_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_wp_scm_err("worker-pool-stats - expects 1 pool argument");

    SummaWpScmPool* sp = summa_wp_scm_lookup_pool(&args->value[0]);
    if (!sp)
        return summa_wp_scm_err("worker-pool-stats - invalid or shut-down worker pool handle");

    if (sp->thread_pool) {
        SummaWorkerPoolStats st        = summa_worker_pool_stats(sp->thread_pool);
        SummaSchemeValue     items[10] = {
            summa_wp_scm_assoc("backend", summa_make_scheme_symbol("threads")),
            summa_wp_scm_assoc("threads", summa_make_scheme_integer((int64_t)st.thread_count)),
            summa_wp_scm_assoc("workers", summa_make_scheme_integer((int64_t)st.thread_count)),
            summa_wp_scm_assoc("queue-depth", summa_make_scheme_integer((int64_t)st.queue_depth)),
            summa_wp_scm_assoc("queue-capacity", summa_make_scheme_integer((int64_t)st.queue_capacity)),
            summa_wp_scm_assoc("submitted", summa_make_scheme_integer((int64_t)st.submitted)),
            summa_wp_scm_assoc("completed", summa_make_scheme_integer((int64_t)st.completed)),
            summa_wp_scm_assoc("rejected", summa_make_scheme_integer((int64_t)st.rejected)),
            summa_wp_scm_assoc("dropped", summa_make_scheme_integer((int64_t)st.dropped)),
            summa_wp_scm_assoc("stolen", summa_make_scheme_integer((int64_t)st.stolen)),
        };
        *out = summa_scheme_list_from_array(items, 10u);
        return summa_success();
    }

#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
    if (sp->ipc_pool) {
        SummaWorkerIpcStats st       = summa_worker_ipc_stats(sp->ipc_pool);
        const char*         bname    = (sp->backend == SUMMA_WP_SCM_BACKEND_MQ) ? "mq" : "shm";
        SummaSchemeValue    items[8] = {
            summa_wp_scm_assoc("backend", summa_make_scheme_symbol(bname)),
            summa_wp_scm_assoc("workers", summa_make_scheme_integer((int64_t)st.worker_count)),
            summa_wp_scm_assoc("alive-workers", summa_make_scheme_integer((int64_t)st.alive_workers)),
            summa_wp_scm_assoc("submitted", summa_make_scheme_integer((int64_t)st.submitted)),
            summa_wp_scm_assoc("completed", summa_make_scheme_integer((int64_t)st.completed)),
            summa_wp_scm_assoc("failed", summa_make_scheme_integer((int64_t)st.failed)),
            summa_wp_scm_assoc("crashed-workers", summa_make_scheme_integer((int64_t)st.crashed_workers)),
            summa_wp_scm_assoc("native-mq", summa_make_scheme_boolean(st.using_native_mq)),
        };
        *out = summa_scheme_list_from_array(items, 8u);
        return summa_success();
    }
#endif

    *out = summa_make_scheme_null();
    return summa_success();
}

static SummaSchemeError summa_wp_native_is_pool([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    *out = summa_make_scheme_boolean(args && args->length == 1u &&
                                     summa_wp_scm_extract_handle(&args->value[0], "%summa-worker-pool", nullptr));
    return summa_success();
}

static SummaSchemeError summa_wp_native_is_future([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    *out = summa_make_scheme_boolean(args && args->length == 1u &&
                                     summa_wp_scm_extract_handle(&args->value[0], "%summa-worker-future", nullptr));
    return summa_success();
}

static SummaSchemeError summa_wp_native_is_strand([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    *out = summa_make_scheme_boolean(args && args->length == 1u &&
                                     summa_wp_scm_extract_handle(&args->value[0], "%summa-worker-strand", nullptr));
    return summa_success();
}

static SummaSchemeError summa_wp_native_is_fence([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    *out = summa_make_scheme_boolean(args && args->length == 1u &&
                                     summa_wp_scm_extract_handle(&args->value[0], "%summa-worker-fence", nullptr));
    return summa_success();
}

/* ── Public Registration & Teardown ───────────────────────────────────────── */

bool summa_worker_pool_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"make-worker-pool", summa_wp_native_make_pool},
        {"worker-pool-submit", summa_wp_native_submit},
        {"worker-pool-submit-thunk", summa_wp_native_submit_thunk},
        {"worker-pool-map", summa_wp_native_map},
        {"make-worker-strand", summa_wp_native_make_strand},
        {"worker-pool-submit-on-strand", summa_wp_native_submit_on_strand},
        {"make-worker-fence", summa_wp_native_make_fence},
        {"worker-pool-wait", summa_wp_native_wait},
        {"future-get", summa_wp_native_future_get},
        {"future-ready?", summa_wp_native_future_ready},
        {"future-cancel!", summa_wp_native_future_cancel},
        {"worker-pool-drain", summa_wp_native_drain},
        {"worker-pool-shutdown!", summa_wp_native_shutdown},
        {"worker-pool-stats", summa_wp_native_stats},
        {"worker-pool?", summa_wp_native_is_pool},
        {"worker-future?", summa_wp_native_is_future},
        {"worker-strand?", summa_wp_native_is_strand},
        {"worker-fence?", summa_wp_native_is_fence},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

void summa_worker_pool_scheme_shutdown_all(void) {
    /* 1. Shut down and destroy all pools (and their attached strands) first so no worker threads remain. */
    for (size_t i = 0u; i < SUMMA_WP_SCM_NPOOLS; ++i) {
        SummaWpScmPool* sp = SUMMA_WP_SCM_POOLS[i];
        if (sp)
            summa_wp_scm_destroy_pool_resources(sp, false);
    }

    summa_wp_scm_lock();
    SummaWpScmPool**   pools   = SUMMA_WP_SCM_POOLS;
    size_t             npools  = SUMMA_WP_SCM_NPOOLS;
    SummaWpScmStrand** strands = SUMMA_WP_SCM_STRANDS;
    size_t             nstrand = SUMMA_WP_SCM_NSTRAND;
    SummaWpScmFence**  fences  = SUMMA_WP_SCM_FENCES;
    size_t             nfence  = SUMMA_WP_SCM_NFENCE;
    SummaWpScmFuture** futs    = SUMMA_WP_SCM_FUTURES;
    size_t             nfut    = SUMMA_WP_SCM_NFUT;

    SUMMA_WP_SCM_POOLS   = nullptr;
    SUMMA_WP_SCM_NPOOLS  = 0u;
    SUMMA_WP_SCM_CPOOLS  = 0u;
    SUMMA_WP_SCM_STRANDS = nullptr;
    SUMMA_WP_SCM_NSTRAND = 0u;
    SUMMA_WP_SCM_CSTRAND = 0u;
    SUMMA_WP_SCM_FENCES  = nullptr;
    SUMMA_WP_SCM_NFENCE  = 0u;
    SUMMA_WP_SCM_CFENCE  = 0u;
    SUMMA_WP_SCM_FUTURES = nullptr;
    SUMMA_WP_SCM_NFUT    = 0u;
    SUMMA_WP_SCM_CFUT    = 0u;
    summa_wp_scm_unlock();

    /* 2. Free all futures (safe: all worker threads have joined so future_get never blocks). */
    for (size_t i = 0u; i < nfut; ++i) {
        SummaWpScmFuture* sf = futs[i];
        if (!sf)
            continue;
        if (sf->c_fut) {
            if (!sf->fetched) {
                SummaWpScmResult* r = summa_worker_future_get(sf->c_fut);
                summa_wp_scm_result_free(r);
            }
            summa_worker_future_destroy(sf->c_fut);
        }
        summa_wp_scm_result_free(sf->cached_res);
        summa_wp_scm_job_free(sf->job);
        free(sf);
    }
    free(futs);

    /* 3. Free all fences. */
    for (size_t i = 0u; i < nfence; ++i) {
        SummaWpScmFence* f = fences[i];
        if (!f)
            continue;
        summa_worker_fence_destroy(&f->c_fence);
        free(f->ipc_job_ids);
        free(f);
    }
    free(fences);

    /* 4. Free all strand wrappers. */
    for (size_t i = 0u; i < nstrand; ++i) {
        SummaWpScmStrand* st = strands[i];
        if (!st)
            continue;
        if (st->c_strand)
            summa_worker_strand_destroy(st->c_strand);
        free(st);
    }
    free(strands);

    /* 5. Free all pool wrappers. */
    for (size_t i = 0u; i < npools; ++i)
        free(pools[i]);
    free(pools);
}

#endif /* SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION */
