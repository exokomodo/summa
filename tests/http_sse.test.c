#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION

#include <summa/http/http_sse.h>
#include <summa/http/http_sse.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef SummaHttpServer* ScopedHttpSrv;

static void destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}

#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

typedef SummaHttpSseHub* ScopedSseHub;

static void destroy_scoped_sse_hub(ScopedSseHub h) {
    summa_http_sse_hub_destroy(h);
}

#define SCOPED_SSE_HUB(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedSseHub, var, summa_http_sse_hub_create(cfg), destroy_scoped_sse_hub)

typedef SummaSchemeEnvironment ScopedScmEnv;

static void destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_http_scheme_shutdown_all();
}

#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

typedef char* ScopedStr;

static void free_scoped_str(ScopedStr s) {
    free(s);
}

#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedStr, var, (init), free_scoped_str)

typedef int ScopedFd;

static void close_scoped_fd(ScopedFd fd) {
    if (fd >= 0)
        close(fd);
}

#define SCOPED_FD(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedFd, var, (init), close_scoped_fd)

typedef SummaHttpSseParser* ScopedSseParser;

static SummaHttpSseParser* alloc_sse_parser(SummaHttpSseEventFn cb, void* userdata) {
    SummaHttpSseParser* p = calloc(1u, sizeof(*p));
    if (p)
        summa_http_sse_parser_init(p, cb, userdata);
    return p;
}

static void destroy_sse_parser(ScopedSseParser p) {
    if (p) {
        summa_http_sse_parser_free(p);
        free(p);
    }
}

#define SCOPED_SSE_PARSER(var, cb, ud) \
    SUMMA_TEST_SCOPED_VALUE(ScopedSseParser, var, alloc_sse_parser((cb), (ud)), destroy_sse_parser)

typedef struct RecordedEvent {
    char*   event;
    char*   data;
    char*   id;
    int64_t retry_ms;
} RecordedEvent;

typedef struct EventLog {
    RecordedEvent* events;
    size_t         count;
    size_t         cap;
    char**         comments;
    size_t         comment_count;
    size_t         comment_cap;
} EventLog;

static EventLog* alloc_event_log(void) {
    return calloc(1u, sizeof(EventLog));
}

static void destroy_event_log(EventLog* log) {
    if (!log)
        return;
    for (size_t i = 0u; i < log->count; ++i) {
        free(log->events[i].event);
        free(log->events[i].data);
        free(log->events[i].id);
    }
    free(log->events);
    for (size_t i = 0u; i < log->comment_count; ++i)
        free(log->comments[i]);
    free(log->comments);
    free(log);
}

typedef EventLog* ScopedEventLog;
#define SCOPED_EVENT_LOG(var) SUMMA_TEST_SCOPED_VALUE(ScopedEventLog, var, alloc_event_log(), destroy_event_log)

static char* test_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static void record_event_cb(const SummaHttpSseEvent* ev, void* ud) {
    EventLog* log = ud;
    if (log->count == log->cap) {
        size_t         nc = log->cap ? log->cap * 2u : 8u;
        RecordedEvent* ne = realloc(log->events, nc * sizeof(*ne));
        if (!ne)
            return;
        log->events = ne;
        log->cap    = nc;
    }
    log->events[log->count++] = (RecordedEvent){
        .event    = test_strdup_n(ev->event, ev->event_len),
        .data     = test_strdup_n(ev->data, ev->data_len),
        .id       = test_strdup_n(ev->last_event_id, ev->last_event_id_len),
        .retry_ms = ev->retry_ms,
    };
}

static void record_comment_cb(const char* c, size_t len, void* ud) {
    EventLog* log = ud;
    if (log->comment_count == log->comment_cap) {
        size_t nc = log->comment_cap ? log->comment_cap * 2u : 8u;
        char** na = realloc(log->comments, nc * sizeof(*na));
        if (!na)
            return;
        log->comments    = na;
        log->comment_cap = nc;
    }
    log->comments[log->comment_count++] = test_strdup_n(c, len);
}

/* ── Small Timing & TCP Helpers ───────────────────────────────────────────── */

static void sleep_ms(int ms) {
    struct timespec ts = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, nullptr);
}

static int tcp_connect_loopback(uint16_t port) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo("127.0.0.1", pstr, &hints, &res) != 0 || !res)
        return -1;

    int fd = -1;
    for (struct addrinfo* it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0)
            continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static bool tcp_send_all(int fd, const void* data, size_t len) {
    const char* p    = data;
    size_t      sent = 0u;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        sent += (size_t)n;
    }
    return true;
}

