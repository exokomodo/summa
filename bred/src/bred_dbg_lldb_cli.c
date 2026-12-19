#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_backends.h>
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ── LLDB CLI Output Parsers (nakst/gf-inspired pipe driver) ─────────────── */

static bool lldb_line_copy(const char** pp, char* out, size_t cap) {
    const char* p = *pp;
    if (!p || !*p)
        return false;
    const char* nl = strchr(p, '\n');
    size_t      n  = nl ? (size_t)(nl - p) : strlen(p);
    if (n > 0 && p[n - 1u] == '\r')
        n--;
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, p, n);
    out[n] = '\0';
    *pp    = nl ? (nl + 1) : (p + strlen(p));
    return true;
}

bool bred_lldb_parse_stop_reason(const char* text, BredDbgStopReason* out) {
    if (!out)
        return false;
    *out = BRED_DBG_STOP_PAUSE;
    if (!text)
        return false;
    if (strstr(text, "stop reason = breakpoint")) {
        *out = BRED_DBG_STOP_BREAKPOINT;
        return true;
    }
    if (strstr(text, "stop reason = step")) {
        *out = BRED_DBG_STOP_STEP;
        return true;
    }
    if (strstr(text, "stop reason = signal")) {
        *out = BRED_DBG_STOP_SIGNAL;
        return true;
    }
    if (strstr(text, "exited with status")) {
        *out = BRED_DBG_STOP_EXITED;
        return true;
    }
    return false;
}

bool bred_lldb_parse_threads(const char* text, BredDbgThread** out_threads, size_t* out_count) {
    if (!out_threads || !out_count)
        return false;
    *out_threads = nullptr;
    *out_count   = 0;
    if (!text)
        return false;

    const char*    p = text;
    char           line[512];
    BredDbgThread* list = nullptr;
    size_t         cnt  = 0;
    while (lldb_line_copy(&p, line, sizeof(line))) {
        const char* t = strstr(line, "thread #");
        if (!t)
            continue;
        int64_t        id = strtoll(t + 8, nullptr, 10);
        BredDbgThread* g  = realloc(list, (cnt + 1u) * sizeof(*g));
        if (!g) {
            free(list);
            return false;
        }
        list           = g;
        list[cnt]      = (BredDbgThread){.id = id, .stopped = true};
        const char* nm = strstr(t, "name = '");
        if (nm) {
            nm += 8;
            const char* end = strchr(nm, '\'');
            size_t      n   = end ? (size_t)(end - nm) : strlen(nm);
            if (n >= sizeof(list[cnt].name))
                n = sizeof(list[cnt].name) - 1u;
            memcpy(list[cnt].name, nm, n);
            list[cnt].name[n] = '\0';
        } else {
            snprintf(list[cnt].name, sizeof(list[cnt].name), "thread-%" PRId64, id);
        }
        (void)bred_lldb_parse_stop_reason(t, &list[cnt].stop_reason);
        cnt++;
    }
    *out_threads = list;
    *out_count   = cnt;
    return cnt > 0;
}

