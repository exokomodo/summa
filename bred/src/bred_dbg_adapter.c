#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_adapter.h>
#include <bred/bred_editor.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct BredDbgAdapter {
    char                   name[BRED_DBG_ADAPTER_CAP];
    char                   label[32];
    KmHostValue            open; /* returns a new session: an alist from operation name to procedure */
    struct BredDbgAdapter* next;
};

typedef struct {
    KmHostValue session;
    char        exe[BRED_PATH_CAP];
    bool        failed; /* the poll handler raised; it is not called again */
} BredAdapterCtx;

/* ── Reading values from Scheme ──────────────────────────────────────────── */

static const char* host_text(const KmHostValue* v) {
    return (v->kind == KM_HOST_STRING || v->kind == KM_HOST_SYMBOL) ? v->as.string : nullptr;
}

/* The value under `key`, borrowed from the alist; nil when absent. An entry whose value is itself a list arrives as
 * the list (key item ...), so that value is what follows the key. */
static KmHostValue host_ref(const KmHostValue* alist, const char* key) {
    for (size_t i = 0; alist->kind == KM_HOST_LIST && i < alist->as.list.count; ++i) {
        const KmHostValue* entry = &alist->as.list.items[i];
        const bool         pair  = entry->kind == KM_HOST_PAIR;
        if (!pair && (entry->kind != KM_HOST_LIST || entry->as.list.count == 0u))
            continue;
        const char* name = host_text(pair ? entry->as.pair.car : &entry->as.list.items[0]);
        if (!name || strcmp(name, key) != 0)
            continue;
        if (pair)
            return *entry->as.pair.cdr;
        return (KmHostValue){
            .kind          = KM_HOST_LIST,
            .as.list.items = entry->as.list.items + 1,
            .as.list.count = entry->as.list.count - 1u,
        };
    }
    return km_host_nil();
}

/* Leaves `out` alone when there is no text under `key`. */
static void host_ref_text(const KmHostValue* alist, const char* key, char* out, size_t cap) {
    const KmHostValue v    = host_ref(alist, key);
    const char*       text = host_text(&v);
    if (text)
        snprintf(out, cap, "%s", text);
}

/* Integers, or strings such as "0x7fff0010" for addresses that do not fit a signed 64-bit integer. */
static uint64_t host_ref_u64(const KmHostValue* alist, const char* key) {
    const KmHostValue v    = host_ref(alist, key);
    const char*       text = host_text(&v);
    if (text)
        return (uint64_t)strtoull(text, nullptr, strncmp(text, "0x", 2u) == 0 ? 16 : 10);
    return (v.kind == KM_HOST_INT && v.as.integer > 0) ? (uint64_t)v.as.integer : 0u;
}

static bool host_truthy(const KmHostValue* v) {
    return !(v->kind == KM_HOST_BOOL && !v->as.boolean);
}

static bool host_ref_true(const KmHostValue* alist, const char* key) {
    const KmHostValue v = host_ref(alist, key);
    return v.kind == KM_HOST_BOOL && v.as.boolean;
}

static void host_put(KmHostValue* alist, const char* key, KmHostValue value) {
    (void)km_host_list_push(alist, km_host_pair_new(km_host_symbol_dup(key), value));
}

/* ── Registry ────────────────────────────────────────────────────────────── */

static struct BredDbgAdapter* adapter_find(const BredDbgState* dbg, const char* name) {
    struct BredDbgAdapter* a = dbg->adapters;
    while (a && strcmp(a->name, name) != 0)
        a = a->next;
    return a;
}

/* The import that registers an adapter that ships with bred, or null. */
static const char* adapter_shipped(const char* name) {
    static const struct {
        const char* name;
        const char* import;
    } SHIPPED[] = {
        {"gdb-mi", "(import (bred debug-gdb-mi))"},
        {"dap", "(import (bred debug-dap))"},
        {"gdb-dap", "(import (bred debug-dap))"},
        {"lldb-cli", "(import (bred debug-lldb-cli))"},
        {"daybreak", "(import (bred debug-daybreak))"},
    };
    for (size_t i = 0; i < sizeof(SHIPPED) / sizeof(SHIPPED[0]); ++i) {
        if (strcmp(SHIPPED[i].name, name) == 0)
            return SHIPPED[i].import;
    }
    return nullptr;
}

bool bred_dbg_adapter_available(BredDbgState* dbg, const char* name) {
    if (adapter_find(dbg, name))
        return true;
    BredEditor*       ed     = dbg->host_editor;
    const char* const import = adapter_shipped(name);
    if (!import)
        return false;
    if (!ed || !ed->scheme) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "the %s debugger needs the Scheme runtime", name);
        return false;
    }
    /* Not from init.scm, so that it works under `bred -q` and costs nothing until it is used. */
    char err[160] = {0};
    if (!km_cartridge_eval_with_bindings(ed->scheme, nullptr, 0u, import, nullptr, 0u, err, sizeof(err)))
        snprintf(dbg->last_error, sizeof(dbg->last_error), "cannot load the %.40s debugger: %s", name, err);
    return adapter_find(dbg, name) != nullptr;
}

void bred_dbg_adapters_free(BredDbgState* dbg) {
    while (dbg->adapters) {
        struct BredDbgAdapter* a = dbg->adapters;
        dbg->adapters            = a->next;
        km_host_value_free(&a->open);
        free(a);
    }
}

/* ── Calling an adapter ──────────────────────────────────────────────────── */

/* Calls a handler; the caller frees `out`. False when the adapter has no such operation, when it raised, which `err`
 * then describes, or when it replaced the backend it was called from. */
