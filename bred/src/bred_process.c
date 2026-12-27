#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_http.h>
#include <bred/bred_process.h>
#include <bred/bred_subprocess.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    BRED_PROCESS_CHUNK_BYTES   = 64 * 1024, /* per stream and update, so a noisy child cannot stall a frame */
    BRED_PROCESS_KILL_GRACE_MS = 2000,
    BRED_PROCESS_WAIT_SLICE_MS = 20, /* how late bred/process-wait! may notice an exit whose pipes stay open */
};

typedef struct {
    int         fd;
    KmHostValue callback;
    char        held[4]; /* start of a UTF-8 character whose remaining bytes have not arrived */
    size_t      held_len;
} BredProcessStream;

/* The table owns the child, not the Scheme handle (an integer id): a dropped handle is still polled and reaped. */
struct BredProcess {
    int64_t             id;
    BredSubprocess      sub;  /* stdout_fd and stderr_fd are moved into the streams */
    BredHttpTask*       http; /* set instead of a child for bred/http-start, until the request ends */
    BredProcessStream   out;
    BredProcessStream   err;
    KmHostValue         on_exit;
    BredSubprocessBuf   to_send;
    bool                close_stdin; /* once to_send is empty */
    bool                binary;
    bool                kill_sent;
    int64_t             kill_deadline_ms;
    int                 exit_code;
    struct BredProcess* next;
};

typedef struct {
    const char*        cwd;
    const char*        stdin_text;
    char**             env;
    const KmHostValue* on_output;
    const KmHostValue* on_stderr;
    const KmHostValue* on_exit;
    bool               binary;
    const char**       argv;
} BredProcessArgs;

/* ── Argument parsing ───────────────────────────────────────────────────────── */

static const char* bred_process_str(const KmHostValue* v) {
    return v->kind == KM_HOST_STRING ? v->as.string : nullptr;
}

static void bred_process_args_free(BredProcessArgs* args) {
    for (size_t i = 0u; args->env && args->env[i]; ++i)
        free(args->env[i]);
    free(args->env);
    free(args->argv);
    *args = (BredProcessArgs){0};
}

static bool bred_process_parse_env(const KmHostValue* alist, BredProcessArgs* out) {
    if (alist->kind != KM_HOST_LIST)
        return false;
    out->env = calloc(alist->as.list.count + 1u, sizeof(char*));
    if (!out->env)
        return false;
    for (size_t i = 0u; i < alist->as.list.count; ++i) {
        const KmHostValue* entry = &alist->as.list.items[i];
        const char*        name  = nullptr;
        const char*        value = nullptr;
        if (entry->kind == KM_HOST_PAIR) {
            name  = bred_process_str(entry->as.pair.car);
            value = bred_process_str(entry->as.pair.cdr);
        } else if (entry->kind == KM_HOST_LIST && entry->as.list.count == 2u) {
            name  = bred_process_str(&entry->as.list.items[0]);
            value = bred_process_str(&entry->as.list.items[1]);
        }
        if (!name || !*name || strchr(name, '=') || !value)
            return false;
        const size_t cap = strlen(name) + strlen(value) + 2u;
        out->env[i]      = malloc(cap);
        if (!out->env[i])
            return false;
        snprintf(out->env[i], cap, "%s=%s", name, value);
    }
    return true;
}

static bool bred_process_parse_option(const char* key, const KmHostValue* val, bool async, BredProcessArgs* out) {
    if (strcmp(key, "#:stdin") == 0)
        return (out->stdin_text = bred_process_str(val)) != nullptr;
    if (strcmp(key, "#:cwd") == 0)
        return (out->cwd = bred_process_str(val)) != nullptr;
    if (strcmp(key, "#:env") == 0)
        return !out->env && bred_process_parse_env(val, out);
    if (strcmp(key, "#:binary") == 0) {
        out->binary = !(val->kind == KM_HOST_BOOL && !val->as.boolean);
        return true;
    }
    const KmHostValue** callback = strcmp(key, "#:on-output") == 0   ? &out->on_output
                                   : strcmp(key, "#:on-stderr") == 0 ? &out->on_stderr
                                   : strcmp(key, "#:on-exit") == 0   ? &out->on_exit
                                                                     : nullptr;
    if (!async || !callback || val->kind != KM_HOST_PROC)
        return false;
    *callback = val;
    return true;
}