bool bred_lldb_parse_frames(const char* text, BredDbgFrame** out_frames, size_t* out_count) {
    if (!out_frames || !out_count)
        return false;
    *out_frames = nullptr;
    *out_count  = 0;
    if (!text)
        return false;

    const char*   p = text;
    char          line[1024];
    BredDbgFrame* list = nullptr;
    size_t        cnt  = 0;
    while (lldb_line_copy(&p, line, sizeof(line))) {
        const char* f = strstr(line, "frame #");
        if (!f)
            continue;
        int64_t       idx = strtoll(f + 7, nullptr, 10);
        const char*   hx  = strstr(f, "0x");
        uint64_t      ad  = hx ? (uint64_t)strtoull(hx, nullptr, 16) : 0ULL;
        BredDbgFrame* g   = realloc(list, (cnt + 1u) * sizeof(*g));
        if (!g) {
            free(list);
            return false;
        }
        list      = g;
        list[cnt] = (BredDbgFrame){.index = cnt, .id = idx, .addr = ad};

        /* Extract function name after backtick (`func(...)`). */
        const char* bt = strchr(f, '`');
        if (bt) {
            bt++;
            const char* end = bt;
            while (*end && *end != '(' && *end != ' ' && *end != '+')
                end++;
            size_t fnlen = (size_t)(end - bt);
            if (fnlen >= sizeof(list[cnt].func))
                fnlen = sizeof(list[cnt].func) - 1u;
            memcpy(list[cnt].func, bt, fnlen);
            list[cnt].func[fnlen] = '\0';
        } else {
            snprintf(list[cnt].func, sizeof(list[cnt].func), "??");
        }

        /* Extract "at path:line(:col)" */
        const char* at = strstr(f, " at ");
        if (at) {
            at += 4;
            const char* colon = strchr(at, ':');
            if (colon) {
                size_t flen = (size_t)(colon - at);
                if (flen >= sizeof(list[cnt].raw_file))
                    flen = sizeof(list[cnt].raw_file) - 1u;
                memcpy(list[cnt].raw_file, at, flen);
                list[cnt].raw_file[flen] = '\0';
                list[cnt].line           = (size_t)strtoul(colon + 1, nullptr, 10);
                const char* c2           = strchr(colon + 1, ':');
                if (c2)
                    list[cnt].col = (size_t)strtoul(c2 + 1, nullptr, 10);
            }
        }
        cnt++;
    }
    *out_frames = list;
    *out_count  = cnt;
    return cnt > 0;
}

bool bred_lldb_parse_vars(const char* text, BredDbgVar** out_vars, size_t* out_count) {
    if (!out_vars || !out_count)
        return false;
    *out_vars  = nullptr;
    *out_count = 0;
    if (!text)
        return false;

    const char* p = text;
    char        line[1024];
    BredDbgVar* list = nullptr;
    size_t      cnt  = 0;
    while (lldb_line_copy(&p, line, sizeof(line))) {
        const char* s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        if (*s != '(')
            continue;
        const char* rp = strchr(s + 1, ')');
        if (!rp)
            continue;
        size_t      tlen   = (size_t)(rp - (s + 1));
        const char* nstart = rp + 1;
        while (*nstart == ' ' || *nstart == '\t')
            nstart++;
        const char* eq = strchr(nstart, '=');
        if (!eq)
            continue;
        const char* nend = eq;
        while (nend > nstart && isspace((unsigned char)nend[-1]))
            nend--;
        size_t nlen = (size_t)(nend - nstart);
        if (nlen == 0)
            continue;
        const char* vstart = eq + 1;
        while (*vstart == ' ' || *vstart == '\t')
            vstart++;

        BredDbgVar* g = realloc(list, (cnt + 1u) * sizeof(*g));
        if (!g) {
            bred_dbg_vars_free(list, cnt);
            return false;
        }
        list = g;
        memset(&list[cnt], 0, sizeof(list[cnt]));
        if (tlen >= sizeof(list[cnt].type_name))
            tlen = sizeof(list[cnt].type_name) - 1u;
        if (nlen >= sizeof(list[cnt].name))
            nlen = sizeof(list[cnt].name) - 1u;
        memcpy(list[cnt].type_name, s + 1, tlen);
        list[cnt].type_name[tlen] = '\0';
        memcpy(list[cnt].name, nstart, nlen);
        list[cnt].name[nlen] = '\0';
        snprintf(list[cnt].eval_expr, sizeof(list[cnt].eval_expr), "%s", list[cnt].name);
        snprintf(list[cnt].raw_val, sizeof(list[cnt].raw_val), "%s", vstart);
        bred_dbg_parse_value_meta(&list[cnt]);
        cnt++;
    }
    *out_vars  = list;
    *out_count = cnt;
    return cnt > 0;
}

