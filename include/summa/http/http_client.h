#ifndef SUMMA_HTTP_CLIENT_H
#define SUMMA_HTTP_CLIENT_H

/*
 * summa/http/http_client.h — Zero-dependency C23 HTTP/1.1 client with one-shot
 *                            blocking & worker-pool threaded callback modes,
 *                            RFC 3986 URL parser, pluggable transport, keep-alive
 *                            pooling, cookie jar, JSON/form/multipart shortcuts,
 *                            streaming I/O, SSE client, and RFC 6455 WebSocket client.
 * Single-file STB-style C23 library. Zero external dependencies (C23 + POSIX).
 *
 * Define SUMMA_HTTP_CLIENT_IMPLEMENTATION in exactly one translation unit before
 * including this header.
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
#include <stdio.h>
#include <summa/deflate/deflate.h>
#include <summa/http/http.h>
#include <summa/http/http_form.h>
#include <summa/http/http_headers.h>
#include <summa/http/http_json.h>
#include <summa/http/http_sse.h>
#include <summa/http/http_ws.h>
#include <sys/types.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS 5000
#define SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS 10000
#define SUMMA_HTTP_CLIENT_DEFAULT_EXPECT_100_TIMEOUT_MS 1000
#define SUMMA_HTTP_CLIENT_DEFAULT_MAX_REDIRECTS 10
#define SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_HEADER_BYTES 65536u
#define SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_BODY_BYTES (64u * 1024u * 1024u)
#define SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_PER_HOST 8u
#define SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_TOTAL 64u
#define SUMMA_HTTP_CLIENT_DEFAULT_IDLE_TIMEOUT_MS 30000
#define SUMMA_HTTP_CLIENT_DEFAULT_SSE_RETRY_MS 3000

#define SUMMA_HTTP_TRANSPORT_POLL_READ 1
#define SUMMA_HTTP_TRANSPORT_POLL_WRITE 2

/* ── Error Codes ──────────────────────────────────────────────────────────── */

typedef enum SummaHttpClientError {
    SUMMA_HTTP_CLIENT_OK = 0,
    SUMMA_HTTP_CLIENT_ERR_INVALID_ARG,
    SUMMA_HTTP_CLIENT_ERR_INVALID_URL,
    SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME,
    SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE,
    SUMMA_HTTP_CLIENT_ERR_DNS,
    SUMMA_HTTP_CLIENT_ERR_CONNECT,
    SUMMA_HTTP_CLIENT_ERR_TIMEOUT,
    SUMMA_HTTP_CLIENT_ERR_IO,
    SUMMA_HTTP_CLIENT_ERR_PROTOCOL,
    SUMMA_HTTP_CLIENT_ERR_TOO_MANY_REDIRECTS,
    SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE,
    SUMMA_HTTP_CLIENT_ERR_ABORTED,
    SUMMA_HTTP_CLIENT_ERR_CANCELLED,
    SUMMA_HTTP_CLIENT_ERR_WS_HANDSHAKE,
    SUMMA_HTTP_CLIENT_ERR_WS_PROTOCOL,
    SUMMA_HTTP_CLIENT_ERR_JSON,
    SUMMA_HTTP_CLIENT_ERR_DECOMPRESS,
    SUMMA_HTTP_CLIENT_ERR_MEM,
} SummaHttpClientError;

/* ── RFC 3986 URL Types ───────────────────────────────────────────────────── */

typedef struct SummaHttpUrl {
    char*    scheme;            /* lowercased scheme (e.g. "http", "ws") */
    char*    userinfo;          /* nullable raw "user:pass" or "user" before '@' */
    char*    host;              /* unbracketed host (e.g. "127.0.0.1", "example.com", "::1") */
    bool     is_ipv6;           /* true iff host was a bracketed IPv6 literal */
    uint16_t port;              /* explicit or scheme default port */
    bool     has_explicit_port; /* true iff ":port" appeared in authority */
    char*    path;              /* normalized non-empty path starting with '/' */
    char*    query;             /* nullable query string (without '?') */
    char*    target;            /* HTTP request-target: "/path" or "/path?query" */
} SummaHttpUrl;

/* ── Pluggable Transport Types ────────────────────────────────────────────── */

typedef struct SummaHttpTransport SummaHttpTransport;

typedef struct SummaHttpTransportVtable {
    /* Returns >0 bytes read, 0 on clean EOF, -1 on I/O error, -2 on timeout, -3 on cancelled. */
    ssize_t (*read)(SummaHttpTransport* t, void* dst, size_t cap, int timeout_ms, const atomic_bool* cancel);
    /* Returns >0 bytes written, -1 on I/O error, -2 on timeout, -3 on cancelled. */
    ssize_t (*write)(SummaHttpTransport* t, const void* src, size_t len, int timeout_ms, const atomic_bool* cancel);
    /* Waits for SUMMA_HTTP_TRANSPORT_POLL_READ / _WRITE. Returns >0 ready, 0 timeout, -1 error, -3 cancelled. */
    int (*poll_wait)(SummaHttpTransport* t, int events, int timeout_ms, const atomic_bool* cancel);
    /* Closes underlying socket/session and releases transport-owned userdata. */
    void (*close)(SummaHttpTransport* t);
} SummaHttpTransportVtable;

struct SummaHttpTransport {
    const SummaHttpTransportVtable* vtable;
    void*                           userdata;
    int                             fd;
};

/* Custom dialer hook (e.g. future zero-dep summa/tls or mock transports). */
typedef SummaHttpClientError (*SummaHttpDialFn)(const SummaHttpUrl* url,
                                                int                 connect_timeout_ms,
                                                const atomic_bool*  cancel,
                                                void*               dial_ctx,
                                                SummaHttpTransport* out_transport);

/* ── Request, Callbacks, & Response Types ─────────────────────────────────── */

typedef struct SummaHttpClientResponse {
    int                  status;
    char*                reason;
    char*                version;
    SummaHttpHeader*     headers;
    size_t               header_count;
    char*                body;
    size_t               body_len;
    char*                effective_url;
    int                  redirect_count;
    SummaHttpClientError error_code;
    char                 error_message[256];
} SummaHttpClientResponse;

typedef struct SummaHttpClientCallbacks {
    void (*on_status)(int status, const char* reason, const char* version, void* ctx);
    void (*on_header)(const char* name, const char* value, void* ctx);
    /* Return false to abort transfer cleanly (SUMMA_HTTP_CLIENT_ERR_ABORTED). */
    bool (*on_body_chunk)(const char* data, size_t len, void* ctx);
    /* Streaming upload source: write up to cap bytes into dst, set *out_eof = true when finished.
     * Return >= 0 bytes produced, or < 0 to abort transfer cleanly. */
    ssize_t (*on_upload_read)(void* dst, size_t cap, bool* out_eof, void* ctx);
    /* dl_total / ul_total are -1 when total length is unknown (e.g. chunked). */
    void (*on_progress)(uint64_t dl_now, int64_t dl_total, uint64_t ul_now, int64_t ul_total, void* ctx);
    void (*on_complete)(const SummaHttpClientResponse* resp_meta, void* ctx);
    void (*on_error)(SummaHttpClientError err, const char* msg, void* ctx);
} SummaHttpClientCallbacks;

typedef struct SummaHttpClientRequest {
    const char*            method;      /* e.g. "GET", "POST", "QUERY"; nullptr => method_kind or "GET" */
    SummaHttpMethod        method_kind; /* optional enum when method is nullptr */
    const char*            url;
    const SummaHttpHeader* headers;
    size_t                 header_count;
    const char*            body;
    size_t                 body_len;
    bool                   chunked_upload;            /* force Transfer-Encoding: chunked request body */
    int64_t                upload_content_length;     /* >= 0 for fixed streaming upload, < 0 for chunked */
    bool                   expect_100_continue;       /* send Expect: 100-continue and await 100 before body */
    int                    expect_100_timeout_ms;     /* 0 => default (1000 ms) */
    int                    connect_timeout_ms;        /* 0 => default (5000 ms) */
    int                    read_timeout_ms;           /* 0 => default (10000 ms) */
    int                    total_timeout_ms;          /* 0 => unlimited */
    int                    max_redirects;             /* 0 => default (10); < 0 => disable redirects */
    bool                   disable_redirects;         /* explicit toggle to disable redirects */
    size_t                 max_response_header_bytes; /* 0 => default (65536) */
    size_t                 max_response_body_bytes;   /* 0 => default (64 MiB); ignored when streaming */
    bool                   buffer_body_with_callback; /* false => O(buffer) RAM when on_body_chunk is set */
    bool                   disable_auto_decompress;   /* false => auto Accept-Encoding & Content-Encoding decode */
    const atomic_bool*     cancel;                    /* optional cooperative cancellation flag */
    SummaHttpDialFn        dial_fn;                   /* optional custom dialer */
    void*                  dial_ctx;
} SummaHttpClientRequest;

/* ── Cookie Jar & Pooled Threaded Client Types ────────────────────────────── */

typedef struct SummaHttpCookieJar           SummaHttpCookieJar;
typedef struct SummaHttpClient              SummaHttpClient;
typedef struct SummaHttpClientRequestHandle SummaHttpClientRequestHandle;

typedef struct SummaHttpClientConfig {
    uint32_t        thread_count;            /* 0 => default (4) */
    size_t          queue_capacity;          /* 0 => unbounded */
    size_t          max_idle_per_host;       /* 0 => default (8) */
    size_t          max_idle_total;          /* 0 => default (64) */
    int             idle_timeout_ms;         /* 0 => default (30000 ms) */
    int             connect_timeout_ms;      /* 0 => default (5000 ms) */
    int             read_timeout_ms;         /* 0 => default (10000 ms) */
    int             total_timeout_ms;        /* 0 => unlimited */
    int             max_redirects;           /* 0 => default (10) */
    bool            enable_cookies;          /* true => creates thread-safe cookie jar */
    bool            disable_keepalive;       /* false => keep-alive connection pooling enabled */
    bool            disable_auto_decompress; /* false => auto Accept-Encoding & Content-Encoding decode */
    SummaHttpDialFn dial_fn;                 /* optional custom dialer */
    void*           dial_ctx;
} SummaHttpClientConfig;

typedef struct SummaHttpClientStats {
    uint64_t active;
    uint64_t pooled_conns;
    uint64_t completed;
    uint64_t failed;
    uint64_t bytes_rx;
    uint64_t bytes_tx;
} SummaHttpClientStats;

/* ── SSE Client Types ─────────────────────────────────────────────────────── */

typedef struct SummaHttpClientSseConfig {
    const char*            url;
    const SummaHttpHeader* headers;
    size_t                 header_count;
    const char*            last_event_id;      /* optional initial Last-Event-ID */
    int                    connect_timeout_ms; /* 0 => default (5000 ms) */
    int                    read_timeout_ms;    /* 0 => wait indefinitely (checking cancel) */
    int                    max_reconnects;     /* 0 => no reconnect, > 0 => up to N, < 0 => unlimited */
    int64_t                default_retry_ms;   /* 0 => default (3000 ms) */
    const atomic_bool*     cancel;
    SummaHttpDialFn        dial_fn;
    void*                  dial_ctx;
    /* Return false from on_event to stop the SSE subscription cleanly. */
    bool (*on_event)(const SummaHttpSseEvent* event, void* userdata);
    void (*on_comment)(const char* comment, size_t len, void* userdata);
    void (*on_open)(int status, const SummaHttpHeader* headers, size_t header_count, void* userdata);
    void* userdata;
} SummaHttpClientSseConfig;

/* ── WebSocket Client Types ───────────────────────────────────────────────── */

typedef struct SummaHttpClientWs SummaHttpClientWs;

typedef struct SummaHttpClientWsConfig {
    const char*            url; /* ws:// or http:// */
    const SummaHttpHeader* headers;
    size_t                 header_count;
    const char* const*     protocols;
    size_t                 protocol_count;
    int                    connect_timeout_ms; /* 0 => default (5000 ms) */
    int                    read_timeout_ms;    /* 0 => default (10000 ms) */
    size_t                 max_frame_bytes;    /* 0 => SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES */
    size_t                 max_message_bytes;  /* 0 => SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES */
    bool                   disable_auto_pong;  /* false => automatically reply PONG to incoming PING */
    const atomic_bool*     cancel;
    SummaHttpDialFn        dial_fn;
    void*                  dial_ctx;
} SummaHttpClientWsConfig;

typedef struct SummaHttpClientWsMessage {
    SummaHttpWsEventKind kind;
    uint8_t*             data; /* heap-allocated, NUL-terminated */
    size_t               len;
    uint16_t             close_code;
} SummaHttpClientWsMessage;

typedef struct SummaHttpClientWsCallbacks {
    void (*on_message)(SummaHttpClientWs* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* ctx);
    void (*on_ping)(SummaHttpClientWs* ws, const uint8_t* data, size_t len, void* ctx);
    void (*on_pong)(SummaHttpClientWs* ws, const uint8_t* data, size_t len, void* ctx);
    void (*on_close)(SummaHttpClientWs* ws, uint16_t code, const char* reason, size_t reason_len, void* ctx);
    void* ctx;
} SummaHttpClientWsCallbacks;

/* ── API: Error & URL Helpers ─────────────────────────────────────────────── */

const char* summa_http_client_error_name(SummaHttpClientError err);

bool  summa_http_url_parse(const char* raw, SummaHttpUrl* out);
void  summa_http_url_free(SummaHttpUrl* url);
bool  summa_http_url_resolve(const SummaHttpUrl* base, const char* location, SummaHttpUrl* out);
char* summa_http_url_format(const SummaHttpUrl* url);
char* summa_http_url_host_header(const SummaHttpUrl* url);
char* summa_http_url_origin_key(const SummaHttpUrl* url);

/* ── API: Transport Helpers ───────────────────────────────────────────────── */

SummaHttpClientError summa_http_transport_dial_tcp(const SummaHttpUrl* url,
                                                   int                 connect_timeout_ms,
                                                   const atomic_bool*  cancel,
                                                   void*               dial_ctx,
                                                   SummaHttpTransport* out_transport);
bool                 summa_http_transport_is_alive(const SummaHttpTransport* t);
void                 summa_http_transport_close(SummaHttpTransport* t);

/* ── API: Request / Response Helpers ──────────────────────────────────────── */

SummaHttpClientRequest summa_http_client_request_default(void);
void                   summa_http_client_response_init(SummaHttpClientResponse* resp);
void                   summa_http_client_response_free(SummaHttpClientResponse* resp);
const char*            summa_http_client_response_header(const SummaHttpClientResponse* resp, const char* name);
size_t                 summa_http_client_response_header_all(const SummaHttpClientResponse* resp,
                                                             const char*                    name,
                                                             const char**                   out_vals,
                                                             size_t                         cap);
SummaHttpClientError   summa_http_client_response_parse_json(const SummaHttpClientResponse* resp,
                                                             const SummaJsonParseOptions*   opts,
                                                             SummaJsonResult*               out);

/* ── API: One-Shot Single-Threaded Blocking Client (0 background threads) ─── */

SummaHttpClientError summa_http_client_perform(const SummaHttpClientRequest*   req,
                                               const SummaHttpClientCallbacks* cbs,
                                               void*                           userdata,
                                               SummaHttpClientResponse*        out_resp);

