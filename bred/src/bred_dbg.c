#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg.h>
#include <bred/bred_dbg_backends.h>
#include <bred/bred_dbg_daybreak.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_scheme_backend.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_editor.h>
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── String & Memory Helpers ─────────────────────────────────────────────── */

static char* bred_dbg_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static bool bred_dbg_streq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

const char* bred_dbg_state_name(BredDbgStateKind st) {
    switch (st) {
    case BRED_DBG_LAUNCHING:
        return "launching";
    case BRED_DBG_RUNNING:
        return "running";
    case BRED_DBG_STOPPED:
        return "stopped";
    case BRED_DBG_EXITED:
        return "exited";
    case BRED_DBG_ERROR:
        return "error";
    case BRED_DBG_IDLE:
    default:
        return "idle";
    }
}

const char* bred_dbg_stop_reason_name(BredDbgStopReason r) {
    switch (r) {
    case BRED_DBG_STOP_BREAKPOINT:
        return "bp";
    case BRED_DBG_STOP_STEP:
        return "step";
    case BRED_DBG_STOP_PAUSE:
        return "pause";
    case BRED_DBG_STOP_SIGNAL:
        return "signal";
    case BRED_DBG_STOP_EXCEPTION:
        return "crash";
    case BRED_DBG_STOP_ENTRY:
        return "entry";
    case BRED_DBG_STOP_EXITED:
        return "exited";
    case BRED_DBG_STOP_NONE:
    default:
        return "";
    }
}

const char* bred_dbg_backend_name(BredDbgBackendKind k) {
    switch (k) {
    case BRED_DBG_BACKEND_GDB_MI:
        return "gdb-mi";
    case BRED_DBG_BACKEND_DAP:
        return "dap";
    case BRED_DBG_BACKEND_LLDB_CLI:
        return "lldb-cli";
    case BRED_DBG_BACKEND_SCHEME:
        return "scheme";
    case BRED_DBG_BACKEND_MOCK:
        return "mock";
    case BRED_DBG_BACKEND_AUTO:
    default:
        return "auto";
    }
}

bool bred_dbg_backend_from_name(const char* name, BredDbgBackendKind* out) {
    if (!name || !out)
        return false;
    if (bred_dbg_streq_ci(name, "auto")) {
        *out = BRED_DBG_BACKEND_AUTO;
        return true;
    }
    if (bred_dbg_streq_ci(name, "gdb-mi") || bred_dbg_streq_ci(name, "gdb")) {
        *out = BRED_DBG_BACKEND_GDB_MI;
        return true;
    }
    if (bred_dbg_streq_ci(name, "dap") || bred_dbg_streq_ci(name, "lldb-dap") || bred_dbg_streq_ci(name, "gdb-dap")) {
        *out = BRED_DBG_BACKEND_DAP;
        return true;
    }
    if (bred_dbg_streq_ci(name, "lldb-cli") || bred_dbg_streq_ci(name, "lldb")) {
        *out = BRED_DBG_BACKEND_LLDB_CLI;
        return true;
    }
    if (bred_dbg_streq_ci(name, "scheme") || bred_dbg_streq_ci(name, "scm")) {
        *out = BRED_DBG_BACKEND_SCHEME;
        return true;
    }
    if (bred_dbg_streq_ci(name, "mock")) {
        *out = BRED_DBG_BACKEND_MOCK;
        return true;
    }
    return false;
}

const char* bred_dbg_format_name(BredDbgFormat fmt) {
    switch (fmt) {
    case BRED_DBG_FMT_DEC:
        return "/d";
    case BRED_DBG_FMT_HEX:
        return "/x";
    case BRED_DBG_FMT_BIN:
        return "/b";
    case BRED_DBG_FMT_STR:
        return "/s";
    case BRED_DBG_FMT_AUTO:
    default:
        return "";
    }
}

BredDbgFormat bred_dbg_format_cycle(BredDbgFormat fmt) {
    switch (fmt) {
    case BRED_DBG_FMT_AUTO:
        return BRED_DBG_FMT_HEX;
    case BRED_DBG_FMT_HEX:
        return BRED_DBG_FMT_DEC;
    case BRED_DBG_FMT_DEC:
        return BRED_DBG_FMT_BIN;
    case BRED_DBG_FMT_BIN:
        return BRED_DBG_FMT_STR;
    case BRED_DBG_FMT_STR:
    default:
        return BRED_DBG_FMT_AUTO;
    }
}

/* ── Variable Tree Helpers & Formatting ──────────────────────────────────── */

void bred_dbg_var_free_children(BredDbgVar* var) {
    if (!var || !var->children)
        return;
    for (size_t i = 0; i < var->child_count; ++i) {
        bred_dbg_var_free_children(&var->children[i]);
    }
    free(var->children);
    var->children        = nullptr;
    var->child_count     = 0;
    var->child_cap       = 0;
    var->children_loaded = false;
}

void bred_dbg_vars_free(BredDbgVar* vars, size_t count) {
    if (!vars)
        return;
    for (size_t i = 0; i < count; ++i) {
        bred_dbg_var_free_children(&vars[i]);
    }
    free(vars);
}

static bool bred_dbg_is_int_string(const char* s, int64_t* out_i, uint64_t* out_u, bool* out_unsigned) {
    if (!s || !*s)
        return false;
    while (isspace((unsigned char)*s))
        s++;
    if (*s == '\0')
        return false;
    if (s[0] == '-') {
        char*     end = nullptr;
        long long v   = strtoll(s, &end, 0);
        if (end != s && (*end == '\0' || isspace((unsigned char)*end))) {
            *out_i        = (int64_t)v;
            *out_u        = (uint64_t)v;
            *out_unsigned = false;
            return true;
        }
        return false;
    }
    char*              end = nullptr;
    unsigned long long u   = strtoull(s, &end, 0);
    if (end != s && (*end == '\0' || isspace((unsigned char)*end))) {
        *out_u        = (uint64_t)u;
        *out_i        = (int64_t)u;
        *out_unsigned = (u > (unsigned long long)INT64_MAX);
        return true;
    }
    return false;
}

void bred_dbg_parse_value_meta(BredDbgVar* var) {
    if (!var)
        return;
    const char* v = var->raw_val;
    const char* t = var->type_name;

    if (var->val_kind != BRED_DBG_VAL_UNKNOWN) {
        bred_dbg_format_var(var);
        return;
    }

    if (t && strchr(t, '*') != nullptr) {
        var->val_kind     = BRED_DBG_VAL_POINTER;
        var->has_children = true;
        const char* hx    = strstr(v, "0x");
        if (!hx)
            hx = strstr(v, "0X");
        if (hx) {
            var->scalar.addr = (uint64_t)strtoull(hx, nullptr, 16);
        } else if (strcmp(v, "NULL") == 0 || strcmp(v, "nullptr") == 0 || strcmp(v, "0") == 0) {
            var->scalar.addr = 0;
        }
        bred_dbg_format_var(var);
        return;
    }
    if (v[0] == '"' || (t && (strstr(t, "char [") != nullptr || strcmp(t, "const char *") == 0))) {
        if (v[0] == '"') {
            var->val_kind = BRED_DBG_VAL_STRING;
            bred_dbg_format_var(var);
            return;
        }
    }
    if (strcmp(v, "true") == 0 || strcmp(v, "false") == 0) {
        var->val_kind = BRED_DBG_VAL_BOOL;
        var->scalar.b = (v[0] == 't');
        bred_dbg_format_var(var);
        return;
    }
    if (v[0] == '{' || (t && (strncmp(t, "struct ", 7) == 0 || strncmp(t, "union ", 6) == 0))) {
        var->val_kind     = BRED_DBG_VAL_STRUCT;
        var->has_children = true;
        bred_dbg_format_var(var);
        return;
    }
    if (t && strchr(t, '[') != nullptr) {
        var->val_kind     = BRED_DBG_VAL_ARRAY;
        var->has_children = true;
        bred_dbg_format_var(var);
        return;
    }
    int64_t  iv   = 0;
    uint64_t uv   = 0;
    bool     is_u = false;
    if (bred_dbg_is_int_string(v, &iv, &uv, &is_u)) {
        if (is_u || (t && strstr(t, "unsigned") != nullptr) || (t && strncmp(t, "uint", 4) == 0)) {
            var->val_kind   = BRED_DBG_VAL_UINT;
            var->scalar.u64 = uv;
        } else {
            var->val_kind   = BRED_DBG_VAL_INT;
            var->scalar.i64 = iv;
        }
        bred_dbg_format_var(var);
        return;
    }
    char*  fend = nullptr;
    double fv   = strtod(v, &fend);
    if (fend && fend != v && (*fend == '\0' || isspace((unsigned char)*fend))) {
        var->val_kind   = BRED_DBG_VAL_FLOAT;
        var->scalar.f64 = fv;
        bred_dbg_format_var(var);
        return;
    }
    bred_dbg_format_var(var);
}