bool bred_lldb_parse_registers(const char* text, BredDbgRegister** out_regs, size_t* out_count) {
    if (!out_regs || !out_count)
        return false;
    *out_regs  = nullptr;
    *out_count = 0;
    if (!text)
        return false;
    const char*      p = text;
    char             line[256];
    BredDbgRegister* list = nullptr;
    size_t           cnt  = 0;
    while (lldb_line_copy(&p, line, sizeof(line))) {
        const char* eq = strchr(line, '=');
        if (!eq)
            continue;
        const char* ns = line;
        while (*ns && isspace((unsigned char)*ns))
            ns++;
        const char* ne = eq;
        while (ne > ns && isspace((unsigned char)ne[-1]))
            ne--;
        const char* vs = eq + 1;
        while (*vs && isspace((unsigned char)*vs))
            vs++;
        if (ne == ns)
            continue;
        BredDbgRegister* g = realloc(list, (cnt + 1u) * sizeof(*g));
        if (!g) {
            free(list);
            return false;
        }
        list = g;
        memset(&list[cnt], 0, sizeof(list[cnt]));
        size_t nl = (size_t)(ne - ns);
        if (nl >= sizeof(list[cnt].name))
            nl = sizeof(list[cnt].name) - 1u;
        memcpy(list[cnt].name, ns, nl);
        snprintf(list[cnt].value, sizeof(list[cnt].value), "%.63s", vs);
        cnt++;
    }
    *out_regs  = list;
    *out_count = cnt;
    return cnt > 0;
}

bool bred_lldb_parse_memory(const char* text, uint8_t** out_bytes, size_t* out_len, uint64_t* out_base) {
    if (!out_bytes || !out_len)
        return false;
    *out_bytes = nullptr;
    *out_len   = 0;
    if (out_base)
        *out_base = 0;
    if (!text)
        return false;
    const char* p = text;
    char        line[512];
    uint8_t*    bytes    = nullptr;
    size_t      len      = 0;
    bool        base_set = false;
    while (lldb_line_copy(&p, line, sizeof(line))) {
        const char* colon = strchr(line, ':');
        if (!colon)
            continue;
        const char* hx = strstr(line, "0x");
        if (hx && hx < colon && !base_set && out_base) {
            *out_base = (uint64_t)strtoull(hx, nullptr, 16);
            base_set  = true;
        }
        const char* q = colon + 1;
        while (*q) {
            while (*q == ' ' || *q == '\t')
                q++;
            if (!isxdigit((unsigned char)q[0]) || !isxdigit((unsigned char)q[1]))
                break;
            unsigned bv = 0;
            if (sscanf(q, "%02x", &bv) == 1) {
                uint8_t* g = realloc(bytes, len + 1u);
                if (!g) {
                    free(bytes);
                    return false;
                }
                bytes        = g;
                bytes[len++] = (uint8_t)bv;
            }
            q += 2;
        }
    }
    *out_bytes = bytes;
    *out_len   = len;
    return len > 0;
}

/* ── LLDB CLI Backend Driver ─────────────────────────────────────────────── */

#define BRED_LLDB_PROMPT "(bred-lldb) "

typedef struct {
    char        exe[BRED_PATH_CAP];
    BredDbgProc proc;
    char*       rx_buf;
    size_t      rx_len;
    size_t      rx_cap;
    bool        target_loaded;
} BredLldbCtx;

static bool lldb_rx_append(BredLldbCtx* ctx, const char* data, size_t n) {
    if (ctx->rx_len + n + 1u > ctx->rx_cap) {
        size_t next = ctx->rx_cap ? ctx->rx_cap * 2u : 4096u;
        while (next < ctx->rx_len + n + 1u)
            next *= 2u;
        char* g = realloc(ctx->rx_buf, next);
        if (!g)
            return false;
        ctx->rx_buf = g;
        ctx->rx_cap = next;
    }
    memcpy(ctx->rx_buf + ctx->rx_len, data, n);
    ctx->rx_len += n;
    ctx->rx_buf[ctx->rx_len] = '\0';
    return true;
}

static void lldb_drain_rx(BredLldbCtx* ctx, BredDbgState* dbg) {
    char chunk[4096];
    for (int iter = 0; iter < 16; ++iter) {
        ptrdiff_t n = bred_dbg_proc_read_stdout(&ctx->proc, chunk, sizeof(chunk));
        if (n > 0)
            (void)lldb_rx_append(ctx, chunk, (size_t)n);
        else
            break;
    }
    for (int iter = 0; iter < 4; ++iter) {
        ptrdiff_t n = bred_dbg_proc_read_stderr(&ctx->proc, chunk, sizeof(chunk));
        if (n > 0 && dbg->host_editor)
            bred_dbg_console_append(dbg->host_editor, chunk, (size_t)n);
        else
            break;
    }
}

