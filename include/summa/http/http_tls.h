#ifndef SUMMA_HTTP_TLS_H
#define SUMMA_HTTP_TLS_H

/*
 * summa/http/http_tls.h — Zero-dependency native HTTPS/1.1 client transport and
 *                         multi-threaded HTTPS/1.1 server built on RFC 8446
 *                         summa/crypto/tls13.h, summa/http, and summa/worker_pool.
 *
 * Single-file STB-style C23 header. Zero external dependencies (C23 + POSIX).
 * Define SUMMA_HTTP_TLS_IMPLEMENTATION in one translation unit before including.
 */

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/tls13.h>
#include <summa/http/http.h>
#include <summa/http/http_client.h>

/* ── HTTPS Client Transport Config ────────────────────────────────────────── */

typedef struct SummaHttpTlsClientConfig {
    const SummaX509Cert* trust_roots;
    size_t               trust_root_count;
    int64_t              now_unix;     /* INT64_MIN skips certificate validity window check */
    const char*          sni_override; /* optional override for SNI & X.509 hostname verification */
    bool                 insecure_skip_verify;
} SummaHttpTlsClientConfig;

/* Plugs into SummaHttpClientConfig.dial_fn / SummaHttpClientRequest.dial_fn.
 * Delegates http:// and ws:// to summa_http_transport_dial_tcp, and wraps
 * https:// and wss:// connections in RFC 8446 TLS 1.3 (ALPN: http/1.1). */
SummaHttpClientError summa_http_tls_dial(const SummaHttpUrl* url,
                                         int                 connect_timeout_ms,
                                         const atomic_bool*  cancel,
                                         void*               dial_ctx,
                                         SummaHttpTransport* out_transport);

/* Convenience one-shot HTTPS/HTTP request helper binding `summa_http_tls_dial`. */
SummaHttpClientError summa_http_tls_client_request(const SummaHttpClientRequest*   req,
                                                   const SummaHttpTlsClientConfig* tls_cfg,
                                                   SummaHttpClientResponse*        out_resp);

/* ── HTTPS/1.1 Server Types & API ─────────────────────────────────────────── */

typedef struct SummaHttpsServerConfig {
    const char*           host;
    uint16_t              port; /* 0 = OS-assigned ephemeral port */
    uint32_t              thread_count;
    size_t                queue_capacity;
    int                   backlog;
    size_t                max_header_bytes;
    size_t                max_body_bytes;
    int                   read_timeout_ms;
    bool                  keep_alive;
    uint32_t              keep_alive_max_requests;
    const uint8_t* const* cert_chain_der;
    const size_t*         cert_chain_lens;
    size_t                cert_chain_count;
    const uint8_t*        ed25519_seed; /* 32-byte private key seed matching cert_chain_der[0] */
    SummaHttpHandlerFn    handler;
    void*                 handler_userdata;
    SummaWorkerInitFn     on_worker_start;
    SummaWorkerCleanupFn  on_worker_stop;
    void*                 worker_hook_ctx;
} SummaHttpsServerConfig;

typedef struct SummaHttpsServerStats {
    uint16_t port;
    uint32_t thread_count;
    uint64_t connections_accepted;
    uint64_t tls_handshakes_ok;
    uint64_t tls_handshakes_failed;
    uint64_t requests_handled;
    uint64_t keep_alive_reuses;
    uint64_t bad_requests;
} SummaHttpsServerStats;

typedef struct SummaHttpsServer SummaHttpsServer;

SummaHttpsServerConfig summa_https_server_config_default(void);
SummaHttpsServer*      summa_https_server_create(const SummaHttpsServerConfig* cfg);
bool                   summa_https_server_start(SummaHttpsServer* srv);
void                   summa_https_server_stop(SummaHttpsServer* srv);
void                   summa_https_server_destroy(SummaHttpsServer* srv);
uint16_t               summa_https_server_port(const SummaHttpsServer* srv);
bool                   summa_https_server_is_running(const SummaHttpsServer* srv);
SummaHttpsServerStats  summa_https_server_stats(const SummaHttpsServer* srv);

#endif /* SUMMA_HTTP_TLS_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_TLS_IMPLEMENTATION
#ifndef SUMMA_HTTP_TLS_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_TLS_IMPLEMENTATION_ONCE

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ── Shared Timeout/Cancel-Aware Socket I/O Helpers ───────────────────────── */