static bool adapter_call(BredDbgBackend*    be,
                         BredDbgState*      dbg,
                         const char*        op,
                         size_t             argc,
                         const KmHostValue* argv,
                         KmHostValue*       out,
                         char*              err,
                         size_t             err_cap) {
    static const char* const CALLS[] = {"(__dbg_op__)", "(__dbg_op__ __dbg_a__)", "(__dbg_op__ __dbg_a__ __dbg_b__)"};
    *out                             = km_host_nil();
    err[0]                           = '\0';
    const BredAdapterCtx* ctx        = be->ctx;
    BredEditor*           ed         = dbg->host_editor;
    const KmHostValue     proc       = host_ref(&ctx->session, op);
    if (proc.kind != KM_HOST_PROC || argc >= sizeof(CALLS) / sizeof(CALLS[0]))
        return false;
    KmHostBinding binds[3] = {{.name = "__dbg_op__", .value = proc}, {.name = "__dbg_a__"}, {.name = "__dbg_b__"}};
    for (size_t i = 0; i < argc; ++i)
        binds[i + 1u].value = argv[i];
    if (!km_cartridge_eval_with_bindings_value(
            ed->scheme, binds, argc + 1u, CALLS[argc], out, nullptr, 0u, err, err_cap)) {
        char msg[BRED_DBG_MSG_CAP + 64u];
        snprintf(msg, sizeof(msg), "Debug adapter %s: %.200s", op, err);
        bred_editor_log(ed, msg);
        return false;
    }
    return dbg->backend == be || dbg->daybreak == be;
}

/* Runs an inspection operation. Also false when the target resumed, exited, or stopped again meanwhile: what the
 * caller was about to fill in may be gone. */
static bool adapter_query(BredDbgBackend*    be,
                          BredDbgState*      dbg,
                          const char*        op,
                          size_t             argc,
                          const KmHostValue* argv,
                          KmHostValue*       out,
                          char*              err,
                          size_t             err_cap) {
    const uint64_t         seq   = dbg->stop_seq;
    const BredDbgStateKind state = dbg->state;
    return adapter_call(be, dbg, op, argc, argv, out, err, err_cap) && dbg->stop_seq == seq && dbg->state == state;
}

static bool adapter_query_list(
    BredDbgBackend* be, BredDbgState* dbg, const char* op, size_t argc, const KmHostValue* argv, KmHostValue* out) {
    char err[BRED_DBG_MSG_CAP];
    return adapter_query(be, dbg, op, argc, argv, out, err, sizeof(err)) && out->kind == KM_HOST_LIST;
}

/* Takes what a launch or attach returned, or `err` if it raised: a string is the reason it failed. */
static bool adapter_started(BredDbgState* dbg, bool called, const KmHostValue* res, const char* err) {
    const char* msg = called ? host_text(res) : err;
    if (msg && msg[0])
        snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", msg);
    return called && !msg && host_truthy(res);
}

static bool adapter_begin(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg, const char* op) {
    const BredAdapterCtx* ctx = be->ctx;
    KmHostValue           arg = km_host_list_new(6u);
    /* A directory that cannot be entered means the inherited one, as for the backends in C. */
    const bool cwd_ok = cfg->cwd[0] && access(cfg->cwd, X_OK) == 0;
    host_put(&arg, "program", km_host_string_dup(cfg->program));
    host_put(&arg, "args", km_host_string_dup(cfg->args));
    host_put(&arg, "cwd", cwd_ok ? km_host_string_dup(cfg->cwd) : km_host_bool(false));
    host_put(&arg, "exe", ctx->exe[0] ? km_host_string_dup(ctx->exe) : km_host_bool(false));
    host_put(&arg, "pid", km_host_int(cfg->attach_pid));
    host_put(&arg, "stop-on-entry", km_host_bool(cfg->stop_on_entry));
    KmHostValue res = km_host_nil();
    char        err[BRED_DBG_MSG_CAP];
    const bool  called = adapter_call(be, dbg, op, 1u, &arg, &res, err, sizeof(err));
    const bool  ok     = adapter_started(dbg, called, &res, err);
    km_host_value_free(&res);
    km_host_value_free(&arg);
    return ok;
}

static bool adapter_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    const bool ok = adapter_begin(be, dbg, cfg, "launch");
    if (ok && dbg->state == BRED_DBG_LAUNCHING)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return ok;
}

static bool adapter_attach(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    return adapter_begin(be, dbg, cfg, "attach");
}

static bool
adapter_simple(BredDbgBackend* be, BredDbgState* dbg, const char* op, size_t argc, const KmHostValue* argv) {
    KmHostValue res = km_host_nil();
    char        err[BRED_DBG_MSG_CAP];
    const bool  ok = adapter_call(be, dbg, op, argc, argv, &res, err, sizeof(err)) && host_truthy(&res);
    if (err[0])
        snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", err);
    km_host_value_free(&res);
    return ok;
}

static void adapter_stop(BredDbgBackend* be, BredDbgState* dbg) {
    (void)adapter_simple(be, dbg, "stop", 0u, nullptr);
}

static bool adapter_poll(BredDbgBackend* be, BredDbgState* dbg) {
    BredAdapterCtx* ctx = be->ctx;
    if (ctx->failed)
        return false;
    KmHostValue res = km_host_nil();
    char        err[BRED_DBG_MSG_CAP];
    const bool  changed = adapter_call(be, dbg, "poll", 0u, nullptr, &res, err, sizeof(err)) && host_truthy(&res);
    km_host_value_free(&res);
    if (!err[0])
        return changed;
    /* Called every frame: once is enough to report it. */
    if (dbg->backend == be)
        ctx->failed = true;
    snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", err);
    bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_NONE);
    return true;
}

