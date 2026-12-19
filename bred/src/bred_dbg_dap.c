#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg_backends.h>
#include <bred/bred_dbg_sourcemap.h>
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/json/json.h>
#include <time.h>

/* ── Portable ASCII Case-Insensitive Helpers ─────────────────────────────── */

static bool dap_strncaseeq(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (tolower(ca) != tolower(cb))
            return false;
        if (ca == '\0')
            return true;
    }
    return true;
}

static bool dap_contains_ci(const char* hay, const char* needle) {
    if (!hay || !needle || !needle[0])
        return false;
    size_t nlen = strlen(needle);
    for (const char* p = hay; *p; ++p) {
        if (dap_strncaseeq(p, needle, nlen))
            return true;
    }
    return false;
}

/* ── DAP Content-Length Framing ──────────────────────────────────────────── */

bool bred_dap_extract_frame(char* buf, size_t* buf_len, char** out_json, size_t* out_json_len) {
    if (!buf || !buf_len || !out_json || !out_json_len)
        return false;
    *out_json     = nullptr;
    *out_json_len = 0;
    if (*buf_len == 0)
        return false;

    const char* hdr_end = strstr(buf, "\r\n\r\n");
    size_t      sep_len = 4u;
    if (!hdr_end) {
        hdr_end = strstr(buf, "\n\n");
        sep_len = 2u;
    }
    if (!hdr_end)
        return false;

    size_t      hdr_len     = (size_t)(hdr_end - buf);
    const char* cl          = nullptr;
    size_t      content_len = 0u;
    for (size_t i = 0; i < hdr_len; ++i) {
        if ((i == 0 || buf[i - 1] == '\n') && (hdr_len - i >= 15u) &&
            dap_strncaseeq(buf + i, "Content-Length:", 15u)) {
            cl = buf + i + 15u;
            break;
        }
    }
    if (!cl) {
        /* Drop malformed header block to avoid stalling stream. */
        size_t drop = hdr_len + sep_len;
        memmove(buf, buf + drop, *buf_len - drop);
        *buf_len -= drop;
        buf[*buf_len] = '\0';
        return false;
    }
    while (*cl == ' ' || *cl == '\t')
        cl++;
    content_len = (size_t)strtoull(cl, nullptr, 10);

    size_t total = hdr_len + sep_len + content_len;
    if (*buf_len < total)
        return false;

    char* json = malloc(content_len + 1u);
    if (!json)
        return false;
    memcpy(json, buf + hdr_len + sep_len, content_len);
    json[content_len] = '\0';

    memmove(buf, buf + total, *buf_len - total);
    *buf_len -= total;
    buf[*buf_len] = '\0';

    *out_json     = json;
    *out_json_len = content_len;
    return true;
}

bool bred_dap_parse_stop_reason(const char* reason_str, BredDbgStopReason* out) {
    if (!out)
        return false;
    *out = BRED_DBG_STOP_PAUSE;
    if (!reason_str || !reason_str[0])
        return false;
    if (strcmp(reason_str, "breakpoint") == 0)
        *out = BRED_DBG_STOP_BREAKPOINT;
    else if (strcmp(reason_str, "step") == 0)
        *out = BRED_DBG_STOP_STEP;
    else if (strcmp(reason_str, "pause") == 0)
        *out = BRED_DBG_STOP_PAUSE;
    else if (strcmp(reason_str, "exception") == 0)
        *out = BRED_DBG_STOP_EXCEPTION;
    else if (strcmp(reason_str, "entry") == 0)
        *out = BRED_DBG_STOP_ENTRY;
    else if (strcmp(reason_str, "signal") == 0)
        *out = BRED_DBG_STOP_SIGNAL;
    else
        return false;
    return true;
}

/* ── DAP Backend State & Helpers ─────────────────────────────────────────── */

typedef struct {
    char        exe[BRED_PATH_CAP];
    bool        is_gdb_dap;
    BredDbgProc proc;
    char*       rx_buf;
    size_t      rx_len;
    size_t      rx_cap;
    int64_t     next_seq;
    int64_t     launch_seq;
    bool        launch_done;
    bool        launch_ok;
    char        launch_err[BRED_DBG_MSG_CAP];
    bool        initialized;
    bool        config_done;
    char**      synced_bp_files;
    size_t      synced_bp_file_count;
} BredDapCtx;

static void dap_clear_synced_bp_files(BredDapCtx* ctx) {
    if (!ctx)
        return;
    for (size_t i = 0; i < ctx->synced_bp_file_count; ++i)
        free(ctx->synced_bp_files[i]);
    free(ctx->synced_bp_files);
    ctx->synced_bp_files      = nullptr;
    ctx->synced_bp_file_count = 0;
}

static void dap_add_unique_path(char*** list, size_t* count, const char* path) {
    if (!path || !path[0])
        return;
    for (size_t i = 0; i < *count; ++i) {
        if (strcmp((*list)[i], path) == 0)
            return;
    }
    size_t len  = strlen(path);
    char*  copy = malloc(len + 1u);
    if (!copy)
        return;
    memcpy(copy, path, len + 1u);
    char** grown = realloc(*list, (*count + 1u) * sizeof(char*));
    if (!grown) {
        free(copy);
        return;
    }
    *list               = grown;
    (*list)[(*count)++] = copy;
}

