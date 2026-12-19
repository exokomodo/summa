#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_scheme_backend.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_editor.h>
#include <ctype.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/scheme/scheme.h>
#include <sys/stat.h>

typedef enum {
    SCM_REQ_NONE = 0,
    SCM_REQ_LOCALS,
    SCM_REQ_EVAL,
    SCM_REQ_EVAL_VAR,
    SCM_REQ_EXPAND,
} ScmDbgReqKind;

typedef struct {
    uint32_t id;
    char     file[BRED_PATH_CAP];
    size_t   line;
    size_t   col;
    char     condition[BRED_DBG_VALUE_CAP];
    bool     enabled;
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

typedef struct {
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

    BredDbgStopReason   pending_stop_reason;
    SummaSchemeStepMode resume_mode;
    bool                stop_on_entry;

    char  program[BRED_PATH_CAP];
    char* source_text;
    char  last_error[BRED_DBG_MSG_CAP];
    char  status_extra[BRED_DBG_MSG_CAP];

    SummaSchemeDebugContext* live_dbg_ctx;

    char*  out_buf;
    size_t out_len;
    size_t out_cap;

    ScmDbgBpCopy* bps;
    size_t        bp_count;
    size_t        bp_cap;
    bool          bps_dirty;

    BredDbgFrame* snap_frames;
    size_t        snap_frame_count;

    BredDbgVar* snap_locals;
    size_t      snap_local_count;
    int64_t     snap_locals_frame_id;

    ScmDbgReqKind req_kind;
    bool          req_done;
    bool          req_ok;
    int64_t       req_frame_id;
    uint64_t      req_var_ref;
    size_t        req_page_start;
    size_t        req_page_count;
    size_t        req_total_children;
    char          req_expr[BRED_PATH_CAP];
    char          req_val[BRED_DBG_VALUE_CAP];
    char          req_type[BRED_DBG_SHORT_CAP];
    char          req_err[BRED_DBG_MSG_CAP];
    BredDbgVar*   req_vars;
    size_t        req_var_count;
    BredDbgVar    req_single_var;
} BredDbgSchemeCtx;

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

static bool scm_be_has_ext_ci(const char* path, const char* ext) {
    if (!path || !ext)
        return false;
    size_t plen = strlen(path);
    size_t elen = strlen(ext);
    if (plen < elen)
        return false;
    const char* tail = path + (plen - elen);
    for (size_t i = 0; i < elen; i++) {
        if (tolower((unsigned char)tail[i]) != tolower((unsigned char)ext[i]))
            return false;
    }
    return true;
}

bool bred_dbg_is_scheme_program(const char* path) {
    return scm_be_has_ext_ci(path, ".scm") || scm_be_has_ext_ci(path, ".sld");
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

static void scm_populate_var_from_value(
    BredDbgVar* out, const char* name, const SummaSchemeValue* val, bool is_capture, ScmVarSlotTable* slots) {
    memset(out, 0, sizeof(*out));
    snprintf(out->name, sizeof(out->name), "%.127s", name ? name : "");
    snprintf(out->eval_expr, sizeof(out->eval_expr), "%.255s", name ? name : "");
    const char* tname = summa_scheme_value_type_name(val);
    if (is_capture)
        snprintf(out->type_name, sizeof(out->type_name), "%.64s [capture]", tname);
    else
        snprintf(out->type_name, sizeof(out->type_name), "%.127s", tname);

    (void)summa_scheme_format_value(val, out->raw_val, sizeof(out->raw_val), false);
    if (!val) {
        bred_dbg_format_var(out);
        return;
    }
    switch (val->type) {
    case SummaSchemeIntegerType:
        out->val_kind   = BRED_DBG_VAL_INT;
        out->scalar.i64 = val->value.integer.value;
        break;
    case SummaSchemeFloatingType:
        out->val_kind   = BRED_DBG_VAL_FLOAT;
        out->scalar.f64 = val->value.floating.value;
        break;
    case SummaSchemeBooleanType:
        out->val_kind = BRED_DBG_VAL_BOOL;
        out->scalar.b = val->value.boolean.value;
        break;
    case SummaSchemeStringType:
        out->val_kind = BRED_DBG_VAL_STRING;
        break;
    case SummaSchemePairType:
        if (val->value.pair) {
            size_t list_len = 0u;
            bool   is_list  = summa_scheme_is_proper_list(val, &list_len);
            out->val_kind   = is_list ? BRED_DBG_VAL_ARRAY : BRED_DBG_VAL_STRUCT;
            if (is_list) {
                out->total_children = list_len;
                out->has_children   = (list_len > 0u);
            } else {
                out->total_children = 2u;
                out->has_children   = true;
            }
            if (out->has_children && slots)
                out->var_ref = scm_vars_slots_add(slots, val);
        }
        break;
    case SummaSchemeVectorType:
        out->val_kind = BRED_DBG_VAL_ARRAY;
        if (val->value.vector.value && val->value.vector.value->length > 0u) {
            out->total_children = val->value.vector.value->length;
            out->has_children   = true;
            if (slots)
                out->var_ref = scm_vars_slots_add(slots, val);
        }
        break;
    case SummaSchemeBytevectorType:
        out->val_kind = BRED_DBG_VAL_ARRAY;
        if (val->value.bytevector.value && val->value.bytevector.value->length > 0u) {
            out->total_children = val->value.bytevector.value->length;
            out->has_children   = true;
            if (slots)
                out->var_ref = scm_vars_slots_add(slots, val);
        }
        break;
    case SummaSchemeProcedureType:
        out->val_kind = BRED_DBG_VAL_STRUCT;
        if (val->value.procedure && val->value.procedure->closure && val->value.procedure->closure->parent) {
            out->has_children = true;
            if (slots)
                out->var_ref = scm_vars_slots_add(slots, val);
        }
        break;
    default:
        out->val_kind = BRED_DBG_VAL_UNKNOWN;
        break;
    }
    bred_dbg_format_var(out);
}

static BredDbgVar* scm_build_locals_snapshot(SummaSchemeDebugContext*     sctx,
                                             const SummaSchemeDebugFrame* frames,
                                             size_t                       nframes,
                                             size_t                       frame_idx,
                                             ScmVarSlotTable*             slots,
                                             size_t*                      out_count) {
    *out_count = 0u;
    if (frame_idx >= nframes)
        return nullptr;
    SummaSchemeDebugBinding binds[128];
    size_t                  nb =
        summa_scheme_debug_collect_bindings(sctx, frames[frame_idx].env, frames[frame_idx].proc, false, binds, 128u);

    SummaSchemeValue last_res = {};
    const bool       has_res  = summa_scheme_debug_last_result(sctx, &last_res);
    const size_t     total    = nb + (has_res ? 1u : 0u);
    if (total == 0u) {
        if (has_res)
            summa_scheme_value_free(&last_res);
        return nullptr;
    }
    BredDbgVar* vars = calloc(total, sizeof(BredDbgVar));
    if (!vars) {
        if (has_res)
            summa_scheme_value_free(&last_res);
        return nullptr;
    }
    size_t w = 0u;
    if (has_res) {
        scm_populate_var_from_value(&vars[w], "$result", &last_res, false, slots);
        char rtype[BRED_DBG_SHORT_CAP];
        snprintf(rtype, sizeof(rtype), "result (%.96s)", summa_scheme_value_type_name(&last_res));
        snprintf(vars[w].type_name, sizeof(vars[w].type_name), "%s", rtype);
        summa_scheme_value_free(&last_res);
        w++;
    }
    for (size_t i = 0; i < nb; i++) {
        scm_populate_var_from_value(&vars[w++], binds[i].name, &binds[i].value, binds[i].is_capture, slots);
    }
    *out_count = w;
    return vars;
}

static BredDbgVar* scm_build_expand_children(SummaSchemeDebugContext* sctx,
                                             const SummaSchemeValue*  val,
                                             size_t                   start,
                                             size_t                   page_count,
                                             ScmVarSlotTable*         slots,
                                             size_t*                  out_count,
                                             size_t*                  out_total,
                                             size_t*                  out_actual_start) {
    *out_count = 0u;
    if (out_total)
        *out_total = 0u;
    if (out_actual_start)
        *out_actual_start = start;
    if (!val)
        return nullptr;
    if (page_count == 0u)
        page_count = BRED_DBG_DEFAULT_PAGE_SIZE;
    if (val->type == SummaSchemePairType && val->value.pair) {
        size_t list_len = 0u;
        if (summa_scheme_is_proper_list(val, &list_len) && list_len > 0u) {
            if (out_total)
                *out_total = list_len;
            if (start >= list_len)
                start = ((list_len - 1u) / page_count) * page_count;
            if (out_actual_start)
                *out_actual_start = start;
            size_t end = start + page_count;
            if (end > list_len)
                end = list_len;
            size_t                  n    = end - start;
            BredDbgVar*             vars = calloc(n, sizeof(BredDbgVar));
            const SummaSchemeValue* cur  = val;
            if (!vars)
                return nullptr;
            for (size_t s = 0; s < start && cur->type == SummaSchemePairType && cur->value.pair; s++) {
                cur = &cur->value.pair->cdr;
            }
            size_t i = 0u;
            while (cur->type == SummaSchemePairType && cur->value.pair && i < n) {
                char idx_name[32];
                snprintf(idx_name, sizeof(idx_name), "[%zu]", start + i);
                scm_populate_var_from_value(&vars[i], idx_name, &cur->value.pair->car, false, slots);
                cur = &cur->value.pair->cdr;
                i++;
            }
            *out_count = i;
            return vars;
        }
        BredDbgVar* vars = calloc(2u, sizeof(BredDbgVar));
        if (!vars)
            return nullptr;
        if (out_total)
            *out_total = 2u;
        if (out_actual_start)
            *out_actual_start = 0u;
        scm_populate_var_from_value(&vars[0], "car", &val->value.pair->car, false, slots);
        scm_populate_var_from_value(&vars[1], "cdr", &val->value.pair->cdr, false, slots);
        *out_count = 2u;
        return vars;
    }
    if (val->type == SummaSchemeVectorType && val->value.vector.value && val->value.vector.value->length > 0u) {
        const SummaList vec   = val->value.vector.value;
        size_t          total = vec->length;
        if (out_total)
            *out_total = total;
        if (start >= total)
            start = ((total - 1u) / page_count) * page_count;
        if (out_actual_start)
            *out_actual_start = start;
        size_t end = start + page_count;
        if (end > total)
            end = total;
        size_t      n    = end - start;
        BredDbgVar* vars = calloc(n, sizeof(BredDbgVar));
        if (!vars)
            return nullptr;
        for (size_t i = 0; i < n; i++) {
            size_t idx = start + i;
            char   idx_name[32];
            snprintf(idx_name, sizeof(idx_name), "[%zu]", idx);
            scm_populate_var_from_value(&vars[i], idx_name, &vec->value[idx], false, slots);
        }
        *out_count = n;
        return vars;
    }
    if (val->type == SummaSchemeBytevectorType && val->value.bytevector.value &&
        val->value.bytevector.value->length > 0u) {
        const SummaSchemeBytevectorData bv    = val->value.bytevector.value;
        size_t                          total = bv->length;
        if (out_total)
            *out_total = total;
        if (start >= total)
            start = ((total - 1u) / page_count) * page_count;
        if (out_actual_start)
            *out_actual_start = start;
        size_t end = start + page_count;
        if (end > total)
            end = total;
        size_t      n    = end - start;
        BredDbgVar* vars = calloc(n, sizeof(BredDbgVar));
        if (!vars)
            return nullptr;
        for (size_t i = 0; i < n; i++) {
            size_t  idx = start + i;
            uint8_t b   = bv->data ? bv->data[idx] : 0u;
            snprintf(vars[i].name, sizeof(vars[i].name), "[%zu]", idx);
            snprintf(vars[i].eval_expr, sizeof(vars[i].eval_expr), "[%zu]", idx);
            snprintf(vars[i].type_name, sizeof(vars[i].type_name), "uint8");
            snprintf(vars[i].raw_val, sizeof(vars[i].raw_val), "%u", (unsigned)b);
            vars[i].val_kind   = BRED_DBG_VAL_UINT;
            vars[i].scalar.u64 = (uint64_t)b;
            bred_dbg_format_var(&vars[i]);
        }
        *out_count = n;
        return vars;
    }
    if (val->type == SummaSchemeProcedureType && val->value.procedure && val->value.procedure->closure) {
        SummaSchemeDebugBinding* binds = calloc(256u, sizeof(*binds));
        if (!binds)
            return nullptr;
        size_t nb = summa_scheme_debug_collect_bindings(
            sctx, val->value.procedure->closure, val->value.procedure, false, binds, 256u);
        if (nb == 0u) {
            free(binds);
            return nullptr;
        }
        if (out_total)
            *out_total = nb;
        if (start >= nb)
            start = ((nb - 1u) / page_count) * page_count;
        if (out_actual_start)
            *out_actual_start = start;
        size_t end = start + page_count;
        if (end > nb)
            end = nb;
        size_t      n    = end - start;
        BredDbgVar* vars = calloc(n, sizeof(BredDbgVar));
        if (!vars) {
            free(binds);
            return nullptr;
        }
        for (size_t i = 0; i < n; i++) {
            size_t idx = start + i;
            scm_populate_var_from_value(&vars[i], binds[idx].name, &binds[idx].value, true, slots);
        }
        free(binds);
        *out_count = n;
        return vars;
    }
    return nullptr;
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

static BredDbgStopReason scm_map_stop_reason(SummaSchemeDebugStopReason r) {
    switch (r) {
    case SUMMA_SCHEME_STOP_ENTRY:
        return BRED_DBG_STOP_ENTRY;
    case SUMMA_SCHEME_STOP_BREAKPOINT:
        return BRED_DBG_STOP_BREAKPOINT;
    case SUMMA_SCHEME_STOP_PAUSE:
        return BRED_DBG_STOP_PAUSE;
    case SUMMA_SCHEME_STOP_STEP:
    default:
        return BRED_DBG_STOP_STEP;
    }
}

static SummaSchemeStepMode scm_worker_hook(SummaSchemeDebugContext* sctx, const SummaSchemeDebugEvent* ev, void* ud) {
    ScmWorkerState*   ws  = ud;
    BredDbgSchemeCtx* ctx = ws->ctx;

    scm_flush_output_fp(ctx, ws->out_fp, &ws->out_read_pos);
    scm_vars_slots_clear(&ws->var_slots);

    SummaSchemeDebugFrame raw_frames[64];
    size_t                nframes = summa_scheme_debug_get_stack(sctx, raw_frames, 64u);

    BredDbgFrame* next_frames = nframes ? calloc(nframes, sizeof(BredDbgFrame)) : nullptr;
    for (size_t i = 0; next_frames && i < nframes; i++) {
        const SummaSchemeDebugFrame* rf = &raw_frames[i];
        BredDbgFrame*                df = &next_frames[i];
        df->index                       = i;
        df->id                          = (int64_t)(i + 1u);
        snprintf(df->func, sizeof(df->func), "%.127s", rf->name ? rf->name : "lambda");
        if (rf->has_span) {
            snprintf(df->raw_file, sizeof(df->raw_file), "%.511s", rf->span.file ? rf->span.file : ctx->program);
            df->line     = rf->span.start_line;
            df->col      = rf->span.start_col;
            df->end_line = rf->span.end_line;
            df->end_col  = rf->span.end_col;
        } else {
            snprintf(df->raw_file, sizeof(df->raw_file), "%.511s", ctx->program);
        }
        df->is_tail    = rf->is_tail;
        df->tail_count = rf->tail_count;
    }

    size_t      nlocals     = 0u;
    BredDbgVar* next_locals = scm_build_locals_snapshot(sctx, raw_frames, nframes, 0u, &ws->var_slots, &nlocals);

    const char* lform   = summa_scheme_debug_last_form(sctx);
    const char* lbranch = summa_scheme_debug_last_branch(sctx);
    char        extra[BRED_DBG_MSG_CAP];
    if (lbranch && lbranch[0]) {
        snprintf(extra, sizeof(extra), "$form=%.140s [$branch=%.48s]", lform ? lform : "", lbranch);
    } else if (lform && lform[0]) {
        snprintf(extra, sizeof(extra), "$form=%.200s", lform);
    } else {
        extra[0] = '\0';
    }

    pthread_mutex_lock(&ctx->mu);
    free(ctx->snap_frames);
    ctx->snap_frames      = next_frames;
    ctx->snap_frame_count = next_frames ? nframes : 0u;
    bred_dbg_vars_free(ctx->snap_locals, ctx->snap_local_count);
    ctx->snap_locals          = next_locals;
    ctx->snap_local_count     = next_locals ? nlocals : 0u;
    ctx->snap_locals_frame_id = 1;
    snprintf(ctx->status_extra, sizeof(ctx->status_extra), "%s", extra);

    ctx->paused              = true;
    ctx->stop_event_unread   = true;
    ctx->pending_stop_reason = scm_map_stop_reason(ev->stop_reason);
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

            size_t      fidx          = (fid >= 1 && (size_t)(fid - 1) < nframes) ? (size_t)(fid - 1) : 0u;
            bool        ok            = false;
            BredDbgVar* rvs           = nullptr;
            size_t      rvc           = 0u;
            size_t      rtotal        = 0u;
            size_t      ractual_start = pstart;
            BredDbgVar  single        = {0};
            char        val_buf[BRED_DBG_VALUE_CAP]  = {0};
            char        type_buf[BRED_DBG_SHORT_CAP] = {0};
            char        err_buf[BRED_DBG_MSG_CAP]    = {0};

            if (kind == SCM_REQ_LOCALS) {
                rvs = scm_build_locals_snapshot(sctx, raw_frames, nframes, fidx, &ws->var_slots, &rvc);
                ok  = true;
            } else if (kind == SCM_REQ_EVAL || kind == SCM_REQ_EVAL_VAR) {
                SummaSchemeEnvironment target_env = (fidx < nframes) ? raw_frames[fidx].env : ev->env;
                SummaSchemeValue       res        = {};
                SummaSchemeError       err        = summa_scheme_debug_eval_in_env(sctx, target_env, expr, &res);
                if (err.had) {
                    snprintf(err_buf, sizeof(err_buf), "%.240s", err.message ? err.message : "scheme eval error");
                } else {
                    ok = true;
                    (void)summa_scheme_format_value(&res, val_buf, sizeof(val_buf), false);
                    snprintf(type_buf, sizeof(type_buf), "%.120s", summa_scheme_value_type_name(&res));
                    if (kind == SCM_REQ_EVAL_VAR) {
                        scm_populate_var_from_value(&single, expr, &res, false, &ws->var_slots);
                    }
                }
                summa_scheme_value_free(&res);
            } else if (kind == SCM_REQ_EXPAND) {
                const SummaSchemeValue* slot_val = scm_vars_slots_find(&ws->var_slots, vref);
                if (slot_val) {
                    rvs = scm_build_expand_children(
                        sctx, slot_val, pstart, pcount, &ws->var_slots, &rvc, &rtotal, &ractual_start);
                    ok = (rvs != nullptr);
                }
            }

            pthread_mutex_lock(&ctx->mu);
            bred_dbg_vars_free(ctx->req_vars, ctx->req_var_count);
            ctx->req_vars           = rvs;
            ctx->req_var_count      = rvc;
            ctx->req_total_children = rtotal;
            ctx->req_page_start     = ractual_start;
            ctx->req_single_var     = single;
            ctx->req_ok             = ok;
            snprintf(ctx->req_val, sizeof(ctx->req_val), "%s", val_buf);
            snprintf(ctx->req_type, sizeof(ctx->req_type), "%s", type_buf);
            snprintf(ctx->req_err, sizeof(ctx->req_err), "%s", err_buf);
            ctx->req_done = true;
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

static char* scm_read_entire_file(const char* path) {
    if (!path || !path[0])
        return nullptr;
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return nullptr;
    size_t len = 0u;
    size_t cap = 4096u;
    char*  buf = malloc(cap);
    if (!buf) {
        fclose(fp);
        return nullptr;
    }
    for (;;) {
        if (len + 4096u >= cap) {
            cap *= 2u;
            char* grown = realloc(buf, cap);
            if (!grown) {
                free(buf);
                fclose(fp);
                return nullptr;
            }
            buf = grown;
        }
        size_t n = fread(buf + len, 1u, 4096u, fp);
        len += n;
        if (n < 4096u)
            break;
    }
    bool failed = ferror(fp) != 0;
    fclose(fp);
    if (failed) {
        free(buf);
        return nullptr;
    }
    buf[len] = '\0';
    return buf;
}

static bool scm_path_is_regular(const char* path) {
    struct stat st = {0};
    return path && path[0] && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void scm_copy_bps_from_dbg(BredDbgSchemeCtx* ctx, const BredDbgState* dbg) {
    if (dbg->bp_count > ctx->bp_cap) {
        size_t        next  = dbg->bp_count ? dbg->bp_count : 8u;
        ScmDbgBpCopy* grown = realloc(ctx->bps, next * sizeof(*grown));
        if (!grown)
            return;
        ctx->bps    = grown;
        ctx->bp_cap = next;
    }
    ctx->bp_count = 0u;
    for (size_t i = 0; i < dbg->bp_count; i++) {
        ScmDbgBpCopy c = {
            .id      = dbg->bps[i].id,
            .line    = dbg->bps[i].line,
            .col     = dbg->bps[i].col,
            .enabled = dbg->bps[i].enabled,
        };
        snprintf(c.file, sizeof(c.file), "%.511s", dbg->bps[i].file);
        snprintf(c.condition, sizeof(c.condition), "%.255s", dbg->bps[i].condition);
        ctx->bps[ctx->bp_count++] = c;
    }
    ctx->bps_dirty = true;
}

static void scm_be_stop(BredDbgBackend* be, BredDbgState* dbg) {
    (void)dbg;
    BredDbgSchemeCtx* ctx = be->ctx;
    if (!ctx)
        return;
    pthread_mutex_lock(&ctx->mu);
    ctx->abort_req = true;
    if (ctx->live_dbg_ctx) {
        summa_scheme_debug_request_abort(ctx->live_dbg_ctx);
    }
    ctx->paused = false;
    pthread_cond_broadcast(&ctx->cond_cmd);
    bool join_it        = ctx->worker_started;
    ctx->worker_started = false;
    pthread_mutex_unlock(&ctx->mu);

    if (join_it) {
        (void)pthread_join(ctx->worker, nullptr);
    }
    pthread_mutex_lock(&ctx->mu);
    ctx->running           = false;
    ctx->paused            = false;
    ctx->stop_event_unread = false;
    ctx->exit_event_unread = false;
    free(ctx->snap_frames);
    ctx->snap_frames      = nullptr;
    ctx->snap_frame_count = 0u;
    bred_dbg_vars_free(ctx->snap_locals, ctx->snap_local_count);
    ctx->snap_locals      = nullptr;
    ctx->snap_local_count = 0u;
    bred_dbg_vars_free(ctx->req_vars, ctx->req_var_count);
    ctx->req_vars      = nullptr;
    ctx->req_var_count = 0u;
    pthread_mutex_unlock(&ctx->mu);
}

static bool
scm_be_launch_internal(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg, bool reuse_src) {
    BredDbgSchemeCtx* ctx = be->ctx;
    char*             src = nullptr;

    if (reuse_src && ctx->source_text) {
        src = scm_be_strdup(ctx->source_text);
    } else if (cfg->inline_source) {
        src = scm_be_strdup(cfg->inline_source);
    } else {
        BredEditor* ed = dbg->host_editor;
        if (ed) {
            size_t bidx = bred_editor_find_buffer(ed, cfg->program);
            if (bidx == BRED_INVALID_IDX) {
                for (size_t i = 0; i < ed->buffer_count; i++) {
                    if (ed->buffers[i].path[0] && strcmp(ed->buffers[i].path, cfg->program) == 0) {
                        bidx = i;
                        break;
                    }
                }
            }
            if (bidx != BRED_INVALID_IDX && (ed->buffers[bidx].dirty || !scm_path_is_regular(cfg->program))) {
                src = bred_buffer_to_string(&ed->buffers[bidx], nullptr);
            }
        }
        if (!src) {
            src = scm_read_entire_file(cfg->program);
        }
    }
    if (!src) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "Unable to read Scheme source: %.180s", cfg->program);
        return false;
    }

    scm_be_stop(be, dbg);

    pthread_mutex_lock(&ctx->mu);
    free(ctx->source_text);
    ctx->source_text = src;
    snprintf(ctx->program, sizeof(ctx->program), "%.511s", cfg->program);
    ctx->stop_on_entry     = cfg->stop_on_entry;
    ctx->abort_req         = false;
    ctx->was_aborted       = false;
    ctx->finished          = false;
    ctx->paused            = false;
    ctx->running           = true;
    ctx->stop_event_unread = false;
    ctx->exit_event_unread = false;
    ctx->had_error         = false;
    ctx->exit_code         = 0;
    ctx->last_error[0]     = '\0';
    ctx->status_extra[0]   = '\0';
    ctx->out_len           = 0u;
    if (ctx->out_buf)
        ctx->out_buf[0] = '\0';
    ctx->resume_mode = SUMMA_SCHEME_STEP_CONTINUE;
    scm_copy_bps_from_dbg(ctx, dbg);

    int rc = pthread_create(&ctx->worker, nullptr, scm_worker_main, ctx);
    if (rc != 0) {
        ctx->running = false;
        pthread_mutex_unlock(&ctx->mu);
        snprintf(dbg->last_error, sizeof(dbg->last_error), "pthread_create failed (%d)", rc);
        return false;
    }
    ctx->worker_started = true;
    pthread_mutex_unlock(&ctx->mu);

    for (size_t i = 0; i < dbg->bp_count; i++) {
        dbg->bps[i].backend_id = (int64_t)(i + 1u);
        dbg->bps[i].verified   = true;
    }
    bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return true;
}

static bool scm_be_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    return scm_be_launch_internal(be, dbg, cfg, false);
}

static bool scm_be_restart(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgLaunchConfig cfg = dbg->launch_cfg;
    return scm_be_launch_internal(be, dbg, &cfg, true);
}

static bool scm_be_poll(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgSchemeCtx* ctx     = be->ctx;
    bool              changed = false;

    char*             out_chunk                 = nullptr;
    size_t            out_n                     = 0u;
    bool              got_stop                  = false;
    bool              got_exit                  = false;
    bool              had_err                   = false;
    int               ecode                     = 0;
    bool              join_it                   = false;
    char              extra[BRED_DBG_MSG_CAP]   = {0};
    char              err_txt[BRED_DBG_MSG_CAP] = {0};
    BredDbgStopReason sreason                   = BRED_DBG_STOP_STEP;

    pthread_mutex_lock(&ctx->mu);
    if (ctx->out_len > 0u && ctx->out_buf) {
        out_chunk = malloc(ctx->out_len + 1u);
        if (out_chunk) {
            memcpy(out_chunk, ctx->out_buf, ctx->out_len + 1u);
            out_n = ctx->out_len;
        }
        ctx->out_len    = 0u;
        ctx->out_buf[0] = '\0';
    }
    if (ctx->stop_event_unread) {
        ctx->stop_event_unread = false;
        got_stop               = true;
        sreason                = ctx->pending_stop_reason;
        snprintf(extra, sizeof(extra), "%s", ctx->status_extra);
    }
    if (ctx->exit_event_unread) {
        ctx->exit_event_unread = false;
        got_exit               = true;
        had_err                = ctx->had_error;
        ecode                  = ctx->exit_code;
        snprintf(err_txt, sizeof(err_txt), "%s", ctx->last_error);
        if (ctx->worker_started) {
            join_it             = true;
            ctx->worker_started = false;
        }
    }
    pthread_mutex_unlock(&ctx->mu);

    if (out_chunk && out_n > 0u) {
        if (dbg->host_editor) {
            bred_dbg_output_append(dbg->host_editor, out_chunk, out_n);
        }
        changed = true;
    }
    free(out_chunk);

    if (join_it) {
        (void)pthread_join(ctx->worker, nullptr);
    }

    if (got_stop) {
        bred_dbg_notify_stopped(dbg, sreason);
        if (extra[0]) {
            char note[BRED_DBG_MSG_CAP];
            snprintf(note, sizeof(note), "%.48s %.180s", dbg->status_note, extra);
            snprintf(dbg->status_note, sizeof(dbg->status_note), "%s", note);
        }
        changed = true;
    } else if (got_exit) {
        if (had_err) {
            snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", err_txt);
            bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_EXCEPTION);
        } else {
            bred_dbg_notify_exited(dbg, ecode);
        }
        changed = true;
    }
    return changed;
}

static bool scm_be_resume(BredDbgBackend* be, BredDbgState* dbg, SummaSchemeStepMode mode) {
    BredDbgSchemeCtx* ctx = be->ctx;
    pthread_mutex_lock(&ctx->mu);
    if (!ctx->paused || ctx->finished) {
        pthread_mutex_unlock(&ctx->mu);
        return false;
    }
    ctx->resume_mode = mode;
    ctx->paused      = false;
    pthread_cond_broadcast(&ctx->cond_cmd);
    pthread_mutex_unlock(&ctx->mu);
    bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return true;
}

static bool scm_be_cont(BredDbgBackend* be, BredDbgState* dbg) {
    return scm_be_resume(be, dbg, SUMMA_SCHEME_STEP_CONTINUE);
}

static bool scm_be_step_over(BredDbgBackend* be, BredDbgState* dbg) {
    return scm_be_resume(be, dbg, SUMMA_SCHEME_STEP_OVER);
}

static bool scm_be_step_into(BredDbgBackend* be, BredDbgState* dbg) {
    return scm_be_resume(be, dbg, SUMMA_SCHEME_STEP_INTO);
}

static bool scm_be_step_out(BredDbgBackend* be, BredDbgState* dbg) {
    return scm_be_resume(be, dbg, SUMMA_SCHEME_STEP_OUT);
}

static bool scm_be_pause(BredDbgBackend* be, BredDbgState* dbg) {
    (void)dbg;
    BredDbgSchemeCtx* ctx = be->ctx;
    pthread_mutex_lock(&ctx->mu);
    if (!ctx->running || !ctx->live_dbg_ctx) {
        pthread_mutex_unlock(&ctx->mu);
        return false;
    }
    summa_scheme_debug_request_pause(ctx->live_dbg_ctx);
    pthread_mutex_unlock(&ctx->mu);
    return true;
}

static bool scm_be_sync_bps(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgSchemeCtx* ctx = be->ctx;
    pthread_mutex_lock(&ctx->mu);
    scm_copy_bps_from_dbg(ctx, dbg);
    pthread_mutex_unlock(&ctx->mu);
    for (size_t i = 0; i < dbg->bp_count; i++) {
        dbg->bps[i].backend_id = (int64_t)(i + 1u);
        dbg->bps[i].verified   = true;
    }
    return true;
}

static bool scm_be_threads(BredDbgBackend* be, BredDbgState* dbg) {
    (void)be;
    free(dbg->threads);
    dbg->threads = calloc(1u, sizeof(BredDbgThread));
    if (!dbg->threads)
        return false;
    dbg->thread_count = 1u;
    dbg->thread_cap   = 1u;
    dbg->threads[0] =
        (BredDbgThread){.id = 1, .stopped = (dbg->state == BRED_DBG_STOPPED), .stop_reason = dbg->stop_reason};
    snprintf(dbg->threads[0].name, sizeof(dbg->threads[0].name), "scheme-main");
    return true;
}

static bool scm_be_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    (void)thread_id;
    BredDbgSchemeCtx* ctx = be->ctx;
    pthread_mutex_lock(&ctx->mu);
    size_t        n  = ctx->snap_frame_count;
    BredDbgFrame* nf = n ? calloc(n, sizeof(BredDbgFrame)) : nullptr;
    if (nf && ctx->snap_frames) {
        memcpy(nf, ctx->snap_frames, n * sizeof(BredDbgFrame));
    }
    pthread_mutex_unlock(&ctx->mu);
    free(dbg->frames);
    dbg->frames      = nf;
    dbg->frame_count = nf ? n : 0u;
    dbg->frame_cap   = dbg->frame_count;
    return true;
}