static bool tcp_recv_all_small(int fd, char* out, size_t out_cap, size_t* out_len) {
    size_t used = 0u;
    while (used + 1u < out_cap) {
        ssize_t n = recv(fd, out + used, out_cap - 1u - used, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            break;
        used += (size_t)n;
    }
    out[used] = '\0';
    if (out_len)
        *out_len = used;
    return used > 0u;
}

/* Reads HTTP response headers into hdr_buf and feeds any trailing body prefix into `parser`. */
static bool tcp_read_sse_headers(int fd, char* hdr_buf, size_t hdr_cap, SummaHttpSseParser* parser, int timeout_ms) {
    size_t used    = 0u;
    int    elapsed = 0;
    while (used + 1u < hdr_cap && elapsed < timeout_ms) {
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
        int           pr  = poll(&pfd, 1u, 50);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (pr == 0) {
            elapsed += 50;
            continue;
        }
        ssize_t n = recv(fd, hdr_buf + used, hdr_cap - 1u - used, 0);
        if (n <= 0)
            return false;
        used += (size_t)n;
        hdr_buf[used]   = '\0';
        const char* sep = strstr(hdr_buf, "\r\n\r\n");
        if (sep) {
            size_t hdr_len   = (size_t)((sep + 4) - hdr_buf);
            size_t body_tail = used - hdr_len;
            if (body_tail > 0u && parser)
                (void)summa_http_sse_parser_feed(parser, hdr_buf + hdr_len, body_tail);
            hdr_buf[hdr_len] = '\0';
            return true;
        }
    }
    return false;
}

/* Reads chunks from `fd` into `parser` until `log->count >= target_events` (or `log->comment_count >=
 * target_comments`) or timeout expires. */
static bool tcp_pump_sse_until(int                 fd,
                               SummaHttpSseParser* parser,
                               const EventLog*     log,
                               size_t              target_events,
                               size_t              target_comments,
                               int                 timeout_ms) {
    int elapsed = 0;
    while (elapsed < timeout_ms) {
        if (log->count >= target_events && log->comment_count >= target_comments)
            return true;
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
        int           pr  = poll(&pfd, 1u, 25);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (pr == 0) {
            elapsed += 25;
            continue;
        }
        char    buf[1024];
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0)
            return (log->count >= target_events && log->comment_count >= target_comments);
        (void)summa_http_sse_parser_feed(parser, buf, (size_t)n);
    }
    return (log->count >= target_events && log->comment_count >= target_comments);
}

/* ── Test 1: Wire Formatting & WHATWG Incremental Parser ──────────────────── */

