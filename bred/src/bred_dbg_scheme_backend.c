#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_scheme_backend.h>
#include <bred/bred_editor.h>
#include <komodo/km_cartridge.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/scheme/scheme.h>

enum {
    SCM_DBG_VALUE_CAP    = 512,
    SCM_DBG_NAME_CAP     = 128,
    SCM_DBG_MSG_CAP      = 256,
    SCM_DBG_DEFAULT_PAGE = 32,
};

typedef enum {
    SCM_REQ_NONE = 0,
    SCM_REQ_LOCALS,
    SCM_REQ_EVAL,
    SCM_REQ_EXPAND,
} ScmDbgReqKind;

typedef struct {
    char   file[BRED_PATH_CAP];
    size_t line;
    size_t col;
    char   condition[SCM_DBG_VALUE_CAP];
    bool   enabled;
} ScmDbgBpCopy;

typedef struct {
    uint64_t         ref;
    SummaSchemeValue val;
} ScmVarSlot;

typedef struct {
    ScmVarSlot* items;
    size_t      count;
    size_t      cap;
    uint64_t    next_ref;
} ScmVarSlotTable;

struct BredDbgSchemeCtx {
    pthread_mutex_t mu;
    pthread_cond_t  cond_cmd;
    pthread_cond_t  cond_reply;
    pthread_t       worker;
    bool            worker_started;
    bool            running;
    bool            paused;
    bool            finished;
    bool            abort_req;
    bool            was_aborted;
    bool            stop_event_unread;
    bool            exit_event_unread;
    bool            had_error;
    int             exit_code;

    const char*         stop_reason; /* static */
    SummaSchemeStepMode resume_mode;
    bool                stop_on_entry;

    char  program[BRED_PATH_CAP];
    char* source_text;
    char  last_error[SCM_DBG_MSG_CAP];
    char  status_extra[SCM_DBG_MSG_CAP];

    SummaSchemeDebugContext* live_dbg_ctx;
    bool                     pause_req; /* paused before the program's thread had a context */

    char*  out_buf;
    size_t out_len;
    size_t out_cap;

    ScmDbgBpCopy* bps;
    size_t        bp_count;
    bool          bps_dirty;

    KmHostValue frames; /* at the last stop, as the stack operation of an adapter returns them */

    /* One request at a time, answered by the paused worker, which alone may touch Scheme values. */
    ScmDbgReqKind req_kind;
    bool          req_done;
    int64_t       req_frame_id;
    uint64_t      req_var_ref;
    size_t        req_page_start;
    size_t        req_page_count;
    char          req_expr[BRED_PATH_CAP];
    KmHostValue   req_answer; /* a string says what went wrong */
};

static char* scm_be_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static void scm_vars_slots_clear(ScmVarSlotTable* tbl) {
    for (size_t i = 0; i < tbl->count; i++) {
        summa_scheme_value_free(&tbl->items[i].val);
    }
    tbl->count    = 0u;
    tbl->next_ref = 1u;
}

static void scm_vars_slots_free(ScmVarSlotTable* tbl) {
    scm_vars_slots_clear(tbl);
    free(tbl->items);
    tbl->items = nullptr;
    tbl->cap   = 0u;
}

static uint64_t scm_vars_slots_add(ScmVarSlotTable* tbl, const SummaSchemeValue* val) {
    if (tbl->count == tbl->cap) {
        size_t      next  = tbl->cap ? tbl->cap * 2u : 32u;
        ScmVarSlot* grown = realloc(tbl->items, next * sizeof(*grown));
        if (!grown)
            return 0u;
        tbl->items = grown;
        tbl->cap   = next;
    }
    if (tbl->next_ref == 0u)
        tbl->next_ref = 1u;
    uint64_t         ref = tbl->next_ref++;
    SummaSchemeValue cp  = {};
    (void)summa_scheme_value_copy(&cp, val);
    tbl->items[tbl->count++] = (ScmVarSlot){.ref = ref, .val = cp};
    return ref;
}

static const SummaSchemeValue* scm_vars_slots_find(const ScmVarSlotTable* tbl, uint64_t ref) {
    for (size_t i = 0; i < tbl->count; i++) {
        if (tbl->items[i].ref == ref)
            return &tbl->items[i].val;
    }
    return nullptr;
}

static void scm_put(KmHostValue* alist, const char* key, KmHostValue value) {
    km_host_list_push(alist, km_host_pair_new(km_host_symbol_dup(key), value));
}

