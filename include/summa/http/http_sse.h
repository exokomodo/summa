#ifndef SUMMA_HTTP_SSE_H
#define SUMMA_HTTP_SSE_H

/*
 * summa/http/http_sse.h — Server-Sent Events (SSE) server-side streaming writer,
 *                         non-starving hijack broadcast hub, reusable WHATWG
 *                         text/event-stream parser, and optional Scheme bindings.
 * Single-file STB-style C23 library. Zero external dependencies (C23 + POSIX).
 *
 * Define SUMMA_HTTP_SSE_IMPLEMENTATION in exactly one translation unit before
 * including this header for the C API.
 * Optionally define SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION in one translation unit
 * for the Scheme (summa http) SSE bridge (`summa_http_sse_scheme_register`).
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/http/http.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_SSE_CONTENT_TYPE "text/event-stream; charset=utf-8"

/* Direct server-side SSE stream writer bound to a SummaHttpConn in a stream_handler. */
typedef struct SummaHttpSseWriter {
    atomic_int         fd;
    const atomic_bool* stop_requested;
    summa_wp_mutex_t   mu;
    bool               mu_init;
    bool               owns_fd;
    atomic_bool        open;
} SummaHttpSseWriter;

/* Optional disconnect callback invoked by SummaHttpSseHub outside internal locks. */
typedef void (*SummaHttpSseDisconnectFn)(uint64_t client_id, void* userdata);

typedef struct SummaHttpSseHubConfig {
    size_t                   max_clients;           /* 0 = default (1024) */
    int                      heartbeat_interval_ms; /* 0 = manual heartbeats only */
    const char*              heartbeat_comment;     /* nullptr = "keep-alive" */
    int                      write_timeout_ms;      /* 0 = default (1000 ms) */
    const atomic_bool*       stop_requested;        /* optional external stop flag */
    SummaHttpSseDisconnectFn on_disconnect;
    void*                    userdata;
} SummaHttpSseHubConfig;

typedef struct SummaHttpSseHub SummaHttpSseHub;

/* Single dispatched WHATWG Server-Sent Event. All string pointers are non-null,
 * NUL-terminated, and valid for the duration of the callback invocation. */
typedef struct SummaHttpSseEvent {
    const char* event; /* defaults to "message" when omitted */
    size_t      event_len;
    const char* data; /* single trailing '\n' stripped per WHATWG */
    size_t      data_len;
    const char* last_event_id; /* persisted across events; "" if unset/reset */
    size_t      last_event_id_len;
    int64_t     retry_ms; /* >= 0 if specified in this event block, else -1 */
} SummaHttpSseEvent;

typedef void (*SummaHttpSseEventFn)(const SummaHttpSseEvent* event, void* userdata);
typedef void (*SummaHttpSseCommentFn)(const char* comment, size_t comment_len, void* userdata);

/* Incremental WHATWG text/event-stream parser state machine. */
typedef struct SummaHttpSseParser {
    SummaHttpSseEventFn   on_event;
    void*                 userdata;
    SummaHttpSseCommentFn on_comment;
    void*                 comment_userdata;

    char*  line_buf;
    size_t line_len;
    size_t line_cap;

    char*  data_buf;
    size_t data_len;
    size_t data_cap;

    char*  event_buf;
    size_t event_len;
    size_t event_cap;

    char*  last_id_buf;
    size_t last_id_len;
    size_t last_id_cap;

    int64_t retry_ms;
    int64_t event_retry_ms;

    uint8_t bom_buf[3];
    uint8_t bom_len;
    bool    bom_done;
    bool    saw_cr;
    bool    oom;
} SummaHttpSseParser;

/* ── API: Request & Wire Formatting ───────────────────────────────────────── */

/* Returns the request's Last-Event-ID header value, or nullptr if absent. */
const char* summa_http_sse_last_event_id(const SummaHttpRequest* req);

/* Formats a single SSE event block into a newly allocated buffer (caller frees `*out_buf`).
 * Rejects embedded '\r' or '\n' in `event` or `id` (returns false) to prevent injection.
 * Splits `data` across '\r\n', '\n', and '\r' into consecutive `data:` lines.
 * Emits `data:\n\n` when `data != nullptr && data_len == 0`.
 * Emits `retry: <ms>\n` when `retry_ms >= 0`. */
bool summa_http_sse_format_event(const char* event,
                                 const char* data,
                                 size_t      data_len,
                                 const char* id,
                                 int64_t     retry_ms,
                                 char**      out_buf,
                                 size_t*     out_len);

/* Formats an SSE comment block (`: <comment>\n\n`, splitting multi-line comments cleanly).
 * Caller frees `*out_buf`. */
bool summa_http_sse_format_comment(const char* comment, char** out_buf, size_t* out_len);

/* ── API: Direct Server-Side SSE Writer ───────────────────────────────────── */

/* Writes HTTP/1.1 200 OK SSE headers on `conn`, sets `conn->response_sent = true`,
 * and initializes `sse`. Safe to send from multiple threads until `summa_http_sse_close`. */
bool summa_http_sse_begin(SummaHttpSseWriter*    sse,
                          SummaHttpConn*         conn,
                          const SummaHttpHeader* extra_headers,
                          size_t                 extra_count);

/* Sends an SSE event (NUL-terminated `data` or nullptr). Thread-safe. */
bool summa_http_sse_send(
    SummaHttpSseWriter* sse, const char* event, const char* data, const char* id, int64_t retry_ms);

/* Sends an SSE event with explicit `data_len`. Thread-safe. */
bool summa_http_sse_send_n(
    SummaHttpSseWriter* sse, const char* event, const char* data, size_t data_len, const char* id, int64_t retry_ms);

/* Sends pre-formatted SSE wire bytes atomically. Thread-safe. */
bool summa_http_sse_send_raw(SummaHttpSseWriter* sse, const char* wire, size_t wire_len);

/* Sends a keep-alive comment (`: <comment>\n\n`). Thread-safe. */
bool summa_http_sse_send_comment(SummaHttpSseWriter* sse, const char* comment);

/* Returns true iff the stream is open, server stop has not been requested, and the
 * peer socket has not disconnected (non-blocking poll + MSG_PEEK check). */
bool summa_http_sse_is_open(const SummaHttpSseWriter* sse);

/* Waits up to `timeout_ms` while monitoring peer disconnect and server stop_requested.
 * Returns true if the stream is still open after `timeout_ms`, false if closed/stopping. */
bool summa_http_sse_wait(const SummaHttpSseWriter* sse, int timeout_ms);

/* Marks the writer closed and releases internal synchronization resources (idempotent). */
void summa_http_sse_close(SummaHttpSseWriter* sse);

/* ── API: Non-Starving Hijacked SSE Broadcast Hub ─────────────────────────── */

SummaHttpSseHubConfig summa_http_sse_hub_config_default(void);
SummaHttpSseHub*      summa_http_sse_hub_create(const SummaHttpSseHubConfig* cfg);

/* Sends SSE headers on `conn`, hijacks the socket via `summa_http_conn_hijack(conn)` so the
 * worker thread returns immediately, and registers the client on `hub`.
 * Returns a non-zero client_id on success, or 0 on failure. */
uint64_t summa_http_sse_hub_accept(SummaHttpSseHub*       hub,
                                   SummaHttpConn*         conn,
                                   const SummaHttpHeader* extra_headers,
                                   size_t                 extra_count);

/* Broadcasts an event to all live clients. Returns number of clients reached. */
size_t summa_http_sse_hub_broadcast(
    SummaHttpSseHub* hub, const char* event, const char* data, const char* id, int64_t retry_ms);

/* Broadcasts an event with explicit `data_len` to all live clients. */
size_t summa_http_sse_hub_broadcast_n(
    SummaHttpSseHub* hub, const char* event, const char* data, size_t data_len, const char* id, int64_t retry_ms);

/* Sends an event to one specific client_id. Returns true on success. */
bool summa_http_sse_hub_send_to(
    SummaHttpSseHub* hub, uint64_t client_id, const char* event, const char* data, const char* id, int64_t retry_ms);

/* Sends a comment heartbeat (`: <comment>\n\n`, default "keep-alive") to all live clients. */
size_t summa_http_sse_hub_heartbeat(SummaHttpSseHub* hub, const char* comment);

/* Disconnects a specific client_id from the hub. Returns true if found. */
bool summa_http_sse_hub_disconnect(SummaHttpSseHub* hub, uint64_t client_id);

/* Returns the current count of live clients attached to `hub`. */
size_t summa_http_sse_hub_client_count(SummaHttpSseHub* hub);

/* Stops the monitor thread and closes all attached client sockets (idempotent). */
void summa_http_sse_hub_stop(SummaHttpSseHub* hub);

/* Stops and frees `hub`. Safe on nullptr. */
void summa_http_sse_hub_destroy(SummaHttpSseHub* hub);

/* ── API: Reusable WHATWG Incremental Event-Stream Parser ─────────────────── */

void        summa_http_sse_parser_init(SummaHttpSseParser* parser, SummaHttpSseEventFn cb, void* userdata);
void        summa_http_sse_parser_set_comment_cb(SummaHttpSseParser* parser, SummaHttpSseCommentFn cb, void* userdata);
bool        summa_http_sse_parser_feed(SummaHttpSseParser* parser, const char* chunk, size_t len);
void        summa_http_sse_parser_finish(SummaHttpSseParser* parser);
void        summa_http_sse_parser_reset(SummaHttpSseParser* parser);
void        summa_http_sse_parser_free(SummaHttpSseParser* parser);
const char* summa_http_sse_parser_last_event_id(const SummaHttpSseParser* parser);
int64_t     summa_http_sse_parser_retry_ms(const SummaHttpSseParser* parser);

#endif /* SUMMA_HTTP_SSE_H */

/* ── Optional Scheme Bridge Declarations ──────────────────────────────────── */
#if defined(SUMMA_HTTP_SSE_SCHEME) || defined(SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION) || defined(SUMMA_SCHEME_H) || \
    defined(SUMMA_HTTP_SCHEME_H)
#ifndef SUMMA_HTTP_SSE_SCHEME_H
#define SUMMA_HTTP_SSE_SCHEME_H

#if !defined(SUMMA_HTTP_SCHEME_H) && !defined(SUMMA_SCHEME_H)
#include <summa/http/http_scheme.h>
#endif

/* Registers (summa http) SSE procedures and live streaming hook into `env`. */
bool summa_http_sse_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_HTTP_SSE_SCHEME_H */
#endif

/* ── C Implementation ─────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_SSE_IMPLEMENTATION
#ifndef SUMMA_HTTP_SSE_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_SSE_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ── Internal Synchronization & Buffer Helpers ────────────────────────────── */

inline static void summa_http_sse_mu_init(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_init(mu, mtx_plain);
#else
    pthread_mutex_init(mu, nullptr);
#endif
}

inline static void summa_http_sse_mu_destroy(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_destroy(mu);
#else
    pthread_mutex_destroy(mu);
#endif
}

inline static void summa_http_sse_mu_lock(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_lock(mu);
#else
    pthread_mutex_lock(mu);
#endif
}

inline static void summa_http_sse_mu_unlock(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_unlock(mu);
#else
    pthread_mutex_unlock(mu);
#endif
}

