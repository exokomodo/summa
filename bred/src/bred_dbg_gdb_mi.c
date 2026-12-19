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

/* ── GDB/MI Recursive-Descent Parser ─────────────────────────────────────── */

static char* mi_dup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static void mi_value_free(BredMiValue* v) {
    if (!v)
        return;
    free(v->str);
    for (size_t i = 0; i < v->pair_count; ++i) {
        free(v->pairs[i].key);
        mi_value_free(v->pairs[i].val);
    }
    free(v->pairs);
    for (size_t i = 0; i < v->item_count; ++i) {
        mi_value_free(v->items[i]);
    }
    free(v->items);
    free(v);
}

void bred_mi_record_free(BredMiRecord* rec) {
    if (!rec)
        return;
    free(rec->stream_text);
    mi_value_free(rec->results);
    memset(rec, 0, sizeof(*rec));
}

static char* mi_parse_cstring(const char** pp) {
    const char* p = *pp;
    if (*p != '"')
        return nullptr;
    p++;
    size_t cap = 64u;
    size_t len = 0u;
    char*  buf = malloc(cap);
    if (!buf)
        return nullptr;
    while (*p && *p != '"') {
        char ch = *p++;
        if (ch == '\\' && *p) {
            char e = *p++;
            switch (e) {
            case 'n':
                ch = '\n';
                break;
            case 'r':
                ch = '\r';
                break;
            case 't':
                ch = '\t';
                break;
            case '\\':
                ch = '\\';
                break;
            case '"':
                ch = '"';
                break;
            default:
                ch = e;
                break;
            }
        }
        if (len + 2u > cap) {
            cap *= 2u;
            char* g = realloc(buf, cap);
            if (!g) {
                free(buf);
                return nullptr;
            }
            buf = g;
        }
        buf[len++] = ch;
    }
    if (*p == '"')
        p++;
    buf[len] = '\0';
    *pp      = p;
    return buf;
}

static bool mi_is_ident_char(unsigned char c) {
    return isalnum(c) || c == '_' || c == '-';
}

static char* mi_parse_ident(const char** pp) {
    const char* start = *pp;
    while (mi_is_ident_char((unsigned char)**pp))
        (*pp)++;
    if (*pp == start)
        return nullptr;
    return mi_dup_n(start, (size_t)(*pp - start));
}

static BredMiValue* mi_parse_value(const char** pp, int depth);

static bool mi_push_pair(BredMiValue* tup, char* key, BredMiValue* val) {
    BredMiPair* g = realloc(tup->pairs, (tup->pair_count + 1u) * sizeof(*g));
    if (!g) {
        free(key);
        mi_value_free(val);
        return false;
    }
    tup->pairs                      = g;
    tup->pairs[tup->pair_count].key = key;
    tup->pairs[tup->pair_count].val = val;
    tup->pair_count++;
    return true;
}

static bool mi_push_item(BredMiValue* lst, BredMiValue* val) {
    BredMiValue** g = realloc(lst->items, (lst->item_count + 1u) * sizeof(*g));
    if (!g) {
        mi_value_free(val);
        return false;
    }
    lst->items                    = g;
    lst->items[lst->item_count++] = val;
    return true;
}

static BredMiValue* mi_parse_value(const char** pp, int depth) {
    if (depth > 64)
        return nullptr;
    const char* p = *pp;
    if (*p == '"') {
        BredMiValue* v = calloc(1u, sizeof(*v));
        if (!v)
            return nullptr;
        v->kind = BRED_MI_VAL_CONST;
        v->str  = mi_parse_cstring(&p);
        *pp     = p;
        return v;
    }
    if (*p == '{') {
        p++;
        BredMiValue* v = calloc(1u, sizeof(*v));
        if (!v)
            return nullptr;
        v->kind = BRED_MI_VAL_TUPLE;
        while (*p && *p != '}') {
            if (*p == ',') {
                p++;
                continue;
            }
            char* key = mi_parse_ident(&p);
            if (!key || *p != '=') {
                free(key);
                break;
            }
            p++;
            BredMiValue* child = mi_parse_value(&p, depth + 1);
            if (!child) {
                free(key);
                break;
            }
            (void)mi_push_pair(v, key, child);
        }
        if (*p == '}')
            p++;
        *pp = p;
        return v;
    }
    if (*p == '[') {
        p++;
        BredMiValue* v = calloc(1u, sizeof(*v));
        if (!v)
            return nullptr;
        v->kind = BRED_MI_VAL_LIST;
        while (*p && *p != ']') {
            if (*p == ',') {
                p++;
                continue;
            }
            const char* save = p;
            char*       key  = mi_parse_ident(&p);
            if (key && *p == '=') {
                p++;
                BredMiValue* child = mi_parse_value(&p, depth + 1);
                if (!child) {
                    free(key);
                    break;
                }
                (void)mi_push_pair(v, key, child);
            } else {
                free(key);
                p                  = save;
                BredMiValue* child = mi_parse_value(&p, depth + 1);
                if (!child)
                    break;
                (void)mi_push_item(v, child);
            }
        }
        if (*p == ']')
            p++;
        *pp = p;
        return v;
    }
    return nullptr;
}