static uint64_t summa_http_tls__now_ms(void) {
    struct timespec ts = {0};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0u;
    }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void summa_http_tls__disable_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#else
    (void)fd;
#endif
}

typedef struct {
    int                fd;
    int                timeout_ms;
    uint64_t           deadline_ms;
    const atomic_bool* cancel;
    bool               timed_out;
    bool               cancelled;
} SummaHttpTlsIo;

static int summa_http_tls__poll_fd(SummaHttpTlsIo* io, short events) {
    for (;;) {
        if (io->cancel && atomic_load(io->cancel)) {
            io->cancelled = true;
            return -3;
        }
        int wait_ms = 50;
        if (io->deadline_ms > 0u) {
            uint64_t now = summa_http_tls__now_ms();
            if (now >= io->deadline_ms) {
                io->timed_out = true;
                return -2;
            }
            uint64_t rem = io->deadline_ms - now;
            if (rem < (uint64_t)wait_ms) {
                wait_ms = (int)rem;
            }
        }
        struct pollfd pfd = {.fd = io->fd, .events = events};
        int           pr  = poll(&pfd, 1u, wait_ms);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (pr > 0) {
            return 1;
        }
    }
}

static ptrdiff_t summa_http_tls__fd_read(void* ctx, uint8_t* buf, size_t len) {
    SummaHttpTlsIo* io = (SummaHttpTlsIo*)ctx;
    for (;;) {
        int pr = summa_http_tls__poll_fd(io, POLLIN);
        if (pr < 0) {
            return -1;
        }
        ssize_t n = recv(io->fd, buf, len, 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return -1;
        }
        return (ptrdiff_t)n;
    }
}

static ptrdiff_t summa_http_tls__fd_write(void* ctx, const uint8_t* buf, size_t len) {
    SummaHttpTlsIo* io    = (SummaHttpTlsIo*)ctx;
    int             flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    for (;;) {
        int pr = summa_http_tls__poll_fd(io, POLLOUT);
        if (pr < 0) {
            return -1;
        }
        ssize_t n = send(io->fd, buf, len, flags);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return -1;
        }
        return (ptrdiff_t)n;
    }
}

static void summa_http_tls__arm_io(SummaHttpTlsIo* io, int timeout_ms, const atomic_bool* cancel) {
    io->timeout_ms  = timeout_ms;
    io->deadline_ms = (timeout_ms > 0) ? (summa_http_tls__now_ms() + (uint64_t)timeout_ms) : 0u;
    io->cancel      = cancel;
    io->timed_out   = false;
    io->cancelled   = false;
}

static void summa_http_tls__disarm_io(SummaHttpTlsIo* io) {
    io->cancel      = nullptr;
    io->deadline_ms = 0u;
    io->timeout_ms  = 200;
}

/* ── Client TLS 1.3 SummaHttpTransport Implementation ─────────────────────── */

typedef struct {
    SummaTls13Conn* tls;
    SummaHttpTlsIo  io;
} SummaHttpTlsTransportState;

static ssize_t
summa_http_tls__t_read(SummaHttpTransport* t, void* dst, size_t cap, int timeout_ms, const atomic_bool* cancel) {
    SummaHttpTlsTransportState* st = (SummaHttpTlsTransportState*)t->userdata;
    if (!st || !st->tls) {
        return -1;
    }
    if (cap == 0u) {
        return 0;
    }
    summa_http_tls__arm_io(&st->io, timeout_ms, cancel);
    size_t           got           = 0u;
    SummaTls13Status rc            = summa_tls13_read(st->tls, dst, cap, &got);
    bool             was_cancelled = st->io.cancelled;
    bool             was_timeout   = st->io.timed_out;
    summa_http_tls__disarm_io(&st->io);

    if (rc == SUMMA_TLS13_OK) {
        return (ssize_t)got;
    }
    if (was_cancelled) {
        return -3;
    }
    if (was_timeout) {
        return -2;
    }
    if (rc == SUMMA_TLS13_ERR_EOF) {
        return 0;
    }
    return -1;
}