static char* lldb_run_cmd(BredLldbCtx* ctx, BredDbgState* dbg, const char* cmd, int timeout_ms) {
    if (!ctx->proc.running)
        return nullptr;
    ctx->rx_len = 0;
    if (ctx->rx_buf)
        ctx->rx_buf[0] = '\0';

    size_t clen = strlen(cmd);
    char*  line = malloc(clen + 2u);
    if (!line)
        return nullptr;
    memcpy(line, cmd, clen);
    line[clen]      = '\n';
    line[clen + 1u] = '\0';
    bool ok         = bred_dbg_proc_write_all(&ctx->proc, line, clen + 1u);
    free(line);
    if (!ok)
        return nullptr;

    int elapsed = 0;
    while (elapsed < timeout_ms) {
        lldb_drain_rx(ctx, dbg);
        if (ctx->rx_buf && ctx->rx_len > 0) {
            const char* pr = strstr(ctx->rx_buf, BRED_LLDB_PROMPT);
            if (pr) {
                size_t olen = (size_t)(pr - ctx->rx_buf);
                char*  out  = malloc(olen + 1u);
                if (!out)
                    return nullptr;
                memcpy(out, ctx->rx_buf, olen);
                out[olen]  = '\0';
                size_t rem = ctx->rx_len - (olen + strlen(BRED_LLDB_PROMPT));
                memmove(ctx->rx_buf, pr + strlen(BRED_LLDB_PROMPT), rem);
                ctx->rx_len              = rem;
                ctx->rx_buf[ctx->rx_len] = '\0';
                return out;
            }
        }
        int code = 0;
        if (!bred_dbg_proc_is_alive(&ctx->proc, &code)) {
            bred_dbg_notify_exited(dbg, code);
            break;
        }
        struct timespec ts = {0, 5000000L};
        (void)nanosleep(&ts, nullptr);
        elapsed += 5;
    }
    return nullptr;
}

static bool lldb_sync_bps(BredDbgBackend* be, BredDbgState* dbg) {
    BredLldbCtx* ctx = be->ctx;
    if (!ctx->proc.running || !ctx->target_loaded)
        return false;
    char* del_out = lldb_run_cmd(ctx, dbg, "breakpoint delete -f", 2000);
    free(del_out);
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        BredDbgBreakpoint* bp = &dbg->bps[i];
        const char*        tf = bp->remote_file[0] ? bp->remote_file : bp->file;
        char               cmd[BRED_PATH_CAP + 96u];
        snprintf(cmd, sizeof(cmd), "breakpoint set --file \"%s\" --line %zu", tf, bp->line);
        char* out = lldb_run_cmd(ctx, dbg, cmd, 3000);
        if (out) {
            const char* bpos = strstr(out, "Breakpoint ");
            if (bpos) {
                bp->backend_id = strtoll(bpos + 11, nullptr, 10);
                bp->verified   = (strstr(out, "no locations") == nullptr);
            }
            free(out);
        }
        if (!bp->enabled && bp->backend_id > 0) {
            snprintf(cmd, sizeof(cmd), "breakpoint disable %" PRId64, bp->backend_id);
            free(lldb_run_cmd(ctx, dbg, cmd, 2000));
        }
        if (bp->condition[0] && !bp->is_scheme_cond && bp->backend_id > 0) {
            snprintf(cmd, sizeof(cmd), "breakpoint modify -c \"%s\" %" PRId64, bp->condition, bp->backend_id);
            free(lldb_run_cmd(ctx, dbg, cmd, 2000));
        }
    }
    return true;
}