/* A variable as debug adapters describe one. type is nullptr for the name of the value's own. */
static KmHostValue
scm_make_var(const char* name, const SummaSchemeValue* val, const char* type, ScmVarSlotTable* slots) {
    const char* kind     = "none";
    size_t      children = 0u;
    bool        expand   = false;
    switch (val->type) {
    case SummaSchemeIntegerType:
    case SummaSchemeFloatingType:
    case SummaSchemeBooleanType:
        kind = "scalar";
        break;
    case SummaSchemeStringType:
        kind = "string";
        break;
    case SummaSchemePairType:
        if (val->value.pair) {
            const bool is_list = summa_scheme_is_proper_list(val, &children);
            kind               = is_list ? "array" : "struct";
            children           = is_list ? children : 2u;
            expand             = children > 0u;
        }
        break;
    case SummaSchemeVectorType:
        kind     = "array";
        children = val->value.vector.value ? val->value.vector.value->length : 0u;
        expand   = children > 0u;
        break;
    case SummaSchemeBytevectorType:
        kind     = "array";
        children = val->value.bytevector.value ? val->value.bytevector.value->length : 0u;
        expand   = children > 0u;
        break;
    case SummaSchemeProcedureType:
        kind   = "procedure";
        expand = val->value.procedure && val->value.procedure->closure && val->value.procedure->closure->parent;
        break;
    default:
        break;
    }
    char text[SCM_DBG_VALUE_CAP] = {0};
    (void)summa_scheme_format_value(val, text, sizeof(text), false);
    KmHostValue var = km_host_list_new(7u);
    scm_put(&var, "name", km_host_string_dup(name ? name : ""));
    scm_put(&var, "expr", km_host_string_dup(name ? name : ""));
    scm_put(&var, "type", km_host_string_dup(type ? type : summa_scheme_value_type_name(val)));
    scm_put(&var, "value", km_host_string_dup(text));
    scm_put(&var, "kind", km_host_symbol_dup(kind));
    scm_put(&var, "child-count", km_host_int((int64_t)children));
    if (expand)
        scm_put(&var, "ref", km_host_int((int64_t)scm_vars_slots_add(slots, val)));
    return var;
}

static KmHostValue scm_make_binding_var(const SummaSchemeDebugBinding* b, bool is_capture, ScmVarSlotTable* slots) {
    char type[SCM_DBG_NAME_CAP];
    snprintf(type, sizeof(type), "%.64s [capture]", summa_scheme_value_type_name(&b->value));
    return scm_make_var(b->name, &b->value, is_capture ? type : nullptr, slots);
}

static KmHostValue scm_make_locals(SummaSchemeDebugContext*     sctx,
                                   const SummaSchemeDebugFrame* frames,
                                   size_t                       nframes,
                                   size_t                       frame_idx,
                                   ScmVarSlotTable*             slots) {
    KmHostValue vars = km_host_list_new(8u);
    if (frame_idx >= nframes)
        return vars;
    SummaSchemeValue last = {};
    if (summa_scheme_debug_last_result(sctx, &last)) {
        char type[SCM_DBG_NAME_CAP];
        snprintf(type, sizeof(type), "result (%.96s)", summa_scheme_value_type_name(&last));
        km_host_list_push(&vars, scm_make_var("$result", &last, type, slots));
        summa_scheme_value_free(&last);
    }
    SummaSchemeDebugBinding binds[128];
    const size_t            nb =
        summa_scheme_debug_collect_bindings(sctx, frames[frame_idx].env, frames[frame_idx].proc, false, binds, 128u);
    for (size_t i = 0; i < nb; i++)
        km_host_list_push(&vars, scm_make_binding_var(&binds[i], binds[i].is_capture, slots));
    return vars;
}