static void bred_dbg_format_binary(uint64_t v, char* out, size_t cap) {
    if (cap < 4) {
        if (cap > 0)
            out[0] = '\0';
        return;
    }
    if (v == 0) {
        snprintf(out, cap, "0b0");
        return;
    }
    char bits[70];
    int  pos = 0;
    while (v > 0 && pos < 64) {
        bits[pos++] = (v & 1u) ? '1' : '0';
        v >>= 1u;
    }
    size_t w = 0;
    out[w++] = '0';
    out[w++] = 'b';
    while (pos > 0 && w + 1u < cap) {
        out[w++] = bits[--pos];
    }
    out[w] = '\0';
}

void bred_dbg_format_var(BredDbgVar* var) {
    if (!var)
        return;
    if (var->fmt == BRED_DBG_FMT_AUTO || var->fmt == BRED_DBG_FMT_STR) {
        if (var->raw_val[0])
            snprintf(var->display_val, sizeof(var->display_val), "%s", var->raw_val);
        else if (var->val_kind == BRED_DBG_VAL_INT)
            snprintf(var->display_val, sizeof(var->display_val), "%" PRId64, var->scalar.i64);
        else if (var->val_kind == BRED_DBG_VAL_UINT)
            snprintf(var->display_val, sizeof(var->display_val), "%" PRIu64, var->scalar.u64);
        else if (var->val_kind == BRED_DBG_VAL_FLOAT)
            snprintf(var->display_val, sizeof(var->display_val), "%.6g", var->scalar.f64);
        else if (var->val_kind == BRED_DBG_VAL_BOOL)
            snprintf(var->display_val, sizeof(var->display_val), "%s", var->scalar.b ? "true" : "false");
        else if (var->val_kind == BRED_DBG_VAL_POINTER)
            snprintf(var->display_val, sizeof(var->display_val), "0x%" PRIx64, var->scalar.addr);
        else
            var->display_val[0] = '\0';
        return;
    }
    uint64_t bits = 0;
    bool     has  = false;
    if (var->val_kind == BRED_DBG_VAL_INT) {
        bits = (uint64_t)var->scalar.i64;
        has  = true;
    } else if (var->val_kind == BRED_DBG_VAL_UINT) {
        bits = var->scalar.u64;
        has  = true;
    } else if (var->val_kind == BRED_DBG_VAL_POINTER) {
        bits = var->scalar.addr;
        has  = true;
    } else if (var->val_kind == BRED_DBG_VAL_BOOL) {
        bits = var->scalar.b ? 1u : 0u;
        has  = true;
    }
    if (!has) {
        snprintf(var->display_val, sizeof(var->display_val), "%s", var->raw_val);
        return;
    }
    switch (var->fmt) {
    case BRED_DBG_FMT_HEX:
        snprintf(var->display_val, sizeof(var->display_val), "0x%" PRIx64, bits);
        break;
    case BRED_DBG_FMT_DEC:
        if (var->val_kind == BRED_DBG_VAL_INT)
            snprintf(var->display_val, sizeof(var->display_val), "%" PRId64, (int64_t)bits);
        else
            snprintf(var->display_val, sizeof(var->display_val), "%" PRIu64, bits);
        break;
    case BRED_DBG_FMT_BIN:
        bred_dbg_format_binary(bits, var->display_val, sizeof(var->display_val));
        break;
    default:
        snprintf(var->display_val, sizeof(var->display_val), "%s", var->raw_val);
        break;
    }
}

void bred_dbg_record_prev_locals(const BredDbgVar* old_vars,
                                 size_t            old_count,
                                 BredDbgVar*       new_vars,
                                 size_t            new_count) {
    for (size_t i = 0; i < new_count; ++i) {
        new_vars[i].changed = false;
        for (size_t j = 0; j < old_count; ++j) {
            if (strcmp(new_vars[i].name, old_vars[j].name) == 0) {
                snprintf(new_vars[i].prev_val, sizeof(new_vars[i].prev_val), "%s", old_vars[j].raw_val);
                if (strcmp(new_vars[i].raw_val, old_vars[j].raw_val) != 0)
                    new_vars[i].changed = true;
                new_vars[i].fmt      = old_vars[j].fmt;
                new_vars[i].expanded = old_vars[j].expanded;
                bred_dbg_format_var(&new_vars[i]);
                break;
            }
        }
    }
}

void bred_dbg_record_prev_regs(const BredDbgRegister* old_regs,
                               size_t                 old_count,
                               BredDbgRegister*       new_regs,
                               size_t                 new_count) {
    for (size_t i = 0; i < new_count; ++i) {
        new_regs[i].changed = false;
        for (size_t j = 0; j < old_count; ++j) {
            if (strcmp(new_regs[i].name, old_regs[j].name) == 0) {
                snprintf(new_regs[i].prev_value, sizeof(new_regs[i].prev_value), "%s", old_regs[j].value);
                if (strcmp(new_regs[i].value, old_regs[j].value) != 0)
                    new_regs[i].changed = true;
                break;
            }
        }
    }
}

/* ── Session State Lifecycle ─────────────────────────────────────────────── */

BredDbgState* bred_dbg_ensure(BredEditor* ed) {
    if (!ed)
        return nullptr;
    if (!ed->dbg) {
        BredDbgState* dbg = calloc(1u, sizeof(*dbg));
        if (!dbg)
            return nullptr;
        dbg->host_editor          = ed;
        dbg->next_bp_id           = 1u;
        dbg->next_watch_id        = 1u;
        dbg->console_hist_pos     = -1;
        dbg->auto_jump_on_stop    = true;
        dbg->sidebar_ratio        = 0.30f;
        dbg->sec_open_locals      = true;
        dbg->sec_open_watch       = true;
        dbg->sec_open_stack       = true;
        dbg->sec_open_bps         = true;
        dbg->toolbar_hover_idx    = -1;
        dbg->toolbar_pressed_idx  = -1;
        dbg->sidebar_selected_row = -1;
        ed->dbg                   = dbg;
    }
    return ed->dbg;
}

void bred_dbg_clear_lists_for_stop(BredDbgState* dbg) {
    if (!dbg)
        return;
    bred_dbg_vars_free(dbg->locals, dbg->local_count);
    dbg->locals      = nullptr;
    dbg->local_count = 0;
    dbg->local_cap   = 0;
    free(dbg->frames);
    dbg->frames      = nullptr;
    dbg->frame_count = 0;
    dbg->frame_cap   = 0;
    free(dbg->threads);
    dbg->threads      = nullptr;
    dbg->thread_count = 0;
    dbg->thread_cap   = 0;
    free(dbg->disasm);
    dbg->disasm       = nullptr;
    dbg->disasm_count = 0;
    dbg->disasm_cap   = 0;
}

void bred_dbg_free(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    BredDbgState* dbg = ed->dbg;
    if (dbg->backend && dbg->backend->vt) {
        if (dbg->backend->vt->stop)
            dbg->backend->vt->stop(dbg->backend, dbg);
        if (dbg->backend->vt->destroy)
            dbg->backend->vt->destroy(dbg->backend);
        dbg->backend = nullptr;
    }
    bred_dbg_clear_lists_for_stop(dbg);
    free(dbg->bps);
    free(dbg->watches);
    free(dbg->regs);
    free(dbg->mem.bytes);
    free(dbg->source_maps);
    for (size_t i = 0; i < dbg->console_hist.count; ++i) {
        free(dbg->console_hist.items[i]);
    }
    for (size_t i = 0; i < dbg->saved_target_count; ++i) {
        free(dbg->saved_target_names[i]);
    }
    free(dbg->saved_target_names);
    free(dbg->saved_targets);
    bred_dbg_daybreak_free(dbg);
    bred_dbg_scheme_free(dbg);
    free(dbg);
    ed->dbg = nullptr;
}

bool bred_dbg_is_active(const BredEditor* ed) {
    if (!ed || !ed->dbg)
        return false;
    return ed->dbg->state == BRED_DBG_LAUNCHING || ed->dbg->state == BRED_DBG_RUNNING ||
           ed->dbg->state == BRED_DBG_STOPPED;
}

void bred_dbg_set_state(BredDbgState* dbg, BredDbgStateKind st, BredDbgStopReason reason) {
    if (!dbg)
        return;
    dbg->state       = st;
    dbg->stop_reason = reason;
    if (st == BRED_DBG_LAUNCHING || st == BRED_DBG_RUNNING || st == BRED_DBG_STOPPED) {
        if (!dbg->toolbar_manual_override)
            dbg->toolbar_visible = true;
    }
    snprintf(dbg->status_note,
             sizeof(dbg->status_note),
             "%s%s%s%s",
             bred_dbg_state_name(st),
             (reason != BRED_DBG_STOP_NONE) ? " (" : "",
             bred_dbg_stop_reason_name(reason),
             (reason != BRED_DBG_STOP_NONE) ? ")" : "");
}

void bred_dbg_notify_stopped(BredDbgState* dbg, BredDbgStopReason reason) {
    if (!dbg)
        return;
    dbg->stop_seq++;
    bred_dbg_set_state(dbg, BRED_DBG_STOPPED, reason);
    dbg->pending_jump_source    = true;
    dbg->pending_scheme_refresh = true;
    dbg->pending_bp_cond_check  = (reason == BRED_DBG_STOP_BREAKPOINT);
    dbg->last_hover_valid       = false;
}