static bool scm_be_rpc_wait_locked(BredDbgSchemeCtx* ctx) {
    ctx->req_done = false;
    pthread_cond_broadcast(&ctx->cond_cmd);
    while (!ctx->req_done && ctx->paused && !ctx->abort_req && !ctx->finished) {
        pthread_cond_wait(&ctx->cond_reply, &ctx->mu);
    }
    return ctx->req_done;
}

static bool scm_be_locals(BredDbgBackend* be, BredDbgState* dbg, int64_t frame_id) {
    BredDbgSchemeCtx* ctx = be->ctx;
    BredDbgVar*       old = dbg->locals;
    size_t            oc  = dbg->local_count;
    BredDbgVar*       nv  = nullptr;
    size_t            nc  = 0u;

    pthread_mutex_lock(&ctx->mu);
    if (ctx->paused && !ctx->abort_req) {
        ctx->req_kind     = SCM_REQ_LOCALS;
        ctx->req_frame_id = frame_id;
        if (scm_be_rpc_wait_locked(ctx)) {
            nv                 = ctx->req_vars;
            nc                 = ctx->req_var_count;
            ctx->req_vars      = nullptr;
            ctx->req_var_count = 0u;
        }
    }
    pthread_mutex_unlock(&ctx->mu);

    bred_dbg_record_prev_locals(old, oc, nv, nc);
    bred_dbg_vars_free(old, oc);
    dbg->locals      = nv;
    dbg->local_count = nc;
    dbg->local_cap   = nc;
    return true;
}