static bool lldb_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    BredLldbCtx*      ctx    = be->ctx;
    const char* const argv[] = {
        ctx->exe, "--no-use-colors", "--no-lldbinit", "-o", "settings set prompt (bred-lldb) ", nullptr};
    if (!bred_dbg_proc_spawn(&ctx->proc, argv, cfg->cwd[0] ? cfg->cwd : nullptr, false)) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "failed to spawn lldb: %.200s", ctx->exe);
        return false;
    }
    /* Wait for initial prompt */
    free(lldb_run_cmd(ctx, dbg, "version", 5000));

    char cmd[BRED_PATH_CAP + 96u];
    snprintf(cmd, sizeof(cmd), "target create \"%s\"", cfg->program);
    char* out = lldb_run_cmd(ctx, dbg, cmd, 5000);
    if (!out || strstr(out, "error:")) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", out ? out : "lldb target create failed");
        free(out);
        return false;
    }
    free(out);
    ctx->target_loaded = true;
    (void)lldb_sync_bps(be, dbg);

    if (cfg->stop_on_entry) {
        snprintf(cmd, sizeof(cmd), "process launch --stop-at-entry%s%s", cfg->args[0] ? " -- " : "", cfg->args);
    } else {
        snprintf(cmd, sizeof(cmd), "process launch%s%s", cfg->args[0] ? " -- " : "", cfg->args);
    }
    out = lldb_run_cmd(ctx, dbg, cmd, 8000);
    if (out) {
        if (dbg->host_editor)
            bred_dbg_console_append(dbg->host_editor, out, strlen(out));
        BredDbgStopReason sr = BRED_DBG_STOP_PAUSE;
        if (bred_lldb_parse_stop_reason(out, &sr)) {
            if (sr == BRED_DBG_STOP_EXITED)
                bred_dbg_notify_exited(dbg, 0);
            else
                bred_dbg_notify_stopped(dbg, sr);
        } else {
            bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
        }
        free(out);
        return true;
    }
    bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return true;
}

static bool lldb_attach(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    BredLldbCtx*      ctx    = be->ctx;
    const char* const argv[] = {
        ctx->exe, "--no-use-colors", "--no-lldbinit", "-o", "settings set prompt (bred-lldb) ", nullptr};
    if (!bred_dbg_proc_spawn(&ctx->proc, argv, nullptr, false))
        return false;
    free(lldb_run_cmd(ctx, dbg, "version", 4000));
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "process attach --pid %" PRId64, cfg->attach_pid);
    char* out = lldb_run_cmd(ctx, dbg, cmd, 5000);
    if (!out)
        return false;
    ctx->target_loaded = true;
    bred_dbg_notify_stopped(dbg, BRED_DBG_STOP_PAUSE);
    free(out);
    return true;
}

static void lldb_stop(BredDbgBackend* be, BredDbgState* dbg) {
    BredLldbCtx* ctx = be->ctx;
    (void)dbg;
    if (ctx->proc.running) {
        (void)bred_dbg_proc_write_all(&ctx->proc, "process kill\nquit\n", 18u);
    }
    bred_dbg_proc_stop(&ctx->proc);
    ctx->target_loaded = false;
    ctx->rx_len        = 0;
    if (ctx->rx_buf)
        ctx->rx_buf[0] = '\0';
}

static bool lldb_poll(BredDbgBackend* be, BredDbgState* dbg) {
    BredLldbCtx* ctx = be->ctx;
    if (!ctx->proc.running)
        return false;
    bool changed = false;
    lldb_drain_rx(ctx, dbg);
    if (dbg->state == BRED_DBG_RUNNING && ctx->rx_buf && strstr(ctx->rx_buf, BRED_LLDB_PROMPT)) {
        BredDbgStopReason sr = BRED_DBG_STOP_PAUSE;
        (void)bred_lldb_parse_stop_reason(ctx->rx_buf, &sr);
        if (sr == BRED_DBG_STOP_EXITED)
            bred_dbg_notify_exited(dbg, 0);
        else
            bred_dbg_notify_stopped(dbg, sr);
        ctx->rx_len    = 0;
        ctx->rx_buf[0] = '\0';
        changed        = true;
    }
    int code = 0;
    if (!bred_dbg_proc_is_alive(&ctx->proc, &code)) {
        bred_dbg_notify_exited(dbg, code);
        changed = true;
    }
    return changed;
}

static bool lldb_exec_step(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    char* out = lldb_run_cmd(be->ctx, dbg, cmd, 6000);
    if (!out)
        return false;
    if (dbg->host_editor)
        bred_dbg_console_append(dbg->host_editor, out, strlen(out));
    BredDbgStopReason sr = BRED_DBG_STOP_STEP;
    (void)bred_lldb_parse_stop_reason(out, &sr);
    if (sr == BRED_DBG_STOP_EXITED)
        bred_dbg_notify_exited(dbg, 0);
    else
        bred_dbg_notify_stopped(dbg, sr);
    free(out);
    return true;
}