static void bred_dbg_reset_session_state(BredDbgState* dbg) {
    if (!dbg)
        return;
    bred_dbg_clear_lists_for_stop(dbg);
    dbg->active_thread_id       = 0;
    dbg->active_frame_idx       = 0;
    dbg->last_error[0]          = '\0';
    dbg->pending_jump_source    = false;
    dbg->pending_scheme_refresh = false;
    dbg->pending_bp_cond_check  = false;
    dbg->last_hover_valid       = false;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        dbg->bps[i].verified   = false;
        dbg->bps[i].backend_id = 0;
        (void)bred_dbg_sourcemap_to_remote(
            dbg, dbg->bps[i].file, dbg->bps[i].remote_file, sizeof(dbg->bps[i].remote_file));
    }
}

void bred_dbg_notify_exited(BredDbgState* dbg, int exit_code) {
    if (!dbg)
        return;
    dbg->exit_code        = exit_code;
    dbg->active_thread_id = 0;
    dbg->active_frame_idx = 0;
    bred_dbg_clear_lists_for_stop(dbg);
    bred_dbg_set_state(dbg, BRED_DBG_EXITED, BRED_DBG_STOP_EXITED);
    snprintf(dbg->status_note, sizeof(dbg->status_note), "exited (%d)", exit_code);
}

/* ── Backend Selection ───────────────────────────────────────────────────── */

BredDbgBackendKind bred_dbg_select_backend(BredDbgBackendKind requested, char* out_exe, size_t exe_cap) {
    if (out_exe && exe_cap > 0)
        out_exe[0] = '\0';
    if (requested == BRED_DBG_BACKEND_MOCK)
        return BRED_DBG_BACKEND_MOCK;
    if (requested == BRED_DBG_BACKEND_SCHEME)
        return BRED_DBG_BACKEND_SCHEME;

    char cand[BRED_PATH_CAP];
    if (requested == BRED_DBG_BACKEND_DAP) {
        if (bred_dbg_discover_lldb_dap(cand, sizeof(cand))) {
            if (out_exe && exe_cap > 0)
                snprintf(out_exe, exe_cap, "%s", cand);
            return BRED_DBG_BACKEND_DAP;
        }
        int gdb_ver = 0;
        if (bred_dbg_discover_gdb(cand, sizeof(cand), &gdb_ver) && gdb_ver >= 14) {
            if (out_exe && exe_cap > 0)
                snprintf(out_exe, exe_cap, "%s", cand);
            return BRED_DBG_BACKEND_DAP;
        }
        return BRED_DBG_BACKEND_AUTO;
    }
    if (requested == BRED_DBG_BACKEND_GDB_MI) {
        if (bred_dbg_discover_gdb(cand, sizeof(cand), nullptr)) {
            if (out_exe && exe_cap > 0)
                snprintf(out_exe, exe_cap, "%s", cand);
            return BRED_DBG_BACKEND_GDB_MI;
        }
        return BRED_DBG_BACKEND_AUTO;
    }
    if (requested == BRED_DBG_BACKEND_LLDB_CLI) {
        if (bred_dbg_discover_lldb_cli(cand, sizeof(cand))) {
            if (out_exe && exe_cap > 0)
                snprintf(out_exe, exe_cap, "%s", cand);
            return BRED_DBG_BACKEND_LLDB_CLI;
        }
        return BRED_DBG_BACKEND_AUTO;
    }

#if defined(__APPLE__)
    if (bred_dbg_discover_lldb_dap(cand, sizeof(cand))) {
        if (out_exe && exe_cap > 0)
            snprintf(out_exe, exe_cap, "%s", cand);
        return BRED_DBG_BACKEND_DAP;
    }
    if (bred_dbg_discover_lldb_cli(cand, sizeof(cand))) {
        if (out_exe && exe_cap > 0)
            snprintf(out_exe, exe_cap, "%s", cand);
        return BRED_DBG_BACKEND_LLDB_CLI;
    }
    if (bred_dbg_discover_gdb(cand, sizeof(cand), nullptr)) {
        if (out_exe && exe_cap > 0)
            snprintf(out_exe, exe_cap, "%s", cand);
        return BRED_DBG_BACKEND_GDB_MI;
    }
#else
    int gdb_ver = 0;
    if (bred_dbg_discover_gdb(cand, sizeof(cand), &gdb_ver)) {
        if (out_exe && exe_cap > 0)
            snprintf(out_exe, exe_cap, "%s", cand);
        return BRED_DBG_BACKEND_GDB_MI;
    }
    if (bred_dbg_discover_lldb_dap(cand, sizeof(cand))) {
        if (out_exe && exe_cap > 0)
            snprintf(out_exe, exe_cap, "%s", cand);
        return BRED_DBG_BACKEND_DAP;
    }
    if (bred_dbg_discover_lldb_cli(cand, sizeof(cand))) {
        if (out_exe && exe_cap > 0)
            snprintf(out_exe, exe_cap, "%s", cand);
        return BRED_DBG_BACKEND_LLDB_CLI;
    }
#endif
    return BRED_DBG_BACKEND_AUTO;
}

static bool bred_dbg_prepare_backend(BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    if (dbg->backend && dbg->backend->vt && dbg->backend->vt->kind == BRED_DBG_BACKEND_MOCK &&
        (cfg->backend == BRED_DBG_BACKEND_AUTO || cfg->backend == BRED_DBG_BACKEND_MOCK)) {
        dbg->active_backend_kind = BRED_DBG_BACKEND_MOCK;
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "MOCK");
        return true;
    }
    if (dbg->backend && dbg->backend->vt) {
        if (dbg->backend->vt->stop)
            dbg->backend->vt->stop(dbg->backend, dbg);
        if (dbg->backend->vt->destroy)
            dbg->backend->vt->destroy(dbg->backend);
        dbg->backend = nullptr;
    }
    char               exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind kind               = cfg->backend;
    if (kind == BRED_DBG_BACKEND_AUTO && bred_dbg_is_scheme_program(cfg->program)) {
        kind = BRED_DBG_BACKEND_SCHEME;
    } else if (!cfg->backend_exe[0]) {
        kind = bred_dbg_select_backend(cfg->backend, exe, sizeof(exe));
    }
    if (cfg->backend_exe[0]) {
        snprintf(exe, sizeof(exe), "%s", cfg->backend_exe);
        if (kind == BRED_DBG_BACKEND_AUTO) {
            if (strstr(exe, "dap") || strstr(exe, "vscode"))
                kind = BRED_DBG_BACKEND_DAP;
            else if (strstr(exe, "lldb"))
                kind = BRED_DBG_BACKEND_LLDB_CLI;
            else
                kind = BRED_DBG_BACKEND_GDB_MI;
        }
    }
    if (kind == BRED_DBG_BACKEND_SCHEME) {
        dbg->backend             = bred_dbg_scheme_backend_create();
        dbg->active_backend_kind = BRED_DBG_BACKEND_SCHEME;
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "SCHEME");
        return dbg->backend != nullptr;
    }
    if (kind == BRED_DBG_BACKEND_MOCK) {
        dbg->backend             = bred_dbg_mock_backend_create();
        dbg->active_backend_kind = BRED_DBG_BACKEND_MOCK;
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "MOCK");
        return dbg->backend != nullptr;
    }
    if (kind == BRED_DBG_BACKEND_GDB_MI) {
        dbg->backend             = bred_dbg_gdb_mi_backend_create(exe);
        dbg->active_backend_kind = BRED_DBG_BACKEND_GDB_MI;
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "GDB");
        return dbg->backend != nullptr;
    }
    if (kind == BRED_DBG_BACKEND_DAP) {
        bool is_gdb_dap          = (strstr(exe, "gdb") != nullptr && strstr(exe, "lldb") == nullptr);
        dbg->backend             = bred_dbg_dap_backend_create(exe, is_gdb_dap);
        dbg->active_backend_kind = BRED_DBG_BACKEND_DAP;
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "%s", is_gdb_dap ? "GDB-DAP" : "LLDB");
        return dbg->backend != nullptr;
    }
    if (kind == BRED_DBG_BACKEND_LLDB_CLI) {
        dbg->backend             = bred_dbg_lldb_cli_backend_create(exe);
        dbg->active_backend_kind = BRED_DBG_BACKEND_LLDB_CLI;
        snprintf(dbg->backend_label, sizeof(dbg->backend_label), "LLDB");
        return dbg->backend != nullptr;
    }
    snprintf(dbg->last_error, sizeof(dbg->last_error), "No compatible debugger backend available");
    bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_NONE);
    return false;
}