static uint64_t summa_http_sse_now_ms(void) {
    struct timespec ts = {0};
#ifdef CLOCK_MONOTONIC
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static bool summa_http_sse_eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static char* summa_http_sse_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

typedef struct SummaHttpSseBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpSseBuf;

static bool summa_http_sse_buf_reserve(SummaHttpSseBuf* b, size_t add) {
    if (add > SIZE_MAX - b->len - 1u)
        return false;
    size_t need = b->len + add + 1u;
    if (need <= b->cap)
        return true;
    size_t ncap = b->cap ? b->cap * 2u : 128u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    char* np = realloc(b->data, ncap);
    if (!np)
        return false;
    b->data = np;
    b->cap  = ncap;
    return true;
}

static bool summa_http_sse_buf_append_n(SummaHttpSseBuf* b, const char* s, size_t n) {
    if (!summa_http_sse_buf_reserve(b, n))
        return false;
    if (n > 0u && s)
        memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_http_sse_buf_append(SummaHttpSseBuf* b, const char* s) {
    return summa_http_sse_buf_append_n(b, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_http_sse_buf_putc(SummaHttpSseBuf* b, char c) {
    return summa_http_sse_buf_append_n(b, &c, 1u);
}

static void summa_http_sse_append_sanitized(char* dst, size_t* io_w, const char* s) {
    for (size_t i = 0u; s && s[i] != '\0'; ++i) {
        char c         = s[i];
        dst[(*io_w)++] = (c == '\r' || c == '\n') ? ' ' : c;
    }
}

static bool summa_http_sse_has_crlf(const char* s) {
    if (!s)
        return false;
    for (const char* p = s; *p != '\0'; ++p) {
        if (*p == '\r' || *p == '\n')
            return true;
    }
    return false;
}

static void summa_http_sse_tune_socket(int fd, bool nonblock) {
    if (fd < 0)
        return;
#ifdef TCP_NODELAY
    int one = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#endif
#ifdef SO_NOSIGPIPE
    int nosig = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif
    if (nonblock) {
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0 && !(fl & O_NONBLOCK))
            (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    }
}

static bool summa_http_sse_send_all(
    int fd, const void* data, size_t len, int write_timeout_ms, const atomic_bool* stop_requested) {
    if (fd < 0)
        return false;
    const char* p          = data;
    size_t      sent       = 0u;
    int         max_wait   = (write_timeout_ms > 0) ? write_timeout_ms : 5000;
    int         elapsed_ms = 0;

    while (sent < len) {
        if (stop_requested && atomic_load(stop_requested))
            return false;
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        ssize_t n = send(fd, p + sent, len - sent, flags);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (elapsed_ms >= max_wait)
                    return false;
                int           slice = (max_wait - elapsed_ms < 50) ? (max_wait - elapsed_ms) : 50;
                struct pollfd pfd   = {.fd = fd, .events = POLLOUT};
                int           pr    = poll(&pfd, 1u, slice);
                if (pr < 0) {
                    if (errno == EINTR)
                        continue;
                    return false;
                }
                if (pr == 0) {
                    elapsed_ms += slice;
                    continue;
                }
                if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
                    return false;
                continue;
            }
            return false;
        }
        if (n == 0)
            return false;
        sent += (size_t)n;
        elapsed_ms = 0;
    }
    return true;
}

static bool summa_http_sse_fd_alive(int fd) {
    if (fd < 0)
        return false;
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
#ifdef POLLRDHUP
    pfd.events |= POLLRDHUP;
#endif
    int pr = poll(&pfd, 1u, 0);
    if (pr < 0)
        return (errno == EINTR);
    if (pr == 0)
        return true;
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
        return false;
#ifdef POLLRDHUP
    if (pfd.revents & POLLRDHUP)
        return false;
#endif
    if (pfd.revents & POLLIN) {
        char b          = 0;
        int  peek_flags = MSG_PEEK;
#ifdef MSG_DONTWAIT
        peek_flags |= MSG_DONTWAIT;
#endif
        ssize_t n = recv(fd, &b, 1u, peek_flags);
        if (n == 0)
            return false;
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
            return false;
    }
    return true;
}

static bool summa_http_sse_send_response_headers(int                    fd,
                                                 const SummaHttpHeader* extra_headers,
                                                 size_t                 extra_count,
                                                 const atomic_bool*     stop_requested) {
    bool   has_ct   = false;
    bool   has_cc   = false;
    bool   has_conn = false;
    size_t hdr_sz   = 256u;

    for (size_t i = 0u; i < extra_count; ++i) {
        const char* k = extra_headers[i].name;
        const char* v = extra_headers[i].value;
        if (!k || !v)
            continue;
        if (summa_http_sse_eq_ci(k, "content-type"))
            has_ct = true;
        else if (summa_http_sse_eq_ci(k, "cache-control"))
            has_cc = true;
        else if (summa_http_sse_eq_ci(k, "connection"))
            has_conn = true;
        hdr_sz += strlen(k) + strlen(v) + 4u;
    }

    size_t cap = hdr_sz + 128u;
    char   stack_buf[2048];
    char*  buf = (cap <= sizeof(stack_buf)) ? stack_buf : malloc(cap);
    if (!buf)
        return false;

    size_t pos = (size_t)snprintf(buf, cap, "HTTP/1.1 200 OK\r\n");
    if (!has_ct)
        pos += (size_t)snprintf(buf + pos, cap - pos, "Content-Type: " SUMMA_HTTP_SSE_CONTENT_TYPE "\r\n");
    if (!has_cc)
        pos += (size_t)snprintf(buf + pos, cap - pos, "Cache-Control: no-cache\r\n");
    if (!has_conn)
        pos += (size_t)snprintf(buf + pos, cap - pos, "Connection: keep-alive\r\n");

    for (size_t i = 0u; i < extra_count; ++i) {
        const char* k = extra_headers[i].name;
        const char* v = extra_headers[i].value;
        if (!k || !v)
            continue;
        summa_http_sse_append_sanitized(buf, &pos, k);
        buf[pos++] = ':';
        buf[pos++] = ' ';
        summa_http_sse_append_sanitized(buf, &pos, v);
        buf[pos++] = '\r';
        buf[pos++] = '\n';
    }
    buf[pos++] = '\r';
    buf[pos++] = '\n';

    bool ok = summa_http_sse_send_all(fd, buf, pos, 5000, stop_requested);
    if (buf != stack_buf)
        free(buf);
    return ok;
}

/* ── Request & Wire Formatting API ────────────────────────────────────────── */

const char* summa_http_sse_last_event_id(const SummaHttpRequest* req) {
    if (!req)
        return nullptr;
    return summa_http_request_header(req, "last-event-id");
}

bool summa_http_sse_format_event(const char* event,
                                 const char* data,
                                 size_t      data_len,
                                 const char* id,
                                 int64_t     retry_ms,
                                 char**      out_buf,
                                 size_t*     out_len) {
    if (out_buf)
        *out_buf = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_buf)
        return false;

    if (summa_http_sse_has_crlf(event) || summa_http_sse_has_crlf(id))
        return false;

    bool has_event = (event != nullptr && *event != '\0');
    bool has_id    = (id != nullptr);
    bool has_retry = (retry_ms >= 0);
    bool has_data  = (data != nullptr);
    if (!has_event && !has_id && !has_retry && !has_data)
        return false;

    SummaHttpSseBuf sb = {0};

    if (has_id) {
        if (*id == '\0') {
            if (!summa_http_sse_buf_append(&sb, "id:\n"))
                goto fail;
        } else {
            if (!summa_http_sse_buf_append(&sb, "id: ") || !summa_http_sse_buf_append(&sb, id) ||
                !summa_http_sse_buf_putc(&sb, '\n')) {
                goto fail;
            }
        }
    }

    if (has_event) {
        if (!summa_http_sse_buf_append(&sb, "event: ") || !summa_http_sse_buf_append(&sb, event) ||
            !summa_http_sse_buf_putc(&sb, '\n')) {
            goto fail;
        }
    }

    if (has_retry) {
        char rbuf[48];
        int  rlen = snprintf(rbuf, sizeof(rbuf), "retry: %" PRId64 "\n", retry_ms);
        if (rlen <= 0 || !summa_http_sse_buf_append_n(&sb, rbuf, (size_t)rlen))
            goto fail;
    }

    if (has_data) {
        if (data_len == 0u) {
            if (!summa_http_sse_buf_append(&sb, "data:\n"))
                goto fail;
        } else {
            size_t pos = 0u;
            for (;;) {
                size_t line_start = pos;
                while (pos < data_len && data[pos] != '\n' && data[pos] != '\r')
                    ++pos;
                size_t line_len = pos - line_start;
                if (line_len == 0u) {
                    if (!summa_http_sse_buf_append(&sb, "data:\n"))
                        goto fail;
                } else {
                    if (!summa_http_sse_buf_append(&sb, "data: ") ||
                        !summa_http_sse_buf_append_n(&sb, data + line_start, line_len) ||
                        !summa_http_sse_buf_putc(&sb, '\n')) {
                        goto fail;
                    }
                }
                if (pos >= data_len)
                    break;
                if (data[pos] == '\r' && pos + 1u < data_len && data[pos + 1u] == '\n')
                    pos += 2u;
                else
                    pos += 1u;
                /* If data ended right on a newline, emit one trailing empty `data:` line
                 * so WHATWG parsing reconstructs the trailing '\n' losslessly. */
                if (pos == data_len) {
                    if (!summa_http_sse_buf_append(&sb, "data:\n"))
                        goto fail;
                    break;
                }
            }
        }
    }

    if (!summa_http_sse_buf_putc(&sb, '\n'))
        goto fail;

    *out_buf = sb.data;
    if (out_len)
        *out_len = sb.len;
    return true;

fail:
    free(sb.data);
    return false;
}

bool summa_http_sse_format_comment(const char* comment, char** out_buf, size_t* out_len) {
    if (out_buf)
        *out_buf = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_buf)
        return false;

    SummaHttpSseBuf sb = {0};
    if (!comment || *comment == '\0') {
        if (!summa_http_sse_buf_append(&sb, ":\n\n")) {
            free(sb.data);
            return false;
        }
        *out_buf = sb.data;
        if (out_len)
            *out_len = sb.len;
        return true;
    }

    size_t clen = strlen(comment);
    size_t pos  = 0u;
    for (;;) {
        size_t line_start = pos;
        while (pos < clen && comment[pos] != '\n' && comment[pos] != '\r')
            ++pos;
        size_t line_len = pos - line_start;
        if (line_len == 0u) {
            if (!summa_http_sse_buf_append(&sb, ":\n"))
                goto fail;
        } else {
            if (!summa_http_sse_buf_append(&sb, ": ") ||
                !summa_http_sse_buf_append_n(&sb, comment + line_start, line_len) ||
                !summa_http_sse_buf_putc(&sb, '\n')) {
                goto fail;
            }
        }
        if (pos >= clen)
            break;
        if (comment[pos] == '\r' && pos + 1u < clen && comment[pos + 1u] == '\n')
            pos += 2u;
        else
            pos += 1u;
        if (pos == clen)
            break;
    }

    if (!summa_http_sse_buf_putc(&sb, '\n'))
        goto fail;

    *out_buf = sb.data;
    if (out_len)
        *out_len = sb.len;
    return true;

fail:
    free(sb.data);
    return false;
}

/* ── Direct Server-Side SSE Writer ────────────────────────────────────────── */