static bool dap_rx_append(BredDapCtx* ctx, const char* data, size_t n) {
    if (ctx->rx_len + n + 1u > ctx->rx_cap) {
        size_t next = ctx->rx_cap ? ctx->rx_cap * 2u : 8192u;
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

static void dap_drain_rx(BredDapCtx* ctx, BredDbgState* dbg) {
    char chunk[4096];
    for (int iter = 0; iter < 16; ++iter) {
        ptrdiff_t n = bred_dbg_proc_read_stdout(&ctx->proc, chunk, sizeof(chunk));
        if (n > 0)
            (void)dap_rx_append(ctx, chunk, (size_t)n);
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

static const char* dap_json_str(const SummaJsonValue* obj, const char* key) {
    const SummaJsonValue* v = summa_json_object_get(obj, key);
    return (v && v->type == SUMMA_JSON_STRING && v->as.string.data) ? v->as.string.data : nullptr;
}

static double dap_json_num(const SummaJsonValue* obj, const char* key, double fallback) {
    const SummaJsonValue* v = summa_json_object_get(obj, key);
    return (v && v->type == SUMMA_JSON_NUMBER) ? v->as.number : fallback;
}

static bool dap_json_bool(const SummaJsonValue* obj, const char* key, bool fallback) {
    const SummaJsonValue* v = summa_json_object_get(obj, key);
    return (v && v->type == SUMMA_JSON_BOOL) ? v->as.boolean : fallback;
}

static bool dap_send_msg(BredDapCtx* ctx, const char* command, SummaJsonValue* args_owned, int64_t* out_seq) {
    int64_t        seq = ctx->next_seq++;
    SummaJsonValue req = summa_json_object();
    (void)summa_json_object_set(&req, "seq", summa_json_number((double)seq));
    (void)summa_json_object_set(&req, "type", summa_json_string("request"));
    (void)summa_json_object_set(&req, "command", summa_json_string(command));
    if (args_owned) {
        (void)summa_json_object_set(&req, "arguments", *args_owned);
    }
    SummaJsonStringResult ser = summa_json_stringify(&req, false);
    summa_json_free(&req);
    if (!ser.ok || !ser.data)
        return false;

    char hdr[64];
    int  hn = snprintf(hdr, sizeof(hdr), "Content-Length: %zu\r\n\r\n", ser.len);
    bool ok = (hn > 0) && bred_dbg_proc_write_all(&ctx->proc, hdr, (size_t)hn) &&
              bred_dbg_proc_write_all(&ctx->proc, ser.data, ser.len);
    free(ser.data);
    if (out_seq)
        *out_seq = seq;
    return ok;
}

static void dap_handle_event(BredDapCtx* ctx, BredDbgState* dbg, const SummaJsonValue* msg) {
    const char*           ev   = dap_json_str(msg, "event");
    const SummaJsonValue* body = summa_json_object_get(msg, "body");
    if (!ev)
        return;
    if (strcmp(ev, "initialized") == 0) {
        ctx->initialized = true;
    } else if (strcmp(ev, "stopped") == 0) {
        BredDbgStopReason sr = BRED_DBG_STOP_PAUSE;
        (void)bred_dap_parse_stop_reason(dap_json_str(body, "reason"), &sr);
        int64_t tid = (int64_t)dap_json_num(body, "threadId", (double)dbg->active_thread_id);
        if (tid > 0)
            dbg->active_thread_id = tid;
        bred_dbg_notify_stopped(dbg, sr);
    } else if (strcmp(ev, "continued") == 0) {
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    } else if (strcmp(ev, "output") == 0) {
        const char* cat = dap_json_str(body, "category");
        const char* out = dap_json_str(body, "output");
        if (out && dbg->host_editor) {
            if (cat && (strcmp(cat, "stdout") == 0 || strcmp(cat, "stderr") == 0))
                bred_dbg_output_append(dbg->host_editor, out, strlen(out));
            else
                bred_dbg_console_append(dbg->host_editor, out, strlen(out));
        }
    } else if (strcmp(ev, "exited") == 0) {
        int code = (int)dap_json_num(body, "exitCode", 0.0);
        bred_dbg_notify_exited(dbg, code);
    } else if (strcmp(ev, "terminated") == 0) {
        if (dbg->state != BRED_DBG_EXITED)
            bred_dbg_notify_exited(dbg, dbg->exit_code);
    }
}

static void dap_record_response(BredDapCtx* ctx, const SummaJsonValue* msg) {
    if (!ctx || !msg || ctx->launch_seq <= 0)
        return;
    int64_t rseq = (int64_t)dap_json_num(msg, "request_seq", -1.0);
    if (rseq == ctx->launch_seq) {
        ctx->launch_done = true;
        ctx->launch_ok   = dap_json_bool(msg, "success", true);
        if (!ctx->launch_ok) {
            const char* em = dap_json_str(msg, "message");
            snprintf(ctx->launch_err, sizeof(ctx->launch_err), "%.255s", em ? em : "DAP launch failed");
        }
    }
}

static bool
dap_wait_response(BredDapCtx* ctx, BredDbgState* dbg, int64_t target_seq, SummaJsonResult* out_resp, int timeout_ms) {
    if (out_resp)
        memset(out_resp, 0, sizeof(*out_resp));
    int elapsed = 0;
    while (elapsed < timeout_ms) {
        dap_drain_rx(ctx, dbg);
        char*  json = nullptr;
        size_t jlen = 0;
        while (ctx->rx_buf && bred_dap_extract_frame(ctx->rx_buf, &ctx->rx_len, &json, &jlen)) {
            SummaJsonResult parsed = summa_json_parse(json, jlen);
            free(json);
            if (!parsed.ok)
                continue;
            const char* mtype = dap_json_str(&parsed.value, "type");
            if (mtype && strcmp(mtype, "event") == 0) {
                dap_handle_event(ctx, dbg, &parsed.value);
                summa_json_free(&parsed.value);
                continue;
            }
            if (mtype && strcmp(mtype, "response") == 0) {
                dap_record_response(ctx, &parsed.value);
                int64_t rseq = (int64_t)dap_json_num(&parsed.value, "request_seq", -1.0);
                if (rseq == target_seq) {
                    if (out_resp)
                        *out_resp = parsed;
                    else
                        summa_json_free(&parsed.value);
                    return true;
                }
            }
            summa_json_free(&parsed.value);
        }
        int code = 0;
        if (!bred_dbg_proc_is_alive(&ctx->proc, &code) && ctx->rx_len == 0) {
            bred_dbg_notify_exited(dbg, code);
            return false;
        }
        struct timespec ts = {0, 5000000L};
        (void)nanosleep(&ts, nullptr);
        elapsed += 5;
    }
    return false;
}

static bool dap_request(
    BredDapCtx* ctx, BredDbgState* dbg, const char* cmd, SummaJsonValue* args, SummaJsonResult* out, int timeout_ms) {
    int64_t seq = 0;
    if (!dap_send_msg(ctx, cmd, args, &seq))
        return false;
    return dap_wait_response(ctx, dbg, seq, out, timeout_ms);
}

static bool dap_poll(BredDbgBackend* be, BredDbgState* dbg) {
    BredDapCtx* ctx = be->ctx;
    if (!ctx->proc.running)
        return false;
    bool changed = false;
    dap_drain_rx(ctx, dbg);
    char*  json = nullptr;
    size_t jlen = 0;
    while (ctx->rx_buf && bred_dap_extract_frame(ctx->rx_buf, &ctx->rx_len, &json, &jlen)) {
        SummaJsonResult parsed = summa_json_parse(json, jlen);
        free(json);
        if (!parsed.ok)
            continue;
        const char* mtype = dap_json_str(&parsed.value, "type");
        if (mtype && strcmp(mtype, "event") == 0) {
            dap_handle_event(ctx, dbg, &parsed.value);
            changed = true;
        } else if (mtype && strcmp(mtype, "response") == 0) {
            dap_record_response(ctx, &parsed.value);
        }
        summa_json_free(&parsed.value);
    }
    int code = 0;
    if (!bred_dbg_proc_is_alive(&ctx->proc, &code)) {
        if (dbg->state != BRED_DBG_EXITED && dbg->state != BRED_DBG_IDLE)
            bred_dbg_notify_exited(dbg, code);
        changed = true;
    }
    return changed;
}

static bool dap_find_symlink_alias(const char* path, char* out, size_t cap) {
    if (!path || !path[0] || !out || cap == 0u)
        return false;
    out[0] = '\0';
    if (strncmp(path, "/private/tmp/", 13u) == 0) {
        snprintf(out, cap, "/tmp/%s", path + 13u);
        if (bred_dbg_paths_same_file(path, out))
            return true;
    } else if (strncmp(path, "/private/var/", 13u) == 0) {
        snprintf(out, cap, "/var/%s", path + 13u);
        if (bred_dbg_paths_same_file(path, out))
            return true;
    } else if (strncmp(path, "/tmp/", 5u) == 0) {
        snprintf(out, cap, "/private/tmp/%s", path + 5u);
        if (bred_dbg_paths_same_file(path, out))
            return true;
    } else if (strncmp(path, "/var/", 5u) == 0) {
        snprintf(out, cap, "/private/var/%s", path + 5u);
        if (bred_dbg_paths_same_file(path, out))
            return true;
    }
    char* resolved = realpath(path, nullptr);
    if (resolved && strcmp(resolved, path) != 0 && bred_dbg_paths_same_file(path, resolved)) {
        snprintf(out, cap, "%s", resolved);
        free(resolved);
        return true;
    }
    free(resolved);
    out[0] = '\0';
    return false;
}

static bool dap_send_bps_for_path(BredDapCtx*   ctx,
                                  BredDbgState* dbg,
                                  const char*   req_path,
                                  const char*   match_path,
                                  size_t*       out_verified,
                                  size_t*       out_sent) {
    if (out_verified)
        *out_verified = 0;
    if (out_sent)
        *out_sent = 0;
    SummaJsonValue args = summa_json_object();
    SummaJsonValue src  = summa_json_object();
    (void)summa_json_object_set(&src, "path", summa_json_string(req_path));
    (void)summa_json_object_set(&args, "source", src);

    SummaJsonValue arr        = summa_json_array();
    size_t         bp_in_file = 0;
    for (size_t k = 0; k < dbg->bp_count; ++k) {
        const BredDbgBreakpoint* bp = &dbg->bps[k];
        const char*              kp = bp->remote_file[0] ? bp->remote_file : bp->file;
        if (!bp->enabled || strcmp(kp, match_path) != 0)
            continue;
        SummaJsonValue bobj = summa_json_object();
        (void)summa_json_object_set(&bobj, "line", summa_json_number((double)bp->line));
        if (bp->condition[0] && !bp->is_scheme_cond) {
            (void)summa_json_object_set(&bobj, "condition", summa_json_string(bp->condition));
        }
        (void)summa_json_array_push(&arr, bobj);
        bp_in_file++;
    }
    (void)summa_json_object_set(&args, "breakpoints", arr);
    if (out_sent)
        *out_sent = bp_in_file;

    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "setBreakpoints", &args, &resp, 4000))
        return false;

    const SummaJsonValue* body     = summa_json_object_get(&resp.value, "body");
    const SummaJsonValue* rb       = summa_json_object_get(body, "breakpoints");
    size_t                ri       = 0;
    size_t                verified = 0;
    for (size_t k = 0; k < dbg->bp_count; ++k) {
        BredDbgBreakpoint* bp = &dbg->bps[k];
        const char*        kp = bp->remote_file[0] ? bp->remote_file : bp->file;
        if (!bp->enabled || strcmp(kp, match_path) != 0)
            continue;
        const SummaJsonValue* item = summa_json_array_get(rb, ri++);
        if (item) {
            bp->verified   = dap_json_bool(item, "verified", false);
            bp->backend_id = (int64_t)dap_json_num(item, "id", (double)bp->id);
            if (bp->verified)
                verified++;
        }
    }
    summa_json_free(&resp.value);
    if (out_verified)
        *out_verified = verified;
    return true;
}

static void dap_clear_bps_for_path(BredDapCtx* ctx, BredDbgState* dbg, const char* req_path) {
    SummaJsonValue args = summa_json_object();
    SummaJsonValue src  = summa_json_object();
    (void)summa_json_object_set(&src, "path", summa_json_string(req_path));
    (void)summa_json_object_set(&args, "source", src);
    (void)summa_json_object_set(&args, "breakpoints", summa_json_array());
    SummaJsonResult resp = {0};
    if (dap_request(ctx, dbg, "setBreakpoints", &args, &resp, 2000))
        summa_json_free(&resp.value);
}

static bool dap_sync_bps(BredDbgBackend* be, BredDbgState* dbg) {
    BredDapCtx* ctx = be->ctx;
    if (!ctx->proc.running || dbg->state == BRED_DBG_EXITED || dbg->state == BRED_DBG_IDLE)
        return false;

    for (size_t i = 0; i < dbg->bp_count; ++i) {
        if (!dbg->bps[i].remote_file[0]) {
            (void)bred_dbg_sourcemap_to_remote(
                dbg, dbg->bps[i].file, dbg->bps[i].remote_file, sizeof(dbg->bps[i].remote_file));
        }
    }

    /* Collect union of previously synced files and current breakpoint files so clearing the last BP sends []. */
    char** all_files = nullptr;
    size_t all_count = 0;
    for (size_t i = 0; i < ctx->synced_bp_file_count; ++i) {
        dap_add_unique_path(&all_files, &all_count, ctx->synced_bp_files[i]);
    }
    for (size_t i = 0; i < dbg->bp_count; ++i) {
        const char* path = dbg->bps[i].remote_file[0] ? dbg->bps[i].remote_file : dbg->bps[i].file;
        dap_add_unique_path(&all_files, &all_count, path);
    }

    char** next_synced     = nullptr;
    size_t next_synced_cnt = 0;
    for (size_t fi = 0; fi < all_count; ++fi) {
        const char* path               = all_files[fi];
        const char* used_path          = path;
        char        alt[BRED_PATH_CAP] = {0};
        size_t      bp_in_file         = 0;
        size_t      verified           = 0;
        (void)dap_send_bps_for_path(ctx, dbg, path, path, &verified, &bp_in_file);

        /* Symlink fallback: e.g. /private/tmp/foo.c vs /tmp/foo.c when lldb-dap matches DWARF spelling literally. */
        if (bp_in_file > 0 && verified == 0 && dap_find_symlink_alias(path, alt, sizeof(alt))) {
            size_t alt_verified = 0;
            size_t alt_sent     = 0;
            if (dap_send_bps_for_path(ctx, dbg, alt, path, &alt_verified, &alt_sent) && alt_verified > 0) {
                dap_clear_bps_for_path(ctx, dbg, path);
                for (size_t k = 0; k < dbg->bp_count; ++k) {
                    BredDbgBreakpoint* bp = &dbg->bps[k];
                    const char*        kp = bp->remote_file[0] ? bp->remote_file : bp->file;
                    if (strcmp(kp, path) == 0) {
                        snprintf(bp->remote_file, sizeof(bp->remote_file), "%s", alt);
                    }
                }
                used_path = alt;
            } else if (alt_sent > 0) {
                dap_clear_bps_for_path(ctx, dbg, alt);
            }
        }

        if (bp_in_file > 0) {
            dap_add_unique_path(&next_synced, &next_synced_cnt, used_path);
        }
    }

    for (size_t i = 0; i < all_count; ++i)
        free(all_files[i]);
    free(all_files);
    dap_clear_synced_bp_files(ctx);
    ctx->synced_bp_files      = next_synced;
    ctx->synced_bp_file_count = next_synced_cnt;
    return true;
}

static bool dap_init_and_launch(BredDapCtx* ctx, BredDbgState* dbg, const BredDbgLaunchConfig* cfg, bool attach) {
    const char* argv_dap[4] = {ctx->exe, ctx->is_gdb_dap ? "-i" : nullptr, ctx->is_gdb_dap ? "dap" : nullptr, nullptr};
    if (!bred_dbg_proc_spawn(&ctx->proc, argv_dap, cfg->cwd[0] ? cfg->cwd : nullptr, false)) {
        snprintf(dbg->last_error, sizeof(dbg->last_error), "failed to spawn dap adapter: %.200s", ctx->exe);
        return false;
    }
    ctx->initialized   = false;
    ctx->config_done   = false;
    ctx->launch_seq    = 0;
    ctx->launch_done   = false;
    ctx->launch_ok     = false;
    ctx->launch_err[0] = '\0';
    ctx->next_seq      = 1;

    SummaJsonValue init_args = summa_json_object();
    (void)summa_json_object_set(&init_args, "clientID", summa_json_string("bred"));
    (void)summa_json_object_set(&init_args, "adapterID", summa_json_string(ctx->is_gdb_dap ? "gdb" : "lldb"));
    (void)summa_json_object_set(&init_args, "linesStartAt1", summa_json_bool(true));
    (void)summa_json_object_set(&init_args, "columnsStartAt1", summa_json_bool(true));
    (void)summa_json_object_set(&init_args, "pathFormat", summa_json_string("path"));

    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "initialize", &init_args, &resp, 5000) ||
        !dap_json_bool(&resp.value, "success", false)) {
        snprintf(dbg->last_error,
                 sizeof(dbg->last_error),
                 "%s",
                 dap_json_str(&resp.value, "message") ? dap_json_str(&resp.value, "message")
                                                      : "DAP initialize failed");
        summa_json_free(&resp.value);
        return false;
    }
    summa_json_free(&resp.value);

    SummaJsonValue largs = summa_json_object();
    if (attach) {
        (void)summa_json_object_set(&largs, "pid", summa_json_number((double)cfg->attach_pid));
    } else {
        (void)summa_json_object_set(&largs, "program", summa_json_string(cfg->program));
        if (cfg->cwd[0])
            (void)summa_json_object_set(&largs, "cwd", summa_json_string(cfg->cwd));
        (void)summa_json_object_set(&largs, "stopOnEntry", summa_json_bool(cfg->stop_on_entry));
        if (cfg->args[0]) {
            SummaJsonValue aarr = summa_json_array();
            char           copy[BRED_PATH_CAP];
            snprintf(copy, sizeof(copy), "%s", cfg->args);
            char* p = copy;
            while (*p) {
                while (*p && isspace((unsigned char)*p))
                    p++;
                if (!*p)
                    break;
                char* start = p;
                while (*p && !isspace((unsigned char)*p))
                    p++;
                char saved = *p;
                *p         = '\0';
                (void)summa_json_array_push(&aarr, summa_json_string(start));
                *p = saved;
            }
            (void)summa_json_object_set(&largs, "args", aarr);
        }
    }

    int64_t lseq = 0;
    if (!dap_send_msg(ctx, attach ? "attach" : "launch", &largs, &lseq)) {
        bred_dbg_proc_stop(&ctx->proc);
        return false;
    }
    ctx->launch_seq = lseq;

    /* lldb-dap emits "initialized" event before replying to launch; DebugSymbols can take >600ms on macOS. */
    for (int i = 0; i < 500 && !ctx->initialized; ++i) {
        (void)dap_poll(&(BredDbgBackend){.ctx = ctx}, dbg);
        if (!bred_dbg_proc_is_alive(&ctx->proc, nullptr))
            break;
        if (ctx->launch_done && !ctx->launch_ok)
            break;
        struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, nullptr);
    }
    if (!ctx->initialized || (ctx->launch_done && !ctx->launch_ok)) {
        snprintf(dbg->last_error,
                 sizeof(dbg->last_error),
                 "%s",
                 ctx->launch_err[0] ? ctx->launch_err : "DAP adapter timed out waiting for initialized");
        bred_dbg_proc_stop(&ctx->proc);
        return false;
    }

    /* Send breakpoints + configurationDone before waiting for final launch reply. */
    (void)dap_sync_bps(&(BredDbgBackend){.ctx = ctx}, dbg);
    SummaJsonResult cd_resp = {0};
    if (dap_request(ctx, dbg, "configurationDone", nullptr, &cd_resp, 4000)) {
        bool cd_ok = dap_json_bool(&cd_resp.value, "success", true);
        if (!cd_ok) {
            const char* em = dap_json_str(&cd_resp.value, "message");
            snprintf(dbg->last_error, sizeof(dbg->last_error), "%.255s", em ? em : "configurationDone failed");
            summa_json_free(&cd_resp.value);
            bred_dbg_proc_stop(&ctx->proc);
            return false;
        }
        ctx->config_done = true;
        summa_json_free(&cd_resp.value);
    }

    /* Wait briefly for launch response or first stop/exit event. */
    for (int i = 0; i < 200 && dbg->state == BRED_DBG_LAUNCHING; ++i) {
        (void)dap_poll(&(BredDbgBackend){.ctx = ctx}, dbg);
        if (ctx->launch_done && !ctx->launch_ok) {
            snprintf(dbg->last_error,
                     sizeof(dbg->last_error),
                     "%s",
                     ctx->launch_err[0] ? ctx->launch_err : "DAP launch failed");
            bred_dbg_proc_stop(&ctx->proc);
            return false;
        }
        if (dbg->state == BRED_DBG_STOPPED || dbg->state == BRED_DBG_EXITED)
            break;
        struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, nullptr);
    }
    if (dbg->state == BRED_DBG_LAUNCHING)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return true;
}