bool bred_dbg_launch(BredEditor* ed, const BredDbgLaunchConfig* cfg) {
    if (!ed || !cfg || !cfg->program[0])
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    BredDbgLaunchConfig eff_cfg = *cfg;
    dbg->launch_cfg             = *cfg;
    bred_dbg_reset_session_state(dbg);
    if (!bred_dbg_daybreak_on_launch(ed, cfg, &eff_cfg)) {
        bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_NONE);
        snprintf(ed->echo, sizeof(ed->echo), "Debugger launch failed: %.180s", dbg->last_error);
        return false;
    }
    if (!bred_dbg_prepare_backend(dbg, &eff_cfg)) {
        bred_dbg_daybreak_cleanup_temp(dbg);
        snprintf(ed->echo, sizeof(ed->echo), "Debugger error: %.200s", dbg->last_error);
        return false;
    }
    dbg->toolbar_visible = true;
    dbg->sidebar_visible = true;
    bred_dbg_set_state(dbg, BRED_DBG_LAUNCHING, BRED_DBG_STOP_NONE);
    bool ok = dbg->backend->vt->launch && dbg->backend->vt->launch(dbg->backend, dbg, &eff_cfg);
    if (!ok) {
        bred_dbg_daybreak_cleanup_temp(dbg);
        if (!dbg->last_error[0])
            snprintf(dbg->last_error, sizeof(dbg->last_error), "launch failed");
        bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_NONE);
        snprintf(ed->echo, sizeof(ed->echo), "Debugger launch failed: %.180s", dbg->last_error);
        return false;
    }
    if (dbg->state == BRED_DBG_STOPPED) {
        dbg->pending_scheme_refresh = false;
        (void)bred_dbg_refresh_all(ed);
        if (dbg->pending_jump_source && dbg->auto_jump_on_stop) {
            dbg->pending_jump_source = false;
            bred_dbg_jump_to_active_frame(ed);
        }
    }
    return true;
}

bool bred_dbg_attach(BredEditor* ed, const BredDbgLaunchConfig* cfg) {
    if (!ed || !cfg || cfg->attach_pid <= 0)
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    BredDbgLaunchConfig cfg_copy = *cfg;
    dbg->launch_cfg              = cfg_copy;
    bred_dbg_reset_session_state(dbg);
    if (!bred_dbg_prepare_backend(dbg, &cfg_copy))
        return false;
    dbg->toolbar_visible = true;
    dbg->sidebar_visible = true;
    bred_dbg_set_state(dbg, BRED_DBG_LAUNCHING, BRED_DBG_STOP_NONE);
    bool ok = dbg->backend->vt->attach && dbg->backend->vt->attach(dbg->backend, dbg, &cfg_copy);
    if (!ok) {
        bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_NONE);
        return false;
    }
    if (dbg->state == BRED_DBG_STOPPED) {
        dbg->pending_scheme_refresh = false;
        (void)bred_dbg_refresh_all(ed);
        if (dbg->pending_jump_source && dbg->auto_jump_on_stop) {
            dbg->pending_jump_source = false;
            bred_dbg_jump_to_active_frame(ed);
        }
    }
    return true;
}

bool bred_dbg_stop(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return false;
    BredDbgState* dbg = ed->dbg;
    bred_dbg_daybreak_cancel_step(dbg);
    if (dbg->backend && dbg->backend->vt && dbg->backend->vt->stop)
        dbg->backend->vt->stop(dbg->backend, dbg);
    bred_dbg_daybreak_cleanup_temp(dbg);
    bred_dbg_reset_session_state(dbg);
    bred_dbg_set_state(dbg, BRED_DBG_IDLE, BRED_DBG_STOP_NONE);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger stopped");
    return true;
}

bool bred_dbg_restart(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return false;
    BredDbgState* dbg = ed->dbg;
    if (dbg->backend && dbg->backend->vt && dbg->backend->vt->restart) {
        if (!dbg->backend->vt->restart(dbg->backend, dbg))
            return false;
        if (dbg->state == BRED_DBG_STOPPED)
            (void)bred_dbg_refresh_all(ed);
        return true;
    }
    BredDbgLaunchConfig cfg = dbg->launch_cfg;
    if (!cfg.program[0])
        return false;
    (void)bred_dbg_stop(ed);
    return bred_dbg_launch(ed, &cfg);
}

bool bred_dbg_continue(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->cont)
        return false;
    if (ed->dbg->state != BRED_DBG_STOPPED)
        return false;
    bred_dbg_daybreak_cancel_step(ed->dbg);
    bool ok = ed->dbg->backend->vt->cont(ed->dbg->backend, ed->dbg);
    if (ok && ed->dbg->state == BRED_DBG_STOPPED)
        (void)bred_dbg_refresh_all(ed);
    return ok;
}

bool bred_dbg_pause(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->pause)
        return false;
    if (ed->dbg->state != BRED_DBG_RUNNING)
        return false;
    bool ok = ed->dbg->backend->vt->pause(ed->dbg->backend, ed->dbg);
    if (ok && ed->dbg->state == BRED_DBG_STOPPED)
        (void)bred_dbg_refresh_all(ed);
    return ok;
}

bool bred_dbg_step_over(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->step_over)
        return false;
    if (ed->dbg->state != BRED_DBG_STOPPED)
        return false;
    bred_dbg_daybreak_begin_step(ed->dbg, BRED_DBG_DAYBREAK_STEP_OVER);
    bool ok = ed->dbg->backend->vt->step_over(ed->dbg->backend, ed->dbg);
    if (ok && ed->dbg->state == BRED_DBG_STOPPED) {
        (void)bred_dbg_refresh_all(ed);
        (void)bred_dbg_daybreak_handle_stop(ed);
    }
    return ok;
}

bool bred_dbg_step_into(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->step_into)
        return false;
    if (ed->dbg->state != BRED_DBG_STOPPED)
        return false;
    bred_dbg_daybreak_begin_step(ed->dbg, BRED_DBG_DAYBREAK_STEP_INTO);
    bool ok = ed->dbg->backend->vt->step_into(ed->dbg->backend, ed->dbg);
    if (ok && ed->dbg->state == BRED_DBG_STOPPED) {
        (void)bred_dbg_refresh_all(ed);
        (void)bred_dbg_daybreak_handle_stop(ed);
    }
    return ok;
}

bool bred_dbg_step_out(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->step_out)
        return false;
    if (ed->dbg->state != BRED_DBG_STOPPED)
        return false;
    bred_dbg_daybreak_begin_step(ed->dbg, BRED_DBG_DAYBREAK_STEP_OUT);
    bool ok = ed->dbg->backend->vt->step_out(ed->dbg->backend, ed->dbg);
    if (ok && ed->dbg->state == BRED_DBG_STOPPED) {
        (void)bred_dbg_refresh_all(ed);
        (void)bred_dbg_daybreak_handle_stop(ed);
    }
    return ok;
}

bool bred_dbg_poll(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return false;
    BredDbgState* dbg     = ed->dbg;
    bool          changed = false;
    if (dbg->backend && dbg->backend->vt && dbg->backend->vt->poll) {
        changed = dbg->backend->vt->poll(dbg->backend, dbg);
    }
    if (dbg->pending_scheme_refresh && dbg->state == BRED_DBG_STOPPED) {
        dbg->pending_scheme_refresh = false;
        (void)bred_dbg_refresh_all(ed);
        if (bred_dbg_daybreak_handle_stop(ed))
            return true;
        if (dbg->pending_bp_cond_check) {
            dbg->pending_bp_cond_check = false;
            if (dbg->active_backend_kind != BRED_DBG_BACKEND_SCHEME && dbg->frame_count > 0) {
                const BredDbgFrame*      top = &dbg->frames[0];
                const BredDbgBreakpoint* bp  = bred_dbg_breakpoint_at_line(
                    dbg, top->mapped_file[0] ? top->mapped_file : top->raw_file, top->line);
                if (bp && bp->is_scheme_cond && bp->condition[0]) {
                    bool cond_hit  = true;
                    char cerr[128] = {0};
                    if (bred_dbg_eval_scheme_predicate(ed, bp->condition, &cond_hit, cerr, sizeof(cerr)) &&
                        !cond_hit) {
                        (void)bred_dbg_continue(ed);
                        return true;
                    }
                }
            }
        }
        bred_dbg_run_stop_hooks(ed);
        changed = true;
    }
    if (dbg->pending_jump_source && dbg->auto_jump_on_stop && dbg->state == BRED_DBG_STOPPED) {
        dbg->pending_jump_source = false;
        bred_dbg_jump_to_active_frame(ed);
        changed = true;
    }
    return changed;
}

/* ── Breakpoints ─────────────────────────────────────────────────────────── */

void bred_dbg_sync_breakpoints(BredEditor* ed) {
    if (!ed || !ed->dbg || !bred_dbg_is_active(ed) || !ed->dbg->backend || !ed->dbg->backend->vt->sync_breakpoints)
        return;
    (void)ed->dbg->backend->vt->sync_breakpoints(ed->dbg->backend, ed->dbg);
}

uint32_t bred_dbg_add_breakpoint_col(BredEditor* ed, const char* file, size_t line, size_t col, const char* cond) {
    if (!ed || !file || !file[0] || line == 0)
        return 0u;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return 0u;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].line == line && dbg->bps[i].col == col && bred_dbg_paths_same_file(dbg->bps[i].file, file)) {
            if (cond) {
                snprintf(dbg->bps[i].condition, sizeof(dbg->bps[i].condition), "%s", cond);
            }
            dbg->bps[i].enabled = true;
            bred_dbg_sync_breakpoints(ed);
            return dbg->bps[i].id;
        }
    }
    if (dbg->bp_count == dbg->bp_cap) {
        size_t             next  = dbg->bp_cap ? dbg->bp_cap * 2u : 16u;
        BredDbgBreakpoint* grown = realloc(dbg->bps, next * sizeof(*grown));
        if (!grown)
            return 0u;
        dbg->bps    = grown;
        dbg->bp_cap = next;
    }
    BredDbgBreakpoint bp = {0};
    bp.id                = dbg->next_bp_id++;
    snprintf(bp.file, sizeof(bp.file), "%.511s", file);
    (void)bred_dbg_sourcemap_to_remote(dbg, file, bp.remote_file, sizeof(bp.remote_file));
    bp.line    = line;
    bp.col     = col;
    bp.enabled = true;
    if (cond && cond[0])
        snprintf(bp.condition, sizeof(bp.condition), "%.255s", cond);
    dbg->bps[dbg->bp_count++] = bp;
    bred_dbg_daybreak_sync_breakpoint_paths(dbg);
    bred_dbg_sync_breakpoints(ed);
    return bp.id;
}