bool summa_http_sse_begin(SummaHttpSseWriter*    sse,
                          SummaHttpConn*         conn,
                          const SummaHttpHeader* extra_headers,
                          size_t                 extra_count) {
    if (!sse)
        return false;
    memset(sse, 0, sizeof(*sse));
    atomic_init(&sse->fd, -1);
    atomic_init(&sse->open, false);

    if (!conn || conn->client_fd < 0 || conn->response_sent || conn->hijacked)
        return false;

    summa_http_sse_tune_socket(conn->client_fd, false);
    if (!summa_http_sse_send_response_headers(conn->client_fd, extra_headers, extra_count, conn->stop_requested))
        return false;

    conn->response_sent = true;
    sse->stop_requested = conn->stop_requested;
    sse->owns_fd        = false;
    summa_http_sse_mu_init(&sse->mu);
    sse->mu_init = true;
    atomic_store(&sse->fd, conn->client_fd);
    atomic_store(&sse->open, true);
    return true;
}

static bool summa_http_sse_writer_write_raw(SummaHttpSseWriter* sse, const char* buf, size_t len) {
    if (!sse || !atomic_load(&sse->open))
        return false;
    if (sse->stop_requested && atomic_load(sse->stop_requested)) {
        atomic_store(&sse->open, false);
        return false;
    }
    if (!sse->mu_init)
        return false;

    summa_http_sse_mu_lock(&sse->mu);
    int  fd = atomic_load(&sse->fd);
    bool ok = false;
    if (atomic_load(&sse->open) && fd >= 0) {
        ok = summa_http_sse_send_all(fd, buf, len, 5000, sse->stop_requested);
        if (!ok)
            atomic_store(&sse->open, false);
    }
    summa_http_sse_mu_unlock(&sse->mu);
    return ok;
}

bool summa_http_sse_send_raw(SummaHttpSseWriter* sse, const char* wire, size_t wire_len) {
    if (!sse || !wire || wire_len == 0u)
        return false;
    return summa_http_sse_writer_write_raw(sse, wire, wire_len);
}

bool summa_http_sse_send_n(
    SummaHttpSseWriter* sse, const char* event, const char* data, size_t data_len, const char* id, int64_t retry_ms) {
    if (!sse || !atomic_load(&sse->open))
        return false;
    char*  wire     = nullptr;
    size_t wire_len = 0u;
    if (!summa_http_sse_format_event(event, data, data_len, id, retry_ms, &wire, &wire_len))
        return false;
    bool ok = summa_http_sse_send_raw(sse, wire, wire_len);
    free(wire);
    return ok;
}

bool summa_http_sse_send(
    SummaHttpSseWriter* sse, const char* event, const char* data, const char* id, int64_t retry_ms) {
    return summa_http_sse_send_n(sse, event, data, data ? strlen(data) : 0u, id, retry_ms);
}

bool summa_http_sse_send_comment(SummaHttpSseWriter* sse, const char* comment) {
    if (!sse || !atomic_load(&sse->open))
        return false;
    char*  wire     = nullptr;
    size_t wire_len = 0u;
    if (!summa_http_sse_format_comment(comment, &wire, &wire_len))
        return false;
    bool ok = summa_http_sse_send_raw(sse, wire, wire_len);
    free(wire);
    return ok;
}

bool summa_http_sse_is_open(const SummaHttpSseWriter* sse) {
    if (!sse || !atomic_load(&sse->open))
        return false;
    if (sse->stop_requested && atomic_load(sse->stop_requested))
        return false;
    int fd = atomic_load(&sse->fd);
    if (fd < 0)
        return false;
    return summa_http_sse_fd_alive(fd);
}

bool summa_http_sse_wait(const SummaHttpSseWriter* sse, int timeout_ms) {
    if (!summa_http_sse_is_open(sse))
        return false;
    if (timeout_ms <= 0)
        return true;

    uint64_t deadline = summa_http_sse_now_ms() + (uint64_t)timeout_ms;
    for (;;) {
        if (!summa_http_sse_is_open(sse))
            return false;
        uint64_t now = summa_http_sse_now_ms();
        if (now >= deadline)
            return true;
        int rem   = (int)(deadline - now);
        int slice = (rem < 25) ? rem : 25;
        int fd    = atomic_load(&sse->fd);
        if (fd < 0)
            return false;
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
#ifdef POLLRDHUP
        pfd.events |= POLLRDHUP;
#endif
        int pr = poll(&pfd, 1u, slice);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (pr > 0) {
            if (!summa_http_sse_fd_alive(fd))
                return false;
        }
    }
}

void summa_http_sse_close(SummaHttpSseWriter* sse) {
    if (!sse)
        return;
    atomic_store(&sse->open, false);
    if (sse->mu_init) {
        summa_http_sse_mu_lock(&sse->mu);
        int fd = atomic_exchange(&sse->fd, -1);
        if (sse->owns_fd && fd >= 0)
            close(fd);
        sse->owns_fd = false;
        summa_http_sse_mu_unlock(&sse->mu);
        summa_http_sse_mu_destroy(&sse->mu);
        sse->mu_init = false;
    } else {
        int fd = atomic_exchange(&sse->fd, -1);
        if (sse->owns_fd && fd >= 0)
            close(fd);
        sse->owns_fd = false;
    }
}

/* ── Non-Starving Hijacked SSE Broadcast Hub ──────────────────────────────── */

typedef struct SummaHttpSseHubClient {
    uint64_t id;
    int      fd;
    bool     dead;
} SummaHttpSseHubClient;

struct SummaHttpSseHub {
    SummaHttpSseHubConfig  cfg;
    char*                  heartbeat_comment_owned;
    summa_wp_mutex_t       mu;
    SummaHttpSseHubClient* clients;
    size_t                 client_count; /* includes pending dead entries until reaped */
    size_t                 active_count; /* live (!dead) entries */
    size_t                 client_cap;
    int                    wake_pipe[2];
    atomic_bool            stopping;
    atomic_uint_fast64_t   next_id;
    bool                   thread_started;
    summa_wp_thread_t      monitor_thread;
};

static void summa_http_sse_hub_wake(SummaHttpSseHub* hub) {
    if (!hub || hub->wake_pipe[1] < 0)
        return;
    char    b = 'w';
    ssize_t n = write(hub->wake_pipe[1], &b, 1u);
    (void)n;
}

static void summa_http_sse_hub_reap_dead(SummaHttpSseHub* hub) {
    uint64_t  stack_ids[32];
    uint64_t* dropped_ids = stack_ids;
    size_t    dropped_cap = 32u;
    size_t    dropped_cnt = 0u;

    summa_http_sse_mu_lock(&hub->mu);
    size_t out = 0u;
    for (size_t i = 0u; i < hub->client_count; ++i) {
        if (hub->clients[i].dead) {
            if (hub->clients[i].fd >= 0) {
                close(hub->clients[i].fd);
                hub->clients[i].fd = -1;
            }
            if (hub->cfg.on_disconnect) {
                if (dropped_cnt == dropped_cap) {
                    size_t    ncap = dropped_cap * 2u;
                    uint64_t* narr = (dropped_ids == stack_ids) ? malloc(ncap * sizeof(*narr))
                                                                : realloc(dropped_ids, ncap * sizeof(*narr));
                    if (narr) {
                        if (dropped_ids == stack_ids)
                            memcpy(narr, stack_ids, dropped_cnt * sizeof(*narr));
                        dropped_ids = narr;
                        dropped_cap = ncap;
                    }
                }
                if (dropped_cnt < dropped_cap)
                    dropped_ids[dropped_cnt++] = hub->clients[i].id;
            }
        } else {
            if (out != i)
                hub->clients[out] = hub->clients[i];
            out++;
        }
    }
    hub->client_count = out;
    hub->active_count = out;
    summa_http_sse_mu_unlock(&hub->mu);

    if (hub->cfg.on_disconnect) {
        for (size_t i = 0u; i < dropped_cnt; ++i)
            hub->cfg.on_disconnect(dropped_ids[i], hub->cfg.userdata);
    }
    if (dropped_ids != stack_ids)
        free(dropped_ids);
}

static size_t summa_http_sse_hub_broadcast_raw(SummaHttpSseHub* hub, const char* wire, size_t wire_len) {
    if (!hub || !wire || wire_len == 0u || atomic_load(&hub->stopping))
        return 0u;

    size_t delivered = 0u;
    bool   any_dead  = false;

    summa_http_sse_mu_lock(&hub->mu);
    for (size_t i = 0u; i < hub->client_count; ++i) {
        SummaHttpSseHubClient* c = &hub->clients[i];
        if (c->dead || c->fd < 0)
            continue;
        if (summa_http_sse_send_all(c->fd, wire, wire_len, hub->cfg.write_timeout_ms, &hub->stopping)) {
            delivered++;
        } else {
            c->dead = true;
            if (hub->active_count > 0u)
                hub->active_count--;
            (void)shutdown(c->fd, SHUT_RDWR);
            any_dead = true;
        }
    }
    summa_http_sse_mu_unlock(&hub->mu);

    if (any_dead)
        summa_http_sse_hub_wake(hub);
    return delivered;
}