SummaHttpClientError summa_http_client_get(const char*              url,
                                           const SummaHttpHeader*   headers,
                                           size_t                   header_count,
                                           SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_head(const char*              url,
                                            const SummaHttpHeader*   headers,
                                            size_t                   header_count,
                                            SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_post(const char*              url,
                                            const char*              content_type,
                                            const char*              body,
                                            size_t                   body_len,
                                            const SummaHttpHeader*   headers,
                                            size_t                   header_count,
                                            SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_put(const char*              url,
                                           const char*              content_type,
                                           const char*              body,
                                           size_t                   body_len,
                                           const SummaHttpHeader*   headers,
                                           size_t                   header_count,
                                           SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_delete(const char*              url,
                                              const SummaHttpHeader*   headers,
                                              size_t                   header_count,
                                              SummaHttpClientResponse* out_resp);

/* Enforces non-empty Content-Type per RFC 10008 §2. */
SummaHttpClientError summa_http_client_query(const char*              url,
                                             const char*              content_type,
                                             const char*              body,
                                             size_t                   body_len,
                                             const SummaHttpHeader*   headers,
                                             size_t                   header_count,
                                             SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_post_json(const char*              url,
                                                 const SummaJsonValue*    json_body,
                                                 const SummaHttpHeader*   headers,
                                                 size_t                   header_count,
                                                 SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_query_json(const char*              url,
                                                  const SummaJsonValue*    json_body,
                                                  const SummaHttpHeader*   headers,
                                                  size_t                   header_count,
                                                  SummaHttpClientResponse* out_resp);

SummaHttpClientError summa_http_client_post_form(const char*               url,
                                                 const SummaHttpFormField* fields,
                                                 size_t                    field_count,
                                                 const SummaHttpHeader*    headers,
                                                 size_t                    header_count,
                                                 SummaHttpClientResponse*  out_resp);

SummaHttpClientError summa_http_client_post_multipart(const char*                   url,
                                                      const SummaHttpMultipartPart* parts,
                                                      size_t                        part_count,
                                                      const SummaHttpHeader*        headers,
                                                      size_t                        header_count,
                                                      SummaHttpClientResponse*      out_resp);

SummaHttpClientError summa_http_client_download_file(const char*              url,
                                                     FILE*                    out_file,
                                                     const SummaHttpHeader*   headers,
                                                     size_t                   header_count,
                                                     SummaHttpClientResponse* out_resp);

/* ── API: Thread-Safe Cookie Jar ──────────────────────────────────────────── */

SummaHttpCookieJar* summa_http_cookie_jar_create(void);
void                summa_http_cookie_jar_destroy(SummaHttpCookieJar* jar);
bool                summa_http_cookie_jar_set(SummaHttpCookieJar*           jar,
                                              const char*                   domain,
                                              const char*                   path,
                                              const char*                   name,
                                              const char*                   value,
                                              const SummaHttpSetCookieOpts* opts);
bool  summa_http_cookie_jar_ingest_header(SummaHttpCookieJar* jar, const SummaHttpUrl* origin, const char* set_cookie);
char* summa_http_cookie_jar_build_header(SummaHttpCookieJar* jar, const SummaHttpUrl* url);
size_t summa_http_cookie_jar_count(SummaHttpCookieJar* jar);
void   summa_http_cookie_jar_clear(SummaHttpCookieJar* jar);

/* ── API: Threaded Callback-Driven Pool Client ────────────────────────────── */

SummaHttpClientConfig         summa_http_client_config_default(void);
SummaHttpClient*              summa_http_client_create(const SummaHttpClientConfig* cfg);
void                          summa_http_client_destroy(SummaHttpClient* client);
SummaHttpClientRequestHandle* summa_http_client_submit(SummaHttpClient*                client,
                                                       const SummaHttpClientRequest*   req,
                                                       const SummaHttpClientCallbacks* cbs,
                                                       void*                           userdata);
SummaHttpClientError summa_http_client_wait(SummaHttpClientRequestHandle* handle, SummaHttpClientResponse* out_resp);
/* True once summa_http_client_wait would return without blocking. */
bool                 summa_http_client_done(SummaHttpClientRequestHandle* handle);
bool                 summa_http_client_cancel(SummaHttpClientRequestHandle* handle);
void                 summa_http_client_handle_destroy(SummaHttpClientRequestHandle* handle);
void                 summa_http_client_wait_all(SummaHttpClient* client);
SummaHttpClientStats summa_http_client_stats(SummaHttpClient* client);
SummaHttpCookieJar*  summa_http_client_cookie_jar(SummaHttpClient* client);
SummaHttpClientError summa_http_client_perform_pooled(SummaHttpClient*                client,
                                                      const SummaHttpClientRequest*   req,
                                                      const SummaHttpClientCallbacks* cbs,
                                                      void*                           userdata,
                                                      SummaHttpClientResponse*        out_resp);

/* ── API: SSE Client ──────────────────────────────────────────────────────── */

SummaHttpClientError summa_http_client_sse_connect(const SummaHttpClientSseConfig* cfg);

/* ── API: WebSocket Client ────────────────────────────────────────────────── */

SummaHttpClientWsConfig summa_http_client_ws_config_default(void);
SummaHttpClientError    summa_http_client_ws_connect(const SummaHttpClientWsConfig* cfg, SummaHttpClientWs** out_ws);
const char*             summa_http_client_ws_protocol(const SummaHttpClientWs* ws);
bool                    summa_http_client_ws_is_open(const SummaHttpClientWs* ws);
bool                    summa_http_client_ws_send_frame(
    SummaHttpClientWs* ws, bool fin, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len);
bool summa_http_client_ws_send_text(SummaHttpClientWs* ws, const char* text, size_t len);
bool summa_http_client_ws_send_binary(SummaHttpClientWs* ws, const uint8_t* data, size_t len);
bool summa_http_client_ws_send_ping(SummaHttpClientWs* ws, const uint8_t* data, size_t len);
bool summa_http_client_ws_send_pong(SummaHttpClientWs* ws, const uint8_t* data, size_t len);
bool summa_http_client_ws_close(SummaHttpClientWs* ws, uint16_t code, const char* reason);
SummaHttpClientError
summa_http_client_ws_recv(SummaHttpClientWs* ws, int timeout_ms, SummaHttpClientWsMessage* out_msg);
void summa_http_client_ws_message_free(SummaHttpClientWsMessage* msg);
SummaHttpClientError
summa_http_client_ws_run(SummaHttpClientWs* ws, const SummaHttpClientWsCallbacks* cbs, const atomic_bool* cancel);
void summa_http_client_ws_destroy(SummaHttpClientWs* ws);

#endif /* SUMMA_HTTP_CLIENT_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_CLIENT_IMPLEMENTATION
#ifndef SUMMA_HTTP_CLIENT_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION_ONCE

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ── Internal Synchronization & Time Helpers ──────────────────────────────── */

inline static void summa_http_cli__mu_init(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_init(mu, mtx_plain);
#else
    pthread_mutex_init(mu, nullptr);
#endif
}

inline static void summa_http_cli__mu_destroy(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_destroy(mu);
#else
    pthread_mutex_destroy(mu);
#endif
}

inline static void summa_http_cli__mu_lock(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_lock(mu);
#else
    pthread_mutex_lock(mu);
#endif
}

inline static void summa_http_cli__mu_unlock(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_unlock(mu);
#else
    pthread_mutex_unlock(mu);
#endif
}

inline static void summa_http_cli__cv_init(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_init(cv);
#else
    pthread_cond_init(cv, nullptr);
#endif
}

inline static void summa_http_cli__cv_destroy(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_destroy(cv);
#else
    pthread_cond_destroy(cv);
#endif
}

inline static void summa_http_cli__cv_wait(summa_wp_cond_t* cv, summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    cnd_wait(cv, mu);
#else
    pthread_cond_wait(cv, mu);
#endif
}

inline static void summa_http_cli__cv_broadcast(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_broadcast(cv);
#else
    pthread_cond_broadcast(cv);
#endif
}

static uint64_t summa_http_cli__now_ms(void) {
    struct timespec ts = {0};
#ifdef CLOCK_MONOTONIC
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void summa_http_cli__sleep_ms(int ms) {
    if (ms <= 0)
        return;
    struct timespec ts = {
        .tv_sec  = ms / 1000,
        .tv_nsec = (long)(ms % 1000) * 1000000L,
    };
    (void)nanosleep(&ts, nullptr);
}

static bool summa_http_cli__is_cancelled(const atomic_bool* cancel) {
    return cancel != nullptr && atomic_load(cancel);
}

/* ── Internal String & Buffer Helpers ─────────────────────────────────────── */

static char* summa_http_cli__strdup_n(const char* s, size_t n) {
    if (n == SIZE_MAX)
        return nullptr;
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_http_cli__strdup(const char* s) {
    return s ? summa_http_cli__strdup_n(s, strlen(s)) : nullptr;
}

static char* summa_http_cli__strdup_lower_n(const char* s, size_t n) {
    if (n == SIZE_MAX)
        return nullptr;
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    for (size_t i = 0u; i < n; ++i)
        p[i] = (char)tolower((unsigned char)s[i]);
    p[n] = '\0';
    return p;
}

static bool summa_http_cli__eq_ci(const char* a, const char* b) {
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

static bool summa_http_cli__slice_eq_ci(const char* a, size_t alen, const char* b) {
    if (!a || !b)
        return false;
    size_t blen = strlen(b);
    if (alen != blen)
        return false;
    for (size_t i = 0u; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static bool summa_http_cli__csv_has_token_ci(const char* val, const char* token) {
    if (!val || !token)
        return false;
    const char* p = val;
    while (*p != '\0') {
        const char* start = p;
        while (*p != '\0' && *p != ',')
            ++p;
        const char* end = p;
        while (start < end && (*start == ' ' || *start == '\t'))
            ++start;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
            --end;
        if (end > start && summa_http_cli__slice_eq_ci(start, (size_t)(end - start), token))
            return true;
        if (*p == ',')
            ++p;
    }
    return false;
}

static bool summa_http_cli__is_blank(const char* s) {
    if (!s)
        return true;
    while (*s == ' ' || *s == '\t')
        ++s;
    return *s == '\0';
}

typedef struct SummaHttpCliBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpCliBuf;

static bool summa_http_cli__buf_reserve(SummaHttpCliBuf* b, size_t add) {
    if (add > SIZE_MAX - b->len - 1u)
        return false;
    size_t need = b->len + add + 1u;
    if (need <= b->cap)
        return true;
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
    return true;
}

static bool summa_http_cli__buf_append_n(SummaHttpCliBuf* b, const char* s, size_t n) {
    if (!summa_http_cli__buf_reserve(b, n))
        return false;
    if (n > 0u && s)
        memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_http_cli__buf_append(SummaHttpCliBuf* b, const char* s) {
    return summa_http_cli__buf_append_n(b, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_http_cli__buf_append_sanitized(SummaHttpCliBuf* b, const char* s) {
    if (!s)
        return true;
    size_t n = strlen(s);
    if (!summa_http_cli__buf_reserve(b, n))
        return false;
    for (size_t i = 0u; i < n; ++i) {
        char c            = s[i];
        b->data[b->len++] = (c == '\r' || c == '\n' || c == '\0') ? ' ' : c;
    }
    b->data[b->len] = '\0';
    return true;
}

static void summa_http_cli__buf_free(SummaHttpCliBuf* b) {
    free(b->data);
    memset(b, 0, sizeof(*b));
}

static void summa_http_cli__set_resp_err(SummaHttpClientResponse* resp, SummaHttpClientError err, const char* msg) {
    if (!resp)
        return;
    resp->error_code = err;
    snprintf(resp->error_message,
             sizeof(resp->error_message),
             "%.255s",
             (msg && *msg) ? msg : summa_http_client_error_name(err));
}

const char* summa_http_client_error_name(SummaHttpClientError err) {
    switch (err) {
    case SUMMA_HTTP_CLIENT_OK:
        return "ok";
    case SUMMA_HTTP_CLIENT_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_HTTP_CLIENT_ERR_INVALID_URL:
        return "invalid URL";
    case SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME:
        return "unsupported URL scheme";
    case SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE:
        return "QUERY request requires a non-empty Content-Type header (RFC 10008)";
    case SUMMA_HTTP_CLIENT_ERR_DNS:
        return "DNS resolution failed";
    case SUMMA_HTTP_CLIENT_ERR_CONNECT:
        return "TCP connection failed";
    case SUMMA_HTTP_CLIENT_ERR_TIMEOUT:
        return "request timed out";
    case SUMMA_HTTP_CLIENT_ERR_IO:
        return "socket I/O error";
    case SUMMA_HTTP_CLIENT_ERR_PROTOCOL:
        return "HTTP protocol error";
    case SUMMA_HTTP_CLIENT_ERR_TOO_MANY_REDIRECTS:
        return "too many redirects";
    case SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE:
        return "response exceeded size limit";
    case SUMMA_HTTP_CLIENT_ERR_ABORTED:
        return "transfer aborted by callback";
    case SUMMA_HTTP_CLIENT_ERR_CANCELLED:
        return "request cancelled";
    case SUMMA_HTTP_CLIENT_ERR_WS_HANDSHAKE:
        return "WebSocket handshake failed";
    case SUMMA_HTTP_CLIENT_ERR_WS_PROTOCOL:
        return "WebSocket protocol error";
    case SUMMA_HTTP_CLIENT_ERR_JSON:
        return "JSON encode/decode error";
    case SUMMA_HTTP_CLIENT_ERR_DECOMPRESS:
        return "content decompression failed";
    case SUMMA_HTTP_CLIENT_ERR_MEM:
        return "out of memory";
    default:
        return "unknown HTTP client error";
    }
}

/* ── RFC 3986 URL Parser & Resolver ───────────────────────────────────────── */

static uint16_t summa_http_cli__default_port_for_scheme(const char* scheme) {
    if (!scheme)
        return 0u;
    if (strcmp(scheme, "http") == 0 || strcmp(scheme, "ws") == 0)
        return 80u;
    if (strcmp(scheme, "https") == 0 || strcmp(scheme, "wss") == 0)
        return 443u;
    return 0u;
}

static bool summa_http_cli__parse_port(const char* s, size_t len, uint16_t* out_port) {
    if (!s || len == 0u || len > 5u)
        return false;
    uint32_t v = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (!isdigit((unsigned char)s[i]))
            return false;
        v = v * 10u + (uint32_t)(s[i] - '0');
        if (v > 65535u)
            return false;
    }
    if (v == 0u)
        return false;
    *out_port = (uint16_t)v;
    return true;
}

static char* summa_http_cli__normalize_path(const char* raw_path, size_t raw_len) {
    if (!raw_path || raw_len == 0u)
        return summa_http_cli__strdup("/");

    /* Split segments and apply RFC 3986 §5.2.4 remove_dot_segments. */
    bool trailing_slash = (raw_path[raw_len - 1u] == '/');
    if (raw_len >= 2u && raw_path[raw_len - 2u] == '/' && raw_path[raw_len - 1u] == '.')
        trailing_slash = true;
    if (raw_len >= 3u && raw_path[raw_len - 3u] == '/' && raw_path[raw_len - 2u] == '.' &&
        raw_path[raw_len - 1u] == '.')
        trailing_slash = true;

    typedef struct {
        const char* p;
        size_t      n;
    } Seg;

    size_t seg_cap   = 16u;
    size_t seg_count = 0u;
    Seg*   segs      = malloc(seg_cap * sizeof(*segs));
    if (!segs)
        return nullptr;

    size_t i = 0u;
    while (i < raw_len) {
        while (i < raw_len && raw_path[i] == '/')
            ++i;
        if (i >= raw_len)
            break;
        size_t start = i;
        while (i < raw_len && raw_path[i] != '/')
            ++i;
        size_t slen = i - start;
        if (slen == 1u && raw_path[start] == '.') {
            continue;
        }
        if (slen == 2u && raw_path[start] == '.' && raw_path[start + 1u] == '.') {
            if (seg_count > 0u)
                seg_count--;
            continue;
        }
        if (seg_count == seg_cap) {
            size_t ncap = seg_cap * 2u;
            Seg*   ns   = realloc(segs, ncap * sizeof(*ns));
            if (!ns) {
                free(segs);
                return nullptr;
            }
            segs    = ns;
            seg_cap = ncap;
        }
        segs[seg_count].p = raw_path + start;
        segs[seg_count].n = slen;
        seg_count++;
    }

    SummaHttpCliBuf sb = {0};
    if (seg_count == 0u) {
        free(segs);
        summa_http_cli__buf_free(&sb);
        return summa_http_cli__strdup("/");
    }
    for (size_t k = 0u; k < seg_count; ++k) {
        if (!summa_http_cli__buf_append_n(&sb, "/", 1u) || !summa_http_cli__buf_append_n(&sb, segs[k].p, segs[k].n)) {
            free(segs);
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
    }
    if (trailing_slash && !summa_http_cli__buf_append_n(&sb, "/", 1u)) {
        free(segs);
        summa_http_cli__buf_free(&sb);
        return nullptr;
    }
    free(segs);
    return sb.data;
}

static bool summa_http_cli__build_url_target(SummaHttpUrl* u) {
    if (!u || !u->path)
        return false;
    if (!u->query) {
        u->target = summa_http_cli__strdup(u->path);
        return u->target != nullptr;
    }
    size_t plen = strlen(u->path);
    size_t qlen = strlen(u->query);
    char*  t    = malloc(plen + 1u + qlen + 1u);
    if (!t)
        return false;
    memcpy(t, u->path, plen);
    t[plen] = '?';
    memcpy(t + plen + 1u, u->query, qlen);
    t[plen + 1u + qlen] = '\0';
    u->target           = t;
    return true;
}

void summa_http_url_free(SummaHttpUrl* url) {
    if (!url)
        return;
    free(url->scheme);
    free(url->userinfo);
    free(url->host);
    free(url->path);
    free(url->query);
    free(url->target);
    memset(url, 0, sizeof(*url));
}

bool summa_http_url_parse(const char* raw, SummaHttpUrl* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!raw || !*raw)
        return false;

    /* Reject ASCII control characters and spaces anywhere in raw URL. */
    size_t total_len = strlen(raw);
    for (size_t i = 0u; i < total_len; ++i) {
        unsigned char c = (unsigned char)raw[i];
        if (c <= 0x20u || c == 0x7Fu)
            return false;
    }

    /* Strip #fragment first. */
    const char* hash = memchr(raw, '#', total_len);
    const char* end  = hash ? hash : (raw + total_len);

    /* Scheme: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) followed by "://" */
    const char* sep = nullptr;
    for (const char* p = raw; p + 2 < end; ++p) {
        if (p[0] == ':' && p[1] == '/' && p[2] == '/') {
            sep = p;
            break;
        }
    }
    if (!sep || sep == raw)
        return false;
    if (!isalpha((unsigned char)raw[0]))
        return false;
    for (const char* p = raw + 1; p < sep; ++p) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '+' || c == '-' || c == '.'))
            return false;
    }

    out->scheme = summa_http_cli__strdup_lower_n(raw, (size_t)(sep - raw));
    if (!out->scheme)
        goto fail;

    const char* auth_start = sep + 3;
    const char* auth_end   = auth_start;
    while (auth_end < end && *auth_end != '/' && *auth_end != '?')
        ++auth_end;
    if (auth_end == auth_start)
        goto fail;

    /* Optional userinfo@ */
    const char* host_start = auth_start;
    const char* at         = nullptr;
    for (const char* p = auth_start; p < auth_end; ++p) {
        if (*p == '@')
            at = p; /* last '@' before '/' or '?' per RFC 3986 */
    }
    if (at) {
        out->userinfo = summa_http_cli__strdup_n(auth_start, (size_t)(at - auth_start));
        if (!out->userinfo)
            goto fail;
        host_start = at + 1;
    }
    if (host_start >= auth_end)
        goto fail;

    /* Host & optional port */
    if (*host_start == '[') {
        const char* rb = memchr(host_start + 1, ']', (size_t)(auth_end - (host_start + 1)));
        if (!rb || rb == host_start + 1)
            goto fail;
        out->host    = summa_http_cli__strdup_n(host_start + 1, (size_t)(rb - (host_start + 1)));
        out->is_ipv6 = true;
        if (!out->host)
            goto fail;
        const char* after = rb + 1;
        if (after < auth_end) {
            if (*after != ':')
                goto fail;
            if (!summa_http_cli__parse_port(after + 1, (size_t)(auth_end - (after + 1)), &out->port))
                goto fail;
            out->has_explicit_port = true;
        } else {
            out->port = summa_http_cli__default_port_for_scheme(out->scheme);
        }
    } else {
        const char* colon = memchr(host_start, ':', (size_t)(auth_end - host_start));
        if (colon) {
            if (colon == host_start)
                goto fail;
            /* Reject multiple colons without brackets (unbracketed IPv6). */
            if (memchr(colon + 1, ':', (size_t)(auth_end - (colon + 1))) != nullptr)
                goto fail;
            out->host = summa_http_cli__strdup_n(host_start, (size_t)(colon - host_start));
            if (!out->host)
                goto fail;
            if (!summa_http_cli__parse_port(colon + 1, (size_t)(auth_end - (colon + 1)), &out->port))
                goto fail;
            out->has_explicit_port = true;
        } else {
            out->host = summa_http_cli__strdup_n(host_start, (size_t)(auth_end - host_start));
            if (!out->host)
                goto fail;
            out->port = summa_http_cli__default_port_for_scheme(out->scheme);
        }
    }

    /* Path & optional query */
    const char* pq = auth_end;
    const char* q  = memchr(pq, '?', (size_t)(end - pq));
    if (q) {
        out->path  = summa_http_cli__normalize_path(pq, (size_t)(q - pq));
        out->query = summa_http_cli__strdup_n(q + 1, (size_t)(end - (q + 1)));
        if (!out->path || !out->query)
            goto fail;
    } else {
        out->path  = summa_http_cli__normalize_path(pq, (size_t)(end - pq));
        out->query = nullptr;
        if (!out->path)
            goto fail;
    }

    if (!summa_http_cli__build_url_target(out))
        goto fail;
    return true;

fail:
    summa_http_url_free(out);
    return false;
}

bool summa_http_url_resolve(const SummaHttpUrl* base, const char* location, SummaHttpUrl* out) {
    if (!base || !location || !*location || !out)
        return false;
    memset(out, 0, sizeof(*out));

    /* Trim leading/trailing OWS on Location header value. */
    const char* s = location;
    while (*s == ' ' || *s == '\t')
        ++s;
    size_t len = strlen(s);
    while (len > 0u && (s[len - 1u] == ' ' || s[len - 1u] == '\t'))
        --len;
    if (len == 0u)
        return false;

    /* Strip fragment */
    const char* hash = memchr(s, '#', len);
    if (hash)
        len = (size_t)(hash - s);
    if (len == 0u) {
        /* Fragment-only reference resolves to base URL itself. */
        char* fmt = summa_http_url_format(base);
        if (!fmt)
            return false;
        bool ok = summa_http_url_parse(fmt, out);
        free(fmt);
        return ok;
    }

    /* Check if absolute URL (has "scheme://"). */
    for (size_t i = 0u; i + 2u < len; ++i) {
        if (s[i] == ':' && s[i + 1u] == '/' && s[i + 2u] == '/') {
            char* tmp = summa_http_cli__strdup_n(s, len);
            if (!tmp)
                return false;
            bool ok = summa_http_url_parse(tmp, out);
            free(tmp);
            return ok;
        }
        if (s[i] == '/' || s[i] == '?')
            break;
    }

    /* Scheme-relative: "//host/path" */
    if (len >= 2u && s[0] == '/' && s[1] == '/') {
        SummaHttpCliBuf sb = {0};
        if (!summa_http_cli__buf_append(&sb, base->scheme) || !summa_http_cli__buf_append(&sb, ":") ||
            !summa_http_cli__buf_append_n(&sb, s, len)) {
            summa_http_cli__buf_free(&sb);
            return false;
        }
        bool ok = summa_http_url_parse(sb.data, out);
        summa_http_cli__buf_free(&sb);
        return ok;
    }

    /* Relative to base scheme + host + port */
    out->scheme            = summa_http_cli__strdup(base->scheme);
    out->host              = summa_http_cli__strdup(base->host);
    out->is_ipv6           = base->is_ipv6;
    out->port              = base->port;
    out->has_explicit_port = base->has_explicit_port;
    if (!out->scheme || !out->host) {
        summa_http_url_free(out);
        return false;
    }

    const char* q = memchr(s, '?', len);
    if (s[0] == '?') {
        out->path  = summa_http_cli__strdup(base->path ? base->path : "/");
        out->query = summa_http_cli__strdup_n(s + 1, len - 1u);
    } else if (s[0] == '/') {
        size_t plen = q ? (size_t)(q - s) : len;
        out->path   = summa_http_cli__normalize_path(s, plen);
        out->query  = q ? summa_http_cli__strdup_n(q + 1, len - plen - 1u) : nullptr;
    } else {
        /* Merge relative path with base directory. */
        const char* bp    = base->path ? base->path : "/";
        const char* slash = strrchr(bp, '/');
        size_t      dir_n = slash ? (size_t)((slash - bp) + 1) : 1u;
        size_t      rplen = q ? (size_t)(q - s) : len;

        SummaHttpCliBuf merged = {0};
        if (!summa_http_cli__buf_append_n(&merged, bp, dir_n) || !summa_http_cli__buf_append_n(&merged, s, rplen)) {
            summa_http_cli__buf_free(&merged);
            summa_http_url_free(out);
            return false;
        }
        out->path = summa_http_cli__normalize_path(merged.data, merged.len);
        summa_http_cli__buf_free(&merged);
        out->query = q ? summa_http_cli__strdup_n(q + 1, len - rplen - 1u) : nullptr;
    }

    if (!out->path || (q && !out->query) || !summa_http_cli__build_url_target(out)) {
        summa_http_url_free(out);
        return false;
    }
    return true;
}

char* summa_http_url_host_header(const SummaHttpUrl* url) {
    if (!url || !url->host)
        return nullptr;
    uint16_t        def_port  = summa_http_cli__default_port_for_scheme(url->scheme);
    bool            show_port = (url->port != 0u && url->port != def_port);
    SummaHttpCliBuf sb        = {0};
    if (url->is_ipv6) {
        if (!summa_http_cli__buf_append(&sb, "[") || !summa_http_cli__buf_append(&sb, url->host) ||
            !summa_http_cli__buf_append(&sb, "]")) {
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
    } else {
        if (!summa_http_cli__buf_append(&sb, url->host)) {
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
    }
    if (show_port) {
        char pbuf[16];
        snprintf(pbuf, sizeof(pbuf), ":%u", (unsigned)url->port);
        if (!summa_http_cli__buf_append(&sb, pbuf)) {
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
    }
    return sb.data;
}

char* summa_http_url_origin_key(const SummaHttpUrl* url) {
    if (!url || !url->scheme || !url->host)
        return nullptr;
    SummaHttpCliBuf sb = {0};
    if (!summa_http_cli__buf_append(&sb, url->scheme) || !summa_http_cli__buf_append(&sb, "://")) {
        summa_http_cli__buf_free(&sb);
        return nullptr;
    }
    if (url->is_ipv6) {
        if (!summa_http_cli__buf_append(&sb, "[") || !summa_http_cli__buf_append(&sb, url->host) ||
            !summa_http_cli__buf_append(&sb, "]")) {
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
    } else {
        char* lower_host = summa_http_cli__strdup_lower_n(url->host, strlen(url->host));
        if (!lower_host) {
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
        bool ok = summa_http_cli__buf_append(&sb, lower_host);
        free(lower_host);
        if (!ok) {
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
    }
    char pbuf[16];
    snprintf(pbuf, sizeof(pbuf), ":%u", (unsigned)url->port);
    if (!summa_http_cli__buf_append(&sb, pbuf)) {
        summa_http_cli__buf_free(&sb);
        return nullptr;
    }
    return sb.data;
}

char* summa_http_url_format(const SummaHttpUrl* url) {
    if (!url || !url->scheme || !url->host)
        return nullptr;
    char* host_hdr = summa_http_url_host_header(url);
    if (!host_hdr)
        return nullptr;
    SummaHttpCliBuf sb = {0};
    bool            ok = summa_http_cli__buf_append(&sb, url->scheme) && summa_http_cli__buf_append(&sb, "://") &&
                         summa_http_cli__buf_append(&sb, host_hdr) &&
                         summa_http_cli__buf_append(&sb, url->target ? url->target : "/");
    free(host_hdr);
    if (!ok) {
        summa_http_cli__buf_free(&sb);
        return nullptr;
    }
    return sb.data;
}

/* ── POSIX TCP Default Transport ──────────────────────────────────────────── */

static int
summa_http_cli__tcp_poll_wait(SummaHttpTransport* t, int events, int timeout_ms, const atomic_bool* cancel) {
    if (!t || t->fd < 0)
        return -1;
    short pe = 0;
    if (events & SUMMA_HTTP_TRANSPORT_POLL_READ)
        pe |= POLLIN;
    if (events & SUMMA_HTTP_TRANSPORT_POLL_WRITE)
        pe |= POLLOUT;

    uint64_t start   = summa_http_cli__now_ms();
    bool     bounded = (timeout_ms >= 0);

    for (;;) {
        if (summa_http_cli__is_cancelled(cancel))
            return -3;
        int wait_slice = 50;
        if (bounded) {
            uint64_t elapsed = summa_http_cli__now_ms() - start;
            if (elapsed >= (uint64_t)timeout_ms)
                return 0;
            uint64_t rem = (uint64_t)timeout_ms - elapsed;
            if (rem < (uint64_t)wait_slice)
                wait_slice = (int)rem;
        }
        struct pollfd pfd = {.fd = t->fd, .events = pe};
        int           pr  = poll(&pfd, 1u, wait_slice);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (pr == 0) {
            if (timeout_ms == 0)
                return 0;
            continue;
        }
        if (pfd.revents & POLLNVAL)
            return -1;
        return 1;
    }
}

static ssize_t
summa_http_cli__tcp_read(SummaHttpTransport* t, void* dst, size_t cap, int timeout_ms, const atomic_bool* cancel) {
    if (!t || t->fd < 0 || !dst || cap == 0u)
        return -1;
    uint64_t start   = summa_http_cli__now_ms();
    bool     bounded = (timeout_ms > 0);

    for (;;) {
        if (summa_http_cli__is_cancelled(cancel))
            return -3;
        ssize_t n = recv(t->fd, dst, cap, 0);
        if (n >= 0)
            return n;
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return -1;

        int rem_ms = -1;
        if (bounded) {
            uint64_t elapsed = summa_http_cli__now_ms() - start;
            if (elapsed >= (uint64_t)timeout_ms)
                return -2;
            uint64_t rem = (uint64_t)timeout_ms - elapsed;
            rem_ms       = (rem > (uint64_t)INT_MAX) ? INT_MAX : (int)rem;
        }
        int pr = summa_http_cli__tcp_poll_wait(t, SUMMA_HTTP_TRANSPORT_POLL_READ, rem_ms, cancel);
        if (pr == 0)
            return -2;
        if (pr == -3)
            return -3;
        if (pr < 0)
            return -1;
    }
}

static ssize_t summa_http_cli__tcp_write(
    SummaHttpTransport* t, const void* src, size_t len, int timeout_ms, const atomic_bool* cancel) {
    if (!t || t->fd < 0 || (!src && len > 0u))
        return -1;
    if (len == 0u)
        return 0;
    uint64_t start   = summa_http_cli__now_ms();
    bool     bounded = (timeout_ms > 0);

    for (;;) {
        if (summa_http_cli__is_cancelled(cancel))
            return -3;
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        ssize_t n = send(t->fd, src, len, flags);
        if (n >= 0)
            return n;
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return -1;

        int rem_ms = -1;
        if (bounded) {
            uint64_t elapsed = summa_http_cli__now_ms() - start;
            if (elapsed >= (uint64_t)timeout_ms)
                return -2;
            uint64_t rem = (uint64_t)timeout_ms - elapsed;
            rem_ms       = (rem > (uint64_t)INT_MAX) ? INT_MAX : (int)rem;
        }
        int pr = summa_http_cli__tcp_poll_wait(t, SUMMA_HTTP_TRANSPORT_POLL_WRITE, rem_ms, cancel);
        if (pr == 0)
            return -2;
        if (pr == -3)
            return -3;
        if (pr < 0)
            return -1;
    }
}

static void summa_http_cli__tcp_close(SummaHttpTransport* t) {
    if (!t)
        return;
    if (t->fd >= 0) {
        close(t->fd);
        t->fd = -1;
    }
}

static const SummaHttpTransportVtable SUMMA_HTTP_CLI__TCP_VTABLE = {
    .read      = summa_http_cli__tcp_read,
    .write     = summa_http_cli__tcp_write,
    .poll_wait = summa_http_cli__tcp_poll_wait,
    .close     = summa_http_cli__tcp_close,
};

SummaHttpClientError summa_http_transport_dial_tcp(const SummaHttpUrl* url,
                                                   int                 connect_timeout_ms,
                                                   const atomic_bool*  cancel,
                                                   void*               dial_ctx,
                                                   SummaHttpTransport* out_transport) {
    (void)dial_ctx;
    if (!url || !url->host || !out_transport)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    *out_transport = (SummaHttpTransport){.vtable = nullptr, .userdata = nullptr, .fd = -1};

    if (summa_http_cli__is_cancelled(cancel))
        return SUMMA_HTTP_CLIENT_ERR_CANCELLED;

    int  timeout = (connect_timeout_ms > 0) ? connect_timeout_ms : SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS;
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)url->port);

    struct addrinfo hints = {
        .ai_family   = AF_UNSPEC,
        .ai_socktype = SOCK_STREAM,
    };
    struct addrinfo* res = nullptr;
    int              gr  = getaddrinfo(url->host, port_str, &hints, &res);
    if (gr != 0 || !res)
        return SUMMA_HTTP_CLIENT_ERR_DNS;

    uint64_t             deadline_start = summa_http_cli__now_ms();
    SummaHttpClientError last_err       = SUMMA_HTTP_CLIENT_ERR_CONNECT;
    int                  connected_fd   = -1;

    for (struct addrinfo* it = res; it != nullptr; it = it->ai_next) {
        if (summa_http_cli__is_cancelled(cancel)) {
            last_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
            break;
        }
        uint64_t elapsed = summa_http_cli__now_ms() - deadline_start;
        if (elapsed >= (uint64_t)timeout) {
            last_err = SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
            break;
        }

        int fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0)
            continue;

        /* A child process that inherits the socket would keep the connection open after we close it. */
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
            close(fd);
            continue;
        }
#ifdef TCP_NODELAY
        int one = 1;
        (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#endif
#ifdef SO_NOSIGPIPE
        int nosig = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif

        int cr = connect(fd, it->ai_addr, it->ai_addrlen);
        if (cr == 0) {
            connected_fd = fd;
            break;
        }
        if (errno != EINPROGRESS && errno != EWOULDBLOCK) {
            close(fd);
            last_err = SUMMA_HTTP_CLIENT_ERR_CONNECT;
            continue;
        }

        /* Non-blocking connect in progress: poll for POLLOUT in small slices. */
        bool ok = false;
        for (;;) {
            if (summa_http_cli__is_cancelled(cancel)) {
                last_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
                break;
            }
            uint64_t el = summa_http_cli__now_ms() - deadline_start;
            if (el >= (uint64_t)timeout) {
                last_err = SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
                break;
            }
            int           slice = ((uint64_t)timeout - el < 50u) ? (int)((uint64_t)timeout - el) : 50;
            struct pollfd pfd   = {.fd = fd, .events = POLLOUT};
            int           pr    = poll(&pfd, 1u, slice);
            if (pr < 0) {
                if (errno == EINTR)
                    continue;
                last_err = SUMMA_HTTP_CLIENT_ERR_CONNECT;
                break;
            }
            if (pr == 0)
                continue;
            int       so_err = 0;
            socklen_t slen   = sizeof(so_err);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) == 0 && so_err == 0) {
                ok = true;
            } else {
                last_err = SUMMA_HTTP_CLIENT_ERR_CONNECT;
            }
            break;
        }
        if (ok) {
            connected_fd = fd;
            break;
        }
        close(fd);
        if (last_err == SUMMA_HTTP_CLIENT_ERR_CANCELLED || last_err == SUMMA_HTTP_CLIENT_ERR_TIMEOUT)
            break;
    }

    freeaddrinfo(res);
    if (connected_fd < 0)
        return last_err;

    out_transport->vtable   = &SUMMA_HTTP_CLI__TCP_VTABLE;
    out_transport->userdata = nullptr;
    out_transport->fd       = connected_fd;
    return SUMMA_HTTP_CLIENT_OK;
}

bool summa_http_transport_is_alive(const SummaHttpTransport* t) {
    if (!t || !t->vtable)
        return false;
    if (t->fd >= 0) {
        struct pollfd pfd = {.fd = t->fd, .events = POLLIN};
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
            ssize_t n = recv(t->fd, &b, 1u, peek_flags);
            if (n == 0)
                return false;
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                return false;
        }
        return true;
    }
    /* Custom transport without raw fd: assume alive unless poll_wait errors. */
    if (t->vtable->poll_wait) {
        SummaHttpTransport* mt = (SummaHttpTransport*)(void*)t;
        int                 pr = t->vtable->poll_wait(mt, SUMMA_HTTP_TRANSPORT_POLL_READ, 0, nullptr);
        return pr >= 0;
    }
    return true;
}

void summa_http_transport_close(SummaHttpTransport* t) {
    if (!t)
        return;
    if (t->vtable && t->vtable->close)
        t->vtable->close(t);
    t->vtable   = nullptr;
    t->userdata = nullptr;
    t->fd       = -1;
}

/* ── Request & Response Helpers ───────────────────────────────────────────── */

SummaHttpClientRequest summa_http_client_request_default(void) {
    return (SummaHttpClientRequest){
        .method                    = "GET",
        .method_kind               = SUMMA_HTTP_METHOD_GET,
        .url                       = nullptr,
        .headers                   = nullptr,
        .header_count              = 0u,
        .body                      = nullptr,
        .body_len                  = 0u,
        .chunked_upload            = false,
        .upload_content_length     = -1,
        .expect_100_continue       = false,
        .expect_100_timeout_ms     = SUMMA_HTTP_CLIENT_DEFAULT_EXPECT_100_TIMEOUT_MS,
        .connect_timeout_ms        = SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS,
        .read_timeout_ms           = SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS,
        .total_timeout_ms          = 0,
        .max_redirects             = SUMMA_HTTP_CLIENT_DEFAULT_MAX_REDIRECTS,
        .disable_redirects         = false,
        .max_response_header_bytes = SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_HEADER_BYTES,
        .max_response_body_bytes   = SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_BODY_BYTES,
        .buffer_body_with_callback = false,
        .disable_auto_decompress   = false,
        .cancel                    = nullptr,
        .dial_fn                   = nullptr,
        .dial_ctx                  = nullptr,
    };
}

void summa_http_client_response_init(SummaHttpClientResponse* resp) {
    if (!resp)
        return;
    memset(resp, 0, sizeof(*resp));
}

void summa_http_client_response_free(SummaHttpClientResponse* resp) {
    if (!resp)
        return;
    free(resp->reason);
    free(resp->version);
    for (size_t i = 0u; i < resp->header_count; ++i) {
        free(resp->headers[i].name);
        free(resp->headers[i].value);
    }
    free(resp->headers);
    free(resp->body);
    free(resp->effective_url);
    memset(resp, 0, sizeof(*resp));
}

const char* summa_http_client_response_header(const SummaHttpClientResponse* resp, const char* name) {
    if (!resp || !name)
        return nullptr;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (resp->headers[i].name && summa_http_cli__eq_ci(resp->headers[i].name, name))
            return resp->headers[i].value;
    }
    return nullptr;
}

size_t summa_http_client_response_header_all(const SummaHttpClientResponse* resp,
                                             const char*                    name,
                                             const char**                   out_vals,
                                             size_t                         cap) {
    if (!resp || !name)
        return 0u;
    return summa_http_headers_find_all(resp->headers, resp->header_count, name, out_vals, cap);
}

SummaHttpClientError summa_http_client_response_parse_json(const SummaHttpClientResponse* resp,
                                                           const SummaJsonParseOptions*   opts,
                                                           SummaJsonResult*               out) {
    if (!resp || !out)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    const char* body = (resp->body && resp->body_len > 0u) ? resp->body : "";
    *out             = summa_json_parse_opts(body, resp->body_len, opts);
    if (!out->ok)
        return SUMMA_HTTP_CLIENT_ERR_JSON;
    return SUMMA_HTTP_CLIENT_OK;
}

/* ── Thread-Safe Cookie Jar ───────────────────────────────────────────────── */

typedef struct SummaHttpCliCookieEntry {
    char*    domain; /* lowercased */
    bool     host_only;
    char*    path;
    char*    name;
    char*    value;
    bool     secure;
    bool     http_only;
    bool     has_expiry;
    uint64_t expires_ms; /* monotonic clock expiry */
} SummaHttpCliCookieEntry;

struct SummaHttpCookieJar {
    summa_wp_mutex_t         mu;
    SummaHttpCliCookieEntry* items;
    size_t                   count;
    size_t                   cap;
};

static void summa_http_cli__cookie_entry_free(SummaHttpCliCookieEntry* e) {
    free(e->domain);
    free(e->path);
    free(e->name);
    free(e->value);
    memset(e, 0, sizeof(*e));
}

SummaHttpCookieJar* summa_http_cookie_jar_create(void) {
    SummaHttpCookieJar* jar = calloc(1u, sizeof(*jar));
    if (!jar)
        return nullptr;
    summa_http_cli__mu_init(&jar->mu);
    return jar;
}

void summa_http_cookie_jar_destroy(SummaHttpCookieJar* jar) {
    if (!jar)
        return;
    summa_http_cli__mu_lock(&jar->mu);
    for (size_t i = 0u; i < jar->count; ++i)
        summa_http_cli__cookie_entry_free(&jar->items[i]);
    free(jar->items);
    jar->items = nullptr;
    jar->count = 0u;
    jar->cap   = 0u;
    summa_http_cli__mu_unlock(&jar->mu);
    summa_http_cli__mu_destroy(&jar->mu);
    free(jar);
}

static bool summa_http_cli__cookie_domain_matches(const char* host, const char* domain, bool host_only) {
    if (!host || !domain)
        return false;
    if (summa_http_cli__eq_ci(host, domain))
        return true;
    if (host_only)
        return false;
    size_t hlen = strlen(host);
    size_t dlen = strlen(domain);
    if (hlen <= dlen)
        return false;
    size_t off = hlen - dlen;
    if (host[off - 1u] != '.')
        return false;
    return summa_http_cli__eq_ci(host + off, domain);
}

static bool summa_http_cli__cookie_path_matches(const char* req_path, const char* cookie_path) {
    if (!req_path || !cookie_path)
        return false;
    size_t rlen = strlen(req_path);
    size_t clen = strlen(cookie_path);
    if (rlen < clen)
        return false;
    if (memcmp(req_path, cookie_path, clen) != 0)
        return false;
    if (rlen == clen)
        return true;
    if (clen > 0u && cookie_path[clen - 1u] == '/')
        return true;
    return req_path[clen] == '/';
}

static bool summa_http_cli__cookie_upsert_locked(SummaHttpCookieJar* jar,
                                                 const char*         domain,
                                                 bool                host_only,
                                                 const char*         path,
                                                 const char*         name,
                                                 const char*         value,
                                                 bool                secure,
                                                 bool                http_only,
                                                 bool                has_max_age,
                                                 int64_t             max_age) {
    char* ldom = summa_http_cli__strdup_lower_n(domain, strlen(domain));
    if (!ldom)
        return false;
    const char* norm_path = (path && path[0] == '/') ? path : "/";

    /* Remove matching existing entry (or delete on Max-Age <= 0). */
    for (size_t i = 0u; i < jar->count; ++i) {
        if (strcmp(jar->items[i].domain, ldom) == 0 && strcmp(jar->items[i].path, norm_path) == 0 &&
            strcmp(jar->items[i].name, name) == 0) {
            summa_http_cli__cookie_entry_free(&jar->items[i]);
            if (i + 1u < jar->count)
                jar->items[i] = jar->items[jar->count - 1u];
            jar->count--;
            break;
        }
    }

    if (has_max_age && max_age <= 0) {
        free(ldom);
        return true;
    }

    if (jar->count == jar->cap) {
        size_t                   ncap = jar->cap ? jar->cap * 2u : 16u;
        SummaHttpCliCookieEntry* ni   = realloc(jar->items, ncap * sizeof(*ni));
        if (!ni) {
            free(ldom);
            return false;
        }
        jar->items = ni;
        jar->cap   = ncap;
    }

    char* p_copy = summa_http_cli__strdup(norm_path);
    char* n_copy = summa_http_cli__strdup(name);
    char* v_copy = summa_http_cli__strdup(value ? value : "");
    if (!p_copy || !n_copy || !v_copy) {
        free(ldom);
        free(p_copy);
        free(n_copy);
        free(v_copy);
        return false;
    }

    uint64_t exp_ms = 0u;
    if (has_max_age)
        exp_ms = summa_http_cli__now_ms() + (uint64_t)max_age * 1000ULL;

    jar->items[jar->count++] = (SummaHttpCliCookieEntry){
        .domain     = ldom,
        .host_only  = host_only,
        .path       = p_copy,
        .name       = n_copy,
        .value      = v_copy,
        .secure     = secure,
        .http_only  = http_only,
        .has_expiry = has_max_age,
        .expires_ms = exp_ms,
    };
    return true;
}

bool summa_http_cookie_jar_set(SummaHttpCookieJar*           jar,
                               const char*                   domain,
                               const char*                   path,
                               const char*                   name,
                               const char*                   value,
                               const SummaHttpSetCookieOpts* opts) {
    if (!jar || !domain || !*domain || !name || !*name)
        return false;
    const char* d = (domain[0] == '.') ? (domain + 1) : domain;
    if (!*d)
        return false;
    bool        host_only   = (opts == nullptr || opts->domain == nullptr);
    const char* p           = (opts && opts->path) ? opts->path : (path ? path : "/");
    bool        secure      = opts ? opts->secure : false;
    bool        http_only   = opts ? opts->http_only : false;
    bool        has_max_age = opts ? opts->has_max_age : false;
    int64_t     max_age     = opts ? opts->max_age : 0;

    summa_http_cli__mu_lock(&jar->mu);
    bool ok = summa_http_cli__cookie_upsert_locked(
        jar, d, host_only, p, name, value, secure, http_only, has_max_age, max_age);
    summa_http_cli__mu_unlock(&jar->mu);
    return ok;
}

bool summa_http_cookie_jar_ingest_header(SummaHttpCookieJar* jar, const SummaHttpUrl* origin, const char* set_cookie) {
    if (!jar || !origin || !origin->host || !set_cookie || !*set_cookie)
        return false;

    const char* p    = set_cookie;
    const char* semi = strchr(p, ';');
    const char* nv_e = semi ? semi : (p + strlen(p));
    const char* eq   = memchr(p, '=', (size_t)(nv_e - p));
    if (!eq || eq == p)
        return false;

    const char* ns = p;
    const char* ne = eq;
    while (ns < ne && (*ns == ' ' || *ns == '\t'))
        ++ns;
    while (ne > ns && (ne[-1] == ' ' || ne[-1] == '\t'))
        --ne;
    if (ns == ne)
        return false;

    const char* vs = eq + 1;
    const char* ve = nv_e;
    while (vs < ve && (*vs == ' ' || *vs == '\t'))
        ++vs;
    while (ve > vs && (ve[-1] == ' ' || ve[-1] == '\t'))
        --ve;

    char* name  = summa_http_cli__strdup_n(ns, (size_t)(ne - ns));
    char* value = summa_http_cli__strdup_n(vs, (size_t)(ve - vs));
    if (!name || !value) {
        free(name);
        free(value);
        return false;
    }

    char*   domain      = nullptr;
    bool    host_only   = true;
    char*   path        = nullptr;
    bool    secure      = false;
    bool    http_only   = false;
    bool    has_max_age = false;
    int64_t max_age     = 0;

    const char* attr = semi;
    while (attr && *attr == ';') {
        ++attr;
        while (*attr == ' ' || *attr == '\t')
            ++attr;
        const char* next = strchr(attr, ';');
        const char* aend = next ? next : (attr + strlen(attr));
        while (aend > attr && (aend[-1] == ' ' || aend[-1] == '\t'))
            --aend;

        const char* aeq = memchr(attr, '=', (size_t)(aend - attr));
        if (!aeq) {
            if (summa_http_cli__slice_eq_ci(attr, (size_t)(aend - attr), "secure"))
                secure = true;
            else if (summa_http_cli__slice_eq_ci(attr, (size_t)(aend - attr), "httponly"))
                http_only = true;
        } else {
            const char* ak_e = aeq;
            while (ak_e > attr && (ak_e[-1] == ' ' || ak_e[-1] == '\t'))
                --ak_e;
            const char* av_s = aeq + 1;
            while (av_s < aend && (*av_s == ' ' || *av_s == '\t'))
                ++av_s;
            size_t ak_n = (size_t)(ak_e - attr);
            size_t av_n = (size_t)(aend - av_s);

            if (summa_http_cli__slice_eq_ci(attr, ak_n, "domain") && av_n > 0u) {
                if (*av_s == '.') {
                    av_s++;
                    av_n--;
                }
                if (av_n > 0u) {
                    free(domain);
                    domain    = summa_http_cli__strdup_lower_n(av_s, av_n);
                    host_only = false;
                }
            } else if (summa_http_cli__slice_eq_ci(attr, ak_n, "path") && av_n > 0u && av_s[0] == '/') {
                free(path);
                path = summa_http_cli__strdup_n(av_s, av_n);
            } else if (summa_http_cli__slice_eq_ci(attr, ak_n, "max-age") && av_n > 0u) {
                char* tmp = summa_http_cli__strdup_n(av_s, av_n);
                if (tmp) {
                    char*     ep = nullptr;
                    long long v  = strtoll(tmp, &ep, 10);
                    if (ep && ep != tmp && *ep == '\0') {
                        has_max_age = true;
                        max_age     = (int64_t)v;
                    }
                    free(tmp);
                }
            }
        }
        attr = next;
    }

    if (domain) {
        if (!summa_http_cli__cookie_domain_matches(origin->host, domain, false)) {
            free(name);
            free(value);
            free(domain);
            free(path);
            return false;
        }
    } else {
        domain = summa_http_cli__strdup(origin->host);
        if (!domain) {
            free(name);
            free(value);
            free(path);
            return false;
        }
    }

    if (!path) {
        /* RFC 6265 §5.1.4 default-path */
        const char* op    = origin->path ? origin->path : "/";
        const char* slash = strrchr(op, '/');
        if (slash && slash > op)
            path = summa_http_cli__strdup_n(op, (size_t)(slash - op));
        else
            path = summa_http_cli__strdup("/");
    }

    summa_http_cli__mu_lock(&jar->mu);
    bool ok = summa_http_cli__cookie_upsert_locked(
        jar, domain, host_only, path ? path : "/", name, value, secure, http_only, has_max_age, max_age);
    summa_http_cli__mu_unlock(&jar->mu);

    free(name);
    free(value);
    free(domain);
    free(path);
    return ok;
}

char* summa_http_cookie_jar_build_header(SummaHttpCookieJar* jar, const SummaHttpUrl* url) {
    if (!jar || !url || !url->host)
        return nullptr;

    bool        is_secure   = (url->scheme && (strcmp(url->scheme, "https") == 0 || strcmp(url->scheme, "wss") == 0));
    const char* req_path    = url->path ? url->path : "/";
    uint64_t    now         = summa_http_cli__now_ms();
    SummaHttpCliBuf sb      = {0};
    size_t          matched = 0u;

    summa_http_cli__mu_lock(&jar->mu);
    for (size_t i = 0u; i < jar->count;) {
        SummaHttpCliCookieEntry* e = &jar->items[i];
        if (e->has_expiry && now >= e->expires_ms) {
            summa_http_cli__cookie_entry_free(e);
            if (i + 1u < jar->count)
                jar->items[i] = jar->items[jar->count - 1u];
            jar->count--;
            continue;
        }
        ++i;
        if (e->secure && !is_secure)
            continue;
        if (!summa_http_cli__cookie_domain_matches(url->host, e->domain, e->host_only))
            continue;
        if (!summa_http_cli__cookie_path_matches(req_path, e->path))
            continue;
        if (matched > 0u && !summa_http_cli__buf_append(&sb, "; ")) {
            summa_http_cli__mu_unlock(&jar->mu);
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
        if (!summa_http_cli__buf_append(&sb, e->name) || !summa_http_cli__buf_append(&sb, "=") ||
            !summa_http_cli__buf_append(&sb, e->value)) {
            summa_http_cli__mu_unlock(&jar->mu);
            summa_http_cli__buf_free(&sb);
            return nullptr;
        }
        matched++;
    }
    summa_http_cli__mu_unlock(&jar->mu);

    if (matched == 0u) {
        summa_http_cli__buf_free(&sb);
        return nullptr;
    }
    return sb.data;
}

size_t summa_http_cookie_jar_count(SummaHttpCookieJar* jar) {
    if (!jar)
        return 0u;
    summa_http_cli__mu_lock(&jar->mu);
    size_t n = jar->count;
    summa_http_cli__mu_unlock(&jar->mu);
    return n;
}

void summa_http_cookie_jar_clear(SummaHttpCookieJar* jar) {
    if (!jar)
        return;
    summa_http_cli__mu_lock(&jar->mu);
    for (size_t i = 0u; i < jar->count; ++i)
        summa_http_cli__cookie_entry_free(&jar->items[i]);
    jar->count = 0u;
    summa_http_cli__mu_unlock(&jar->mu);
}

/* ── Pooled Connection Store & Client Struct ──────────────────────────────── */

typedef struct SummaHttpCliIdleConn {
    char*              origin_key;
    SummaHttpTransport transport;
    uint64_t           last_used_ms;
} SummaHttpCliIdleConn;

struct SummaHttpClient {
    SummaHttpClientConfig cfg;
    SummaWorkerPool*      pool;
    SummaHttpCookieJar*   jar;

    summa_wp_mutex_t      conn_mu;
    SummaHttpCliIdleConn* idle_conns;
    size_t                idle_count;
    size_t                idle_cap;
    atomic_bool           shutting_down;

    atomic_uint_fast64_t active;
    atomic_uint_fast64_t completed;
    atomic_uint_fast64_t failed;
    atomic_uint_fast64_t bytes_rx;
    atomic_uint_fast64_t bytes_tx;
};

static bool summa_http_cli__pool_acquire(SummaHttpClient* client, const char* origin_key, SummaHttpTransport* out) {
    if (!client || client->cfg.disable_keepalive || !origin_key || atomic_load(&client->shutting_down))
        return false;

    uint64_t now = summa_http_cli__now_ms();
    int      idle_ttl =
        (client->cfg.idle_timeout_ms > 0) ? client->cfg.idle_timeout_ms : SUMMA_HTTP_CLIENT_DEFAULT_IDLE_TIMEOUT_MS;

    for (;;) {
        SummaHttpTransport cand  = {.vtable = nullptr, .userdata = nullptr, .fd = -1};
        bool               found = false;

        summa_http_cli__mu_lock(&client->conn_mu);
        for (size_t i = 0u; i < client->idle_count;) {
            if (now - client->idle_conns[i].last_used_ms >= (uint64_t)idle_ttl) {
                summa_http_transport_close(&client->idle_conns[i].transport);
                free(client->idle_conns[i].origin_key);
                if (i + 1u < client->idle_count)
                    client->idle_conns[i] = client->idle_conns[client->idle_count - 1u];
                client->idle_count--;
                continue;
            }
            ++i;
        }
        /* Pop newest matching connection (LIFO improves hot keep-alive reuse). */
        for (size_t i = client->idle_count; i > 0u; --i) {
            size_t idx = i - 1u;
            if (strcmp(client->idle_conns[idx].origin_key, origin_key) == 0) {
                cand = client->idle_conns[idx].transport;
                free(client->idle_conns[idx].origin_key);
                if (idx + 1u < client->idle_count)
                    client->idle_conns[idx] = client->idle_conns[client->idle_count - 1u];
                client->idle_count--;
                found = true;
                break;
            }
        }
        summa_http_cli__mu_unlock(&client->conn_mu);

        if (!found)
            return false;
        if (summa_http_transport_is_alive(&cand)) {
            *out = cand;
            return true;
        }
        summa_http_transport_close(&cand);
    }
}

static void summa_http_cli__pool_release(SummaHttpClient* client, const char* origin_key, SummaHttpTransport* t) {
    if (!client || client->cfg.disable_keepalive || !origin_key || atomic_load(&client->shutting_down) ||
        !summa_http_transport_is_alive(t)) {
        summa_http_transport_close(t);
        return;
    }

    size_t max_per_host =
        client->cfg.max_idle_per_host ? client->cfg.max_idle_per_host : SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_PER_HOST;
    size_t max_total =
        client->cfg.max_idle_total ? client->cfg.max_idle_total : SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_TOTAL;

    char* key_copy = summa_http_cli__strdup(origin_key);
    if (!key_copy) {
        summa_http_transport_close(t);
        return;
    }

    summa_http_cli__mu_lock(&client->conn_mu);
    if (atomic_load(&client->shutting_down)) {
        summa_http_cli__mu_unlock(&client->conn_mu);
        free(key_copy);
        summa_http_transport_close(t);
        return;
    }

    size_t per_host = 0u;
    size_t oldest_h = SIZE_MAX;
    for (size_t i = 0u; i < client->idle_count; ++i) {
        if (strcmp(client->idle_conns[i].origin_key, key_copy) == 0) {
            per_host++;
            if (oldest_h == SIZE_MAX ||
                client->idle_conns[i].last_used_ms < client->idle_conns[oldest_h].last_used_ms) {
                oldest_h = i;
            }
        }
    }
    if (per_host >= max_per_host && oldest_h != SIZE_MAX) {
        summa_http_transport_close(&client->idle_conns[oldest_h].transport);
        free(client->idle_conns[oldest_h].origin_key);
        if (oldest_h + 1u < client->idle_count)
            client->idle_conns[oldest_h] = client->idle_conns[client->idle_count - 1u];
        client->idle_count--;
    }

    if (client->idle_count >= max_total && client->idle_count > 0u) {
        size_t oldest = 0u;
        for (size_t i = 1u; i < client->idle_count; ++i) {
            if (client->idle_conns[i].last_used_ms < client->idle_conns[oldest].last_used_ms)
                oldest = i;
        }
        summa_http_transport_close(&client->idle_conns[oldest].transport);
        free(client->idle_conns[oldest].origin_key);
        if (oldest + 1u < client->idle_count)
            client->idle_conns[oldest] = client->idle_conns[client->idle_count - 1u];
        client->idle_count--;
    }

    if (client->idle_count == client->idle_cap) {
        size_t                nc = client->idle_cap ? client->idle_cap * 2u : 16u;
        SummaHttpCliIdleConn* ni = realloc(client->idle_conns, nc * sizeof(*ni));
        if (!ni) {
            summa_http_cli__mu_unlock(&client->conn_mu);
            free(key_copy);
            summa_http_transport_close(t);
            return;
        }
        client->idle_conns = ni;
        client->idle_cap   = nc;
    }

    client->idle_conns[client->idle_count++] = (SummaHttpCliIdleConn){
        .origin_key   = key_copy,
        .transport    = *t,
        .last_used_ms = summa_http_cli__now_ms(),
    };
    *t = (SummaHttpTransport){.vtable = nullptr, .userdata = nullptr, .fd = -1};
    summa_http_cli__mu_unlock(&client->conn_mu);
}

/* ── Wire I/O & HTTP/1.1 Response Parser ──────────────────────────────────── */

typedef struct SummaHttpCliRxBuf {
    uint8_t* data;
    size_t   pos;
    size_t   len;
    size_t   cap;
} SummaHttpCliRxBuf;

static void summa_http_cli__rx_free(SummaHttpCliRxBuf* rx) {
    free(rx->data);
    memset(rx, 0, sizeof(*rx));
}

static void summa_http_cli__rx_compact(SummaHttpCliRxBuf* rx) {
    if (rx->pos == 0u)
        return;
    if (rx->pos >= rx->len) {
        rx->pos = 0u;
        rx->len = 0u;
        return;
    }
    size_t rem = rx->len - rx->pos;
    memmove(rx->data, rx->data + rx->pos, rem);
    rx->pos = 0u;
    rx->len = rem;
}

static bool summa_http_cli__rx_reserve(SummaHttpCliRxBuf* rx, size_t extra) {
    summa_http_cli__rx_compact(rx);
    if (extra > SIZE_MAX - rx->len)
        return false;
    size_t need = rx->len + extra;
    if (need <= rx->cap)
        return true;
    size_t ncap = rx->cap ? rx->cap * 2u : 4096u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    uint8_t* nd = realloc(rx->data, ncap);
    if (!nd)
        return false;
    rx->data = nd;
    rx->cap  = ncap;
    return true;
}

static int summa_http_cli__effective_timeout(int step_timeout_ms, uint64_t total_deadline_ms) {
    int t = step_timeout_ms;
    if (total_deadline_ms > 0u) {
        uint64_t now = summa_http_cli__now_ms();
        if (now >= total_deadline_ms)
            return 0;
        uint64_t rem = total_deadline_ms - now;
        int      ri  = (rem > (uint64_t)INT_MAX) ? INT_MAX : (int)rem;
        if (t <= 0 || ri < t)
            t = ri;
    }
    return t;
}

static SummaHttpClientError summa_http_cli__write_all(SummaHttpTransport* t,
                                                      const void*         data,
                                                      size_t              len,
                                                      int                 timeout_ms,
                                                      uint64_t            total_deadline_ms,
                                                      const atomic_bool*  cancel,
                                                      SummaHttpClient*    stats_client) {
    const uint8_t* p    = data;
    size_t         sent = 0u;
    while (sent < len) {
        int to = summa_http_cli__effective_timeout(timeout_ms, total_deadline_ms);
        if (total_deadline_ms > 0u && to == 0)
            return SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
        ssize_t n = t->vtable->write(t, p + sent, len - sent, to, cancel);
        if (n == -3)
            return SUMMA_HTTP_CLIENT_ERR_CANCELLED;
        if (n == -2)
            return SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
        if (n <= 0)
            return SUMMA_HTTP_CLIENT_ERR_IO;
        sent += (size_t)n;
        if (stats_client)
            atomic_fetch_add(&stats_client->bytes_tx, (uint64_t)n);
    }
    return SUMMA_HTTP_CLIENT_OK;
}

static SummaHttpClientError summa_http_cli__rx_fill(SummaHttpTransport* t,
                                                    SummaHttpCliRxBuf*  rx,
                                                    int                 read_timeout_ms,
                                                    uint64_t            total_deadline_ms,
                                                    const atomic_bool*  cancel,
                                                    SummaHttpClient*    stats_client,
                                                    bool*               out_eof) {
    *out_eof = false;
    if (!summa_http_cli__rx_reserve(rx, 4096u))
        return SUMMA_HTTP_CLIENT_ERR_MEM;

    int to = summa_http_cli__effective_timeout(read_timeout_ms, total_deadline_ms);
    if (total_deadline_ms > 0u && to == 0)
        return SUMMA_HTTP_CLIENT_ERR_TIMEOUT;

    ssize_t n = t->vtable->read(t, rx->data + rx->len, rx->cap - rx->len, to, cancel);
    if (n == -3)
        return SUMMA_HTTP_CLIENT_ERR_CANCELLED;
    if (n == -2)
        return SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
    if (n < 0)
        return SUMMA_HTTP_CLIENT_ERR_IO;
    if (n == 0) {
        *out_eof = true;
        return SUMMA_HTTP_CLIENT_OK;
    }
    rx->len += (size_t)n;
    if (stats_client)
        atomic_fetch_add(&stats_client->bytes_rx, (uint64_t)n);
    return SUMMA_HTTP_CLIENT_OK;
}

static bool
summa_http_cli__find_hdr_end(const uint8_t* raw, size_t len, size_t max_hdr, size_t* out_end, size_t* out_sep) {
    size_t limit = (max_hdr > 0u && len > max_hdr) ? max_hdr : len;
    for (size_t i = 0u; i < limit; ++i) {
        if (i + 3u < limit && raw[i] == '\r' && raw[i + 1u] == '\n' && raw[i + 2u] == '\r' && raw[i + 3u] == '\n') {
            *out_end = i;
            *out_sep = 4u;
            return true;
        }
        if (i + 1u < limit && raw[i] == '\n' && raw[i + 1u] == '\n') {
            *out_end = i;
            *out_sep = 2u;
            return true;
        }
    }
    return false;
}

static SummaHttpClientError
summa_http_cli__parse_response_headers_block(const char* raw, size_t hdr_end, SummaHttpClientResponse* out_resp) {
    for (size_t i = 0u; i < hdr_end; ++i) {
        if (raw[i] == '\0')
            return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
    }

    size_t sl_end = 0u;
    while (sl_end < hdr_end && raw[sl_end] != '\n')
        ++sl_end;
    size_t sl_len = (sl_end > 0u && raw[sl_end - 1u] == '\r') ? (sl_end - 1u) : sl_end;

    /* Status line: HTTP/1.x SP 3DIGIT [SP reason] */
    const char* sp1 = memchr(raw, ' ', sl_len);
    if (!sp1 || sp1 < raw + 6 || strncmp(raw, "HTTP/", 5u) != 0)
        return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
    size_t ver_len = (size_t)(sp1 - raw);

    const char* code_p = sp1 + 1;
    while (code_p < raw + sl_len && *code_p == ' ')
        ++code_p;
    if (code_p + 3 > raw + sl_len || !isdigit((unsigned char)code_p[0]) || !isdigit((unsigned char)code_p[1]) ||
        !isdigit((unsigned char)code_p[2])) {
        return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
    }
    int status = (code_p[0] - '0') * 100 + (code_p[1] - '0') * 10 + (code_p[2] - '0');

    const char* reason_p   = code_p + 3;
    size_t      reason_len = 0u;
    if (reason_p < raw + sl_len) {
        if (*reason_p != ' ')
            return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
        ++reason_p;
        reason_len = (size_t)((raw + sl_len) - reason_p);
    }

    free(out_resp->version);
    free(out_resp->reason);
    for (size_t i = 0u; i < out_resp->header_count; ++i) {
        free(out_resp->headers[i].name);
        free(out_resp->headers[i].value);
    }
    free(out_resp->headers);
    out_resp->headers      = nullptr;
    out_resp->header_count = 0u;

    out_resp->status  = status;
    out_resp->version = summa_http_cli__strdup_n(raw, ver_len);
    out_resp->reason  = (reason_len > 0u) ? summa_http_cli__strdup_n(reason_p, reason_len)
                                          : summa_http_cli__strdup(summa_http_status_reason(status));
    if (!out_resp->version || !out_resp->reason)
        return SUMMA_HTTP_CLIENT_ERR_MEM;

    size_t pos   = (sl_end < hdr_end) ? (sl_end + 1u) : hdr_end;
    size_t h_cap = 0u;
    while (pos < hdr_end) {
        size_t le = pos;
        while (le < hdr_end && raw[le] != '\n')
            ++le;
        size_t line_end = (le > pos && raw[le - 1u] == '\r') ? (le - 1u) : le;
        if (line_end > pos) {
            const char* colon = memchr(raw + pos, ':', line_end - pos);
            if (!colon || colon == raw + pos)
                return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            size_t klen = (size_t)(colon - (raw + pos));
            size_t vs   = (size_t)((colon + 1) - raw);
            size_t ve   = line_end;
            while (vs < ve && (raw[vs] == ' ' || raw[vs] == '\t'))
                ++vs;
            while (ve > vs && (raw[ve - 1u] == ' ' || raw[ve - 1u] == '\t'))
                --ve;

            if (out_resp->header_count == h_cap) {
                size_t           nc = h_cap ? h_cap * 2u : 16u;
                SummaHttpHeader* nh = realloc(out_resp->headers, nc * sizeof(*nh));
                if (!nh)
                    return SUMMA_HTTP_CLIENT_ERR_MEM;
                out_resp->headers = nh;
                h_cap             = nc;
            }
            char* nk = summa_http_cli__strdup_n(raw + pos, klen);
            char* nv = summa_http_cli__strdup_n(raw + vs, ve - vs);
            if (!nk || !nv) {
                free(nk);
                free(nv);
                return SUMMA_HTTP_CLIENT_ERR_MEM;
            }
            out_resp->headers[out_resp->header_count].name  = nk;
            out_resp->headers[out_resp->header_count].value = nv;
            out_resp->header_count++;
        }
        pos = (le < hdr_end) ? (le + 1u) : hdr_end;
    }

    return SUMMA_HTTP_CLIENT_OK;
}

static SummaHttpClientError summa_http_cli__read_response_headers(SummaHttpTransport*      t,
                                                                  SummaHttpCliRxBuf*       rx,
                                                                  size_t                   max_hdr_bytes,
                                                                  int                      read_timeout_ms,
                                                                  uint64_t                 total_deadline_ms,
                                                                  const atomic_bool*       cancel,
                                                                  SummaHttpClient*         stats_client,
                                                                  bool                     allow_1xx,
                                                                  SummaHttpClientResponse* out_resp) {
    size_t limit = (max_hdr_bytes > 0u) ? max_hdr_bytes : SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_HEADER_BYTES;

    for (;;) {
        for (;;) {
            size_t avail   = rx->len - rx->pos;
            size_t hdr_end = 0u;
            size_t sep_len = 0u;
            if (avail > 0u && summa_http_cli__find_hdr_end(rx->data + rx->pos, avail, limit, &hdr_end, &sep_len)) {
                SummaHttpClientError pe =
                    summa_http_cli__parse_response_headers_block((const char*)(rx->data + rx->pos), hdr_end, out_resp);
                rx->pos += hdr_end + sep_len;
                if (pe != SUMMA_HTTP_CLIENT_OK)
                    return pe;
                /* Skip 1xx interim responses (except 101 Switching Protocols) unless caller wants 1xx. */
                if (!allow_1xx && out_resp->status >= 100 && out_resp->status <= 199 && out_resp->status != 101)
                    break;
                return SUMMA_HTTP_CLIENT_OK;
            }
            if (avail >= limit)
                return SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE;

            bool                 eof = false;
            SummaHttpClientError fe =
                summa_http_cli__rx_fill(t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &eof);
            if (fe != SUMMA_HTTP_CLIENT_OK)
                return fe;
            if (eof)
                return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
        }
    }
}

static bool summa_http_cli__parse_u64_strict(const char* s, uint64_t* out) {
    if (!s || !*s)
        return false;
    uint64_t v = 0u;
    for (const char* p = s; *p != '\0'; ++p) {
        if (!isdigit((unsigned char)*p))
            return false;
        uint64_t d = (uint64_t)(*p - '0');
        if (v > (UINT64_MAX - d) / 10u)
            return false;
        v = v * 10u + d;
    }
    *out = v;
    return true;
}

static bool summa_http_cli__rx_getc(SummaHttpTransport*   t,
                                    SummaHttpCliRxBuf*    rx,
                                    int                   read_timeout_ms,
                                    uint64_t              total_deadline_ms,
                                    const atomic_bool*    cancel,
                                    SummaHttpClient*      stats_client,
                                    uint8_t*              out_c,
                                    SummaHttpClientError* out_err) {
    while (rx->pos >= rx->len) {
        bool                 eof = false;
        SummaHttpClientError fe =
            summa_http_cli__rx_fill(t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &eof);
        if (fe != SUMMA_HTTP_CLIENT_OK) {
            *out_err = fe;
            return false;
        }
        if (eof) {
            *out_err = SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            return false;
        }
    }
    *out_c = rx->data[rx->pos++];
    return true;
}

typedef struct SummaHttpCliBodySink {
    bool                            emit_cb;
    const SummaHttpClientCallbacks* cbs;
    void*                           userdata;
    bool                            buffer_body;
    size_t                          max_body_bytes;
    SummaHttpCliBuf                 buf;
    uint64_t                        dl_now;
    int64_t                         dl_total;
    uint64_t                        ul_now;
    int64_t                         ul_total;
} SummaHttpCliBodySink;

static SummaHttpClientError summa_http_cli__body_sink_push(SummaHttpCliBodySink* s, const char* data, size_t len) {
    if (len == 0u)
        return SUMMA_HTTP_CLIENT_OK;
    if (s->buffer_body) {
        if (s->max_body_bytes > 0u && (len > s->max_body_bytes || s->buf.len > s->max_body_bytes - len))
            return SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE;
        if (!summa_http_cli__buf_append_n(&s->buf, data, len))
            return SUMMA_HTTP_CLIENT_ERR_MEM;
    }
    s->dl_now += (uint64_t)len;
    if (s->emit_cb && s->cbs && s->cbs->on_body_chunk) {
        if (!s->cbs->on_body_chunk(data, len, s->userdata))
            return SUMMA_HTTP_CLIENT_ERR_ABORTED;
    }
    if (s->emit_cb && s->cbs && s->cbs->on_progress)
        s->cbs->on_progress(s->dl_now, s->dl_total, s->ul_now, s->ul_total, s->userdata);
    return SUMMA_HTTP_CLIENT_OK;
}

static SummaHttpClientError summa_http_cli__read_chunked_body(SummaHttpTransport*   t,
                                                              SummaHttpCliRxBuf*    rx,
                                                              int                   read_timeout_ms,
                                                              uint64_t              total_deadline_ms,
                                                              const atomic_bool*    cancel,
                                                              SummaHttpClient*      stats_client,
                                                              SummaHttpCliBodySink* sink) {
    for (;;) {
        /* Parse chunk size line */
        size_t               chunk_sz   = 0u;
        size_t               line_bytes = 0u;
        bool                 seen_digit = false;
        bool                 seen_ws    = false;
        bool                 in_ext     = false;
        SummaHttpClientError err        = SUMMA_HTTP_CLIENT_OK;

        for (;;) {
            uint8_t c = 0u;
            if (!summa_http_cli__rx_getc(t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &c, &err))
                return err;
            if (++line_bytes > 4096u)
                return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            if (c == '\n')
                break;
            if (c == '\r') {
                uint8_t next = 0u;
                if (!summa_http_cli__rx_getc(
                        t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &next, &err)) {
                    return err;
                }
                if (next != '\n')
                    return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                break;
            }
            if (in_ext)
                continue;
            if (c == ';') {
                in_ext = true;
                continue;
            }
            if (c == ' ' || c == '\t') {
                if (seen_digit)
                    seen_ws = true;
                else
                    return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                continue;
            }
            if (seen_ws)
                return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            size_t d = 0u;
            if (c >= '0' && c <= '9')
                d = (size_t)(c - '0');
            else if (c >= 'a' && c <= 'f')
                d = (size_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                d = (size_t)(c - 'A' + 10);
            else
                return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            if (chunk_sz > (SIZE_MAX - d) / 16u)
                return SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE;
            chunk_sz   = chunk_sz * 16u + d;
            seen_digit = true;
        }
        if (!seen_digit)
            return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;

        if (chunk_sz == 0u) {
            /* Consume trailers until empty line */
            size_t total = 0u;
            for (;;) {
                size_t llen = 0u;
                for (;;) {
                    uint8_t c = 0u;
                    if (!summa_http_cli__rx_getc(
                            t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &c, &err)) {
                        return err;
                    }
                    if (++total > 65536u)
                        return SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE;
                    if (c == '\n')
                        break;
                    if (c == '\r') {
                        uint8_t next = 0u;
                        if (!summa_http_cli__rx_getc(
                                t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &next, &err)) {
                            return err;
                        }
                        if (next != '\n')
                            return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                        break;
                    }
                    llen++;
                }
                if (llen == 0u)
                    return SUMMA_HTTP_CLIENT_OK;
            }
        }

        /* Read exact chunk_sz payload bytes */
        size_t rem = chunk_sz;
        while (rem > 0u) {
            if (rx->pos < rx->len) {
                size_t               avail = rx->len - rx->pos;
                size_t               take  = (avail < rem) ? avail : rem;
                SummaHttpClientError pe =
                    summa_http_cli__body_sink_push(sink, (const char*)(rx->data + rx->pos), take);
                rx->pos += take;
                rem -= take;
                if (pe != SUMMA_HTTP_CLIENT_OK)
                    return pe;
            } else {
                bool                 eof = false;
                SummaHttpClientError fe =
                    summa_http_cli__rx_fill(t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &eof);
                if (fe != SUMMA_HTTP_CLIENT_OK)
                    return fe;
                if (eof)
                    return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            }
        }

        /* Consume trailing CRLF/LF after chunk payload */
        uint8_t cr = 0u;
        if (!summa_http_cli__rx_getc(t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &cr, &err))
            return err;
        if (cr == '\r') {
            uint8_t lf = 0u;
            if (!summa_http_cli__rx_getc(t, rx, read_timeout_ms, total_deadline_ms, cancel, stats_client, &lf, &err))
                return err;
            if (lf != '\n')
                return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
        } else if (cr != '\n') {
            return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
        }
    }
}

/* ── Request Serialization & Execution Core ───────────────────────────────── */

static bool summa_http_cli__has_header(const SummaHttpHeader* headers, size_t count, const char* name) {
    for (size_t i = 0u; i < count; ++i) {
        if (headers[i].name && summa_http_cli__eq_ci(headers[i].name, name))
            return true;
    }
    return false;
}

static char* summa_http_cli__make_basic_auth(const char* userinfo) {
    if (!userinfo)
        return nullptr;
    const char* colon = strchr(userinfo, ':');
    char*       du    = nullptr;
    size_t      du_n  = 0u;
    char*       dp    = nullptr;
    size_t      dp_n  = 0u;

    if (colon) {
        if (!summa_http_percent_decode(userinfo, (size_t)(colon - userinfo), false, &du, &du_n) ||
            !summa_http_percent_decode(colon + 1, strlen(colon + 1), false, &dp, &dp_n)) {
            free(du);
            free(dp);
            return nullptr;
        }
    } else {
        if (!summa_http_percent_decode(userinfo, strlen(userinfo), false, &du, &du_n))
            return nullptr;
        dp   = summa_http_cli__strdup("");
        dp_n = 0u;
        if (!dp) {
            free(du);
            return nullptr;
        }
    }

    size_t raw_len = du_n + 1u + dp_n;
    char*  raw     = malloc(raw_len + 1u);
    if (!raw) {
        free(du);
        free(dp);
        return nullptr;
    }
    memcpy(raw, du, du_n);
    raw[du_n] = ':';
    if (dp_n > 0u)
        memcpy(raw + du_n + 1u, dp, dp_n);
    raw[raw_len] = '\0';
    free(du);
    free(dp);

    size_t b64_len = summa_http_ws_base64_encode((const uint8_t*)raw, raw_len, nullptr, 0u);
    char*  hdr     = malloc(6u + b64_len + 1u);
    if (!hdr) {
        free(raw);
        return nullptr;
    }
    memcpy(hdr, "Basic ", 6u);
    summa_http_ws_base64_encode((const uint8_t*)raw, raw_len, hdr + 6u, b64_len + 1u);
    free(raw);
    return hdr;
}

static bool summa_http_cli__is_redirect_status(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

static bool summa_http_cli__same_origin(const SummaHttpUrl* a, const SummaHttpUrl* b) {
    return a && b && summa_http_cli__eq_ci(a->scheme, b->scheme) && summa_http_cli__eq_ci(a->host, b->host) &&
           a->port == b->port;
}

static SummaHttpClientError summa_http_cli__send_body_buffered_or_stream(SummaHttpTransport*             t,
                                                                         const char*                     body,
                                                                         size_t                          body_len,
                                                                         bool                            use_upload_cb,
                                                                         bool                            is_chunked,
                                                                         int64_t                         ul_total,
                                                                         const SummaHttpClientCallbacks* cbs,
                                                                         void*                           userdata,
                                                                         int                             timeout_ms,
                                                                         uint64_t           total_deadline_ms,
                                                                         const atomic_bool* cancel,
                                                                         SummaHttpClient*   stats_client,
                                                                         uint64_t*          io_ul_now) {
    if (!use_upload_cb) {
        if (!body || body_len == 0u)
            return SUMMA_HTTP_CLIENT_OK;
        if (!is_chunked) {
            SummaHttpClientError we =
                summa_http_cli__write_all(t, body, body_len, timeout_ms, total_deadline_ms, cancel, stats_client);
            if (we != SUMMA_HTTP_CLIENT_OK)
                return we;
            *io_ul_now += (uint64_t)body_len;
            if (cbs && cbs->on_progress)
                cbs->on_progress(0u, -1, *io_ul_now, ul_total, userdata);
            return SUMMA_HTTP_CLIENT_OK;
        }
        /* Chunked framing for buffered body */
        size_t pos = 0u;
        while (pos < body_len) {
            size_t               chunk = (body_len - pos > 16384u) ? 16384u : (body_len - pos);
            char                 chdr[32];
            int                  chlen = snprintf(chdr, sizeof(chdr), "%zx\r\n", chunk);
            SummaHttpClientError we =
                summa_http_cli__write_all(t, chdr, (size_t)chlen, timeout_ms, total_deadline_ms, cancel, stats_client);
            if (we != SUMMA_HTTP_CLIENT_OK)
                return we;
            we = summa_http_cli__write_all(t, body + pos, chunk, timeout_ms, total_deadline_ms, cancel, stats_client);
            if (we != SUMMA_HTTP_CLIENT_OK)
                return we;
            we = summa_http_cli__write_all(t, "\r\n", 2u, timeout_ms, total_deadline_ms, cancel, stats_client);
            if (we != SUMMA_HTTP_CLIENT_OK)
                return we;
            pos += chunk;
            *io_ul_now += (uint64_t)chunk;
            if (cbs && cbs->on_progress)
                cbs->on_progress(0u, -1, *io_ul_now, ul_total, userdata);
        }
        return summa_http_cli__write_all(t, "0\r\n\r\n", 5u, timeout_ms, total_deadline_ms, cancel, stats_client);
    }

    /* Streaming upload callback: O(16 KiB) RAM */
    uint8_t* ubuf = malloc(16384u);
    if (!ubuf)
        return SUMMA_HTTP_CLIENT_ERR_MEM;

    SummaHttpClientError ret = SUMMA_HTTP_CLIENT_OK;
    for (;;) {
        if (summa_http_cli__is_cancelled(cancel)) {
            ret = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
            break;
        }
        bool    eof = false;
        ssize_t n   = cbs->on_upload_read(ubuf, 16384u, &eof, userdata);
        if (n < 0) {
            ret = SUMMA_HTTP_CLIENT_ERR_ABORTED;
            break;
        }
        if (n > 0) {
            if (is_chunked) {
                char chdr[32];
                int  chlen = snprintf(chdr, sizeof(chdr), "%zx\r\n", (size_t)n);
                ret        = summa_http_cli__write_all(
                    t, chdr, (size_t)chlen, timeout_ms, total_deadline_ms, cancel, stats_client);
                if (ret != SUMMA_HTTP_CLIENT_OK)
                    break;
            }
            ret = summa_http_cli__write_all(t, ubuf, (size_t)n, timeout_ms, total_deadline_ms, cancel, stats_client);
            if (ret != SUMMA_HTTP_CLIENT_OK)
                break;
            if (is_chunked) {
                ret = summa_http_cli__write_all(t, "\r\n", 2u, timeout_ms, total_deadline_ms, cancel, stats_client);
                if (ret != SUMMA_HTTP_CLIENT_OK)
                    break;
            }
            *io_ul_now += (uint64_t)n;
            if (cbs->on_progress)
                cbs->on_progress(0u, -1, *io_ul_now, ul_total, userdata);
        }
        if (eof || n == 0) {
            if (is_chunked)
                ret =
                    summa_http_cli__write_all(t, "0\r\n\r\n", 5u, timeout_ms, total_deadline_ms, cancel, stats_client);
            break;
        }
    }

    free(ubuf);
    return ret;
}

static SummaHttpClientError summa_http_cli__map_deflate_err(SummaDeflateError err) {
    if (err == SUMMA_DEFLATE_ERR_OUTPUT_LIMIT)
        return SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE;
    if (err == SUMMA_DEFLATE_ERR_NOMEM)
        return SUMMA_HTTP_CLIENT_ERR_MEM;
    return SUMMA_HTTP_CLIENT_ERR_DECOMPRESS;
}

static SummaHttpClientError summa_http_cli__maybe_decompress_response(SummaHttpClientResponse* resp,
                                                                      size_t                   max_body_bytes) {
    if (!resp || !resp->body || resp->body_len == 0u)
        return SUMMA_HTTP_CLIENT_OK;

    const char* ce_vals[8];
    size_t      ce_hdrs = summa_http_client_response_header_all(resp, "content-encoding", ce_vals, 8u);
    if (ce_hdrs == 0u)
        return SUMMA_HTTP_CLIENT_OK;
    if (ce_hdrs > 8u)
        return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;

    typedef enum {
        CE_IDENTITY = 0,
        CE_GZIP,
        CE_DEFLATE,
    } CeKind;

    CeKind tokens[8];
    size_t token_count  = 0u;
    bool   needs_decode = false;

    for (size_t i = 0u; i < ce_hdrs; ++i) {
        const char* p = ce_vals[i];
        if (!p)
            continue;
        while (*p != '\0') {
            const char* start = p;
            while (*p != '\0' && *p != ',')
                ++p;
            const char* end = p;
            while (start < end && (*start == ' ' || *start == '\t'))
                ++start;
            while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
                --end;
            if (end > start) {
                if (token_count >= 8u)
                    return SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                size_t tlen = (size_t)(end - start);
                if (summa_http_cli__slice_eq_ci(start, tlen, "identity")) {
                    tokens[token_count++] = CE_IDENTITY;
                } else if (summa_http_cli__slice_eq_ci(start, tlen, "gzip") ||
                           summa_http_cli__slice_eq_ci(start, tlen, "x-gzip")) {
                    tokens[token_count++] = CE_GZIP;
                    needs_decode          = true;
                } else if (summa_http_cli__slice_eq_ci(start, tlen, "deflate")) {
                    tokens[token_count++] = CE_DEFLATE;
                    needs_decode          = true;
                } else {
                    /* Leave unknown / unsupported encodings (e.g. zstd, br) untouched on caller. */
                    return SUMMA_HTTP_CLIENT_OK;
                }
            }
            if (*p == ',')
                ++p;
        }
    }

    if (token_count == 0u || !needs_decode)
        return SUMMA_HTTP_CLIENT_OK;

    SummaDeflateDecompressOptions dopts = {
        .max_output_bytes = max_body_bytes > 0u ? max_body_bytes : SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_BODY_BYTES,
        .reject_trailing  = false,
    };

    const uint8_t* src       = (const uint8_t*)resp->body;
    size_t         src_len   = resp->body_len;
    uint8_t*       owned     = nullptr;
    size_t         owned_len = 0u;

    for (size_t i = token_count; i > 0u; --i) {
        CeKind kind = tokens[i - 1u];
        if (kind == CE_IDENTITY)
            continue;

        SummaDeflateResult dr = {0};
        if (kind == CE_GZIP) {
            dr = summa_gzip_decompress(src, src_len, &dopts);
        } else {
            dr = summa_zlib_decompress(src, src_len, &dopts);
            if (dr.error == SUMMA_DEFLATE_ERR_CORRUPT) {
                summa_deflate_result_free(&dr);
                dr = summa_deflate_decompress(src, src_len, &dopts);
            }
        }

        if (dr.error != SUMMA_DEFLATE_OK) {
            SummaHttpClientError cerr = summa_http_cli__map_deflate_err(dr.error);
            summa_deflate_result_free(&dr);
            free(owned);
            return cerr;
        }

        free(owned);
        owned     = dr.data;
        owned_len = dr.len;
        src       = owned ? owned : (const uint8_t*)"";
        src_len   = owned_len;
    }

    char* nul_buf = malloc(owned_len + 1u);
    if (!nul_buf) {
        free(owned);
        return SUMMA_HTTP_CLIENT_ERR_MEM;
    }
    if (owned_len > 0u && owned)
        memcpy(nul_buf, owned, owned_len);
    nul_buf[owned_len] = '\0';
    free(owned);

    free(resp->body);
    resp->body     = nul_buf;
    resp->body_len = owned_len;
    return SUMMA_HTTP_CLIENT_OK;
}

static SummaHttpClientError summa_http_cli__perform_internal(SummaHttpClient*                pool_client,
                                                             const SummaHttpClientRequest*   req,
                                                             const SummaHttpClientCallbacks* cbs,
                                                             void*                           userdata,
                                                             const atomic_bool*              extra_cancel,
                                                             SummaHttpClientResponse*        out_resp) {
    SummaHttpClientResponse  local_resp;
    SummaHttpClientResponse* resp = out_resp ? out_resp : &local_resp;
    summa_http_client_response_init(resp);

    if (!req || !req->url || !*req->url) {
        summa_http_cli__set_resp_err(resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "request or URL is null/empty");
        if (cbs && cbs->on_error)
            cbs->on_error(resp->error_code, resp->error_message, userdata);
        if (!out_resp)
            summa_http_client_response_free(resp);
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }

    const atomic_bool* cancel = extra_cancel ? extra_cancel : req->cancel;

    const char* init_method = req->method;
    if (!init_method || !*init_method) {
        init_method =
            (req->method_kind != SUMMA_HTTP_METHOD_UNKNOWN) ? summa_http_method_name(req->method_kind) : "GET";
    }
    if (!init_method || !*init_method) {
        summa_http_cli__set_resp_err(resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "invalid HTTP method");
        if (cbs && cbs->on_error)
            cbs->on_error(resp->error_code, resp->error_message, userdata);
        if (!out_resp)
            summa_http_client_response_free(resp);
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }

    SummaHttpUrl cur_url = {0};
    if (!summa_http_url_parse(req->url, &cur_url)) {
        summa_http_cli__set_resp_err(resp, SUMMA_HTTP_CLIENT_ERR_INVALID_URL, "failed parsing URL");
        if (cbs && cbs->on_error)
            cbs->on_error(resp->error_code, resp->error_message, userdata);
        if (!out_resp)
            summa_http_client_response_free(resp);
        return SUMMA_HTTP_CLIENT_ERR_INVALID_URL;
    }

    int connect_to = req->connect_timeout_ms > 0 ? req->connect_timeout_ms
                                                 : (pool_client && pool_client->cfg.connect_timeout_ms > 0
                                                        ? pool_client->cfg.connect_timeout_ms
                                                        : SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS);
    int read_to    = req->read_timeout_ms > 0 ? req->read_timeout_ms
                                              : (pool_client && pool_client->cfg.read_timeout_ms > 0
                                                     ? pool_client->cfg.read_timeout_ms
                                                     : SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS);
    int total_to =
        req->total_timeout_ms > 0 ? req->total_timeout_ms : (pool_client ? pool_client->cfg.total_timeout_ms : 0);
    int exp100_to =
        req->expect_100_timeout_ms > 0 ? req->expect_100_timeout_ms : SUMMA_HTTP_CLIENT_DEFAULT_EXPECT_100_TIMEOUT_MS;

    int max_redir = SUMMA_HTTP_CLIENT_DEFAULT_MAX_REDIRECTS;
    if (req->disable_redirects || req->max_redirects < 0)
        max_redir = 0;
    else if (req->max_redirects > 0)
        max_redir = req->max_redirects;
    else if (pool_client && pool_client->cfg.max_redirects > 0)
        max_redir = pool_client->cfg.max_redirects;

    size_t max_hdr_bytes  = req->max_response_header_bytes > 0u ? req->max_response_header_bytes
                                                                : SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_HEADER_BYTES;
    size_t max_body_bytes = req->max_response_body_bytes > 0u ? req->max_response_body_bytes
                                                              : SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_BODY_BYTES;

    SummaHttpDialFn dial_fn = req->dial_fn ? req->dial_fn
                                           : (pool_client && pool_client->cfg.dial_fn ? pool_client->cfg.dial_fn
                                                                                      : summa_http_transport_dial_tcp);
    void*           dial_ctx = req->dial_fn ? req->dial_ctx : (pool_client ? pool_client->cfg.dial_ctx : nullptr);

    uint64_t total_deadline = (total_to > 0) ? (summa_http_cli__now_ms() + (uint64_t)total_to) : 0u;

    char*       cur_method      = summa_http_cli__strdup(init_method);
    const char* cur_body        = req->body;
    size_t      cur_body_len    = req->body_len;
    bool        use_upload_cb   = (cbs != nullptr && cbs->on_upload_read != nullptr);
    bool        auto_decompress = !req->disable_auto_decompress &&
                                  !(pool_client && pool_client->cfg.disable_auto_decompress) &&
                                  (cbs == nullptr || cbs->on_body_chunk == nullptr);
    bool        drop_body_hdr   = false;
    bool        strip_auth      = false;
    int         redir_count     = 0;

    SummaHttpClientError final_err = SUMMA_HTTP_CLIENT_OK;
    if (!cur_method) {
        final_err = SUMMA_HTTP_CLIENT_ERR_MEM;
        summa_http_cli__set_resp_err(resp, final_err, "out of memory");
        goto done;
    }

    for (;;) {
        if (summa_http_cli__is_cancelled(cancel)) {
            final_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
            summa_http_cli__set_resp_err(resp, final_err, "request cancelled");
            goto done;
        }
        if (strcmp(cur_url.scheme, "http") != 0 &&
            !(strcmp(cur_url.scheme, "https") == 0 && dial_fn != summa_http_transport_dial_tcp)) {
            final_err = SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME;
            summa_http_cli__set_resp_err(resp, final_err, "only http:// scheme is supported without TLS transport");
            goto done;
        }

        char* origin_key = summa_http_url_origin_key(&cur_url);
        char* host_hdr   = summa_http_url_host_header(&cur_url);
        if (!origin_key || !host_hdr) {
            free(origin_key);
            free(host_hdr);
            final_err = SUMMA_HTTP_CLIENT_ERR_MEM;
            summa_http_cli__set_resp_err(resp, final_err, "out of memory");
            goto done;
        }

        bool    has_body_to_send = use_upload_cb || (cur_body != nullptr && cur_body_len > 0u);
        bool    is_chunked_up    = false;
        int64_t ul_total         = 0;
        if (use_upload_cb) {
            is_chunked_up = req->chunked_upload || (req->upload_content_length < 0);
            ul_total      = is_chunked_up ? -1 : req->upload_content_length;
        } else if (has_body_to_send) {
            is_chunked_up = req->chunked_upload;
            ul_total      = is_chunked_up ? -1 : (int64_t)cur_body_len;
        }

        bool method_normally_has_cl = (strcmp(cur_method, "POST") == 0 || strcmp(cur_method, "PUT") == 0 ||
                                       strcmp(cur_method, "PATCH") == 0 || strcmp(cur_method, "QUERY") == 0);

        /* Build request header block */
        SummaHttpCliBuf req_hdr = {0};
        bool hb_ok = summa_http_cli__buf_append(&req_hdr, cur_method) && summa_http_cli__buf_append(&req_hdr, " ") &&
                     summa_http_cli__buf_append(&req_hdr, cur_url.target ? cur_url.target : "/") &&
                     summa_http_cli__buf_append(&req_hdr, " HTTP/1.1\r\n");

        if (hb_ok && !summa_http_cli__has_header(req->headers, req->header_count, "host")) {
            hb_ok = summa_http_cli__buf_append(&req_hdr, "Host: ") && summa_http_cli__buf_append(&req_hdr, host_hdr) &&
                    summa_http_cli__buf_append(&req_hdr, "\r\n");
        }
        if (hb_ok && !summa_http_cli__has_header(req->headers, req->header_count, "user-agent")) {
            hb_ok = summa_http_cli__buf_append(&req_hdr, "User-Agent: summa-http-client/1.0\r\n");
        }
        if (hb_ok && !summa_http_cli__has_header(req->headers, req->header_count, "accept")) {
            hb_ok = summa_http_cli__buf_append(&req_hdr, "Accept: */*\r\n");
        }
        if (hb_ok && auto_decompress &&
            !summa_http_cli__has_header(req->headers, req->header_count, "accept-encoding") &&
            !summa_http_cli__has_header(req->headers, req->header_count, "range")) {
            hb_ok = summa_http_cli__buf_append(&req_hdr, "Accept-Encoding: gzip, deflate\r\n");
        }
        if (hb_ok && !summa_http_cli__has_header(req->headers, req->header_count, "connection")) {
            bool want_ka = (pool_client != nullptr && !pool_client->cfg.disable_keepalive);
            hb_ok =
                summa_http_cli__buf_append(&req_hdr, want_ka ? "Connection: keep-alive\r\n" : "Connection: close\r\n");
        }
        if (hb_ok && !strip_auth && cur_url.userinfo &&
            !summa_http_cli__has_header(req->headers, req->header_count, "authorization")) {
            char* bauth = summa_http_cli__make_basic_auth(cur_url.userinfo);
            if (bauth) {
                hb_ok = summa_http_cli__buf_append(&req_hdr, "Authorization: ") &&
                        summa_http_cli__buf_append(&req_hdr, bauth) && summa_http_cli__buf_append(&req_hdr, "\r\n");
                free(bauth);
            }
        }
        if (hb_ok && pool_client && pool_client->jar &&
            !summa_http_cli__has_header(req->headers, req->header_count, "cookie")) {
            char* cval = summa_http_cookie_jar_build_header(pool_client->jar, &cur_url);
            if (cval) {
                hb_ok = summa_http_cli__buf_append(&req_hdr, "Cookie: ") &&
                        summa_http_cli__buf_append(&req_hdr, cval) && summa_http_cli__buf_append(&req_hdr, "\r\n");
                free(cval);
            }
        }

        bool has_user_cl     = false;
        bool has_user_te     = false;
        bool has_user_expect = false;
        for (size_t i = 0u; hb_ok && i < req->header_count; ++i) {
            const char* k = req->headers[i].name;
            const char* v = req->headers[i].value;
            if (!k || !*k || !v)
                continue;
            if (drop_body_hdr &&
                (summa_http_cli__eq_ci(k, "content-type") || summa_http_cli__eq_ci(k, "content-length") ||
                 summa_http_cli__eq_ci(k, "transfer-encoding"))) {
                continue;
            }
            if (strip_auth && (summa_http_cli__eq_ci(k, "authorization") || summa_http_cli__eq_ci(k, "cookie")))
                continue;
            if (summa_http_cli__eq_ci(k, "content-length"))
                has_user_cl = true;
            else if (summa_http_cli__eq_ci(k, "transfer-encoding"))
                has_user_te = true;
            else if (summa_http_cli__eq_ci(k, "expect"))
                has_user_expect = true;

            hb_ok = summa_http_cli__buf_append_sanitized(&req_hdr, k) && summa_http_cli__buf_append(&req_hdr, ": ") &&
                    summa_http_cli__buf_append_sanitized(&req_hdr, v) && summa_http_cli__buf_append(&req_hdr, "\r\n");
        }

        if (hb_ok && !has_user_cl && !has_user_te) {
            if (is_chunked_up) {
                hb_ok = summa_http_cli__buf_append(&req_hdr, "Transfer-Encoding: chunked\r\n");
            } else if (use_upload_cb && req->upload_content_length >= 0) {
                char clbuf[64];
                snprintf(clbuf, sizeof(clbuf), "Content-Length: %" PRId64 "\r\n", req->upload_content_length);
                hb_ok = summa_http_cli__buf_append(&req_hdr, clbuf);
            } else if (has_body_to_send || method_normally_has_cl) {
                char clbuf[64];
                snprintf(clbuf, sizeof(clbuf), "Content-Length: %zu\r\n", has_body_to_send ? cur_body_len : 0u);
                hb_ok = summa_http_cli__buf_append(&req_hdr, clbuf);
            }
        }

        bool use_expect_100 = req->expect_100_continue && has_body_to_send;
        if (hb_ok && use_expect_100 && !has_user_expect)
            hb_ok = summa_http_cli__buf_append(&req_hdr, "Expect: 100-continue\r\n");
        if (hb_ok)
            hb_ok = summa_http_cli__buf_append(&req_hdr, "\r\n");

        free(host_hdr);
        if (!hb_ok) {
            summa_http_cli__buf_free(&req_hdr);
            free(origin_key);
            final_err = SUMMA_HTTP_CLIENT_ERR_MEM;
            summa_http_cli__set_resp_err(resp, final_err, "out of memory");
            goto done;
        }

        /* Attempt exchange (with 1 automatic retry if a reused pooled connection went stale). */
        SummaHttpTransport   transport       = {.vtable = nullptr, .userdata = nullptr, .fd = -1};
        SummaHttpCliRxBuf    rx              = {0};
        SummaHttpClientError hop_err         = SUMMA_HTTP_CLIENT_OK;
        bool                 early_final_hdr = false;
        uint64_t             ul_now          = 0u;

        for (int attempt = 0; attempt < 2; ++attempt) {
            bool reused = (attempt == 0) && summa_http_cli__pool_acquire(pool_client, origin_key, &transport);
            if (!reused) {
                int cto = summa_http_cli__effective_timeout(connect_to, total_deadline);
                if (total_deadline > 0u && cto == 0) {
                    hop_err = SUMMA_HTTP_CLIENT_ERR_TIMEOUT;
                    break;
                }
                hop_err = dial_fn(&cur_url, cto, cancel, dial_ctx, &transport);
                if (hop_err != SUMMA_HTTP_CLIENT_OK)
                    break;
            }

            hop_err = summa_http_cli__write_all(
                &transport, req_hdr.data, req_hdr.len, read_to, total_deadline, cancel, pool_client);
            if (hop_err != SUMMA_HTTP_CLIENT_OK) {
                summa_http_transport_close(&transport);
                if (reused && attempt == 0 && !use_upload_cb)
                    continue;
                break;
            }

            bool send_body  = has_body_to_send;
            early_final_hdr = false;
            if (use_expect_100) {
                int e100 = summa_http_cli__effective_timeout(exp100_to, total_deadline);
                int pr   = transport.vtable->poll_wait(&transport, SUMMA_HTTP_TRANSPORT_POLL_READ, e100, cancel);
                if (pr == -3) {
                    hop_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
                    summa_http_transport_close(&transport);
                    break;
                }
                if (pr > 0) {
                    hop_err = summa_http_cli__read_response_headers(
                        &transport, &rx, max_hdr_bytes, read_to, total_deadline, cancel, pool_client, true, resp);
                    if (hop_err != SUMMA_HTTP_CLIENT_OK) {
                        summa_http_transport_close(&transport);
                        if (reused && attempt == 0 && !use_upload_cb) {
                            summa_http_cli__rx_free(&rx);
                            continue;
                        }
                        break;
                    }
                    if (resp->status == 100) {
                        send_body = true;
                    } else if (resp->status >= 200) {
                        /* Server rejected early (e.g. 401/413/417) — skip sending body. */
                        send_body       = false;
                        early_final_hdr = true;
                    }
                }
                /* If pr == 0 (timeout): per RFC 9110 §10.1.1, proceed to send body. */
            }

            if (send_body) {
                hop_err = summa_http_cli__send_body_buffered_or_stream(&transport,
                                                                       cur_body,
                                                                       cur_body_len,
                                                                       use_upload_cb,
                                                                       is_chunked_up,
                                                                       ul_total,
                                                                       cbs,
                                                                       userdata,
                                                                       read_to,
                                                                       total_deadline,
                                                                       cancel,
                                                                       pool_client,
                                                                       &ul_now);
                if (hop_err != SUMMA_HTTP_CLIENT_OK) {
                    summa_http_transport_close(&transport);
                    if (reused && attempt == 0 && !use_upload_cb && ul_now == 0u) {
                        summa_http_cli__rx_free(&rx);
                        continue;
                    }
                    break;
                }
            }

            if (!early_final_hdr) {
                hop_err = summa_http_cli__read_response_headers(
                    &transport, &rx, max_hdr_bytes, read_to, total_deadline, cancel, pool_client, false, resp);
                if (hop_err != SUMMA_HTTP_CLIENT_OK) {
                    summa_http_transport_close(&transport);
                    if (reused && attempt == 0 && !use_upload_cb) {
                        summa_http_cli__rx_free(&rx);
                        continue;
                    }
                    break;
                }
            }
            break;
        }

        summa_http_cli__buf_free(&req_hdr);

        if (hop_err != SUMMA_HTTP_CLIENT_OK) {
            summa_http_cli__rx_free(&rx);
            summa_http_transport_close(&transport);
            free(origin_key);
            final_err = hop_err;
            summa_http_cli__set_resp_err(resp, final_err, summa_http_client_error_name(final_err));
            goto done;
        }

        /* Ingest Set-Cookie headers into client cookie jar if active. */
        if (pool_client && pool_client->jar) {
            for (size_t i = 0u; i < resp->header_count; ++i) {
                if (resp->headers[i].name && summa_http_cli__eq_ci(resp->headers[i].name, "set-cookie") &&
                    resp->headers[i].value) {
                    (void)summa_http_cookie_jar_ingest_header(pool_client->jar, &cur_url, resp->headers[i].value);
                }
            }
        }

        const char* location      = summa_http_client_response_header(resp, "location");
        bool        will_redirect = (summa_http_cli__is_redirect_status(resp->status) && location != nullptr &&
                                     *location != '\0' && max_redir > 0);
        if (will_redirect && redir_count >= max_redir) {
            summa_http_cli__rx_free(&rx);
            summa_http_transport_close(&transport);
            free(origin_key);
            final_err = SUMMA_HTTP_CLIENT_ERR_TOO_MANY_REDIRECTS;
            summa_http_cli__set_resp_err(resp, final_err, "maximum redirect count exceeded");
            goto done;
        }

        /* Emit header/status callbacks on final (non-redirect) response. */
        if (!will_redirect && cbs) {
            if (cbs->on_status)
                cbs->on_status(resp->status, resp->reason, resp->version, userdata);
            if (cbs->on_header) {
                for (size_t i = 0u; i < resp->header_count; ++i)
                    cbs->on_header(resp->headers[i].name, resp->headers[i].value, userdata);
            }
        }

        /* Determine response body framing per RFC 9112 §6.3. */
        bool no_body = (strcmp(cur_method, "HEAD") == 0) || (resp->status >= 100 && resp->status <= 199) ||
                       resp->status == 204 || resp->status == 304;

        bool is_chunked_rx = false;
        for (size_t i = 0u; i < resp->header_count; ++i) {
            if (resp->headers[i].name && summa_http_cli__eq_ci(resp->headers[i].name, "transfer-encoding") &&
                resp->headers[i].value && summa_http_cli__csv_has_token_ci(resp->headers[i].value, "chunked")) {
                is_chunked_rx = true;
                break;
            }
        }

        bool     has_cl = false;
        uint64_t cl_val = 0u;
        if (!no_body && !is_chunked_rx) {
            const char* cl_vals[8];
            size_t      cl_cnt = summa_http_client_response_header_all(resp, "content-length", cl_vals, 8u);
            if (cl_cnt > 0u) {
                if (!summa_http_cli__parse_u64_strict(cl_vals[0], &cl_val)) {
                    summa_http_cli__rx_free(&rx);
                    summa_http_transport_close(&transport);
                    free(origin_key);
                    final_err = SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                    summa_http_cli__set_resp_err(resp, final_err, "invalid Content-Length header");
                    goto done;
                }
                size_t chk = (cl_cnt < 8u) ? cl_cnt : 8u;
                for (size_t i = 1u; i < chk; ++i) {
                    uint64_t other = 0u;
                    if (!summa_http_cli__parse_u64_strict(cl_vals[i], &other) || other != cl_val) {
                        summa_http_cli__rx_free(&rx);
                        summa_http_transport_close(&transport);
                        free(origin_key);
                        final_err = SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                        summa_http_cli__set_resp_err(resp, final_err, "conflicting Content-Length headers");
                        goto done;
                    }
                }
                has_cl = true;
            }
        }

        /* Determine keep-alive eligibility. */
        bool server_wants_close = false;
        bool server_wants_ka    = false;
        for (size_t i = 0u; i < resp->header_count; ++i) {
            if (resp->headers[i].name && summa_http_cli__eq_ci(resp->headers[i].name, "connection") &&
                resp->headers[i].value) {
                if (summa_http_cli__csv_has_token_ci(resp->headers[i].value, "close"))
                    server_wants_close = true;
                if (summa_http_cli__csv_has_token_ci(resp->headers[i].value, "keep-alive"))
                    server_wants_ka = true;
            }
        }
        bool is_http_1_0 = (resp->version && strncmp(resp->version, "HTTP/1.0", 8u) == 0);
        bool reusable    = (pool_client != nullptr && !pool_client->cfg.disable_keepalive) && !early_final_hdr &&
                           !server_wants_close && (!is_http_1_0 || server_wants_ka) &&
                           (no_body || is_chunked_rx || has_cl);

        bool want_buffer =
            !will_redirect && (cbs == nullptr || cbs->on_body_chunk == nullptr || req->buffer_body_with_callback);

        SummaHttpCliBodySink sink = {
            .emit_cb        = !will_redirect,
            .cbs            = cbs,
            .userdata       = userdata,
            .buffer_body    = want_buffer,
            .max_body_bytes = max_body_bytes,
            .buf            = {0},
            .dl_now         = 0u,
            .dl_total       = no_body ? 0 : (has_cl ? (int64_t)cl_val : -1),
            .ul_now         = ul_now,
            .ul_total       = ul_total,
        };

        SummaHttpClientError body_err = SUMMA_HTTP_CLIENT_OK;
        if (no_body) {
            /* Nothing to read for HEAD / 204 / 304 / 1xx. */
        } else if (is_chunked_rx) {
            body_err = summa_http_cli__read_chunked_body(
                &transport, &rx, read_to, total_deadline, cancel, pool_client, &sink);
        } else if (has_cl) {
            if (want_buffer && max_body_bytes > 0u && cl_val > max_body_bytes) {
                body_err = SUMMA_HTTP_CLIENT_ERR_RESPONSE_TOO_LARGE;
            } else {
                uint64_t rem = cl_val;
                while (rem > 0u) {
                    if (rx.pos < rx.len) {
                        size_t avail = rx.len - rx.pos;
                        size_t take  = ((uint64_t)avail < rem) ? avail : (size_t)rem;
                        body_err     = summa_http_cli__body_sink_push(&sink, (const char*)(rx.data + rx.pos), take);
                        rx.pos += take;
                        rem -= (uint64_t)take;
                        if (body_err != SUMMA_HTTP_CLIENT_OK)
                            break;
                    } else {
                        bool eof = false;
                        body_err = summa_http_cli__rx_fill(
                            &transport, &rx, read_to, total_deadline, cancel, pool_client, &eof);
                        if (body_err != SUMMA_HTTP_CLIENT_OK)
                            break;
                        if (eof) {
                            body_err = SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                            break;
                        }
                    }
                }
            }
        } else {
            /* Close-delimited body until EOF */
            reusable = false;
            if (!will_redirect) {
                for (;;) {
                    if (rx.pos < rx.len) {
                        size_t avail = rx.len - rx.pos;
                        body_err     = summa_http_cli__body_sink_push(&sink, (const char*)(rx.data + rx.pos), avail);
                        rx.pos       = rx.len;
                        if (body_err != SUMMA_HTTP_CLIENT_OK)
                            break;
                    }
                    bool eof = false;
                    body_err =
                        summa_http_cli__rx_fill(&transport, &rx, read_to, total_deadline, cancel, pool_client, &eof);
                    if (body_err != SUMMA_HTTP_CLIENT_OK || eof)
                        break;
                }
            }
        }

        /* If unread bytes remain or body errored, do not reuse connection. */
        if (body_err != SUMMA_HTTP_CLIENT_OK || rx.pos < rx.len)
            reusable = false;

        summa_http_cli__rx_free(&rx);
        if (reusable)
            summa_http_cli__pool_release(pool_client, origin_key, &transport);
        else
            summa_http_transport_close(&transport);
        free(origin_key);

        if (body_err != SUMMA_HTTP_CLIENT_OK) {
            summa_http_cli__buf_free(&sink.buf);
            final_err = body_err;
            summa_http_cli__set_resp_err(resp, final_err, summa_http_client_error_name(final_err));
            goto done;
        }

        if (will_redirect) {
            summa_http_cli__buf_free(&sink.buf);
            SummaHttpUrl next_url = {0};
            if (!summa_http_url_resolve(&cur_url, location, &next_url)) {
                final_err = SUMMA_HTTP_CLIENT_ERR_INVALID_URL;
                summa_http_cli__set_resp_err(resp, final_err, "invalid redirect Location URL");
                goto done;
            }
            if (!summa_http_cli__same_origin(&cur_url, &next_url))
                strip_auth = true;

            int st = resp->status;
            if (st == 303) {
                if (strcmp(cur_method, "HEAD") != 0) {
                    free(cur_method);
                    cur_method = summa_http_cli__strdup("GET");
                }
                cur_body      = nullptr;
                cur_body_len  = 0u;
                use_upload_cb = false;
                drop_body_hdr = true;
            } else if ((st == 301 || st == 302) && strcmp(cur_method, "POST") == 0) {
                free(cur_method);
                cur_method    = summa_http_cli__strdup("GET");
                cur_body      = nullptr;
                cur_body_len  = 0u;
                use_upload_cb = false;
                drop_body_hdr = true;
            } else if (st == 307 || st == 308) {
                /* Preserve method + body! */
                if (use_upload_cb) {
                    summa_http_url_free(&next_url);
                    final_err = SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
                    summa_http_cli__set_resp_err(
                        resp, final_err, "cannot replay non-rewindable upload stream on 307/308");
                    goto done;
                }
            }

            summa_http_url_free(&cur_url);
            cur_url = next_url;
            redir_count++;
            if (!cur_method) {
                final_err = SUMMA_HTTP_CLIENT_ERR_MEM;
                summa_http_cli__set_resp_err(resp, final_err, "out of memory");
                goto done;
            }
            continue;
        }

        /* Final response completed! */
        free(resp->body);
        if (want_buffer) {
            if (sink.buf.data) {
                resp->body     = sink.buf.data;
                resp->body_len = sink.buf.len;
            } else {
                resp->body     = summa_http_cli__strdup("");
                resp->body_len = 0u;
            }
            if (!no_body && auto_decompress && resp->body && resp->body_len > 0u) {
                SummaHttpClientError dec_err = summa_http_cli__maybe_decompress_response(resp, max_body_bytes);
                if (dec_err != SUMMA_HTTP_CLIENT_OK) {
                    free(resp->body);
                    resp->body     = nullptr;
                    resp->body_len = 0u;
                    final_err      = dec_err;
                    summa_http_cli__set_resp_err(resp, final_err, summa_http_client_error_name(final_err));
                    goto done;
                }
            }
        } else {
            summa_http_cli__buf_free(&sink.buf);
            resp->body     = nullptr;
            resp->body_len = 0u;
        }
        free(resp->effective_url);
        resp->effective_url    = summa_http_url_format(&cur_url);
        resp->redirect_count   = redir_count;
        resp->error_code       = SUMMA_HTTP_CLIENT_OK;
        resp->error_message[0] = '\0';
        final_err              = SUMMA_HTTP_CLIENT_OK;
        break;
    }

done:
    free(cur_method);
    summa_http_url_free(&cur_url);

    if (final_err == SUMMA_HTTP_CLIENT_OK) {
        if (cbs && cbs->on_complete)
            cbs->on_complete(resp, userdata);
    } else {
        if (cbs && cbs->on_error)
            cbs->on_error(final_err, resp->error_message, userdata);
    }

    if (!out_resp)
        summa_http_client_response_free(resp);
    return final_err;
}

/* ── One-Shot Public API & Shortcuts ──────────────────────────────────────── */

SummaHttpClientError summa_http_client_perform(const SummaHttpClientRequest*   req,
                                               const SummaHttpClientCallbacks* cbs,
                                               void*                           userdata,
                                               SummaHttpClientResponse*        out_resp) {
    return summa_http_cli__perform_internal(nullptr, req, cbs, userdata, nullptr, out_resp);
}

static SummaHttpClientError summa_http_cli__shortcut_with_ct(const char*              method,
                                                             const char*              url,
                                                             const char*              content_type,
                                                             const char*              body,
                                                             size_t                   body_len,
                                                             const SummaHttpHeader*   headers,
                                                             size_t                   header_count,
                                                             SummaHttpClientResponse* out_resp) {
    SummaHttpHeader* merged = nullptr;
    size_t           mcount = header_count;
    bool             add_ct = (content_type != nullptr && *content_type != '\0') &&
                              !summa_http_cli__has_header(headers, header_count, "content-type");
    if (add_ct) {
        merged = malloc((header_count + 1u) * sizeof(*merged));
        if (!merged) {
            if (out_resp) {
                summa_http_client_response_init(out_resp);
                summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_MEM, "out of memory");
            }
            return SUMMA_HTTP_CLIENT_ERR_MEM;
        }
        if (header_count > 0u && headers)
            memcpy(merged, headers, header_count * sizeof(*merged));
        merged[header_count].name  = (char*)(uintptr_t)"Content-Type";
        merged[header_count].value = (char*)(uintptr_t)content_type;
        mcount                     = header_count + 1u;
    }

    SummaHttpClientRequest req = summa_http_client_request_default();
    req.method                 = method;
    req.url                    = url;
    req.headers                = add_ct ? merged : headers;
    req.header_count           = mcount;
    req.body                   = body;
    req.body_len               = body_len;

    SummaHttpClientError err = summa_http_client_perform(&req, nullptr, nullptr, out_resp);
    free(merged);
    return err;
}

SummaHttpClientError summa_http_client_get(const char*              url,
                                           const SummaHttpHeader*   headers,
                                           size_t                   header_count,
                                           SummaHttpClientResponse* out_resp) {
    return summa_http_cli__shortcut_with_ct("GET", url, nullptr, nullptr, 0u, headers, header_count, out_resp);
}

SummaHttpClientError summa_http_client_head(const char*              url,
                                            const SummaHttpHeader*   headers,
                                            size_t                   header_count,
                                            SummaHttpClientResponse* out_resp) {
    return summa_http_cli__shortcut_with_ct("HEAD", url, nullptr, nullptr, 0u, headers, header_count, out_resp);
}

SummaHttpClientError summa_http_client_post(const char*              url,
                                            const char*              content_type,
                                            const char*              body,
                                            size_t                   body_len,
                                            const SummaHttpHeader*   headers,
                                            size_t                   header_count,
                                            SummaHttpClientResponse* out_resp) {
    return summa_http_cli__shortcut_with_ct(
        "POST", url, content_type, body, body_len, headers, header_count, out_resp);
}

SummaHttpClientError summa_http_client_put(const char*              url,
                                           const char*              content_type,
                                           const char*              body,
                                           size_t                   body_len,
                                           const SummaHttpHeader*   headers,
                                           size_t                   header_count,
                                           SummaHttpClientResponse* out_resp) {
    return summa_http_cli__shortcut_with_ct("PUT", url, content_type, body, body_len, headers, header_count, out_resp);
}

SummaHttpClientError summa_http_client_delete(const char*              url,
                                              const SummaHttpHeader*   headers,
                                              size_t                   header_count,
                                              SummaHttpClientResponse* out_resp) {
    return summa_http_cli__shortcut_with_ct("DELETE", url, nullptr, nullptr, 0u, headers, header_count, out_resp);
}

SummaHttpClientError summa_http_client_query(const char*              url,
                                             const char*              content_type,
                                             const char*              body,
                                             size_t                   body_len,
                                             const SummaHttpHeader*   headers,
                                             size_t                   header_count,
                                             SummaHttpClientResponse* out_resp) {
    bool has_ct = !summa_http_cli__is_blank(content_type);
    if (!has_ct) {
        for (size_t i = 0u; i < header_count; ++i) {
            if (headers[i].name && summa_http_cli__eq_ci(headers[i].name, "content-type") &&
                !summa_http_cli__is_blank(headers[i].value)) {
                has_ct = true;
                break;
            }
        }
    }
    if (!has_ct) {
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp,
                                         SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE,
                                         "QUERY request requires a non-empty Content-Type header (RFC 10008)");
        }
        return SUMMA_HTTP_CLIENT_ERR_MISSING_CONTENT_TYPE;
    }
    return summa_http_cli__shortcut_with_ct(
        "QUERY", url, content_type, body, body_len, headers, header_count, out_resp);
}

SummaHttpClientError summa_http_client_post_json(const char*              url,
                                                 const SummaJsonValue*    json_body,
                                                 const SummaHttpHeader*   headers,
                                                 size_t                   header_count,
                                                 SummaHttpClientResponse* out_resp) {
    if (!json_body) {
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "null json_body");
        }
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    SummaJsonStringResult sr = summa_json_stringify(json_body, false);
    if (!sr.ok) {
        summa_json_free_string(&sr);
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_JSON, "failed serializing JSON body");
        }
        return SUMMA_HTTP_CLIENT_ERR_JSON;
    }
    SummaHttpClientError err = summa_http_client_post(
        url, SUMMA_HTTP_JSON_CONTENT_TYPE, sr.data ? sr.data : "", sr.len, headers, header_count, out_resp);
    summa_json_free_string(&sr);
    return err;
}

SummaHttpClientError summa_http_client_query_json(const char*              url,
                                                  const SummaJsonValue*    json_body,
                                                  const SummaHttpHeader*   headers,
                                                  size_t                   header_count,
                                                  SummaHttpClientResponse* out_resp) {
    if (!json_body) {
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "null json_body");
        }
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    SummaJsonStringResult sr = summa_json_stringify(json_body, false);
    if (!sr.ok) {
        summa_json_free_string(&sr);
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_JSON, "failed serializing JSON query body");
        }
        return SUMMA_HTTP_CLIENT_ERR_JSON;
    }
    SummaHttpClientError err = summa_http_client_query(
        url, SUMMA_HTTP_JSON_CONTENT_TYPE, sr.data ? sr.data : "", sr.len, headers, header_count, out_resp);
    summa_json_free_string(&sr);
    return err;
}

SummaHttpClientError summa_http_client_post_form(const char*               url,
                                                 const SummaHttpFormField* fields,
                                                 size_t                    field_count,
                                                 const SummaHttpHeader*    headers,
                                                 size_t                    header_count,
                                                 SummaHttpClientResponse*  out_resp) {
    char*  encoded = nullptr;
    size_t enc_len = 0u;
    if (!summa_http_form_encode(fields, field_count, &encoded, &enc_len)) {
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "failed encoding form fields");
        }
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    SummaHttpClientError err = summa_http_client_post(
        url, "application/x-www-form-urlencoded", encoded, enc_len, headers, header_count, out_resp);
    free(encoded);
    return err;
}

SummaHttpClientError summa_http_client_post_multipart(const char*                   url,
                                                      const SummaHttpMultipartPart* parts,
                                                      size_t                        part_count,
                                                      const SummaHttpHeader*        headers,
                                                      size_t                        header_count,
                                                      SummaHttpClientResponse*      out_resp) {
    char*  boundary = nullptr;
    char*  body     = nullptr;
    size_t body_len = 0u;
    if (!summa_http_multipart_encode(parts, part_count, nullptr, &boundary, &body, &body_len)) {
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(
                out_resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "failed encoding multipart body");
        }
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    char ct[160];
    snprintf(ct, sizeof(ct), "multipart/form-data; boundary=%s", boundary);
    SummaHttpClientError err = summa_http_client_post(url, ct, body, body_len, headers, header_count, out_resp);
    free(boundary);
    free(body);
    return err;
}

static bool summa_http_cli__download_file_cb(const char* data, size_t len, void* ctx) {
    FILE* f = ctx;
    return f != nullptr && fwrite(data, 1u, len, f) == len;
}

SummaHttpClientError summa_http_client_download_file(const char*              url,
                                                     FILE*                    out_file,
                                                     const SummaHttpHeader*   headers,
                                                     size_t                   header_count,
                                                     SummaHttpClientResponse* out_resp) {
    if (!out_file) {
        if (out_resp) {
            summa_http_client_response_init(out_resp);
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_INVALID_ARG, "null out_file");
        }
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    }
    SummaHttpClientRequest req = summa_http_client_request_default();
    req.method                 = "GET";
    req.url                    = url;
    req.headers                = headers;
    req.header_count           = header_count;

    SummaHttpClientCallbacks cbs = {
        .on_body_chunk = summa_http_cli__download_file_cb,
    };
    SummaHttpClientError err = summa_http_client_perform(&req, &cbs, out_file, out_resp);
    if (err == SUMMA_HTTP_CLIENT_OK && fflush(out_file) != 0) {
        if (out_resp)
            summa_http_cli__set_resp_err(out_resp, SUMMA_HTTP_CLIENT_ERR_IO, "fflush failed on download file");
        return SUMMA_HTTP_CLIENT_ERR_IO;
    }
    return err;
}

/* ── Threaded Callback-Driven Pool Client ─────────────────────────────────── */

struct SummaHttpClientRequestHandle {
    atomic_size_t            refs;
    atomic_bool              cancelled;
    summa_wp_mutex_t         mu;
    summa_wp_cond_t          cv;
    bool                     done;
    bool                     resp_moved;
    SummaHttpClient*         client;
    SummaHttpClientRequest   req_copy;
    char*                    owned_method;
    char*                    owned_url;
    SummaHttpHeader*         owned_headers;
    size_t                   owned_header_count;
    char*                    owned_body;
    SummaHttpClientCallbacks cbs;
    bool                     has_cbs;
    void*                    userdata;
    SummaHttpClientResponse  resp;
};

static void summa_http_cli__handle_release(SummaHttpClientRequestHandle* h) {
    if (!h)
        return;
    if (atomic_fetch_sub_explicit(&h->refs, 1u, memory_order_acq_rel) == 1u) {
        free(h->owned_method);
        free(h->owned_url);
        for (size_t i = 0u; i < h->owned_header_count; ++i) {
            free(h->owned_headers[i].name);
            free(h->owned_headers[i].value);
        }
        free(h->owned_headers);
        free(h->owned_body);
        summa_http_client_response_free(&h->resp);
        summa_http_cli__cv_destroy(&h->cv);
        summa_http_cli__mu_destroy(&h->mu);
        free(h);
    }
}

SummaHttpClientConfig summa_http_client_config_default(void) {
    return (SummaHttpClientConfig){
        .thread_count            = 4u,
        .queue_capacity          = 0u,
        .max_idle_per_host       = SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_PER_HOST,
        .max_idle_total          = SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_TOTAL,
        .idle_timeout_ms         = SUMMA_HTTP_CLIENT_DEFAULT_IDLE_TIMEOUT_MS,
        .connect_timeout_ms      = SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS,
        .read_timeout_ms         = SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS,
        .total_timeout_ms        = 0,
        .max_redirects           = SUMMA_HTTP_CLIENT_DEFAULT_MAX_REDIRECTS,
        .enable_cookies          = false,
        .disable_keepalive       = false,
        .disable_auto_decompress = false,
        .dial_fn                 = nullptr,
        .dial_ctx                = nullptr,
    };
}

SummaHttpClient* summa_http_client_create(const SummaHttpClientConfig* cfg) {
    SummaHttpClientConfig c = cfg ? *cfg : summa_http_client_config_default();
    if (c.thread_count == 0u)
        c.thread_count = 4u;
    if (c.max_idle_per_host == 0u)
        c.max_idle_per_host = SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_PER_HOST;
    if (c.max_idle_total == 0u)
        c.max_idle_total = SUMMA_HTTP_CLIENT_DEFAULT_MAX_IDLE_TOTAL;
    if (c.idle_timeout_ms <= 0)
        c.idle_timeout_ms = SUMMA_HTTP_CLIENT_DEFAULT_IDLE_TIMEOUT_MS;
    if (c.connect_timeout_ms <= 0)
        c.connect_timeout_ms = SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS;
    if (c.read_timeout_ms <= 0)
        c.read_timeout_ms = SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS;
    if (c.max_redirects == 0)
        c.max_redirects = SUMMA_HTTP_CLIENT_DEFAULT_MAX_REDIRECTS;

    SummaHttpClient* client = calloc(1u, sizeof(*client));
    if (!client)
        return nullptr;
    client->cfg = c;
    atomic_init(&client->shutting_down, false);
    atomic_init(&client->active, 0u);
    atomic_init(&client->completed, 0u);
    atomic_init(&client->failed, 0u);
    atomic_init(&client->bytes_rx, 0u);
    atomic_init(&client->bytes_tx, 0u);
    summa_http_cli__mu_init(&client->conn_mu);

    if (c.enable_cookies) {
        client->jar = summa_http_cookie_jar_create();
        if (!client->jar) {
            summa_http_cli__mu_destroy(&client->conn_mu);
            free(client);
            return nullptr;
        }
    }

    SummaWorkerPoolConfig wcfg = summa_worker_pool_config_default();
    wcfg.thread_count          = c.thread_count;
    wcfg.queue_capacity        = c.queue_capacity;
    client->pool               = summa_worker_pool_create(&wcfg);
    if (!client->pool) {
        summa_http_cookie_jar_destroy(client->jar);
        summa_http_cli__mu_destroy(&client->conn_mu);
        free(client);
        return nullptr;
    }
    return client;
}

void summa_http_client_destroy(SummaHttpClient* client) {
    if (!client)
        return;
    atomic_store(&client->shutting_down, true);
    if (client->pool) {
        summa_worker_pool_destroy(client->pool);
        client->pool = nullptr;
    }
    summa_http_cli__mu_lock(&client->conn_mu);
    for (size_t i = 0u; i < client->idle_count; ++i) {
        summa_http_transport_close(&client->idle_conns[i].transport);
        free(client->idle_conns[i].origin_key);
    }
    free(client->idle_conns);
    client->idle_conns = nullptr;
    client->idle_count = 0u;
    client->idle_cap   = 0u;
    summa_http_cli__mu_unlock(&client->conn_mu);

    summa_http_cookie_jar_destroy(client->jar);
    summa_http_cli__mu_destroy(&client->conn_mu);
    free(client);
}

static void summa_http_cli__worker_task(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    SummaHttpClientRequestHandle* h      = userdata;
    SummaHttpClient*              client = h->client;

    SummaHttpClientResponse resp;
    summa_http_client_response_init(&resp);
    SummaHttpClientError err = summa_http_cli__perform_internal(
        client, &h->req_copy, h->has_cbs ? &h->cbs : nullptr, h->userdata, &h->cancelled, &resp);

    if (err == SUMMA_HTTP_CLIENT_OK)
        atomic_fetch_add(&client->completed, 1u);
    else
        atomic_fetch_add(&client->failed, 1u);
    atomic_fetch_sub(&client->active, 1u);

    summa_http_cli__mu_lock(&h->mu);
    h->resp = resp;
    h->done = true;
    summa_http_cli__cv_broadcast(&h->cv);
    summa_http_cli__mu_unlock(&h->mu);

    summa_http_cli__handle_release(h);
}

SummaHttpClientRequestHandle* summa_http_client_submit(SummaHttpClient*                client,
                                                       const SummaHttpClientRequest*   req,
                                                       const SummaHttpClientCallbacks* cbs,
                                                       void*                           userdata) {
    if (!client || !req || !req->url || atomic_load(&client->shutting_down))
        return nullptr;

    SummaHttpClientRequestHandle* h = calloc(1u, sizeof(*h));
    if (!h)
        return nullptr;
    atomic_init(&h->refs, 2u); /* 1 for caller, 1 for worker task */
    atomic_init(&h->cancelled, false);
    summa_http_cli__mu_init(&h->mu);
    summa_http_cli__cv_init(&h->cv);
    h->client   = client;
    h->req_copy = *req;
    if (cbs) {
        h->cbs     = *cbs;
        h->has_cbs = true;
    }
    h->userdata = userdata;

    const char* m =
        (req->method && *req->method)
            ? req->method
            : (req->method_kind != SUMMA_HTTP_METHOD_UNKNOWN ? summa_http_method_name(req->method_kind) : "GET");
    h->owned_method = summa_http_cli__strdup(m);
    h->owned_url    = summa_http_cli__strdup(req->url);
    if (!h->owned_method || !h->owned_url)
        goto fail;
    h->req_copy.method = h->owned_method;
    h->req_copy.url    = h->owned_url;

    if (req->header_count > 0u && req->headers) {
        h->owned_headers = calloc(req->header_count, sizeof(*h->owned_headers));
        if (!h->owned_headers)
            goto fail;
        for (size_t i = 0u; i < req->header_count; ++i) {
            if (req->headers[i].name && req->headers[i].value) {
                h->owned_headers[h->owned_header_count].name  = summa_http_cli__strdup(req->headers[i].name);
                h->owned_headers[h->owned_header_count].value = summa_http_cli__strdup(req->headers[i].value);
                if (!h->owned_headers[h->owned_header_count].name || !h->owned_headers[h->owned_header_count].value)
                    goto fail;
                h->owned_header_count++;
            }
        }
        h->req_copy.headers      = h->owned_headers;
        h->req_copy.header_count = h->owned_header_count;
    } else {
        h->req_copy.headers      = nullptr;
        h->req_copy.header_count = 0u;
    }

    if (req->body && req->body_len > 0u) {
        h->owned_body = summa_http_cli__strdup_n(req->body, req->body_len);
        if (!h->owned_body)
            goto fail;
        h->req_copy.body     = h->owned_body;
        h->req_copy.body_len = req->body_len;
    } else {
        h->req_copy.body     = nullptr;
        h->req_copy.body_len = 0u;
    }

    atomic_fetch_add(&client->active, 1u);
    if (!summa_worker_pool_submit(client->pool, summa_http_cli__worker_task, h, nullptr, SUMMA_WP_PRIO_NORMAL)) {
        atomic_fetch_sub(&client->active, 1u);
        goto fail;
    }
    return h;

fail:
    /* Release both worker ref and caller ref cleanly. */
    atomic_store(&h->refs, 1u);
    summa_http_cli__handle_release(h);
    return nullptr;
}

SummaHttpClientError summa_http_client_wait(SummaHttpClientRequestHandle* handle, SummaHttpClientResponse* out_resp) {
    if (!handle)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;

    summa_http_cli__mu_lock(&handle->mu);
    while (!handle->done)
        summa_http_cli__cv_wait(&handle->cv, &handle->mu);

    SummaHttpClientError err = handle->resp.error_code;
    if (out_resp) {
        summa_http_client_response_init(out_resp);
        if (!handle->resp_moved) {
            *out_resp               = handle->resp;
            handle->resp            = (SummaHttpClientResponse){0};
            handle->resp.error_code = err;
            handle->resp_moved      = true;
        } else {
            out_resp->error_code = err;
        }
    }
    summa_http_cli__mu_unlock(&handle->mu);
    return err;
}

bool summa_http_client_done(SummaHttpClientRequestHandle* handle) {
    if (!handle)
        return false;
    summa_http_cli__mu_lock(&handle->mu);
    const bool done = handle->done;
    summa_http_cli__mu_unlock(&handle->mu);
    return done;
}

bool summa_http_client_cancel(SummaHttpClientRequestHandle* handle) {
    if (!handle)
        return false;
    atomic_store(&handle->cancelled, true);
    return true;
}

void summa_http_client_handle_destroy(SummaHttpClientRequestHandle* handle) {
    summa_http_cli__handle_release(handle);
}

void summa_http_client_wait_all(SummaHttpClient* client) {
    if (!client || !client->pool)
        return;
    summa_worker_pool_drain(client->pool);
}

SummaHttpClientStats summa_http_client_stats(SummaHttpClient* client) {
    SummaHttpClientStats st = {0};
    if (!client)
        return st;
    st.active    = atomic_load(&client->active);
    st.completed = atomic_load(&client->completed);
    st.failed    = atomic_load(&client->failed);
    st.bytes_rx  = atomic_load(&client->bytes_rx);
    st.bytes_tx  = atomic_load(&client->bytes_tx);
    summa_http_cli__mu_lock(&client->conn_mu);
    st.pooled_conns = (uint64_t)client->idle_count;
    summa_http_cli__mu_unlock(&client->conn_mu);
    return st;
}

SummaHttpCookieJar* summa_http_client_cookie_jar(SummaHttpClient* client) {
    return client ? client->jar : nullptr;
}

SummaHttpClientError summa_http_client_perform_pooled(SummaHttpClient*                client,
                                                      const SummaHttpClientRequest*   req,
                                                      const SummaHttpClientCallbacks* cbs,
                                                      void*                           userdata,
                                                      SummaHttpClientResponse*        out_resp) {
    if (!client)
        return summa_http_client_perform(req, cbs, userdata, out_resp);
    atomic_fetch_add(&client->active, 1u);
    SummaHttpClientError err = summa_http_cli__perform_internal(client, req, cbs, userdata, nullptr, out_resp);
    if (err == SUMMA_HTTP_CLIENT_OK)
        atomic_fetch_add(&client->completed, 1u);
    else
        atomic_fetch_add(&client->failed, 1u);
    atomic_fetch_sub(&client->active, 1u);
    return err;
}

/* ── SSE Client ───────────────────────────────────────────────────────────── */

typedef struct SummaHttpCliSseBridge {
    const SummaHttpClientSseConfig* cfg;
    bool                            stopped_by_cb;
} SummaHttpCliSseBridge;

static void summa_http_cli__sse_on_event(const SummaHttpSseEvent* ev, void* raw) {
    SummaHttpCliSseBridge* b = raw;
    if (b->stopped_by_cb)
        return;
    if (b->cfg->on_event && !b->cfg->on_event(ev, b->cfg->userdata))
        b->stopped_by_cb = true;
}

static void summa_http_cli__sse_on_comment(const char* comment, size_t len, void* raw) {
    SummaHttpCliSseBridge* b = raw;
    if (b->stopped_by_cb)
        return;
    if (b->cfg->on_comment)
        b->cfg->on_comment(comment, len, b->cfg->userdata);
}

static bool summa_http_cli__sse_chunk_sink(const char* data, size_t len, void* raw) {
    SummaHttpSseParser* p = raw;
    if (!summa_http_sse_parser_feed(p, data, len))
        return false;
    SummaHttpCliSseBridge* b = p->userdata;
    return !b->stopped_by_cb;
}

SummaHttpClientError summa_http_client_sse_connect(const SummaHttpClientSseConfig* cfg) {
    if (!cfg || !cfg->url || !*cfg->url)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;

    SummaHttpUrl url = {0};
    if (!summa_http_url_parse(cfg->url, &url))
        return SUMMA_HTTP_CLIENT_ERR_INVALID_URL;
    if (strcmp(url.scheme, "http") != 0 && !(strcmp(url.scheme, "https") == 0 && cfg->dial_fn != nullptr)) {
        summa_http_url_free(&url);
        return SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME;
    }

    int connect_to =
        (cfg->connect_timeout_ms > 0) ? cfg->connect_timeout_ms : SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS;
    int     read_to   = cfg->read_timeout_ms; /* 0 = wait indefinitely checking cancel */
    int64_t def_retry = (cfg->default_retry_ms > 0) ? cfg->default_retry_ms : SUMMA_HTTP_CLIENT_DEFAULT_SSE_RETRY_MS;
    SummaHttpDialFn dial_fn = cfg->dial_fn ? cfg->dial_fn : summa_http_transport_dial_tcp;

    SummaHttpCliSseBridge bridge = {.cfg = cfg, .stopped_by_cb = false};
    SummaHttpSseParser    parser;
    summa_http_sse_parser_init(&parser, summa_http_cli__sse_on_event, &bridge);
    if (cfg->on_comment)
        summa_http_sse_parser_set_comment_cb(&parser, summa_http_cli__sse_on_comment, &bridge);

    char* last_id = (cfg->last_event_id && *cfg->last_event_id) ? summa_http_cli__strdup(cfg->last_event_id) : nullptr;
    int   reconnects               = 0;
    SummaHttpClientError final_err = SUMMA_HTTP_CLIENT_OK;

    for (;;) {
        if (summa_http_cli__is_cancelled(cfg->cancel)) {
            final_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
            break;
        }

        SummaHttpTransport      t  = {.vtable = nullptr, .userdata = nullptr, .fd = -1};
        SummaHttpCliRxBuf       rx = {0};
        SummaHttpClientResponse resp;
        summa_http_client_response_init(&resp);

        SummaHttpClientError err = dial_fn(&url, connect_to, cfg->cancel, cfg->dial_ctx, &t);
        if (err == SUMMA_HTTP_CLIENT_OK) {
            char*           host_hdr = summa_http_url_host_header(&url);
            SummaHttpCliBuf req_buf  = {0};
            bool ok = host_hdr != nullptr && summa_http_cli__buf_append(&req_buf, "GET ") &&
                      summa_http_cli__buf_append(&req_buf, url.target ? url.target : "/") &&
                      summa_http_cli__buf_append(&req_buf, " HTTP/1.1\r\nHost: ") &&
                      summa_http_cli__buf_append(&req_buf, host_hdr) &&
                      summa_http_cli__buf_append(&req_buf, "\r\nUser-Agent: summa-http-client/1.0\r\n") &&
                      summa_http_cli__buf_append(&req_buf, "Accept: text/event-stream\r\nCache-Control: no-cache\r\n");
            free(host_hdr);

            if (ok && last_id && *last_id) {
                ok = summa_http_cli__buf_append(&req_buf, "Last-Event-ID: ") &&
                     summa_http_cli__buf_append_sanitized(&req_buf, last_id) &&
                     summa_http_cli__buf_append(&req_buf, "\r\n");
            }
            for (size_t i = 0u; ok && i < cfg->header_count; ++i) {
                const char* k = cfg->headers[i].name;
                const char* v = cfg->headers[i].value;
                if (!k || !*k || !v)
                    continue;
                if (summa_http_cli__eq_ci(k, "accept") || summa_http_cli__eq_ci(k, "last-event-id"))
                    continue;
                ok = summa_http_cli__buf_append_sanitized(&req_buf, k) && summa_http_cli__buf_append(&req_buf, ": ") &&
                     summa_http_cli__buf_append_sanitized(&req_buf, v) && summa_http_cli__buf_append(&req_buf, "\r\n");
            }
            if (ok)
                ok = summa_http_cli__buf_append(&req_buf, "\r\n");

            if (!ok) {
                err = SUMMA_HTTP_CLIENT_ERR_MEM;
            } else {
                err = summa_http_cli__write_all(&t, req_buf.data, req_buf.len, connect_to, 0u, cfg->cancel, nullptr);
            }
            summa_http_cli__buf_free(&req_buf);
        }

        if (err == SUMMA_HTTP_CLIENT_OK) {
            err = summa_http_cli__read_response_headers(&t,
                                                        &rx,
                                                        SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_HEADER_BYTES,
                                                        read_to,
                                                        0u,
                                                        cfg->cancel,
                                                        nullptr,
                                                        false,
                                                        &resp);
        }

        if (err == SUMMA_HTTP_CLIENT_OK) {
            if (resp.status == 204) {
                /* WHATWG: 204 stops reconnecting cleanly. */
                summa_http_client_response_free(&resp);
                summa_http_cli__rx_free(&rx);
                summa_http_transport_close(&t);
                final_err = SUMMA_HTTP_CLIENT_OK;
                break;
            }
            if (resp.status != 200) {
                err = SUMMA_HTTP_CLIENT_ERR_PROTOCOL;
            } else {
                if (cfg->on_open)
                    cfg->on_open(resp.status, resp.headers, resp.header_count, cfg->userdata);

                bool is_chunked = false;
                for (size_t i = 0u; i < resp.header_count; ++i) {
                    if (resp.headers[i].name && summa_http_cli__eq_ci(resp.headers[i].name, "transfer-encoding") &&
                        resp.headers[i].value && summa_http_cli__csv_has_token_ci(resp.headers[i].value, "chunked")) {
                        is_chunked = true;
                        break;
                    }
                }

                if (is_chunked) {
                    SummaHttpClientCallbacks scbs = {.on_body_chunk = summa_http_cli__sse_chunk_sink};
                    SummaHttpCliBodySink     sink = {
                        .emit_cb     = true,
                        .cbs         = &scbs,
                        .userdata    = &parser,
                        .buffer_body = false,
                    };
                    err = summa_http_cli__read_chunked_body(&t, &rx, read_to, 0u, cfg->cancel, nullptr, &sink);
                } else {
                    for (;;) {
                        if (rx.pos < rx.len) {
                            size_t avail = rx.len - rx.pos;
                            if (!summa_http_sse_parser_feed(&parser, (const char*)(rx.data + rx.pos), avail)) {
                                err = SUMMA_HTTP_CLIENT_ERR_MEM;
                                break;
                            }
                            rx.pos = rx.len;
                            if (bridge.stopped_by_cb)
                                break;
                        }
                        bool eof = false;
                        err      = summa_http_cli__rx_fill(&t, &rx, read_to, 0u, cfg->cancel, nullptr, &eof);
                        if (err != SUMMA_HTTP_CLIENT_OK || eof)
                            break;
                    }
                }
                if (!bridge.stopped_by_cb)
                    summa_http_sse_parser_finish(&parser);

                /* Update last_id from parser state for reconnects. */
                const char* pid = summa_http_sse_parser_last_event_id(&parser);
                if (pid && *pid) {
                    char* copy = summa_http_cli__strdup(pid);
                    if (copy) {
                        free(last_id);
                        last_id = copy;
                    }
                }
            }
        }

        summa_http_client_response_free(&resp);
        summa_http_cli__rx_free(&rx);
        summa_http_transport_close(&t);

        if (bridge.stopped_by_cb) {
            final_err = SUMMA_HTTP_CLIENT_OK;
            break;
        }
        if (err == SUMMA_HTTP_CLIENT_ERR_CANCELLED || summa_http_cli__is_cancelled(cfg->cancel)) {
            final_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
            break;
        }

        bool can_reconnect = (cfg->max_reconnects < 0) || (reconnects < cfg->max_reconnects);
        if (!can_reconnect) {
            final_err = err;
            break;
        }
        reconnects++;

        /* Reset per-connection parser line/data state while preserving last_event_id and retry_ms. */
        int64_t retry_ms = summa_http_sse_parser_retry_ms(&parser);
        if (retry_ms < 0)
            retry_ms = def_retry;

        uint64_t wait_start = summa_http_cli__now_ms();
        while ((int64_t)(summa_http_cli__now_ms() - wait_start) < retry_ms) {
            if (summa_http_cli__is_cancelled(cfg->cancel)) {
                final_err = SUMMA_HTTP_CLIENT_ERR_CANCELLED;
                break;
            }
            int64_t rem   = retry_ms - (int64_t)(summa_http_cli__now_ms() - wait_start);
            int     slice = (rem > 25) ? 25 : (int)rem;
            summa_http_cli__sleep_ms(slice);
        }
        if (final_err == SUMMA_HTTP_CLIENT_ERR_CANCELLED)
            break;
    }

    free(last_id);
    summa_http_sse_parser_free(&parser);
    summa_http_url_free(&url);
    return final_err;
}

/* ── WebSocket Client ─────────────────────────────────────────────────────── */

struct SummaHttpClientWs {
    SummaHttpTransport transport;
    SummaHttpCliRxBuf  rx;
    SummaHttpWsDecoder decoder;
    summa_wp_mutex_t   send_mu;
    char*              protocol;
    int                read_timeout_ms;
    bool               auto_pong;
    bool               close_sent;
    bool               close_received;
    atomic_bool        open;
    const atomic_bool* cancel;
};

static atomic_uint_fast64_t SUMMA_HTTP_CLI__WS_RNG_CTR = 0u;

static void summa_http_cli__random_bytes(uint8_t* dst, size_t len) {
    /* Try /dev/urandom first for cryptographic nonce entropy. */
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        size_t got = 0u;
        while (got < len) {
            ssize_t n = read(fd, dst + got, len - got);
            if (n <= 0)
                break;
            got += (size_t)n;
        }
        close(fd);
        if (got == len)
            return;
    }
    /* Portable SplitMix64 fallback. */
    uint64_t s = summa_http_cli__now_ms() ^ ((uint64_t)(uintptr_t)dst << 13) ^
                 (atomic_fetch_add(&SUMMA_HTTP_CLI__WS_RNG_CTR, 1u) * 0x9E3779B97F4A7C15ULL);
    for (size_t i = 0u; i < len; ++i) {
        s += 0x9E3779B97F4A7C15ULL;
        uint64_t z = s;
        z          = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z          = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        dst[i]     = (uint8_t)((z ^ (z >> 31)) & 0xFFu);
    }
}