/* The result borrows from argv. Free it with bred_process_args_free whether or not this succeeds. */
static bool bred_process_parse_args(const char*        who,
                                    bool               async,
                                    size_t             argc,
                                    const KmHostValue* argv,
                                    BredProcessArgs*   out,
                                    char*              err,
                                    size_t             err_cap) {
    const size_t n     = (argc > 0u && argv[0].kind == KM_HOST_LIST) ? argv[0].as.list.count : 0u;
    bool         valid = n > 0u;
    out->argv          = calloc(n + 1u, sizeof(char*));
    for (size_t i = 0u; i < n && out->argv; ++i) {
        out->argv[i] = bred_process_str(&argv[0].as.list.items[i]);
        valid        = valid && out->argv[i];
    }
    if (!valid || !out->argv) {
        snprintf(err, err_cap, "%s expects a non-empty list of strings: the program and its arguments", who);
        return false;
    }
    for (size_t i = 1u; i < argc; i += 2u) {
        const char* key = bred_process_str(&argv[i]);
        if (!key || strncmp(key, "#:", 2u) != 0) {
            snprintf(err, err_cap, "%s expects #:option value pairs after the program", who);
            return false;
        }
        if (i + 1u >= argc || !bred_process_parse_option(key, &argv[i + 1u], async, out)) {
            snprintf(err,
                     err_cap,
                     "%s: bad option or value for %.40s (options: #:stdin string, #:cwd string, #:env alist of "
                     "strings, #:binary bool%s)",
                     who,
                     key,
                     async ? ", #:on-output proc, #:on-stderr proc, #:on-exit proc" : "");
            return false;
        }
    }
    return true;
}

static BredSubprocessSpec bred_process_spec(const BredProcessArgs* args) {
    return (BredSubprocessSpec){.argv = args->argv, .cwd = args->cwd, .env = (const char* const*)args->env};
}

/* ── Values handed to Scheme ────────────────────────────────────────────────── */

/* Scheme strings end at the first NUL, so in text mode each NUL becomes U+FFFD instead of hiding the rest. */
static KmHostValue bred_process_output_value(const char* data, size_t len, bool binary) {
    if (binary)
        return km_host_bytevector_dup((const uint8_t*)data, len);
    BredSubprocessBuf text = {0};
    size_t            from = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (data[i] != '\0')
            continue;
        (void)bred_subprocess_buf_append(&text, data + from, i - from);
        (void)bred_subprocess_buf_append(&text, "\xEF\xBF\xBD", 3u);
        from = i + 1u;
    }
    (void)bred_subprocess_buf_append(&text, data ? data + from : "", len - from);
    return text.data ? km_host_string_take(text.data) : km_host_string_dup("");
}

/* Bytes at the end of `data` that begin a UTF-8 character without completing it. */
static size_t bred_process_partial_utf8(const char* data, size_t len) {
    for (size_t back = 1u; back <= 3u && back <= len; ++back) {
        const unsigned char c = (unsigned char)data[len - back];
        if ((c & 0xC0u) == 0x80u)
            continue;
        const size_t need = c >= 0xF0u ? 4u : c >= 0xE0u ? 3u : c >= 0xC0u ? 2u : 1u;
        return need > back ? back : 0u;
    }
    return 0u;
}

static void bred_process_call(BredEditor* ed, const KmHostValue* callback, KmHostValue arg) {
    if (callback->kind == KM_HOST_PROC) {
        const KmHostBinding binds[]  = {{.name = "__bred_callback__", .value = *callback},
                                        {.name = "__bred_arg__", .value = arg}};
        char                err[256] = {0};
        if (!km_cartridge_eval_with_bindings(
                ed->scheme, binds, 2u, "(__bred_callback__ __bred_arg__)", nullptr, 0u, err, sizeof(err))) {
            snprintf(ed->echo, sizeof(ed->echo), "Process callback error: %.200s", err);
            bred_editor_log(ed, ed->echo);
        }
    }
    km_host_value_free(&arg);
}

/* ── Process table ──────────────────────────────────────────────────────────── */