static SUMMA_WP_THREAD_RET summa_http_sse_hub_monitor_main(void* raw) {
    SummaHttpSseHub* hub = raw;

    struct pollfd* pfds     = nullptr;
    uint64_t*      snap_ids = nullptr;
    size_t         snap_cap = 0u;
    uint64_t       last_hb  = summa_http_sse_now_ms();

    for (;;) {
        if (atomic_load(&hub->stopping))
            break;
        if (hub->cfg.stop_requested && atomic_load(hub->cfg.stop_requested)) {
            atomic_store(&hub->stopping, true);
            break;
        }

        /* Reap any clients previously marked dead before building the poll set. */
        summa_http_sse_hub_reap_dead(hub);

        size_t n = 0u;
        summa_http_sse_mu_lock(&hub->mu);
        size_t need = hub->client_count + 1u;
        if (need > snap_cap) {
            size_t ncap = snap_cap ? snap_cap * 2u : 32u;
            while (ncap < need)
                ncap *= 2u;
            struct pollfd* np = realloc(pfds, ncap * sizeof(*np));
            uint64_t*      ni = realloc(snap_ids, ncap * sizeof(*ni));
            if (np)
                pfds = np;
            if (ni)
                snap_ids = ni;
            if (np && ni)
                snap_cap = ncap;
        }
        if (pfds && snap_ids && snap_cap >= 1u) {
            pfds[0].fd      = hub->wake_pipe[0];
            pfds[0].events  = POLLIN;
            pfds[0].revents = 0;
            snap_ids[0]     = 0u;
            n               = 1u;
            for (size_t i = 0u; i < hub->client_count && n < snap_cap; ++i) {
                if (hub->clients[i].dead || hub->clients[i].fd < 0)
                    continue;
                pfds[n].fd     = hub->clients[i].fd;
                pfds[n].events = POLLIN;
#ifdef POLLRDHUP
                pfds[n].events |= POLLRDHUP;
#endif
                pfds[n].revents = 0;
                snap_ids[n]     = hub->clients[i].id;
                n++;
            }
        }
        summa_http_sse_mu_unlock(&hub->mu);

        if (n == 0u)
            break;

        int wait_ms = 100;
        if (hub->cfg.heartbeat_interval_ms > 0) {
            uint64_t now     = summa_http_sse_now_ms();
            uint64_t elapsed = (now >= last_hb) ? (now - last_hb) : 0u;
            if (elapsed >= (uint64_t)hub->cfg.heartbeat_interval_ms) {
                wait_ms = 0;
            } else {
                uint64_t rem = (uint64_t)hub->cfg.heartbeat_interval_ms - elapsed;
                if (rem < (uint64_t)wait_ms)
                    wait_ms = (int)rem;
            }
        }

        int pr = poll(pfds, (nfds_t)n, wait_ms);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }

        if (pr > 0) {
            if (pfds[0].revents & POLLIN) {
                char drain[64];
                while (read(hub->wake_pipe[0], drain, sizeof(drain)) > 0) {
                }
            }

            bool any_disc = false;
            for (size_t i = 1u; i < n; ++i) {
                short rev = pfds[i].revents;
                if (rev == 0)
                    continue;
                bool disconnected = (rev & (POLLHUP | POLLERR | POLLNVAL)) != 0;
#ifdef POLLRDHUP
                if (rev & POLLRDHUP)
                    disconnected = true;
#endif
                if (!disconnected && (rev & POLLIN)) {
                    char    scratch[128];
                    ssize_t rn = recv(pfds[i].fd, scratch, sizeof(scratch), 0);
                    if (rn == 0 || (rn < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                        disconnected = true;
                }
                if (disconnected) {
                    uint64_t cid = snap_ids[i];
                    summa_http_sse_mu_lock(&hub->mu);
                    for (size_t j = 0u; j < hub->client_count; ++j) {
                        if (hub->clients[j].id == cid && !hub->clients[j].dead) {
                            hub->clients[j].dead = true;
                            if (hub->active_count > 0u)
                                hub->active_count--;
                            any_disc = true;
                            break;
                        }
                    }
                    summa_http_sse_mu_unlock(&hub->mu);
                }
            }
            if (any_disc)
                summa_http_sse_hub_reap_dead(hub);
        }

        if (hub->cfg.heartbeat_interval_ms > 0 && !atomic_load(&hub->stopping)) {
            uint64_t now = summa_http_sse_now_ms();
            if (now >= last_hb && (now - last_hb) >= (uint64_t)hub->cfg.heartbeat_interval_ms) {
                last_hb = now;
                (void)summa_http_sse_hub_heartbeat(hub, hub->heartbeat_comment_owned);
            }
        }
    }

    free(pfds);
    free(snap_ids);
    return SUMMA_WP_THREAD_EXIT;
}

SummaHttpSseHubConfig summa_http_sse_hub_config_default(void) {
    return (SummaHttpSseHubConfig){
        .max_clients           = 1024u,
        .heartbeat_interval_ms = 0,
        .heartbeat_comment     = "keep-alive",
        .write_timeout_ms      = 1000,
        .stop_requested        = nullptr,
        .on_disconnect         = nullptr,
        .userdata              = nullptr,
    };
}

SummaHttpSseHub* summa_http_sse_hub_create(const SummaHttpSseHubConfig* cfg) {
    SummaHttpSseHubConfig c = cfg ? *cfg : summa_http_sse_hub_config_default();
    if (c.max_clients == 0u)
        c.max_clients = 1024u;
    if (c.write_timeout_ms <= 0)
        c.write_timeout_ms = 1000;
    const char* hb = (c.heartbeat_comment && *c.heartbeat_comment) ? c.heartbeat_comment : "keep-alive";

    SummaHttpSseHub* hub = calloc(1u, sizeof(*hub));
    if (!hub)
        return nullptr;
    hub->cfg                     = c;
    hub->heartbeat_comment_owned = summa_http_sse_strdup_n(hb, strlen(hb));
    hub->wake_pipe[0]            = -1;
    hub->wake_pipe[1]            = -1;
    atomic_init(&hub->stopping, false);
    atomic_init(&hub->next_id, 1u);

    if (!hub->heartbeat_comment_owned || pipe(hub->wake_pipe) != 0) {
        free(hub->heartbeat_comment_owned);
        free(hub);
        return nullptr;
    }
    for (int i = 0; i < 2; ++i) {
        int fl = fcntl(hub->wake_pipe[i], F_GETFL, 0);
        if (fl >= 0)
            (void)fcntl(hub->wake_pipe[i], F_SETFL, fl | O_NONBLOCK);
#ifdef FD_CLOEXEC
        int fdfl = fcntl(hub->wake_pipe[i], F_GETFD, 0);
        if (fdfl >= 0)
            (void)fcntl(hub->wake_pipe[i], F_SETFD, fdfl | FD_CLOEXEC);
#endif
    }

    summa_http_sse_mu_init(&hub->mu);
#if SUMMA_WP_C11_THREADS
    bool ok = (thrd_create(&hub->monitor_thread, summa_http_sse_hub_monitor_main, hub) == thrd_success);
#else
    bool ok = (pthread_create(&hub->monitor_thread, nullptr, summa_http_sse_hub_monitor_main, hub) == 0);
#endif
    if (!ok) {
        summa_http_sse_mu_destroy(&hub->mu);
        close(hub->wake_pipe[0]);
        close(hub->wake_pipe[1]);
        free(hub->heartbeat_comment_owned);
        free(hub);
        return nullptr;
    }
    hub->thread_started = true;
    return hub;
}

uint64_t summa_http_sse_hub_accept(SummaHttpSseHub*       hub,
                                   SummaHttpConn*         conn,
                                   const SummaHttpHeader* extra_headers,
                                   size_t                 extra_count) {
    if (!hub || !conn || conn->client_fd < 0 || conn->response_sent || conn->hijacked)
        return 0u;
    if (atomic_load(&hub->stopping))
        return 0u;

    summa_http_sse_mu_lock(&hub->mu);
    bool full = (hub->active_count >= hub->cfg.max_clients);
    summa_http_sse_mu_unlock(&hub->mu);
    if (full)
        return 0u;

    summa_http_sse_tune_socket(conn->client_fd, false);
    if (!summa_http_sse_send_response_headers(conn->client_fd, extra_headers, extra_count, conn->stop_requested))
        return 0u;
    conn->response_sent = true;

    int fd = summa_http_conn_hijack(conn);
    if (fd < 0)
        return 0u;
    summa_http_sse_tune_socket(fd, true);

    summa_http_sse_mu_lock(&hub->mu);
    if (atomic_load(&hub->stopping) || hub->active_count >= hub->cfg.max_clients) {
        summa_http_sse_mu_unlock(&hub->mu);
        close(fd);
        return 0u;
    }
    if (hub->client_count == hub->client_cap) {
        size_t                 ncap = hub->client_cap ? hub->client_cap * 2u : 16u;
        SummaHttpSseHubClient* nc   = realloc(hub->clients, ncap * sizeof(*nc));
        if (!nc) {
            summa_http_sse_mu_unlock(&hub->mu);
            close(fd);
            return 0u;
        }
        hub->clients    = nc;
        hub->client_cap = ncap;
    }
    uint64_t cid                    = atomic_fetch_add(&hub->next_id, 1u);
    hub->clients[hub->client_count] = (SummaHttpSseHubClient){.id = cid, .fd = fd, .dead = false};
    hub->client_count++;
    hub->active_count++;
    summa_http_sse_mu_unlock(&hub->mu);

    summa_http_sse_hub_wake(hub);
    return cid;
}

size_t summa_http_sse_hub_broadcast_n(
    SummaHttpSseHub* hub, const char* event, const char* data, size_t data_len, const char* id, int64_t retry_ms) {
    if (!hub || atomic_load(&hub->stopping))
        return 0u;
    char*  wire     = nullptr;
    size_t wire_len = 0u;
    if (!summa_http_sse_format_event(event, data, data_len, id, retry_ms, &wire, &wire_len))
        return 0u;
    size_t n = summa_http_sse_hub_broadcast_raw(hub, wire, wire_len);
    free(wire);
    return n;
}

size_t summa_http_sse_hub_broadcast(
    SummaHttpSseHub* hub, const char* event, const char* data, const char* id, int64_t retry_ms) {
    return summa_http_sse_hub_broadcast_n(hub, event, data, data ? strlen(data) : 0u, id, retry_ms);
}

bool summa_http_sse_hub_send_to(
    SummaHttpSseHub* hub, uint64_t client_id, const char* event, const char* data, const char* id, int64_t retry_ms) {
    if (!hub || client_id == 0u || atomic_load(&hub->stopping))
        return false;
    char*  wire     = nullptr;
    size_t wire_len = 0u;
    if (!summa_http_sse_format_event(event, data, data ? strlen(data) : 0u, id, retry_ms, &wire, &wire_len))
        return false;

    bool ok       = false;
    bool any_dead = false;
    summa_http_sse_mu_lock(&hub->mu);
    for (size_t i = 0u; i < hub->client_count; ++i) {
        SummaHttpSseHubClient* c = &hub->clients[i];
        if (c->id == client_id && !c->dead && c->fd >= 0) {
            if (summa_http_sse_send_all(c->fd, wire, wire_len, hub->cfg.write_timeout_ms, &hub->stopping)) {
                ok = true;
            } else {
                c->dead = true;
                if (hub->active_count > 0u)
                    hub->active_count--;
                (void)shutdown(c->fd, SHUT_RDWR);
                any_dead = true;
            }
            break;
        }
    }
    summa_http_sse_mu_unlock(&hub->mu);
    free(wire);

    if (any_dead)
        summa_http_sse_hub_wake(hub);
    return ok;
}

size_t summa_http_sse_hub_heartbeat(SummaHttpSseHub* hub, const char* comment) {
    if (!hub || atomic_load(&hub->stopping))
        return 0u;
    const char* text     = (comment != nullptr) ? comment : hub->heartbeat_comment_owned;
    char*       wire     = nullptr;
    size_t      wire_len = 0u;
    if (!summa_http_sse_format_comment(text, &wire, &wire_len))
        return 0u;
    size_t n = summa_http_sse_hub_broadcast_raw(hub, wire, wire_len);
    free(wire);
    return n;
}

bool summa_http_sse_hub_disconnect(SummaHttpSseHub* hub, uint64_t client_id) {
    if (!hub || client_id == 0u)
        return false;
    bool found = false;
    summa_http_sse_mu_lock(&hub->mu);
    for (size_t i = 0u; i < hub->client_count; ++i) {
        if (hub->clients[i].id == client_id && !hub->clients[i].dead) {
            hub->clients[i].dead = true;
            if (hub->active_count > 0u)
                hub->active_count--;
            if (hub->clients[i].fd >= 0)
                (void)shutdown(hub->clients[i].fd, SHUT_RDWR);
            found = true;
            break;
        }
    }
    summa_http_sse_mu_unlock(&hub->mu);
    if (found)
        summa_http_sse_hub_wake(hub);
    return found;
}

size_t summa_http_sse_hub_client_count(SummaHttpSseHub* hub) {
    if (!hub)
        return 0u;
    summa_http_sse_mu_lock(&hub->mu);
    size_t n = hub->active_count;
    summa_http_sse_mu_unlock(&hub->mu);
    return n;
}

void summa_http_sse_hub_stop(SummaHttpSseHub* hub) {
    if (!hub)
        return;
    atomic_store(&hub->stopping, true);
    summa_http_sse_hub_wake(hub);

    if (hub->thread_started) {
#if SUMMA_WP_C11_THREADS
        (void)thrd_join(hub->monitor_thread, nullptr);
#else
        (void)pthread_join(hub->monitor_thread, nullptr);
#endif
        hub->thread_started = false;
    }

    summa_http_sse_mu_lock(&hub->mu);
    for (size_t i = 0u; i < hub->client_count; ++i) {
        if (hub->clients[i].fd >= 0) {
            close(hub->clients[i].fd);
            hub->clients[i].fd = -1;
        }
    }
    hub->client_count = 0u;
    hub->active_count = 0u;
    summa_http_sse_mu_unlock(&hub->mu);
}

void summa_http_sse_hub_destroy(SummaHttpSseHub* hub) {
    if (!hub)
        return;
    summa_http_sse_hub_stop(hub);
    if (hub->wake_pipe[0] >= 0)
        close(hub->wake_pipe[0]);
    if (hub->wake_pipe[1] >= 0)
        close(hub->wake_pipe[1]);
    summa_http_sse_mu_destroy(&hub->mu);
    free(hub->clients);
    free(hub->heartbeat_comment_owned);
    free(hub);
}

/* ── Reusable WHATWG Incremental Event-Stream Parser ──────────────────────── */

static bool summa_http_sse_pbuf_ensure(char** buf, size_t* cap, size_t need) {
    if (need + 1u <= *cap)
        return true;
    size_t ncap = *cap ? (*cap * 2u) : 64u;
    while (ncap < need + 1u) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need + 1u;
            break;
        }
        ncap *= 2u;
    }
    char* np = realloc(*buf, ncap);
    if (!np)
        return false;
    *buf = np;
    *cap = ncap;
    return true;
}