static ssize_t summa_http_tls__t_write(
    SummaHttpTransport* t, const void* src, size_t len, int timeout_ms, const atomic_bool* cancel) {
    SummaHttpTlsTransportState* st = (SummaHttpTlsTransportState*)t->userdata;
    if (!st || !st->tls) {
        return -1;
    }
    if (len == 0u) {
        return 0;
    }
    summa_http_tls__arm_io(&st->io, timeout_ms, cancel);
    size_t           sent          = 0u;
    SummaTls13Status rc            = summa_tls13_write(st->tls, src, len, &sent);
    bool             was_cancelled = st->io.cancelled;
    bool             was_timeout   = st->io.timed_out;
    summa_http_tls__disarm_io(&st->io);

    if (rc == SUMMA_TLS13_OK) {
        return (ssize_t)sent;
    }
    if (sent > 0u) {
        return (ssize_t)sent;
    }
    if (was_cancelled) {
        return -3;
    }
    if (was_timeout) {
        return -2;
    }
    return -1;
}

static int summa_http_tls__t_poll_wait(SummaHttpTransport* t, int events, int timeout_ms, const atomic_bool* cancel) {
    SummaHttpTlsTransportState* st = (SummaHttpTlsTransportState*)t->userdata;
    if (!st || !st->tls) {
        return -1;
    }
    if ((events & SUMMA_HTTP_TRANSPORT_POLL_READ) != 0 && summa_tls13_pending_read_bytes(st->tls) > 0u) {
        return 1;
    }
    short pe = 0;
    if ((events & SUMMA_HTTP_TRANSPORT_POLL_READ) != 0) {
        pe |= POLLIN;
    }
    if ((events & SUMMA_HTTP_TRANSPORT_POLL_WRITE) != 0) {
        pe |= POLLOUT;
    }
    uint64_t deadline = (timeout_ms >= 0) ? (summa_http_tls__now_ms() + (uint64_t)timeout_ms) : 0u;
    for (;;) {
        if (cancel && atomic_load(cancel)) {
            return -3;
        }
        int wait_ms = 50;
        if (timeout_ms >= 0) {
            uint64_t now = summa_http_tls__now_ms();
            if (now >= deadline) {
                return 0;
            }
            uint64_t rem = deadline - now;
            if (rem < (uint64_t)wait_ms) {
                wait_ms = (int)rem;
            }
        }
        struct pollfd pfd = {.fd = t->fd, .events = pe};
        int           pr  = poll(&pfd, 1u, wait_ms);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (pr > 0) {
            return 1;
        }
    }
}

static void summa_http_tls__t_close(SummaHttpTransport* t) {
    if (!t) {
        return;
    }
    SummaHttpTlsTransportState* st = (SummaHttpTlsTransportState*)t->userdata;
    if (st) {
        if (st->tls) {
            summa_http_tls__arm_io(&st->io, 200, nullptr);
            (void)summa_tls13_close(st->tls);
            summa_tls13_free(st->tls);
            st->tls = nullptr;
        }
        free(st);
        t->userdata = nullptr;
    }
    if (t->fd >= 0) {
        close(t->fd);
        t->fd = -1;
    }
    t->vtable = nullptr;
}

static const SummaHttpTransportVtable SUMMA_HTTP_TLS__VTABLE = {
    .read      = summa_http_tls__t_read,
    .write     = summa_http_tls__t_write,
    .poll_wait = summa_http_tls__t_poll_wait,
    .close     = summa_http_tls__t_close,
};