static bool lldb_cont(BredDbgBackend* be, BredDbgState* dbg) {
    return lldb_exec_step(be, dbg, "process continue");
}
static bool lldb_step_over(BredDbgBackend* be, BredDbgState* dbg) {
    return lldb_exec_step(be, dbg, "thread step-over");
}
static bool lldb_step_into(BredDbgBackend* be, BredDbgState* dbg) {
    return lldb_exec_step(be, dbg, "thread step-in");
}
static bool lldb_step_out(BredDbgBackend* be, BredDbgState* dbg) {
    return lldb_exec_step(be, dbg, "thread step-out");
}
static bool lldb_pause(BredDbgBackend* be, BredDbgState* dbg) {
    BredLldbCtx* ctx = be->ctx;
    (void)dbg;
    return bred_dbg_proc_interrupt(&ctx->proc);
}

static bool lldb_threads(BredDbgBackend* be, BredDbgState* dbg) {
    char* out = lldb_run_cmd(be->ctx, dbg, "thread list", 3000);
    if (!out)
        return false;
    BredDbgThread* th = nullptr;
    size_t         tc = 0;
    if (bred_lldb_parse_threads(out, &th, &tc)) {
        free(dbg->threads);
        dbg->threads      = th;
        dbg->thread_count = tc;
        dbg->thread_cap   = tc;
        if (dbg->active_thread_id == 0 && tc > 0)
            dbg->active_thread_id = th[0].id;
    }
    free(out);
    return true;
}

static bool lldb_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    (void)thread_id;
    char* out = lldb_run_cmd(be->ctx, dbg, "bt", 3000);
    if (!out)
        return false;
    BredDbgFrame* fr = nullptr;
    size_t        fc = 0;
    if (bred_lldb_parse_frames(out, &fr, &fc)) {
        free(dbg->frames);
        dbg->frames      = fr;
        dbg->frame_count = fc;
        dbg->frame_cap   = fc;
    }
    free(out);
    return true;
}

static bool lldb_locals(BredDbgBackend* be, BredDbgState* dbg, int64_t frame_id) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "frame select %" PRId64, frame_id);
    free(lldb_run_cmd(be->ctx, dbg, cmd, 2000));
    char* out = lldb_run_cmd(be->ctx, dbg, "frame variable --depth 1", 3000);
    if (!out)
        return false;
    BredDbgVar* old = dbg->locals;
    size_t      oc  = dbg->local_count;
    BredDbgVar* nv  = nullptr;
    size_t      nc  = 0;
    (void)bred_lldb_parse_vars(out, &nv, &nc);
    bred_dbg_record_prev_locals(old, oc, nv, nc);
    bred_dbg_vars_free(old, oc);
    dbg->locals      = nv;
    dbg->local_count = nc;
    dbg->local_cap   = nc;
    free(out);
    return true;
}

static void lldb_synth_child_expr(const BredDbgVar* parent, BredDbgVar* child) {
    if (!parent || !parent->eval_expr[0] || !child || !child->name[0])
        return;
    if (child->name[0] == '[') {
        snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s)%.64s", parent->eval_expr, child->name);
    } else if (parent->val_kind == BRED_DBG_VAL_POINTER) {
        if (child->name[0] == '*')
            snprintf(child->eval_expr, sizeof(child->eval_expr), "*(%.180s)", parent->eval_expr);
        else
            snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s)->%.64s", parent->eval_expr, child->name);
    } else {
        snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s).%.64s", parent->eval_expr, child->name);
    }
}