static bool summa_http_sse_pbuf_append(char** buf, size_t* len, size_t* cap, const char* s, size_t n) {
    if (n > SIZE_MAX - *len - 1u)
        return false;
    if (!summa_http_sse_pbuf_ensure(buf, cap, *len + n))
        return false;
    if (n > 0u && s)
        memcpy(*buf + *len, s, n);
    *len += n;
    (*buf)[*len] = '\0';
    return true;
}

static bool summa_http_sse_pbuf_set(char** buf, size_t* len, size_t* cap, const char* s, size_t n) {
    if (!summa_http_sse_pbuf_ensure(buf, cap, n))
        return false;
    if (n > 0u && s)
        memcpy(*buf, s, n);
    *len      = n;
    (*buf)[n] = '\0';
    return true;
}

static void summa_http_sse_parser_dispatch(SummaHttpSseParser* p) {
    if (p->data_len == 0u) {
        /* WHATWG: if data buffer is empty, clear event type buffer and do not dispatch. */
        p->event_len      = 0u;
        p->event_retry_ms = -1;
        if (p->event_buf)
            p->event_buf[0] = '\0';
        return;
    }

    /* Strip single trailing U+000A LF added after each `data:` line. */
    if (p->data_buf[p->data_len - 1u] == '\n') {
        p->data_len--;
        p->data_buf[p->data_len] = '\0';
    }

    const char* ev_name = (p->event_len > 0u && p->event_buf) ? p->event_buf : "message";
    size_t      ev_len  = (p->event_len > 0u && p->event_buf) ? p->event_len : 7u;
    const char* id_str  = (p->last_id_buf && p->last_id_len > 0u) ? p->last_id_buf : "";

    SummaHttpSseEvent ev = {
        .event             = ev_name,
        .event_len         = ev_len,
        .data              = p->data_buf ? p->data_buf : "",
        .data_len          = p->data_len,
        .last_event_id     = id_str,
        .last_event_id_len = p->last_id_len,
        .retry_ms          = p->event_retry_ms,
    };

    if (p->on_event)
        p->on_event(&ev, p->userdata);

    p->data_len       = 0u;
    p->event_len      = 0u;
    p->event_retry_ms = -1;
    if (p->data_buf)
        p->data_buf[0] = '\0';
    if (p->event_buf)
        p->event_buf[0] = '\0';
}

static void summa_http_sse_parser_process_line(SummaHttpSseParser* p) {
    const char* line = p->line_buf ? p->line_buf : "";
    size_t      len  = p->line_len;

    if (len == 0u) {
        summa_http_sse_parser_dispatch(p);
        return;
    }

    if (line[0] == ':') {
        if (p->on_comment) {
            const char* cptr = line + 1;
            size_t      clen = len - 1u;
            if (clen > 0u && cptr[0] == ' ') {
                cptr++;
                clen--;
            }
            p->on_comment(cptr, clen, p->comment_userdata);
        }
        return;
    }

    const char* colon = memchr(line, ':', len);
    const char* field = line;
    size_t      flen  = 0u;
    const char* val   = "";
    size_t      vlen  = 0u;

    if (colon) {
        flen = (size_t)(colon - line);
        val  = colon + 1;
        vlen = len - flen - 1u;
        /* Strip at most ONE leading U+0020 SPACE (not tab). */
        if (vlen > 0u && val[0] == ' ') {
            val++;
            vlen--;
        }
    } else {
        flen = len;
        val  = "";
        vlen = 0u;
    }

    if (flen == 5u && memcmp(field, "event", 5u) == 0) {
        if (!summa_http_sse_pbuf_set(&p->event_buf, &p->event_len, &p->event_cap, val, vlen))
            p->oom = true;
    } else if (flen == 4u && memcmp(field, "data", 4u) == 0) {
        if (!summa_http_sse_pbuf_append(&p->data_buf, &p->data_len, &p->data_cap, val, vlen) ||
            !summa_http_sse_pbuf_append(&p->data_buf, &p->data_len, &p->data_cap, "\n", 1u)) {
            p->oom = true;
        }
    } else if (flen == 2u && memcmp(field, "id", 2u) == 0) {
        /* WHATWG: ignore `id` field if value contains U+0000 NULL. */
        if (memchr(val, '\0', vlen) == nullptr) {
            if (!summa_http_sse_pbuf_set(&p->last_id_buf, &p->last_id_len, &p->last_id_cap, val, vlen))
                p->oom = true;
        }
    } else if (flen == 5u && memcmp(field, "retry", 5u) == 0) {
        /* WHATWG: only valid if non-empty and consisting solely of ASCII digits. */
        if (vlen > 0u) {
            int64_t ms    = 0;
            bool    valid = true;
            for (size_t i = 0u; i < vlen; ++i) {
                unsigned char c = (unsigned char)val[i];
                if (c < '0' || c > '9') {
                    valid = false;
                    break;
                }
                int64_t d = (int64_t)(c - '0');
                if (ms > (INT64_MAX - d) / 10) {
                    valid = false;
                    break;
                }
                ms = ms * 10 + d;
            }
            if (valid) {
                p->retry_ms       = ms;
                p->event_retry_ms = ms;
            }
        }
    }
}

static bool summa_http_sse_parser_feed_byte(SummaHttpSseParser* p, unsigned char b) {
    if (p->saw_cr) {
        p->saw_cr = false;
        if (b == '\n')
            return true;
    }
    if (b == '\r') {
        summa_http_sse_parser_process_line(p);
        p->line_len = 0u;
        if (p->line_buf)
            p->line_buf[0] = '\0';
        p->saw_cr = true;
        return !p->oom;
    }
    if (b == '\n') {
        summa_http_sse_parser_process_line(p);
        p->line_len = 0u;
        if (p->line_buf)
            p->line_buf[0] = '\0';
        return !p->oom;
    }
    char ch = (char)b;
    if (!summa_http_sse_pbuf_append(&p->line_buf, &p->line_len, &p->line_cap, &ch, 1u)) {
        p->oom = true;
        return false;
    }
    return true;
}

void summa_http_sse_parser_init(SummaHttpSseParser* parser, SummaHttpSseEventFn cb, void* userdata) {
    if (!parser)
        return;
    memset(parser, 0, sizeof(*parser));
    parser->on_event       = cb;
    parser->userdata       = userdata;
    parser->retry_ms       = -1;
    parser->event_retry_ms = -1;
}

void summa_http_sse_parser_set_comment_cb(SummaHttpSseParser* parser, SummaHttpSseCommentFn cb, void* userdata) {
    if (!parser)
        return;
    parser->on_comment       = cb;
    parser->comment_userdata = userdata;
}

bool summa_http_sse_parser_feed(SummaHttpSseParser* parser, const char* chunk, size_t len) {
    if (!parser)
        return false;
    if (parser->oom)
        return false;
    if (len == 0u)
        return true;
    if (!chunk)
        return false;

    static const uint8_t UTF8_BOM[3] = {0xEFu, 0xBBu, 0xBFu};

    for (size_t i = 0u; i < len; ++i) {
        unsigned char b = (unsigned char)chunk[i];
        if (!parser->bom_done) {
            if (b == UTF8_BOM[parser->bom_len]) {
                parser->bom_buf[parser->bom_len++] = b;
                if (parser->bom_len == 3u) {
                    parser->bom_len  = 0u;
                    parser->bom_done = true;
                }
                continue;
            }
            parser->bom_done = true;
            for (uint8_t k = 0u; k < parser->bom_len; ++k) {
                if (!summa_http_sse_parser_feed_byte(parser, parser->bom_buf[k]))
                    return false;
            }
            parser->bom_len = 0u;
        }
        if (!summa_http_sse_parser_feed_byte(parser, b))
            return false;
    }
    return !parser->oom;
}

void summa_http_sse_parser_finish(SummaHttpSseParser* parser) {
    if (!parser)
        return;
    /* Per WHATWG, any incomplete trailing event without a terminating blank line
     * is discarded at EOF; only flush buffered non-BOM prefix bytes into line state. */
    if (!parser->bom_done && parser->bom_len > 0u) {
        parser->bom_done = true;
        for (uint8_t k = 0u; k < parser->bom_len; ++k)
            (void)summa_http_sse_parser_feed_byte(parser, parser->bom_buf[k]);
        parser->bom_len = 0u;
    }
    parser->line_len       = 0u;
    parser->data_len       = 0u;
    parser->event_len      = 0u;
    parser->event_retry_ms = -1;
    parser->saw_cr         = false;
    if (parser->line_buf)
        parser->line_buf[0] = '\0';
    if (parser->data_buf)
        parser->data_buf[0] = '\0';
    if (parser->event_buf)
        parser->event_buf[0] = '\0';
}

void summa_http_sse_parser_reset(SummaHttpSseParser* parser) {
    if (!parser)
        return;
    parser->line_len       = 0u;
    parser->data_len       = 0u;
    parser->event_len      = 0u;
    parser->last_id_len    = 0u;
    parser->retry_ms       = -1;
    parser->event_retry_ms = -1;
    parser->bom_len        = 0u;
    parser->bom_done       = false;
    parser->saw_cr         = false;
    parser->oom            = false;
    if (parser->line_buf)
        parser->line_buf[0] = '\0';
    if (parser->data_buf)
        parser->data_buf[0] = '\0';
    if (parser->event_buf)
        parser->event_buf[0] = '\0';
    if (parser->last_id_buf)
        parser->last_id_buf[0] = '\0';
}

void summa_http_sse_parser_free(SummaHttpSseParser* parser) {
    if (!parser)
        return;
    free(parser->line_buf);
    free(parser->data_buf);
    free(parser->event_buf);
    free(parser->last_id_buf);
    memset(parser, 0, sizeof(*parser));
    parser->retry_ms       = -1;
    parser->event_retry_ms = -1;
}

const char* summa_http_sse_parser_last_event_id(const SummaHttpSseParser* parser) {
    if (!parser || !parser->last_id_buf)
        return "";
    return parser->last_id_buf;
}

int64_t summa_http_sse_parser_retry_ms(const SummaHttpSseParser* parser) {
    if (!parser)
        return -1;
    return parser->retry_ms;
}

#endif /* SUMMA_HTTP_SSE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_SSE_IMPLEMENTATION */

/* ── Optional Scheme SSE Bindings ─────────────────────────────────────────── */
#ifdef SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef SUMMA_HTTP_SCHEME_H
#include <summa/http/http_scheme.h>
#endif
#include <sys/socket.h>

bool summa_http_sse_scheme_register(SummaSchemeEnvironment env);

/* ── Active Scheme SSE Stream Registry ────────────────────────────────────── */

#define SUMMA_HTTP_SSE_SCM_MAX_STREAMS 256u