void test_sse_formatter_and_parser_whatwg(void) {
    /* 1. Wire formatting checks */
    {
        char*  wire = nullptr;
        size_t len  = 0u;
        SUMMA_TEST_ASSERT(
            summa_http_sse_format_event("update", "line1\r\nline2\rline3", 18u, "42", 3000, &wire, &len));
        SCOPED_STR(owned, wire) {
            SUMMA_TEST_ASSERT_EQ_STR("id: 42\nevent: update\nretry: 3000\ndata: line1\ndata: line2\ndata: line3\n\n",
                                     owned);
        }
    }

    /* Empty data still emits `data:\n\n` per WHATWG */
    {
        char*  wire = nullptr;
        size_t len  = 0u;
        SUMMA_TEST_ASSERT(summa_http_sse_format_event(nullptr, "", 0u, nullptr, -1, &wire, &len));
        SCOPED_STR(owned, wire) {
            SUMMA_TEST_ASSERT_EQ_STR("data:\n\n", owned);
        }
    }

    /* Injection attempts in event or id are rejected */
    {
        char*  wire = nullptr;
        size_t len  = 0u;
        SUMMA_TEST_ASSERT(!summa_http_sse_format_event("bad\nevent", "ok", 2u, nullptr, -1, &wire, &len));
        SUMMA_TEST_ASSERT_NULL(wire);
        SUMMA_TEST_ASSERT(!summa_http_sse_format_event("ok", "ok", 2u, "1\r\ndata: evil", -1, &wire, &len));
        SUMMA_TEST_ASSERT_NULL(wire);
    }

    /* Multi-line comment splits safely without field injection */
    {
        char*  wire = nullptr;
        size_t len  = 0u;
        SUMMA_TEST_ASSERT(summa_http_sse_format_comment("keep\r\ndata: fake", &wire, &len));
        SCOPED_STR(owned, wire) {
            SUMMA_TEST_ASSERT_EQ_STR(": keep\n: data: fake\n\n", owned);
        }
    }

    /* 2. Parser: UTF-8 BOM + mixed line endings + byte-by-byte feeding */
    SCOPED_EVENT_LOG(log)
    SCOPED_SSE_PARSER(p, record_event_cb, log) {
        summa_http_sse_parser_set_comment_cb(p, record_comment_cb, log);

        static const char STREAM[] = "\xEF\xBB\xBF"
                                     ": first comment\r\n"
                                     "data: hello\r\n\r\n"
                                     "event: custom\r"
                                     "id: 7\r"
                                     "retry: 1500\r"
                                     "data: line A\r"
                                     "data:  leading-space\r"
                                     "data:\tkeep-tab\r\r"
                                     "data:\n\n"
                                     "id:\n"
                                     "retry: nope\n"
                                     "retry: -10\n"
                                     "retry: +5\n"
                                     "event: orphan-no-data\n\n"
                                     "data: after-reset\n\n"
                                     "data: incomplete-no-blank-line\n";

        /* Feed 1 byte at a time to exercise every boundary (BOM split, \r|\n split, field split). */
        for (size_t i = 0u; i < sizeof(STREAM) - 1u; ++i)
            SUMMA_TEST_ASSERT(summa_http_sse_parser_feed(p, &STREAM[i], 1u));
        summa_http_sse_parser_finish(p);

        SUMMA_TEST_ASSERT_EQ(1u, log->comment_count);
        SUMMA_TEST_ASSERT_EQ_STR("first comment", log->comments[0]);

        SUMMA_TEST_ASSERT_EQ(4u, log->count);

        /* Event 0: default event name, empty id */
        SUMMA_TEST_ASSERT_EQ_STR("message", log->events[0].event);
        SUMMA_TEST_ASSERT_EQ_STR("hello", log->events[0].data);
        SUMMA_TEST_ASSERT_EQ_STR("", log->events[0].id);
        SUMMA_TEST_ASSERT_EQ(-1, log->events[0].retry_ms);

        /* Event 1: custom event, id=7, retry=1500, multi-line with space & tab rules */
        SUMMA_TEST_ASSERT_EQ_STR("custom", log->events[1].event);
        SUMMA_TEST_ASSERT_EQ_STR("line A\n leading-space\n\tkeep-tab", log->events[1].data);
        SUMMA_TEST_ASSERT_EQ_STR("7", log->events[1].id);
        SUMMA_TEST_ASSERT_EQ(1500, log->events[1].retry_ms);

        /* Event 2: empty data dispatches with persisted id="7" and default event="message" */
        SUMMA_TEST_ASSERT_EQ_STR("message", log->events[2].event);
        SUMMA_TEST_ASSERT_EQ_STR("", log->events[2].data);
        SUMMA_TEST_ASSERT_EQ_STR("7", log->events[2].id);
        SUMMA_TEST_ASSERT_EQ(-1, log->events[2].retry_ms);

        /* Event 3: id reset to "", orphan event name cleared, invalid retries ignored */
        SUMMA_TEST_ASSERT_EQ_STR("message", log->events[3].event);
        SUMMA_TEST_ASSERT_EQ_STR("after-reset", log->events[3].data);
        SUMMA_TEST_ASSERT_EQ_STR("", log->events[3].id);
        SUMMA_TEST_ASSERT_EQ(-1, log->events[3].retry_ms);
        SUMMA_TEST_ASSERT_EQ(1500, summa_http_sse_parser_retry_ms(p));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_http_sse_parser_last_event_id(p));
    }

    /* 3. Parser: explicit \r | \n chunk split + NUL in id: ignored + field without colon */
    SCOPED_EVENT_LOG(log)
    SCOPED_SSE_PARSER(p, record_event_cb, log) {
        const char c1[] = "id: keep-me\r";
        const char c2[] = "\ndata: one\r";
        const char c3[] = "\n\r";
        const char c4[] = "\nid: bad\0nul\ndata\n\n";
        SUMMA_TEST_ASSERT(summa_http_sse_parser_feed(p, c1, sizeof(c1) - 1u));
        SUMMA_TEST_ASSERT(summa_http_sse_parser_feed(p, c2, sizeof(c2) - 1u));
        SUMMA_TEST_ASSERT(summa_http_sse_parser_feed(p, c3, sizeof(c3) - 1u));
        SUMMA_TEST_ASSERT(summa_http_sse_parser_feed(p, c4, sizeof(c4) - 1u));
        summa_http_sse_parser_finish(p);

        SUMMA_TEST_ASSERT_EQ(2u, log->count);
        SUMMA_TEST_ASSERT_EQ_STR("one", log->events[0].data);
        SUMMA_TEST_ASSERT_EQ_STR("keep-me", log->events[0].id);
        /* NUL-containing id was ignored; field `data` without colon dispatched empty data */
        SUMMA_TEST_ASSERT_EQ_STR("", log->events[1].data);
        SUMMA_TEST_ASSERT_EQ_STR("keep-me", log->events[1].id);
    }

    /* 4. Parser: false BOM prefix (\xEF\xBB + 'x') is NOT eaten */
    SCOPED_EVENT_LOG(log)
    SCOPED_SSE_PARSER(p, record_event_cb, log) {
        const char fake_bom[] = "\xEF\xBBx: ignored\ndata: ok\n\n";
        SUMMA_TEST_ASSERT(summa_http_sse_parser_feed(p, fake_bom, sizeof(fake_bom) - 1u));
        summa_http_sse_parser_finish(p);
        SUMMA_TEST_ASSERT_EQ(1u, log->count);
        SUMMA_TEST_ASSERT_EQ_STR("ok", log->events[0].data);
    }
}

/* ── Test 2: Loopback C Server Direct Streaming, Resume & Abrupt Disconnect ─ */