SummaHttpClientError summa_http_tls_dial(const SummaHttpUrl* url,
                                         int                 connect_timeout_ms,
                                         const atomic_bool*  cancel,
                                         void*               dial_ctx,
                                         SummaHttpTransport* out_transport) {
    if (!url || !url->scheme || !url->host || !out_transport) {
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    if (strcmp(url->scheme, "http") == 0 || strcmp(url->scheme, "ws") == 0) {
        return summa_http_transport_dial_tcp(url, connect_timeout_ms, cancel, nullptr, out_transport);
    }
    if (strcmp(url->scheme, "https") != 0 && strcmp(url->scheme, "wss") != 0) {
        return SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME;
    }
    const SummaHttpTlsClientConfig* tls_cfg = (const SummaHttpTlsClientConfig*)dial_ctx;
    if (!tls_cfg) {
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }

    SummaHttpTransport   tcp = {.vtable = nullptr, .userdata = nullptr, .fd = -1};
    SummaHttpClientError err = summa_http_transport_dial_tcp(url, connect_timeout_ms, cancel, nullptr, &tcp);
    if (err != SUMMA_HTTP_CLIENT_OK) {
        return err;
    }
    int fd = tcp.fd;
    summa_http_tls__disable_sigpipe(fd);

    SummaHttpTlsTransportState* st = (SummaHttpTlsTransportState*)calloc(1u, sizeof(*st));
    if (!st) {
        summa_http_transport_close(&tcp);
        return SUMMA_HTTP_CLIENT_ERR_MEM;
    }
    st->io.fd = fd;

    const char* sni = (tls_cfg->sni_override && tls_cfg->sni_override[0] != '\0') ? tls_cfg->sni_override : url->host;
    const char* alpns[1] = {"http/1.1"};
    st->tls              = summa_tls13_client_create(&(SummaTls13ClientConfig){
        .io_read              = summa_http_tls__fd_read,
        .io_write             = summa_http_tls__fd_write,
        .io_ctx               = &st->io,
        .server_name          = sni,
        .trust_roots          = tls_cfg->trust_roots,
        .trust_root_count     = tls_cfg->trust_root_count,
        .now_unix             = tls_cfg->now_unix,
        .alpn_protocols       = alpns,
        .alpn_count           = 1u,
        .insecure_skip_verify = tls_cfg->insecure_skip_verify,
    });
    if (!st->tls) {
        free(st);
        summa_http_transport_close(&tcp);
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }

    summa_http_tls__arm_io(&st->io, connect_timeout_ms > 0 ? connect_timeout_ms : 5000, cancel);
    SummaTls13Status hst           = summa_tls13_handshake(st->tls);
    bool             was_cancelled = st->io.cancelled;
    bool             was_timeout   = st->io.timed_out;
    summa_http_tls__disarm_io(&st->io);

    if (hst != SUMMA_TLS13_OK) {
        summa_tls13_free(st->tls);
        free(st);
        summa_http_transport_close(&tcp);
        if (was_cancelled) {
            return SUMMA_HTTP_CLIENT_ERR_CANCELLED;
        }
        if (was_timeout) {
            return SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
        }
        return SUMMA_HTTP_CLIENT_ERR_CONNECT;
    }

    /* Detach tcp.userdata (if any) without closing fd, then hand fd to TLS transport. */
    tcp.fd = -1;
    summa_http_transport_close(&tcp);

    out_transport->vtable   = &SUMMA_HTTP_TLS__VTABLE;
    out_transport->userdata = st;
    out_transport->fd       = fd;
    return SUMMA_HTTP_CLIENT_OK;
}

SummaHttpClientError summa_http_tls_client_request(const SummaHttpClientRequest*   req,
                                                   const SummaHttpTlsClientConfig* tls_cfg,
                                                   SummaHttpClientResponse*        out_resp) {
    if (!req || !tls_cfg || !out_resp) {
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    SummaHttpClientRequest copy = *req;
    copy.dial_fn                = summa_http_tls_dial;
    copy.dial_ctx               = (void*)tls_cfg;
    return summa_http_client_perform(&copy, nullptr, nullptr, out_resp);
}

/* ── Multi-Threaded HTTPS/1.1 Server ──────────────────────────────────────── */

struct SummaHttpsServer {
    SummaHttpsServerConfig cfg;
    char                   host[128];
    uint8_t**              cert_ders;
    size_t*                cert_lens;
    size_t                 cert_count;
    uint8_t                ed25519_seed[32];

    int              listen_fd;
    uint16_t         bound_port;
    SummaWorkerPool* pool;
    pthread_t        accept_thread;
    bool             accept_started;
    atomic_bool      stop_requested;
    atomic_bool      running;

    atomic_uint_fast64_t connections_accepted;
    atomic_uint_fast64_t tls_handshakes_ok;
    atomic_uint_fast64_t tls_handshakes_failed;
    atomic_uint_fast64_t requests_handled;
    atomic_uint_fast64_t keep_alive_reuses;
    atomic_uint_fast64_t bad_requests;
};

typedef struct {
    SummaHttpsServer* srv;
    int               client_fd;
    char              remote_addr[64];
} SummaHttpsConnTask;

static bool summa_https__eq_ci(const char* a, const char* b) {
    if (!a || !b) {
        return false;
    }
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_https__header_has_token(const char* val, const char* token) {
    if (!val || !token) {
        return false;
    }
    size_t      tlen = strlen(token);
    const char* p    = val;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == ',') {
            ++p;
        }
        const char* start = p;
        while (*p != '\0' && *p != ',' && *p != ' ' && *p != '\t') {
            ++p;
        }
        size_t len = (size_t)(p - start);
        if (len == tlen) {
            bool match = true;
            for (size_t i = 0u; i < tlen; ++i) {
                if (tolower((unsigned char)start[i]) != tolower((unsigned char)token[i])) {
                    match = false;
                    break;
                }
            }
            if (match) {
                return true;
            }
        }
    }
    return false;
}

static bool summa_https__req_wants_keepalive(const SummaHttpRequest* req) {
    const char* conn_hdr = summa_http_request_header(req, "Connection");
    if (req->version && strcmp(req->version, "HTTP/1.0") == 0) {
        return conn_hdr && summa_https__header_has_token(conn_hdr, "keep-alive");
    }
    if (conn_hdr && summa_https__header_has_token(conn_hdr, "close")) {
        return false;
    }
    return true;
}

static void summa_https__send_simple_error(SummaTls13Conn* tls, int status, const char* msg) {
    SummaHttpResponse resp;
    summa_http_response_init(&resp);
    resp.status = status;
    summa_http_response_set_header(&resp, "Content-Type", "text/plain; charset=utf-8");
    summa_http_response_set_header(&resp, "Connection", "close");
    summa_http_response_set_body_cstr(&resp, msg);
    char*  raw     = nullptr;
    size_t raw_len = 0u;
    if (summa_http_serialize_response_ex(&resp, false, &raw, &raw_len)) {
        size_t w = 0u;
        (void)summa_tls13_write(tls, raw, raw_len, &w);
        free(raw);
    }
    summa_http_response_free(&resp);
}

static void summa_https__handle_conn(void* userdata, uint32_t worker_id, void* worker_tls) {
    SummaHttpsConnTask* task = (SummaHttpsConnTask*)userdata;
    SummaHttpsServer*   srv  = task->srv;
    int                 fd   = task->client_fd;
    char                remote_addr[64];
    memcpy(remote_addr, task->remote_addr, sizeof(remote_addr));
    free(task);

    summa_http_tls__disable_sigpipe(fd);

    SummaHttpTlsIo  io       = {.fd = fd};
    const char*     alpns[1] = {"http/1.1"};
    SummaTls13Conn* tls      = summa_tls13_server_create(&(SummaTls13ServerConfig){
        .io_read          = summa_http_tls__fd_read,
        .io_write         = summa_http_tls__fd_write,
        .io_ctx           = &io,
        .cert_chain_der   = (const uint8_t* const*)srv->cert_ders,
        .cert_chain_lens  = srv->cert_lens,
        .cert_chain_count = srv->cert_count,
        .ed25519_seed     = srv->ed25519_seed,
        .alpn_protocols   = alpns,
        .alpn_count       = 1u,
    });
    if (!tls) {
        atomic_fetch_add(&srv->tls_handshakes_failed, 1u);
        close(fd);
        return;
    }

    int hs_timeout = srv->cfg.read_timeout_ms > 0 ? srv->cfg.read_timeout_ms : 5000;
    summa_http_tls__arm_io(&io, hs_timeout, &srv->stop_requested);
    if (summa_tls13_handshake(tls) != SUMMA_TLS13_OK) {
        atomic_fetch_add(&srv->tls_handshakes_failed, 1u);
        summa_tls13_free(tls);
        close(fd);
        return;
    }
    atomic_fetch_add(&srv->tls_handshakes_ok, 1u);

    char*    rx_buf   = nullptr;
    size_t   rx_len   = 0u;
    size_t   rx_cap   = 0u;
    uint32_t max_reqs = srv->cfg.keep_alive ? srv->cfg.keep_alive_max_requests : 1u;
    if (max_reqs == 0u) {
        max_reqs = 1u;
    }
    size_t max_hdr  = srv->cfg.max_header_bytes > 0u ? srv->cfg.max_header_bytes : 65536u;
    size_t max_body = srv->cfg.max_body_bytes > 0u ? srv->cfg.max_body_bytes : (16u * 1024u * 1024u);

    for (uint32_t req_num = 0u; req_num < max_reqs; ++req_num) {
        if (atomic_load(&srv->stop_requested)) {
            break;
        }
        SummaHttpRequest req;
        summa_http_request_init(&req);
        size_t               consumed = 0u;
        SummaHttpParseStatus pst      = SUMMA_HTTP_PARSE_INCOMPLETE;

        for (;;) {
            if (rx_len > 0u) {
                pst = summa_http_parse_request(rx_buf, rx_len, max_hdr, max_body, &req, &consumed);
                if (pst != SUMMA_HTTP_PARSE_INCOMPLETE) {
                    break;
                }
            }
            if (rx_len >= max_hdr + max_body + 64u) {
                pst = SUMMA_HTTP_PARSE_TOO_LARGE;
                break;
            }
            if (rx_cap - rx_len < 4096u) {
                size_t ncap = rx_cap == 0u ? 8192u : rx_cap * 2u;
                char*  nbuf = (char*)realloc(rx_buf, ncap);
                if (!nbuf) {
                    pst = SUMMA_HTTP_PARSE_ERR_MEM;
                    break;
                }
                rx_buf = nbuf;
                rx_cap = ncap;
            }
            summa_http_tls__arm_io(&io, hs_timeout, &srv->stop_requested);
            size_t           got = 0u;
            SummaTls13Status rst = summa_tls13_read(tls, rx_buf + rx_len, rx_cap - rx_len, &got);
            if (rst != SUMMA_TLS13_OK || got == 0u) {
                pst = SUMMA_HTTP_PARSE_INCOMPLETE;
                goto done_conn;
            }
            rx_len += got;
        }

        if (pst == SUMMA_HTTP_PARSE_TOO_LARGE) {
            atomic_fetch_add(&srv->bad_requests, 1u);
            summa_https__send_simple_error(tls, 413, "Payload Too Large\n");
            summa_http_request_free(&req);
            break;
        }
        if (pst != SUMMA_HTTP_PARSE_OK) {
            atomic_fetch_add(&srv->bad_requests, 1u);
            summa_https__send_simple_error(tls, 400, "Bad Request\n");
            summa_http_request_free(&req);
            break;
        }

        if (req_num > 0u) {
            atomic_fetch_add(&srv->keep_alive_reuses, 1u);
        }

        bool keep_open = srv->cfg.keep_alive && (req_num + 1u < max_reqs) && !atomic_load(&srv->stop_requested) &&
                         summa_https__req_wants_keepalive(&req);

        snprintf(req.remote_addr, sizeof(req.remote_addr), "%s", remote_addr);

        SummaHttpResponse resp;
        summa_http_response_init(&resp);
        if (srv->cfg.handler) {
            srv->cfg.handler(&req, &resp, worker_id, worker_tls, srv->cfg.handler_userdata);
        } else {
            resp.status = 404;
            summa_http_response_set_body_cstr(&resp, "Not Found\n");
        }

        bool has_conn_hdr = false;
        for (size_t h = 0u; h < resp.header_count; ++h) {
            if (summa_https__eq_ci(resp.headers[h].name, "Connection")) {
                has_conn_hdr = true;
                if (summa_https__header_has_token(resp.headers[h].value, "close")) {
                    keep_open = false;
                }
                break;
            }
        }
        if (!has_conn_hdr) {
            summa_http_response_set_header(&resp, "Connection", keep_open ? "keep-alive" : "close");
        }

        atomic_fetch_add(&srv->requests_handled, 1u);
        bool   omit_body = (req.method_kind == SUMMA_HTTP_METHOD_HEAD);
        char*  raw_resp  = nullptr;
        size_t raw_len   = 0u;
        bool   write_ok  = false;
        if (summa_http_serialize_response_ex(&resp, omit_body, &raw_resp, &raw_len)) {
            summa_http_tls__arm_io(&io, hs_timeout, &srv->stop_requested);
            size_t sent = 0u;
            write_ok    = (summa_tls13_write(tls, raw_resp, raw_len, &sent) == SUMMA_TLS13_OK && sent == raw_len);
            free(raw_resp);
        }

        summa_http_response_free(&resp);
        summa_http_request_free(&req);

        if (!write_ok || !keep_open) {
            break;
        }
        if (consumed < rx_len) {
            memmove(rx_buf, rx_buf + consumed, rx_len - consumed);
            rx_len -= consumed;
        } else {
            rx_len = 0u;
        }
    }

done_conn:
    free(rx_buf);
    summa_http_tls__arm_io(&io, 200, nullptr);
    (void)summa_tls13_close(tls);
    summa_tls13_free(tls);
    close(fd);
}

static void* summa_https__accept_loop(void* arg) {
    SummaHttpsServer* srv = (SummaHttpsServer*)arg;
    while (!atomic_load(&srv->stop_requested)) {
        struct pollfd pfd = {.fd = srv->listen_fd, .events = POLLIN};
        int           pr  = poll(&pfd, 1u, 50);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (pr == 0) {
            continue;
        }
        struct sockaddr_storage ss;
        socklen_t               slen = sizeof(ss);
        int                     cfd  = accept(srv->listen_fd, (struct sockaddr*)&ss, &slen);
        if (cfd < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            if (atomic_load(&srv->stop_requested)) {
                break;
            }
            continue;
        }
        SummaHttpsConnTask* task = (SummaHttpsConnTask*)malloc(sizeof(*task));
        if (!task) {
            close(cfd);
            continue;
        }
        task->srv            = srv;
        task->client_fd      = cfd;
        task->remote_addr[0] = '\0';
        if (ss.ss_family == AF_INET) {
            const struct sockaddr_in* sin = (const struct sockaddr_in*)&ss;
            char                      ip[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip))) {
                snprintf(task->remote_addr, sizeof(task->remote_addr), "%s:%u", ip, (unsigned)ntohs(sin->sin_port));
            }
        } else if (ss.ss_family == AF_INET6) {
            const struct sockaddr_in6* sin6 = (const struct sockaddr_in6*)&ss;
            char                       ip[INET6_ADDRSTRLEN];
            if (inet_ntop(AF_INET6, &sin6->sin6_addr, ip, sizeof(ip))) {
                snprintf(
                    task->remote_addr, sizeof(task->remote_addr), "[%s]:%u", ip, (unsigned)ntohs(sin6->sin6_port));
            }
        }
        atomic_fetch_add(&srv->connections_accepted, 1u);
        if (!summa_worker_pool_submit(srv->pool, summa_https__handle_conn, task, nullptr, SUMMA_WP_PRIO_NORMAL)) {
            free(task);
            close(cfd);
        }
    }
    return nullptr;
}