SummaHttpClientWsConfig summa_http_client_ws_config_default(void) {
    return (SummaHttpClientWsConfig){
        .url                = nullptr,
        .headers            = nullptr,
        .header_count       = 0u,
        .protocols          = nullptr,
        .protocol_count     = 0u,
        .connect_timeout_ms = SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS,
        .read_timeout_ms    = SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS,
        .max_frame_bytes    = SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES,
        .max_message_bytes  = SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES,
        .disable_auto_pong  = false,
        .cancel             = nullptr,
        .dial_fn            = nullptr,
        .dial_ctx           = nullptr,
    };
}

SummaHttpClientError summa_http_client_ws_connect(const SummaHttpClientWsConfig* cfg, SummaHttpClientWs** out_ws) {
    if (out_ws)
        *out_ws = nullptr;
    if (!cfg || !cfg->url || !*cfg->url || !out_ws)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;

    SummaHttpUrl url = {0};
    if (!summa_http_url_parse(cfg->url, &url))
        return SUMMA_HTTP_CLIENT_ERR_INVALID_URL;
    if (strcmp(url.scheme, "ws") != 0 && strcmp(url.scheme, "http") != 0 &&
        !((strcmp(url.scheme, "wss") == 0 || strcmp(url.scheme, "https") == 0) && cfg->dial_fn != nullptr)) {
        summa_http_url_free(&url);
        return SUMMA_HTTP_CLIENT_ERR_UNSUPPORTED_SCHEME;
    }

    int connect_to =
        (cfg->connect_timeout_ms > 0) ? cfg->connect_timeout_ms : SUMMA_HTTP_CLIENT_DEFAULT_CONNECT_TIMEOUT_MS;
    int read_to = (cfg->read_timeout_ms > 0) ? cfg->read_timeout_ms : SUMMA_HTTP_CLIENT_DEFAULT_READ_TIMEOUT_MS;
    SummaHttpDialFn dial_fn = cfg->dial_fn ? cfg->dial_fn : summa_http_transport_dial_tcp;

    SummaHttpTransport   t   = {.vtable = nullptr, .userdata = nullptr, .fd = -1};
    SummaHttpClientError err = dial_fn(&url, connect_to, cfg->cancel, cfg->dial_ctx, &t);
    if (err != SUMMA_HTTP_CLIENT_OK) {
        summa_http_url_free(&url);
        return err;
    }

    /* Generate 16-byte random key and Base64-encode per RFC 6455 §4.1. */
    uint8_t nonce[16];
    summa_http_cli__random_bytes(nonce, sizeof(nonce));
    char key_b64[32];
    summa_http_ws_base64_encode(nonce, sizeof(nonce), key_b64, sizeof(key_b64));

    char*           host_hdr = summa_http_url_host_header(&url);
    SummaHttpCliBuf req_buf  = {0};
    bool ok = host_hdr != nullptr && summa_http_cli__buf_append(&req_buf, "GET ") &&
              summa_http_cli__buf_append(&req_buf, url.target ? url.target : "/") &&
              summa_http_cli__buf_append(&req_buf, " HTTP/1.1\r\nHost: ") &&
              summa_http_cli__buf_append(&req_buf, host_hdr) &&
              summa_http_cli__buf_append(&req_buf, "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n") &&
              summa_http_cli__buf_append(&req_buf, "Sec-WebSocket-Key: ") &&
              summa_http_cli__buf_append(&req_buf, key_b64) &&
              summa_http_cli__buf_append(&req_buf, "\r\nSec-WebSocket-Version: " SUMMA_HTTP_WS_VERSION "\r\n");
    free(host_hdr);

    if (ok && cfg->protocols && cfg->protocol_count > 0u) {
        ok = summa_http_cli__buf_append(&req_buf, "Sec-WebSocket-Protocol: ");
        for (size_t i = 0u; ok && i < cfg->protocol_count; ++i) {
            if (!cfg->protocols[i] || !*cfg->protocols[i])
                continue;
            if (i > 0u)
                ok = summa_http_cli__buf_append(&req_buf, ", ");
            if (ok)
                ok = summa_http_cli__buf_append_sanitized(&req_buf, cfg->protocols[i]);
        }
        if (ok)
            ok = summa_http_cli__buf_append(&req_buf, "\r\n");
    }

    if (ok && url.userinfo && !summa_http_cli__has_header(cfg->headers, cfg->header_count, "authorization")) {
        char* bauth = summa_http_cli__make_basic_auth(url.userinfo);
        if (bauth) {
            ok = summa_http_cli__buf_append(&req_buf, "Authorization: ") &&
                 summa_http_cli__buf_append(&req_buf, bauth) && summa_http_cli__buf_append(&req_buf, "\r\n");
            free(bauth);
        }
    }

    for (size_t i = 0u; ok && i < cfg->header_count; ++i) {
        const char* k = cfg->headers[i].name;
        const char* v = cfg->headers[i].value;
        if (!k || !*k || !v)
            continue;
        ok = summa_http_cli__buf_append_sanitized(&req_buf, k) && summa_http_cli__buf_append(&req_buf, ": ") &&
             summa_http_cli__buf_append_sanitized(&req_buf, v) && summa_http_cli__buf_append(&req_buf, "\r\n");
    }
    if (ok)
        ok = summa_http_cli__buf_append(&req_buf, "\r\n");

    summa_http_url_free(&url);
    if (!ok) {
        summa_http_cli__buf_free(&req_buf);
        summa_http_transport_close(&t);
        return SUMMA_HTTP_CLIENT_ERR_MEM;
    }

    err = summa_http_cli__write_all(&t, req_buf.data, req_buf.len, connect_to, 0u, cfg->cancel, nullptr);
    summa_http_cli__buf_free(&req_buf);
    if (err != SUMMA_HTTP_CLIENT_OK) {
        summa_http_transport_close(&t);
        return err;
    }

    SummaHttpCliRxBuf       rx = {0};
    SummaHttpClientResponse resp;
    summa_http_client_response_init(&resp);
    err = summa_http_cli__read_response_headers(
        &t, &rx, SUMMA_HTTP_CLIENT_DEFAULT_MAX_RESP_HEADER_BYTES, read_to, 0u, cfg->cancel, nullptr, true, &resp);
    if (err != SUMMA_HTTP_CLIENT_OK) {
        summa_http_client_response_free(&resp);
        summa_http_cli__rx_free(&rx);
        summa_http_transport_close(&t);
        return err;
    }

    /* Validate 101 Switching Protocols + Upgrade/Connection + Sec-WebSocket-Accept (RFC 6455 §4.1). */
    const char* upg_hdr = summa_http_client_response_header(&resp, "upgrade");
    const char* con_hdr = summa_http_client_response_header(&resp, "connection");
    const char* acc_hdr = summa_http_client_response_header(&resp, "sec-websocket-accept");
    const char* pro_hdr = summa_http_client_response_header(&resp, "sec-websocket-protocol");

    bool valid = (resp.status == 101) && upg_hdr && summa_http_cli__csv_has_token_ci(upg_hdr, "websocket") &&
                 con_hdr && summa_http_cli__csv_has_token_ci(con_hdr, "upgrade") && acc_hdr &&
                 summa_http_ws_verify_accept(key_b64, acc_hdr);

    char* proto_copy = (valid && pro_hdr && *pro_hdr) ? summa_http_cli__strdup(pro_hdr) : nullptr;
    summa_http_client_response_free(&resp);

    if (!valid) {
        free(proto_copy);
        summa_http_cli__rx_free(&rx);
        summa_http_transport_close(&t);
        return SUMMA_HTTP_CLIENT_ERR_WS_HANDSHAKE;
    }

    SummaHttpClientWs* ws = calloc(1u, sizeof(*ws));
    if (!ws) {
        free(proto_copy);
        summa_http_cli__rx_free(&rx);
        summa_http_transport_close(&t);
        return SUMMA_HTTP_CLIENT_ERR_MEM;
    }
    ws->transport       = t;
    ws->rx              = rx;
    ws->protocol        = proto_copy;
    ws->read_timeout_ms = read_to;
    ws->auto_pong       = !cfg->disable_auto_pong;
    ws->cancel          = cfg->cancel;
    atomic_init(&ws->open, true);
    summa_http_cli__mu_init(&ws->send_mu);

    SummaHttpWsDecoderConfig dcfg = {
        .role              = SUMMA_HTTP_WS_ROLE_CLIENT,
        .max_frame_bytes   = cfg->max_frame_bytes,
        .max_message_bytes = cfg->max_message_bytes,
    };
    summa_http_ws_decoder_init(&ws->decoder, &dcfg);

    *out_ws = ws;
    return SUMMA_HTTP_CLIENT_OK;
}