/* The adapter may already have reported the next stop, which must not be overwritten. */
static bool adapter_resume(BredDbgBackend* be, BredDbgState* dbg, const char* op) {
    const uint64_t seq = dbg->stop_seq;
    const bool     ok  = adapter_simple(be, dbg, op, 0u, nullptr);
    if (ok && dbg->state == BRED_DBG_STOPPED && dbg->stop_seq == seq)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return ok;
}

static bool adapter_cont(BredDbgBackend* be, BredDbgState* dbg) {
    return adapter_resume(be, dbg, "continue");
}
static bool adapter_step_over(BredDbgBackend* be, BredDbgState* dbg) {
    return adapter_resume(be, dbg, "step-over");
}
static bool adapter_step_into(BredDbgBackend* be, BredDbgState* dbg) {
    return adapter_resume(be, dbg, "step-into");
}
static bool adapter_step_out(BredDbgBackend* be, BredDbgState* dbg) {
    return adapter_resume(be, dbg, "step-out");
}
static bool adapter_pause(BredDbgBackend* be, BredDbgState* dbg) {
    return adapter_simple(be, dbg, "pause", 0u, nullptr);
}
static bool adapter_sync_bps(BredDbgBackend* be, BredDbgState* dbg) {
    return adapter_simple(be, dbg, "sync-breakpoints", 0u, nullptr);
}

static bool adapter_console(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    KmHostValue arg = km_host_string_dup(cmd);
    const bool  ok  = adapter_simple(be, dbg, "console", 1u, &arg);
    km_host_value_free(&arg);
    return ok;
}

/* ── Inspection ──────────────────────────────────────────────────────────── */

static bool adapter_threads(BredDbgBackend* be, BredDbgState* dbg) {
    KmHostValue    res   = km_host_nil();
    const bool     ok    = adapter_query_list(be, dbg, "threads", 0u, nullptr, &res);
    const size_t   count = ok ? res.as.list.count : 0u;
    BredDbgThread* nt    = count > 0u ? calloc(count, sizeof(*nt)) : nullptr;
    if (ok && (nt || count == 0u)) {
        free(dbg->threads);
        dbg->threads      = nt;
        dbg->thread_count = count;
        dbg->thread_cap   = count;
        for (size_t i = 0; i < count; ++i) {
            const KmHostValue* t = &res.as.list.items[i];
            nt[i].id             = (int64_t)host_ref_u64(t, "id");
            nt[i].stopped        = host_ref_true(t, "stopped");
            snprintf(nt[i].name, sizeof(nt[i].name), "thread");
            host_ref_text(t, "name", nt[i].name, sizeof(nt[i].name));
            if (host_ref_true(t, "current"))
                dbg->active_thread_id = nt[i].id;
        }
    }
    km_host_value_free(&res);
    return ok;
}

static bool adapter_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    const KmHostValue arg   = km_host_int(thread_id);
    KmHostValue       res   = km_host_nil();
    const bool        ok    = adapter_query_list(be, dbg, "stack", 1u, &arg, &res);
    const size_t      count = ok ? res.as.list.count : 0u;
    BredDbgFrame*     nf    = count > 0u ? calloc(count, sizeof(*nf)) : nullptr;
    if (ok && (nf || count == 0u)) {
        free(dbg->frames);
        dbg->frames      = nf;
        dbg->frame_count = count;
        dbg->frame_cap   = count;
        for (size_t i = 0; i < count; ++i) {
            const KmHostValue* f = &res.as.list.items[i];
            nf[i].index          = i;
            nf[i].id             = (int64_t)host_ref_u64(f, "id");
            nf[i].line           = (size_t)host_ref_u64(f, "line");
            nf[i].col            = (size_t)host_ref_u64(f, "col");
            nf[i].addr           = host_ref_u64(f, "address");
            snprintf(nf[i].func, sizeof(nf[i].func), "??");
            host_ref_text(f, "func", nf[i].func, sizeof(nf[i].func));
            host_ref_text(f, "file", nf[i].raw_file, sizeof(nf[i].raw_file));
        }
    }
    km_host_value_free(&res);
    return ok;
}

static void adapter_fill_var(BredDbgVar* var, const KmHostValue* v) {
    host_ref_text(v, "name", var->name, sizeof(var->name));
    host_ref_text(v, "expr", var->eval_expr, sizeof(var->eval_expr));
    host_ref_text(v, "type", var->type_name, sizeof(var->type_name));
    host_ref_text(v, "value", var->raw_val, sizeof(var->raw_val));
    const uint64_t children = host_ref_u64(v, "child-count");
    if (children > 0u) {
        var->has_children   = true;
        var->total_children = (size_t)children;
    }
    var->var_ref = host_ref_u64(v, "ref");
    if (var->var_ref > 0u)
        var->has_children = true;
    bred_dbg_parse_value_meta(var);
}

/* Null with *count 0 for an empty list. */
static BredDbgVar* adapter_make_vars(const KmHostValue* list, size_t* count) {
    const size_t n    = list->kind == KM_HOST_LIST ? list->as.list.count : 0u;
    BredDbgVar*  vars = n > 0u ? calloc(n, sizeof(*vars)) : nullptr;
    *count            = vars ? n : 0u;
    for (size_t i = 0; i < *count; ++i)
        adapter_fill_var(&vars[i], &list->as.list.items[i]);
    return vars;
}