typedef struct SummaHttpSseScmStreamSlot {
    uint64_t            id;
    SummaHttpSseWriter* writer;
} SummaHttpSseScmStreamSlot;

static SummaHttpSseScmStreamSlot SUMMA_HTTP_SSE_SCM_STREAMS[SUMMA_HTTP_SSE_SCM_MAX_STREAMS] = {{0}};
static uint64_t                  SUMMA_HTTP_SSE_SCM_NEXT_STREAM_ID                          = 1u;

#if SUMMA_WP_C11_THREADS
static mtx_t     SUMMA_HTTP_SSE_SCM_MU;
static once_flag SUMMA_HTTP_SSE_SCM_ONCE = ONCE_FLAG_INIT;
static void      summa_http_sse_scm_mu_init(void) {
    mtx_init(&SUMMA_HTTP_SSE_SCM_MU, mtx_plain);
}
static void summa_http_sse_scm_lock(void) {
    call_once(&SUMMA_HTTP_SSE_SCM_ONCE, summa_http_sse_scm_mu_init);
    mtx_lock(&SUMMA_HTTP_SSE_SCM_MU);
}
static void summa_http_sse_scm_unlock(void) {
    mtx_unlock(&SUMMA_HTTP_SSE_SCM_MU);
}
#else
static pthread_mutex_t SUMMA_HTTP_SSE_SCM_MU = PTHREAD_MUTEX_INITIALIZER;
static void            summa_http_sse_scm_lock(void) {
    pthread_mutex_lock(&SUMMA_HTTP_SSE_SCM_MU);
}
static void summa_http_sse_scm_unlock(void) {
    pthread_mutex_unlock(&SUMMA_HTTP_SSE_SCM_MU);
}
#endif

static uint64_t summa_http_sse_scm_register_stream(SummaHttpSseWriter* w) {
    if (!w)
        return 0u;
    summa_http_sse_scm_lock();
    for (size_t i = 0u; i < SUMMA_HTTP_SSE_SCM_MAX_STREAMS; ++i) {
        if (SUMMA_HTTP_SSE_SCM_STREAMS[i].writer == nullptr) {
            uint64_t id                          = SUMMA_HTTP_SSE_SCM_NEXT_STREAM_ID++;
            SUMMA_HTTP_SSE_SCM_STREAMS[i].id     = id;
            SUMMA_HTTP_SSE_SCM_STREAMS[i].writer = w;
            summa_http_sse_scm_unlock();
            return id;
        }
    }
    summa_http_sse_scm_unlock();
    return 0u;
}

static void summa_http_sse_scm_unregister_stream(uint64_t id) {
    if (id == 0u)
        return;
    summa_http_sse_scm_lock();
    for (size_t i = 0u; i < SUMMA_HTTP_SSE_SCM_MAX_STREAMS; ++i) {
        if (SUMMA_HTTP_SSE_SCM_STREAMS[i].id == id) {
            SUMMA_HTTP_SSE_SCM_STREAMS[i].id     = 0u;
            SUMMA_HTTP_SSE_SCM_STREAMS[i].writer = nullptr;
            break;
        }
    }
    summa_http_sse_scm_unlock();
}

static SummaHttpSseWriter* summa_http_sse_scm_lookup_stream(const SummaSchemeValue* handle) {
    if (!handle || handle->type != SummaSchemePairType || !handle->value.pair)
        return nullptr;
    const struct SummaSchemePair_t* p = handle->value.pair;
    if (p->car.type != SummaSchemeSymbolType || !p->car.value.symbol.value ||
        strcmp(p->car.value.symbol.value->value, "%summa-sse-stream") != 0 || p->cdr.type != SummaSchemeIntegerType) {
        return nullptr;
    }
    int64_t id = p->cdr.value.integer.value;
    if (id <= 0)
        return nullptr;

    SummaHttpSseWriter* found = nullptr;
    summa_http_sse_scm_lock();
    for (size_t i = 0u; i < SUMMA_HTTP_SSE_SCM_MAX_STREAMS; ++i) {
        if (SUMMA_HTTP_SSE_SCM_STREAMS[i].id == (uint64_t)id) {
            found = SUMMA_HTTP_SSE_SCM_STREAMS[i].writer;
            break;
        }
    }
    summa_http_sse_scm_unlock();
    return found;
}

/* ── Scheme Helper Utilities ──────────────────────────────────────────────── */

static bool summa_http_sse_scm_eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_http_sse_scm_contains_ci(const char* hay, const char* needle) {
    if (!hay || !needle)
        return false;
    size_t nlen = strlen(needle);
    if (nlen == 0u)
        return true;
    for (size_t i = 0u; hay[i] != '\0'; ++i) {
        size_t j = 0u;
        while (j < nlen && hay[i + j] != '\0' &&
               tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) {
            ++j;
        }
        if (j == nlen)
            return true;
    }
    return false;
}

static char* summa_http_sse_scm_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

typedef struct SummaHttpSseScmBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpSseScmBuf;

static bool summa_http_sse_scm_buf_append_n(SummaHttpSseScmBuf* b, const char* s, size_t n) {
    if (n > SIZE_MAX - b->len - 1u)
        return false;
    size_t need = b->len + n + 1u;
    if (need > b->cap) {
        size_t ncap = b->cap ? b->cap * 2u : 256u;
        while (ncap < need) {
            if (ncap > SIZE_MAX / 2u) {
                ncap = need;
                break;
            }
            ncap *= 2u;
        }
        char* np = realloc(b->data, ncap);
        if (!np)
            return false;
        b->data = np;
        b->cap  = ncap;
    }
    if (n > 0u && s)
        memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_http_sse_scm_key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return strcmp(k->value.symbol.value->value, target) == 0;
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_sse_scm_eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_sse_scm_entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

/* Extracts event fields from a Scheme alist (or plain string as data).
 * Returns false on invalid types or forbidden '\r'/'\n' in event/id. */
typedef struct SummaHttpSseScmEventFields {
    const char* event;
    const char* data;
    size_t      data_len;
    const char* id;
    char*       id_owned;
    int64_t     retry_ms;
    const char* comment;
    bool        has_comment;
    bool        has_any_event_field;
} SummaHttpSseScmEventFields;

static void summa_http_sse_scm_fields_free(SummaHttpSseScmEventFields* f) {
    if (!f)
        return;
    free(f->id_owned);
    f->id_owned = nullptr;
}

static bool summa_http_sse_scm_extract_event(const SummaSchemeValue*     val,
                                             SummaHttpSseScmEventFields* out,
                                             char*                       err_buf,
                                             size_t                      err_cap) {
    memset(out, 0, sizeof(*out));
    out->retry_ms = -1;

    if (!val) {
        snprintf(err_buf, err_cap, "missing event value");
        return false;
    }
    if (val->type == SummaSchemeStringType && val->value.string.value) {
        out->data                = val->value.string.value->value ? val->value.string.value->value : "";
        out->data_len            = val->value.string.value->length;
        out->has_any_event_field = true;
        return true;
    }
    if (val->type != SummaSchemePairType) {
        snprintf(err_buf, err_cap, "event must be an alist or string");
        return false;
    }

    SummaSchemeValue cur = *val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_sse_scm_entry_val(entry, &tmp);
            if (v && !(v->type == SummaSchemeBooleanType && !v->value.boolean.value)) {
                if (summa_http_sse_scm_key_matches(key, "event")) {
                    if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                        out->event = v->value.string.value->value;
                    } else if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
                        out->event = v->value.symbol.value->value;
                    } else {
                        snprintf(err_buf, err_cap, "'event must be a string, symbol, or #f");
                        summa_http_sse_scm_fields_free(out);
                        return false;
                    }
                    if (out->event && *out->event)
                        out->has_any_event_field = true;
                } else if (summa_http_sse_scm_key_matches(key, "data")) {
                    if (v->type == SummaSchemeStringType && v->value.string.value) {
                        out->data                = v->value.string.value->value ? v->value.string.value->value : "";
                        out->data_len            = v->value.string.value->length;
                        out->has_any_event_field = true;
                    } else {
                        snprintf(err_buf, err_cap, "'data must be a string or #f");
                        summa_http_sse_scm_fields_free(out);
                        return false;
                    }
                } else if (summa_http_sse_scm_key_matches(key, "id")) {
                    if (v->type == SummaSchemeStringType && v->value.string.value) {
                        free(out->id_owned);
                        out->id_owned            = nullptr;
                        out->id                  = v->value.string.value->value ? v->value.string.value->value : "";
                        out->has_any_event_field = true;
                    } else {
                        char* ns = summa_scheme_number_to_cstr(v, 10);
                        if (!ns) {
                            snprintf(err_buf, err_cap, "'id must be a string, number, or #f");
                            summa_http_sse_scm_fields_free(out);
                            return false;
                        }
                        free(out->id_owned);
                        out->id_owned            = ns;
                        out->id                  = ns;
                        out->has_any_event_field = true;
                    }
                } else if (summa_http_sse_scm_key_matches(key, "retry")) {
                    int64_t r = -1;
                    if (!summa_scheme_number_to_i64(v, &r) || r < 0) {
                        snprintf(err_buf, err_cap, "'retry must be a non-negative integer or #f");
                        summa_http_sse_scm_fields_free(out);
                        return false;
                    }
                    out->retry_ms            = r;
                    out->has_any_event_field = true;
                } else if (summa_http_sse_scm_key_matches(key, "comment")) {
                    if (v->type == SummaSchemeStringType && v->value.string.value) {
                        out->comment     = v->value.string.value->value ? v->value.string.value->value : "";
                        out->has_comment = true;
                    } else {
                        snprintf(err_buf, err_cap, "'comment must be a string or #f");
                        summa_http_sse_scm_fields_free(out);
                        return false;
                    }
                }
            }
        }
        cur = cur.value.pair->cdr;
    }

    if (!out->has_comment && !out->has_any_event_field) {
        snprintf(err_buf, err_cap, "event alist has no fields");
        summa_http_sse_scm_fields_free(out);
        return false;
    }
    return true;
}

static bool summa_http_sse_scm_format_fields(
    const SummaHttpSseScmEventFields* f, char** out_buf, size_t* out_len, char* err_buf, size_t err_cap) {
    if (f->has_comment && !f->has_any_event_field) {
        if (!summa_http_sse_format_comment(f->comment, out_buf, out_len)) {
            snprintf(err_buf, err_cap, "failed formatting SSE comment");
            return false;
        }
        return true;
    }
    if (!f->has_comment) {
        if (!summa_http_sse_format_event(f->event, f->data, f->data_len, f->id, f->retry_ms, out_buf, out_len)) {
            snprintf(err_buf, err_cap, "invalid SSE event fields (CR/LF in event or id)");
            return false;
        }
        return true;
    }

    /* Both comment and event fields present: emit comment lines followed by event block. */
    char*  cbuf = nullptr;
    size_t clen = 0u;
    char*  ebuf = nullptr;
    size_t elen = 0u;
    if (!summa_http_sse_format_comment(f->comment, &cbuf, &clen)) {
        snprintf(err_buf, err_cap, "failed formatting SSE comment");
        return false;
    }
    if (!summa_http_sse_format_event(f->event, f->data, f->data_len, f->id, f->retry_ms, &ebuf, &elen)) {
        free(cbuf);
        snprintf(err_buf, err_cap, "invalid SSE event fields (CR/LF in event or id)");
        return false;
    }
    /* Strip the extra blank line at the end of comment so comment + event form one block. */
    size_t c_trim = (clen >= 2u && cbuf[clen - 1u] == '\n' && cbuf[clen - 2u] == '\n') ? (clen - 1u) : clen;
    char*  merged = malloc(c_trim + elen + 1u);
    if (!merged) {
        free(cbuf);
        free(ebuf);
        snprintf(err_buf, err_cap, "out of memory");
        return false;
    }
    memcpy(merged, cbuf, c_trim);
    memcpy(merged + c_trim, ebuf, elen);
    merged[c_trim + elen] = '\0';
    free(cbuf);
    free(ebuf);
    *out_buf = merged;
    if (out_len)
        *out_len = c_trim + elen;
    return true;
}