const char* summa_http_client_ws_protocol(const SummaHttpClientWs* ws) {
    return ws ? ws->protocol : nullptr;
}

bool summa_http_client_ws_is_open(const SummaHttpClientWs* ws) {
    return ws ? atomic_load(&ws->open) : false;
}

bool summa_http_client_ws_send_frame(
    SummaHttpClientWs* ws, bool fin, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len) {
    if (!ws || !atomic_load(&ws->open))
        return false;

    uint8_t mask[4];
    summa_http_cli__random_bytes(mask, sizeof(mask));

    uint8_t* wire     = nullptr;
    size_t   wire_len = 0u;
    if (!summa_http_ws_encode_frame_alloc(fin, opcode, true, mask, data, len, &wire, &wire_len))
        return false;

    summa_http_cli__mu_lock(&ws->send_mu);
    SummaHttpClientError err = SUMMA_HTTP_CLIENT_ERR_IO;
    if (atomic_load(&ws->open))
        err = summa_http_cli__write_all(&ws->transport, wire, wire_len, ws->read_timeout_ms, 0u, ws->cancel, nullptr);
    summa_http_cli__mu_unlock(&ws->send_mu);
    free(wire);
    return err == SUMMA_HTTP_CLIENT_OK;
}

bool summa_http_client_ws_send_text(SummaHttpClientWs* ws, const char* text, size_t len) {
    if (!ws || (len > 0u && !text))
        return false;
    if (len > 0u && !summa_utf8_validate(text, len, nullptr))
        return false;
    return summa_http_client_ws_send_frame(ws, true, SUMMA_HTTP_WS_OPCODE_TEXT, (const uint8_t*)text, len);
}