static bool adapter_locals(BredDbgBackend* be, BredDbgState* dbg, int64_t frame_id) {
    const KmHostValue arg = km_host_int(frame_id);
    KmHostValue       res = km_host_nil();
    const bool        ok  = adapter_query_list(be, dbg, "locals", 1u, &arg, &res);
    if (ok) {
        size_t      count = 0u;
        BredDbgVar* vars  = adapter_make_vars(&res, &count);
        bred_dbg_record_prev_locals(dbg->locals, dbg->local_count, vars, count);
        bred_dbg_vars_free(dbg->locals, dbg->local_count);
        dbg->locals      = vars;
        dbg->local_count = count;
        dbg->local_cap   = count;
    }
    km_host_value_free(&res);
    return ok;
}

static const char* adapter_val_kind_name(BredDbgValKind kind) {
    switch (kind) {
    case BRED_DBG_VAL_POINTER:
        return "pointer";
    case BRED_DBG_VAL_ARRAY:
        return "array";
    case BRED_DBG_VAL_STRUCT:
        return "struct";
    default:
        return "scalar";
    }
}

static bool adapter_expand_var(BredDbgBackend* be, BredDbgState* dbg, BredDbgVar* var) {
    if (!var || (!var->eval_expr[0] && var->var_ref == 0u))
        return false;
    const size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(dbg);
    KmHostValue  arg   = km_host_list_new(8u);
    host_put(&arg, "name", km_host_string_dup(var->name));
    host_put(&arg, "expr", km_host_string_dup(var->eval_expr));
    host_put(&arg, "type", km_host_string_dup(var->type_name));
    host_put(&arg, "kind", km_host_symbol_dup(adapter_val_kind_name(var->val_kind)));
    host_put(&arg, "ref", km_host_int((int64_t)var->var_ref));
    host_put(&arg, "child-count", km_host_int((int64_t)var->total_children));
    host_put(&arg, "start", km_host_int((int64_t)var->page_offset));
    host_put(&arg, "count", km_host_int((int64_t)psize));
    KmHostValue res = km_host_nil();
    const bool  ok  = adapter_query_list(be, dbg, "expand", 1u, &arg, &res);
    if (ok) {
        const KmHostValue children = host_ref(&res, "children");
        const uint64_t    total    = host_ref_u64(&res, "child-count");
        const KmHostValue start    = host_ref(&res, "start");
        const KmHostValue more     = host_ref(&res, "more");
        size_t            count    = 0u;
        BredDbgVar*       vars     = adapter_make_vars(&children, &count);
        if (vars) {
            bred_dbg_var_free_children(var);
            var->children    = vars;
            var->child_count = count;
            var->child_cap   = count;
        }
        if (total > 0u)
            var->total_children = (size_t)total;
        if (start.kind == KM_HOST_INT && start.as.integer >= 0)
            var->page_offset = (size_t)start.as.integer;
        var->page_size = psize;
        if (var->total_children > 0u)
            var->has_more_pages = var->page_offset + var->child_count < var->total_children;
        else
            var->has_more_pages = more.kind == KM_HOST_BOOL ? more.as.boolean : var->child_count >= psize;
    }
    km_host_value_free(&res);
    km_host_value_free(&arg);
    return ok;
}

/* Runs `op` on (frame-id expr). A string result is the reason it failed. */
static bool adapter_eval(BredDbgBackend* be,
                         BredDbgState*   dbg,
                         const char*     op,
                         int64_t         frame_id,
                         const char*     expr,
                         KmHostValue*    out,
                         char*           out_err,
                         size_t          err_cap) {
    KmHostValue argv[2] = {km_host_int(frame_id), km_host_string_dup(expr)};
    char        err[BRED_DBG_MSG_CAP];
    const bool  called = adapter_query(be, dbg, op, 2u, argv, out, err, sizeof(err));
    const char* msg    = called ? host_text(out) : err;
    const bool  ok     = called && out->kind == KM_HOST_LIST;
    if (!ok)
        snprintf(out_err, err_cap, "%s", msg && msg[0] ? msg : "evaluation failed");
    km_host_value_free(&argv[1]);
    return ok;
}

static bool adapter_eval_expr(BredDbgBackend* be,
                              BredDbgState*   dbg,
                              int64_t         frame_id,
                              const char*     expr,
                              char*           out_val,
                              size_t          val_cap,
                              char*           out_type,
                              size_t          type_cap,
                              char*           out_err,
                              size_t          err_cap) {
    KmHostValue res = km_host_nil();
    const bool  ok  = adapter_eval(be, dbg, "eval", frame_id, expr, &res, out_err, err_cap);
    if (ok) {
        host_ref_text(&res, "value", out_val, val_cap);
        host_ref_text(&res, "type", out_type, type_cap);
    }
    km_host_value_free(&res);
    return ok;
}

/* Adapters without eval-var get what eval says, without children. */
static bool adapter_eval_var(BredDbgBackend* be,
                             BredDbgState*   dbg,
                             int64_t         frame_id,
                             const char*     expr,
                             BredDbgVar*     out_var,
                             char*           out_err,
                             size_t          err_cap) {
    const BredAdapterCtx* ctx  = be->ctx;
    const KmHostValue     proc = host_ref(&ctx->session, "eval-var");
    const char*           op   = proc.kind == KM_HOST_PROC ? "eval-var" : "eval";
    KmHostValue           res  = km_host_nil();
    const bool            ok   = adapter_eval(be, dbg, op, frame_id, expr, &res, out_err, err_cap);
    if (ok)
        adapter_fill_var(out_var, &res);
    km_host_value_free(&res);
    return ok;
}

/* From a bytevector, or a string of hexadecimal digits. */
static uint8_t* adapter_bytes(const KmHostValue* v, size_t* len) {
    const char*  hex = host_text(v);
    const size_t n   = hex ? strlen(hex) / 2u : v->kind == KM_HOST_BYTEVECTOR ? v->as.bytes.len : 0u;
    uint8_t*     out = (hex || v->kind == KM_HOST_BYTEVECTOR) ? calloc(n > 0u ? n : 1u, 1u) : nullptr;
    *len             = out ? n : 0u;
    for (size_t i = 0; i < *len; ++i) {
        if (hex) {
            const char pair[3] = {hex[i * 2u], hex[i * 2u + 1u], '\0'};
            out[i]             = (uint8_t)strtoul(pair, nullptr, 16);
        } else {
            out[i] = v->as.bytes.data[i];
        }
    }
    return out;
}