static bool dap_launch(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    return dap_init_and_launch(be->ctx, dbg, cfg, false);
}

static bool dap_attach(BredDbgBackend* be, BredDbgState* dbg, const BredDbgLaunchConfig* cfg) {
    return dap_init_and_launch(be->ctx, dbg, cfg, true);
}

static void dap_stop(BredDbgBackend* be, BredDbgState* dbg) {
    BredDapCtx* ctx = be->ctx;
    if (ctx->proc.running) {
        SummaJsonValue args = summa_json_object();
        (void)summa_json_object_set(&args, "terminateDebuggee", summa_json_bool(true));
        SummaJsonResult resp = {0};
        if (dap_request(ctx, dbg, "disconnect", &args, &resp, 500))
            summa_json_free(&resp.value);
    }
    bred_dbg_proc_stop(&ctx->proc);
    dap_clear_synced_bp_files(ctx);
    ctx->rx_len = 0;
    if (ctx->rx_buf)
        ctx->rx_buf[0] = '\0';
    ctx->initialized   = false;
    ctx->config_done   = false;
    ctx->launch_seq    = 0;
    ctx->launch_done   = false;
    ctx->launch_ok     = false;
    ctx->launch_err[0] = '\0';
}

static bool dap_exec_thread(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    BredDapCtx*    ctx  = be->ctx;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(
        &args, "threadId", summa_json_number((double)(dbg->active_thread_id > 0 ? dbg->active_thread_id : 1)));
    SummaJsonResult resp = {0};
    bool ok = dap_request(ctx, dbg, cmd, &args, &resp, 4000) && dap_json_bool(&resp.value, "success", false);
    if (resp.ok)
        summa_json_free(&resp.value);
    if (ok && dbg->state == BRED_DBG_STOPPED && strcmp(cmd, "pause") != 0)
        bred_dbg_set_state(dbg, BRED_DBG_RUNNING, BRED_DBG_STOP_NONE);
    return ok;
}