bool summa_http_client_ws_send_binary(SummaHttpClientWs* ws, const uint8_t* data, size_t len) {
    if (!ws || (len > 0u && !data))
        return false;
    return summa_http_client_ws_send_frame(ws, true, SUMMA_HTTP_WS_OPCODE_BINARY, data, len);
}

bool summa_http_client_ws_send_ping(SummaHttpClientWs* ws, const uint8_t* data, size_t len) {
    if (!ws || len > 125u || (len > 0u && !data))
        return false;
    return summa_http_client_ws_send_frame(ws, true, SUMMA_HTTP_WS_OPCODE_PING, data, len);
}

bool summa_http_client_ws_send_pong(SummaHttpClientWs* ws, const uint8_t* data, size_t len) {
    if (!ws || len > 125u || (len > 0u && !data))
        return false;
    return summa_http_client_ws_send_frame(ws, true, SUMMA_HTTP_WS_OPCODE_PONG, data, len);
}

bool summa_http_client_ws_close(SummaHttpClientWs* ws, uint16_t code, const char* reason) {
    if (!ws)
        return false;
    size_t  rlen = reason ? strlen(reason) : 0u;
    uint8_t mask[4];
    summa_http_cli__random_bytes(mask, sizeof(mask));

    uint8_t* wire     = nullptr;
    size_t   wire_len = 0u;
    if (!summa_http_ws_encode_close_alloc(true, mask, code, reason, rlen, &wire, &wire_len))
        return false;

    summa_http_cli__mu_lock(&ws->send_mu);
    bool ok = false;
    if (atomic_load(&ws->open) && !ws->close_sent) {
        ws->close_sent = true;
        ok =
            (summa_http_cli__write_all(&ws->transport, wire, wire_len, ws->read_timeout_ms, 0u, ws->cancel, nullptr) ==
             SUMMA_HTTP_CLIENT_OK);
    }
    summa_http_cli__mu_unlock(&ws->send_mu);
    free(wire);
    return ok;
}