SummaHttpsServerConfig summa_https_server_config_default(void) {
    return (SummaHttpsServerConfig){
        .host                    = "127.0.0.1",
        .port                    = 0u,
        .thread_count            = 4u,
        .queue_capacity          = 0u,
        .backlog                 = 64,
        .max_header_bytes        = 65536u,
        .max_body_bytes          = 16u * 1024u * 1024u,
        .read_timeout_ms         = 5000,
        .keep_alive              = true,
        .keep_alive_max_requests = 100u,
    };
}

SummaHttpsServer* summa_https_server_create(const SummaHttpsServerConfig* cfg) {
    if (!cfg || !cfg->cert_chain_der || !cfg->cert_chain_lens || cfg->cert_chain_count == 0u ||
        cfg->cert_chain_count > SUMMA_TLS13_MAX_CERT_CHAIN || !cfg->ed25519_seed) {
        return nullptr;
    }
    SummaHttpsServer* srv = (SummaHttpsServer*)calloc(1u, sizeof(*srv));
    if (!srv) {
        return nullptr;
    }
    srv->cfg       = *cfg;
    srv->listen_fd = -1;
    if (srv->cfg.thread_count == 0u) {
        srv->cfg.thread_count = 4u;
    }
    if (srv->cfg.backlog <= 0) {
        srv->cfg.backlog = 64;
    }
    const char* h = (cfg->host && cfg->host[0] != '\0') ? cfg->host : "127.0.0.1";
    snprintf(srv->host, sizeof(srv->host), "%s", h);
    memcpy(srv->ed25519_seed, cfg->ed25519_seed, 32u);

    srv->cert_ders = (uint8_t**)calloc(cfg->cert_chain_count, sizeof(uint8_t*));
    srv->cert_lens = (size_t*)calloc(cfg->cert_chain_count, sizeof(size_t));
    if (!srv->cert_ders || !srv->cert_lens) {
        summa_https_server_destroy(srv);
        return nullptr;
    }
    srv->cert_count = cfg->cert_chain_count;
    for (size_t i = 0u; i < cfg->cert_chain_count; ++i) {
        if (!cfg->cert_chain_der[i] || cfg->cert_chain_lens[i] == 0u) {
            summa_https_server_destroy(srv);
            return nullptr;
        }
        srv->cert_ders[i] = (uint8_t*)malloc(cfg->cert_chain_lens[i]);
        if (!srv->cert_ders[i]) {
            summa_https_server_destroy(srv);
            return nullptr;
        }
        memcpy(srv->cert_ders[i], cfg->cert_chain_der[i], cfg->cert_chain_lens[i]);
        srv->cert_lens[i] = cfg->cert_chain_lens[i];
    }
    return srv;
}