bool bred_mi_parse_line(const char* line, BredMiRecord* out) {
    if (!line || !out)
        return false;
    memset(out, 0, sizeof(*out));
    const char* p = line;
    while (*p == '\r' || *p == ' ' || *p == '\t')
        p++;
    if (*p == '\0' || strcmp(p, "(gdb)") == 0 || strncmp(p, "(gdb) ", 6) == 0)
        return false;

    if (isdigit((unsigned char)*p)) {
        char* end      = nullptr;
        out->token     = (uint64_t)strtoull(p, &end, 10);
        out->has_token = (end != p);
        p              = end;
    }
    char type = *p;
    if (type != '^' && type != '*' && type != '+' && type != '=' && type != '~' && type != '@' && type != '&')
        return false;
    out->type = type;
    p++;

    if (type == '~' || type == '@' || type == '&') {
        out->stream_text = mi_parse_cstring(&p);
        return out->stream_text != nullptr;
    }

    const char* cls_start = p;
    while (mi_is_ident_char((unsigned char)*p))
        p++;
    size_t clen = (size_t)(p - cls_start);
    if (clen >= sizeof(out->rec_class))
        clen = sizeof(out->rec_class) - 1u;
    memcpy(out->rec_class, cls_start, clen);
    out->rec_class[clen] = '\0';

    BredMiValue* tup = calloc(1u, sizeof(*tup));
    if (!tup)
        return false;
    tup->kind = BRED_MI_VAL_TUPLE;
    while (*p == ',') {
        p++;
        char* key = mi_parse_ident(&p);
        if (!key || *p != '=') {
            free(key);
            break;
        }
        p++;
        BredMiValue* val = mi_parse_value(&p, 0);
        if (!val) {
            free(key);
            break;
        }
        (void)mi_push_pair(tup, key, val);
    }
    out->results = tup;
    return true;
}

const BredMiValue* bred_mi_get(const BredMiValue* tuple, const char* key) {
    if (!tuple || !key)
        return nullptr;
    for (size_t i = 0; i < tuple->pair_count; ++i) {
        if (tuple->pairs[i].key && strcmp(tuple->pairs[i].key, key) == 0)
            return tuple->pairs[i].val;
    }
    return nullptr;
}

const char* bred_mi_get_str(const BredMiValue* tuple, const char* key) {
    const BredMiValue* v = bred_mi_get(tuple, key);
    return (v && v->kind == BRED_MI_VAL_CONST) ? v->str : nullptr;
}

/* ── GDB/MI Backend Driver ───────────────────────────────────────────────── */

typedef struct {
    char        exe[BRED_PATH_CAP];
    BredDbgProc proc;
    char*       rx_buf;
    size_t      rx_len;
    size_t      rx_cap;
    uint64_t    next_token;
    uint64_t    next_var_ref;
    char**      var_names;
    size_t      var_name_count;
} BredMiCtx;

static void mi_clear_varobjs(BredMiCtx* ctx) {
    if (!ctx)
        return;
    for (size_t i = 0; i < ctx->var_name_count; ++i) {
        free(ctx->var_names[i]);
    }
    free(ctx->var_names);
    ctx->var_names      = nullptr;
    ctx->var_name_count = 0;
}

static uint64_t mi_register_varobj(BredMiCtx* ctx, const char* name) {
    if (!ctx || !name || !name[0])
        return 0;
    char** g = realloc(ctx->var_names, (ctx->var_name_count + 1u) * sizeof(char*));
    if (!g)
        return 0;
    ctx->var_names                        = g;
    ctx->var_names[ctx->var_name_count++] = mi_dup_n(name, strlen(name));
    return (uint64_t)ctx->var_name_count; /* 1-based */
}