static bool lldb_expand_var(BredDbgBackend* be, BredDbgState* dbg, BredDbgVar* var) {
    if (!var || !var->eval_expr[0])
        return false;
    char cmd[BRED_DBG_VALUE_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "frame variable --depth 1 %s", var->eval_expr);
    char*       out    = lldb_run_cmd(be->ctx, dbg, cmd, 3000);
    BredDbgVar* parsed = nullptr;
    size_t      pc     = 0;
    bool        ok     = false;
    if (out) {
        ok = bred_lldb_parse_vars(out, &parsed, &pc);
        free(out);
    }
    if (!ok || pc <= 1u) {
        bred_dbg_vars_free(parsed, pc);
        parsed = nullptr;
        pc     = 0u;
        snprintf(cmd, sizeof(cmd), "expression --depth 1 -- %s", var->eval_expr);
        out = lldb_run_cmd(be->ctx, dbg, cmd, 3000);
        if (!out)
            return false;
        ok = bred_lldb_parse_vars(out, &parsed, &pc);
        free(out);
    }
    if (!ok || pc <= 1u) {
        bred_dbg_vars_free(parsed, pc);
        return false;
    }
    /* First entry is the parent variable itself; subsequent entries are direct children. */
    size_t total = pc - 1u;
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
    size_t      child_n = end - start;
    BredDbgVar* ch      = calloc(child_n, sizeof(BredDbgVar));
    if (!ch) {
        bred_dbg_vars_free(parsed, pc);
        return false;
    }
    for (size_t i = 0; i < child_n; ++i) {
        ch[i] = parsed[1u + start + i];
        lldb_synth_child_expr(var, &ch[i]);
    }
    for (size_t i = 0; i < pc; ++i) {
        if (i < 1u + start || i >= 1u + end)
            bred_dbg_var_cleanup(&parsed[i]);
    }
    free(parsed);
    bred_dbg_var_free_children(var);
    var->children       = ch;
    var->child_count    = child_n;
    var->child_cap      = child_n;
    var->total_children = total;
    var->page_size      = psize;
    var->has_more_pages = (start + child_n < total);
    return true;
}

static bool lldb_eval_expr(BredDbgBackend* be,
                           BredDbgState*   dbg,
                           int64_t         frame_id,
                           const char*     expr,
                           char*           out_val,
                           size_t          val_cap,
                           char*           out_type,
                           size_t          type_cap,
                           char*           out_err,
                           size_t          err_cap) {
    (void)frame_id;
    char cmd[BRED_PATH_CAP + 32u];
    snprintf(cmd, sizeof(cmd), "expression -- %s", expr);
    char* out = lldb_run_cmd(be->ctx, dbg, cmd, 3000);
    if (!out) {
        snprintf(out_err, err_cap, "lldb evaluate timeout");
        return false;
    }
    if (strstr(out, "error:")) {
        snprintf(out_err, err_cap, "%.200s", out);
        free(out);
        return false;
    }
    BredDbgVar* parsed = nullptr;
    size_t      pc     = 0;
    if (bred_lldb_parse_vars(out, &parsed, &pc) && pc > 0) {
        snprintf(out_val, val_cap, "%s", parsed[0].raw_val);
        if (out_type && type_cap > 0)
            snprintf(out_type, type_cap, "%s", parsed[0].type_name);
        bred_dbg_vars_free(parsed, pc);
    } else {
        snprintf(out_val, val_cap, "%.240s", out);
    }
    free(out);
    return true;
}

static bool lldb_eval_var(BredDbgBackend* be,
                          BredDbgState*   dbg,
                          int64_t         frame_id,
                          const char*     expr,
                          BredDbgVar*     out_var,
                          char*           out_err,
                          size_t          err_cap) {
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    if (!lldb_eval_expr(be, dbg, frame_id, expr, val, sizeof(val), type, sizeof(type), out_err, err_cap))
        return false;
    snprintf(out_var->raw_val, sizeof(out_var->raw_val), "%s", val);
    snprintf(out_var->type_name, sizeof(out_var->type_name), "%s", type);
    bred_dbg_parse_value_meta(out_var);
    return true;
}

static bool
lldb_read_memory(BredDbgBackend* be, BredDbgState* dbg, const char* addr_expr, size_t size, BredDbgMemView* out_view) {
    char cmd[BRED_DBG_SHORT_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "memory read --format hex --size 1 --count %zu %s", size, addr_expr);
    char* out = lldb_run_cmd(be->ctx, dbg, cmd, 3000);
    if (!out)
        return false;
    uint8_t* bytes = nullptr;
    size_t   len   = 0;
    uint64_t base  = 0;
    bool     ok    = bred_lldb_parse_memory(out, &bytes, &len, &base);
    free(out);
    if (ok) {
        free(out_view->bytes);
        out_view->bytes     = bytes;
        out_view->len       = len;
        out_view->base_addr = base;
        snprintf(out_view->addr_expr, sizeof(out_view->addr_expr), "%s", addr_expr);
        out_view->valid = true;
    }
    return ok;
}