/* ── Self-Contained Stream Body Reader for Standalone Scheme Usage ────────── */

static ssize_t summa_http_sse_scm_recv_some(SummaHttpConn* conn, void* dst, size_t cap, int* out_err_status) {
    if (!conn || conn->client_fd < 0 || !dst || cap == 0u) {
        if (out_err_status)
            *out_err_status = 400;
        return -1;
    }
    int max_wait   = conn->read_timeout_ms > 0 ? conn->read_timeout_ms : 5000;
    int elapsed_ms = 0;
    for (;;) {
        if ((conn->stop_requested && atomic_load(conn->stop_requested)) || elapsed_ms >= max_wait) {
            if (out_err_status)
                *out_err_status = 408;
            return -1;
        }
        struct pollfd pfd   = {.fd = conn->client_fd, .events = POLLIN};
        int           slice = (max_wait - elapsed_ms < 100) ? (max_wait - elapsed_ms) : 100;
        int           pr    = poll(&pfd, 1u, slice);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            if (out_err_status)
                *out_err_status = 400;
            return -1;
        }
        if (pr == 0) {
            elapsed_ms += slice;
            continue;
        }
        ssize_t n = recv(conn->client_fd, dst, cap, 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            if (out_err_status)
                *out_err_status = 400;
            return -1;
        }
        if (n == 0) {
            if (out_err_status)
                *out_err_status = 400;
            return -1;
        }
        return n;
    }
}