static bool mi_rx_append(BredMiCtx* ctx, const char* data, size_t n) {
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

static void mi_handle_async(BredDbgState* dbg, const BredMiRecord* rec) {
    struct BredEditor* ed = dbg->host_editor;
    if (rec->type == '~' && rec->stream_text && ed) {
        bred_dbg_console_append(ed, rec->stream_text, strlen(rec->stream_text));
        return;
    }
    if (rec->type == '@' && rec->stream_text && ed) {
        bred_dbg_output_append(ed, rec->stream_text, strlen(rec->stream_text));
        return;
    }
    if (rec->type == '*' && strcmp(rec->rec_class, "stopped") == 0) {
        const char*       reason = bred_mi_get_str(rec->results, "reason");
        BredDbgStopReason sr     = BRED_DBG_STOP_PAUSE;
        if (reason) {
            if (strcmp(reason, "breakpoint-hit") == 0)
                sr = BRED_DBG_STOP_BREAKPOINT;
            else if (strncmp(reason, "end-stepping-range", 18) == 0 || strcmp(reason, "function-finished") == 0)
                sr = BRED_DBG_STOP_STEP;
            else if (strcmp(reason, "signal-received") == 0)
                sr = BRED_DBG_STOP_SIGNAL;
            else if (strncmp(reason, "exited", 6) == 0) {
                const char* code = bred_mi_get_str(rec->results, "exit-code");
                bred_dbg_notify_exited(dbg, code ? atoi(code) : 0);
                return;
            }
        }
        const char* tid = bred_mi_get_str(rec->results, "thread-id");
        if (tid)
            dbg->active_thread_id = strtoll(tid, nullptr, 10);
        bred_dbg_notify_stopped(dbg, sr);
        return;
    }
    if (rec->type == '*' && strcmp(rec->rec_class, "running") == 0) {
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    }
}

static void mi_drain_rx(BredMiCtx* ctx, BredDbgState* dbg) {
    char chunk[4096];
    for (int iter = 0; iter < 16; ++iter) {
        ptrdiff_t n = bred_dbg_proc_read_stdout(&ctx->proc, chunk, sizeof(chunk));
        if (n > 0)
            (void)mi_rx_append(ctx, chunk, (size_t)n);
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

static bool
mi_send_and_wait(BredMiCtx* ctx, BredDbgState* dbg, const char* cmd, BredMiRecord* out_res, int timeout_ms) {
    if (out_res)
        memset(out_res, 0, sizeof(*out_res));
    uint64_t tok  = ctx->next_token++;
    size_t   clen = strlen(cmd) + 32u;
    char*    line = malloc(clen);
    if (!line)
        return false;
    int wn = snprintf(line, clen, "%" PRIu64 "%s\n", tok, cmd);
    if (wn <= 0 || !bred_dbg_proc_write_all(&ctx->proc, line, (size_t)wn)) {
        free(line);
        return false;
    }
    free(line);

    int elapsed = 0;
    while (elapsed < timeout_ms) {
        mi_drain_rx(ctx, dbg);
        char* nl = nullptr;
        while ((nl = strchr(ctx->rx_buf ? ctx->rx_buf : "", '\n')) != nullptr) {
            size_t llen = (size_t)(nl - ctx->rx_buf);
            char*  copy = mi_dup_n(ctx->rx_buf, llen);
            memmove(ctx->rx_buf, nl + 1, ctx->rx_len - llen);
            ctx->rx_len -= (llen + 1u);
            if (!copy)
                continue;
            BredMiRecord rec = {0};
            if (bred_mi_parse_line(copy, &rec)) {
                if (rec.type == '^' && rec.has_token && rec.token == tok) {
                    free(copy);
                    if (out_res)
                        *out_res = rec;
                    else
                        bred_mi_record_free(&rec);
                    return true;
                }
                mi_handle_async(dbg, &rec);
                bred_mi_record_free(&rec);
            }
            free(copy);
        }
        int code = 0;
        if (!bred_dbg_proc_is_alive(&ctx->proc, &code)) {
            bred_dbg_notify_exited(dbg, code);
            return false;
        }
        struct timespec ts = {0, 5000000L};
        (void)nanosleep(&ts, nullptr);
        elapsed += 5;
    }
    return false;
}

static bool mi_poll(BredDbgBackend* be, BredDbgState* dbg) {
    BredMiCtx* ctx = be->ctx;
    if (!ctx->proc.running)
        return false;
    bool changed = false;
    mi_drain_rx(ctx, dbg);
    char* nl = nullptr;
    while (ctx->rx_buf && (nl = strchr(ctx->rx_buf, '\n')) != nullptr) {
        size_t llen = (size_t)(nl - ctx->rx_buf);
        char*  copy = mi_dup_n(ctx->rx_buf, llen);
        memmove(ctx->rx_buf, nl + 1, ctx->rx_len - llen);
        ctx->rx_len -= (llen + 1u);
        if (!copy)
            continue;
        BredMiRecord rec = {0};
        if (bred_mi_parse_line(copy, &rec)) {
            mi_handle_async(dbg, &rec);
            bred_mi_record_free(&rec);
            changed = true;
        }
        free(copy);
    }
    int code = 0;
    if (!bred_dbg_proc_is_alive(&ctx->proc, &code)) {
        bred_dbg_notify_exited(dbg, code);
        changed = true;
    }
    return changed;
}

static bool mi_sync_bps(BredDbgBackend* be, BredDbgState* dbg) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    if (mi_send_and_wait(ctx, dbg, "-break-delete", &res, 2000))
        bred_mi_record_free(&res);
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        BredDbgBreakpoint* bp = &dbg->bps[i];
        char               cmd[BRED_PATH_CAP + 96u];
        const char*        target_file = bp->remote_file[0] ? bp->remote_file : bp->file;
        snprintf(cmd, sizeof(cmd), "-break-insert %s%s:%zu", bp->enabled ? "" : "-d ", target_file, bp->line);
        if (mi_send_and_wait(ctx, dbg, cmd, &res, 3000) && strcmp(res.rec_class, "done") == 0) {
            const BredMiValue* bkt = bred_mi_get(res.results, "bkpt");
            const char*        num = bred_mi_get_str(bkt, "number");
            if (num)
                bp->backend_id = strtoll(num, nullptr, 10);
            bp->verified = true;
            if (bp->condition[0] && !bp->is_scheme_cond && bp->backend_id > 0) {
                char ccmd[BRED_DBG_VALUE_CAP + 64u];
                snprintf(ccmd, sizeof(ccmd), "-break-condition %" PRId64 " %s", bp->backend_id, bp->condition);
                BredMiRecord cres = {0};
                if (mi_send_and_wait(ctx, dbg, ccmd, &cres, 2000))
                    bred_mi_record_free(&cres);
            }
        }
        bred_mi_record_free(&res);
    }
    return true;
}

static bool mi_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    BredMiCtx*        ctx    = be->ctx;
    const char* const argv[] = {ctx->exe, "--nx", "--quiet", "--interpreter=mi3", nullptr};
    if (!bred_dbg_proc_spawn(&ctx->proc, argv, cfg->cwd[0] ? cfg->cwd : nullptr, false)) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "failed to spawn gdb: %.200s", ctx->exe);
        return false;
    }
    mi_clear_varobjs(ctx);
    BredMiRecord res = {0};
    char         cmd[BRED_PATH_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "-file-exec-and-symbols \"%s\"", cfg->program);
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 5000) || strcmp(res.rec_class, "error") == 0) {
        const char* msg = bred_mi_get_str(res.results, "msg");
        snprintf(dbg->last_error, sizeof(dbg->last_error), "%s", msg ? msg : "gdb failed to load binary");
        bred_mi_record_free(&res);
        return false;
    }
    bred_mi_record_free(&res);
    if (cfg->args[0]) {
        snprintf(cmd, sizeof(cmd), "-exec-arguments %s", cfg->args);
        if (mi_send_and_wait(ctx, dbg, cmd, &res, 2000))
            bred_mi_record_free(&res);
    }
    (void)mi_sync_bps(be, dbg);
    const char* run_cmd = cfg->stop_on_entry ? "-exec-run --start" : "-exec-run";
    if (!mi_send_and_wait(ctx, dbg, run_cmd, &res, 5000))
        return false;
    bool ok = (strcmp(res.rec_class, "running") == 0 || strcmp(res.rec_class, "done") == 0);
    bred_mi_record_free(&res);
    if (ok && dbg->state == BRED_DBG_LAUNCHING)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return ok;
}