bool summa_https_server_start(SummaHttpsServer* srv) {
    if (!srv || atomic_load(&srv->running)) {
        return false;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)srv->cfg.port);

    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM, .ai_flags = AI_PASSIVE};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo(srv->host, port_str, &hints, &res) != 0 || !res) {
        return false;
    }

    int fd = -1;
    for (struct addrinfo* ai = res; ai != nullptr; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            continue;
        }
        int one = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        if (bind(fd, ai->ai_addr, ai->ai_addrlen) == 0 && listen(fd, srv->cfg.backlog) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) {
        return false;
    }

    struct sockaddr_storage ss;
    socklen_t               slen = sizeof(ss);
    if (getsockname(fd, (struct sockaddr*)&ss, &slen) == 0) {
        if (ss.ss_family == AF_INET) {
            srv->bound_port = ntohs(((struct sockaddr_in*)&ss)->sin_port);
        } else if (ss.ss_family == AF_INET6) {
            srv->bound_port = ntohs(((struct sockaddr_in6*)&ss)->sin6_port);
        }
    }

    SummaWorkerPoolConfig wcfg = summa_worker_pool_config_default();
    wcfg.thread_count          = srv->cfg.thread_count;
    wcfg.queue_capacity        = srv->cfg.queue_capacity;
    wcfg.on_worker_start       = srv->cfg.on_worker_start;
    wcfg.on_worker_stop        = srv->cfg.on_worker_stop;
    wcfg.hook_ctx              = srv->cfg.worker_hook_ctx;
    srv->pool                  = summa_worker_pool_create(&wcfg);
    if (!srv->pool) {
        close(fd);
        return false;
    }

    srv->listen_fd = fd;
    atomic_store(&srv->stop_requested, false);
    atomic_store(&srv->running, true);
    if (pthread_create(&srv->accept_thread, nullptr, summa_https__accept_loop, srv) != 0) {
        atomic_store(&srv->running, false);
        summa_worker_pool_shutdown(srv->pool, true);
        summa_worker_pool_destroy(srv->pool);
        srv->pool = nullptr;
        close(srv->listen_fd);
        srv->listen_fd = -1;
        return false;
    }
    srv->accept_started = true;
    return true;
}