static bool scm_be_expand_var(BredDbgBackend* be, BredDbgState* dbg, BredDbgVar* var) {
    BredDbgSchemeCtx* ctx = be->ctx;
    if (!var || var->var_ref == 0u)
        return false;
    size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(dbg);
    if (psize == 0u)
        psize = BRED_DBG_DEFAULT_PAGE_SIZE;
    bool        ok     = false;
    BredDbgVar* rvs    = nullptr;
    size_t      rvc    = 0u;
    size_t      rtotal = 0u;
    size_t      rstart = var->page_offset;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->paused && !ctx->abort_req) {
        ctx->req_kind       = SCM_REQ_EXPAND;
        ctx->req_var_ref    = var->var_ref;
        ctx->req_page_start = var->page_offset;
        ctx->req_page_count = psize;
        if (scm_be_rpc_wait_locked(ctx)) {
            ok                 = ctx->req_ok;
            rvs                = ctx->req_vars;
            rvc                = ctx->req_var_count;
            rtotal             = ctx->req_total_children;
            rstart             = ctx->req_page_start;
            ctx->req_vars      = nullptr;
            ctx->req_var_count = 0u;
        }
    }
    pthread_mutex_unlock(&ctx->mu);
    if (!ok || !rvs) {
        bred_dbg_vars_free(rvs, rvc);
        return false;
    }
    bred_dbg_var_free_children(var);
    var->children       = rvs;
    var->child_count    = rvc;
    var->child_cap      = rvc;
    var->total_children = rtotal;
    var->page_offset    = rstart;
    var->page_size      = psize;
    var->has_more_pages = (rtotal > 0u) && (rstart + rvc < rtotal);
    return true;
}