uint32_t bred_dbg_add_breakpoint(BredEditor* ed, const char* file, size_t line, const char* cond) {
    return bred_dbg_add_breakpoint_col(ed, file, line, 0u, cond);
}

bool bred_dbg_remove_breakpoint(BredEditor* ed, uint32_t bp_id) {
    if (!ed || !ed->dbg || bp_id == 0u)
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].id == bp_id) {
            if (i + 1u < dbg->bp_count) {
                memmove(&dbg->bps[i], &dbg->bps[i + 1u], (dbg->bp_count - i - 1u) * sizeof(dbg->bps[0]));
            }
            dbg->bp_count--;
            bred_dbg_sync_breakpoints(ed);
            return true;
        }
    }
    return false;
}

bool bred_dbg_toggle_breakpoint(BredEditor* ed, const char* file, size_t line) {
    if (!ed || !file || !file[0] || line == 0)
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].line == line && bred_dbg_paths_same_file(dbg->bps[i].file, file)) {
            uint32_t id = dbg->bps[i].id;
            return bred_dbg_remove_breakpoint(ed, id);
        }
    }
    return bred_dbg_add_breakpoint(ed, file, line, nullptr) != 0u;
}

bool bred_dbg_set_breakpoint_enabled(BredEditor* ed, uint32_t bp_id, bool enabled) {
    if (!ed || !ed->dbg || bp_id == 0u)
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].id == bp_id) {
            dbg->bps[i].enabled = enabled;
            bred_dbg_sync_breakpoints(ed);
            return true;
        }
    }
    return false;
}

bool bred_dbg_set_breakpoint_condition(BredEditor* ed, uint32_t bp_id, const char* cond, bool is_scheme) {
    if (!ed || !ed->dbg || bp_id == 0u)
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].id == bp_id) {
            snprintf(dbg->bps[i].condition, sizeof(dbg->bps[i].condition), "%.255s", cond ? cond : "");
            dbg->bps[i].is_scheme_cond = is_scheme;
            bred_dbg_sync_breakpoints(ed);
            return true;
        }
    }
    return false;
}

const BredDbgBreakpoint* bred_dbg_breakpoint_at_line(const BredDbgState* dbg, const char* path, size_t line_1based) {
    if (!dbg || !path || !path[0] || line_1based == 0)
        return nullptr;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].line == line_1based && bred_dbg_paths_same_file(dbg->bps[i].file, path))
            return &dbg->bps[i];
    }
    const char* base = strrchr(path, '/');
    base             = base ? base + 1 : path;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (dbg->bps[i].line != line_1based)
            continue;
        const char* bp_base = strrchr(dbg->bps[i].file, '/');
        bp_base             = bp_base ? bp_base + 1 : dbg->bps[i].file;
        if (strcmp(bp_base, base) == 0)
            return &dbg->bps[i];
    }
    return nullptr;
}

/* ── Inspection ──────────────────────────────────────────────────────────── */

bool bred_dbg_refresh_all(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend)
        return false;
    BredDbgState*               dbg = ed->dbg;
    const BredDbgBackendVTable* vt  = dbg->backend->vt;
    if (vt->refresh_threads)
        (void)vt->refresh_threads(dbg->backend, dbg);
    if (dbg->active_thread_id == 0 && dbg->thread_count > 0)
        dbg->active_thread_id = dbg->threads[0].id;
    if (vt->refresh_stack)
        (void)vt->refresh_stack(dbg->backend, dbg, dbg->active_thread_id);
    if (dbg->active_frame_idx >= dbg->frame_count)
        dbg->active_frame_idx = 0;
    int64_t frame_id = (dbg->frame_count > 0) ? dbg->frames[dbg->active_frame_idx].id : 0;
    if (vt->refresh_locals)
        (void)vt->refresh_locals(dbg->backend, dbg, frame_id);
    bred_dbg_daybreak_postprocess_locals(ed);
    if (dbg->sidebar_tab == BRED_DBG_TAB_REGS && vt->refresh_registers)
        (void)vt->refresh_registers(dbg->backend, dbg);
    if (dbg->sidebar_tab == BRED_DBG_TAB_DISASM && vt->refresh_disasm && dbg->frame_count > 0)
        (void)vt->refresh_disasm(dbg->backend, dbg, dbg->frames[dbg->active_frame_idx].addr, 24u);
    bred_dbg_refresh_watches(ed);
    return true;
}

bool bred_dbg_select_thread(BredEditor* ed, int64_t thread_id) {
    if (!ed || !ed->dbg || !ed->dbg->backend)
        return false;
    ed->dbg->active_thread_id = thread_id;
    ed->dbg->active_frame_idx = 0;
    return bred_dbg_refresh_all(ed);
}

bool bred_dbg_select_frame(BredEditor* ed, size_t frame_idx) {
    if (!ed || !ed->dbg || frame_idx >= ed->dbg->frame_count)
        return false;
    BredDbgState* dbg     = ed->dbg;
    dbg->active_frame_idx = frame_idx;
    if (dbg->backend && dbg->backend->vt && dbg->backend->vt->refresh_locals) {
        (void)dbg->backend->vt->refresh_locals(dbg->backend, dbg, dbg->frames[frame_idx].id);
    }
    bred_dbg_daybreak_postprocess_locals(ed);
    bred_dbg_refresh_watches(ed);
    bred_dbg_jump_to_active_frame(ed);
    return true;
}

bool bred_dbg_expand_var(struct BredEditor* ed, BredDbgVar* var) {
    if (!ed || !ed->dbg || !var || !var->has_children)
        return false;
    if (var->children_loaded)
        return true;
    if (!ed->dbg->backend || !ed->dbg->backend->vt || !ed->dbg->backend->vt->expand_var)
        return false;
    bool ok = ed->dbg->backend->vt->expand_var(ed->dbg->backend, ed->dbg, var);
    if (ok) {
        var->children_loaded = true;
        var->expanded        = true;
    }
    return ok;
}

bool bred_dbg_toggle_var_expand(struct BredEditor* ed, BredDbgVar* var) {
    if (!var || !var->has_children)
        return false;
    if (var->expanded) {
        var->expanded = false;
        return true;
    }
    if (!var->children_loaded)
        return bred_dbg_expand_var(ed, var);
    var->expanded = true;
    return true;
}

bool bred_dbg_eval_native(BredEditor* ed,
                          const char* expr,
                          char*       out_val,
                          size_t      val_cap,
                          char*       out_type,
                          size_t      type_cap,
                          char*       out_err,
                          size_t      err_cap) {
    if (out_val && val_cap > 0)
        out_val[0] = '\0';
    if (out_type && type_cap > 0)
        out_type[0] = '\0';
    if (out_err && err_cap > 0)
        out_err[0] = '\0';
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->eval_expr || !expr || !expr[0]) {
        if (out_err && err_cap > 0)
            snprintf(out_err, err_cap, "no active debugger backend");
        return false;
    }
    int64_t frame_id = (ed->dbg->frame_count > 0 && ed->dbg->active_frame_idx < ed->dbg->frame_count)
                           ? ed->dbg->frames[ed->dbg->active_frame_idx].id
                           : 0;
    return ed->dbg->backend->vt->eval_expr(
        ed->dbg->backend, ed->dbg, frame_id, expr, out_val, val_cap, out_type, type_cap, out_err, err_cap);
}

bool bred_dbg_read_memory(BredEditor* ed, const char* addr_expr, size_t size) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->read_memory || !addr_expr || !addr_expr[0])
        return false;
    if (size == 0)
        size = 128u;
    if (size > 4096u)
        size = 4096u;
    return ed->dbg->backend->vt->read_memory(ed->dbg->backend, ed->dbg, addr_expr, size, &ed->dbg->mem);
}

bool bred_dbg_refresh_registers(BredEditor* ed) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->refresh_registers)
        return false;
    return ed->dbg->backend->vt->refresh_registers(ed->dbg->backend, ed->dbg);
}

bool bred_dbg_refresh_disasm(BredEditor* ed, uint64_t addr, size_t count) {
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt->refresh_disasm)
        return false;
    return ed->dbg->backend->vt->refresh_disasm(ed->dbg->backend, ed->dbg, addr, count ? count : 24u);
}

/* ── Watches ─────────────────────────────────────────────────────────────── */