static bool adapter_read_memory(
    BredDbgBackend* be, BredDbgState* dbg, const char* addr_expr, size_t size, BredDbgMemView* out_view) {
    KmHostValue argv[2] = {km_host_string_dup(addr_expr), km_host_int((int64_t)size)};
    KmHostValue res     = km_host_nil();
    bool        ok      = adapter_query_list(be, dbg, "memory", 2u, argv, &res);
    if (ok) {
        const KmHostValue data  = host_ref(&res, "bytes");
        size_t            len   = 0u;
        uint8_t*          bytes = adapter_bytes(&data, &len);
        ok                      = bytes != nullptr;
        if (ok) {
            free(out_view->bytes);
            out_view->bytes     = bytes;
            out_view->len       = len;
            out_view->base_addr = host_ref_u64(&res, "address");
            out_view->valid     = true;
            snprintf(out_view->addr_expr, sizeof(out_view->addr_expr), "%s", addr_expr);
        }
    }
    km_host_value_free(&res);
    km_host_value_free(&argv[0]);
    return ok;
}

static bool adapter_registers(BredDbgBackend* be, BredDbgState* dbg) {
    KmHostValue      res   = km_host_nil();
    const bool       ok    = adapter_query_list(be, dbg, "registers", 0u, nullptr, &res);
    const size_t     count = ok ? res.as.list.count : 0u;
    BredDbgRegister* regs  = count > 0u ? calloc(count, sizeof(*regs)) : nullptr;
    if (regs) {
        for (size_t i = 0; i < count; ++i) {
            host_ref_text(&res.as.list.items[i], "name", regs[i].name, sizeof(regs[i].name));
            host_ref_text(&res.as.list.items[i], "value", regs[i].value, sizeof(regs[i].value));
        }
        bred_dbg_record_prev_regs(dbg->regs, dbg->reg_count, regs, count);
        free(dbg->regs);
        dbg->regs      = regs;
        dbg->reg_count = count;
        dbg->reg_cap   = count;
    }
    km_host_value_free(&res);
    return ok;
}

static bool adapter_disasm(BredDbgBackend* be, BredDbgState* dbg, uint64_t addr, size_t count) {
    const KmHostValue  argv[2] = {km_host_uint64(addr), km_host_int((int64_t)count)};
    KmHostValue        res     = km_host_nil();
    const bool         ok      = adapter_query_list(be, dbg, "disassemble", 2u, argv, &res);
    const size_t       n       = ok ? res.as.list.count : 0u;
    BredDbgDisasmLine* lines   = n > 0u ? calloc(n, sizeof(*lines)) : nullptr;
    if (lines) {
        for (size_t i = 0; i < n; ++i) {
            lines[i].addr  = host_ref_u64(&res.as.list.items[i], "address");
            lines[i].is_pc = lines[i].addr == addr;
            host_ref_text(&res.as.list.items[i], "text", lines[i].text, sizeof(lines[i].text));
        }
        free(dbg->disasm);
        dbg->disasm       = lines;
        dbg->disasm_count = n;
        dbg->disasm_cap   = n;
    }
    km_host_value_free(&res);
    return ok;
}

/* ── Backend ─────────────────────────────────────────────────────────────── */

static void adapter_destroy(BredDbgBackend* be) {
    BredAdapterCtx* ctx = be->ctx;
    km_host_value_free(&ctx->session);
    free(ctx);
    free(be);
}

/* No restart: without one the session is stopped and launched again. */
#define BRED_ADAPTER_VT(vt_name, vt_kind)         \
    {                                             \
        .name              = (vt_name),           \
        .kind              = (vt_kind),           \
        .launch            = adapter_launch,      \
        .attach            = adapter_attach,      \
        .stop              = adapter_stop,        \
        .poll              = adapter_poll,        \
        .cont              = adapter_cont,        \
        .pause             = adapter_pause,       \
        .step_over         = adapter_step_over,   \
        .step_into         = adapter_step_into,   \
        .step_out          = adapter_step_out,    \
        .sync_breakpoints  = adapter_sync_bps,    \
        .refresh_threads   = adapter_threads,     \
        .refresh_stack     = adapter_stack,       \
        .refresh_locals    = adapter_locals,      \
        .expand_var        = adapter_expand_var,  \
        .eval_expr         = adapter_eval_expr,   \
        .eval_var          = adapter_eval_var,    \
        .read_memory       = adapter_read_memory, \
        .refresh_registers = adapter_registers,   \
        .refresh_disasm    = adapter_disasm,      \
        .send_console      = adapter_console,     \
        .destroy           = adapter_destroy,     \
    }

static const BredDbgBackendVTable* adapter_vtable(BredDbgBackendKind kind) {
    static const BredDbgBackendVTable ADAPTER  = BRED_ADAPTER_VT("adapter", BRED_DBG_BACKEND_ADAPTER);
    static const BredDbgBackendVTable GDB_MI   = BRED_ADAPTER_VT("gdb-mi", BRED_DBG_BACKEND_GDB_MI);
    static const BredDbgBackendVTable DAP      = BRED_ADAPTER_VT("dap", BRED_DBG_BACKEND_DAP);
    static const BredDbgBackendVTable LLDB_CLI = BRED_ADAPTER_VT("lldb-cli", BRED_DBG_BACKEND_LLDB_CLI);
    switch (kind) {
    case BRED_DBG_BACKEND_GDB_MI:
        return &GDB_MI;
    case BRED_DBG_BACKEND_DAP:
        return &DAP;
    case BRED_DBG_BACKEND_LLDB_CLI:
        return &LLDB_CLI;
    default:
        return &ADAPTER;
    }
}