/* The page of children that contains start: what the expand operation of an adapter returns. */
static KmHostValue scm_make_children(
    SummaSchemeDebugContext* sctx, const SummaSchemeValue* val, size_t start, size_t count, ScmVarSlotTable* slots) {
    KmHostValue              vars  = km_host_list_new(count);
    SummaSchemeDebugBinding* binds = nullptr;
    size_t                   total = 0u;
    if (val->type == SummaSchemePairType && val->value.pair) {
        if (!summa_scheme_is_proper_list(val, &total)) {
            total = 2u;
            start = 0u;
            km_host_list_push(&vars, scm_make_var("car", &val->value.pair->car, nullptr, slots));
            km_host_list_push(&vars, scm_make_var("cdr", &val->value.pair->cdr, nullptr, slots));
        }
    } else if (val->type == SummaSchemeVectorType && val->value.vector.value) {
        total = val->value.vector.value->length;
    } else if (val->type == SummaSchemeBytevectorType && val->value.bytevector.value) {
        total = val->value.bytevector.value->length;
    } else if (val->type == SummaSchemeProcedureType && val->value.procedure && val->value.procedure->closure) {
        binds = calloc(256u, sizeof(*binds));
        if (binds)
            total = summa_scheme_debug_collect_bindings(
                sctx, val->value.procedure->closure, val->value.procedure, false, binds, 256u);
    }
    if (vars.as.list.count == 0u && total > 0u) {
        if (start >= total)
            start = ((total - 1u) / count) * count;
        const size_t            end = start + count < total ? start + count : total;
        const SummaSchemeValue* cur = val;
        for (size_t i = 0; val->type == SummaSchemePairType && i < start; i++)
            cur = &cur->value.pair->cdr;
        for (size_t i = start; i < end; i++) {
            char name[32];
            snprintf(name, sizeof(name), "[%zu]", i);
            if (binds) {
                km_host_list_push(&vars, scm_make_binding_var(&binds[i], true, slots));
            } else if (val->type == SummaSchemePairType) {
                km_host_list_push(&vars, scm_make_var(name, &cur->value.pair->car, nullptr, slots));
                cur = &cur->value.pair->cdr;
            } else if (val->type == SummaSchemeVectorType) {
                km_host_list_push(&vars, scm_make_var(name, &val->value.vector.value->value[i], nullptr, slots));
            } else {
                KmHostValue var = km_host_list_new(4u);
                char        text[8];
                snprintf(text, sizeof(text), "%u", (unsigned)val->value.bytevector.value->data[i]);
                scm_put(&var, "name", km_host_string_dup(name));
                scm_put(&var, "type", km_host_string_dup("uint8"));
                scm_put(&var, "value", km_host_string_dup(text));
                scm_put(&var, "kind", km_host_symbol_dup("uint"));
                km_host_list_push(&vars, var);
            }
        }
    }
    free(binds);
    KmHostValue answer = km_host_list_new(3u);
    scm_put(&answer, "child-count", km_host_int((int64_t)total));
    scm_put(&answer, "start", km_host_int((int64_t)start));
    scm_put(&answer, "children", vars);
    return answer;
}

static KmHostValue scm_make_frames(const SummaSchemeDebugFrame* frames, size_t count, const char* program) {
    KmHostValue list = km_host_list_new(count);
    for (size_t i = 0; i < count; i++) {
        const SummaSchemeDebugFrame* f    = &frames[i];
        const bool                   span = f->has_span;
        KmHostValue                  out  = km_host_list_new(8u);
        scm_put(&out, "id", km_host_int((int64_t)(i + 1u)));
        scm_put(&out, "func", km_host_string_dup(f->name ? f->name : "lambda"));
        scm_put(&out, "file", km_host_string_dup(span && f->span.file ? f->span.file : program));
        if (span) {
            scm_put(&out, "line", km_host_int((int64_t)f->span.start_line));
            scm_put(&out, "col", km_host_int((int64_t)f->span.start_col));
            scm_put(&out, "end-line", km_host_int((int64_t)f->span.end_line));
            scm_put(&out, "end-col", km_host_int((int64_t)f->span.end_col));
        }
        if (f->is_tail)
            scm_put(&out, "tail", km_host_int((int64_t)(f->tail_count ? f->tail_count : 1u)));
        km_host_list_push(&list, out);
    }
    return list;
}

static void scm_out_append_locked(BredDbgSchemeCtx* ctx, const char* data, size_t n) {
    if (!data || n == 0u)
        return;
    size_t need = ctx->out_len + n + 1u;
    if (need > ctx->out_cap) {
        size_t ncap = ctx->out_cap ? ctx->out_cap * 2u : 256u;
        while (ncap < need)
            ncap *= 2u;
        char* grown = realloc(ctx->out_buf, ncap);
        if (!grown)
            return;
        ctx->out_buf = grown;
        ctx->out_cap = ncap;
    }
    memcpy(ctx->out_buf + ctx->out_len, data, n);
    ctx->out_len += n;
    ctx->out_buf[ctx->out_len] = '\0';
}