static bool dap_cont(BredDbgBackend* be, BredDbgState* dbg) {
    return dap_exec_thread(be, dbg, "continue");
}
static bool dap_pause(BredDbgBackend* be, BredDbgState* dbg) {
    return dap_exec_thread(be, dbg, "pause");
}
static bool dap_step_over(BredDbgBackend* be, BredDbgState* dbg) {
    return dap_exec_thread(be, dbg, "next");
}
static bool dap_step_into(BredDbgBackend* be, BredDbgState* dbg) {
    return dap_exec_thread(be, dbg, "stepIn");
}
static bool dap_step_out(BredDbgBackend* be, BredDbgState* dbg) {
    return dap_exec_thread(be, dbg, "stepOut");
}

static bool dap_threads(BredDbgBackend* be, BredDbgState* dbg) {
    BredDapCtx*     ctx  = be->ctx;
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "threads", nullptr, &resp, 3000))
        return false;
    const SummaJsonValue* body = summa_json_object_get(&resp.value, "body");
    const SummaJsonValue* list = summa_json_object_get(body, "threads");
    size_t                n    = summa_json_array_len(list);
    if (n > 0) {
        free(dbg->threads);
        dbg->threads      = calloc(n, sizeof(BredDbgThread));
        dbg->thread_count = 0;
        for (size_t i = 0; i < n && dbg->threads; ++i) {
            const SummaJsonValue* t                 = summa_json_array_get(list, i);
            int64_t               id                = (int64_t)dap_json_num(t, "id", (double)(i + 1u));
            const char*           nm                = dap_json_str(t, "name");
            dbg->threads[dbg->thread_count].id      = id;
            dbg->threads[dbg->thread_count].stopped = (dbg->state == BRED_DBG_STOPPED);
            snprintf(dbg->threads[dbg->thread_count].name, sizeof(dbg->threads[0].name), "%s", nm ? nm : "thread");
            dbg->thread_count++;
        }
        bool found_active = false;
        for (size_t i = 0; i < dbg->thread_count; ++i) {
            if (dbg->threads[i].id == dbg->active_thread_id) {
                found_active = true;
                break;
            }
        }
        if (!found_active && dbg->thread_count > 0)
            dbg->active_thread_id = dbg->threads[0].id;
    }
    summa_json_free(&resp.value);
    return true;
}