static BredDbgBackend* adapter_open(BredDbgState* dbg, const char* name, BredDbgBackendKind kind, const char* exe) {
    if (!bred_dbg_adapter_available(dbg, name)) {
        if (!dbg->last_error[0])
            snprintf(dbg->last_error, sizeof(dbg->last_error), "no debug adapter named %.100s", name);
        return nullptr;
    }
    const struct BredDbgAdapter* adapter = adapter_find(dbg, name);
    const BredEditor*            ed      = dbg->host_editor;
    BredDbgBackend*              be      = calloc(1u, sizeof(*be));
    BredAdapterCtx*              ctx     = calloc(1u, sizeof(*ctx));
    if (!be || !ctx) {
        free(be);
        free(ctx);
        return nullptr;
    }
    be->vt  = adapter_vtable(kind);
    be->ctx = ctx;
    snprintf(ctx->exe, sizeof(ctx->exe), "%s", exe ? exe : "");
    const KmHostBinding bind     = {.name = "__dbg_open__", .value = adapter->open};
    char                err[200] = {0};
    if (!km_cartridge_eval_with_bindings_value(
            ed->scheme, &bind, 1u, "(__dbg_open__)", &ctx->session, nullptr, 0u, err, sizeof(err))) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", err);
        adapter_destroy(be);
        return nullptr;
    }
    return be;
}

BredDbgBackend*
bred_dbg_adapter_backend_create(BredDbgState* dbg, const char* name, BredDbgBackendKind kind, const char* exe) {
    BredDbgBackend* const be = adapter_open(dbg, name, kind, exe);
    if (be)
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "%s", adapter_find(dbg, name)->label);
    return be;
}

/* ── Daybreak ────────────────────────────────────────────────────────────── */

bool bred_dbg_daybreak_open(BredDbgState* dbg) {
    if (!dbg->daybreak)
        dbg->daybreak = adapter_open(dbg, "daybreak", BRED_DBG_BACKEND_ADAPTER, nullptr);
    return dbg->daybreak != nullptr;
}

bool bred_dbg_daybreak_call(
    BredDbgState* dbg, const char* op, size_t argc, const KmHostValue* argv, KmHostValue* out) {
    char err[BRED_DBG_MSG_CAP];
    *out = km_host_nil();
    return dbg->daybreak && adapter_call(dbg->daybreak, dbg, op, argc, argv, out, err, sizeof(err));
}

/* Calls an operation whose result says nothing. */
static void daybreak_tell(BredDbgState* dbg, const char* op, size_t argc, const KmHostValue* argv) {
    KmHostValue res = km_host_nil();
    (void)bred_dbg_daybreak_call(dbg, op, argc, argv, &res);
    km_host_value_free(&res);
}

void bred_dbg_daybreak_stop(BredDbgState* dbg) {
    daybreak_tell(dbg, "stop", 0u, nullptr);
}

void bred_dbg_daybreak_free(BredDbgState* dbg) {
    if (!dbg->daybreak)
        return;
    bred_dbg_daybreak_stop(dbg);
    adapter_destroy(dbg->daybreak);
    dbg->daybreak = nullptr;
}

static bool is_day_file(const char* path) {
    const size_t len = strlen(path);
    return len >= 4u && strcmp(path + len - 4u, ".day") == 0;
}

void bred_dbg_daybreak_sync_breakpoint_paths(BredDbgState* dbg) {
    for (size_t i = 0; dbg->daybreak && i < dbg->bp_count; ++i) {
        BredDbgBreakpoint* bp = &dbg->bps[i];
        if (!is_day_file(bp->file))
            continue;
        KmHostValue file = km_host_string_dup(bp->file);
        KmHostValue res  = km_host_nil();
        if (bred_dbg_daybreak_call(dbg, "source-path", 1u, &file, &res) && host_text(&res))
            snprintf(bp->remote_file, sizeof(bp->remote_file), "%s", host_text(&res));
        km_host_value_free(&res);
        km_host_value_free(&file);
    }
}

bool bred_dbg_daybreak_prepare(BredDbgState* dbg, const BredDbgLaunchConfig* cfg, BredDbgLaunchConfig* out_cfg) {
    char map[BRED_PATH_CAP + 16u];
    snprintf(map, sizeof(map), "%s.daymap.json", cfg->program);
    if (!dbg->daybreak && !cfg->daybreak_map[0] && !is_day_file(cfg->program) && access(map, F_OK) != 0)
        return true;
    if (!bred_dbg_daybreak_open(dbg))
        return false;
    const bool mock =
        cfg->backend == BRED_DBG_BACKEND_MOCK ||
        (cfg->backend == BRED_DBG_BACKEND_AUTO && dbg->backend && dbg->backend->vt->kind == BRED_DBG_BACKEND_MOCK);
    const char* dir = cfg->daybreak_include_dir;
    KmHostValue arg = km_host_list_new(4u);
    host_put(&arg, "program", km_host_string_dup(cfg->program));
    host_put(&arg, "map", cfg->daybreak_map[0] ? km_host_string_dup(cfg->daybreak_map) : km_host_bool(false));
    host_put(&arg, "include-dir", dir[0] ? km_host_string_dup(dir) : km_host_bool(false));
    host_put(&arg, "build?", km_host_bool(!mock));
    KmHostValue res = km_host_nil();
    char        err[BRED_DBG_MSG_CAP];
    const bool  called = adapter_call(dbg->daybreak, dbg, "launch", 1u, &arg, &res, err, sizeof(err));
    const bool  ok     = adapter_started(dbg, called, &res, err);
    if (ok) {
        host_ref_text(&res, "program", out_cfg->program, sizeof(out_cfg->program));
        bred_dbg_daybreak_sync_breakpoint_paths(dbg);
    }
    km_host_value_free(&res);
    km_host_value_free(&arg);
    return ok;
}