static int64_t bred_process_now_ms(void) {
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void bred_process_destroy(struct BredProcess* p) {
    bred_subprocess_close(&p->sub.stdin_fd);
    bred_subprocess_close(&p->out.fd);
    bred_subprocess_close(&p->err.fd);
    bred_subprocess_terminate(&p->sub.pid, nullptr);
    bred_http_stop(&p->http);
    bred_subprocess_buf_free(&p->to_send);
    km_host_value_free(&p->out.callback);
    km_host_value_free(&p->err.callback);
    km_host_value_free(&p->on_exit);
    free(p);
}

static void bred_process_flush_stdin(struct BredProcess* p) {
    if (p->to_send.len > 0u) {
        const ptrdiff_t sent = bred_subprocess_write(&p->sub.stdin_fd, p->to_send.data, p->to_send.len);
        if (sent < 0) {
            p->to_send.len = 0u;
        } else {
            p->to_send.len -= (size_t)sent;
            memmove(p->to_send.data, p->to_send.data + sent, p->to_send.len);
        }
    }
    if (p->close_stdin && p->to_send.len == 0u)
        bred_subprocess_close(&p->sub.stdin_fd);
}

/* Delivers at most one chunk, and sets *delivered if it did. False when nothing more is waiting. */
static bool bred_process_pump_stream(BredEditor* ed, BredProcessStream* s, bool binary, bool last, bool* delivered) {
    static char  data[sizeof(s->held) + BRED_PROCESS_CHUNK_BYTES];
    const size_t had = s->held_len;
    size_t       len = had;
    memcpy(data, s->held, had);
    ptrdiff_t n = 0;
    while (len < sizeof(data) && (n = bred_subprocess_read(&s->fd, data + len, sizeof(data) - len)) > 0)
        len += (size_t)n;
    const bool full = len == sizeof(data);
    const bool done = n < 0 || (last && !full);
    s->held_len     = (binary || done) ? 0u : bred_process_partial_utf8(data, len);
    memcpy(s->held, data + len - s->held_len, s->held_len);
    const size_t ready = len - s->held_len;
    if (ready > 0u && (done || len > had)) {
        *delivered = true;
        bred_process_call(ed, &s->callback, bred_process_output_value(data, ready, binary));
    }
    return full;
}

/* One step for one process, short of its on-exit callback. True once it is gone and all it wrote was delivered. */
static bool bred_process_pump(BredEditor* ed, struct BredProcess* p, bool* updated) {
    bred_process_flush_stdin(p);
    if (p->kill_sent && p->sub.pid > 0 && bred_process_now_ms() >= p->kill_deadline_ms)
        (void)kill(-p->sub.pid, SIGKILL);
    /* Reap first: everything the child wrote is then already in the pipes. Not waiting for end of file means a
     * grandchild that keeps them open cannot hold back the exit. */
    const bool gone     = bred_http_reap(&p->http, &p->exit_code) && bred_subprocess_reap(&p->sub.pid, &p->exit_code);
    const bool more_out = bred_process_pump_stream(ed, &p->out, p->binary, gone, updated);
    const bool more_err = bred_process_pump_stream(ed, &p->err, p->binary, gone, updated);
    *updated            = *updated || gone;
    return gone && !more_out && !more_err;
}

bool bred_process_poll(BredEditor* ed) {
    if (!ed || !ed->scheme || !ed->processes)
        return false;
    /* A callback may start processes. They wait for the next update, so a callback that restarts itself cannot keep
     * this loop going. Callbacks never unlink entries: only this function and bred_process_free do. */
    const int64_t        last_id = ed->last_process_id;
    struct BredProcess** link    = &ed->processes;
    bool                 updated = false;
    while (*link && (*link)->id <= last_id) {
        struct BredProcess* p = *link;
        if (!bred_process_pump(ed, p, &updated)) {
            link = &p->next;
            continue;
        }
        *link = p->next;
        bred_process_call(ed, &p->on_exit, km_host_int(p->exit_code));
        bred_process_destroy(p);
    }
    return updated;
}

void bred_process_free(BredEditor* ed) {
    if (!ed)
        return;
    for (const struct BredProcess* p = ed->processes; p; p = p->next) {
        if (p->sub.pid > 0)
            (void)kill(-p->sub.pid, SIGTERM); /* all at once, so they share one grace period */
        bred_http_cancel(p->http);
    }
    while (ed->processes) {
        struct BredProcess* p = ed->processes;
        ed->processes         = p->next;
        bred_process_destroy(p);
    }
}

/* Takes ownership and returns the handle for Scheme. */
static KmHostValue bred_process_add(BredEditor* ed, struct BredProcess* p) {
    struct BredProcess** tail = &ed->processes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = p;
    p->id = ++ed->last_process_id;
    return km_host_int(p->id);
}

static bool bred_process_find(const char*          who,
                              size_t               argc,
                              const KmHostValue*   argv,
                              BredEditor*          ed,
                              struct BredProcess** out,
                              char*                err,
                              size_t               err_cap) {
    if (argc < 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, err_cap, "%s expects a handle from bred/process-start", who);
        return false;
    }
    *out = ed->processes;
    while (*out && (*out)->id != argv[0].as.integer)
        *out = (*out)->next;
    return true;
}