static bool dap_stack(BredDbgBackend* be, BredDbgState* dbg, int64_t thread_id) {
    BredDapCtx*    ctx  = be->ctx;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "threadId", summa_json_number((double)(thread_id > 0 ? thread_id : 1)));
    (void)summa_json_object_set(&args, "startFrame", summa_json_number(0.0));
    (void)summa_json_object_set(&args, "levels", summa_json_number(64.0));
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "stackTrace", &args, &resp, 3000))
        return false;
    const SummaJsonValue* body = summa_json_object_get(&resp.value, "body");
    const SummaJsonValue* arr  = summa_json_object_get(body, "stackFrames");
    size_t                n    = summa_json_array_len(arr);
    free(dbg->frames);
    dbg->frames      = n > 0 ? calloc(n, sizeof(BredDbgFrame)) : nullptr;
    dbg->frame_count = 0;
    for (size_t i = 0; i < n && dbg->frames; ++i) {
        const SummaJsonValue* f       = summa_json_array_get(arr, i);
        const SummaJsonValue* src     = summa_json_object_get(f, "source");
        const char*           nm      = dap_json_str(f, "name");
        const char*           path    = dap_json_str(src, "path");
        int64_t               src_ref = (int64_t)dap_json_num(src, "sourceReference", 0.0);
        const char*           addr    = dap_json_str(f, "instructionPointerReference");
        BredDbgFrame          df      = {
            .index = i,
            .id    = (int64_t)dap_json_num(f, "id", (double)i),
            .line  = src_ref > 0 ? 0u : (size_t)dap_json_num(f, "line", 0.0),
            .col   = src_ref > 0 ? 0u : (size_t)dap_json_num(f, "column", 0.0),
            .addr  = addr ? (uint64_t)strtoull(addr, nullptr, 16) : 0ULL,
        };
        snprintf(df.func, sizeof(df.func), "%s", nm ? nm : "??");
        if (src_ref <= 0 && path)
            snprintf(df.raw_file, sizeof(df.raw_file), "%s", path);
        dbg->frames[dbg->frame_count++] = df;
    }
    summa_json_free(&resp.value);
    return true;
}