static bool mi_attach(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    BredMiCtx*        ctx    = be->ctx;
    const char* const argv[] = {ctx->exe, "--nx", "--quiet", "--interpreter=mi3", nullptr};
    if (!bred_dbg_proc_spawn(&ctx->proc, argv, nullptr, false))
        return false;
    BredMiRecord res = {0};
    char         cmd[128];
    snprintf(cmd, sizeof(cmd), "-target-attach %" PRId64, cfg->attach_pid);
    bool ok = mi_send_and_wait(ctx, dbg, cmd, &res, 5000) && strcmp(res.rec_class, "error") != 0;
    bred_mi_record_free(&res);
    return ok;
}

static void mi_stop(BredDbgBackend* be, BredDbgState* dbg) {
    BredMiCtx* ctx = be->ctx;
    (void)dbg;
    if (ctx->proc.running) {
        (void)bred_dbg_proc_write_all(&ctx->proc, "-gdb-exit\n", 10u);
    }
    bred_dbg_proc_stop(&ctx->proc);
    mi_clear_varobjs(ctx);
    ctx->rx_len = 0;
    if (ctx->rx_buf)
        ctx->rx_buf[0] = '\0';
}

static bool mi_exec_simple(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    bool         ok  = mi_send_and_wait(ctx, dbg, cmd, &res, 4000) && strcmp(res.rec_class, "error") != 0;
    bred_mi_record_free(&res);
    if (ok && dbg->state == BRED_DBG_STOPPED)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return ok;
}

static bool mi_cont(BredDbgBackend* be, BredDbgState* dbg) {
    return mi_exec_simple(be, dbg, "-exec-continue");
}
static bool mi_step_over(BredDbgBackend* be, BredDbgState* dbg) {
    return mi_exec_simple(be, dbg, "-exec-next");
}
static bool mi_step_into(BredDbgBackend* be, BredDbgState* dbg) {
    return mi_exec_simple(be, dbg, "-exec-step");
}
static bool mi_step_out(BredDbgBackend* be, BredDbgState* dbg) {
    return mi_exec_simple(be, dbg, "-exec-finish");
}
static bool mi_pause(BredDbgBackend* be, BredDbgState* dbg) {
    BredMiCtx* ctx = be->ctx;
    (void)dbg;
    return bred_dbg_proc_interrupt(&ctx->proc);
}

