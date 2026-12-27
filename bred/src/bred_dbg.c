#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg.h>
#include <bred/bred_dbg_adapter.h>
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
    case BRED_DBG_BACKEND_ADAPTER:
        return "adapter";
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

void bred_dbg_config_set_backend(BredDbgLaunchConfig* cfg, const char* name) {
    if (bred_dbg_backend_from_name(name, &cfg->backend) || !name || !name[0])
        return;
    cfg->backend = BRED_DBG_BACKEND_ADAPTER;
    snprintf(cfg->adapter, sizeof(cfg->adapter), "%s", name);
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

void bred_dbg_var_cleanup(BredDbgVar* var) {
    if (!var)
        return;
    bred_dbg_var_free_children(var);
    if (var->host_scheme_val) {
        bred_dbg_scheme_free_host_val(var->host_scheme_val);
        var->host_scheme_val = nullptr;
        var->is_host_scheme  = false;
    }
}

void bred_dbg_var_free_children(BredDbgVar* var) {
    if (!var || !var->children)
        return;
    for (size_t i = 0; i < var->child_count; ++i) {
        bred_dbg_var_cleanup(&var->children[i]);
    }
    free(var->children);
    var->children        = nullptr;
    var->child_count     = 0;
    var->child_cap       = 0;
    var->children_loaded = false;
    var->has_more_pages  = false;
}

void bred_dbg_vars_free(BredDbgVar* vars, size_t count) {
    if (!vars)
        return;
    for (size_t i = 0; i < count; ++i) {
        bred_dbg_var_cleanup(&vars[i]);
    }
    free(vars);
}

size_t bred_dbg_parse_array_type_len(const char* type_name) {
    if (!type_name)
        return 0u;
    const char* lb = strchr(type_name, '[');
    if (!lb)
        return 0u;
    const char* p = lb + 1;
    while (isspace((unsigned char)*p))
        p++;
    if (!isdigit((unsigned char)*p))
        return 0u;
    char*              end = nullptr;
    unsigned long long n   = strtoull(p, &end, 10);
    if (!end || end == p)
        return 0u;
    while (isspace((unsigned char)*end))
        end++;
    if (*end != ']')
        return 0u;
    return (size_t)n;
}

static void bred_dbg_normalize_type_name(const char* raw, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!raw || !raw[0])
        return;
    const char* s = raw;
    while (isspace((unsigned char)*s))
        s++;
    for (;;) {
        if (strncmp(s, "const ", 6u) == 0)
            s += 6;
        else if (strncmp(s, "volatile ", 9u) == 0)
            s += 9;
        else if (strncmp(s, "struct ", 7u) == 0)
            s += 7;
        else if (strncmp(s, "union ", 6u) == 0)
            s += 6;
        else if (strncmp(s, "class ", 6u) == 0)
            s += 6;
        else
            break;
        while (isspace((unsigned char)*s))
            s++;
    }
    size_t len = strlen(s);
    while (len > 0u && (isspace((unsigned char)s[len - 1u]) || s[len - 1u] == '*' || s[len - 1u] == '&'))
        len--;
    if (len >= cap)
        len = cap - 1u;
    memcpy(out, s, len);
    out[len] = '\0';
}