uint32_t bred_dbg_add_watch(BredEditor* ed, BredDbgWatchKind kind, const char* expr) {
    if (!ed || !expr || !expr[0])
        return 0u;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return 0u;
    if (dbg->watch_count == dbg->watch_cap) {
        size_t        next  = dbg->watch_cap ? dbg->watch_cap * 2u : 8u;
        BredDbgWatch* grown = realloc(dbg->watches, next * sizeof(*grown));
        if (!grown)
            return 0u;
        dbg->watches   = grown;
        dbg->watch_cap = next;
    }
    BredDbgWatch w = {0};
    w.id           = dbg->next_watch_id++;
    w.kind         = kind;
    snprintf(w.expr, sizeof(w.expr), "%.511s", expr);
    dbg->watches[dbg->watch_count++] = w;
    bred_dbg_refresh_watches(ed);
    return w.id;
}

bool bred_dbg_remove_watch(BredEditor* ed, uint32_t watch_id) {
    if (!ed || !ed->dbg || watch_id == 0u)
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        if (dbg->watches[i].id == watch_id) {
            if (i + 1u < dbg->watch_count) {
                memmove(
                    &dbg->watches[i], &dbg->watches[i + 1u], (dbg->watch_count - i - 1u) * sizeof(dbg->watches[0]));
            }
            dbg->watch_count--;
            return true;
        }
    }
    return false;
}

bool bred_dbg_set_watch_expr(BredEditor* ed, uint32_t watch_id, const char* expr) {
    if (!ed || !ed->dbg || !expr || !expr[0])
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        if (dbg->watches[i].id == watch_id) {
            snprintf(dbg->watches[i].expr, sizeof(dbg->watches[i].expr), "%.511s", expr);
            bred_dbg_refresh_watches(ed);
            return true;
        }
    }
    return false;
}

bool bred_dbg_cycle_watch_format(BredEditor* ed, uint32_t watch_id) {
    if (!ed || !ed->dbg)
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        if (dbg->watches[i].id == watch_id) {
            dbg->watches[i].fmt = bred_dbg_format_cycle(dbg->watches[i].fmt);
            bred_dbg_refresh_watches(ed);
            return true;
        }
    }
    return false;
}

void bred_dbg_refresh_watches(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        BredDbgWatch* w = &dbg->watches[i];
        if (w->kind != BRED_DBG_WATCH_NATIVE)
            continue;
        snprintf(w->prev_value, sizeof(w->prev_value), "%s", w->value);
        w->has_error    = false;
        w->error_msg[0] = '\0';
        w->changed      = false;
        if (dbg->state != BRED_DBG_STOPPED) {
            snprintf(w->value, sizeof(w->value), "<unavailable>");
            continue;
        }
        char val[BRED_DBG_VALUE_CAP]  = {0};
        char type[BRED_DBG_SHORT_CAP] = {0};
        char err[BRED_DBG_MSG_CAP]    = {0};
        if (bred_dbg_eval_native(ed, w->expr, val, sizeof(val), type, sizeof(type), err, sizeof(err))) {
            snprintf(w->type_name, sizeof(w->type_name), "%s", type);
            if (w->fmt != BRED_DBG_FMT_AUTO && w->fmt != BRED_DBG_FMT_STR) {
                BredDbgVar tmp = {0};
                snprintf(tmp.raw_val, sizeof(tmp.raw_val), "%s", val);
                snprintf(tmp.type_name, sizeof(tmp.type_name), "%s", type);
                tmp.fmt = w->fmt;
                bred_dbg_parse_value_meta(&tmp);
                snprintf(w->value, sizeof(w->value), "%s", tmp.display_val);
            } else {
                char dbfmt[BRED_DBG_VALUE_CAP];
                if (w->fmt == BRED_DBG_FMT_AUTO &&
                    bred_dbg_daybreak_format_watch(ed, w->expr, type, val, dbfmt, sizeof(dbfmt))) {
                    snprintf(w->value, sizeof(w->value), "%s", dbfmt);
                } else {
                    snprintf(w->value, sizeof(w->value), "%s", val);
                }
            }
            if (w->prev_value[0] && strcmp(w->prev_value, w->value) != 0)
                w->changed = true;
        } else {
            w->has_error = true;
            snprintf(w->error_msg, sizeof(w->error_msg), "%s", err[0] ? err : "eval error");
            snprintf(w->value, sizeof(w->value), "<error: %.120s>", w->error_msg);
        }
    }
    bred_dbg_eval_scheme_watches(ed);
}

/* ── *dbg-console* & *dbg-output* Buffers ────────────────────────────────── */

static void bred_dbg_append_to_buffer(BredEditor* ed, const char* buf_name, const char* text, size_t len) {
    if (!ed || !buf_name || !text || len == 0)
        return;
    size_t idx = bred_editor_find_or_create_buffer(ed, buf_name);
    if (idx == BRED_INVALID_IDX)
        return;
    BredBuffer* buf    = &ed->buffers[idx];
    bool        was_ro = buf->read_only;
    buf->read_only     = false;
    bred_buffer_move_eob(buf);
    bred_buffer_insert_text(buf, text, len, false);
    bred_buffer_move_eob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    buf->read_only      = was_ro;
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx == idx) {
            ed->panes[i].cursor_line           = buf->cursor_line;
            ed->panes[i].cursor_col            = buf->cursor_col;
            ed->panes[i].goal_col              = buf->cursor_col;
            ed->panes[i].ensure_cursor_visible = true;
        }
    }
}

void bred_dbg_console_append(BredEditor* ed, const char* text, size_t len) {
    if (!ed || !text || len == 0)
        return;
    size_t idx = bred_editor_find_or_create_buffer(ed, "*dbg-console*");
    if (idx == BRED_INVALID_IDX)
        return;
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_DBG_CONSOLE;
    if (buf->line_count == 1 && buf->lines[0].len == 0) {
        const char* intro = "; *dbg-console* - debugger CLI (RET send, M-p/M-n history)\n(dbg) ";
        bred_buffer_set_text(buf, intro);
        buf->repl_prompt_line = 1u;
        buf->repl_prompt_col  = 6u;
    }
    bred_dbg_append_to_buffer(ed, "*dbg-console*", text, len);
    if (buf->line_count > 0 && buf->lines[buf->line_count - 1u].len > 0 && text[len - 1u] != '\n') {
        bred_dbg_append_to_buffer(ed, "*dbg-console*", "\n", 1u);
    }
    buf->repl_prompt_line = buf->line_count > 0 ? buf->line_count - 1u : 0u;
    buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
}

void bred_dbg_output_append(BredEditor* ed, const char* text, size_t len) {
    if (!ed || !text || len == 0)
        return;
    size_t idx = bred_editor_find_or_create_buffer(ed, "*dbg-output*");
    if (idx == BRED_INVALID_IDX)
        return;
    ed->buffers[idx].read_only = true;
    bred_dbg_append_to_buffer(ed, "*dbg-output*", text, len);
}

bool bred_dbg_open_console(BredEditor* ed) {
    if (!ed)
        return false;
    (void)bred_dbg_ensure(ed);
    size_t idx = bred_editor_find_or_create_buffer(ed, "*dbg-console*");
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_DBG_CONSOLE;
    buf->mode       = BRED_MODE_FUNDAMENTAL;
    buf->read_only  = false;
    if (buf->line_count == 1 && buf->lines[0].len == 0) {
        const char* intro = "; *dbg-console* - debugger CLI (RET send, M-p/M-n history)\n(dbg) ";
        bred_buffer_set_text(buf, intro);
        buf->repl_prompt_line = 1u;
        buf->repl_prompt_col  = 6u;
    }
    bred_buffer_move_eob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger console (*dbg-console*)");
    return true;
}

bool bred_dbg_open_output(BredEditor* ed) {
    if (!ed)
        return false;
    size_t idx = bred_editor_find_or_create_buffer(ed, "*dbg-output*");
    if (idx == BRED_INVALID_IDX)
        return false;
    ed->buffers[idx].read_only = true;
    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Debugger output (*dbg-output*)");
    return true;
}

bool bred_dbg_send_console(BredEditor* ed, const char* cmd) {
    if (!ed || !cmd || !cmd[0])
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg || !dbg->backend || !dbg->backend->vt->send_console) {
        bred_dbg_console_append(ed, "[no active debugger backend]\n", 29u);
        return false;
    }
    return dbg->backend->vt->send_console(dbg->backend, dbg, cmd);
}

static void bred_dbg_hist_push(BredDbgState* dbg, const char* cmd) {
    if (!dbg || !cmd || !cmd[0])
        return;
    BredDbgHistory* h = &dbg->console_hist;
    if (h->count > 0 && strcmp(h->items[h->count - 1u], cmd) == 0)
        return;
    char* copy = bred_dbg_strdup(cmd);
    if (!copy)
        return;
    if (h->count == 32u) {
        free(h->items[0]);
        memmove(&h->items[0], &h->items[1], 31u * sizeof(char*));
        h->count--;
    }
    h->items[h->count++] = copy;
}

static void bred_dbg_replace_prompt(BredEditor* ed, BredBuffer* buf, const char* text) {
    if (!buf || buf->line_count == 0)
        return;
    size_t ll = buf->line_count - 1u;
    size_t lc = buf->lines[ll].len;
    bred_buffer_replace_range(
        buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, lc, text ? text : "", text ? strlen(text) : 0u, false);
    bred_buffer_move_eob(buf);
    bred_editor_sync_pane_from_buf(ed);
}