static void dap_synth_child_expr(const BredDbgVar* parent, BredDbgVar* child) {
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

static bool dap_fetch_vars_ex(BredDapCtx*       ctx,
                              BredDbgState*     dbg,
                              uint64_t          vref,
                              const BredDbgVar* parent_var,
                              size_t            start,
                              size_t            count,
                              bool              use_range,
                              BredDbgVar**      out_vars,
                              size_t*           out_count,
                              size_t*           out_total) {
    *out_vars  = nullptr;
    *out_count = 0;
    if (out_total)
        *out_total = 0u;
    if (vref == 0)
        return true;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "variablesReference", summa_json_number((double)vref));
    if (use_range && count > 0u) {
        (void)summa_json_object_set(&args, "start", summa_json_number((double)start));
        (void)summa_json_object_set(&args, "count", summa_json_number((double)count));
    }
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "variables", &args, &resp, 3000))
        return false;
    const SummaJsonValue* body = summa_json_object_get(&resp.value, "body");
    const SummaJsonValue* arr  = summa_json_object_get(body, "variables");
    size_t                n    = summa_json_array_len(arr);
    size_t                lo   = 0u;
    size_t                hi   = n;
    if (use_range && count > 0u && n > 0u) {
        const SummaJsonValue* first_it   = summa_json_array_get(arr, 0u);
        const char*           first_name = dap_json_str(first_it, "name");
        bool adapter_ignored_start       = (start > 0u && first_name && strcmp(first_name, "[0]") == 0 && n > start);
        if (adapter_ignored_start) {
            if (out_total)
                *out_total = n;
            lo = start;
            hi = start + count;
            if (hi > n)
                hi = n;
        } else if (n > count) {
            if (out_total)
                *out_total = n;
            lo = (start < n) ? start : 0u;
            hi = lo + count;
            if (hi > n)
                hi = n;
        }
    }
    if (hi > lo) {
        size_t      alloc_n = hi - lo;
        BredDbgVar* nv      = calloc(alloc_n, sizeof(BredDbgVar));
        size_t      nc      = 0;
        for (size_t i = lo; i < hi && nv; ++i) {
            const SummaJsonValue* it           = summa_json_array_get(arr, i);
            const char*           nm           = dap_json_str(it, "name");
            const char*           vl           = dap_json_str(it, "value");
            const char*           ty           = dap_json_str(it, "type");
            const char*           ev           = dap_json_str(it, "evaluateName");
            uint64_t              cref         = (uint64_t)dap_json_num(it, "variablesReference", 0.0);
            size_t                indexed_vars = (size_t)dap_json_num(it, "indexedVariables", 0.0);
            if (!nm)
                continue;
            snprintf(nv[nc].name, sizeof(nv[nc].name), "%s", nm);
            if (ev && ev[0])
                snprintf(nv[nc].eval_expr, sizeof(nv[nc].eval_expr), "%s", ev);
            else if (parent_var)
                dap_synth_child_expr(parent_var, &nv[nc]);
            else
                snprintf(nv[nc].eval_expr, sizeof(nv[nc].eval_expr), "%s", nm);
            snprintf(nv[nc].type_name, sizeof(nv[nc].type_name), "%s", ty ? ty : "");
            snprintf(nv[nc].raw_val, sizeof(nv[nc].raw_val), "%s", vl ? vl : "");
            nv[nc].var_ref      = cref;
            nv[nc].has_children = (cref > 0);
            if (indexed_vars > 0u)
                nv[nc].total_children = indexed_vars;
            bred_dbg_parse_value_meta(&nv[nc]);
            nc++;
        }
        *out_vars  = nv;
        *out_count = nc;
    }
    summa_json_free(&resp.value);
    return true;
}

static bool
dap_fetch_vars(BredDapCtx* ctx, BredDbgState* dbg, uint64_t vref, BredDbgVar** out_vars, size_t* out_count) {
    return dap_fetch_vars_ex(ctx, dbg, vref, nullptr, 0u, 0u, false, out_vars, out_count, nullptr);
}

static bool dap_locals(BredDbgBackend* be, BredDbgState* dbg, int64_t frame_id) {
    BredDapCtx*    ctx  = be->ctx;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "frameId", summa_json_number((double)frame_id));
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "scopes", &args, &resp, 3000))
        return false;
    const SummaJsonValue* body   = summa_json_object_get(&resp.value, "body");
    const SummaJsonValue* scopes = summa_json_object_get(body, "scopes");
    size_t                sn     = summa_json_array_len(scopes);
    uint64_t              lref   = 0;
    for (size_t i = 0; i < sn; ++i) {
        const SummaJsonValue* sc = summa_json_array_get(scopes, i);
        const char*           nm = dap_json_str(sc, "name");
        if (nm && (dap_contains_ci(nm, "local") || dap_contains_ci(nm, "argument"))) {
            lref = (uint64_t)dap_json_num(sc, "variablesReference", 0.0);
            break;
        }
    }
    if (lref == 0 && sn > 0) {
        lref = (uint64_t)dap_json_num(summa_json_array_get(scopes, 0), "variablesReference", 0.0);
    }
    summa_json_free(&resp.value);

    BredDbgVar* old = dbg->locals;
    size_t      oc  = dbg->local_count;
    BredDbgVar* nv  = nullptr;
    size_t      nc  = 0;
    bool        ok  = dap_fetch_vars(ctx, dbg, lref, &nv, &nc);
    if (ok) {
        bred_dbg_record_prev_locals(old, oc, nv, nc);
        bred_dbg_vars_free(old, oc);
        dbg->locals      = nv;
        dbg->local_count = nc;
        dbg->local_cap   = nc;
    }
    return ok;
}