static bool mi_threads(BredDbgBackend* be, BredDbgState* dbg) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    if (!mi_send_and_wait(ctx, dbg, "-thread-info", &res, 3000))
        return false;
    const BredMiValue* list = bred_mi_get(res.results, "threads");
    if (list && list->kind == BRED_MI_VAL_LIST && list->item_count > 0) {
        free(dbg->threads);
        dbg->threads      = calloc(list->item_count, sizeof(BredDbgThread));
        dbg->thread_count = 0;
        for (size_t i = 0; i < list->item_count && dbg->threads; ++i) {
            const BredMiValue* t  = list->items[i];
            const char*        id = bred_mi_get_str(t, "id");
            const char*        nm = bred_mi_get_str(t, "name");
            const char*        st = bred_mi_get_str(t, "state");
            BredDbgThread      dt = {.id = id ? strtoll(id, nullptr, 10) : (int64_t)(i + 1u)};
            snprintf(dt.name, sizeof(dt.name), "%s", nm ? nm : "thread");
            dt.stopped                        = st && strcmp(st, "stopped") == 0;
            dbg->threads[dbg->thread_count++] = dt;
        }
        const char* cur = bred_mi_get_str(res.results, "current-thread-id");
        if (cur)
            dbg->active_thread_id = strtoll(cur, nullptr, 10);
    }
    bred_mi_record_free(&res);
    return true;
}

static bool mi_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    char         cmd[128];
    snprintf(cmd, sizeof(cmd), "-stack-list-frames --thread %" PRId64, thread_id > 0 ? thread_id : 1);
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 3000)) {
        if (!mi_send_and_wait(ctx, dbg, "-stack-list-frames", &res, 3000))
            return false;
    }
    const BredMiValue* stack = bred_mi_get(res.results, "stack");
    if (stack && stack->kind == BRED_MI_VAL_LIST) {
        free(dbg->frames);
        dbg->frames      = stack->pair_count > 0 ? calloc(stack->pair_count, sizeof(BredDbgFrame)) : nullptr;
        dbg->frame_count = 0;
        for (size_t i = 0; i < stack->pair_count && dbg->frames; ++i) {
            const BredMiValue* f    = stack->pairs[i].val;
            const char*        lvl  = bred_mi_get_str(f, "level");
            const char*        fn   = bred_mi_get_str(f, "func");
            const char*        full = bred_mi_get_str(f, "fullname");
            const char*        file = bred_mi_get_str(f, "file");
            const char*        ln   = bred_mi_get_str(f, "line");
            const char*        addr = bred_mi_get_str(f, "addr");
            BredDbgFrame       df   = {
                .index = i,
                .id    = lvl ? strtoll(lvl, nullptr, 10) : (int64_t)i,
                .line  = ln ? (size_t)strtoul(ln, nullptr, 10) : 0u,
                .addr  = addr ? (uint64_t)strtoull(addr, nullptr, 16) : 0ULL,
            };
            snprintf(df.func, sizeof(df.func), "%s", fn ? fn : "??");
            snprintf(df.raw_file, sizeof(df.raw_file), "%s", full ? full : (file ? file : ""));
            dbg->frames[dbg->frame_count++] = df;
        }
    }
    bred_mi_record_free(&res);
    return true;
}

static bool mi_locals(BredDbgBackend* be, BredDbgState* dbg, int64_t frame_id) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    char         cmd[128];
    snprintf(cmd, sizeof(cmd), "-stack-select-frame %" PRId64, frame_id);
    if (mi_send_and_wait(ctx, dbg, cmd, &res, 2000))
        bred_mi_record_free(&res);
    if (!mi_send_and_wait(ctx, dbg, "-stack-list-variables --all-values", &res, 3000))
        return false;
    const BredMiValue* vars = bred_mi_get(res.results, "variables");
    if (vars && vars->kind == BRED_MI_VAL_LIST) {
        BredDbgVar* old = dbg->locals;
        size_t      oc  = dbg->local_count;
        BredDbgVar* nv  = vars->item_count > 0 ? calloc(vars->item_count, sizeof(BredDbgVar)) : nullptr;
        size_t      nc  = 0;
        for (size_t i = 0; i < vars->item_count && nv; ++i) {
            const BredMiValue* it  = vars->items[i];
            const char*        nm  = bred_mi_get_str(it, "name");
            const char*        val = bred_mi_get_str(it, "value");
            const char*        ty  = bred_mi_get_str(it, "type");
            if (!nm)
                continue;
            snprintf(nv[nc].name, sizeof(nv[nc].name), "%s", nm);
            snprintf(nv[nc].eval_expr, sizeof(nv[nc].eval_expr), "%s", nm);
            snprintf(nv[nc].type_name, sizeof(nv[nc].type_name), "%s", ty ? ty : "");
            snprintf(nv[nc].raw_val, sizeof(nv[nc].raw_val), "%s", val ? val : "");
            bred_dbg_parse_value_meta(&nv[nc]);
            nc++;
        }
        bred_dbg_record_prev_locals(old, oc, nv, nc);
        bred_dbg_vars_free(old, oc);
        dbg->locals      = nv;
        dbg->local_count = nc;
        dbg->local_cap   = nc;
    }
    bred_mi_record_free(&res);
    return true;
}