bool bred_dbg_console_handle_key(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || buf->kind != BRED_BUF_DBG_CONSOLE)
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;
    bool gui  = (input->mods & KM_MOD_GUI) != 0;

    if (alt && input->keys_pressed['p']) {
        if (dbg->console_hist.count > 0) {
            if (dbg->console_hist_pos == -1) {
                size_t ll  = buf->line_count - 1u;
                char*  cur = bred_buffer_get_range(
                    buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, buf->lines[ll].len, nullptr);
                snprintf(dbg->console_hist_draft, sizeof(dbg->console_hist_draft), "%.511s", cur ? cur : "");
                free(cur);
                dbg->console_hist_pos = (int)dbg->console_hist.count - 1;
            } else if (dbg->console_hist_pos > 0) {
                dbg->console_hist_pos--;
            }
            bred_dbg_replace_prompt(ed, buf, dbg->console_hist.items[dbg->console_hist_pos]);
        }
        return true;
    }
    if (alt && input->keys_pressed['n']) {
        if (dbg->console_hist_pos >= 0) {
            if ((size_t)(dbg->console_hist_pos + 1) < dbg->console_hist.count) {
                dbg->console_hist_pos++;
                bred_dbg_replace_prompt(ed, buf, dbg->console_hist.items[dbg->console_hist_pos]);
            } else {
                dbg->console_hist_pos = -1;
                bred_dbg_replace_prompt(ed, buf, dbg->console_hist_draft);
            }
        }
        return true;
    }
    bool before_incl = (buf->cursor_line < buf->repl_prompt_line) ||
                       (buf->cursor_line == buf->repl_prompt_line && buf->cursor_col <= buf->repl_prompt_col);
    if (input->keys_pressed[KM_KEY_BACKSPACE] && before_incl)
        return true;
    if (!ctrl && !alt && !gui && input->keys_pressed[KM_KEY_ENTER]) {
        size_t ll   = buf->line_count > 0 ? buf->line_count - 1u : 0u;
        size_t lc   = buf->line_count > 0 ? buf->lines[ll].len : 0u;
        char*  line = bred_buffer_get_range(buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, lc, nullptr);
        bred_dbg_append_to_buffer(ed, "*dbg-console*", "\n", 1u);
        if (line && line[0]) {
            bred_dbg_hist_push(dbg, line);
            dbg->console_hist_pos = -1;
            (void)bred_dbg_send_console(ed, line);
        }
        free(line);
        bred_dbg_append_to_buffer(ed, "*dbg-console*", "(dbg) ", 6u);
        buf->repl_prompt_line = buf->line_count > 0 ? buf->line_count - 1u : 0u;
        buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
        bred_editor_sync_pane_from_buf(ed);
        return true;
    }
    return false;
}

/* ── Deterministic In-Process Mock Backend (for ptrace-free CI tests) ───── */

typedef struct {
    size_t step_count;
    int    counter;
    double velocity_x;
    double velocity_y;
    bool   paused_flag;
} BredDbgMockCtx;

static bool mock_sync_bps(BredDbgBackend* be, BredDbgState* dbg);

static bool mock_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    (void)cfg;
    BredDbgMockCtx* mc = be->ctx;
    mc->step_count     = 0;
    mc->counter        = 1;
    mc->velocity_x     = 3.0;
    mc->velocity_y     = 4.0;
    mc->paused_flag    = false;
    mock_sync_bps(be, dbg);
    bred_dbg_notify_stopped(dbg, cfg->stop_on_entry ? BRED_DBG_STOP_ENTRY : BRED_DBG_STOP_BREAKPOINT);
    return true;
}

static bool mock_attach(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    return mock_launch(be, dbg, cfg);
}

static void mock_stop(BredDbgBackend* be, BredDbgState* dbg) {
    (void)be;
    (void)dbg;
}

static bool mock_cont(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgMockCtx* mc = be->ctx;
    mc->step_count++;
    mc->counter += 10;
    mc->velocity_x += 1.0;
    if (dbg->bp_count > 0) {
        bred_dbg_notify_stopped(dbg, BRED_DBG_STOP_BREAKPOINT);
    } else {
        bred_dbg_notify_exited(dbg, 0);
    }
    return true;
}

static bool mock_pause(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgMockCtx* mc = be->ctx;
    mc->paused_flag    = true;
    bred_dbg_notify_stopped(dbg, BRED_DBG_STOP_PAUSE);
    return true;
}

static bool mock_step(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgMockCtx* mc = be->ctx;
    mc->step_count++;
    mc->counter++;
    bred_dbg_notify_stopped(dbg, BRED_DBG_STOP_STEP);
    return true;
}

static bool mock_sync_bps(BredDbgBackend* be, BredDbgState* dbg) {
    (void)be;
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        dbg->bps[i].backend_id = (int64_t)(i + 1u);
        dbg->bps[i].verified   = true;
    }
    return true;
}

static bool mock_threads(BredDbgBackend* be, BredDbgState* dbg) {
    (void)be;
    free(dbg->threads);
    dbg->threads = calloc(2u, sizeof(BredDbgThread));
    if (!dbg->threads)
        return false;
    dbg->thread_count = 2u;
    dbg->thread_cap   = 2u;
    dbg->threads[0]   = (BredDbgThread){.id = 1, .stopped = true, .stop_reason = dbg->stop_reason};
    snprintf(dbg->threads[0].name, sizeof(dbg->threads[0].name), "main");
    dbg->threads[1] = (BredDbgThread){.id = 2, .stopped = true, .stop_reason = BRED_DBG_STOP_PAUSE};
    snprintf(dbg->threads[1].name, sizeof(dbg->threads[1].name), "worker-1");
    return true;
}

static bool mock_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    BredDbgMockCtx* mc = be->ctx;
    (void)thread_id;
    free(dbg->frames);
    dbg->frames = calloc(2u, sizeof(BredDbgFrame));
    if (!dbg->frames)
        return false;
    dbg->frame_count = 2u;
    dbg->frame_cap   = 2u;
    dbg->frames[0]   = (BredDbgFrame){
        .index = 0,
        .id    = 100,
        .line  = 12u + (mc->step_count % 5u),
        .col   = 0,
        .addr  = 0x100001000ULL + mc->step_count * 4ULL,
    };
    snprintf(dbg->frames[0].func, sizeof(dbg->frames[0].func), "compute_step");
    snprintf(dbg->frames[0].raw_file,
             sizeof(dbg->frames[0].raw_file),
             "%s",
             dbg->launch_cfg.program[0] ? dbg->launch_cfg.program : "demo.c");
    dbg->frames[1] = (BredDbgFrame){
        .index = 1,
        .id    = 101,
        .line  = 42u,
        .col   = 0,
        .addr  = 0x100001080ULL,
    };
    snprintf(dbg->frames[1].func, sizeof(dbg->frames[1].func), "main");
    snprintf(dbg->frames[1].raw_file,
             sizeof(dbg->frames[1].raw_file),
             "%s",
             dbg->launch_cfg.program[0] ? dbg->launch_cfg.program : "demo.c");
    return true;
}

static bool mock_locals(BredDbgBackend* be, BredDbgState* dbg, int64_t frame_id) {
    BredDbgMockCtx* mc  = be->ctx;
    BredDbgVar*     old = dbg->locals;
    size_t          oc  = dbg->local_count;
    size_t          nc  = (frame_id == 101) ? 2u : 5u;
    BredDbgVar*     nv  = calloc(nc, sizeof(BredDbgVar));
    if (!nv)
        return false;
    if (frame_id == 101) {
        snprintf(nv[0].name, sizeof(nv[0].name), "argc");
        snprintf(nv[0].type_name, sizeof(nv[0].type_name), "int");
        snprintf(nv[0].raw_val, sizeof(nv[0].raw_val), "1");
        nv[0].val_kind   = BRED_DBG_VAL_INT;
        nv[0].scalar.i64 = 1;
        bred_dbg_format_var(&nv[0]);

        snprintf(nv[1].name, sizeof(nv[1].name), "label");
        snprintf(nv[1].type_name, sizeof(nv[1].type_name), "const char *");
        snprintf(nv[1].raw_val, sizeof(nv[1].raw_val), "\"bred-mock\"");
        nv[1].val_kind = BRED_DBG_VAL_STRING;
        bred_dbg_format_var(&nv[1]);
    } else {
        snprintf(nv[0].name, sizeof(nv[0].name), "counter");
        snprintf(nv[0].type_name, sizeof(nv[0].type_name), "int");
        snprintf(nv[0].raw_val, sizeof(nv[0].raw_val), "%d", mc->counter);
        nv[0].val_kind   = BRED_DBG_VAL_INT;
        nv[0].scalar.i64 = mc->counter;
        bred_dbg_format_var(&nv[0]);

        snprintf(nv[1].name, sizeof(nv[1].name), "vx");
        snprintf(nv[1].type_name, sizeof(nv[1].type_name), "double");
        snprintf(nv[1].raw_val, sizeof(nv[1].raw_val), "%.2f", mc->velocity_x);
        nv[1].val_kind   = BRED_DBG_VAL_FLOAT;
        nv[1].scalar.f64 = mc->velocity_x;
        bred_dbg_format_var(&nv[1]);

        snprintf(nv[2].name, sizeof(nv[2].name), "vy");
        snprintf(nv[2].type_name, sizeof(nv[2].type_name), "double");
        snprintf(nv[2].raw_val, sizeof(nv[2].raw_val), "%.2f", mc->velocity_y);
        nv[2].val_kind   = BRED_DBG_VAL_FLOAT;
        nv[2].scalar.f64 = mc->velocity_y;
        bred_dbg_format_var(&nv[2]);

        snprintf(nv[3].name, sizeof(nv[3].name), "pos");
        snprintf(nv[3].type_name, sizeof(nv[3].type_name), "struct Vec2");
        snprintf(nv[3].raw_val, sizeof(nv[3].raw_val), "{x=%.1f, y=%.1f}", mc->velocity_x, mc->velocity_y);
        nv[3].val_kind     = BRED_DBG_VAL_STRUCT;
        nv[3].var_ref      = 500u;
        nv[3].has_children = true;
        bred_dbg_format_var(&nv[3]);

        snprintf(nv[4].name, sizeof(nv[4].name), "do");
        snprintf(nv[4].type_name, sizeof(nv[4].type_name), "int");
        snprintf(nv[4].raw_val, sizeof(nv[4].raw_val), "99");
        nv[4].val_kind   = BRED_DBG_VAL_INT;
        nv[4].scalar.i64 = 99;
        bred_dbg_format_var(&nv[4]);
    }
    bred_dbg_record_prev_locals(old, oc, nv, nc);
    bred_dbg_vars_free(old, oc);
    dbg->locals      = nv;
    dbg->local_count = nc;
    dbg->local_cap   = nc;
    return true;
}