/* ── Scheme primitives ──────────────────────────────────────────────────────── */

bool bred_scm_process_run(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)ud;
    static const char WHO[]    = "bred/process-run";
    BredProcessArgs   args     = {0};
    BredSubprocessBuf out_buf  = {0};
    BredSubprocessBuf err_buf  = {0};
    char              why[200] = {0};
    int               code     = -1;
    bool              ok       = bred_process_parse_args(WHO, false, argc, argv, &args, err, err_cap);
    if (ok) {
        const BredSubprocessSpec spec = bred_process_spec(&args);
        const char*              in   = args.stdin_text ? args.stdin_text : "";
        ok = bred_subprocess_run(&spec, in, strlen(in), 0u, &out_buf, &err_buf, &code, why, sizeof(why));
        if (!ok)
            snprintf(err, err_cap, "%s: %s", WHO, why);
    }
    if (ok) {
        *out = km_host_list_new(3u);
        km_host_list_push(out, km_host_pair_new(km_host_symbol_dup("exit"), km_host_int(code)));
        km_host_list_push(out,
                          km_host_pair_new(km_host_symbol_dup("stdout"),
                                           bred_process_output_value(out_buf.data, out_buf.len, args.binary)));
        km_host_list_push(out,
                          km_host_pair_new(km_host_symbol_dup("stderr"),
                                           bred_process_output_value(err_buf.data, err_buf.len, args.binary)));
    }
    bred_subprocess_buf_free(&out_buf);
    bred_subprocess_buf_free(&err_buf);
    bred_process_args_free(&args);
    return ok;
}

bool bred_scm_process_start(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char   WHO[]    = "bred/process-start";
    BredEditor*         ed       = ud;
    BredProcessArgs     args     = {0};
    char                why[200] = {0};
    struct BredProcess* p        = nullptr;
    if (!bred_process_parse_args(WHO, true, argc, argv, &args, err, err_cap))
        goto fail;
    p = calloc(1u, sizeof(*p));
    if (!p) {
        snprintf(err, err_cap, "%s: out of memory", WHO);
        goto fail;
    }
    BredSubprocessSpec spec = bred_process_spec(&args);
    spec.pipe_stdin         = true;
    spec.merge_stderr       = !args.on_stderr;
    if (!bred_subprocess_spawn(&spec, &p->sub, why, sizeof(why))) {
        snprintf(err, err_cap, "%s: %s", WHO, why);
        goto fail;
    }
    p->binary  = args.binary;
    p->out     = (BredProcessStream){.fd = p->sub.stdout_fd, .callback = km_host_value_clone(args.on_output)};
    p->err     = (BredProcessStream){.fd = p->sub.stderr_fd, .callback = km_host_value_clone(args.on_stderr)};
    p->on_exit = km_host_value_clone(args.on_exit);
    if (args.stdin_text) {
        (void)bred_subprocess_buf_append(&p->to_send, args.stdin_text, strlen(args.stdin_text));
        p->close_stdin = true;
        bred_process_flush_stdin(p);
    }
    bred_process_args_free(&args);
    *out = bred_process_add(ed, p);
    return true;

fail:
    free(p);
    bred_process_args_free(&args);
    return false;
}

/* (method url headers body timeout-ms on-output on-stderr on-exit). (bred http) checks the values and is the only
 * intended caller. */
bool bred_scm_http_start(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    if ((argc != 8u && argc != 9u) || !bred_process_str(&argv[0]) || !bred_process_str(&argv[1]) ||
        argv[4].kind != KM_HOST_INT) {
        snprintf(
            err,
            err_cap,
            "bred/http-start expects (method url headers body timeout-ms on-output on-stderr on-exit [binary?]); use "
            "http-request or http-stream from (bred http) instead");
        return false;
    }
    int                 out_fd = -1;
    int                 err_fd = -1;
    struct BredProcess* p      = calloc(1u, sizeof(*p));
    BredHttpTask*       http   = p ? bred_http_start(argv[0].as.string,
                                                     argv[1].as.string,
                                                     &argv[2],
                                                     bred_process_str(&argv[3]),
                                                     argv[4].as.integer,
                                                     &out_fd,
                                                     &err_fd)
                                   : nullptr;
    if (!http) {
        free(p);
        snprintf(err, err_cap, "bred/http-start: cannot start a request thread");
        return false;
    }
    p->sub     = (BredSubprocess){.pid = -1, .stdin_fd = -1, .stdout_fd = -1, .stderr_fd = -1};
    p->http    = http;
    p->out     = (BredProcessStream){.fd = out_fd, .callback = km_host_value_clone(&argv[5])};
    p->err     = (BredProcessStream){.fd = err_fd, .callback = km_host_value_clone(&argv[6])};
    p->on_exit = km_host_value_clone(&argv[7]);
    p->binary  = argc == 9u && !(argv[8].kind == KM_HOST_BOOL && !argv[8].as.boolean);
    *out       = bred_process_add(ud, p);
    return true;
}