static bool scm_be_eval_var(BredDbgBackend* be,
                            BredDbgState*   dbg,
                            int64_t         frame_id,
                            const char*     expr,
                            BredDbgVar*     out_var,
                            char*           out_err,
                            size_t          err_cap) {
    (void)dbg;
    BredDbgSchemeCtx* ctx = be->ctx;
    if (!expr || !expr[0] || !out_var)
        return false;
    bool ok = false;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->paused && !ctx->abort_req) {
        ctx->req_kind     = SCM_REQ_EVAL_VAR;
        ctx->req_frame_id = frame_id;
        snprintf(ctx->req_expr, sizeof(ctx->req_expr), "%.511s", expr);
        if (scm_be_rpc_wait_locked(ctx)) {
            ok = ctx->req_ok;
            if (ok) {
                *out_var = ctx->req_single_var;
                memset(&ctx->req_single_var, 0, sizeof(ctx->req_single_var));
            }
            if (out_err && err_cap > 0u)
                snprintf(out_err, err_cap, "%s", ctx->req_err);
        }
    } else if (out_err && err_cap > 0u) {
        snprintf(out_err, err_cap, "target not paused");
    }
    pthread_mutex_unlock(&ctx->mu);
    return ok;
}

static bool scm_be_eval_expr(BredDbgBackend* be,
                             BredDbgState*   dbg,
                             int64_t         frame_id,
                             const char*     expr,
                             char*           out_val,
                             size_t          val_cap,
                             char*           out_type,
                             size_t          type_cap,
                             char*           out_err,
                             size_t          err_cap) {
    (void)dbg;
    BredDbgSchemeCtx* ctx = be->ctx;
    if (!expr || !expr[0])
        return false;
    bool ok = false;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->paused && !ctx->abort_req) {
        ctx->req_kind     = SCM_REQ_EVAL;
        ctx->req_frame_id = frame_id;
        snprintf(ctx->req_expr, sizeof(ctx->req_expr), "%.511s", expr);
        if (scm_be_rpc_wait_locked(ctx)) {
            ok = ctx->req_ok;
            if (out_val && val_cap > 0u)
                snprintf(out_val, val_cap, "%s", ctx->req_val);
            if (out_type && type_cap > 0u)
                snprintf(out_type, type_cap, "%s", ctx->req_type);
            if (out_err && err_cap > 0u)
                snprintf(out_err, err_cap, "%s", ctx->req_err);
        }
    } else if (out_err && err_cap > 0u) {
        snprintf(out_err, err_cap, "target not paused");
    }
    pthread_mutex_unlock(&ctx->mu);
    return ok;
}