typedef struct DirectSseCtx {
    atomic_bool disconnect_detected;
    atomic_bool handler_exited;
} DirectSseCtx;

static void direct_sse_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    DirectSseCtx* ctx = userdata;

    if (strcmp(conn->req->path, "/stream") == 0) {
        char            xk[]     = "X-Sse-Server";
        char            xv[]     = "summa";
        SummaHttpHeader extra[1] = {{.name = xk, .value = xv}};

        SummaHttpSseWriter sse;
        if (!summa_http_sse_begin(&sse, conn, extra, 1u))
            return;

        const char* last_id = summa_http_sse_last_event_id(conn->req);
        int         start   = (last_id && *last_id) ? (atoi(last_id) + 1) : 1;

        (void)summa_http_sse_send_comment(&sse, "welcome-hb");
        for (int i = start; i < start + 3; ++i) {
            char idbuf[16];
            char databuf[64];
            snprintf(idbuf, sizeof(idbuf), "%d", i);
            snprintf(databuf, sizeof(databuf), "seq-%d\nsecond-line", i);
            (void)summa_http_sse_send(&sse, "tick", databuf, idbuf, (i == start) ? 2000 : -1);
        }
        summa_http_sse_close(&sse);
        return;
    }

    if (strcmp(conn->req->path, "/disconnect-watch") == 0) {
        SummaHttpSseWriter sse;
        if (!summa_http_sse_begin(&sse, conn, nullptr, 0u))
            return;
        (void)summa_http_sse_send(&sse, "ready", "go", "1", -1);

        for (int iter = 0; iter < 100; ++iter) {
            if (!summa_http_sse_wait(&sse, 25)) {
                atomic_store(&ctx->disconnect_detected, true);
                break;
            }
            if (!summa_http_sse_send(&sse, "ping", "alive", nullptr, -1)) {
                atomic_store(&ctx->disconnect_detected, true);
                break;
            }
        }
        summa_http_sse_close(&sse);
        atomic_store(&ctx->handler_exited, true);
        return;
    }

    resp->status = 404;
    summa_http_response_set_body_cstr(resp, "not found");
}