void summa_http_client_ws_message_free(SummaHttpClientWsMessage* msg) {
    if (!msg)
        return;
    free(msg->data);
    memset(msg, 0, sizeof(*msg));
}

static SummaHttpClientError summa_http_cli__ws_recv_raw(SummaHttpClientWs*        ws,
                                                        int                       timeout_ms,
                                                        const atomic_bool*        cancel_override,
                                                        bool                      return_pings,
                                                        SummaHttpClientWsMessage* out_msg) {
    if (!ws || !out_msg)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;
    memset(out_msg, 0, sizeof(*out_msg));
    if (!atomic_load(&ws->open))
        return SUMMA_HTTP_CLIENT_ERR_IO;

    const atomic_bool* cancel   = cancel_override ? cancel_override : ws->cancel;
    int                eff_to   = (timeout_ms > 0) ? timeout_ms : ws->read_timeout_ms;
    uint64_t           deadline = (eff_to > 0) ? (summa_http_cli__now_ms() + (uint64_t)eff_to) : 0u;

    for (;;) {
        if (summa_http_cli__is_cancelled(cancel))
            return SUMMA_HTTP_CLIENT_ERR_CANCELLED;

        if (ws->rx.pos < ws->rx.len) {
            size_t                  consumed = 0u;
            SummaHttpWsEvent        ev       = {0};
            SummaHttpWsDecodeStatus ds       = summa_http_ws_decoder_feed(
                &ws->decoder, ws->rx.data + ws->rx.pos, ws->rx.len - ws->rx.pos, &consumed, &ev);
            ws->rx.pos += consumed;

            if (ds == SUMMA_HTTP_WS_DECODE_ERROR) {
                uint16_t code = ws->decoder.error_code ? ws->decoder.error_code : SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR;
                (void)summa_http_client_ws_close(ws, code, "");
                atomic_store(&ws->open, false);
                return SUMMA_HTTP_CLIENT_ERR_WS_PROTOCOL;
            }
            if (ds == SUMMA_HTTP_WS_DECODE_EVENT) {
                if (ev.kind == SUMMA_HTTP_WS_EVENT_PING && ws->auto_pong) {
                    (void)summa_http_client_ws_send_pong(ws, ev.data, ev.len);
                    if (!return_pings)
                        continue;
                }
                if (ev.kind == SUMMA_HTTP_WS_EVENT_CLOSE) {
                    ws->close_received = true;
                    if (!ws->close_sent) {
                        uint16_t reply_code = summa_http_ws_close_code_is_valid_wire(ev.close_code)
                                                  ? ev.close_code
                                                  : SUMMA_HTTP_WS_CLOSE_NORMAL;
                        (void)summa_http_client_ws_close(ws, reply_code, "");
                    }
                    atomic_store(&ws->open, false);
                }

                uint8_t* copy = malloc(ev.len + 1u);
                if (!copy)
                    return SUMMA_HTTP_CLIENT_ERR_MEM;
                if (ev.len > 0u && ev.data)
                    memcpy(copy, ev.data, ev.len);
                copy[ev.len]        = '\0';
                out_msg->kind       = ev.kind;
                out_msg->data       = copy;
                out_msg->len        = ev.len;
                out_msg->close_code = ev.close_code;
                return SUMMA_HTTP_CLIENT_OK;
            }
        }

        bool                 eof = false;
        SummaHttpClientError fe =
            summa_http_cli__rx_fill(&ws->transport, &ws->rx, eff_to, deadline, cancel, nullptr, &eof);
        if (fe != SUMMA_HTTP_CLIENT_OK)
            return fe;
        if (eof) {
            atomic_store(&ws->open, false);
            return SUMMA_HTTP_CLIENT_ERR_IO;
        }
    }
}