static bool summa_http_sse_scm_read_body(SummaHttpConn* conn, int* out_err_status) {
    if (out_err_status)
        *out_err_status = 0;
    if (!conn || !conn->req) {
        if (out_err_status)
            *out_err_status = 400;
        return false;
    }

    const char* te = summa_http_request_header(conn->req, "transfer-encoding");
    const char* cl = summa_http_request_header(conn->req, "content-length");

    bool is_chunked = (te && summa_http_sse_scm_contains_ci(te, "chunked"));
    if (!is_chunked && (!cl || !*cl)) {
        free(conn->req->body);
        conn->req->body     = summa_http_sse_scm_strdup_n("", 0u);
        conn->req->body_len = 0u;
        return conn->req->body != nullptr;
    }

    if (!summa_http_conn_send_100_continue(conn)) {
        if (out_err_status)
            *out_err_status = 400;
        return false;
    }

    if (!is_chunked) {
        size_t need = 0u;
        for (const char* p = cl; *p != '\0'; ++p) {
            if (!isdigit((unsigned char)*p)) {
                if (out_err_status)
                    *out_err_status = 400;
                return false;
            }
            size_t d = (size_t)(*p - '0');
            if (need > (SIZE_MAX - d) / 10u) {
                if (out_err_status)
                    *out_err_status = 413;
                return false;
            }
            need = need * 10u + d;
        }
        if (conn->max_body_bytes > 0u && need > conn->max_body_bytes) {
            if (out_err_status)
                *out_err_status = 413;
            return false;
        }
        char* buf = malloc(need + 1u);
        if (!buf) {
            if (out_err_status)
                *out_err_status = 500;
            return false;
        }
        size_t got = 0u;
        if (conn->body_prefix && conn->body_prefix_pos < conn->body_prefix_len) {
            size_t avail = conn->body_prefix_len - conn->body_prefix_pos;
            size_t take  = (avail < need) ? avail : need;
            memcpy(buf, conn->body_prefix + conn->body_prefix_pos, take);
            conn->body_prefix_pos += take;
            got = take;
        }
        while (got < need) {
            int     err = 400;
            ssize_t n   = summa_http_sse_scm_recv_some(conn, buf + got, need - got, &err);
            if (n <= 0) {
                free(buf);
                if (out_err_status)
                    *out_err_status = err;
                return false;
            }
            got += (size_t)n;
        }
        buf[need] = '\0';
        free(conn->req->body);
        conn->req->body     = buf;
        conn->req->body_len = need;
        return true;
    }

    /* Chunked body reader */
    SummaHttpSseScmBuf raw = {0};
    if (conn->body_prefix && conn->body_prefix_pos < conn->body_prefix_len) {
        size_t rem = conn->body_prefix_len - conn->body_prefix_pos;
        if (!summa_http_sse_scm_buf_append_n(&raw, conn->body_prefix + conn->body_prefix_pos, rem)) {
            if (out_err_status)
                *out_err_status = 500;
            return false;
        }
        conn->body_prefix_pos = conn->body_prefix_len;
    }
    SummaHttpSseScmBuf out_body = {0};
    size_t             pos      = 0u;
    for (;;) {
        const char* nl = nullptr;
        while ((nl = (raw.data && pos < raw.len) ? memchr(raw.data + pos, '\n', raw.len - pos) : nullptr) == nullptr) {
            char    tmp[4096];
            int     err = 400;
            ssize_t n   = summa_http_sse_scm_recv_some(conn, tmp, sizeof(tmp), &err);
            if (n <= 0 || !summa_http_sse_scm_buf_append_n(&raw, tmp, (size_t)n)) {
                free(raw.data);
                free(out_body.data);
                if (out_err_status)
                    *out_err_status = (n <= 0) ? err : 500;
                return false;
            }
        }
        size_t line_end = (size_t)(nl - raw.data);
        size_t cend     = (line_end > pos && raw.data[line_end - 1u] == '\r') ? (line_end - 1u) : line_end;
        size_t hex_end  = pos;
        while (hex_end < cend && raw.data[hex_end] != ';' && raw.data[hex_end] != ' ' && raw.data[hex_end] != '\t')
            ++hex_end;
        if (hex_end == pos) {
            free(raw.data);
            free(out_body.data);
            if (out_err_status)
                *out_err_status = 400;
            return false;
        }
        size_t csz = 0u;
        for (size_t k = pos; k < hex_end; ++k) {
            unsigned char c = (unsigned char)raw.data[k];
            size_t        d = 0u;
            if (c >= '0' && c <= '9')
                d = (size_t)(c - '0');
            else if (c >= 'a' && c <= 'f')
                d = (size_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                d = (size_t)(c - 'A' + 10);
            else {
                free(raw.data);
                free(out_body.data);
                if (out_err_status)
                    *out_err_status = 400;
                return false;
            }
            if (csz > (SIZE_MAX - d) / 16u) {
                free(raw.data);
                free(out_body.data);
                if (out_err_status)
                    *out_err_status = 413;
                return false;
            }
            csz = csz * 16u + d;
        }
        pos = line_end + 1u;
        if (csz == 0u)
            break;
        if (conn->max_body_bytes > 0u && (csz > conn->max_body_bytes || out_body.len + csz > conn->max_body_bytes)) {
            free(raw.data);
            free(out_body.data);
            if (out_err_status)
                *out_err_status = 413;
            return false;
        }
        while (raw.len - pos < csz + 2u) {
            char    tmp[4096];
            int     err = 400;
            ssize_t n   = summa_http_sse_scm_recv_some(conn, tmp, sizeof(tmp), &err);
            if (n <= 0 || !summa_http_sse_scm_buf_append_n(&raw, tmp, (size_t)n)) {
                free(raw.data);
                free(out_body.data);
                if (out_err_status)
                    *out_err_status = (n <= 0) ? err : 500;
                return false;
            }
        }
        if (!summa_http_sse_scm_buf_append_n(&out_body, raw.data + pos, csz)) {
            free(raw.data);
            free(out_body.data);
            if (out_err_status)
                *out_err_status = 500;
            return false;
        }
        pos += csz;
        if (pos < raw.len && raw.data[pos] == '\r')
            pos++;
        if (pos < raw.len && raw.data[pos] == '\n')
            pos++;
    }
    free(raw.data);
    free(conn->req->body);
    conn->req->body     = out_body.data ? out_body.data : summa_http_sse_scm_strdup_n("", 0u);
    conn->req->body_len = out_body.len;
    return conn->req->body != nullptr;
}

/* ── Scheme Native Primitives ─────────────────────────────────────────────── */

static SummaSchemeError summa_http_sse_native_format_event([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sse-format-event - expects 1 event alist argument");

    SummaHttpSseScmEventFields f;
    char                       err[160] = {0};
    if (!summa_http_sse_scm_extract_event(&args->value[0], &f, err, sizeof(err)))
        return summa_make_error(err[0] ? err : "sse-format-event - invalid event alist");

    char*  wire     = nullptr;
    size_t wire_len = 0u;
    bool   ok       = summa_http_sse_scm_format_fields(&f, &wire, &wire_len, err, sizeof(err));
    summa_http_sse_scm_fields_free(&f);
    if (!ok)
        return summa_make_error(err[0] ? err : "sse-format-event - format failed");

    SummaSchemeValue s = {
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(wire ? wire : "", wire_len),
    };
    free(wire);
    *out = s;
    return summa_success();
}

typedef struct SummaHttpSseScmParseAccum {
    SummaSchemeValue* items;
    size_t            len;
    size_t            cap;
    bool              oom;
} SummaHttpSseScmParseAccum;

static void summa_http_sse_scm_parse_cb(const SummaHttpSseEvent* ev, void* userdata) {
    SummaHttpSseScmParseAccum* acc = userdata;
    if (acc->oom)
        return;

    if (acc->len == acc->cap) {
        size_t            ncap = acc->cap ? acc->cap * 2u : 8u;
        SummaSchemeValue* ni   = realloc(acc->items, ncap * sizeof(*ni));
        if (!ni) {
            acc->oom = true;
            return;
        }
        acc->items = ni;
        acc->cap   = ncap;
    }

    SummaSchemeValue ev_str = {
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(ev->event ? ev->event : "message", ev->event_len),
    };
    SummaSchemeValue data_str = {
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(ev->data ? ev->data : "", ev->data_len),
    };
    SummaSchemeValue id_str = {
        .type = SummaSchemeStringType,
        .value.string.value =
            summa_scheme_string_make_n(ev->last_event_id ? ev->last_event_id : "", ev->last_event_id_len),
    };
    SummaSchemeValue retry_val =
        (ev->retry_ms >= 0) ? summa_make_scheme_integer(ev->retry_ms) : summa_make_scheme_boolean(false);

    SummaSchemeValue fields[4] = {
        summa_scheme_pair_make(summa_make_scheme_symbol("event"), ev_str),
        summa_scheme_pair_make(summa_make_scheme_symbol("data"), data_str),
        summa_scheme_pair_make(summa_make_scheme_symbol("id"), id_str),
        summa_scheme_pair_make(summa_make_scheme_symbol("retry"), retry_val),
    };
    acc->items[acc->len++] = summa_scheme_list_from_array(fields, 4u);
}

static SummaSchemeError summa_http_sse_native_parse_events([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sse-parse-events - expects 1 string or bytevector argument");

    const char* raw = nullptr;
    size_t      len = 0u;
    if (args->value[0].type == SummaSchemeStringType && args->value[0].value.string.value) {
        raw = args->value[0].value.string.value->value ? args->value[0].value.string.value->value : "";
        len = args->value[0].value.string.value->length;
    } else if (args->value[0].type == SummaSchemeBytevectorType && args->value[0].value.bytevector.value) {
        raw = (const char*)args->value[0].value.bytevector.value->data;
        len = args->value[0].value.bytevector.value->length;
    } else {
        return summa_make_error("sse-parse-events - argument must be a string or bytevector");
    }

    SummaHttpSseScmParseAccum acc = {0};
    SummaHttpSseParser        p;
    summa_http_sse_parser_init(&p, summa_http_sse_scm_parse_cb, &acc);
    bool fed = summa_http_sse_parser_feed(&p, raw, len);
    summa_http_sse_parser_finish(&p);
    summa_http_sse_parser_free(&p);

    if (!fed || acc.oom) {
        for (size_t i = 0u; i < acc.len; ++i)
            summa_scheme_value_free(&acc.items[i]);
        free(acc.items);
        return summa_make_error("sse-parse-events - out of memory");
    }

    *out = summa_scheme_list_from_array(acc.items, acc.len);
    free(acc.items);
    return summa_success();
}

static SummaSchemeError summa_http_sse_native_send([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("sse-send! - expects 2 arguments (stream event-alist)");

    SummaHttpSseWriter* sse = summa_http_sse_scm_lookup_stream(&args->value[0]);
    if (!sse)
        return summa_make_error("sse-send! - invalid or closed SSE stream handle");

    SummaHttpSseScmEventFields f;
    char                       err[160] = {0};
    if (!summa_http_sse_scm_extract_event(&args->value[1], &f, err, sizeof(err)))
        return summa_make_error(err[0] ? err : "sse-send! - invalid event alist");

    char*  wire     = nullptr;
    size_t wire_len = 0u;
    bool   fok      = summa_http_sse_scm_format_fields(&f, &wire, &wire_len, err, sizeof(err));
    summa_http_sse_scm_fields_free(&f);
    if (!fok)
        return summa_make_error(err[0] ? err : "sse-send! - format failed");

    bool ok = summa_http_sse_send_raw(sse, wire, wire_len);
    free(wire);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_sse_native_comment([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("sse-comment! - expects 2 arguments (stream text)");

    SummaHttpSseWriter* sse = summa_http_sse_scm_lookup_stream(&args->value[0]);
    if (!sse)
        return summa_make_error("sse-comment! - invalid or closed SSE stream handle");

    const char* text = "";
    if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
        text = args->value[1].value.string.value->value ? args->value[1].value.string.value->value : "";
    } else if (!(args->value[1].type == SummaSchemeBooleanType && !args->value[1].value.boolean.value)) {
        return summa_make_error("sse-comment! - text must be a string or #f");
    }

    *out = summa_make_scheme_boolean(summa_http_sse_send_comment(sse, text));
    return summa_success();
}

static SummaSchemeError summa_http_sse_native_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sse-open? - expects 1 stream argument");
    SummaHttpSseWriter* sse = summa_http_sse_scm_lookup_stream(&args->value[0]);
    *out                    = summa_make_scheme_boolean(sse ? summa_http_sse_is_open(sse) : false);
    return summa_success();
}

static SummaSchemeError summa_http_sse_native_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("sse-close! - expects 1 stream argument");
    SummaHttpSseWriter* sse = summa_http_sse_scm_lookup_stream(&args->value[0]);
    if (!sse) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    atomic_store(&sse->open, false);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

/* ── Live Scheme SSE Response Hook ────────────────────────────────────────── */

static void summa_http_sse_scm_send_event_list(SummaHttpSseWriter* sse, const SummaSchemeValue* list_val) {
    SummaSchemeValue cur = *list_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (!summa_http_sse_is_open(sse))
            break;
        SummaHttpSseScmEventFields f;
        char                       err[160] = {0};
        if (summa_http_sse_scm_extract_event(&cur.value.pair->car, &f, err, sizeof(err))) {
            char*  wire     = nullptr;
            size_t wire_len = 0u;
            if (summa_http_sse_scm_format_fields(&f, &wire, &wire_len, err, sizeof(err))) {
                bool ok = summa_http_sse_send_raw(sse, wire, wire_len);
                free(wire);
                if (!ok) {
                    summa_http_sse_scm_fields_free(&f);
                    break;
                }
            }
            summa_http_sse_scm_fields_free(&f);
        }
        cur = cur.value.pair->cdr;
    }
}

static bool
summa_http_sse_scm_response_hook(SummaHttpConn* conn, const SummaSchemeValue* res_val, SummaHttpResponse* resp) {
    (void)resp;
    if (!conn || !res_val || res_val->type != SummaSchemePairType || !res_val->value.pair)
        return false;

    bool                    is_sse     = false;
    const SummaSchemeValue* hdr_ent    = nullptr;
    SummaSchemeValue        stream_val = summa_make_scheme_null();
    bool                    has_stream = false;

    SummaSchemeValue cur = *res_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_sse_scm_entry_val(entry, &tmp);
            if (v && summa_http_sse_scm_key_matches(key, "type")) {
                if ((v->type == SummaSchemeSymbolType && v->value.symbol.value &&
                     strcmp(v->value.symbol.value->value, "sse") == 0) ||
                    (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value &&
                     strcmp(v->value.string.value->value, "sse") == 0)) {
                    is_sse = true;
                }
            } else if (summa_http_sse_scm_key_matches(key, "headers")) {
                hdr_ent = entry;
            } else if (summa_http_sse_scm_key_matches(key, "stream") ||
                       summa_http_sse_scm_key_matches(key, "events")) {
                if (v) {
                    stream_val = *v;
                    has_stream = true;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }

    if (!is_sse)
        return false;

    /* Extract optional response headers */
    SummaHttpHeader* extras      = nullptr;
    size_t           extra_count = 0u;
    size_t           extra_cap   = 0u;
    char**           owned_nums  = nullptr;
    size_t           owned_count = 0u;

    if (hdr_ent && hdr_ent->value.pair) {
        SummaSchemeValue hc = hdr_ent->value.pair->cdr;
        if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
            (hc.value.pair->car.type == SummaSchemeNullType ||
             (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
              hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
            hc = hc.value.pair->car;
        }
        while (hc.type == SummaSchemePairType && hc.value.pair) {
            const SummaSchemeValue* he = &hc.value.pair->car;
            if (he->type == SummaSchemePairType && he->value.pair) {
                const SummaSchemeValue* hke = &he->value.pair->car;
                SummaSchemeValue        hvs = {0};
                const SummaSchemeValue* hv  = summa_http_sse_scm_entry_val(he, &hvs);
                const char*             hk  = nullptr;
                if (hke->type == SummaSchemeStringType && hke->value.string.value)
                    hk = hke->value.string.value->value;
                else if (hke->type == SummaSchemeSymbolType && hke->value.symbol.value)
                    hk = hke->value.symbol.value->value;
                const char* hval = nullptr;
                if (hk && hv) {
                    if (hv->type == SummaSchemeStringType && hv->value.string.value && hv->value.string.value->value) {
                        hval = hv->value.string.value->value;
                    } else {
                        char* ns = summa_scheme_number_to_cstr(hv, 10);
                        if (ns) {
                            char** nn = realloc(owned_nums, (owned_count + 1u) * sizeof(*nn));
                            if (nn) {
                                owned_nums                = nn;
                                owned_nums[owned_count++] = ns;
                                hval                      = ns;
                            } else {
                                free(ns);
                            }
                        }
                    }
                }
                if (hk && hval) {
                    if (extra_count == extra_cap) {
                        size_t           nc = extra_cap ? extra_cap * 2u : 8u;
                        SummaHttpHeader* nh = realloc(extras, nc * sizeof(*nh));
                        if (nh) {
                            extras    = nh;
                            extra_cap = nc;
                        }
                    }
                    if (extra_count < extra_cap) {
                        extras[extra_count].name  = (char*)(uintptr_t)hk;
                        extras[extra_count].value = (char*)(uintptr_t)hval;
                        extra_count++;
                    }
                }
            }
            hc = hc.value.pair->cdr;
        }
    }

    SummaHttpSseWriter sse;
    bool               began = summa_http_sse_begin(&sse, conn, extras, extra_count);
    free(extras);
    for (size_t i = 0u; i < owned_count; ++i)
        free(owned_nums[i]);
    free(owned_nums);
    if (!began)
        return true;

    if (has_stream) {
        if (stream_val.type == SummaSchemeProcedureType && stream_val.value.procedure) {
            SummaSchemeProcedure proc      = stream_val.value.procedure;
            uint64_t             stream_id = summa_http_sse_scm_register_stream(&sse);
            if (stream_id > 0u) {
                SummaSchemeValue handle = summa_scheme_pair_make(summa_make_scheme_symbol("%summa-sse-stream"),
                                                                 summa_make_scheme_integer((int64_t)stream_id));
                SummaSchemeValue tres   = summa_make_scheme_unspecified();
                bool             takes_zero =
                    ((!proc->bindings || proc->bindings->length == 0u) && !proc->rest_param && !proc->native);
                if (takes_zero) {
                    SummaList_t      no_args = {.value = nullptr, .length = 0u, .capacity = 0u};
                    SummaSchemeError err     = summa_scheme_call_procedure(proc->closure, proc, &no_args, &tres);
                    if (!err.had && tres.type == SummaSchemePairType)
                        summa_http_sse_scm_send_event_list(&sse, &tres);
                } else {
                    SummaSchemeValue arg_arr[1] = {handle};
                    SummaList_t      call_args  = {.value = arg_arr, .length = 1u, .capacity = 1u};
                    (void)summa_scheme_call_procedure(proc->closure, proc, &call_args, &tres);
                }
                summa_scheme_value_free(&tres);
                summa_scheme_value_free(&handle);
                summa_http_sse_scm_unregister_stream(stream_id);
            }
        } else if (stream_val.type == SummaSchemePairType) {
            summa_http_sse_scm_send_event_list(&sse, &stream_val);
        }
    }

    summa_http_sse_close(&sse);
    return true;
}

static const char* const SUMMA_HTTP_SSE_SCHEME_PRELUDES[] = {
    "(define (http-request-last-event-id req)\n"
    "  (http-request-header req \"last-event-id\"))\n"
    "\n"
    "(define (http-sse-response a . rest)\n"
    "  (if (null? rest)\n"
    "      (list (cons 'type 'sse)\n"
    "            (cons 'headers '())\n"
    "            (cons 'stream a))\n"
    "      (list (cons 'type 'sse)\n"
    "            (cons 'headers a)\n"
    "            (cons 'stream (car rest)))))\n"
    "\n"
    "(define (http-sse-response? x)\n"
    "  (and (pair? x)\n"
    "       (let ((t (assq 'type x)))\n"
    "         (and t (eq? (cdr t) 'sse)))))\n",
};

bool summa_http_sse_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    if (!summa_http_scheme_register_extension(summa_http_sse_scheme_register))
        return false;
    (void)summa_http_scheme_set_stream_body_reader(summa_http_sse_scm_read_body);
    if (!summa_http_scheme_register_stream_response_hook(summa_http_sse_scm_response_hook))
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"sse-format-event", summa_http_sse_native_format_event},
        {"sse-parse-events", summa_http_sse_native_parse_events},
        {"sse-send!", summa_http_sse_native_send},
        {"sse-comment!", summa_http_sse_native_comment},
        {"sse-open?", summa_http_sse_native_open},
        {"sse-close!", summa_http_sse_native_close},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_SSE_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_SSE_SCHEME_PRELUDES[0]); ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_SSE_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_SSE_SCHEME_IMPLEMENTATION */