void summa_https_server_stop(SummaHttpsServer* srv) {
    if (!srv) {
        return;
    }
    atomic_store(&srv->stop_requested, true);
    if (srv->accept_started) {
        pthread_join(srv->accept_thread, nullptr);
        srv->accept_started = false;
    }
    if (srv->pool) {
        summa_worker_pool_shutdown(srv->pool, true);
        summa_worker_pool_destroy(srv->pool);
        srv->pool = nullptr;
    }
    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
    atomic_store(&srv->running, false);
}

void summa_https_server_destroy(SummaHttpsServer* srv) {
    if (!srv) {
        return;
    }
    summa_https_server_stop(srv);
    if (srv->cert_ders) {
        for (size_t i = 0u; i < srv->cert_count; ++i) {
            free(srv->cert_ders[i]);
        }
        free(srv->cert_ders);
    }
    free(srv->cert_lens);
    summa_crypto_wipe(srv->ed25519_seed, sizeof(srv->ed25519_seed));
    free(srv);
}

uint16_t summa_https_server_port(const SummaHttpsServer* srv) {
    return srv ? srv->bound_port : 0u;
}

bool summa_https_server_is_running(const SummaHttpsServer* srv) {
    return srv && atomic_load(&srv->running);
}

SummaHttpsServerStats summa_https_server_stats(const SummaHttpsServer* srv) {
    SummaHttpsServerStats out = {0};
    if (!srv) {
        return out;
    }
    out.port                  = srv->bound_port;
    out.thread_count          = srv->cfg.thread_count;
    out.connections_accepted  = (uint64_t)atomic_load(&srv->connections_accepted);
    out.tls_handshakes_ok     = (uint64_t)atomic_load(&srv->tls_handshakes_ok);
    out.tls_handshakes_failed = (uint64_t)atomic_load(&srv->tls_handshakes_failed);
    out.requests_handled      = (uint64_t)atomic_load(&srv->requests_handled);
    out.keep_alive_reuses     = (uint64_t)atomic_load(&srv->keep_alive_reuses);
    out.bad_requests          = (uint64_t)atomic_load(&srv->bad_requests);
    return out;
}

#endif /* SUMMA_HTTP_TLS_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_TLS_IMPLEMENTATION */