static void mi_synth_child_expr(const BredDbgVar* parent, BredDbgVar* child) {
    if (!parent || !parent->eval_expr[0] || !child || !child->name[0])
        return;
    if (child->name[0] == '[') {
        snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s)%.64s", parent->eval_expr, child->name);
    } else if (isdigit((unsigned char)child->name[0]) && parent->val_kind == BRED_DBG_VAL_ARRAY) {
        snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s)[%.64s]", parent->eval_expr, child->name);
    } else if (parent->val_kind == BRED_DBG_VAL_POINTER) {
        if (child->name[0] == '*')
            snprintf(child->eval_expr, sizeof(child->eval_expr), "*(%.180s)", parent->eval_expr);
        else
            snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s)->%.64s", parent->eval_expr, child->name);
    } else {
        snprintf(child->eval_expr, sizeof(child->eval_expr), "(%.180s).%.64s", parent->eval_expr, child->name);
    }
}

static bool mi_expand_var(BredDbgBackend* be, BredDbgState* dbg, BredDbgVar* var) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    if (!var || !var->eval_expr[0])
        return false;
    char cmd[BRED_DBG_VALUE_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "-var-create - * %s", var->eval_expr);
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 3000) || strcmp(res.rec_class, "done") != 0) {
        bred_mi_record_free(&res);
        return false;
    }
    const char* vname = bred_mi_get_str(res.results, "name");
    if (!vname) {
        bred_mi_record_free(&res);
        return false;
    }
    const char* nchild_s = bred_mi_get_str(res.results, "numchild");
    size_t      nchild   = nchild_s ? (size_t)strtoull(nchild_s, nullptr, 10) : 0u;
    char        owned[128];
    snprintf(owned, sizeof(owned), "%s", vname);
    var->var_ref = mi_register_varobj(ctx, owned);
    bred_mi_record_free(&res);

    size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(dbg);
    if (psize == 0u)
        psize = BRED_DBG_DEFAULT_PAGE_SIZE;
    if (nchild > 0u && (var->val_kind == BRED_DBG_VAL_ARRAY || nchild > var->total_children))
        var->total_children = nchild;
    size_t start     = var->page_offset;
    bool   use_range = (var->val_kind == BRED_DBG_VAL_ARRAY || var->total_children > psize || start > 0u);
    if (use_range)
        snprintf(cmd, sizeof(cmd), "-var-list-children --all-values %s %zu %zu", owned, start, start + psize);
    else
        snprintf(cmd, sizeof(cmd), "-var-list-children --all-values %s", owned);
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 3000))
        return false;
    const BredMiValue* ch = bred_mi_get(res.results, "children");
    if (ch && ch->kind == BRED_MI_VAL_LIST && ch->pair_count > 0) {
        bred_dbg_var_free_children(var);
        var->children    = calloc(ch->pair_count, sizeof(BredDbgVar));
        var->child_count = 0;
        var->child_cap   = ch->pair_count;
        for (size_t i = 0; i < ch->pair_count && var->children; ++i) {
            const BredMiValue* c  = ch->pairs[i].val;
            const char*        ex = bred_mi_get_str(c, "exp");
            const char*        vl = bred_mi_get_str(c, "value");
            const char*        ty = bred_mi_get_str(c, "type");
            const char*        cn = bred_mi_get_str(c, "numchild");
            if (!ex)
                continue;
            BredDbgVar* dst = &var->children[var->child_count++];
            snprintf(dst->name, sizeof(dst->name), "%s", ex);
            mi_synth_child_expr(var, dst);
            snprintf(dst->type_name, sizeof(dst->type_name), "%s", ty ? ty : "");
            snprintf(dst->raw_val, sizeof(dst->raw_val), "%s", vl ? vl : "");
            if (cn) {
                size_t cnum = (size_t)strtoull(cn, nullptr, 10);
                if (cnum > 0u) {
                    dst->has_children   = true;
                    dst->total_children = cnum;
                }
            }
            bred_dbg_parse_value_meta(dst);
        }
    }
    var->page_size      = psize;
    var->has_more_pages = (var->total_children > 0u) ? (start + var->child_count < var->total_children)
                                                     : (use_range && var->child_count >= psize);
    bred_mi_record_free(&res);
    return true;
}

static bool mi_eval_expr(BredDbgBackend* be,
                         BredDbgState*   dbg,
                         int64_t         frame_id,
                         const char*     expr,
                         char*           out_val,
                         size_t          val_cap,
                         char*           out_type,
                         size_t          type_cap,
                         char*           out_err,
                         size_t          err_cap) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    (void)frame_id;
    (void)out_type;
    (void)type_cap;
    char cmd[BRED_PATH_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "-data-evaluate-expression \"%s\"", expr);
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 3000)) {
        snprintf(out_err, err_cap, "timeout evaluating expression");
        return false;
    }
    if (strcmp(res.rec_class, "done") == 0) {
        const char* val = bred_mi_get_str(res.results, "value");
        snprintf(out_val, val_cap, "%s", val ? val : "");
        bred_mi_record_free(&res);
        return true;
    }
    const char* msg = bred_mi_get_str(res.results, "msg");
    snprintf(out_err, err_cap, "%s", msg ? msg : "gdb evaluation failed");
    bred_mi_record_free(&res);
    return false;
}