static bool lldb_registers(BredDbgBackend* be, BredDbgState* dbg) {
    char* out = lldb_run_cmd(be->ctx, dbg, "register read", 3000);
    if (!out)
        return false;
    BredDbgRegister* old = dbg->regs;
    size_t           oc  = dbg->reg_count;
    BredDbgRegister* nr  = nullptr;
    size_t           nc  = 0;
    if (bred_lldb_parse_registers(out, &nr, &nc)) {
        bred_dbg_record_prev_regs(old, oc, nr, nc);
        free(old);
        dbg->regs      = nr;
        dbg->reg_count = nc;
        dbg->reg_cap   = nc;
    }
    free(out);
    return true;
}

static bool lldb_disasm(BredDbgBackend* be, BredDbgState* dbg, uint64_t addr, size_t count) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "disassemble --start-address 0x%" PRIx64 " --count %zu", addr, count);
    char* out = lldb_run_cmd(be->ctx, dbg, cmd, 3000);
    if (!out)
        return false;
    free(dbg->disasm);
    dbg->disasm       = nullptr;
    dbg->disasm_count = 0;
    const char* p     = out;
    char        line[512];
    while (lldb_line_copy(&p, line, sizeof(line))) {
        const char* hx = strstr(line, "0x");
        if (!hx)
            continue;
        BredDbgDisasmLine* g = realloc(dbg->disasm, (dbg->disasm_count + 1u) * sizeof(*g));
        if (!g)
            break;
        dbg->disasm                          = g;
        uint64_t av                          = (uint64_t)strtoull(hx, nullptr, 16);
        dbg->disasm[dbg->disasm_count].addr  = av;
        dbg->disasm[dbg->disasm_count].is_pc = (strstr(line, "->") != nullptr || av == addr);
        snprintf(dbg->disasm[dbg->disasm_count].text, sizeof(dbg->disasm[0].text), "%.240s", line);
        dbg->disasm_count++;
    }
    free(out);
    return dbg->disasm_count > 0;
}

static bool lldb_console(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    char* out = lldb_run_cmd(be->ctx, dbg, cmd, 3000);
    if (out && dbg->host_editor)
        bred_dbg_console_append(dbg->host_editor, out, strlen(out));
    free(out);
    return out != nullptr;
}

static void lldb_destroy(BredDbgBackend* be) {
    if (!be)
        return;
    BredLldbCtx* ctx = be->ctx;
    if (ctx) {
        bred_dbg_proc_stop(&ctx->proc);
        free(ctx->rx_buf);
        free(ctx);
    }
    free(be);
}

static const BredDbgBackendVTable LLDB_CLI_VT = {
    .name              = "lldb-cli",
    .kind              = BRED_DBG_BACKEND_LLDB_CLI,
    .launch            = lldb_launch,
    .attach            = lldb_attach,
    .stop              = lldb_stop,
    .restart           = nullptr,
    .poll              = lldb_poll,
    .cont              = lldb_cont,
    .pause             = lldb_pause,
    .step_over         = lldb_step_over,
    .step_into         = lldb_step_into,
    .step_out          = lldb_step_out,
    .sync_breakpoints  = lldb_sync_bps,
    .refresh_threads   = lldb_threads,
    .refresh_stack     = lldb_stack,
    .refresh_locals    = lldb_locals,
    .expand_var        = lldb_expand_var,
    .eval_expr         = lldb_eval_expr,
    .eval_var          = lldb_eval_var,
    .read_memory       = lldb_read_memory,
    .refresh_registers = lldb_registers,
    .refresh_disasm    = lldb_disasm,
    .send_console      = lldb_console,
    .destroy           = lldb_destroy,
};

BredDbgBackend* bred_dbg_lldb_cli_backend_create(const char* exe_path) {
    BredDbgBackend* be  = calloc(1u, sizeof(*be));
    BredLldbCtx*    ctx = calloc(1u, sizeof(*ctx));
    if (!be || !ctx) {
        free(be);
        free(ctx);
        return nullptr;
    }
    bred_dbg_proc_init(&ctx->proc);
    snprintf(ctx->exe, sizeof(ctx->exe), "%s", (exe_path && exe_path[0]) ? exe_path : "lldb");
    be->vt  = &LLDB_CLI_VT;
    be->ctx = ctx;
    return be;
}