void test_sse_server_direct_streaming_and_disconnect(void) {
    DirectSseCtx          ctx = {.disconnect_detected = false, .handler_exited = false};
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.stream_handler        = direct_sse_handler;
    cfg.handler_userdata      = &ctx;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        /* 1. Initial multi-event SSE stream with comment heartbeat */
        SCOPED_FD(fd, tcp_connect_loopback(port))
        SCOPED_EVENT_LOG(log)
        SCOPED_SSE_PARSER(p, record_event_cb, log) {
            SUMMA_TEST_ASSERT(fd >= 0);
            summa_http_sse_parser_set_comment_cb(p, record_comment_cb, log);
            static const char REQ[] = "GET /stream HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));

            char hdrs[1024] = {0};
            SUMMA_TEST_ASSERT(tcp_read_sse_headers(fd, hdrs, sizeof(hdrs), p, 2000));
            SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(hdrs, "Content-Type: text/event-stream; charset=utf-8\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(hdrs, "Cache-Control: no-cache\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(hdrs, "X-Sse-Server: summa\r\n") != nullptr);

            SUMMA_TEST_ASSERT(tcp_pump_sse_until(fd, p, log, 3u, 1u, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("welcome-hb", log->comments[0]);
            SUMMA_TEST_ASSERT_EQ_STR("tick", log->events[0].event);
            SUMMA_TEST_ASSERT_EQ_STR("seq-1\nsecond-line", log->events[0].data);
            SUMMA_TEST_ASSERT_EQ_STR("1", log->events[0].id);
            SUMMA_TEST_ASSERT_EQ(2000, log->events[0].retry_ms);
            SUMMA_TEST_ASSERT_EQ_STR("seq-3\nsecond-line", log->events[2].data);
            SUMMA_TEST_ASSERT_EQ_STR("3", log->events[2].id);
        }

        /* 2. Resume with Last-Event-ID: 10 -> receives seq-11, seq-12, seq-13 */
        SCOPED_FD(fd, tcp_connect_loopback(port))
        SCOPED_EVENT_LOG(log)
        SCOPED_SSE_PARSER(p, record_event_cb, log) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "GET /stream HTTP/1.1\r\nHost: localhost\r\nLast-Event-ID: 10\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));

            char hdrs[1024] = {0};
            SUMMA_TEST_ASSERT(tcp_read_sse_headers(fd, hdrs, sizeof(hdrs), p, 2000));
            SUMMA_TEST_ASSERT(tcp_pump_sse_until(fd, p, log, 3u, 0u, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("11", log->events[0].id);
            SUMMA_TEST_ASSERT_EQ_STR("seq-11\nsecond-line", log->events[0].data);
            SUMMA_TEST_ASSERT_EQ_STR("13", log->events[2].id);
        }

        /* 3. Abrupt client disconnect is detected cleanly without SIGPIPE */
        SCOPED_EVENT_LOG(log)
        SCOPED_SSE_PARSER(p, record_event_cb, log) {
            int fd = tcp_connect_loopback(port);
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "GET /disconnect-watch HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            char hdrs[1024] = {0};
            SUMMA_TEST_ASSERT(tcp_read_sse_headers(fd, hdrs, sizeof(hdrs), p, 2000));
            SUMMA_TEST_ASSERT(tcp_pump_sse_until(fd, p, log, 1u, 0u, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("ready", log->events[0].event);
            /* Abruptly close client socket; server loop must notice and exit promptly. */
            close(fd);
        }

        for (int i = 0; i < 100 && !atomic_load(&ctx.handler_exited); ++i)
            sleep_ms(20);
        SUMMA_TEST_ASSERT(atomic_load(&ctx.disconnect_detected));
        SUMMA_TEST_ASSERT(atomic_load(&ctx.handler_exited));

        summa_http_server_stop(srv);
    }
}

/* ── Test 3: Clean summa_http_server_stop Interrupting Open SSE Stream ────── */

typedef struct StopInterruptCtx {
    atomic_bool stream_entered;
    atomic_bool stream_exited;
} StopInterruptCtx;

static void stop_interrupt_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)resp;
    (void)worker_id;
    (void)worker_tls;
    StopInterruptCtx* ctx = userdata;

    SummaHttpSseWriter sse;
    if (!summa_http_sse_begin(&sse, conn, nullptr, 0u))
        return;
    (void)summa_http_sse_send(&sse, "open", "waiting", "1", -1);
    atomic_store(&ctx->stream_entered, true);

    while (summa_http_sse_is_open(&sse)) {
        if (!summa_http_sse_wait(&sse, 50))
            break;
    }
    summa_http_sse_close(&sse);
    atomic_store(&ctx->stream_exited, true);
}

void test_sse_server_stop_interrupts_open_stream(void) {
    StopInterruptCtx      ctx = {.stream_entered = false, .stream_exited = false};
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.stream_handler        = stop_interrupt_handler;
    cfg.handler_userdata      = &ctx;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        SCOPED_FD(fd, tcp_connect_loopback(port))
        SCOPED_EVENT_LOG(log)
        SCOPED_SSE_PARSER(p, record_event_cb, log) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "GET /hold HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            char hdrs[1024] = {0};
            SUMMA_TEST_ASSERT(tcp_read_sse_headers(fd, hdrs, sizeof(hdrs), p, 2000));
            SUMMA_TEST_ASSERT(tcp_pump_sse_until(fd, p, log, 1u, 0u, 2000));
            SUMMA_TEST_ASSERT(atomic_load(&ctx.stream_entered));

            /* Stop server while client keeps the TCP connection open -> must NOT hang! */
            summa_http_server_stop(srv);
            SUMMA_TEST_ASSERT(atomic_load(&ctx.stream_exited));
        }
    }
}

/* ── Test 4: Non-Starving Hijacked SummaHttpSseHub Multi-Client Broadcast ── */

typedef struct HubTestCtx {
    SummaHttpSseHub*     hub;
    atomic_uint          accepted_count;
    atomic_uint          disconnect_count;
    atomic_uint_fast64_t last_ids[4];
} HubTestCtx;

static void hub_on_disconnect_cb(uint64_t client_id, void* userdata) {
    (void)client_id;
    HubTestCtx* ctx = userdata;
    atomic_fetch_add(&ctx->disconnect_count, 1u);
}

static void hub_server_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    HubTestCtx* ctx = userdata;

    if (strcmp(conn->req->path, "/events") == 0) {
        char            xk[]     = "X-Hub";
        char            xv[]     = "hijacked";
        SummaHttpHeader extra[1] = {{.name = xk, .value = xv}};
        uint64_t        cid      = summa_http_sse_hub_accept(ctx->hub, conn, extra, 1u);
        if (cid == 0u) {
            resp->status = 503;
            summa_http_response_set_body_cstr(resp, "hub full");
            return;
        }
        unsigned idx = atomic_fetch_add(&ctx->accepted_count, 1u);
        if (idx < 4u)
            atomic_store(&ctx->last_ids[idx], cid);
        return;
    }

    if (strcmp(conn->req->path, "/ping") == 0) {
        resp->status = 200;
        summa_http_response_set_header(resp, "Content-Type", "text/plain");
        summa_http_response_set_body_cstr(resp, "pong");
        return;
    }

    resp->status = 404;
    summa_http_response_set_body_cstr(resp, "nope");
}