static void scm_flush_output_fp(BredDbgSchemeCtx* ctx, FILE* out_fp, size_t* io_read_pos) {
    if (!out_fp || !io_read_pos)
        return;
    fflush(out_fp);
    if (fseek(out_fp, 0, SEEK_END) != 0)
        return;
    long end_pos = ftell(out_fp);
    if (end_pos <= (long)*io_read_pos)
        return;
    if (fseek(out_fp, (long)*io_read_pos, SEEK_SET) != 0)
        return;
    char   chunk[512];
    size_t rem = (size_t)end_pos - *io_read_pos;
    pthread_mutex_lock(&ctx->mu);
    while (rem > 0u) {
        size_t want = rem < sizeof(chunk) ? rem : sizeof(chunk);
        size_t got  = fread(chunk, 1u, want, out_fp);
        if (got == 0u)
            break;
        scm_out_append_locked(ctx, chunk, got);
        *io_read_pos += got;
        rem -= got;
    }
    pthread_mutex_unlock(&ctx->mu);
    (void)fseek(out_fp, 0, SEEK_END);
}

static void scm_sync_bps_to_ctx_locked(BredDbgSchemeCtx* ctx, SummaSchemeDebugContext* sctx) {
    summa_scheme_debug_clear_breakpoints(sctx);
    for (size_t i = 0; i < ctx->bp_count; i++) {
        const ScmDbgBpCopy* b  = &ctx->bps[i];
        uint32_t            id = summa_scheme_debug_add_breakpoint(
            sctx, b->file, (uint32_t)b->line, (uint32_t)b->col, b->condition[0] ? b->condition : nullptr);
        if (id != 0u && !b->enabled) {
            (void)summa_scheme_debug_set_breakpoint_enabled(sctx, id, false);
        }
    }
    ctx->bps_dirty = false;
}

typedef struct {
    BredDbgSchemeCtx* ctx;
    FILE*             out_fp;
    size_t            out_read_pos;
    ScmVarSlotTable   var_slots;
} ScmWorkerState;

static const char* scm_stop_reason_name(SummaSchemeDebugStopReason r) {
    switch (r) {
    case SUMMA_SCHEME_STOP_ENTRY:
        return "entry";
    case SUMMA_SCHEME_STOP_BREAKPOINT:
        return "breakpoint";
    case SUMMA_SCHEME_STOP_PAUSE:
        return "pause";
    case SUMMA_SCHEME_STOP_STEP:
    default:
        return "step";
    }
}