static bool mi_eval_var(BredDbgBackend* be,
                        BredDbgState*   dbg,
                        int64_t         frame_id,
                        const char*     expr,
                        BredDbgVar*     out_var,
                        char*           out_err,
                        size_t          err_cap) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    (void)frame_id;
    char cmd[BRED_PATH_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "-var-create - * %s", expr);
    if (mi_send_and_wait(ctx, dbg, cmd, &res, 3000) && strcmp(res.rec_class, "done") == 0) {
        const char* val      = bred_mi_get_str(res.results, "value");
        const char* ty       = bred_mi_get_str(res.results, "type");
        const char* vname    = bred_mi_get_str(res.results, "name");
        const char* nchild_s = bred_mi_get_str(res.results, "numchild");
        size_t      nchild   = nchild_s ? (size_t)strtoull(nchild_s, nullptr, 10) : 0u;
        snprintf(out_var->raw_val, sizeof(out_var->raw_val), "%s", val ? val : "");
        snprintf(out_var->type_name, sizeof(out_var->type_name), "%s", ty ? ty : "");
        if (vname)
            out_var->var_ref = mi_register_varobj(ctx, vname);
        if (nchild > 0u) {
            out_var->has_children   = true;
            out_var->total_children = nchild;
        }
        bred_dbg_parse_value_meta(out_var);
        bred_mi_record_free(&res);
        return true;
    }
    bred_mi_record_free(&res);
    char val[BRED_DBG_VALUE_CAP]  = {0};
    char type[BRED_DBG_SHORT_CAP] = {0};
    if (!mi_eval_expr(be, dbg, frame_id, expr, val, sizeof(val), type, sizeof(type), out_err, err_cap))
        return false;
    snprintf(out_var->raw_val, sizeof(out_var->raw_val), "%s", val);
    snprintf(out_var->type_name, sizeof(out_var->type_name), "%s", type);
    bred_dbg_parse_value_meta(out_var);
    return true;
}

static bool
mi_read_memory(BredDbgBackend* be, BredDbgState* dbg, const char* addr_expr, size_t size, BredDbgMemView* out_view) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    char         cmd[BRED_DBG_SHORT_CAP + 64u];
    snprintf(cmd, sizeof(cmd), "-data-read-memory-bytes %s %zu", addr_expr, size);
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 3000) || strcmp(res.rec_class, "done") != 0) {
        bred_mi_record_free(&res);
        return false;
    }
    const BredMiValue* mem = bred_mi_get(res.results, "memory");
    if (mem && mem->item_count > 0) {
        const BredMiValue* seg  = mem->items[0];
        const char*        hex  = bred_mi_get_str(seg, "contents");
        const char*        base = bred_mi_get_str(seg, "begin");
        if (hex) {
            size_t hlen = strlen(hex) / 2u;
            free(out_view->bytes);
            out_view->bytes = calloc(hlen > 0 ? hlen : 1u, 1u);
            if (out_view->bytes) {
                for (size_t i = 0; i < hlen; ++i) {
                    unsigned byte = 0;
                    if (sscanf(hex + i * 2u, "%02x", &byte) == 1)
                        out_view->bytes[i] = (uint8_t)byte;
                }
                out_view->len       = hlen;
                out_view->base_addr = base ? (uint64_t)strtoull(base, nullptr, 16) : 0ULL;
                snprintf(out_view->addr_expr, sizeof(out_view->addr_expr), "%s", addr_expr);
                out_view->valid = true;
            }
        }
    }
    bred_mi_record_free(&res);
    return out_view->valid;
}