bool bred_scm_process_send(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    struct BredProcess* p = nullptr;
    if (!bred_process_find("bred/process-send!", argc, argv, ud, &p, err, err_cap))
        return false;
    const char* text = argc >= 2u ? bred_process_str(&argv[1]) : nullptr;
    if (!text) {
        snprintf(err, err_cap, "bred/process-send! expects (handle string)");
        return false;
    }
    const bool open = p && p->sub.stdin_fd >= 0 && !p->close_stdin;
    const bool ok   = open && bred_subprocess_buf_append(&p->to_send, text, strlen(text));
    if (ok)
        bred_process_flush_stdin(p);
    *out = km_host_bool(ok && p->sub.stdin_fd >= 0);
    return true;
}

bool bred_scm_process_close_stdin(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    struct BredProcess* p = nullptr;
    if (!bred_process_find("bred/process-close-stdin!", argc, argv, ud, &p, err, err_cap))
        return false;
    *out = km_host_bool(p && p->sub.stdin_fd >= 0 && !p->close_stdin);
    if (p) {
        p->close_stdin = true;
        bred_process_flush_stdin(p);
    }
    return true;
}

bool bred_scm_process_kill(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    struct BredProcess* p = nullptr;
    if (!bred_process_find("bred/process-kill!", argc, argv, ud, &p, err, err_cap))
        return false;
    if (p)
        bred_http_cancel(p->http);
    const bool killed = p && p->sub.pid > 0 && kill(-p->sub.pid, SIGTERM) == 0;
    if (killed && !p->kill_sent) {
        p->kill_sent        = true;
        p->kill_deadline_ms = bred_process_now_ms() + BRED_PROCESS_KILL_GRACE_MS;
    }
    *out = km_host_bool(killed || (p && p->http));
    return true;
}

bool bred_scm_process_interrupt(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    struct BredProcess* p = nullptr;
    if (!bred_process_find("bred/process-interrupt!", argc, argv, ud, &p, err, err_cap))
        return false;
    *out = km_host_bool(p && p->sub.pid > 0 && kill(-p->sub.pid, SIGINT) == 0);
    return true;
}

/* Leaves the entry in the table: bred_process_poll, which may be what called us, removes it and runs on-exit. */
bool bred_scm_process_wait(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    struct BredProcess* p = nullptr;
    if (!bred_process_find("bred/process-wait!", argc, argv, ud, &p, err, err_cap))
        return false;
    if (argc < 2u || argv[1].kind != KM_HOST_INT || argv[1].as.integer < 0) {
        snprintf(err, err_cap, "bred/process-wait! expects (handle milliseconds)");
        return false;
    }
    const int64_t start = bred_process_now_ms();
    *out                = km_host_bool(false);
    while (p) {
        bool updated = false;
        if (bred_process_pump(ud, p, &updated)) {
            *out = km_host_int(p->exit_code);
            return true;
        }
        if (updated) {
            *out = km_host_bool(true);
            return true;
        }
        const int64_t left = argv[1].as.integer - (bred_process_now_ms() - start);
        if (left <= 0)
            return true;
        /* poll ignores entries whose fd is negative */
        struct pollfd fds[] = {
            {.fd = p->out.fd, .events = POLLIN},
            {.fd = p->err.fd, .events = POLLIN},
            {.fd = p->to_send.len > 0u ? p->sub.stdin_fd : -1, .events = POLLOUT},
        };
        (void)poll(fds, 3u, (int)(left < BRED_PROCESS_WAIT_SLICE_MS ? left : BRED_PROCESS_WAIT_SLICE_MS));
    }
    return true;
}

bool bred_scm_process_alive(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    struct BredProcess* p = nullptr;
    if (!bred_process_find("bred/process-alive?", argc, argv, ud, &p, err, err_cap))
        return false;
    *out = km_host_bool(p != nullptr);
    return true;
}

bool bred_scm_process_list(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)err_cap;
    const BredEditor* ed = ud;
    *out                 = km_host_list_new(0u);
    for (const struct BredProcess* p = ed->processes; p; p = p->next)
        km_host_list_push(out, km_host_int(p->id));
    return true;
}