static SummaSchemeStepMode scm_worker_hook(SummaSchemeDebugContext* sctx, const SummaSchemeDebugEvent* ev, void* ud) {
    ScmWorkerState*   ws  = ud;
    BredDbgSchemeCtx* ctx = ws->ctx;

    scm_flush_output_fp(ctx, ws->out_fp, &ws->out_read_pos);
    scm_vars_slots_clear(&ws->var_slots);

    SummaSchemeDebugFrame raw_frames[64];
    size_t                nframes = summa_scheme_debug_get_stack(sctx, raw_frames, 64u);

    KmHostValue next_frames = scm_make_frames(raw_frames, nframes, ctx->program);

    const char* lform   = summa_scheme_debug_last_form(sctx);
    const char* lbranch = summa_scheme_debug_last_branch(sctx);
    char        extra[SCM_DBG_MSG_CAP];
    if (lbranch && lbranch[0]) {
        snprintf(extra, sizeof(extra), "$form=%.140s [$branch=%.48s]", lform ? lform : "", lbranch);
    } else if (lform && lform[0]) {
        snprintf(extra, sizeof(extra), "$form=%.200s", lform);
    } else {
        extra[0] = '\0';
    }

    pthread_mutex_lock(&ctx->mu);
    km_host_value_free(&ctx->frames);
    ctx->frames = next_frames;
    snprintf(ctx->status_extra, sizeof(ctx->status_extra), "%s", extra);

    ctx->paused            = true;
    ctx->stop_event_unread = true;
    ctx->stop_reason       = scm_stop_reason_name(ev->stop_reason);
    pthread_cond_broadcast(&ctx->cond_reply);

    while (ctx->paused && !ctx->abort_req) {
        if (ctx->req_kind != SCM_REQ_NONE) {
            ScmDbgReqKind kind   = ctx->req_kind;
            int64_t       fid    = ctx->req_frame_id;
            uint64_t      vref   = ctx->req_var_ref;
            size_t        pstart = ctx->req_page_start;
            size_t        pcount = ctx->req_page_count;
            char          expr[BRED_PATH_CAP];
            snprintf(expr, sizeof(expr), "%s", ctx->req_expr);
            ctx->req_kind = SCM_REQ_NONE;
            pthread_mutex_unlock(&ctx->mu);

            const size_t fidx   = (fid >= 1 && (size_t)(fid - 1) < nframes) ? (size_t)(fid - 1) : 0u;
            KmHostValue  answer = km_host_nil();
            if (kind == SCM_REQ_LOCALS) {
                answer = scm_make_locals(sctx, raw_frames, nframes, fidx, &ws->var_slots);
            } else if (kind == SCM_REQ_EVAL) {
                SummaSchemeEnvironment target_env = (fidx < nframes) ? raw_frames[fidx].env : ev->env;
                SummaSchemeValue       res        = {};
                SummaSchemeError       err        = summa_scheme_debug_eval_in_env(sctx, target_env, expr, &res);
                answer = err.had ? km_host_string_dup(err.message ? err.message : "scheme eval error")
                                 : scm_make_var(expr, &res, nullptr, &ws->var_slots);
                summa_scheme_value_free(&res);
            } else if (kind == SCM_REQ_EXPAND) {
                /* A copy, since adding the children can move the table. */
                const SummaSchemeValue* slot = scm_vars_slots_find(&ws->var_slots, vref);
                if (slot) {
                    SummaSchemeValue val = {};
                    (void)summa_scheme_value_copy(&val, slot);
                    answer = scm_make_children(sctx, &val, pstart, pcount, &ws->var_slots);
                    summa_scheme_value_free(&val);
                }
            }

            pthread_mutex_lock(&ctx->mu);
            km_host_value_free(&ctx->req_answer);
            ctx->req_answer = answer;
            ctx->req_done   = true;
            pthread_cond_broadcast(&ctx->cond_reply);
            continue;
        }
        pthread_cond_wait(&ctx->cond_cmd, &ctx->mu);
    }

    if (ctx->bps_dirty) {
        scm_sync_bps_to_ctx_locked(ctx, sctx);
    }
    SummaSchemeStepMode next_mode = ctx->abort_req ? SUMMA_SCHEME_STEP_ABORT : ctx->resume_mode;
    pthread_mutex_unlock(&ctx->mu);

    scm_vars_slots_clear(&ws->var_slots);
    return next_mode;
}

static void* scm_worker_main(void* arg) {
    BredDbgSchemeCtx* ctx = arg;
    ScmWorkerState    ws  = {.ctx = ctx};
    ws.out_fp             = tmpfile();
    if (ws.out_fp) {
        summa_scheme_set_output(ws.out_fp);
    }

    SummaSchemeEnvironment   global_env = summa_scheme_environment_make_global();
    SummaSchemeSourceTable   spans      = summa_scheme_source_table_make();
    SummaSchemeDebugContext* dbg_ctx    = summa_scheme_debug_context_make(spans);

    summa_scheme_debug_set_hook(dbg_ctx, scm_worker_hook, &ws);

    pthread_mutex_lock(&ctx->mu);
    ctx->live_dbg_ctx = dbg_ctx;
    summa_scheme_debug_set_stop_on_entry(dbg_ctx, ctx->stop_on_entry);
    scm_sync_bps_to_ctx_locked(ctx, dbg_ctx);
    if (ctx->pause_req)
        summa_scheme_debug_request_pause(dbg_ctx);
    ctx->pause_req = false;
    char* src_copy = scm_be_strdup(ctx->source_text ? ctx->source_text : "");
    char  prog[BRED_PATH_CAP];
    snprintf(prog, sizeof(prog), "%s", ctx->program);
    bool aborted_early = ctx->abort_req;
    pthread_mutex_unlock(&ctx->mu);

    SummaSchemeValue res = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_success();
    if (!aborted_early) {
        err = summa_scheme_eval_cstr_debug(global_env, src_copy ? src_copy : "", prog, dbg_ctx, &res);
    }
    free(src_copy);

    scm_flush_output_fp(ctx, ws.out_fp, &ws.out_read_pos);
    scm_vars_slots_free(&ws.var_slots);

    int  exit_code   = 0;
    bool did_exit    = summa_scheme_did_exit(&exit_code);
    bool was_aborted = aborted_early || summa_scheme_debug_was_aborted(dbg_ctx);
    summa_scheme_clear_exit();

    pthread_mutex_lock(&ctx->mu);
    ctx->live_dbg_ctx = nullptr;
    pthread_mutex_unlock(&ctx->mu);

    summa_scheme_value_free(&res);
    summa_scheme_debug_context_free(dbg_ctx);
    summa_scheme_source_table_free(spans);
    summa_scheme_environment_free(global_env);
    if (ws.out_fp) {
        summa_scheme_set_output(nullptr);
        fclose(ws.out_fp);
    }
    (void)summa_scheme_collect_cycles();

    pthread_mutex_lock(&ctx->mu);
    ctx->running           = false;
    ctx->paused            = false;
    ctx->finished          = true;
    ctx->was_aborted       = was_aborted;
    ctx->exit_event_unread = !was_aborted;
    if (!was_aborted && err.had) {
        ctx->had_error = true;
        ctx->exit_code = 1;
        snprintf(ctx->last_error, sizeof(ctx->last_error), "%.240s", err.message ? err.message : "scheme error");
    } else {
        ctx->had_error = false;
        ctx->exit_code = did_exit ? exit_code : 0;
    }
    pthread_cond_broadcast(&ctx->cond_reply);
    pthread_mutex_unlock(&ctx->mu);
    return nullptr;
}