static bool mi_registers(BredDbgBackend* be, BredDbgState* dbg) {
    BredMiCtx*   ctx  = be->ctx;
    BredMiRecord nres = {0};
    BredMiRecord vres = {0};
    if (!mi_send_and_wait(ctx, dbg, "-data-list-register-names", &nres, 3000))
        return false;
    if (!mi_send_and_wait(ctx, dbg, "-data-list-register-values x", &vres, 3000)) {
        bred_mi_record_free(&nres);
        return false;
    }
    const BredMiValue* names = bred_mi_get(nres.results, "register-names");
    const BredMiValue* vals  = bred_mi_get(vres.results, "register-values");
    if (names && vals && vals->item_count > 0) {
        BredDbgRegister* old = dbg->regs;
        size_t           oc  = dbg->reg_count;
        BredDbgRegister* nr  = calloc(vals->item_count, sizeof(BredDbgRegister));
        size_t           nc  = 0;
        for (size_t i = 0; i < vals->item_count && nr; ++i) {
            const char* num_s = bred_mi_get_str(vals->items[i], "number");
            const char* val_s = bred_mi_get_str(vals->items[i], "value");
            size_t      idx   = num_s ? (size_t)strtoul(num_s, nullptr, 10) : 0u;
            if (idx < names->item_count && names->items[idx]->str && names->items[idx]->str[0]) {
                snprintf(nr[nc].name, sizeof(nr[nc].name), "%s", names->items[idx]->str);
                snprintf(nr[nc].value, sizeof(nr[nc].value), "%s", val_s ? val_s : "");
                nc++;
            }
        }
        bred_dbg_record_prev_regs(old, oc, nr, nc);
        free(old);
        dbg->regs      = nr;
        dbg->reg_count = nc;
        dbg->reg_cap   = nc;
    }
    bred_mi_record_free(&nres);
    bred_mi_record_free(&vres);
    return true;
}

static bool mi_disasm(BredDbgBackend* be, BredDbgState* dbg, uint64_t addr, size_t count) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    char         cmd[160];
    snprintf(cmd,
             sizeof(cmd),
             "-data-disassemble -s 0x%" PRIx64 " -e 0x%" PRIx64 " -- 0",
             addr,
             addr + (uint64_t)(count * 4u));
    if (!mi_send_and_wait(ctx, dbg, cmd, &res, 3000))
        return false;
    const BredMiValue* insns = bred_mi_get(res.results, "asm_insns");
    if (insns && insns->item_count > 0) {
        free(dbg->disasm);
        dbg->disasm       = calloc(insns->item_count, sizeof(BredDbgDisasmLine));
        dbg->disasm_count = 0;
        for (size_t i = 0; i < insns->item_count && dbg->disasm; ++i) {
            const BredMiValue* it                = insns->items[i];
            const char*        a                 = bred_mi_get_str(it, "address");
            const char*        tx                = bred_mi_get_str(it, "inst");
            uint64_t           av                = a ? (uint64_t)strtoull(a, nullptr, 16) : 0ULL;
            dbg->disasm[dbg->disasm_count].addr  = av;
            dbg->disasm[dbg->disasm_count].is_pc = (av == addr);
            snprintf(dbg->disasm[dbg->disasm_count].text, sizeof(dbg->disasm[0].text), "%s", tx ? tx : "");
            dbg->disasm_count++;
        }
    }
    bred_mi_record_free(&res);
    return true;
}

static bool mi_console(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    BredMiCtx*   ctx = be->ctx;
    BredMiRecord res = {0};
    char         full[BRED_PATH_CAP + 64u];
    snprintf(full, sizeof(full), "-interpreter-exec console \"%s\"", cmd);
    bool ok = mi_send_and_wait(ctx, dbg, full, &res, 3000);
    bred_mi_record_free(&res);
    return ok;
}

static void mi_destroy(BredDbgBackend* be) {
    if (!be)
        return;
    BredMiCtx* ctx = be->ctx;
    if (ctx) {
        bred_dbg_proc_stop(&ctx->proc);
        mi_clear_varobjs(ctx);
        free(ctx->rx_buf);
        free(ctx);
    }
    free(be);
}

static const BredDbgBackendVTable GDB_MI_VT = {
    .name              = "gdb-mi",
    .kind              = BRED_DBG_BACKEND_GDB_MI,
    .launch            = mi_launch,
    .attach            = mi_attach,
    .stop              = mi_stop,
    .restart           = nullptr,
    .poll              = mi_poll,
    .cont              = mi_cont,
    .pause             = mi_pause,
    .step_over         = mi_step_over,
    .step_into         = mi_step_into,
    .step_out          = mi_step_out,
    .sync_breakpoints  = mi_sync_bps,
    .refresh_threads   = mi_threads,
    .refresh_stack     = mi_stack,
    .refresh_locals    = mi_locals,
    .expand_var        = mi_expand_var,
    .eval_expr         = mi_eval_expr,
    .eval_var          = mi_eval_var,
    .read_memory       = mi_read_memory,
    .refresh_registers = mi_registers,
    .refresh_disasm    = mi_disasm,
    .send_console      = mi_console,
    .destroy           = mi_destroy,
};

BredDbgBackend* bred_dbg_gdb_mi_backend_create(const char* exe_path) {
    BredDbgBackend* be  = calloc(1u, sizeof(*be));
    BredMiCtx*      ctx = calloc(1u, sizeof(*ctx));
    if (!be || !ctx) {
        free(be);
        free(ctx);
        return nullptr;
    }
    bred_dbg_proc_init(&ctx->proc);
    ctx->next_token   = 1u;
    ctx->next_var_ref = 1u;
    snprintf(ctx->exe, sizeof(ctx->exe), "%s", (exe_path && exe_path[0]) ? exe_path : "gdb");
    be->vt  = &GDB_MI_VT;
    be->ctx = ctx;
    return be;
}