void test_sse_hub_non_starving_broadcast(void) {
    HubTestCtx            ctx  = {0};
    SummaHttpSseHubConfig hcfg = summa_http_sse_hub_config_default();
    hcfg.max_clients           = 16u;
    hcfg.on_disconnect         = hub_on_disconnect_cb;
    hcfg.userdata              = &ctx;

    SCOPED_SSE_HUB(hub, &hcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(hub);
        ctx.hub = hub;

        /* Deliberately only 2 worker threads while attaching 4 concurrent SSE clients! */
        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.stream_handler        = hub_server_handler;
        scfg.handler_userdata      = &ctx;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);

            SCOPED_FD(c0, tcp_connect_loopback(port))
            SCOPED_FD(c1, tcp_connect_loopback(port))
            SCOPED_FD(c2, tcp_connect_loopback(port))
            SCOPED_FD(c3, tcp_connect_loopback(port))
            SCOPED_EVENT_LOG(l0)
            SCOPED_EVENT_LOG(l1)
            SCOPED_EVENT_LOG(l2)
            SCOPED_EVENT_LOG(l3)
            SCOPED_SSE_PARSER(p0, record_event_cb, l0)
            SCOPED_SSE_PARSER(p1, record_event_cb, l1)
            SCOPED_SSE_PARSER(p2, record_event_cb, l2)
            SCOPED_SSE_PARSER(p3, record_event_cb, l3) {
                int                 fds[4]     = {c0, c1, c2, c3};
                EventLog*           logs[4]    = {l0, l1, l2, l3};
                SummaHttpSseParser* parsers[4] = {p0, p1, p2, p3};

                for (int i = 0; i < 4; ++i) {
                    SUMMA_TEST_ASSERT(fds[i] >= 0);
                    summa_http_sse_parser_set_comment_cb(parsers[i], record_comment_cb, logs[i]);
                    static const char REQ[] = "GET /events HTTP/1.1\r\nHost: localhost\r\n\r\n";
                    SUMMA_TEST_ASSERT(tcp_send_all(fds[i], REQ, sizeof(REQ) - 1u));
                    char hdrs[1024] = {0};
                    SUMMA_TEST_ASSERT(tcp_read_sse_headers(fds[i], hdrs, sizeof(hdrs), parsers[i], 2000));
                    SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
                    SUMMA_TEST_ASSERT(strstr(hdrs, "X-Hub: hijacked\r\n") != nullptr);
                }

                for (int w = 0; w < 50 && summa_http_sse_hub_client_count(hub) < 4u; ++w)
                    sleep_ms(10);
                SUMMA_TEST_ASSERT_EQ(4u, summa_http_sse_hub_client_count(hub));

                /* 4 SSE clients attached on a 2-thread pool: regular HTTP requests MUST NOT starve! */
                for (int r = 0; r < 6; ++r) {
                    SCOPED_FD(pfd, tcp_connect_loopback(port)) {
                        SUMMA_TEST_ASSERT(pfd >= 0);
                        static const char PING[] = "GET /ping HTTP/1.1\r\nHost: localhost\r\n\r\n";
                        SUMMA_TEST_ASSERT(tcp_send_all(pfd, PING, sizeof(PING) - 1u));
                        char   resp[512];
                        size_t got = 0u;
                        SUMMA_TEST_ASSERT(tcp_recv_all_small(pfd, resp, sizeof(resp), &got));
                        SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
                        SUMMA_TEST_ASSERT(strstr(resp, "pong") != nullptr);
                    }
                }

                /* Broadcast event to all 4 clients */
                SUMMA_TEST_ASSERT_EQ(4u, summa_http_sse_hub_broadcast(hub, "news", "hello\nall", "100", 2500));
                for (int i = 0; i < 4; ++i) {
                    SUMMA_TEST_ASSERT(tcp_pump_sse_until(fds[i], parsers[i], logs[i], 1u, 0u, 2000));
                    SUMMA_TEST_ASSERT_EQ_STR("news", logs[i]->events[0].event);
                    SUMMA_TEST_ASSERT_EQ_STR("hello\nall", logs[i]->events[0].data);
                    SUMMA_TEST_ASSERT_EQ_STR("100", logs[i]->events[0].id);
                    SUMMA_TEST_ASSERT_EQ(2500, logs[i]->events[0].retry_ms);
                }

                /* Heartbeat to all 4 clients */
                SUMMA_TEST_ASSERT_EQ(4u, summa_http_sse_hub_heartbeat(hub, "hub-hb"));
                for (int i = 0; i < 4; ++i) {
                    SUMMA_TEST_ASSERT(tcp_pump_sse_until(fds[i], parsers[i], logs[i], 1u, 1u, 2000));
                    SUMMA_TEST_ASSERT_EQ_STR("hub-hb", logs[i]->comments[0]);
                }

                /* Targeted send_to one specific client */
                uint64_t cid1 = atomic_load(&ctx.last_ids[1]);
                SUMMA_TEST_ASSERT(cid1 > 0u);
                SUMMA_TEST_ASSERT(summa_http_sse_hub_send_to(hub, cid1, "dm", "only-c1", "101", -1));
                SUMMA_TEST_ASSERT(!summa_http_sse_hub_send_to(hub, 999999u, "dm", "nobody", nullptr, -1));

                /* Find which socket received the targeted message (acceptance order may race across 2 threads). */
                size_t dm_hits = 0u;
                for (int i = 0; i < 4; ++i) {
                    if (tcp_pump_sse_until(fds[i], parsers[i], logs[i], 2u, 1u, 150)) {
                        SUMMA_TEST_ASSERT_EQ_STR("dm", logs[i]->events[1].event);
                        SUMMA_TEST_ASSERT_EQ_STR("only-c1", logs[i]->events[1].data);
                        dm_hits++;
                    }
                }
                SUMMA_TEST_ASSERT_EQ(1u, dm_hits);

                /* Close client 0 abruptly and verify monitor thread detects disconnect & reaps it */
                close(c0);
                c0 = -1;
                for (int w = 0; w < 80 && summa_http_sse_hub_client_count(hub) > 3u; ++w)
                    sleep_ms(25);
                SUMMA_TEST_ASSERT_EQ(3u, summa_http_sse_hub_client_count(hub));
                for (int w = 0; w < 40 && atomic_load(&ctx.disconnect_count) < 1u; ++w)
                    sleep_ms(25);
                SUMMA_TEST_ASSERT(atomic_load(&ctx.disconnect_count) >= 1u);

                /* Stopping the HTTP server while 3 hijacked SSE clients remain in hub MUST NOT hang! */
                summa_http_server_stop(srv);
            }
        }
        /* Hub still shuts down cleanly after server is already stopped & destroyed. */
        summa_http_sse_hub_stop(hub);
    }
}