/* ── Called by the editor ── */

/* breakpoints is a list of (file line col enabled condition). */
static void scm_set_breakpoints_locked(BredDbgSchemeCtx* ctx, const KmHostValue* breakpoints) {
    const size_t  count = breakpoints->kind == KM_HOST_LIST ? breakpoints->as.list.count : 0u;
    ScmDbgBpCopy* bps   = count ? calloc(count, sizeof(*bps)) : nullptr;
    if (count && !bps)
        return;
    size_t used = 0u;
    for (size_t i = 0; i < count; i++) {
        const KmHostValue* b = &breakpoints->as.list.items[i];
        if (b->kind != KM_HOST_LIST || b->as.list.count != 5u)
            continue;
        const KmHostValue* f = b->as.list.items;
        if (f[0].kind != KM_HOST_STRING || f[1].kind != KM_HOST_INT || f[2].kind != KM_HOST_INT)
            continue;
        ScmDbgBpCopy* to = &bps[used++];
        snprintf(to->file, sizeof(to->file), "%s", f[0].as.string);
        to->line    = (size_t)f[1].as.integer;
        to->col     = (size_t)f[2].as.integer;
        to->enabled = f[3].kind == KM_HOST_BOOL && f[3].as.boolean;
        if (f[4].kind == KM_HOST_STRING)
            snprintf(to->condition, sizeof(to->condition), "%s", f[4].as.string);
    }
    free(ctx->bps);
    ctx->bps       = bps;
    ctx->bp_count  = used;
    ctx->bps_dirty = true;
}

static void scm_stop(BredDbgSchemeCtx* ctx) {
    pthread_mutex_lock(&ctx->mu);
    ctx->abort_req = true;
    if (ctx->live_dbg_ctx) {
        summa_scheme_debug_request_abort(ctx->live_dbg_ctx);
    }
    ctx->paused = false;
    pthread_cond_broadcast(&ctx->cond_cmd);
    const bool join_it  = ctx->worker_started;
    ctx->worker_started = false;
    pthread_mutex_unlock(&ctx->mu);

    if (join_it) {
        (void)pthread_join(ctx->worker, nullptr);
    }
    ctx->running           = false;
    ctx->stop_event_unread = false;
    ctx->exit_event_unread = false;
    km_host_value_free(&ctx->frames);
    km_host_value_free(&ctx->req_answer);
}

static BredDbgSchemeCtx* scm_ctx(void* ud) {
    BredEditor* ed = ud;
    if (!ed->dbg_scheme) {
        BredDbgSchemeCtx* ctx = calloc(1u, sizeof(*ctx));
        if (!ctx)
            return nullptr;
        pthread_mutex_init(&ctx->mu, nullptr);
        pthread_cond_init(&ctx->cond_cmd, nullptr);
        pthread_cond_init(&ctx->cond_reply, nullptr);
        ed->dbg_scheme = ctx;
    }
    return ed->dbg_scheme;
}