static bool dap_expand_var(BredDbgBackend* be, BredDbgState* dbg, BredDbgVar* var) {
    if (!var || var->var_ref == 0)
        return false;
    size_t psize = var->page_size ? var->page_size : bred_dbg_page_size(dbg);
    if (psize == 0u)
        psize = BRED_DBG_DEFAULT_PAGE_SIZE;
    bool use_range     = (var->val_kind == BRED_DBG_VAL_ARRAY || var->total_children > psize || var->page_offset > 0u);
    BredDbgVar* ch     = nullptr;
    size_t      cc     = 0u;
    size_t      ftotal = 0u;
    if (!dap_fetch_vars_ex(be->ctx, dbg, var->var_ref, var, var->page_offset, psize, use_range, &ch, &cc, &ftotal))
        return false;
    bred_dbg_var_free_children(var);
    var->children    = ch;
    var->child_count = cc;
    var->child_cap   = cc;
    var->page_size   = psize;
    if (ftotal > var->total_children)
        var->total_children = ftotal;
    var->has_more_pages = (var->total_children > 0u) ? (var->page_offset + var->child_count < var->total_children)
                                                     : (use_range && var->child_count >= psize);
    return true;
}

static bool dap_eval_var(BredDbgBackend* be,
                         BredDbgState*   dbg,
                         int64_t         frame_id,
                         const char*     expr,
                         BredDbgVar*     out_var,
                         char*           out_err,
                         size_t          err_cap) {
    BredDapCtx*    ctx  = be->ctx;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "expression", summa_json_string(expr));
    (void)summa_json_object_set(&args, "frameId", summa_json_number((double)frame_id));
    (void)summa_json_object_set(&args, "context", summa_json_string("watch"));
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "evaluate", &args, &resp, 3000)) {
        if (out_err && err_cap > 0u)
            snprintf(out_err, err_cap, "DAP evaluate timeout");
        return false;
    }
    bool ok = dap_json_bool(&resp.value, "success", false);
    if (ok) {
        const SummaJsonValue* body         = summa_json_object_get(&resp.value, "body");
        const char*           res          = dap_json_str(body, "result");
        const char*           ty           = dap_json_str(body, "type");
        uint64_t              vref         = (uint64_t)dap_json_num(body, "variablesReference", 0.0);
        size_t                indexed_vars = (size_t)dap_json_num(body, "indexedVariables", 0.0);
        snprintf(out_var->raw_val, sizeof(out_var->raw_val), "%s", res ? res : "");
        snprintf(out_var->type_name, sizeof(out_var->type_name), "%s", ty ? ty : "");
        out_var->var_ref      = vref;
        out_var->has_children = (vref > 0u);
        if (indexed_vars > 0u)
            out_var->total_children = indexed_vars;
        bred_dbg_parse_value_meta(out_var);
    } else {
        const char* msg = dap_json_str(&resp.value, "message");
        if (out_err && err_cap > 0u)
            snprintf(out_err, err_cap, "%s", msg ? msg : "evaluate failed");
    }
    summa_json_free(&resp.value);
    return ok;
}

static bool dap_eval_expr(BredDbgBackend* be,
                          BredDbgState*   dbg,
                          int64_t         frame_id,
                          const char*     expr,
                          char*           out_val,
                          size_t          val_cap,
                          char*           out_type,
                          size_t          type_cap,
                          char*           out_err,
                          size_t          err_cap) {
    BredDapCtx*    ctx  = be->ctx;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "expression", summa_json_string(expr));
    (void)summa_json_object_set(&args, "frameId", summa_json_number((double)frame_id));
    (void)summa_json_object_set(&args, "context", summa_json_string("watch"));
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "evaluate", &args, &resp, 3000)) {
        snprintf(out_err, err_cap, "DAP evaluate timeout");
        return false;
    }
    bool ok = dap_json_bool(&resp.value, "success", false);
    if (ok) {
        const SummaJsonValue* body = summa_json_object_get(&resp.value, "body");
        const char*           res  = dap_json_str(body, "result");
        const char*           ty   = dap_json_str(body, "type");
        snprintf(out_val, val_cap, "%s", res ? res : "");
        if (out_type && type_cap > 0)
            snprintf(out_type, type_cap, "%s", ty ? ty : "");
    } else {
        const char* msg = dap_json_str(&resp.value, "message");
        snprintf(out_err, err_cap, "%s", msg ? msg : "evaluate failed");
    }
    summa_json_free(&resp.value);
    return ok;
}

static bool
dap_read_memory(BredDbgBackend* be, BredDbgState* dbg, const char* addr_expr, size_t size, BredDbgMemView* out_view) {
    BredDapCtx*    ctx  = be->ctx;
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "memoryReference", summa_json_string(addr_expr));
    (void)summa_json_object_set(&args, "count", summa_json_number((double)size));
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "readMemory", &args, &resp, 3000) || !dap_json_bool(&resp.value, "success", false)) {
        if (resp.ok)
            summa_json_free(&resp.value);
        return false;
    }
    const SummaJsonValue* body = summa_json_object_get(&resp.value, "body");
    const char*           addr = dap_json_str(body, "address");
    const char*           b64  = dap_json_str(body, "data");
    if (b64) {
        /* Minimal base64 decode without external deps. */
        static const int8_t T[256] = {
            ['A'] = 0,  ['B'] = 1,  ['C'] = 2,  ['D'] = 3,  ['E'] = 4,  ['F'] = 5,  ['G'] = 6,  ['H'] = 7,
            ['I'] = 8,  ['J'] = 9,  ['K'] = 10, ['L'] = 11, ['M'] = 12, ['N'] = 13, ['O'] = 14, ['P'] = 15,
            ['Q'] = 16, ['R'] = 17, ['S'] = 18, ['T'] = 19, ['U'] = 20, ['V'] = 21, ['W'] = 22, ['X'] = 23,
            ['Y'] = 24, ['Z'] = 25, ['a'] = 26, ['b'] = 27, ['c'] = 28, ['d'] = 29, ['e'] = 30, ['f'] = 31,
            ['g'] = 32, ['h'] = 33, ['i'] = 34, ['j'] = 35, ['k'] = 36, ['l'] = 37, ['m'] = 38, ['n'] = 39,
            ['o'] = 40, ['p'] = 41, ['q'] = 42, ['r'] = 43, ['s'] = 44, ['t'] = 45, ['u'] = 46, ['v'] = 47,
            ['w'] = 48, ['x'] = 49, ['y'] = 50, ['z'] = 51, ['0'] = 52, ['1'] = 53, ['2'] = 54, ['3'] = 55,
            ['4'] = 56, ['5'] = 57, ['6'] = 58, ['7'] = 59, ['8'] = 60, ['9'] = 61, ['+'] = 62, ['/'] = 63,
        };
        size_t slen = strlen(b64);
        size_t cap  = (slen / 4u + 1u) * 3u;
        free(out_view->bytes);
        out_view->bytes = calloc(cap > 0 ? cap : 1u, 1u);
        size_t out_n    = 0;
        if (out_view->bytes) {
            for (size_t i = 0; i + 3u < slen; i += 4u) {
                uint32_t v = ((uint32_t)T[(unsigned char)b64[i]] << 18u) |
                             ((uint32_t)T[(unsigned char)b64[i + 1u]] << 12u) |
                             ((uint32_t)T[(unsigned char)b64[i + 2u]] << 6u) | (uint32_t)T[(unsigned char)b64[i + 3u]];
                out_view->bytes[out_n++] = (uint8_t)((v >> 16u) & 0xFFu);
                if (b64[i + 2u] != '=')
                    out_view->bytes[out_n++] = (uint8_t)((v >> 8u) & 0xFFu);
                if (b64[i + 3u] != '=')
                    out_view->bytes[out_n++] = (uint8_t)(v & 0xFFu);
            }
            out_view->len       = out_n;
            out_view->base_addr = addr ? (uint64_t)strtoull(addr, nullptr, 16) : 0ULL;
            snprintf(out_view->addr_expr, sizeof(out_view->addr_expr), "%s", addr_expr);
            out_view->valid = true;
        }
    }
    summa_json_free(&resp.value);
    return out_view->valid;
}