/* ── Test 5: Scheme SSE API & Live Streaming Scheme Server ────────────────── */

void test_sse_scheme_api_and_live_server(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
        SUMMA_TEST_ASSERT(summa_http_sse_scheme_register(env));

        /* 1. Pure Scheme formatting, parsing, Last-Event-ID, and descriptor tests */
        static const char UNIT_EXPR[] =
            "(let* ((w1 (sse-format-event '((event . \"alert\") (data . \"a\\nb\") (id . \"7\") (retry . 2500))))\n"
            "       (w2 (sse-format-event '((data . \"\"))))\n"
            "       (wc (sse-format-event '((comment . \"ping\"))))\n"
            "       (evs (sse-parse-events (string-append wc w1 w2)))\n"
            "       (e1 (car evs))\n"
            "       (e2 (cadr evs))\n"
            "       (req1 '((headers . ((\"Last-Event-ID\" . \"99\")))))\n"
            "       (req2 '((headers . ((\"Host\" . \"localhost\")))))\n"
            "       (resp (http-sse-response '((\"X-A\" . \"1\")) '(((data . \"x\"))))))\n"
            "  (and (string=? wc \": ping\\n\\n\")\n"
            "       (string=? w2 \"data:\\n\\n\")\n"
            "       (= (length evs) 2)\n"
            "       (string=? (cdr (assq 'event e1)) \"alert\")\n"
            "       (string=? (cdr (assq 'data e1)) \"a\\nb\")\n"
            "       (string=? (cdr (assq 'id e1)) \"7\")\n"
            "       (= (cdr (assq 'retry e1)) 2500)\n"
            "       (string=? (cdr (assq 'event e2)) \"message\")\n"
            "       (string=? (cdr (assq 'data e2)) \"\")\n"
            "       (string=? (cdr (assq 'id e2)) \"7\")\n"
            "       (not (cdr (assq 'retry e2)))\n"
            "       (string=? (http-request-last-event-id req1) \"99\")\n"
            "       (not (http-request-last-event-id req2))\n"
            "       (http-sse-response? resp)\n"
            "       (not (http-sse-response? (http-response 200 '() \"plain\")))))\n";

        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, UNIT_EXPR, &res);
        if (err.had)
            printf("scheme sse unit err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        summa_scheme_value_free(&res);

        /* 2. Live Scheme server with both list-based and thunk-based SSE streaming */
        static const char SRV_PROG[] =
            "(define srv\n"
            "  (make-web-server\n"
            "    `((hostname . \"127.0.0.1\")\n"
            "      (port . 0)\n"
            "      (thread-count . 2)\n"
            "      (handler . ,(lambda (req)\n"
            "                    (cond\n"
            "                      ((string=? (http-request-path req) \"/sse-list\")\n"
            "                       (http-sse-response '((\"X-Scm-Mode\" . \"list\"))\n"
            "                         '(((comment . \"list-hb\"))\n"
            "                           ((event . \"greet\") (data . \"hi\\nthere\") (id . \"1\") (retry . 1000))\n"
            "                           ((data . \"done\")))))\n"
            "                      ((string=? (http-request-path req) \"/sse-live\")\n"
            "                       (let ((lid (http-request-last-event-id req)))\n"
            "                         (http-sse-response '((\"X-Scm-Mode\" . \"live\"))\n"
            "                           (lambda (stream)\n"
            "                             (sse-comment! stream \"live-hb\")\n"
            "                             (sse-send! stream\n"
            "                               (list (cons 'event \"resume\")\n"
            "                                     (cons 'data (if lid lid \"fresh\"))\n"
            "                                     (cons 'id \"20\")))\n"
            "                             (if (sse-open? stream)\n"
            "                                 (sse-send! stream '((data . \"final\"))))\n"
            "                             (sse-close! stream)))))\n"
            "                      ((string=? (http-request-path req) \"/echo\")\n"
            "                       (http-response 200 '((\"Content-Type\" . \"text/plain\"))\n"
            "                                      (http-request-body req)))\n"
            "                      (else (http-response 404 '() \"nope\"))))))))\n"
            "(web-server-start! srv)\n"
            "(web-server-port srv)\n";

        SummaSchemeValue port_val = summa_make_scheme_unspecified();
        err                       = summa_scheme_eval_cstr(env, SRV_PROG, &port_val);
        if (err.had)
            printf("scheme sse srv err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(port_val.type == SummaSchemeIntegerType && port_val.value.integer.value > 0);
        uint16_t port = (uint16_t)port_val.value.integer.value;
        summa_scheme_value_free(&port_val);

        /* 2a. List-backed SSE response from Scheme */
        SCOPED_FD(fd, tcp_connect_loopback(port))
        SCOPED_EVENT_LOG(log)
        SCOPED_SSE_PARSER(p, record_event_cb, log) {
            SUMMA_TEST_ASSERT(fd >= 0);
            summa_http_sse_parser_set_comment_cb(p, record_comment_cb, log);
            static const char REQ[] = "GET /sse-list HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            char hdrs[1024] = {0};
            SUMMA_TEST_ASSERT(tcp_read_sse_headers(fd, hdrs, sizeof(hdrs), p, 2000));
            SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(hdrs, "Content-Type: text/event-stream; charset=utf-8\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(hdrs, "X-Scm-Mode: list\r\n") != nullptr);

            SUMMA_TEST_ASSERT(tcp_pump_sse_until(fd, p, log, 2u, 1u, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("list-hb", log->comments[0]);
            SUMMA_TEST_ASSERT_EQ_STR("greet", log->events[0].event);
            SUMMA_TEST_ASSERT_EQ_STR("hi\nthere", log->events[0].data);
            SUMMA_TEST_ASSERT_EQ_STR("1", log->events[0].id);
            SUMMA_TEST_ASSERT_EQ(1000, log->events[0].retry_ms);
            SUMMA_TEST_ASSERT_EQ_STR("message", log->events[1].event);
            SUMMA_TEST_ASSERT_EQ_STR("done", log->events[1].data);
            SUMMA_TEST_ASSERT_EQ_STR("1", log->events[1].id);
        }

        /* 2b. Live thunk-backed SSE response with Last-Event-ID */
        SCOPED_FD(fd, tcp_connect_loopback(port))
        SCOPED_EVENT_LOG(log)
        SCOPED_SSE_PARSER(p, record_event_cb, log) {
            SUMMA_TEST_ASSERT(fd >= 0);
            summa_http_sse_parser_set_comment_cb(p, record_comment_cb, log);
            static const char REQ[] = "GET /sse-live HTTP/1.1\r\nHost: localhost\r\nLast-Event-ID: 19\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            char hdrs[1024] = {0};
            SUMMA_TEST_ASSERT(tcp_read_sse_headers(fd, hdrs, sizeof(hdrs), p, 2000));
            SUMMA_TEST_ASSERT(strstr(hdrs, "X-Scm-Mode: live\r\n") != nullptr);

            SUMMA_TEST_ASSERT(tcp_pump_sse_until(fd, p, log, 2u, 1u, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("live-hb", log->comments[0]);
            SUMMA_TEST_ASSERT_EQ_STR("resume", log->events[0].event);
            SUMMA_TEST_ASSERT_EQ_STR("19", log->events[0].data);
            SUMMA_TEST_ASSERT_EQ_STR("20", log->events[0].id);
            SUMMA_TEST_ASSERT_EQ_STR("final", log->events[1].data);
        }

        /* 2c. Normal POST request with body still works alongside SSE streaming */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "POST /echo HTTP/1.1\r\nHost: localhost\r\nContent-Length: 9\r\n\r\nhello-sse";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            char   resp[512];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "hello-sse") != nullptr);
        }

        SummaSchemeValue stop_v = summa_make_scheme_unspecified();
        err = summa_scheme_eval_cstr(env, "(begin (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
        SUMMA_TEST_ASSERT(!err.had);
        summa_scheme_value_free(&stop_v);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_sse", argc, argv);
    SUMMA_TEST_RUN(test_sse_formatter_and_parser_whatwg);
    SUMMA_TEST_RUN(test_sse_server_direct_streaming_and_disconnect);
    SUMMA_TEST_RUN(test_sse_server_stop_interrupts_open_stream);
    SUMMA_TEST_RUN(test_sse_hub_non_starving_broadcast);
    SUMMA_TEST_RUN(test_sse_scheme_api_and_live_server);
    return summa_test_end();
}