static bool
scm_nat_launch(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if (argc != 4u || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_STRING ||
        argv[2].kind != KM_HOST_BOOL) {
        snprintf(err, err_cap, "debug/scheme-launch! expects (name source stop-on-entry breakpoints)");
        return false;
    }
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    char*             src = scm_be_strdup(argv[1].as.string);
    if (!ctx || !src) {
        free(src);
        return false;
    }
    scm_stop(ctx); /* no thread from here on, so no lock */
    free(ctx->source_text);
    ctx->source_text = src;
    snprintf(ctx->program, sizeof(ctx->program), "%s", argv[0].as.string);
    ctx->stop_on_entry   = argv[2].as.boolean;
    ctx->abort_req       = false;
    ctx->pause_req       = false;
    ctx->was_aborted     = false;
    ctx->finished        = false;
    ctx->running         = true;
    ctx->had_error       = false;
    ctx->exit_code       = 0;
    ctx->last_error[0]   = '\0';
    ctx->status_extra[0] = '\0';
    ctx->out_len         = 0u;
    ctx->req_kind        = SCM_REQ_NONE;
    ctx->resume_mode     = SUMMA_SCHEME_STEP_CONTINUE;
    scm_set_breakpoints_locked(ctx, &argv[3]);
    const int rc = pthread_create(&ctx->worker, nullptr, scm_worker_main, ctx);
    if (rc != 0) {
        ctx->running = false;
        snprintf(err, err_cap, "pthread_create failed (%d)", rc);
        return false;
    }
    ctx->worker_started = true;
    *out                = km_host_bool(true);
    return true;
}

static bool scm_nat_stop(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    if (ed->dbg_scheme)
        scm_stop(ed->dbg_scheme);
    *out = km_host_bool(true);
    return true;
}

static bool scm_nat_poll(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx)
        return false;
    *out         = km_host_list_new(4u);
    bool join_it = false;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->out_len > 0u) {
        scm_put(out, "output", km_host_string_dup(ctx->out_buf));
        ctx->out_len = 0u;
    }
    if (ctx->stop_event_unread) {
        ctx->stop_event_unread = false;
        scm_put(out, "stopped", km_host_symbol_dup(ctx->stop_reason));
        scm_put(out, "note", km_host_string_dup(ctx->status_extra));
    }
    if (ctx->exit_event_unread) {
        ctx->exit_event_unread = false;
        if (ctx->had_error)
            scm_put(out, "error", km_host_string_dup(ctx->last_error));
        else
            scm_put(out, "exited", km_host_int(ctx->exit_code));
        join_it             = ctx->worker_started;
        ctx->worker_started = false;
    }
    pthread_mutex_unlock(&ctx->mu);
    if (join_it) {
        (void)pthread_join(ctx->worker, nullptr);
    }
    return true;
}

static bool
scm_nat_resume(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    /* Symbols arrive as strings. */
    static const struct {
        const char*         name;
        SummaSchemeStepMode mode;
    } MODES[] = {
        {"continue", SUMMA_SCHEME_STEP_CONTINUE},
        {"step-over", SUMMA_SCHEME_STEP_OVER},
        {"step-into", SUMMA_SCHEME_STEP_INTO},
        {"step-out", SUMMA_SCHEME_STEP_OUT},
    };
    for (size_t i = 0; argc == 1u && argv[0].kind == KM_HOST_STRING && i < sizeof(MODES) / sizeof(MODES[0]); i++) {
        if (strcmp(argv[0].as.string, MODES[i].name) != 0)
            continue;
        BredDbgSchemeCtx* ctx = scm_ctx(ud);
        if (!ctx)
            return false;
        pthread_mutex_lock(&ctx->mu);
        const bool ok = ctx->paused && !ctx->finished;
        if (ok) {
            ctx->resume_mode = MODES[i].mode;
            ctx->paused      = false;
            pthread_cond_broadcast(&ctx->cond_cmd);
        }
        pthread_mutex_unlock(&ctx->mu);
        *out = km_host_bool(ok);
        return true;
    }
    snprintf(err, err_cap, "debug/scheme-resume! expects 'continue, 'step-over, 'step-into, or 'step-out");
    return false;
}

static bool
scm_nat_pause(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx)
        return false;
    pthread_mutex_lock(&ctx->mu);
    const bool ok = ctx->running;
    if (ok && ctx->live_dbg_ctx)
        summa_scheme_debug_request_pause(ctx->live_dbg_ctx);
    else
        ctx->pause_req = ok;
    pthread_mutex_unlock(&ctx->mu);
    *out = km_host_bool(ok);
    return true;
}

static bool
scm_nat_set_breakpoints(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx || argc != 1u) {
        snprintf(err, err_cap, "debug/scheme-set-breakpoints! expects a list of (file line col enabled condition)");
        return false;
    }
    pthread_mutex_lock(&ctx->mu);
    scm_set_breakpoints_locked(ctx, &argv[0]);
    pthread_mutex_unlock(&ctx->mu);
    *out = km_host_bool(true);
    return true;
}