static bool dap_disasm(BredDbgBackend* be, BredDbgState* dbg, uint64_t addr, size_t count) {
    BredDapCtx* ctx = be->ctx;
    char        aref[64];
    snprintf(aref, sizeof(aref), "0x%" PRIx64, addr);
    SummaJsonValue args = summa_json_object();
    (void)summa_json_object_set(&args, "memoryReference", summa_json_string(aref));
    (void)summa_json_object_set(&args, "instructionCount", summa_json_number((double)count));
    SummaJsonResult resp = {0};
    if (!dap_request(ctx, dbg, "disassemble", &args, &resp, 3000) || !dap_json_bool(&resp.value, "success", false)) {
        if (resp.ok)
            summa_json_free(&resp.value);
        return false;
    }
    const SummaJsonValue* body = summa_json_object_get(&resp.value, "body");
    const SummaJsonValue* arr  = summa_json_object_get(body, "instructions");
    size_t                n    = summa_json_array_len(arr);
    free(dbg->disasm);
    dbg->disasm       = n > 0 ? calloc(n, sizeof(BredDbgDisasmLine)) : nullptr;
    dbg->disasm_count = 0;
    for (size_t i = 0; i < n && dbg->disasm; ++i) {
        const SummaJsonValue* it             = summa_json_array_get(arr, i);
        const char*           a              = dap_json_str(it, "address");
        const char*           tx             = dap_json_str(it, "instruction");
        uint64_t              av             = a ? (uint64_t)strtoull(a, nullptr, 16) : 0ULL;
        dbg->disasm[dbg->disasm_count].addr  = av;
        dbg->disasm[dbg->disasm_count].is_pc = (av == addr);
        snprintf(dbg->disasm[dbg->disasm_count].text, sizeof(dbg->disasm[0].text), "%s", tx ? tx : "");
        dbg->disasm_count++;
    }
    summa_json_free(&resp.value);
    return true;
}

static bool dap_console(BredDbgBackend* be, BredDbgState* dbg, const char* cmd) {
    char    val[BRED_DBG_VALUE_CAP] = {0};
    char    err[BRED_DBG_MSG_CAP]   = {0};
    int64_t fid =
        (dbg->frame_count > 0 && dbg->active_frame_idx < dbg->frame_count) ? dbg->frames[dbg->active_frame_idx].id : 0;
    bool ok = dap_eval_expr(be, dbg, fid, cmd, val, sizeof(val), nullptr, 0, err, sizeof(err));
    if (dbg->host_editor) {
        const char* line = ok ? val : err;
        if (line && line[0]) {
            bred_dbg_console_append(dbg->host_editor, line, strlen(line));
            bred_dbg_console_append(dbg->host_editor, "\n", 1u);
        }
    }
    return ok;
}

static void dap_destroy(BredDbgBackend* be) {
    if (!be)
        return;
    BredDapCtx* ctx = be->ctx;
    if (ctx) {
        bred_dbg_proc_stop(&ctx->proc);
        dap_clear_synced_bp_files(ctx);
        free(ctx->rx_buf);
        free(ctx);
    }
    free(be);
}

static const BredDbgBackendVTable DAP_VT = {
    .name              = "dap",
    .kind              = BRED_DBG_BACKEND_DAP,
    .launch            = dap_launch,
    .attach            = dap_attach,
    .stop              = dap_stop,
    .restart           = nullptr,
    .poll              = dap_poll,
    .cont              = dap_cont,
    .pause             = dap_pause,
    .step_over         = dap_step_over,
    .step_into         = dap_step_into,
    .step_out          = dap_step_out,
    .sync_breakpoints  = dap_sync_bps,
    .refresh_threads   = dap_threads,
    .refresh_stack     = dap_stack,
    .refresh_locals    = dap_locals,
    .expand_var        = dap_expand_var,
    .eval_expr         = dap_eval_expr,
    .eval_var          = dap_eval_var,
    .read_memory       = dap_read_memory,
    .refresh_registers = nullptr,
    .refresh_disasm    = dap_disasm,
    .send_console      = dap_console,
    .destroy           = dap_destroy,
};

BredDbgBackend* bred_dbg_dap_backend_create(const char* exe_path, bool is_gdb_dap) {
    BredDbgBackend* be  = calloc(1u, sizeof(*be));
    BredDapCtx*     ctx = calloc(1u, sizeof(*ctx));
    if (!be || !ctx) {
        free(be);
        free(ctx);
        return nullptr;
    }
    bred_dbg_proc_init(&ctx->proc);
    ctx->is_gdb_dap = is_gdb_dap;
    ctx->next_seq   = 1;
    snprintf(ctx->exe, sizeof(ctx->exe), "%s", (exe_path && exe_path[0]) ? exe_path : "lldb-dap");
    be->vt  = &DAP_VT;
    be->ctx = ctx;
    return be;
}