SummaHttpClientError
summa_http_client_ws_recv(SummaHttpClientWs* ws, int timeout_ms, SummaHttpClientWsMessage* out_msg) {
    return summa_http_cli__ws_recv_raw(ws, timeout_ms, nullptr, ws ? !ws->auto_pong : false, out_msg);
}

SummaHttpClientError
summa_http_client_ws_run(SummaHttpClientWs* ws, const SummaHttpClientWsCallbacks* cbs, const atomic_bool* cancel) {
    if (!ws)
        return SUMMA_HTTP_CLIENT_ERR_INVALID_ARG;

    for (;;) {
        if (summa_http_cli__is_cancelled(cancel))
            return SUMMA_HTTP_CLIENT_ERR_CANCELLED;
        if (!atomic_load(&ws->open))
            return SUMMA_HTTP_CLIENT_OK;

        SummaHttpClientWsMessage msg;
        SummaHttpClientError     err = summa_http_cli__ws_recv_raw(ws, ws->read_timeout_ms, cancel, true, &msg);
        if (err != SUMMA_HTTP_CLIENT_OK) {
            if (ws->close_received)
                return SUMMA_HTTP_CLIENT_OK;
            return err;
        }

        if (cbs) {
            switch (msg.kind) {
            case SUMMA_HTTP_WS_EVENT_TEXT:
                if (cbs->on_message)
                    cbs->on_message(ws, SUMMA_HTTP_WS_OPCODE_TEXT, msg.data, msg.len, cbs->ctx);
                break;
            case SUMMA_HTTP_WS_EVENT_BINARY:
                if (cbs->on_message)
                    cbs->on_message(ws, SUMMA_HTTP_WS_OPCODE_BINARY, msg.data, msg.len, cbs->ctx);
                break;
            case SUMMA_HTTP_WS_EVENT_PING:
                if (cbs->on_ping)
                    cbs->on_ping(ws, msg.data, msg.len, cbs->ctx);
                break;
            case SUMMA_HTTP_WS_EVENT_PONG:
                if (cbs->on_pong)
                    cbs->on_pong(ws, msg.data, msg.len, cbs->ctx);
                break;
            case SUMMA_HTTP_WS_EVENT_CLOSE:
                if (cbs->on_close)
                    cbs->on_close(ws, msg.close_code, (const char*)msg.data, msg.len, cbs->ctx);
                summa_http_client_ws_message_free(&msg);
                return SUMMA_HTTP_CLIENT_OK;
            default:
                break;
            }
        } else if (msg.kind == SUMMA_HTTP_WS_EVENT_CLOSE) {
            summa_http_client_ws_message_free(&msg);
            return SUMMA_HTTP_CLIENT_OK;
        }

        summa_http_client_ws_message_free(&msg);
    }
}

void summa_http_client_ws_destroy(SummaHttpClientWs* ws) {
    if (!ws)
        return;
    atomic_store(&ws->open, false);
    summa_http_transport_close(&ws->transport);
    summa_http_cli__rx_free(&ws->rx);
    summa_http_ws_decoder_free(&ws->decoder);
    summa_http_cli__mu_destroy(&ws->send_mu);
    free(ws->protocol);
    free(ws);
}

#endif /* SUMMA_HTTP_CLIENT_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_CLIENT_IMPLEMENTATION */