static bool mock_expand_var(BredDbgBackend* be, BredDbgState* dbg, BredDbgVar* var) {
    BredDbgMockCtx* mc = be->ctx;
    (void)dbg;
    if (!var || var->var_ref != 500u)
        return false;
    bred_dbg_var_free_children(var);
    var->children = calloc(2u, sizeof(BredDbgVar));
    if (!var->children)
        return false;
    var->child_count = 2u;
    var->child_cap   = 2u;
    snprintf(var->children[0].name, sizeof(var->children[0].name), "x");
    snprintf(var->children[0].type_name, sizeof(var->children[0].type_name), "double");
    snprintf(var->children[0].raw_val, sizeof(var->children[0].raw_val), "%.2f", mc->velocity_x);
    var->children[0].val_kind   = BRED_DBG_VAL_FLOAT;
    var->children[0].scalar.f64 = mc->velocity_x;
    bred_dbg_format_var(&var->children[0]);

    snprintf(var->children[1].name, sizeof(var->children[1].name), "y");
    snprintf(var->children[1].type_name, sizeof(var->children[1].type_name), "double");
    snprintf(var->children[1].raw_val, sizeof(var->children[1].raw_val), "%.2f", mc->velocity_y);
    var->children[1].val_kind   = BRED_DBG_VAL_FLOAT;
    var->children[1].scalar.f64 = mc->velocity_y;
    bred_dbg_format_var(&var->children[1]);
    return true;
}

static bool mock_eval(BredDbgBackend* be,
                      BredDbgState*   dbg,
                      int64_t         frame_id,
                      const char*     expr,
                      char*           out_val,
                      size_t          val_cap,
                      char*           out_type,
                      size_t          type_cap,
                      char*           out_err,
                      size_t          err_cap) {
    BredDbgMockCtx* mc = be->ctx;
    (void)dbg;
    (void)frame_id;
    if (strcmp(expr, "counter") == 0) {
        snprintf(out_val, val_cap, "%d", mc->counter);
        snprintf(out_type, type_cap, "int");
        return true;
    }
    if (strcmp(expr, "vx") == 0) {
        snprintf(out_val, val_cap, "%.2f", mc->velocity_x);
        snprintf(out_type, type_cap, "double");
        return true;
    }
    if (strcmp(expr, "vy") == 0) {
        snprintf(out_val, val_cap, "%.2f", mc->velocity_y);
        snprintf(out_type, type_cap, "double");
        return true;
    }
    if (strcmp(expr, "counter * 2") == 0) {
        snprintf(out_val, val_cap, "%d", mc->counter * 2);
        snprintf(out_type, type_cap, "int");
        return true;
    }
    snprintf(out_err, err_cap, "unknown mock symbol: %.120s", expr);
    return false;
}

static bool
mock_read_mem(BredDbgBackend* be, BredDbgState* dbg, const char* addr_expr, size_t size, BredDbgMemView* out_view) {
    (void)be;
    (void)dbg;
    if (!out_view)
        return false;
    free(out_view->bytes);
    out_view->bytes = calloc(size, 1u);
    if (!out_view->bytes)
        return false;
    for (size_t i = 0; i < size; ++i) {
        out_view->bytes[i] = (uint8_t)('A' + (i % 26u));
    }
    snprintf(out_view->addr_expr, sizeof(out_view->addr_expr), "%.127s", addr_expr);
    out_view->base_addr = 0x100004000ULL;
    out_view->len       = size;
    out_view->valid     = true;
    return true;
}

static bool mock_regs(BredDbgBackend* be, BredDbgState* dbg) {
    BredDbgMockCtx*  mc  = be->ctx;
    BredDbgRegister* old = dbg->regs;
    size_t           oc  = dbg->reg_count;
    BredDbgRegister* nr  = calloc(2u, sizeof(BredDbgRegister));
    if (!nr)
        return false;
    snprintf(nr[0].name, sizeof(nr[0].name), "pc");
    snprintf(nr[0].value, sizeof(nr[0].value), "0x%llx", (unsigned long long)(0x100001000ULL + mc->step_count * 4ULL));
    snprintf(nr[1].name, sizeof(nr[1].name), "sp");
    snprintf(nr[1].value, sizeof(nr[1].value), "0x16fdfe800");
    bred_dbg_record_prev_regs(old, oc, nr, 2u);
    free(old);
    dbg->regs      = nr;
    dbg->reg_count = 2u;
    dbg->reg_cap   = 2u;
    return true;
}

static bool mock_disasm(BredDbgBackend* be, BredDbgState* dbg, uint64_t addr, size_t count) {
    (void)be;
    if (count == 0)
        count = 4u;
    free(dbg->disasm);
    dbg->disasm = calloc(count, sizeof(BredDbgDisasmLine));
    if (!dbg->disasm)
        return false;
    dbg->disasm_count = count;
    dbg->disasm_cap   = count;
    for (size_t i = 0; i < count; ++i) {
        dbg->disasm[i].addr  = addr + i * 4ULL;
        dbg->disasm[i].is_pc = (i == 0);
        snprintf(dbg->disasm[i].text, sizeof(dbg->disasm[i].text), "nop ; mock+%zu", i);
    }
    return true;
}

static bool mock_console(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    (void)be;
    if (dbg->host_editor) {
        char reply[BRED_PATH_CAP + 32u];
        snprintf(reply, sizeof(reply), "[mock] %s\n", cmd);
        bred_dbg_console_append(dbg->host_editor, reply, strlen(reply));
    }
    return true;
}

static void mock_destroy(BredDbgBackend* be) {
    if (!be)
        return;
    free(be->ctx);
    free(be);
}

static const BredDbgBackendVTable MOCK_VT = {
    .name              = "mock",
    .kind              = BRED_DBG_BACKEND_MOCK,
    .launch            = mock_launch,
    .attach            = mock_attach,
    .stop              = mock_stop,
    .restart           = nullptr,
    .poll              = nullptr,
    .cont              = mock_cont,
    .pause             = mock_pause,
    .step_over         = mock_step,
    .step_into         = mock_step,
    .step_out          = mock_step,
    .sync_breakpoints  = mock_sync_bps,
    .refresh_threads   = mock_threads,
    .refresh_stack     = mock_stack,
    .refresh_locals    = mock_locals,
    .expand_var        = mock_expand_var,
    .eval_expr         = mock_eval,
    .read_memory       = mock_read_mem,
    .refresh_registers = mock_regs,
    .refresh_disasm    = mock_disasm,
    .send_console      = mock_console,
    .destroy           = mock_destroy,
};

BredDbgBackend* bred_dbg_mock_backend_create(void) {
    BredDbgBackend* be = calloc(1u, sizeof(*be));
    BredDbgMockCtx* mc = calloc(1u, sizeof(*mc));
    if (!be || !mc) {
        free(be);
        free(mc);
        return nullptr;
    }
    be->vt  = &MOCK_VT;
    be->ctx = mc;
    return be;
}

void bred_dbg_use_mock_backend(BredEditor* ed) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return;
    if (dbg->backend && dbg->backend->vt && dbg->backend->vt->destroy) {
        dbg->backend->vt->destroy(dbg->backend);
    }
    dbg->backend             = bred_dbg_mock_backend_create();
    dbg->active_backend_kind = BRED_DBG_BACKEND_MOCK;
    snprintf(dbg->backend_label, sizeof(dbg->backend_label), "MOCK");
}