static bool scm_be_send_console(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    BredEditor* ed = dbg->host_editor;
    if (!cmd || !cmd[0])
        return false;
    if (strcmp(cmd, "s") == 0 || strcmp(cmd, "step") == 0)
        return scm_be_step_into(be, dbg);
    if (strcmp(cmd, "n") == 0 || strcmp(cmd, "next") == 0)
        return scm_be_step_over(be, dbg);
    if (strcmp(cmd, "f") == 0 || strcmp(cmd, "out") == 0 || strcmp(cmd, "finish") == 0)
        return scm_be_step_out(be, dbg);
    if (strcmp(cmd, "c") == 0 || strcmp(cmd, "cont") == 0 || strcmp(cmd, "continue") == 0)
        return scm_be_cont(be, dbg);
    if (strcmp(cmd, "bt") == 0) {
        for (size_t i = 0; i < dbg->frame_count && ed; i++) {
            char line[320];
            snprintf(line,
                     sizeof(line),
                     "#%zu %.80s %.160s:%zu:%zu%s\n",
                     dbg->frames[i].index,
                     dbg->frames[i].func,
                     dbg->frames[i].raw_file,
                     dbg->frames[i].line,
                     dbg->frames[i].col,
                     dbg->frames[i].is_tail ? " [tail]" : "");
            bred_dbg_console_append(ed, line, strlen(line));
        }
        return true;
    }
    if (strcmp(cmd, "locals") == 0) {
        for (size_t i = 0; i < dbg->local_count && ed; i++) {
            char line[440];
            snprintf(line, sizeof(line), "%.100s = %.300s\n", dbg->locals[i].name, dbg->locals[i].display_val);
            bred_dbg_console_append(ed, line, strlen(line));
        }
        return true;
    }
    int64_t fid =
        (dbg->frame_count > 0 && dbg->active_frame_idx < dbg->frame_count) ? dbg->frames[dbg->active_frame_idx].id : 0;
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    char err[BRED_DBG_MSG_CAP]    = {0};
    if (scm_be_eval_expr(be, dbg, fid, cmd, val, sizeof(val), type, sizeof(type), err, sizeof(err))) {
        if (ed) {
            char line[BRED_DBG_VALUE_CAP + 8u];
            snprintf(line, sizeof(line), "=> %s\n", val);
            bred_dbg_console_append(ed, line, strlen(line));
        }
        return true;
    }
    if (ed) {
        char line[BRED_DBG_MSG_CAP + 16u];
        snprintf(line, sizeof(line), "error: %s\n", err[0] ? err : "failed");
        bred_dbg_console_append(ed, line, strlen(line));
    }
    return false;
}