void bred_dbg_daybreak_format_var(BredDbgState* dbg, BredDbgVar* var) {
    if (!dbg || !dbg->daybreak || var->fmt != BRED_DBG_FMT_AUTO)
        return;
    KmHostValue arg = km_host_list_new(3u);
    host_put(&arg, "type", km_host_string_dup(var->type_name));
    host_put(&arg, "value", km_host_string_dup(var->raw_val));
    host_put(&arg, "expr", km_host_string_dup(var->eval_expr));
    KmHostValue res = km_host_nil();
    if (adapter_query_list(dbg->daybreak, dbg, "format", 1u, &arg, &res)) {
        const KmHostValue kind = host_ref(&res, "kind");
        const char*       name = host_text(&kind);
        host_ref_text(&res, "display", var->display_val, sizeof(var->display_val));
        if (name)
            var->val_kind = strcmp(name, "string") == 0 ? BRED_DBG_VAL_STRING : BRED_DBG_VAL_ARRAY;
    }
    km_host_value_free(&res);
    km_host_value_free(&arg);
}

static bool host_list_has(const KmHostValue* list, const char* want) {
    for (size_t i = 0; i < list->as.list.count; ++i) {
        const char* text = host_text(&list->as.list.items[i]);
        if (text && strcmp(text, want) == 0)
            return true;
    }
    return false;
}

void bred_dbg_daybreak_postprocess_locals(BredDbgState* dbg) {
    if (!dbg->daybreak || dbg->local_count == 0u)
        return;
    KmHostValue names  = km_host_list_new(dbg->local_count);
    KmHostValue hidden = km_host_nil();
    for (size_t i = 0; i < dbg->local_count; ++i)
        (void)km_host_list_push(&names, km_host_string_dup(dbg->locals[i].name));
    if (adapter_query_list(dbg->daybreak, dbg, "hidden", 1u, &names, &hidden)) {
        size_t kept = 0u;
        for (size_t i = 0; i < dbg->local_count; ++i) {
            if (host_list_has(&hidden, dbg->locals[i].name))
                bred_dbg_var_cleanup(&dbg->locals[i]);
            else
                dbg->locals[kept++] = dbg->locals[i];
        }
        dbg->local_count = kept;
    }
    km_host_value_free(&hidden);
    km_host_value_free(&names);
    for (size_t i = 0; i < dbg->local_count; ++i)
        bred_dbg_daybreak_format_var(dbg, &dbg->locals[i]);
}

void bred_dbg_daybreak_step(BredDbgState* dbg, bool on) {
    const KmHostValue arg = km_host_bool(on);
    daybreak_tell(dbg, "step", 1u, &arg);
}

/* What the library wants done instead of showing this stop, or null. */
static bool (*daybreak_next_step(BredDbgState* dbg))(BredDbgBackend*, BredDbgState*) {
    if (!dbg->backend || !dbg->backend->vt)
        return nullptr;
    const BredDbgBackendVTable* vt                    = dbg->backend->vt;
    const KmHostValue           arg                   = km_host_bool(dbg->stop_reason == BRED_DBG_STOP_STEP);
    KmHostValue                 res                   = km_host_nil();
    const bool                  ok                    = bred_dbg_daybreak_call(dbg, "next-step", 1u, &arg, &res);
    const char*                 act                   = ok && host_text(&res) ? host_text(&res) : "";
    bool (*const run)(BredDbgBackend*, BredDbgState*) = strcmp(act, "step-out") == 0    ? vt->step_out
                                                        : strcmp(act, "step-over") == 0 ? vt->step_over
                                                        : strcmp(act, "continue") == 0  ? vt->cont
                                                                                        : nullptr;
    km_host_value_free(&res);
    return run;
}

bool bred_dbg_daybreak_handle_stop(BredDbgState* dbg) {
    while (dbg->daybreak && dbg->state == BRED_DBG_STOPPED) {
        bool (*const run)(BredDbgBackend*, BredDbgState*) = daybreak_next_step(dbg);
        if (!run)
            return false;
        dbg->pending_jump_source = false;
        if (!run(dbg->backend, dbg)) {
            bred_dbg_daybreak_step(dbg, false);
            return false;
        }
        if (dbg->state != BRED_DBG_STOPPED)
            return true;
        (void)bred_dbg_refresh_all(dbg->host_editor);
    }
    return false;
}

/* ── Scheme primitives ───────────────────────────────────────────────────── */