static bool bred_dbg_is_void_ptr_type(const char* type_name) {
    if (!type_name)
        return false;
    char norm[BRED_DBG_SHORT_CAP];
    bred_dbg_normalize_type_name(type_name, norm, sizeof(norm));
    return strcmp(norm, "void") == 0 && strchr(type_name, '*') != nullptr;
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
        if (var->total_children == 0u)
            var->total_children = bred_dbg_parse_array_type_len(t);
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
                new_vars[i].fmt = old_vars[j].fmt;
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
        dbg->next_array_assoc_id  = 1u;
        dbg->array_page_size      = BRED_DBG_DEFAULT_PAGE_SIZE;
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
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        bred_dbg_var_cleanup(&dbg->watches[i].var);
    }
    free(dbg->watches);
    free(dbg->regs);
    free(dbg->mem.bytes);
    free(dbg->source_maps);
    free(dbg->var_ui);
    free(dbg->array_assocs);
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
    bred_dbg_adapters_free(dbg);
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
    if (kind == BRED_DBG_BACKEND_ADAPTER && !bred_dbg_adapter_available(dbg, cfg->adapter)) {
        char msg[BRED_DBG_ADAPTER_CAP + 64u];
        snprintf(msg, sizeof(msg), "No debug adapter named %s is registered; using auto", cfg->adapter);
        bred_editor_log(dbg->host_editor, msg);
        kind = BRED_DBG_BACKEND_AUTO;
    }
    if (kind == BRED_DBG_BACKEND_AUTO && bred_dbg_is_scheme_program(cfg->program)) {
        kind = BRED_DBG_BACKEND_SCHEME;
    } else if (kind != BRED_DBG_BACKEND_ADAPTER && !cfg->backend_exe[0]) {
        kind = bred_dbg_select_backend(kind, exe, sizeof(exe));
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
    if (kind == BRED_DBG_BACKEND_GDB_MI || kind == BRED_DBG_BACKEND_ADAPTER) {
        const char* name         = kind == BRED_DBG_BACKEND_GDB_MI ? "gdb-mi" : cfg->adapter;
        dbg->backend             = bred_dbg_adapter_backend_create(dbg, name, kind, exe);
        dbg->active_backend_kind = kind;
        if (!dbg->backend)
            bred_dbg_set_state(dbg, BRED_DBG_ERROR, BRED_DBG_STOP_NONE);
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

/* ── Persistent Var UI State, Pagination & Dynamic Array Pairing ──────── */

enum {
    BRED_DBG_VAR_UI_CAP        = 512,
    BRED_DBG_RESTORE_BUDGET    = 64,
    BRED_DBG_RESTORE_MAX_DEPTH = 6,
};

static const char* bred_dbg_active_func_name(const BredDbgState* dbg) {
    if (dbg && dbg->frame_count > 0 && dbg->active_frame_idx < dbg->frame_count &&
        dbg->frames[dbg->active_frame_idx].func[0]) {
        return dbg->frames[dbg->active_frame_idx].func;
    }
    return "<top>";
}

static void bred_dbg_local_prefix(const BredDbgState* dbg, char* out, size_t cap) {
    snprintf(out, cap, "local:%.120s:", bred_dbg_active_func_name(dbg));
}

static BredDbgVarUiEntry* bred_dbg_var_ui_find(BredDbgState* dbg, const char* path) {
    if (!dbg || !path || !path[0])
        return nullptr;
    for (size_t i = 0; i < dbg->var_ui_count; ++i) {
        if (strcmp(dbg->var_ui[i].path, path) == 0)
            return &dbg->var_ui[i];
    }
    return nullptr;
}

static BredDbgVarUiEntry* bred_dbg_var_ui_upsert(BredDbgState* dbg, const char* path) {
    if (!dbg || !path || !path[0])
        return nullptr;
    BredDbgVarUiEntry* ex = bred_dbg_var_ui_find(dbg, path);
    if (ex)
        return ex;
    if (dbg->var_ui_count >= BRED_DBG_VAR_UI_CAP) {
        size_t victim = 0u;
        for (size_t i = 0; i < dbg->var_ui_count; ++i) {
            if (!dbg->var_ui[i].expanded) {
                victim = i;
                break;
            }
        }
        memset(&dbg->var_ui[victim], 0, sizeof(dbg->var_ui[victim]));
        snprintf(dbg->var_ui[victim].path, sizeof(dbg->var_ui[victim].path), "%.255s", path);
        return &dbg->var_ui[victim];
    }
    if (dbg->var_ui_count == dbg->var_ui_cap) {
        size_t next = dbg->var_ui_cap ? dbg->var_ui_cap * 2u : 32u;
        if (next > BRED_DBG_VAR_UI_CAP)
            next = BRED_DBG_VAR_UI_CAP;
        BredDbgVarUiEntry* grown = realloc(dbg->var_ui, next * sizeof(*grown));
        if (!grown)
            return nullptr;
        dbg->var_ui     = grown;
        dbg->var_ui_cap = next;
    }
    BredDbgVarUiEntry* e = &dbg->var_ui[dbg->var_ui_count++];
    memset(e, 0, sizeof(*e));
    snprintf(e->path, sizeof(e->path), "%.255s", path);
    return e;
}

static void bred_dbg_var_ui_prune_prefix(BredDbgState* dbg, const char* prefix) {
    if (!dbg || !prefix || !prefix[0])
        return;
    size_t plen = strlen(prefix);
    size_t w    = 0u;
    for (size_t i = 0; i < dbg->var_ui_count; ++i) {
        const char* p     = dbg->var_ui[i].path;
        bool        match = (strcmp(p, prefix) == 0) || (strncmp(p, prefix, plen) == 0 && p[plen] == '/');
        if (match)
            continue;
        if (w != i)
            dbg->var_ui[w] = dbg->var_ui[i];
        w++;
    }
    dbg->var_ui_count = w;
}

size_t bred_dbg_page_size(const BredDbgState* dbg) {
    if (!dbg || dbg->array_page_size == 0u)
        return BRED_DBG_DEFAULT_PAGE_SIZE;
    return dbg->array_page_size;
}

static void bred_dbg_reapply_all_vars(BredEditor* ed) {
    if (!ed || !ed->dbg || ed->dbg->state != BRED_DBG_STOPPED)
        return;
    BredDbgState* dbg = ed->dbg;
    char          prefix[BRED_DBG_VALUE_CAP];
    bred_dbg_local_prefix(dbg, prefix, sizeof(prefix));
    size_t budget = BRED_DBG_RESTORE_BUDGET;
    bred_dbg_restore_vars_state(ed, dbg->locals, dbg->local_count, nullptr, prefix, 0, &budget);
    bred_dbg_refresh_watches(ed);
}

static void bred_dbg_invalidate_var_children(BredDbgVar* vars, size_t count) {
    if (!vars)
        return;
    for (size_t i = 0; i < count; ++i) {
        vars[i].page_size = 0u;
        bred_dbg_var_free_children(&vars[i]);
    }
}

void bred_dbg_set_page_size(BredEditor* ed, size_t page_size) {
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return;
    if (page_size < 4u)
        page_size = 4u;
    if (page_size > 256u)
        page_size = 256u;
    dbg->array_page_size = page_size;
    bred_dbg_invalidate_var_children(dbg->locals, dbg->local_count);
    bred_dbg_reapply_all_vars(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Array page size set to %zu", page_size);
}

static BredDbgVar* bred_dbg_find_var_in_tree(BredDbgVar* vars, size_t count, const char* ui_path) {
    if (!vars || !ui_path || !ui_path[0])
        return nullptr;
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(vars[i].ui_path, ui_path) == 0)
            return &vars[i];
        if (vars[i].children && vars[i].child_count > 0u) {
            BredDbgVar* hit = bred_dbg_find_var_in_tree(vars[i].children, vars[i].child_count, ui_path);
            if (hit)
                return hit;
        }
    }
    return nullptr;
}

BredDbgVar* bred_dbg_find_var_by_path(BredDbgState* dbg, const char* ui_path) {
    if (!dbg || !ui_path || !ui_path[0])
        return nullptr;
    BredDbgVar* hit = bred_dbg_find_var_in_tree(dbg->locals, dbg->local_count, ui_path);
    if (hit)
        return hit;
    for (size_t i = 0; i < dbg->watch_count; ++i) {
        hit = bred_dbg_find_var_in_tree(&dbg->watches[i].var, 1u, ui_path);
        if (hit)
            return hit;
    }
    return nullptr;
}

static bool bred_dbg_resolve_assoc_len(BredEditor*              ed,
                                       const BredDbgArrayAssoc* assoc,
                                       const BredDbgVar*        parent,
                                       const BredDbgVar*        siblings,
                                       size_t                   sibling_count,
                                       int64_t*                 out_len) {
    *out_len = 0;
    if (!ed || !ed->dbg || !assoc || !assoc->len_name[0])
        return false;
    BredDbgState* dbg = ed->dbg;
    /* Fast path: scan sibling fields / locals first with zero debugger roundtrip. */
    for (size_t i = 0; i < sibling_count; ++i) {
        if ((strcmp(siblings[i].name, assoc->len_name) == 0 ||
             (assoc->kind == BRED_DBG_ARRAY_ASSOC_EXPR && siblings[i].eval_expr[0] &&
              strcmp(siblings[i].eval_expr, assoc->len_name) == 0)) &&
            (siblings[i].val_kind == BRED_DBG_VAL_INT || siblings[i].val_kind == BRED_DBG_VAL_UINT)) {
            *out_len =
                (siblings[i].val_kind == BRED_DBG_VAL_UINT) ? (int64_t)siblings[i].scalar.u64 : siblings[i].scalar.i64;
            return true;
        }
    }
    if (assoc->kind == BRED_DBG_ARRAY_ASSOC_EXPR) {
        for (size_t i = 0; i < dbg->local_count; ++i) {
            const BredDbgVar* lv = &dbg->locals[i];
            if ((strcmp(lv->name, assoc->len_name) == 0 ||
                 (lv->eval_expr[0] && strcmp(lv->eval_expr, assoc->len_name) == 0)) &&
                (lv->val_kind == BRED_DBG_VAL_INT || lv->val_kind == BRED_DBG_VAL_UINT)) {
                *out_len = (lv->val_kind == BRED_DBG_VAL_UINT) ? (int64_t)lv->scalar.u64 : lv->scalar.i64;
                return true;
            }
        }
    }
    /* Fallback: evaluate expression directly in the active frame. */
    char expr[BRED_DBG_VALUE_CAP + BRED_DBG_SHORT_CAP + 8u];
    if (assoc->kind == BRED_DBG_ARRAY_ASSOC_TYPE && parent && parent->eval_expr[0]) {
        const char* sep = (parent->val_kind == BRED_DBG_VAL_POINTER) ? "->" : ".";
        snprintf(expr, sizeof(expr), "(%.180s)%s%.120s", parent->eval_expr, sep, assoc->len_name);
    } else {
        snprintf(expr, sizeof(expr), "%.255s", assoc->len_name);
    }
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    char err[BRED_DBG_MSG_CAP]    = {0};
    if (!bred_dbg_eval_native(ed, expr, val, sizeof(val), type, sizeof(type), err, sizeof(err)))
        return false;
    int64_t  iv   = 0;
    uint64_t uv   = 0;
    bool     is_u = false;
    if (!bred_dbg_is_int_string(val, &iv, &uv, &is_u))
        return false;
    *out_len = is_u ? (int64_t)uv : iv;
    return true;
}

static void bred_dbg_apply_array_assoc(
    BredEditor* ed, BredDbgVar* var, const BredDbgVar* parent, const BredDbgVar* siblings, size_t sibling_count) {
    if (!ed || !ed->dbg || !var)
        return;
    bool     was_dyn      = var->is_dyn_array;
    uint32_t old_assoc    = var->dyn_assoc_id;
    size_t   old_total    = var->total_children;
    var->is_dyn_array     = false;
    var->dyn_assoc_id     = 0u;
    var->dyn_len_label[0] = '\0';
    if (var->val_kind != BRED_DBG_VAL_POINTER)
        return;
    BredDbgState*            dbg         = ed->dbg;
    const char*              active_func = bred_dbg_active_func_name(dbg);
    char                     parent_norm[BRED_DBG_SHORT_CAP];
    const BredDbgArrayAssoc* matched = nullptr;
    parent_norm[0]                   = '\0';
    if (parent && parent->type_name[0])
        bred_dbg_normalize_type_name(parent->type_name, parent_norm, sizeof(parent_norm));

    for (size_t i = dbg->array_assoc_count; i > 0u; --i) {
        const BredDbgArrayAssoc* a = &dbg->array_assocs[i - 1u];
        if (a->kind == BRED_DBG_ARRAY_ASSOC_TYPE) {
            if (parent_norm[0] && strcmp(parent_norm, a->parent_type) == 0 && strcmp(var->name, a->ptr_name) == 0) {
                matched = a;
                break;
            }
        } else {
            bool ptr_match =
                (var->eval_expr[0] && strcmp(var->eval_expr, a->ptr_name) == 0) || strcmp(var->name, a->ptr_name) == 0;
            bool scope_match = (a->scope_func[0] == '\0' || strcmp(active_func, a->scope_func) == 0);
            if (ptr_match && scope_match) {
                matched = a;
                break;
            }
        }
    }
    if (!matched) {
        if (was_dyn) {
            var->total_children = 0u;
            var->page_offset    = 0u;
            var->expanded       = false;
            bred_dbg_var_free_children(var);
            bred_dbg_format_var(var);
            if (var->fmt == BRED_DBG_FMT_AUTO)
                bred_dbg_daybreak_format_var(ed, var);
        }
        var->has_children = true;
        return;
    }

    var->is_dyn_array = true;
    var->dyn_assoc_id = matched->id;
    snprintf(var->dyn_len_label, sizeof(var->dyn_len_label), "%.120s", matched->len_name);

    int64_t len = 0;
    if (!bred_dbg_resolve_assoc_len(ed, matched, parent, siblings, sibling_count, &len) || len < 0) {
        var->total_children = 0u;
        var->has_children   = false;
        bred_dbg_var_free_children(var);
        bred_dbg_format_var(var);
        if (var->fmt == BRED_DBG_FMT_AUTO)
            bred_dbg_daybreak_format_var(ed, var);
        return;
    }
    var->total_children = (size_t)len;
    if (!was_dyn || old_assoc != matched->id || old_total != var->total_children) {
        bred_dbg_var_free_children(var);
    }
    bred_dbg_format_var(var);
    if (var->fmt == BRED_DBG_FMT_AUTO)
        bred_dbg_daybreak_format_var(ed, var);
    if (var->scalar.addr == 0u) {
        var->has_children = false;
        if (var->fmt == BRED_DBG_FMT_AUTO) {
            snprintf(var->display_val, sizeof(var->display_val), "NULL [len=%" PRId64 "]", len);
        }
        return;
    }
    var->has_children = (len > 0);
    if (var->fmt == BRED_DBG_FMT_AUTO) {
        char base[BRED_DBG_VALUE_CAP];
        snprintf(base, sizeof(base), "%s", var->display_val[0] ? var->display_val : var->raw_val);
        snprintf(var->display_val, sizeof(var->display_val), "%.200s [len=%" PRId64 "]", base, len);
    }
}

static bool bred_dbg_expand_dyn_array(BredEditor* ed, BredDbgVar* var) {
    if (!ed || !ed->dbg || !var || !var->is_dyn_array)
        return false;
    BredDbgState* dbg   = ed->dbg;
    size_t        psize = var->page_size ? var->page_size : bred_dbg_page_size(dbg);
    if (psize == 0u)
        psize = BRED_DBG_DEFAULT_PAGE_SIZE;
    if (var->total_children == 0u || var->scalar.addr == 0u) {
        bred_dbg_var_free_children(var);
        var->page_size      = psize;
        var->has_more_pages = false;
        return false;
    }
    size_t start = var->page_offset;
    if (start >= var->total_children) {
        start            = ((var->total_children - 1u) / psize) * psize;
        var->page_offset = start;
    }
    size_t end = start + psize;
    if (end > var->total_children)
        end = var->total_children;
    size_t      n           = end - start;
    const char* ptr_expr    = var->eval_expr[0] ? var->eval_expr : var->name;
    bool        is_void_ptr = bred_dbg_is_void_ptr_type(var->type_name);
    BredDbgVar* children    = calloc(n, sizeof(BredDbgVar));
    if (!children)
        return false;
    size_t count = 0u;
    for (size_t k = 0; k < n; ++k) {
        size_t idx = start + k;
        char   elem_expr[BRED_DBG_VALUE_CAP + 48u];
        if (is_void_ptr)
            snprintf(elem_expr, sizeof(elem_expr), "((const unsigned char *)(%.180s))[%zu]", ptr_expr, idx);
        else
            snprintf(elem_expr, sizeof(elem_expr), "(%.180s)[%zu]", ptr_expr, idx);
        char err[BRED_DBG_MSG_CAP] = {0};
        if (!bred_dbg_eval_var_native(ed, elem_expr, &children[k], err, sizeof(err))) {
            if (k == 0u) {
                memset(&children[0], 0, sizeof(children[0]));
                snprintf(children[0].name, sizeof(children[0].name), "[error]");
                snprintf(children[0].raw_val, sizeof(children[0].raw_val), "%.220s", err[0] ? err : "eval failed");
                snprintf(children[0].display_val, sizeof(children[0].display_val), "%s", children[0].raw_val);
                count = 1u;
            }
            break;
        }
        snprintf(children[k].name, sizeof(children[k].name), "[%zu]", idx);
        snprintf(children[k].eval_expr, sizeof(children[k].eval_expr), "%.255s", elem_expr);
        bred_dbg_daybreak_format_var(ed, &children[k]);
        count++;
    }
    bred_dbg_var_free_children(var);
    var->children       = children;
    var->child_count    = count;
    var->child_cap      = n;
    var->page_size      = psize;
    var->has_more_pages = (start + count < var->total_children);
    return count > 0u;
}

static bool bred_dbg_expand_var_internal(BredEditor* ed, BredDbgVar* var, bool record_ui) {
    if (!ed || !ed->dbg || !var || !var->has_children)
        return false;
    if (var->children_loaded)
        return true;
    if (var->page_size == 0u)
        var->page_size = bred_dbg_page_size(ed->dbg);
    bool ok = false;
    if (var->is_dyn_array) {
        ok = bred_dbg_expand_dyn_array(ed, var);
    } else if (var->is_host_scheme) {
        ok = bred_dbg_scheme_expand_var(ed, var);
    } else if (ed->dbg->backend && ed->dbg->backend->vt && ed->dbg->backend->vt->expand_var) {
        ok = ed->dbg->backend->vt->expand_var(ed->dbg->backend, ed->dbg, var);
    }
    if (ok) {
        var->children_loaded = true;
        var->expanded        = true;
        if (record_ui && var->ui_path[0]) {
            BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(ed->dbg, var->ui_path);
            if (e) {
                e->expanded    = true;
                e->fmt         = var->fmt;
                e->page_offset = var->page_offset;
            }
        }
    }
    return ok;
}

void bred_dbg_restore_vars_state(BredEditor*       ed,
                                 BredDbgVar*       vars,
                                 size_t            count,
                                 const BredDbgVar* parent,
                                 const char*       parent_path,
                                 int               depth,
                                 size_t*           expand_budget) {
    if (!ed || !ed->dbg || !vars || depth > BRED_DBG_RESTORE_MAX_DEPTH)
        return;
    BredDbgState* dbg       = ed->dbg;
    size_t        local_bud = BRED_DBG_RESTORE_BUDGET;
    if (!expand_budget)
        expand_budget = &local_bud;
    size_t psize = bred_dbg_page_size(dbg);

    for (size_t i = 0; i < count; ++i) {
        BredDbgVar* v = &vars[i];
        if (parent_path && parent_path[0]) {
            size_t plen = strlen(parent_path);
            if (parent_path[plen - 1u] == ':')
                snprintf(v->ui_path, sizeof(v->ui_path), "%.140s%.110s", parent_path, v->name);
            else
                snprintf(v->ui_path, sizeof(v->ui_path), "%.140s/%.110s", parent_path, v->name);
        }

        BredDbgVarUiEntry* e = bred_dbg_var_ui_find(dbg, v->ui_path);
        if (e) {
            if (v->fmt != e->fmt) {
                v->fmt = e->fmt;
                bred_dbg_format_var(v);
                if (v->fmt == BRED_DBG_FMT_AUTO)
                    bred_dbg_daybreak_format_var(ed, v);
            }
            if (e->has_last_raw_val && strcmp(e->last_raw_val, v->raw_val) != 0)
                v->changed = true;
            snprintf(e->last_raw_val, sizeof(e->last_raw_val), "%.255s", v->raw_val);
            e->has_last_raw_val = true;
            v->page_offset      = e->page_offset;
        } else if (parent != nullptr && v->ui_path[0]) {
            BredDbgVarUiEntry* ne = bred_dbg_var_ui_upsert(dbg, v->ui_path);
            if (ne) {
                ne->fmt              = v->fmt;
                ne->page_offset      = v->page_offset;
                ne->has_last_raw_val = true;
                snprintf(ne->last_raw_val, sizeof(ne->last_raw_val), "%.255s", v->raw_val);
            }
        }

        bred_dbg_apply_array_assoc(ed, v, parent, vars, count);

        size_t eff_psize = v->page_size ? v->page_size : psize;
        if (v->total_children > 0u && v->page_offset >= v->total_children) {
            v->page_offset = ((v->total_children - 1u) / eff_psize) * eff_psize;
        }
        v->page_size = eff_psize;

        if (e && e->expanded && v->has_children && *expand_budget > 0u) {
            if (v->val_kind == BRED_DBG_VAL_POINTER && !v->is_dyn_array && v->scalar.addr == 0u) {
                v->expanded = false;
                continue;
            }
            (*expand_budget)--;
            if (bred_dbg_expand_var_internal(ed, v, false) && v->children_loaded && v->child_count > 0u) {
                bred_dbg_restore_vars_state(ed, v->children, v->child_count, v, v->ui_path, depth + 1, expand_budget);
            }
        }
    }
}

uint32_t bred_dbg_pair_array_expr(BredEditor* ed, const char* ptr_expr, const char* len_expr, const char* scope_func) {
    if (!ed || !ptr_expr || !ptr_expr[0] || !len_expr || !len_expr[0])
        return 0u;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return 0u;
    const char* sc = scope_func ? scope_func : "";
    for (size_t i = 0; i < dbg->array_assoc_count; ++i) {
        BredDbgArrayAssoc* a = &dbg->array_assocs[i];
        if (a->kind == BRED_DBG_ARRAY_ASSOC_EXPR && strcmp(a->ptr_name, ptr_expr) == 0 &&
            strcmp(a->scope_func, sc) == 0) {
            snprintf(a->len_name, sizeof(a->len_name), "%.255s", len_expr);
            bred_dbg_reapply_all_vars(ed);
            return a->id;
        }
    }
    if (dbg->array_assoc_count == dbg->array_assoc_cap) {
        size_t             next  = dbg->array_assoc_cap ? dbg->array_assoc_cap * 2u : 8u;
        BredDbgArrayAssoc* grown = realloc(dbg->array_assocs, next * sizeof(*grown));
        if (!grown)
            return 0u;
        dbg->array_assocs    = grown;
        dbg->array_assoc_cap = next;
    }
    BredDbgArrayAssoc a = {.id = dbg->next_array_assoc_id++, .kind = BRED_DBG_ARRAY_ASSOC_EXPR};
    snprintf(a.ptr_name, sizeof(a.ptr_name), "%.255s", ptr_expr);
    snprintf(a.len_name, sizeof(a.len_name), "%.255s", len_expr);
    snprintf(a.scope_func, sizeof(a.scope_func), "%.127s", sc);
    dbg->array_assocs[dbg->array_assoc_count++] = a;
    bred_dbg_reapply_all_vars(ed);
    return a.id;
}

uint32_t
bred_dbg_pair_array_fields(BredEditor* ed, const char* parent_type, const char* ptr_field, const char* len_field) {
    if (!ed || !parent_type || !parent_type[0] || !ptr_field || !ptr_field[0] || !len_field || !len_field[0])
        return 0u;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return 0u;
    char norm[BRED_DBG_SHORT_CAP];
    bred_dbg_normalize_type_name(parent_type, norm, sizeof(norm));
    if (!norm[0])
        return 0u;
    for (size_t i = 0; i < dbg->array_assoc_count; ++i) {
        BredDbgArrayAssoc* a = &dbg->array_assocs[i];
        if (a->kind == BRED_DBG_ARRAY_ASSOC_TYPE && strcmp(a->parent_type, norm) == 0 &&
            strcmp(a->ptr_name, ptr_field) == 0) {
            snprintf(a->len_name, sizeof(a->len_name), "%.255s", len_field);
            bred_dbg_reapply_all_vars(ed);
            return a->id;
        }
    }
    if (dbg->array_assoc_count == dbg->array_assoc_cap) {
        size_t             next  = dbg->array_assoc_cap ? dbg->array_assoc_cap * 2u : 8u;
        BredDbgArrayAssoc* grown = realloc(dbg->array_assocs, next * sizeof(*grown));
        if (!grown)
            return 0u;
        dbg->array_assocs    = grown;
        dbg->array_assoc_cap = next;
    }
    BredDbgArrayAssoc a = {.id = dbg->next_array_assoc_id++, .kind = BRED_DBG_ARRAY_ASSOC_TYPE};
    snprintf(a.parent_type, sizeof(a.parent_type), "%.127s", norm);
    snprintf(a.ptr_name, sizeof(a.ptr_name), "%.255s", ptr_field);
    snprintf(a.len_name, sizeof(a.len_name), "%.255s", len_field);
    dbg->array_assocs[dbg->array_assoc_count++] = a;
    bred_dbg_reapply_all_vars(ed);
    return a.id;
}

bool bred_dbg_unpair_array(BredEditor* ed, uint32_t assoc_id) {
    if (!ed || !ed->dbg || assoc_id == 0u)
        return false;
    BredDbgState* dbg = ed->dbg;
    for (size_t i = 0; i < dbg->array_assoc_count; ++i) {
        if (dbg->array_assocs[i].id == assoc_id) {
            if (i + 1u < dbg->array_assoc_count) {
                memmove(&dbg->array_assocs[i],
                        &dbg->array_assocs[i + 1u],
                        (dbg->array_assoc_count - i - 1u) * sizeof(dbg->array_assocs[0]));
            }
            dbg->array_assoc_count--;
            bred_dbg_reapply_all_vars(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Removed dynamic array association #%u", assoc_id);
            return true;
        }
    }
    return false;
}

bool bred_dbg_unpair_array_by_ptr(BredEditor* ed, const char* ptr_name) {
    if (!ed || !ed->dbg || !ptr_name || !ptr_name[0])
        return false;
    BredDbgState* dbg     = ed->dbg;
    bool          removed = false;
    size_t        w       = 0u;
    for (size_t i = 0; i < dbg->array_assoc_count; ++i) {
        if (strcmp(dbg->array_assocs[i].ptr_name, ptr_name) == 0) {
            removed = true;
            continue;
        }
        if (w != i)
            dbg->array_assocs[w] = dbg->array_assocs[i];
        w++;
    }
    dbg->array_assoc_count = w;
    if (removed) {
        bred_dbg_reapply_all_vars(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Removed dynamic array association for %.120s", ptr_name);
    }
    return removed;
}

void bred_dbg_clear_array_pairs(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    ed->dbg->array_assoc_count = 0u;
    bred_dbg_reapply_all_vars(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Cleared all dynamic array associations");
}

void bred_dbg_pair_select_cancel(BredEditor* ed) {
    if (!ed || !ed->dbg)
        return;
    BredDbgState* dbg            = ed->dbg;
    dbg->pair_select_active      = false;
    dbg->pair_has_ptr            = false;
    dbg->pair_has_len            = false;
    dbg->pair_ptr_expr[0]        = '\0';
    dbg->pair_ptr_name[0]        = '\0';
    dbg->pair_ptr_ui_path[0]     = '\0';
    dbg->pair_ptr_parent_type[0] = '\0';
    dbg->pair_ptr_parent_path[0] = '\0';
    dbg->pair_len_expr[0]        = '\0';
    dbg->pair_len_name[0]        = '\0';
    dbg->pair_len_parent_type[0] = '\0';
    dbg->pair_len_parent_path[0] = '\0';
}

bool bred_dbg_pair_select_var(BredEditor* ed, const BredDbgVar* var, const BredDbgVar* parent) {
    if (!ed || !var)
        return false;
    BredDbgState* dbg = bred_dbg_ensure(ed);
    if (!dbg)
        return false;
    if (var->val_kind == BRED_DBG_VAL_POINTER) {
        dbg->pair_has_ptr = true;
        snprintf(
            dbg->pair_ptr_expr, sizeof(dbg->pair_ptr_expr), "%.255s", var->eval_expr[0] ? var->eval_expr : var->name);
        snprintf(dbg->pair_ptr_name, sizeof(dbg->pair_ptr_name), "%.127s", var->name);
        snprintf(dbg->pair_ptr_ui_path, sizeof(dbg->pair_ptr_ui_path), "%.255s", var->ui_path);
        if (parent && parent->type_name[0])
            bred_dbg_normalize_type_name(
                parent->type_name, dbg->pair_ptr_parent_type, sizeof(dbg->pair_ptr_parent_type));
        else
            dbg->pair_ptr_parent_type[0] = '\0';
        snprintf(
            dbg->pair_ptr_parent_path, sizeof(dbg->pair_ptr_parent_path), "%.255s", parent ? parent->ui_path : "");
    } else if (var->val_kind == BRED_DBG_VAL_INT || var->val_kind == BRED_DBG_VAL_UINT) {
        dbg->pair_has_len = true;
        snprintf(
            dbg->pair_len_expr, sizeof(dbg->pair_len_expr), "%.255s", var->eval_expr[0] ? var->eval_expr : var->name);
        snprintf(dbg->pair_len_name, sizeof(dbg->pair_len_name), "%.127s", var->name);
        if (parent && parent->type_name[0])
            bred_dbg_normalize_type_name(
                parent->type_name, dbg->pair_len_parent_type, sizeof(dbg->pair_len_parent_type));
        else
            dbg->pair_len_parent_type[0] = '\0';
        snprintf(
            dbg->pair_len_parent_path, sizeof(dbg->pair_len_parent_path), "%.255s", parent ? parent->ui_path : "");
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Select a pointer and an integer variable/field to pair as an array");
        return false;
    }

    dbg->pair_select_active = true;
    if (dbg->pair_has_ptr && dbg->pair_has_len) {
        char     target_path[BRED_DBG_VALUE_CAP];
        uint32_t id          = 0u;
        bool     same_struct = dbg->pair_ptr_parent_path[0] &&
                               strcmp(dbg->pair_ptr_parent_path, dbg->pair_len_parent_path) == 0 &&
                               dbg->pair_ptr_parent_type[0];
        if (same_struct) {
            if (dbg->pair_ptr_ui_path[0])
                snprintf(target_path, sizeof(target_path), "%.255s", dbg->pair_ptr_ui_path);
            else
                snprintf(
                    target_path, sizeof(target_path), "%.140s/%.110s", dbg->pair_ptr_parent_path, dbg->pair_ptr_name);
            char ptype[BRED_DBG_SHORT_CAP];
            char pname[BRED_DBG_SHORT_CAP];
            char lname[BRED_DBG_SHORT_CAP];
            snprintf(ptype, sizeof(ptype), "%s", dbg->pair_ptr_parent_type);
            snprintf(pname, sizeof(pname), "%s", dbg->pair_ptr_name);
            snprintf(lname, sizeof(lname), "%s", dbg->pair_len_name);
            bred_dbg_pair_select_cancel(ed);
            BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(dbg, target_path);
            if (e) {
                e->expanded    = true;
                e->page_offset = 0u;
            }
            id = bred_dbg_pair_array_fields(ed, ptype, pname, lname);
            snprintf(ed->echo, sizeof(ed->echo), "Paired %.64s.%.64s with %.64s (rule #%u)", ptype, pname, lname, id);
        } else {
            char pexpr[BRED_DBG_VALUE_CAP];
            char lexpr[BRED_DBG_VALUE_CAP];
            snprintf(pexpr, sizeof(pexpr), "%s", dbg->pair_ptr_expr);
            snprintf(lexpr, sizeof(lexpr), "%s", dbg->pair_len_expr);
            bool both_locals = (!dbg->pair_ptr_parent_path[0] && !dbg->pair_len_parent_path[0]);
            char scope[BRED_DBG_SHORT_CAP];
            snprintf(scope, sizeof(scope), "%s", both_locals ? bred_dbg_active_func_name(dbg) : "");
            if (dbg->pair_ptr_ui_path[0]) {
                snprintf(target_path, sizeof(target_path), "%.255s", dbg->pair_ptr_ui_path);
            } else {
                char pfx[BRED_DBG_VALUE_CAP];
                bred_dbg_local_prefix(dbg, pfx, sizeof(pfx));
                snprintf(target_path, sizeof(target_path), "%.140s%.110s", pfx, dbg->pair_ptr_name);
            }
            bred_dbg_pair_select_cancel(ed);
            BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(dbg, target_path);
            if (e) {
                e->expanded    = true;
                e->page_offset = 0u;
            }
            id = bred_dbg_pair_array_expr(ed, pexpr, lexpr, scope);
            snprintf(ed->echo, sizeof(ed->echo), "Paired %.100s with %.100s (rule #%u)", pexpr, lexpr, id);
        }
        return id != 0u;
    }

    if (dbg->pair_has_ptr) {
        snprintf(ed->echo, sizeof(ed->echo), "Pick integer length for %.120s (ESC to cancel)", dbg->pair_ptr_name);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Pick pointer for length %.120s (ESC to cancel)", dbg->pair_len_name);
    }
    return true;
}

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
    {
        char   prefix[BRED_DBG_VALUE_CAP];
        size_t budget = BRED_DBG_RESTORE_BUDGET;
        bred_dbg_local_prefix(dbg, prefix, sizeof(prefix));
        bred_dbg_restore_vars_state(ed, dbg->locals, dbg->local_count, nullptr, prefix, 0, &budget);
    }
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
    {
        char   prefix[BRED_DBG_VALUE_CAP];
        size_t budget = BRED_DBG_RESTORE_BUDGET;
        bred_dbg_local_prefix(dbg, prefix, sizeof(prefix));
        bred_dbg_restore_vars_state(ed, dbg->locals, dbg->local_count, nullptr, prefix, 0, &budget);
    }
    bred_dbg_refresh_watches(ed);
    bred_dbg_jump_to_active_frame(ed);
    return true;
}

bool bred_dbg_expand_var(struct BredEditor* ed, BredDbgVar* var) {
    if (!ed || !ed->dbg || !var || !var->has_children)
        return false;
    if (var->children_loaded)
        return true;
    bool ok = bred_dbg_expand_var_internal(ed, var, true);
    if (ok && var->child_count > 0u) {
        size_t budget = BRED_DBG_RESTORE_BUDGET;
        bred_dbg_restore_vars_state(ed, var->children, var->child_count, var, var->ui_path, 1, &budget);
    }
    return ok;
}

bool bred_dbg_toggle_var_expand(struct BredEditor* ed, BredDbgVar* var) {
    if (!var || !var->has_children)
        return false;
    if (var->expanded) {
        var->expanded = false;
        if (ed && ed->dbg && var->ui_path[0]) {
            BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(ed->dbg, var->ui_path);
            if (e) {
                e->expanded    = false;
                e->fmt         = var->fmt;
                e->page_offset = var->page_offset;
            }
        }
        return true;
    }
    if (!var->children_loaded)
        return bred_dbg_expand_var(ed, var);
    var->expanded = true;
    if (ed && ed->dbg && var->ui_path[0]) {
        BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(ed->dbg, var->ui_path);
        if (e) {
            e->expanded    = true;
            e->fmt         = var->fmt;
            e->page_offset = var->page_offset;
        }
    }
    return true;
}

bool bred_dbg_var_set_page(struct BredEditor* ed, BredDbgVar* var, size_t new_offset) {
    if (!ed || !ed->dbg || !var)
        return false;
    size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(ed->dbg);
    if (psize == 0u)
        psize = BRED_DBG_DEFAULT_PAGE_SIZE;
    if (var->total_children > 0u && new_offset >= var->total_children) {
        new_offset = ((var->total_children - 1u) / psize) * psize;
    }
    var->page_offset     = new_offset;
    var->page_size       = psize;
    var->children_loaded = false;
    if (var->ui_path[0]) {
        BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(ed->dbg, var->ui_path);
        if (e) {
            e->expanded    = true;
            e->fmt         = var->fmt;
            e->page_offset = new_offset;
        }
    }
    bool ok = bred_dbg_expand_var_internal(ed, var, false);
    if (ok && var->child_count > 0u) {
        size_t budget = BRED_DBG_RESTORE_BUDGET;
        bred_dbg_restore_vars_state(ed, var->children, var->child_count, var, var->ui_path, 1, &budget);
    }
    return ok;
}

bool bred_dbg_var_next_page(struct BredEditor* ed, BredDbgVar* var) {
    if (!ed || !ed->dbg || !var || !var->has_more_pages)
        return false;
    size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(ed->dbg);
    return bred_dbg_var_set_page(ed, var, var->page_offset + psize);
}

bool bred_dbg_var_prev_page(struct BredEditor* ed, BredDbgVar* var) {
    if (!ed || !ed->dbg || !var || var->page_offset == 0u)
        return false;
    size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(ed->dbg);
    size_t next  = (var->page_offset > psize) ? (var->page_offset - psize) : 0u;
    return bred_dbg_var_set_page(ed, var, next);
}

bool bred_dbg_var_cycle_format(struct BredEditor* ed, BredDbgVar* var) {
    if (!var)
        return false;
    var->fmt = bred_dbg_format_cycle(var->fmt);
    bred_dbg_format_var(var);
    if (var->fmt == BRED_DBG_FMT_AUTO && ed)
        bred_dbg_daybreak_format_var(ed, var);
    if (ed && ed->dbg && var->ui_path[0]) {
        BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(ed->dbg, var->ui_path);
        if (e)
            e->fmt = var->fmt;
    }
    return true;
}

bool bred_dbg_eval_var_native(BredEditor* ed, const char* expr, BredDbgVar* out_var, char* out_err, size_t err_cap) {
    if (out_err && err_cap > 0u)
        out_err[0] = '\0';
    if (!out_var)
        return false;
    memset(out_var, 0, sizeof(*out_var));
    if (!ed || !ed->dbg || !ed->dbg->backend || !ed->dbg->backend->vt || !expr || !expr[0]) {
        if (out_err && err_cap > 0u)
            snprintf(out_err, err_cap, "no active debugger backend");
        return false;
    }
    snprintf(out_var->name, sizeof(out_var->name), "%.127s", expr);
    snprintf(out_var->eval_expr, sizeof(out_var->eval_expr), "%.255s", expr);
    int64_t frame_id               = (ed->dbg->frame_count > 0 && ed->dbg->active_frame_idx < ed->dbg->frame_count)
                                         ? ed->dbg->frames[ed->dbg->active_frame_idx].id
                                         : 0;
    const BredDbgBackendVTable* vt = ed->dbg->backend->vt;
    if (vt->eval_var) {
        bool ok = vt->eval_var(ed->dbg->backend, ed->dbg, frame_id, expr, out_var, out_err, err_cap);
        if (ok) {
            if (!out_var->name[0])
                snprintf(out_var->name, sizeof(out_var->name), "%.127s", expr);
            if (!out_var->eval_expr[0])
                snprintf(out_var->eval_expr, sizeof(out_var->eval_expr), "%.255s", expr);
        }
        return ok;
    }
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    if (!bred_dbg_eval_native(ed, expr, val, sizeof(val), type, sizeof(type), out_err, err_cap))
        return false;
    snprintf(out_var->raw_val, sizeof(out_var->raw_val), "%s", val);
    snprintf(out_var->type_name, sizeof(out_var->type_name), "%s", type);
    bred_dbg_parse_value_meta(out_var);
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
            char pfx[64];
            snprintf(pfx, sizeof(pfx), "watch:%u", watch_id);
            bred_dbg_var_ui_prune_prefix(dbg, pfx);
            bred_dbg_var_cleanup(&dbg->watches[i].var);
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
            char pfx[64];
            snprintf(pfx, sizeof(pfx), "watch:%u", watch_id);
            bred_dbg_var_ui_prune_prefix(dbg, pfx);
            bred_dbg_var_cleanup(&dbg->watches[i].var);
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
            dbg->watches[i].fmt     = bred_dbg_format_cycle(dbg->watches[i].fmt);
            dbg->watches[i].var.fmt = dbg->watches[i].fmt;
            char pfx[64];
            snprintf(pfx, sizeof(pfx), "watch:%u", watch_id);
            BredDbgVarUiEntry* e = bred_dbg_var_ui_upsert(dbg, pfx);
            if (e)
                e->fmt = dbg->watches[i].fmt;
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
        bred_dbg_var_cleanup(&w->var);
        memset(&w->var, 0, sizeof(w->var));
        w->has_error    = false;
        w->error_msg[0] = '\0';
        w->changed      = false;
        snprintf(w->var.name, sizeof(w->var.name), "%.127s", w->expr);
        snprintf(w->var.eval_expr, sizeof(w->var.eval_expr), "%.255s", w->expr);
        snprintf(w->var.ui_path, sizeof(w->var.ui_path), "watch:%u", w->id);
        if (dbg->state != BRED_DBG_STOPPED) {
            snprintf(w->value, sizeof(w->value), "<unavailable>");
            snprintf(w->var.raw_val, sizeof(w->var.raw_val), "<unavailable>");
            snprintf(w->var.display_val, sizeof(w->var.display_val), "<unavailable>");
            continue;
        }
        char err[BRED_DBG_MSG_CAP] = {0};
        if (bred_dbg_eval_var_native(ed, w->expr, &w->var, err, sizeof(err))) {
            snprintf(w->var.name, sizeof(w->var.name), "%.127s", w->expr);
            snprintf(w->var.eval_expr, sizeof(w->var.eval_expr), "%.255s", w->expr);
            snprintf(w->var.ui_path, sizeof(w->var.ui_path), "watch:%u", w->id);
            w->var.fmt = w->fmt;
            bred_dbg_format_var(&w->var);
            if (w->var.fmt == BRED_DBG_FMT_AUTO)
                bred_dbg_daybreak_format_var(ed, &w->var);
            size_t budget = BRED_DBG_RESTORE_BUDGET;
            bred_dbg_restore_vars_state(ed, &w->var, 1u, nullptr, "", 0, &budget);
            w->fmt = w->var.fmt;
            snprintf(w->type_name, sizeof(w->type_name), "%s", w->var.type_name);
            snprintf(w->value, sizeof(w->value), "%s", w->var.display_val[0] ? w->var.display_val : w->var.raw_val);
            if (w->prev_value[0] && strcmp(w->prev_value, w->value) != 0)
                w->changed = true;
            w->var.changed = w->changed;
        } else {
            w->has_error = true;
            snprintf(w->error_msg, sizeof(w->error_msg), "%s", err[0] ? err : "eval error");
            snprintf(w->value, sizeof(w->value), "<error: %.120s>", w->error_msg);
            snprintf(w->var.raw_val, sizeof(w->var.raw_val), "%s", w->value);
            snprintf(w->var.display_val, sizeof(w->var.display_val), "%s", w->value);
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
    size_t          nc  = (frame_id == 101) ? 2u : 9u;
    BredDbgVar*     nv  = calloc(nc, sizeof(BredDbgVar));
    if (!nv)
        return false;
    if (frame_id == 101) {
        snprintf(nv[0].name, sizeof(nv[0].name), "argc");
        snprintf(nv[0].eval_expr, sizeof(nv[0].eval_expr), "argc");
        snprintf(nv[0].type_name, sizeof(nv[0].type_name), "int");
        snprintf(nv[0].raw_val, sizeof(nv[0].raw_val), "1");
        nv[0].val_kind   = BRED_DBG_VAL_INT;
        nv[0].scalar.i64 = 1;
        bred_dbg_format_var(&nv[0]);

        snprintf(nv[1].name, sizeof(nv[1].name), "label");
        snprintf(nv[1].eval_expr, sizeof(nv[1].eval_expr), "label");
        snprintf(nv[1].type_name, sizeof(nv[1].type_name), "const char *");
        snprintf(nv[1].raw_val, sizeof(nv[1].raw_val), "\"bred-mock\"");
        nv[1].val_kind = BRED_DBG_VAL_STRING;
        bred_dbg_format_var(&nv[1]);
    } else {
        snprintf(nv[0].name, sizeof(nv[0].name), "counter");
        snprintf(nv[0].eval_expr, sizeof(nv[0].eval_expr), "counter");
        snprintf(nv[0].type_name, sizeof(nv[0].type_name), "int");
        snprintf(nv[0].raw_val, sizeof(nv[0].raw_val), "%d", mc->counter);
        nv[0].val_kind   = BRED_DBG_VAL_INT;
        nv[0].scalar.i64 = mc->counter;
        bred_dbg_format_var(&nv[0]);

        snprintf(nv[1].name, sizeof(nv[1].name), "vx");
        snprintf(nv[1].eval_expr, sizeof(nv[1].eval_expr), "vx");
        snprintf(nv[1].type_name, sizeof(nv[1].type_name), "double");
        snprintf(nv[1].raw_val, sizeof(nv[1].raw_val), "%.2f", mc->velocity_x);
        nv[1].val_kind   = BRED_DBG_VAL_FLOAT;
        nv[1].scalar.f64 = mc->velocity_x;
        bred_dbg_format_var(&nv[1]);

        snprintf(nv[2].name, sizeof(nv[2].name), "vy");
        snprintf(nv[2].eval_expr, sizeof(nv[2].eval_expr), "vy");
        snprintf(nv[2].type_name, sizeof(nv[2].type_name), "double");
        snprintf(nv[2].raw_val, sizeof(nv[2].raw_val), "%.2f", mc->velocity_y);
        nv[2].val_kind   = BRED_DBG_VAL_FLOAT;
        nv[2].scalar.f64 = mc->velocity_y;
        bred_dbg_format_var(&nv[2]);

        snprintf(nv[3].name, sizeof(nv[3].name), "pos");
        snprintf(nv[3].eval_expr, sizeof(nv[3].eval_expr), "pos");
        snprintf(nv[3].type_name, sizeof(nv[3].type_name), "struct Vec2");
        snprintf(nv[3].raw_val, sizeof(nv[3].raw_val), "{x=%.1f, y=%.1f}", mc->velocity_x, mc->velocity_y);
        nv[3].val_kind     = BRED_DBG_VAL_STRUCT;
        nv[3].var_ref      = 500u;
        nv[3].has_children = true;
        bred_dbg_format_var(&nv[3]);

        snprintf(nv[4].name, sizeof(nv[4].name), "do");
        snprintf(nv[4].eval_expr, sizeof(nv[4].eval_expr), "do");
        snprintf(nv[4].type_name, sizeof(nv[4].type_name), "int");
        snprintf(nv[4].raw_val, sizeof(nv[4].raw_val), "99");
        nv[4].val_kind   = BRED_DBG_VAL_INT;
        nv[4].scalar.i64 = 99;
        bred_dbg_format_var(&nv[4]);

        snprintf(nv[5].name, sizeof(nv[5].name), "samples");
        snprintf(nv[5].eval_expr, sizeof(nv[5].eval_expr), "samples");
        snprintf(nv[5].type_name, sizeof(nv[5].type_name), "int [150]");
        snprintf(nv[5].raw_val,
                 sizeof(nv[5].raw_val),
                 "{%d, %d, %d, ...}",
                 mc->counter,
                 10 + mc->counter,
                 20 + mc->counter);
        nv[5].val_kind       = BRED_DBG_VAL_ARRAY;
        nv[5].var_ref        = 501u;
        nv[5].has_children   = true;
        nv[5].total_children = 150u;
        bred_dbg_format_var(&nv[5]);

        snprintf(nv[6].name, sizeof(nv[6].name), "dyn_buf");
        snprintf(nv[6].eval_expr, sizeof(nv[6].eval_expr), "dyn_buf");
        snprintf(nv[6].type_name, sizeof(nv[6].type_name), "int *");
        snprintf(nv[6].raw_val, sizeof(nv[6].raw_val), "0x100005000");
        nv[6].val_kind     = BRED_DBG_VAL_POINTER;
        nv[6].scalar.addr  = 0x100005000ULL;
        nv[6].has_children = true;
        bred_dbg_format_var(&nv[6]);

        snprintf(nv[7].name, sizeof(nv[7].name), "dyn_len");
        snprintf(nv[7].eval_expr, sizeof(nv[7].eval_expr), "dyn_len");
        snprintf(nv[7].type_name, sizeof(nv[7].type_name), "size_t");
        snprintf(nv[7].raw_val, sizeof(nv[7].raw_val), "75");
        nv[7].val_kind   = BRED_DBG_VAL_UINT;
        nv[7].scalar.u64 = 75u;
        bred_dbg_format_var(&nv[7]);

        snprintf(nv[8].name, sizeof(nv[8].name), "pkt");
        snprintf(nv[8].eval_expr, sizeof(nv[8].eval_expr), "pkt");
        snprintf(nv[8].type_name, sizeof(nv[8].type_name), "struct Packet");
        snprintf(nv[8].raw_val, sizeof(nv[8].raw_val), "{data=0x100006000, count=40}");
        nv[8].val_kind     = BRED_DBG_VAL_STRUCT;
        nv[8].var_ref      = 502u;
        nv[8].has_children = true;
        bred_dbg_format_var(&nv[8]);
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
    if (!var)
        return false;
    if (var->var_ref == 500u) {
        bred_dbg_var_free_children(var);
        var->children = calloc(2u, sizeof(BredDbgVar));
        if (!var->children)
            return false;
        var->child_count = 2u;
        var->child_cap   = 2u;
        snprintf(var->children[0].name, sizeof(var->children[0].name), "x");
        snprintf(var->children[0].eval_expr,
                 sizeof(var->children[0].eval_expr),
                 "%.180s.x",
                 var->eval_expr[0] ? var->eval_expr : "pos");
        snprintf(var->children[0].type_name, sizeof(var->children[0].type_name), "double");
        snprintf(var->children[0].raw_val, sizeof(var->children[0].raw_val), "%.2f", mc->velocity_x);
        var->children[0].val_kind   = BRED_DBG_VAL_FLOAT;
        var->children[0].scalar.f64 = mc->velocity_x;
        bred_dbg_format_var(&var->children[0]);

        snprintf(var->children[1].name, sizeof(var->children[1].name), "y");
        snprintf(var->children[1].eval_expr,
                 sizeof(var->children[1].eval_expr),
                 "%.180s.y",
                 var->eval_expr[0] ? var->eval_expr : "pos");
        snprintf(var->children[1].type_name, sizeof(var->children[1].type_name), "double");
        snprintf(var->children[1].raw_val, sizeof(var->children[1].raw_val), "%.2f", mc->velocity_y);
        var->children[1].val_kind   = BRED_DBG_VAL_FLOAT;
        var->children[1].scalar.f64 = mc->velocity_y;
        bred_dbg_format_var(&var->children[1]);
        var->total_children = 2u;
        var->has_more_pages = false;
        return true;
    }
    if (var->var_ref == 501u) {
        size_t total = 150u;
        size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(dbg);
        if (psize == 0u)
            psize = BRED_DBG_DEFAULT_PAGE_SIZE;
        size_t start = var->page_offset;
        if (start >= total) {
            start            = ((total - 1u) / psize) * psize;
            var->page_offset = start;
        }
        size_t end = start + psize;
        if (end > total)
            end = total;
        size_t      n  = end - start;
        BredDbgVar* ch = calloc(n, sizeof(BredDbgVar));
        if (!ch)
            return false;
        for (size_t k = 0; k < n; ++k) {
            size_t idx = start + k;
            int    v   = (int)(idx * 10u) + mc->counter;
            snprintf(ch[k].name, sizeof(ch[k].name), "[%zu]", idx);
            snprintf(ch[k].eval_expr,
                     sizeof(ch[k].eval_expr),
                     "(%.180s)[%zu]",
                     var->eval_expr[0] ? var->eval_expr : "samples",
                     idx);
            snprintf(ch[k].type_name, sizeof(ch[k].type_name), "int");
            snprintf(ch[k].raw_val, sizeof(ch[k].raw_val), "%d", v);
            ch[k].val_kind   = BRED_DBG_VAL_INT;
            ch[k].scalar.i64 = v;
            bred_dbg_format_var(&ch[k]);
        }
        bred_dbg_var_free_children(var);
        var->children       = ch;
        var->child_count    = n;
        var->child_cap      = n;
        var->total_children = total;
        var->page_size      = psize;
        var->has_more_pages = (start + n < total);
        return true;
    }
    if (var->var_ref == 502u) {
        bred_dbg_var_free_children(var);
        var->children = calloc(2u, sizeof(BredDbgVar));
        if (!var->children)
            return false;
        var->child_count = 2u;
        var->child_cap   = 2u;
        snprintf(var->children[0].name, sizeof(var->children[0].name), "data");
        snprintf(var->children[0].eval_expr,
                 sizeof(var->children[0].eval_expr),
                 "%.180s.data",
                 var->eval_expr[0] ? var->eval_expr : "pkt");
        snprintf(var->children[0].type_name, sizeof(var->children[0].type_name), "int *");
        snprintf(var->children[0].raw_val, sizeof(var->children[0].raw_val), "0x100006000");
        var->children[0].val_kind     = BRED_DBG_VAL_POINTER;
        var->children[0].scalar.addr  = 0x100006000ULL;
        var->children[0].has_children = true;
        bred_dbg_format_var(&var->children[0]);

        snprintf(var->children[1].name, sizeof(var->children[1].name), "count");
        snprintf(var->children[1].eval_expr,
                 sizeof(var->children[1].eval_expr),
                 "%.180s.count",
                 var->eval_expr[0] ? var->eval_expr : "pkt");
        snprintf(var->children[1].type_name, sizeof(var->children[1].type_name), "int");
        snprintf(var->children[1].raw_val, sizeof(var->children[1].raw_val), "40");
        var->children[1].val_kind   = BRED_DBG_VAL_INT;
        var->children[1].scalar.i64 = 40;
        bred_dbg_format_var(&var->children[1]);
        var->total_children = 2u;
        var->has_more_pages = false;
        return true;
    }
    return false;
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
    size_t idx = 0u;
    if (sscanf(expr, "(dyn_buf)[%zu]", &idx) == 1 || sscanf(expr, "dyn_buf[%zu]", &idx) == 1) {
        if (idx < 75u) {
            snprintf(out_val, val_cap, "%d", (int)(1000u + idx) + mc->counter);
            snprintf(out_type, type_cap, "int");
            return true;
        }
    }
    if (sscanf(expr, "(pkt.data)[%zu]", &idx) == 1 || sscanf(expr, "(pkt).data[%zu]", &idx) == 1 ||
        sscanf(expr, "pkt.data[%zu]", &idx) == 1) {
        if (idx < 40u) {
            snprintf(out_val, val_cap, "%d", (int)(2000u + idx * 3u) + mc->counter);
            snprintf(out_type, type_cap, "int");
            return true;
        }
    }
    if (strcmp(expr, "counter") == 0) {
        snprintf(out_val, val_cap, "%d", mc->counter);
        snprintf(out_type, type_cap, "int");
        return true;
    }
    if (strcmp(expr, "vx") == 0 || strcmp(expr, "pos.x") == 0) {
        snprintf(out_val, val_cap, "%.2f", mc->velocity_x);
        snprintf(out_type, type_cap, "double");
        return true;
    }
    if (strcmp(expr, "vy") == 0 || strcmp(expr, "pos.y") == 0) {
        snprintf(out_val, val_cap, "%.2f", mc->velocity_y);
        snprintf(out_type, type_cap, "double");
        return true;
    }
    if (strcmp(expr, "counter * 2") == 0) {
        snprintf(out_val, val_cap, "%d", mc->counter * 2);
        snprintf(out_type, type_cap, "int");
        return true;
    }
    if (strcmp(expr, "dyn_len") == 0) {
        snprintf(out_val, val_cap, "75");
        snprintf(out_type, type_cap, "size_t");
        return true;
    }
    if (strcmp(expr, "dyn_buf") == 0) {
        snprintf(out_val, val_cap, "0x100005000");
        snprintf(out_type, type_cap, "int *");
        return true;
    }
    if (strcmp(expr, "pkt.count") == 0 || strcmp(expr, "(pkt).count") == 0) {
        snprintf(out_val, val_cap, "40");
        snprintf(out_type, type_cap, "int");
        return true;
    }
    if (strcmp(expr, "pkt.data") == 0) {
        snprintf(out_val, val_cap, "0x100006000");
        snprintf(out_type, type_cap, "int *");
        return true;
    }
    if (strcmp(expr, "pos") == 0) {
        snprintf(out_val, val_cap, "{x=%.1f, y=%.1f}", mc->velocity_x, mc->velocity_y);
        snprintf(out_type, type_cap, "struct Vec2");
        return true;
    }
    if (strcmp(expr, "samples") == 0) {
        snprintf(out_val, val_cap, "{%d, %d, %d, ...}", mc->counter, 10 + mc->counter, 20 + mc->counter);
        snprintf(out_type, type_cap, "int [150]");
        return true;
    }
    if (strcmp(expr, "pkt") == 0) {
        snprintf(out_val, val_cap, "{data=0x100006000, count=40}");
        snprintf(out_type, type_cap, "struct Packet");
        return true;
    }
    snprintf(out_err, err_cap, "unknown mock symbol: %.120s", expr);
    return false;
}

static bool mock_eval_var(BredDbgBackend* be,
                          BredDbgState*   dbg,
                          int64_t         frame_id,
                          const char*     expr,
                          BredDbgVar*     out_var,
                          char*           out_err,
                          size_t          err_cap) {
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    if (!mock_eval(be, dbg, frame_id, expr, val, sizeof(val), type, sizeof(type), out_err, err_cap))
        return false;
    snprintf(out_var->raw_val, sizeof(out_var->raw_val), "%s", val);
    snprintf(out_var->type_name, sizeof(out_var->type_name), "%s", type);
    if (strcmp(expr, "pos") == 0) {
        out_var->val_kind     = BRED_DBG_VAL_STRUCT;
        out_var->var_ref      = 500u;
        out_var->has_children = true;
    } else if (strcmp(expr, "samples") == 0) {
        out_var->val_kind       = BRED_DBG_VAL_ARRAY;
        out_var->var_ref        = 501u;
        out_var->has_children   = true;
        out_var->total_children = 150u;
    } else if (strcmp(expr, "pkt") == 0) {
        out_var->val_kind     = BRED_DBG_VAL_STRUCT;
        out_var->var_ref      = 502u;
        out_var->has_children = true;
    }
    bred_dbg_parse_value_meta(out_var);
    return true;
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
    .eval_var          = mock_eval_var,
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