static void scm_be_destroy(BredDbgBackend* be) {
    if (!be)
        return;
    BredDbgSchemeCtx* ctx = be->ctx;
    if (ctx) {
        scm_be_stop(be, nullptr);
        free(ctx->source_text);
        free(ctx->out_buf);
        free(ctx->bps);
        pthread_cond_destroy(&ctx->cond_reply);
        pthread_cond_destroy(&ctx->cond_cmd);
        pthread_mutex_destroy(&ctx->mu);
        free(ctx);
    }
    free(be);
}

static const BredDbgBackendVTable SCM_DBG_VTABLE = {
    .name             = "scheme",
    .kind             = BRED_DBG_BACKEND_SCHEME,
    .launch           = scm_be_launch,
    .stop             = scm_be_stop,
    .restart          = scm_be_restart,
    .poll             = scm_be_poll,
    .cont             = scm_be_cont,
    .pause            = scm_be_pause,
    .step_over        = scm_be_step_over,
    .step_into        = scm_be_step_into,
    .step_out         = scm_be_step_out,
    .sync_breakpoints = scm_be_sync_bps,
    .refresh_threads  = scm_be_threads,
    .refresh_stack    = scm_be_stack,
    .refresh_locals   = scm_be_locals,
    .expand_var       = scm_be_expand_var,
    .eval_expr        = scm_be_eval_expr,
    .eval_var         = scm_be_eval_var,
    .send_console     = scm_be_send_console,
    .destroy          = scm_be_destroy,
};

BredDbgBackend* bred_dbg_scheme_backend_create(void) {
    BredDbgBackend*   be  = calloc(1u, sizeof(*be));
    BredDbgSchemeCtx* ctx = calloc(1u, sizeof(*ctx));
    if (!be || !ctx) {
        free(be);
        free(ctx);
        return nullptr;
    }
    pthread_mutex_init(&ctx->mu, nullptr);
    pthread_cond_init(&ctx->cond_cmd, nullptr);
    pthread_cond_init(&ctx->cond_reply, nullptr);
    be->vt  = &SCM_DBG_VTABLE;
    be->ctx = ctx;
    return be;
}

bool bred_dbg_launch_scheme_source(BredEditor* ed, const char* virtual_name, const char* source, bool stop_on_entry) {
    if (!ed || !source)
        return false;
    BredDbgLaunchConfig cfg = {
        .backend       = BRED_DBG_BACKEND_SCHEME,
        .stop_on_entry = stop_on_entry,
        .inline_source = source,
    };
    snprintf(cfg.program,
             sizeof(cfg.program),
             "%.511s",
             (virtual_name && virtual_name[0]) ? virtual_name : "*scheme-debug*");
    return bred_dbg_launch(ed, &cfg);
}