bool bred_scm_dbg_register_adapter(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* name  = argc == 3u ? host_text(&argv[0]) : nullptr;
    const char* label = argc == 3u ? host_text(&argv[1]) : nullptr;
    if (!name || !name[0] || strlen(name) >= BRED_DBG_ADAPTER_CAP || !label || argv[2].kind != KM_HOST_PROC) {
        snprintf(err, err_cap, "dbg/register-adapter! expects (name label open-session), the last a procedure");
        return false;
    }
    BredDbgBackendKind builtin = BRED_DBG_BACKEND_AUTO;
    if (bred_dbg_backend_from_name(name, &builtin) && !adapter_shipped(name)) {
        snprintf(err, err_cap, "dbg/register-adapter!: \"%s\" already names a backend built into bred", name);
        return false;
    }
    BredDbgState*          dbg = bred_dbg_ensure(ud);
    struct BredDbgAdapter* a   = dbg ? adapter_find(dbg, name) : nullptr;
    if (dbg && !a) {
        a = calloc(1u, sizeof(*a));
        if (a) {
            a->next       = dbg->adapters;
            dbg->adapters = a;
        }
    }
    if (!a) {
        snprintf(err, err_cap, "dbg/register-adapter!: out of memory");
        return false;
    }
    snprintf(a->name, sizeof(a->name), "%s", name);
    snprintf(a->label, sizeof(a->label), "%s", label);
    km_host_value_free(&a->open);
    a->open = km_host_value_clone(&argv[2]);
    *out    = km_host_bool(true);
    return true;
}

/* The state adapters report to: null unless one is active, so that a late report cannot disturb another backend. */
static BredDbgState* adapter_active(BredEditor* ed) {
    BredDbgState* dbg = ed->dbg;
    return dbg && dbg->backend && dbg->backend->vt->destroy == adapter_destroy ? dbg : nullptr;
}

bool bred_scm_dbg_notify_stopped(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const struct {
        const char*       name;
        BredDbgStopReason reason;
    } REASONS[] = {
        {"breakpoint", BRED_DBG_STOP_BREAKPOINT},
        {"step", BRED_DBG_STOP_STEP},
        {"pause", BRED_DBG_STOP_PAUSE},
        {"signal", BRED_DBG_STOP_SIGNAL},
        {"exception", BRED_DBG_STOP_EXCEPTION},
        {"entry", BRED_DBG_STOP_ENTRY},
    };
    const char*       name   = argc >= 1u ? host_text(&argv[0]) : nullptr;
    BredDbgStopReason reason = BRED_DBG_STOP_NONE;
    for (size_t i = 0; name && i < sizeof(REASONS) / sizeof(REASONS[0]); ++i) {
        if (strcmp(REASONS[i].name, name) == 0)
            reason = REASONS[i].reason;
    }
    if (reason == BRED_DBG_STOP_NONE) {
        snprintf(err,
                 err_cap,
                 "dbg/notify-stopped! expects 'breakpoint, 'step, 'pause, 'signal, 'exception, or 'entry, then an "
                 "optional thread id");
        return false;
    }
    BredDbgState* dbg = adapter_active(ud);
    if (dbg) {
        if (argc >= 2u && argv[1].kind == KM_HOST_INT)
            dbg->active_thread_id = argv[1].as.integer;
        bred_dbg_notify_stopped(dbg, reason);
    }
    *out = km_host_bool(dbg != nullptr);
    return true;
}

bool bred_scm_dbg_notify_running(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredDbgState* dbg = adapter_active(ud);
    if (dbg)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    *out = km_host_bool(dbg != nullptr);
    return true;
}

bool bred_scm_dbg_notify_exited(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "dbg/notify-exited! expects an exit code");
        return false;
    }
    BredDbgState* dbg = adapter_active(ud);
    if (dbg)
        bred_dbg_notify_exited(dbg, (int)argv[0].as.integer);
    *out = km_host_bool(dbg != nullptr);
    return true;
}

bool bred_scm_dbg_console_append(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* text = argc >= 1u ? host_text(&argv[0]) : nullptr;
    if (!text) {
        snprintf(err, err_cap, "dbg/console-append! expects a string");
        return false;
    }
    bred_dbg_console_append(ud, text, strlen(text));
    *out = km_host_bool(true);
    return true;
}

bool bred_scm_dbg_output_append(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    const char* text = argc >= 1u ? host_text(&argv[0]) : nullptr;
    if (!text) {
        snprintf(err, err_cap, "dbg/output-append! expects a string");
        return false;
    }
    bred_dbg_output_append(ud, text, strlen(text));
    *out = km_host_bool(true);
    return true;
}

/* What an adapter must set: unlike dbg/breakpoints, `file` is the path the debug info uses, and `condition` leaves out
 * Scheme conditions, which bred checks itself. */
bool bred_scm_dbg_adapter_breakpoints(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed    = ud;
    const size_t      count = ed->dbg ? ed->dbg->bp_count : 0u;
    *out                    = km_host_list_new(count);
    for (size_t i = 0; i < count; ++i) {
        const BredDbgBreakpoint* bp     = &ed->dbg->bps[i];
        const bool               native = bp->condition[0] && !bp->is_scheme_cond;
        KmHostValue              obj    = km_host_list_new(6u);
        host_put(&obj, "id", km_host_int((int64_t)bp->id));
        host_put(&obj, "file", km_host_string_dup(bp->remote_file[0] ? bp->remote_file : bp->file));
        host_put(&obj, "line", km_host_int((int64_t)bp->line));
        host_put(&obj, "col", km_host_int((int64_t)bp->col));
        host_put(&obj, "enabled", km_host_bool(bp->enabled));
        host_put(&obj, "condition", native ? km_host_string_dup(bp->condition) : km_host_bool(false));
        (void)km_host_list_push(out, obj);
    }
    return true;
}

bool bred_scm_dbg_breakpoint_verified(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc < 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "dbg/breakpoint-verified! expects a breakpoint id, then an optional boolean");
        return false;
    }
    const BredEditor* ed    = ud;
    bool              found = false;
    for (size_t i = 0; ed->dbg && i < ed->dbg->bp_count; ++i) {
        if ((int64_t)ed->dbg->bps[i].id == argv[0].as.integer) {
            ed->dbg->bps[i].verified = argc < 2u || host_truthy(&argv[1]);
            found                    = true;
        }
    }
    *out = km_host_bool(found);
    return true;
}