static bool
scm_nat_stack(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx)
        return false;
    pthread_mutex_lock(&ctx->mu);
    *out = km_host_value_clone(&ctx->frames);
    pthread_mutex_unlock(&ctx->mu);
    return true;
}

/* Has the paused worker answer what the caller put in ctx, under the lock. */
static KmHostValue scm_ask_locked(BredDbgSchemeCtx* ctx, ScmDbgReqKind kind) {
    if (!ctx->paused || ctx->abort_req)
        return km_host_string_dup("target not paused");
    ctx->req_kind = kind;
    ctx->req_done = false;
    pthread_cond_broadcast(&ctx->cond_cmd);
    while (!ctx->req_done && ctx->paused && !ctx->abort_req && !ctx->finished) {
        pthread_cond_wait(&ctx->cond_reply, &ctx->mu);
    }
    const KmHostValue answer = ctx->req_answer;
    ctx->req_answer          = km_host_nil();
    return answer;
}

static bool
scm_nat_locals(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx || argc != 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "debug/scheme-locals expects a frame id");
        return false;
    }
    pthread_mutex_lock(&ctx->mu);
    ctx->req_frame_id = argv[0].as.integer;
    *out              = scm_ask_locked(ctx, SCM_REQ_LOCALS);
    pthread_mutex_unlock(&ctx->mu);
    return true;
}

static bool
scm_nat_expand(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx || argc != 3u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT || argv[1].as.integer < 0 ||
        argv[2].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "debug/scheme-expand expects (ref start count)");
        return false;
    }
    pthread_mutex_lock(&ctx->mu);
    ctx->req_var_ref    = (uint64_t)argv[0].as.integer;
    ctx->req_page_start = (size_t)argv[1].as.integer;
    ctx->req_page_count = argv[2].as.integer > 0 ? (size_t)argv[2].as.integer : SCM_DBG_DEFAULT_PAGE;
    *out                = scm_ask_locked(ctx, SCM_REQ_EXPAND);
    pthread_mutex_unlock(&ctx->mu);
    return true;
}

static bool scm_nat_eval(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    BredDbgSchemeCtx* ctx = scm_ctx(ud);
    if (!ctx || argc != 2u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_STRING) {
        snprintf(err, err_cap, "debug/scheme-eval expects (frame-id expression)");
        return false;
    }
    if (strlen(argv[1].as.string) >= sizeof(ctx->req_expr)) {
        *out = km_host_string_dup("expression too long");
        return true;
    }
    pthread_mutex_lock(&ctx->mu);
    ctx->req_frame_id = argv[0].as.integer;
    snprintf(ctx->req_expr, sizeof(ctx->req_expr), "%s", argv[1].as.string);
    *out = scm_ask_locked(ctx, SCM_REQ_EVAL);
    pthread_mutex_unlock(&ctx->mu);
    return true;
}

void bred_dbg_scheme_backend_free(BredEditor* ed) {
    BredDbgSchemeCtx* ctx = ed ? ed->dbg_scheme : nullptr;
    if (!ctx)
        return;
    scm_stop(ctx);
    free(ctx->source_text);
    free(ctx->out_buf);
    free(ctx->bps);
    pthread_cond_destroy(&ctx->cond_reply);
    pthread_cond_destroy(&ctx->cond_cmd);
    pthread_mutex_destroy(&ctx->mu);
    free(ctx);
    ed->dbg_scheme = nullptr;
}

void bred_dbg_scheme_backend_attach(BredEditor* ed) {
    const KmHostNativeEntry entries[] = {
        {"debug/scheme-launch!", scm_nat_launch, ed},
        {"debug/scheme-stop!", scm_nat_stop, ed},
        {"debug/scheme-poll!", scm_nat_poll, ed},
        {"debug/scheme-resume!", scm_nat_resume, ed},
        {"debug/scheme-pause!", scm_nat_pause, ed},
        {"debug/scheme-set-breakpoints!", scm_nat_set_breakpoints, ed},
        {"debug/scheme-stack", scm_nat_stack, ed},
        {"debug/scheme-locals", scm_nat_locals, ed},
        {"debug/scheme-expand", scm_nat_expand, ed},
        {"debug/scheme-eval", scm_nat_eval, ed},
    };
    const char* const name[] = {"bred", "debug-scheme-native"};
    (void)km_cartridge_register_library(ed->scheme, name, 2u, entries, sizeof(entries) / sizeof(entries[0]));
}
