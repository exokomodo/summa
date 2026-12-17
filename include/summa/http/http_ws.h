#ifndef SUMMA_HTTP_WS_H
#define SUMMA_HTTP_WS_H

/*
 * summa/http/http_ws.h — RFC 6455 WebSocket handshake, framing codec, non-starving
 *                        poll-driven session hub, and optional R7RS Scheme bindings.
 * Single-file STB-style C23 library. Zero external dependencies.
 *
 * Define SUMMA_HTTP_WS_IMPLEMENTATION in exactly one translation unit before including.
 * Optionally define SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION to expose R7RS Scheme bindings
 * via `summa_http_ws_scheme_register(SummaSchemeEnvironment env)`.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/http/http.h>
#include <summa/utf8/utf8.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_WS_GUID "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
#define SUMMA_HTTP_WS_ACCEPT_LEN 28u
#define SUMMA_HTTP_WS_VERSION "13"

#define SUMMA_HTTP_WS_DEFAULT_MAX_SESSIONS 1024u
#define SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES (16u * 1024u * 1024u)
#define SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES (16u * 1024u * 1024u)
#define SUMMA_HTTP_WS_DEFAULT_MAX_SEND_QUEUE (4u * 1024u * 1024u)
#define SUMMA_HTTP_WS_DEFAULT_POLL_TIMEOUT_MS 100

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaHttpWsRole {
    SUMMA_HTTP_WS_ROLE_SERVER = 0, /* expects masked client frames, sends unmasked frames */
    SUMMA_HTTP_WS_ROLE_CLIENT = 1, /* expects unmasked server frames, sends masked frames */
} SummaHttpWsRole;

typedef enum SummaHttpWsOpcode {
    SUMMA_HTTP_WS_OPCODE_CONT   = 0x0,
    SUMMA_HTTP_WS_OPCODE_TEXT   = 0x1,
    SUMMA_HTTP_WS_OPCODE_BINARY = 0x2,
    SUMMA_HTTP_WS_OPCODE_CLOSE  = 0x8,
    SUMMA_HTTP_WS_OPCODE_PING   = 0x9,
    SUMMA_HTTP_WS_OPCODE_PONG   = 0xA,
} SummaHttpWsOpcode;

typedef enum SummaHttpWsCloseCode {
    SUMMA_HTTP_WS_CLOSE_NORMAL           = 1000,
    SUMMA_HTTP_WS_CLOSE_GOING_AWAY       = 1001,
    SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR   = 1002,
    SUMMA_HTTP_WS_CLOSE_UNSUPPORTED_DATA = 1003,
    SUMMA_HTTP_WS_CLOSE_NO_STATUS        = 1005, /* synthetic: never sent on wire */
    SUMMA_HTTP_WS_CLOSE_ABNORMAL         = 1006, /* synthetic: never sent on wire */
    SUMMA_HTTP_WS_CLOSE_INVALID_PAYLOAD  = 1007,
    SUMMA_HTTP_WS_CLOSE_POLICY_VIOLATION = 1008,
    SUMMA_HTTP_WS_CLOSE_MESSAGE_TOO_BIG  = 1009,
    SUMMA_HTTP_WS_CLOSE_MANDATORY_EXT    = 1010,
    SUMMA_HTTP_WS_CLOSE_INTERNAL_ERROR   = 1011,
    SUMMA_HTTP_WS_CLOSE_TLS_HANDSHAKE    = 1015, /* synthetic: never sent on wire */
} SummaHttpWsCloseCode;

typedef enum SummaHttpWsEventKind {
    SUMMA_HTTP_WS_EVENT_NONE = 0,
    SUMMA_HTTP_WS_EVENT_TEXT,
    SUMMA_HTTP_WS_EVENT_BINARY,
    SUMMA_HTTP_WS_EVENT_PING,
    SUMMA_HTTP_WS_EVENT_PONG,
    SUMMA_HTTP_WS_EVENT_CLOSE,
} SummaHttpWsEventKind;

typedef enum SummaHttpWsDecodeStatus {
    SUMMA_HTTP_WS_DECODE_OK = 0, /* consumed input, needs more data */
    SUMMA_HTTP_WS_DECODE_EVENT,  /* complete event emitted in *out_event */
    SUMMA_HTTP_WS_DECODE_ERROR,  /* error; inspect dec->error_code (1002/1007/1009) */
} SummaHttpWsDecodeStatus;

typedef struct SummaHttpWsEvent {
    SummaHttpWsEventKind kind;
    const uint8_t*       data;       /* NUL-terminated buffer; valid until next decoder_feed/free */
    size_t               len;        /* payload length (for CLOSE: length of UTF-8 reason) */
    uint16_t             close_code; /* for CLOSE: wire status code, or 1005 if empty */
} SummaHttpWsEvent;

typedef struct SummaHttpWsDecoderConfig {
    SummaHttpWsRole role;
    size_t          max_frame_bytes;   /* 0 = SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES */
    size_t          max_message_bytes; /* 0 = SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES */
} SummaHttpWsDecoderConfig;

typedef struct SummaHttpWsDecoder {
    SummaHttpWsRole   role;
    size_t            max_frame_bytes;
    size_t            max_message_bytes;
    int               state; /* 0 = header, 1 = payload, 2 = error */
    uint8_t           hdr_buf[14];
    size_t            hdr_have;
    size_t            hdr_need;
    bool              frame_fin;
    SummaHttpWsOpcode frame_opcode;
    bool              frame_masked;
    bool              frame_is_control;
    uint8_t           frame_mask[4];
    uint64_t          frame_payload_len;
    uint64_t          frame_pos;
    uint8_t           ctrl_buf[126];
    bool              in_frag;
    SummaHttpWsOpcode frag_opcode;
    uint8_t*          msg_buf;
    size_t            msg_len;
    size_t            msg_cap;
    bool              msg_ready;
    uint16_t          error_code;
} SummaHttpWsDecoder;

typedef struct SummaHttpWsHub     SummaHttpWsHub;
typedef struct SummaHttpWsSession SummaHttpWsSession;

typedef struct SummaHttpWsCallbacks {
    void (*on_open)(SummaHttpWsSession* ws, void* userdata);
    void (*on_message)(
        SummaHttpWsSession* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* userdata);
    void (*on_ping)(SummaHttpWsSession* ws, const uint8_t* data, size_t len, void* userdata);
    void (*on_pong)(SummaHttpWsSession* ws, const uint8_t* data, size_t len, void* userdata);
    void (*on_close)(SummaHttpWsSession* ws, uint16_t code, const char* reason, size_t reason_len, void* userdata);
    void* userdata;
} SummaHttpWsCallbacks;

typedef struct SummaHttpWsHubConfig {
    size_t max_sessions;      /* 0 = SUMMA_HTTP_WS_DEFAULT_MAX_SESSIONS */
    size_t max_frame_bytes;   /* 0 = SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES */
    size_t max_message_bytes; /* 0 = SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES */
    size_t max_send_queue;    /* 0 = SUMMA_HTTP_WS_DEFAULT_MAX_SEND_QUEUE */
    int    poll_timeout_ms;   /* 0 = SUMMA_HTTP_WS_DEFAULT_POLL_TIMEOUT_MS */
    void (*on_poll_thread_exit)(void* userdata);
    void* poll_thread_userdata;
} SummaHttpWsHubConfig;

typedef struct SummaHttpWsUpgradeOpts {
    const char* const*   protocols;
    size_t               protocol_count;
    SummaHttpWsCallbacks callbacks;
    void*                session_userdata;
} SummaHttpWsUpgradeOpts;

/* ── API: SHA-1, Base64, & Handshake Core ─────────────────────────────────── */

void   summa_http_ws_sha1(const uint8_t* data, size_t len, uint8_t out_digest[20]);
size_t summa_http_ws_base64_encode(const uint8_t* src, size_t src_len, char* out_buf, size_t out_cap);
bool   summa_http_ws_base64_decode(const char* src, size_t src_len, uint8_t* out_buf, size_t out_cap, size_t* out_len);

bool summa_http_ws_compute_accept(const char* client_key, char out_accept[32]);
bool summa_http_ws_verify_accept(const char* client_key, const char* accept_hdr);

bool summa_http_ws_close_code_is_valid_wire(uint16_t code);

bool summa_http_ws_is_upgrade_request(const SummaHttpRequest* req);

/* Validates an incoming HTTP upgrade request, writes `101 Switching Protocols` (or `426` / `400`
 * on error), and calls `summa_http_conn_hijack(conn)` on success.
 * Returns the hijacked socket fd (>= 0) on success, or -1 on error. */
int summa_http_ws_accept_handshake(SummaHttpConn*     conn,
                                   const char* const* protocols,
                                   size_t             protocol_count,
                                   const char**       out_selected_proto);

/* ── API: RFC 6455 Frame Encoder & Incremental Decoder ────────────────────── */

size_t summa_http_ws_frame_wire_size(size_t payload_len, bool masked);

size_t summa_http_ws_encode_frame(bool              fin,
                                  SummaHttpWsOpcode opcode,
                                  bool              masked,
                                  const uint8_t     mask_key[4],
                                  const uint8_t*    payload,
                                  size_t            payload_len,
                                  uint8_t*          out_buf,
                                  size_t            out_cap);

bool summa_http_ws_encode_frame_alloc(bool              fin,
                                      SummaHttpWsOpcode opcode,
                                      bool              masked,
                                      const uint8_t     mask_key[4],
                                      const uint8_t*    payload,
                                      size_t            payload_len,
                                      uint8_t**         out_buf,
                                      size_t*           out_len);

bool summa_http_ws_encode_close_alloc(bool          masked,
                                      const uint8_t mask_key[4],
                                      uint16_t      code,
                                      const char*   reason,
                                      size_t        reason_len,
                                      uint8_t**     out_buf,
                                      size_t*       out_len);

void summa_http_ws_decoder_init(SummaHttpWsDecoder* dec, const SummaHttpWsDecoderConfig* cfg);
void summa_http_ws_decoder_reset(SummaHttpWsDecoder* dec);
void summa_http_ws_decoder_free(SummaHttpWsDecoder* dec);

SummaHttpWsDecodeStatus summa_http_ws_decoder_feed(SummaHttpWsDecoder* dec,
                                                   const uint8_t*      input,
                                                   size_t              input_len,
                                                   size_t*             out_consumed,
                                                   SummaHttpWsEvent*   out_event);

/* ── API: Non-Starving Poll-Driven WebSocket Session Hub ──────────────────── */

SummaHttpWsHubConfig summa_http_ws_hub_config_default(void);
SummaHttpWsHub*      summa_http_ws_hub_create(const SummaHttpWsHubConfig* cfg);
bool                 summa_http_ws_hub_start(SummaHttpWsHub* hub);
void                 summa_http_ws_hub_stop(SummaHttpWsHub* hub);
void                 summa_http_ws_hub_destroy(SummaHttpWsHub* hub);
bool                 summa_http_ws_hub_is_running(const SummaHttpWsHub* hub);
size_t               summa_http_ws_hub_session_count(SummaHttpWsHub* hub);

/* Performs RFC 6455 handshake on `conn`, hijacks the socket, feeds any trailing
 * `conn->body_prefix` bytes, and hands the session to the hub's background poll loop. */
bool summa_http_ws_hub_upgrade(SummaHttpWsHub* hub, SummaHttpConn* conn, const SummaHttpWsUpgradeOpts* opts);

/* Adopts an already-upgraded socket fd into the hub's background poll loop. */
bool summa_http_ws_hub_adopt(SummaHttpWsHub*             hub,
                             int                         fd,
                             SummaHttpWsRole             role,
                             const uint8_t*              initial_bytes,
                             size_t                      initial_len,
                             const char*                 path,
                             const char*                 protocol,
                             const char*                 remote_addr,
                             const SummaHttpWsCallbacks* callbacks,
                             void*                       session_userdata);

size_t summa_http_ws_hub_broadcast_text(SummaHttpWsHub* hub, const char* text, size_t len);
size_t summa_http_ws_hub_broadcast_binary(SummaHttpWsHub* hub, const uint8_t* data, size_t len);

/* Thread-safe session operations. */
bool summa_http_ws_send_text(SummaHttpWsSession* ws, const char* text, size_t len);
bool summa_http_ws_send_binary(SummaHttpWsSession* ws, const uint8_t* data, size_t len);
bool summa_http_ws_send_ping(SummaHttpWsSession* ws, const uint8_t* data, size_t len);
bool summa_http_ws_send_pong(SummaHttpWsSession* ws, const uint8_t* data, size_t len);
bool summa_http_ws_close(SummaHttpWsSession* ws, uint16_t code, const char* reason);

uint64_t        summa_http_ws_session_id(const SummaHttpWsSession* ws);
const char*     summa_http_ws_session_path(const SummaHttpWsSession* ws);
const char*     summa_http_ws_session_protocol(const SummaHttpWsSession* ws);
const char*     summa_http_ws_session_remote_addr(const SummaHttpWsSession* ws);
void*           summa_http_ws_session_userdata(const SummaHttpWsSession* ws);
void            summa_http_ws_session_set_userdata(SummaHttpWsSession* ws, void* userdata);
SummaHttpWsHub* summa_http_ws_session_hub(const SummaHttpWsSession* ws);
void            summa_http_ws_session_retain(SummaHttpWsSession* ws);
void            summa_http_ws_session_release(SummaHttpWsSession* ws);

#endif /* SUMMA_HTTP_WS_H */

/* ── Optional Scheme Bindings Declaration ─────────────────────────────────── */
#if (defined(SUMMA_SCHEME_H) || defined(SUMMA_HTTP_SCHEME_H)) && !defined(SUMMA_HTTP_WS_SCHEME_DECL)
#define SUMMA_HTTP_WS_SCHEME_DECL
bool summa_http_ws_scheme_register(SummaSchemeEnvironment env);
void summa_http_ws_scheme_shutdown_all(void);
#endif

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_WS_IMPLEMENTATION
#ifndef SUMMA_HTTP_WS_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_WS_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static bool summa_http_ws__eq_ci(const char* a, const char* b) {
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

static bool summa_http_ws__slice_eq_ci(const char* a, size_t alen, const char* b) {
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

static char* summa_http_ws__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static uint64_t summa_http_ws__now_ms(void) {
    struct timespec ts = {0};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0u;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static atomic_uint_fast64_t SUMMA_HTTP_WS__PRNG_COUNTER = 0u;

static void summa_http_ws__random_mask(uint8_t out[4]) {
    uint64_t c = atomic_fetch_add(&SUMMA_HTTP_WS__PRNG_COUNTER, 1u) + 1u;
    uint64_t x = summa_http_ws__now_ms() ^ ((uint64_t)(uintptr_t)out << 17) ^ (c * 0x9E3779B97F4A7C15ULL);
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    uint64_t v = x * 0x2545F4914F6CDD1DULL;
    out[0]     = (uint8_t)((v >> 24) & 0xFFu);
    out[1]     = (uint8_t)((v >> 16) & 0xFFu);
    out[2]     = (uint8_t)((v >> 8) & 0xFFu);
    out[3]     = (uint8_t)(v & 0xFFu);
    if ((out[0] | out[1] | out[2] | out[3]) == 0u)
        out[0] = 0x5Au;
}

static bool summa_http_ws__send_all_blocking(int fd, const void* data, size_t len) {
    const uint8_t* p    = data;
    size_t         sent = 0u;
    while (sent < len) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        ssize_t n = send(fd, p + sent, len - sent, flags);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = {.fd = fd, .events = POLLOUT};
                int           pr  = poll(&pfd, 1u, 5000);
                if (pr > 0)
                    continue;
                if (pr < 0 && errno == EINTR)
                    continue;
                return false;
            }
            return false;
        }
        if (n == 0)
            return false;
        sent += (size_t)n;
    }
    return true;
}

/* ── RFC 3174 SHA-1 ───────────────────────────────────────────────────────── */

static uint32_t summa_http_ws__rotl32(uint32_t x, unsigned int n) {
    return (x << n) | (x >> (32u - n));
}

static void summa_http_ws__sha1_block(uint32_t state[5], const uint8_t block[64]) {
    uint32_t w[80];
    for (size_t i = 0u; i < 16u; ++i) {
        w[i] = ((uint32_t)block[i * 4u] << 24) | ((uint32_t)block[i * 4u + 1u] << 16) |
               ((uint32_t)block[i * 4u + 2u] << 8) | (uint32_t)block[i * 4u + 3u];
    }
    for (size_t i = 16u; i < 80u; ++i)
        w[i] = summa_http_ws__rotl32(w[i - 3u] ^ w[i - 8u] ^ w[i - 14u] ^ w[i - 16u], 1u);

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];

    for (size_t i = 0u; i < 80u; ++i) {
        uint32_t f = 0u;
        uint32_t k = 0u;
        if (i < 20u) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40u) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60u) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t temp = summa_http_ws__rotl32(a, 5u) + f + e + k + w[i];
        e             = d;
        d             = c;
        c             = summa_http_ws__rotl32(b, 30u);
        b             = a;
        a             = temp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

void summa_http_ws_sha1(const uint8_t* data, size_t len, uint8_t out_digest[20]) {
    if (!out_digest)
        return;

    uint32_t state[5] = {
        0x67452301u,
        0xEFCDAB89u,
        0x98BADCFEu,
        0x10325476u,
        0xC3D2E1F0u,
    };

    size_t pos = 0u;
    if (data) {
        while (len - pos >= 64u) {
            summa_http_ws__sha1_block(state, data + pos);
            pos += 64u;
        }
    }

    uint8_t tail[64];
    memset(tail, 0, sizeof(tail));
    size_t rem = (data && len > pos) ? (len - pos) : 0u;
    if (rem > 0u)
        memcpy(tail, data + pos, rem);
    tail[rem++] = 0x80u;

    if (rem > 56u) {
        summa_http_ws__sha1_block(state, tail);
        memset(tail, 0, sizeof(tail));
    }

    uint64_t bits = (uint64_t)(data ? len : 0u) * 8u;
    for (size_t i = 0u; i < 8u; ++i)
        tail[56u + i] = (uint8_t)((bits >> (56u - i * 8u)) & 0xFFu);
    summa_http_ws__sha1_block(state, tail);

    for (size_t i = 0u; i < 5u; ++i) {
        out_digest[i * 4u + 0u] = (uint8_t)((state[i] >> 24) & 0xFFu);
        out_digest[i * 4u + 1u] = (uint8_t)((state[i] >> 16) & 0xFFu);
        out_digest[i * 4u + 2u] = (uint8_t)((state[i] >> 8) & 0xFFu);
        out_digest[i * 4u + 3u] = (uint8_t)(state[i] & 0xFFu);
    }
}

/* ── RFC 4648 Base64 ──────────────────────────────────────────────────────── */

size_t summa_http_ws_base64_encode(const uint8_t* src, size_t src_len, char* out_buf, size_t out_cap) {
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!src && src_len > 0u)
        return 0u;

    size_t needed = ((src_len + 2u) / 3u) * 4u;
    if (!out_buf)
        return needed;
    if (out_cap < needed + 1u)
        return 0u;

    size_t w = 0u;
    for (size_t i = 0u; i < src_len; i += 3u) {
        uint32_t b0  = src[i];
        bool     h1  = (i + 1u < src_len);
        bool     h2  = (i + 2u < src_len);
        uint32_t b1  = h1 ? src[i + 1u] : 0u;
        uint32_t b2  = h2 ? src[i + 2u] : 0u;
        uint32_t tri = (b0 << 16) | (b1 << 8) | b2;

        out_buf[w++] = B64[(tri >> 18) & 0x3Fu];
        out_buf[w++] = B64[(tri >> 12) & 0x3Fu];
        out_buf[w++] = h1 ? B64[(tri >> 6) & 0x3Fu] : '=';
        out_buf[w++] = h2 ? B64[tri & 0x3Fu] : '=';
    }
    out_buf[w] = '\0';
    return w;
}

static int summa_http_ws__b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z')
        return (int)(c - 'A');
    if (c >= 'a' && c <= 'z')
        return (int)(c - 'a' + 26);
    if (c >= '0' && c <= '9')
        return (int)(c - '0' + 52);
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

bool summa_http_ws_base64_decode(const char* src, size_t src_len, uint8_t* out_buf, size_t out_cap, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!src && src_len > 0u)
        return false;
    if (src_len == 0u)
        return true;
    if ((src_len % 4u) != 0u)
        return false;

    size_t pad = 0u;
    if (src[src_len - 1u] == '=')
        pad++;
    if (src[src_len - 2u] == '=')
        pad++;
    size_t decoded_len = (src_len / 4u) * 3u - pad;
    if (out_buf && out_cap < decoded_len)
        return false;

    size_t w = 0u;
    for (size_t i = 0u; i < src_len; i += 4u) {
        bool last_quad = (i + 4u == src_len);
        int  v0        = summa_http_ws__b64_val((unsigned char)src[i]);
        int  v1        = summa_http_ws__b64_val((unsigned char)src[i + 1u]);
        if (v0 < 0 || v1 < 0)
            return false;

        char c2 = src[i + 2u];
        char c3 = src[i + 3u];
        if (c2 == '=' && c3 == '=') {
            if (!last_quad || (v1 & 0x0F) != 0)
                return false;
            if (out_buf)
                out_buf[w] = (uint8_t)((v0 << 2) | (v1 >> 4));
            w += 1u;
        } else if (c3 == '=') {
            int v2 = summa_http_ws__b64_val((unsigned char)c2);
            if (!last_quad || v2 < 0 || (v2 & 0x03) != 0)
                return false;
            if (out_buf) {
                out_buf[w]      = (uint8_t)((v0 << 2) | (v1 >> 4));
                out_buf[w + 1u] = (uint8_t)(((v1 & 0x0F) << 4) | (v2 >> 2));
            }
            w += 2u;
        } else {
            int v2 = summa_http_ws__b64_val((unsigned char)c2);
            int v3 = summa_http_ws__b64_val((unsigned char)c3);
            if (v2 < 0 || v3 < 0)
                return false;
            if (out_buf) {
                out_buf[w]      = (uint8_t)((v0 << 2) | (v1 >> 4));
                out_buf[w + 1u] = (uint8_t)(((v1 & 0x0F) << 4) | (v2 >> 2));
                out_buf[w + 2u] = (uint8_t)(((v2 & 0x03) << 6) | v3);
            }
            w += 3u;
        }
    }

    if (out_len)
        *out_len = w;
    return true;
}

/* ── Handshake Accept & Request Validation ────────────────────────────────── */

static void summa_http_ws__trim_ows(const char* s, const char** out_start, size_t* out_len) {
    if (!s) {
        *out_start = "";
        *out_len   = 0u;
        return;
    }
    const char* a = s;
    const char* b = s + strlen(s);
    while (a < b && (*a == ' ' || *a == '\t'))
        ++a;
    while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
        --b;
    *out_start = a;
    *out_len   = (size_t)(b - a);
}

bool summa_http_ws_compute_accept(const char* client_key, char out_accept[32]) {
    if (!client_key || !out_accept)
        return false;
    const char* k    = nullptr;
    size_t      klen = 0u;
    summa_http_ws__trim_ows(client_key, &k, &klen);
    if (klen == 0u)
        return false;

    const size_t guid_len = sizeof(SUMMA_HTTP_WS_GUID) - 1u;
    size_t       tot_len  = klen + guid_len;
    uint8_t      stack_buf[256];
    uint8_t*     buf = (tot_len <= sizeof(stack_buf)) ? stack_buf : malloc(tot_len);
    if (!buf)
        return false;

    memcpy(buf, k, klen);
    memcpy(buf + klen, SUMMA_HTTP_WS_GUID, guid_len);

    uint8_t digest[20];
    summa_http_ws_sha1(buf, tot_len, digest);
    if (buf != stack_buf)
        free(buf);

    size_t enc = summa_http_ws_base64_encode(digest, sizeof(digest), out_accept, 32u);
    return enc == SUMMA_HTTP_WS_ACCEPT_LEN;
}

bool summa_http_ws_verify_accept(const char* client_key, const char* accept_hdr) {
    if (!client_key || !accept_hdr)
        return false;
    char expected[32];
    if (!summa_http_ws_compute_accept(client_key, expected))
        return false;
    const char* got     = nullptr;
    size_t      got_len = 0u;
    summa_http_ws__trim_ows(accept_hdr, &got, &got_len);
    if (got_len != SUMMA_HTTP_WS_ACCEPT_LEN)
        return false;
    unsigned char diff = 0u;
    for (size_t i = 0u; i < SUMMA_HTTP_WS_ACCEPT_LEN; ++i)
        diff |= (unsigned char)(got[i] ^ expected[i]);
    return diff == 0u;
}

bool summa_http_ws_close_code_is_valid_wire(uint16_t code) {
    if (code >= 1000u && code <= 1003u)
        return true;
    if (code >= 1007u && code <= 1014u)
        return true;
    if (code >= 3000u && code <= 4999u)
        return true;
    return false;
}

static bool summa_http_ws__version_at_least_1_1(const char* ver) {
    if (!ver || strncmp(ver, "HTTP/", 5u) != 0)
        return false;
    const char* p = ver + 5;
    if (!isdigit((unsigned char)*p))
        return false;
    unsigned int major = 0u;
    while (isdigit((unsigned char)*p)) {
        if (major > 1000u)
            return false;
        major = major * 10u + (unsigned int)(*p - '0');
        ++p;
    }
    if (*p != '.')
        return false;
    ++p;
    if (!isdigit((unsigned char)*p))
        return false;
    unsigned int minor = 0u;
    while (isdigit((unsigned char)*p)) {
        if (minor > 1000u)
            return false;
        minor = minor * 10u + (unsigned int)(*p - '0');
        ++p;
    }
    if (*p != '\0')
        return false;
    return (major > 1u) || (major == 1u && minor >= 1u);
}

static bool summa_http_ws__csv_has_token_ci(const char* val, const char* token) {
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
        if (end > start && summa_http_ws__slice_eq_ci(start, (size_t)(end - start), token))
            return true;
        if (*p == ',')
            ++p;
    }
    return false;
}

static bool summa_http_ws__req_has_header_token_ci(const SummaHttpRequest* req, const char* name, const char* token) {
    if (!req || !name || !token)
        return false;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (req->headers[i].name && summa_http_ws__eq_ci(req->headers[i].name, name) &&
            summa_http_ws__csv_has_token_ci(req->headers[i].value, token)) {
            return true;
        }
    }
    return false;
}

bool summa_http_ws_is_upgrade_request(const SummaHttpRequest* req) {
    if (!req)
        return false;
    if (req->method_kind != SUMMA_HTTP_METHOD_GET && !(req->method && strcmp(req->method, "GET") == 0))
        return false;
    if (!summa_http_ws__version_at_least_1_1(req->version))
        return false;
    if (!summa_http_ws__req_has_header_token_ci(req, "upgrade", "websocket"))
        return false;
    if (!summa_http_ws__req_has_header_token_ci(req, "connection", "upgrade"))
        return false;
    return true;
}

static const char*
summa_http_ws__select_subprotocol(const SummaHttpRequest* req, const char* const* protocols, size_t protocol_count) {
    if (!req || !protocols || protocol_count == 0u)
        return nullptr;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (!req->headers[i].name || !summa_http_ws__eq_ci(req->headers[i].name, "sec-websocket-protocol") ||
            !req->headers[i].value) {
            continue;
        }
        const char* p = req->headers[i].value;
        while (*p != '\0') {
            const char* start = p;
            while (*p != '\0' && *p != ',')
                ++p;
            const char* end = p;
            while (start < end && (*start == ' ' || *start == '\t'))
                ++start;
            while (end > start && (end[-1] == ' ' || end[-1] == '\t'))
                --end;
            size_t tlen = (size_t)(end - start);
            if (tlen > 0u) {
                for (size_t j = 0u; j < protocol_count; ++j) {
                    if (protocols[j] && strlen(protocols[j]) == tlen && memcmp(start, protocols[j], tlen) == 0)
                        return protocols[j];
                }
            }
            if (*p == ',')
                ++p;
        }
    }
    return nullptr;
}

static void summa_http_ws__send_handshake_error(SummaHttpConn* conn, int status, bool include_version_hdr) {
    if (!conn || conn->client_fd < 0)
        return;
    const char* reason = summa_http_status_reason(status);
    char        body[128];
    int         blen = snprintf(body, sizeof(body), "%d %s\n", status, reason);
    if (blen < 0)
        blen = 0;

    char hdr[512];
    int  hlen = 0;
    if (include_version_hdr) {
        hlen = snprintf(hdr,
                        sizeof(hdr),
                        "HTTP/1.1 %d %s\r\n"
                        "Sec-WebSocket-Version: 13\r\n"
                        "Content-Type: text/plain; charset=utf-8\r\n"
                        "Content-Length: %d\r\n"
                        "Connection: close\r\n\r\n%s",
                        status,
                        reason,
                        blen,
                        body);
    } else {
        hlen = snprintf(hdr,
                        sizeof(hdr),
                        "HTTP/1.1 %d %s\r\n"
                        "Content-Type: text/plain; charset=utf-8\r\n"
                        "Content-Length: %d\r\n"
                        "Connection: close\r\n\r\n%s",
                        status,
                        reason,
                        blen,
                        body);
    }
    if (hlen > 0)
        (void)summa_http_ws__send_all_blocking(conn->client_fd, hdr, (size_t)hlen);
    conn->response_sent = true;
}

int summa_http_ws_accept_handshake(SummaHttpConn*     conn,
                                   const char* const* protocols,
                                   size_t             protocol_count,
                                   const char**       out_selected_proto) {
    if (out_selected_proto)
        *out_selected_proto = nullptr;
    if (!conn || conn->client_fd < 0 || !conn->req)
        return -1;

    const SummaHttpRequest* req = conn->req;
    if (!summa_http_ws_is_upgrade_request(req)) {
        summa_http_ws__send_handshake_error(conn, 400, false);
        return -1;
    }

    /* Validate Sec-WebSocket-Version: must be exactly 13 (426 Upgrade Required otherwise). */
    const char* ver_vals[4] = {nullptr};
    size_t      ver_count   = summa_http_request_header_all(req, "sec-websocket-version", ver_vals, 4u);
    if (ver_count == 0u) {
        summa_http_ws__send_handshake_error(conn, 400, false);
        return -1;
    }
    if (ver_count > 1u) {
        summa_http_ws__send_handshake_error(conn, 426, true);
        return -1;
    }
    const char* ver_s   = nullptr;
    size_t      ver_len = 0u;
    summa_http_ws__trim_ows(ver_vals[0], &ver_s, &ver_len);
    if (ver_len != 2u || memcmp(ver_s, "13", 2u) != 0) {
        summa_http_ws__send_handshake_error(conn, 426, true);
        return -1;
    }

    /* Validate Sec-WebSocket-Key: single header, strict Base64 decoding to exactly 16 bytes. */
    const char* key_vals[4] = {nullptr};
    size_t      key_count   = summa_http_request_header_all(req, "sec-websocket-key", key_vals, 4u);
    if (key_count != 1u || !key_vals[0]) {
        summa_http_ws__send_handshake_error(conn, 400, false);
        return -1;
    }
    const char* key_s   = nullptr;
    size_t      key_len = 0u;
    summa_http_ws__trim_ows(key_vals[0], &key_s, &key_len);
    uint8_t key_raw[20];
    size_t  key_raw_len = 0u;
    if (key_len != 24u || !summa_http_ws_base64_decode(key_s, key_len, key_raw, sizeof(key_raw), &key_raw_len) ||
        key_raw_len != 16u) {
        summa_http_ws__send_handshake_error(conn, 400, false);
        return -1;
    }

    char accept_val[32];
    if (!summa_http_ws_compute_accept(key_vals[0], accept_val)) {
        summa_http_ws__send_handshake_error(conn, 400, false);
        return -1;
    }

    const char* selected = summa_http_ws__select_subprotocol(req, protocols, protocol_count);
    char        resp_buf[1024];
    int         rlen = 0;
    if (selected && *selected) {
        rlen = snprintf(resp_buf,
                        sizeof(resp_buf),
                        "HTTP/1.1 101 Switching Protocols\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: Upgrade\r\n"
                        "Sec-WebSocket-Accept: %s\r\n"
                        "Sec-WebSocket-Protocol: %s\r\n\r\n",
                        accept_val,
                        selected);
    } else {
        rlen = snprintf(resp_buf,
                        sizeof(resp_buf),
                        "HTTP/1.1 101 Switching Protocols\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: Upgrade\r\n"
                        "Sec-WebSocket-Accept: %s\r\n\r\n",
                        accept_val);
    }
    if (rlen <= 0 || (size_t)rlen >= sizeof(resp_buf))
        return -1;

    if (!summa_http_ws__send_all_blocking(conn->client_fd, resp_buf, (size_t)rlen))
        return -1;

    conn->response_sent = true;
    int fd              = summa_http_conn_hijack(conn);
    if (fd < 0)
        return -1;
    if (out_selected_proto)
        *out_selected_proto = selected;
    return fd;
}

/* ── RFC 6455 Frame Encoder ───────────────────────────────────────────────── */

static bool summa_http_ws__opcode_is_valid(uint8_t op) {
    return op == 0x0u || op == 0x1u || op == 0x2u || op == 0x8u || op == 0x9u || op == 0xAu;
}

size_t summa_http_ws_frame_wire_size(size_t payload_len, bool masked) {
    size_t hdr = 2u;
    if (payload_len >= 126u && payload_len <= 65535u)
        hdr += 2u;
    else if (payload_len > 65535u)
        hdr += 8u;
    if (masked)
        hdr += 4u;
    if (payload_len > SIZE_MAX - hdr)
        return 0u;
    return hdr + payload_len;
}

size_t summa_http_ws_encode_frame(bool              fin,
                                  SummaHttpWsOpcode opcode,
                                  bool              masked,
                                  const uint8_t     mask_key[4],
                                  const uint8_t*    payload,
                                  size_t            payload_len,
                                  uint8_t*          out_buf,
                                  size_t            out_cap) {
    uint8_t op = (uint8_t)opcode;
    if (!summa_http_ws__opcode_is_valid(op))
        return 0u;
    if (op >= 0x8u && (!fin || payload_len > 125u))
        return 0u;
    if (payload_len > 0u && !payload)
        return 0u;

    size_t total = summa_http_ws_frame_wire_size(payload_len, masked);
    if (total == 0u || !out_buf || out_cap < total)
        return 0u;

    size_t pos     = 0u;
    out_buf[pos++] = (uint8_t)((fin ? 0x80u : 0x00u) | (op & 0x0Fu));
    uint8_t mbit   = masked ? 0x80u : 0x00u;

    if (payload_len <= 125u) {
        out_buf[pos++] = (uint8_t)(mbit | (uint8_t)payload_len);
    } else if (payload_len <= 65535u) {
        out_buf[pos++] = (uint8_t)(mbit | 126u);
        out_buf[pos++] = (uint8_t)((payload_len >> 8) & 0xFFu);
        out_buf[pos++] = (uint8_t)(payload_len & 0xFFu);
    } else {
        uint64_t l64   = (uint64_t)payload_len;
        out_buf[pos++] = (uint8_t)(mbit | 127u);
        for (size_t i = 0u; i < 8u; ++i)
            out_buf[pos++] = (uint8_t)((l64 >> (56u - i * 8u)) & 0xFFu);
    }

    uint8_t key[4] = {0};
    if (masked) {
        if (mask_key)
            memcpy(key, mask_key, 4u);
        else
            summa_http_ws__random_mask(key);
        memcpy(out_buf + pos, key, 4u);
        pos += 4u;
    }

    if (payload_len > 0u) {
        if (masked) {
            for (size_t i = 0u; i < payload_len; ++i)
                out_buf[pos + i] = (uint8_t)(payload[i] ^ key[i & 3u]);
        } else {
            memcpy(out_buf + pos, payload, payload_len);
        }
        pos += payload_len;
    }
    return pos;
}

bool summa_http_ws_encode_frame_alloc(bool              fin,
                                      SummaHttpWsOpcode opcode,
                                      bool              masked,
                                      const uint8_t     mask_key[4],
                                      const uint8_t*    payload,
                                      size_t            payload_len,
                                      uint8_t**         out_buf,
                                      size_t*           out_len) {
    if (out_buf)
        *out_buf = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_buf)
        return false;

    size_t wire_sz = summa_http_ws_frame_wire_size(payload_len, masked);
    if (wire_sz == 0u)
        return false;
    uint8_t* buf = malloc(wire_sz);
    if (!buf)
        return false;

    size_t written = summa_http_ws_encode_frame(fin, opcode, masked, mask_key, payload, payload_len, buf, wire_sz);
    if (written == 0u) {
        free(buf);
        return false;
    }
    *out_buf = buf;
    if (out_len)
        *out_len = written;
    return true;
}

bool summa_http_ws_encode_close_alloc(bool          masked,
                                      const uint8_t mask_key[4],
                                      uint16_t      code,
                                      const char*   reason,
                                      size_t        reason_len,
                                      uint8_t**     out_buf,
                                      size_t*       out_len) {
    if (code == 0u) {
        return summa_http_ws_encode_frame_alloc(
            true, SUMMA_HTTP_WS_OPCODE_CLOSE, masked, mask_key, nullptr, 0u, out_buf, out_len);
    }
    if (!summa_http_ws_close_code_is_valid_wire(code))
        return false;
    if (reason_len > 123u)
        return false;
    if (reason_len > 0u && (!reason || !summa_utf8_validate(reason, reason_len, nullptr)))
        return false;

    uint8_t body[125];
    body[0] = (uint8_t)((code >> 8) & 0xFFu);
    body[1] = (uint8_t)(code & 0xFFu);
    if (reason_len > 0u)
        memcpy(body + 2u, reason, reason_len);

    return summa_http_ws_encode_frame_alloc(
        true, SUMMA_HTTP_WS_OPCODE_CLOSE, masked, mask_key, body, 2u + reason_len, out_buf, out_len);
}

/* ── RFC 6455 Incremental Frame Decoder ───────────────────────────────────── */

enum {
    SUMMA_HTTP_WS__DEC_HDR = 0,
    SUMMA_HTTP_WS__DEC_PAYLOAD,
    SUMMA_HTTP_WS__DEC_ERROR,
};

void summa_http_ws_decoder_init(SummaHttpWsDecoder* dec, const SummaHttpWsDecoderConfig* cfg) {
    if (!dec)
        return;
    memset(dec, 0, sizeof(*dec));
    dec->role = cfg ? cfg->role : SUMMA_HTTP_WS_ROLE_SERVER;
    dec->max_frame_bytes =
        (cfg && cfg->max_frame_bytes > 0u) ? cfg->max_frame_bytes : SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES;
    dec->max_message_bytes =
        (cfg && cfg->max_message_bytes > 0u) ? cfg->max_message_bytes : SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES;
    dec->state    = SUMMA_HTTP_WS__DEC_HDR;
    dec->hdr_need = 2u;
}

void summa_http_ws_decoder_reset(SummaHttpWsDecoder* dec) {
    if (!dec)
        return;
    dec->state             = SUMMA_HTTP_WS__DEC_HDR;
    dec->hdr_have          = 0u;
    dec->hdr_need          = 2u;
    dec->frame_fin         = false;
    dec->frame_opcode      = SUMMA_HTTP_WS_OPCODE_CONT;
    dec->frame_masked      = false;
    dec->frame_is_control  = false;
    dec->frame_payload_len = 0u;
    dec->frame_pos         = 0u;
    dec->in_frag           = false;
    dec->frag_opcode       = SUMMA_HTTP_WS_OPCODE_CONT;
    dec->msg_len           = 0u;
    dec->msg_ready         = false;
    dec->error_code        = 0u;
}

void summa_http_ws_decoder_free(SummaHttpWsDecoder* dec) {
    if (!dec)
        return;
    free(dec->msg_buf);
    memset(dec, 0, sizeof(*dec));
}

static SummaHttpWsDecodeStatus summa_http_ws__dec_fail(SummaHttpWsDecoder* dec, uint16_t code) {
    dec->state      = SUMMA_HTTP_WS__DEC_ERROR;
    dec->error_code = code;
    return SUMMA_HTTP_WS_DECODE_ERROR;
}

static bool summa_http_ws__dec_msg_reserve(SummaHttpWsDecoder* dec, size_t extra) {
    if (extra > SIZE_MAX - 1u - dec->msg_len)
        return false;
    size_t need = dec->msg_len + extra + 1u;
    if (need <= dec->msg_cap)
        return true;
    size_t ncap = dec->msg_cap ? dec->msg_cap * 2u : 256u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    uint8_t* nb = realloc(dec->msg_buf, ncap);
    if (!nb)
        return false;
    dec->msg_buf = nb;
    dec->msg_cap = ncap;
    return true;
}

SummaHttpWsDecodeStatus summa_http_ws_decoder_feed(SummaHttpWsDecoder* dec,
                                                   const uint8_t*      input,
                                                   size_t              input_len,
                                                   size_t*             out_consumed,
                                                   SummaHttpWsEvent*   out_event) {
    static const uint8_t EMPTY_DATA[1] = {0};

    if (out_consumed)
        *out_consumed = 0u;
    if (out_event)
        memset(out_event, 0, sizeof(*out_event));
    if (!dec)
        return SUMMA_HTTP_WS_DECODE_ERROR;
    if (dec->state == SUMMA_HTTP_WS__DEC_ERROR)
        return SUMMA_HTTP_WS_DECODE_ERROR;
    if (input_len > 0u && !input)
        return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);

    if (dec->msg_ready) {
        dec->msg_len   = 0u;
        dec->msg_ready = false;
    }

    size_t pos = 0u;
    for (;;) {
        if (dec->state == SUMMA_HTTP_WS__DEC_HDR) {
            if (pos >= input_len)
                break;

            /* Read initial 2-byte header first to determine extended length & mask presence. */
            if (dec->hdr_have < 2u) {
                size_t need = 2u - dec->hdr_have;
                size_t take = (input_len - pos < need) ? (input_len - pos) : need;
                memcpy(dec->hdr_buf + dec->hdr_have, input + pos, take);
                dec->hdr_have += take;
                pos += take;
                if (dec->hdr_have < 2u)
                    break;

                uint8_t b0 = dec->hdr_buf[0];
                uint8_t b1 = dec->hdr_buf[1];

                if ((b0 & 0x70u) != 0u) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                }

                uint8_t op = (uint8_t)(b0 & 0x0Fu);
                if (!summa_http_ws__opcode_is_valid(op)) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                }

                bool    fin     = (b0 & 0x80u) != 0u;
                bool    masked  = (b1 & 0x80u) != 0u;
                bool    is_ctrl = (op >= 0x8u);
                uint8_t len7    = (uint8_t)(b1 & 0x7Fu);

                if ((dec->role == SUMMA_HTTP_WS_ROLE_SERVER && !masked) ||
                    (dec->role == SUMMA_HTTP_WS_ROLE_CLIENT && masked)) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                }

                if (is_ctrl && (!fin || len7 > 125u)) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                }

                if (!is_ctrl) {
                    if (op == SUMMA_HTTP_WS_OPCODE_CONT) {
                        if (!dec->in_frag) {
                            if (out_consumed)
                                *out_consumed = pos;
                            return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                        }
                    } else {
                        if (dec->in_frag) {
                            if (out_consumed)
                                *out_consumed = pos;
                            return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                        }
                    }
                }

                dec->frame_fin        = fin;
                dec->frame_opcode     = (SummaHttpWsOpcode)op;
                dec->frame_masked     = masked;
                dec->frame_is_control = is_ctrl;

                size_t ext    = (len7 == 126u) ? 2u : (len7 == 127u ? 8u : 0u);
                dec->hdr_need = 2u + ext + (masked ? 4u : 0u);
            }

            if (dec->hdr_have < dec->hdr_need) {
                size_t need = dec->hdr_need - dec->hdr_have;
                size_t take = (input_len - pos < need) ? (input_len - pos) : need;
                memcpy(dec->hdr_buf + dec->hdr_have, input + pos, take);
                dec->hdr_have += take;
                pos += take;
                if (dec->hdr_have < dec->hdr_need)
                    break;
            }

            /* Complete frame header received. */
            uint8_t  len7    = (uint8_t)(dec->hdr_buf[1] & 0x7Fu);
            uint64_t plen    = 0u;
            size_t   mask_at = 2u;
            if (len7 <= 125u) {
                plen = len7;
            } else if (len7 == 126u) {
                plen    = ((uint64_t)dec->hdr_buf[2] << 8) | (uint64_t)dec->hdr_buf[3];
                mask_at = 4u;
            } else {
                if ((dec->hdr_buf[2] & 0x80u) != 0u) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                }
                for (size_t i = 0u; i < 8u; ++i)
                    plen = (plen << 8) | (uint64_t)dec->hdr_buf[2u + i];
                mask_at = 10u;
            }

            if (dec->frame_masked)
                memcpy(dec->frame_mask, dec->hdr_buf + mask_at, 4u);

            if (plen > (uint64_t)(SIZE_MAX - 1u) || (dec->max_frame_bytes > 0u && plen > dec->max_frame_bytes)) {
                if (out_consumed)
                    *out_consumed = pos;
                return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_MESSAGE_TOO_BIG);
            }

            if (!dec->frame_is_control) {
                size_t base = (dec->frame_opcode == SUMMA_HTTP_WS_OPCODE_CONT) ? dec->msg_len : 0u;
                if (dec->max_message_bytes > 0u &&
                    ((size_t)plen > dec->max_message_bytes || base > dec->max_message_bytes - (size_t)plen)) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_MESSAGE_TOO_BIG);
                }
                if (dec->frame_opcode != SUMMA_HTTP_WS_OPCODE_CONT)
                    dec->msg_len = 0u;
            }

            dec->frame_payload_len = plen;
            dec->frame_pos         = 0u;
            dec->state             = SUMMA_HTTP_WS__DEC_PAYLOAD;
        }

        if (dec->state == SUMMA_HTTP_WS__DEC_PAYLOAD) {
            uint64_t rem = dec->frame_payload_len - dec->frame_pos;
            if (rem > 0u) {
                if (pos >= input_len)
                    break;
                size_t avail = input_len - pos;
                size_t take  = ((uint64_t)avail < rem) ? avail : (size_t)rem;

                if (dec->frame_is_control) {
                    uint8_t* dst = dec->ctrl_buf + dec->frame_pos;
                    if (dec->frame_masked) {
                        for (size_t i = 0u; i < take; ++i)
                            dst[i] = (uint8_t)(input[pos + i] ^ dec->frame_mask[(dec->frame_pos + i) & 3u]);
                    } else {
                        memcpy(dst, input + pos, take);
                    }
                } else {
                    if (!summa_http_ws__dec_msg_reserve(dec, take)) {
                        if (out_consumed)
                            *out_consumed = pos;
                        return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_INTERNAL_ERROR);
                    }
                    uint8_t* dst = dec->msg_buf + dec->msg_len;
                    if (dec->frame_masked) {
                        for (size_t i = 0u; i < take; ++i)
                            dst[i] = (uint8_t)(input[pos + i] ^ dec->frame_mask[(dec->frame_pos + i) & 3u]);
                    } else {
                        memcpy(dst, input + pos, take);
                    }
                    dec->msg_len += take;
                }

                dec->frame_pos += take;
                pos += take;
                if (dec->frame_pos < dec->frame_payload_len)
                    break;
            }

            /* Complete frame decoded; reset header state before emitting/continuing. */
            bool              fin      = dec->frame_fin;
            SummaHttpWsOpcode op       = dec->frame_opcode;
            bool              is_ctrl  = dec->frame_is_control;
            size_t            ctrl_len = (size_t)dec->frame_payload_len;

            dec->state    = SUMMA_HTTP_WS__DEC_HDR;
            dec->hdr_have = 0u;
            dec->hdr_need = 2u;

            if (is_ctrl) {
                dec->ctrl_buf[ctrl_len] = '\0';
                if (op == SUMMA_HTTP_WS_OPCODE_PING) {
                    if (out_consumed)
                        *out_consumed = pos;
                    if (out_event) {
                        out_event->kind = SUMMA_HTTP_WS_EVENT_PING;
                        out_event->data = dec->ctrl_buf;
                        out_event->len  = ctrl_len;
                    }
                    return SUMMA_HTTP_WS_DECODE_EVENT;
                }
                if (op == SUMMA_HTTP_WS_OPCODE_PONG) {
                    if (out_consumed)
                        *out_consumed = pos;
                    if (out_event) {
                        out_event->kind = SUMMA_HTTP_WS_EVENT_PONG;
                        out_event->data = dec->ctrl_buf;
                        out_event->len  = ctrl_len;
                    }
                    return SUMMA_HTTP_WS_DECODE_EVENT;
                }
                /* SUMMA_HTTP_WS_OPCODE_CLOSE */
                if (ctrl_len == 1u) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                }
                uint16_t       ccode = SUMMA_HTTP_WS_CLOSE_NO_STATUS;
                const uint8_t* rptr  = EMPTY_DATA;
                size_t         rlen  = 0u;
                if (ctrl_len >= 2u) {
                    ccode = (uint16_t)(((uint16_t)dec->ctrl_buf[0] << 8) | (uint16_t)dec->ctrl_buf[1]);
                    if (!summa_http_ws_close_code_is_valid_wire(ccode)) {
                        if (out_consumed)
                            *out_consumed = pos;
                        return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR);
                    }
                    rptr = dec->ctrl_buf + 2u;
                    rlen = ctrl_len - 2u;
                    if (rlen > 0u && !summa_utf8_validate((const char*)rptr, rlen, nullptr)) {
                        if (out_consumed)
                            *out_consumed = pos;
                        return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_INVALID_PAYLOAD);
                    }
                }
                if (out_consumed)
                    *out_consumed = pos;
                if (out_event) {
                    out_event->kind       = SUMMA_HTTP_WS_EVENT_CLOSE;
                    out_event->data       = rptr;
                    out_event->len        = rlen;
                    out_event->close_code = ccode;
                }
                return SUMMA_HTTP_WS_DECODE_EVENT;
            }

            /* Data frame: single or fragmented. */
            SummaHttpWsOpcode msg_op = op;
            if (!dec->in_frag) {
                if (!fin) {
                    dec->in_frag     = true;
                    dec->frag_opcode = op;
                    continue;
                }
            } else {
                if (!fin)
                    continue;
                msg_op       = dec->frag_opcode;
                dec->in_frag = false;
            }

            const uint8_t* mdata = dec->msg_buf ? dec->msg_buf : EMPTY_DATA;
            if (dec->msg_buf)
                dec->msg_buf[dec->msg_len] = '\0';

            if (msg_op == SUMMA_HTTP_WS_OPCODE_TEXT) {
                if (dec->msg_len > 0u && !summa_utf8_validate((const char*)mdata, dec->msg_len, nullptr)) {
                    if (out_consumed)
                        *out_consumed = pos;
                    return summa_http_ws__dec_fail(dec, SUMMA_HTTP_WS_CLOSE_INVALID_PAYLOAD);
                }
            }

            dec->msg_ready = true;
            if (out_consumed)
                *out_consumed = pos;
            if (out_event) {
                out_event->kind =
                    (msg_op == SUMMA_HTTP_WS_OPCODE_TEXT) ? SUMMA_HTTP_WS_EVENT_TEXT : SUMMA_HTTP_WS_EVENT_BINARY;
                out_event->data = mdata;
                out_event->len  = dec->msg_len;
            }
            return SUMMA_HTTP_WS_DECODE_EVENT;
        }
    }

    if (out_consumed)
        *out_consumed = pos;
    return SUMMA_HTTP_WS_DECODE_OK;
}

/* ── Non-Starving Poll-Driven WebSocket Session Hub ───────────────────────── */

#if SUMMA_WP_C11_THREADS
typedef mtx_t  summa_http_ws__mutex_t;
typedef thrd_t summa_http_ws__thread_t;
#define SUMMA_HTTP_WS__THREAD_RET int
#define SUMMA_HTTP_WS__THREAD_EXIT 0
static void summa_http_ws__mu_init(summa_http_ws__mutex_t* mu) {
    mtx_init(mu, mtx_plain);
}
static void summa_http_ws__mu_destroy(summa_http_ws__mutex_t* mu) {
    mtx_destroy(mu);
}
static void summa_http_ws__mu_lock(summa_http_ws__mutex_t* mu) {
    mtx_lock(mu);
}
static void summa_http_ws__mu_unlock(summa_http_ws__mutex_t* mu) {
    mtx_unlock(mu);
}
#else
typedef pthread_mutex_t summa_http_ws__mutex_t;
typedef pthread_t       summa_http_ws__thread_t;
#define SUMMA_HTTP_WS__THREAD_RET void*
#define SUMMA_HTTP_WS__THREAD_EXIT nullptr
static void             summa_http_ws__mu_init(summa_http_ws__mutex_t* mu) {
    pthread_mutex_init(mu, nullptr);
}
static void summa_http_ws__mu_destroy(summa_http_ws__mutex_t* mu) {
    pthread_mutex_destroy(mu);
}
static void summa_http_ws__mu_lock(summa_http_ws__mutex_t* mu) {
    pthread_mutex_lock(mu);
}
static void summa_http_ws__mu_unlock(summa_http_ws__mutex_t* mu) {
    pthread_mutex_unlock(mu);
}
#endif

struct SummaHttpWsSession {
    uint64_t               id;
    SummaHttpWsHub*        hub;
    SummaHttpWsRole        role;
    int                    fd;
    char*                  path;
    char*                  protocol;
    char                   remote_addr[64];
    SummaHttpWsCallbacks   callbacks;
    void*                  session_userdata;
    SummaHttpWsDecoder     decoder;
    uint8_t*               initial_bytes;
    size_t                 initial_len;
    atomic_size_t          refcount;
    summa_http_ws__mutex_t send_mu;
    uint8_t*               out_buf;
    size_t                 out_len;
    size_t                 out_cap;
    size_t                 out_pos;
    bool                   close_sent;
    bool                   close_received;
    bool                   closing;
    bool                   closed;
    bool                   close_called;
    uint64_t               close_deadline_ms;
    uint16_t               close_code;
    char                   close_reason[128];
    size_t                 close_reason_len;
};

struct SummaHttpWsHub {
    SummaHttpWsHubConfig    cfg;
    int                     wake_pipe[2];
    atomic_bool             running;
    atomic_bool             stop_requested;
    bool                    thread_started;
    summa_http_ws__thread_t poll_thread;
    summa_http_ws__mutex_t  mu;
    uint64_t                next_session_id;
    SummaHttpWsSession**    pending;
    size_t                  pending_count;
    size_t                  pending_cap;
    SummaHttpWsSession**    sessions;
    size_t                  session_count;
    size_t                  session_cap;
};

static void summa_http_ws__hub_wake(SummaHttpWsHub* hub) {
    if (!hub || hub->wake_pipe[1] < 0)
        return;
    uint8_t b = 1u;
    ssize_t n = write(hub->wake_pipe[1], &b, 1u);
    (void)n;
}

static void summa_http_ws__session_destroy(SummaHttpWsSession* ws) {
    if (!ws)
        return;
    if (ws->fd >= 0) {
        close(ws->fd);
        ws->fd = -1;
    }
    free(ws->path);
    free(ws->protocol);
    free(ws->initial_bytes);
    free(ws->out_buf);
    summa_http_ws_decoder_free(&ws->decoder);
    summa_http_ws__mu_destroy(&ws->send_mu);
    free(ws);
}

void summa_http_ws_session_retain(SummaHttpWsSession* ws) {
    if (!ws)
        return;
    atomic_fetch_add(&ws->refcount, 1u);
}

void summa_http_ws_session_release(SummaHttpWsSession* ws) {
    if (!ws)
        return;
    if (atomic_fetch_sub(&ws->refcount, 1u) == 1u)
        summa_http_ws__session_destroy(ws);
}

uint64_t summa_http_ws_session_id(const SummaHttpWsSession* ws) {
    return ws ? ws->id : 0u;
}

const char* summa_http_ws_session_path(const SummaHttpWsSession* ws) {
    return (ws && ws->path) ? ws->path : "/";
}

const char* summa_http_ws_session_protocol(const SummaHttpWsSession* ws) {
    return ws ? ws->protocol : nullptr;
}

const char* summa_http_ws_session_remote_addr(const SummaHttpWsSession* ws) {
    return ws ? ws->remote_addr : "";
}

void* summa_http_ws_session_userdata(const SummaHttpWsSession* ws) {
    return ws ? ws->session_userdata : nullptr;
}

void summa_http_ws_session_set_userdata(SummaHttpWsSession* ws, void* userdata) {
    if (ws)
        ws->session_userdata = userdata;
}

SummaHttpWsHub* summa_http_ws_session_hub(const SummaHttpWsSession* ws) {
    return ws ? ws->hub : nullptr;
}

static bool summa_http_ws__enqueue_bytes_locked(SummaHttpWsSession* ws, const uint8_t* data, size_t len) {
    if (len == 0u)
        return true;
    size_t queued = ws->out_len - ws->out_pos;
    size_t limit  = (ws->hub && ws->hub->cfg.max_send_queue > 0u) ? ws->hub->cfg.max_send_queue
                                                                  : SUMMA_HTTP_WS_DEFAULT_MAX_SEND_QUEUE;
    if (len > limit || queued > limit - len)
        return false;

    /* Compact buffer if prefix has been drained. */
    if (ws->out_pos > 0u) {
        if (queued > 0u)
            memmove(ws->out_buf, ws->out_buf + ws->out_pos, queued);
        ws->out_pos = 0u;
        ws->out_len = queued;
    }

    if (ws->out_len + len > ws->out_cap) {
        size_t ncap = ws->out_cap ? ws->out_cap * 2u : 1024u;
        while (ncap < ws->out_len + len)
            ncap *= 2u;
        uint8_t* nb = realloc(ws->out_buf, ncap);
        if (!nb)
            return false;
        ws->out_buf = nb;
        ws->out_cap = ncap;
    }

    memcpy(ws->out_buf + ws->out_len, data, len);
    ws->out_len += len;
    return true;
}

static bool
summa_http_ws__send_frame(SummaHttpWsSession* ws, SummaHttpWsOpcode opcode, const uint8_t* payload, size_t len) {
    if (!ws)
        return false;
    bool     masked = (ws->role == SUMMA_HTTP_WS_ROLE_CLIENT);
    uint8_t* frame  = nullptr;
    size_t   flen   = 0u;
    if (!summa_http_ws_encode_frame_alloc(true, opcode, masked, nullptr, payload, len, &frame, &flen))
        return false;

    summa_http_ws__mu_lock(&ws->send_mu);
    bool ok = false;
    if (!ws->closed && !ws->close_sent)
        ok = summa_http_ws__enqueue_bytes_locked(ws, frame, flen);
    summa_http_ws__mu_unlock(&ws->send_mu);
    free(frame);

    if (ok)
        summa_http_ws__hub_wake(ws->hub);
    return ok;
}

bool summa_http_ws_send_text(SummaHttpWsSession* ws, const char* text, size_t len) {
    if (!ws || (len > 0u && !text))
        return false;
    if (len > 0u && !summa_utf8_validate(text, len, nullptr))
        return false;
    return summa_http_ws__send_frame(ws, SUMMA_HTTP_WS_OPCODE_TEXT, (const uint8_t*)text, len);
}

bool summa_http_ws_send_binary(SummaHttpWsSession* ws, const uint8_t* data, size_t len) {
    if (!ws || (len > 0u && !data))
        return false;
    return summa_http_ws__send_frame(ws, SUMMA_HTTP_WS_OPCODE_BINARY, data, len);
}

bool summa_http_ws_send_ping(SummaHttpWsSession* ws, const uint8_t* data, size_t len) {
    if (!ws || len > 125u || (len > 0u && !data))
        return false;
    return summa_http_ws__send_frame(ws, SUMMA_HTTP_WS_OPCODE_PING, data, len);
}

bool summa_http_ws_send_pong(SummaHttpWsSession* ws, const uint8_t* data, size_t len) {
    if (!ws || len > 125u || (len > 0u && !data))
        return false;
    return summa_http_ws__send_frame(ws, SUMMA_HTTP_WS_OPCODE_PONG, data, len);
}

static bool summa_http_ws__enqueue_close(
    SummaHttpWsSession* ws, uint16_t code, const char* reason, size_t rlen, bool force_closing) {
    if (!ws)
        return false;
    bool     masked = (ws->role == SUMMA_HTTP_WS_ROLE_CLIENT);
    uint8_t* frame  = nullptr;
    size_t   flen   = 0u;
    if (!summa_http_ws_encode_close_alloc(masked, nullptr, code, reason, rlen, &frame, &flen))
        return false;

    summa_http_ws__mu_lock(&ws->send_mu);
    bool ok = false;
    if (!ws->closed && !ws->close_sent) {
        ok = summa_http_ws__enqueue_bytes_locked(ws, frame, flen);
        if (ok) {
            ws->close_sent = true;
            if (ws->close_code == 0u) {
                ws->close_code = code ? code : SUMMA_HTTP_WS_CLOSE_NO_STATUS;
                size_t copy    = (rlen < sizeof(ws->close_reason) - 1u) ? rlen : (sizeof(ws->close_reason) - 1u);
                if (copy > 0u && reason)
                    memcpy(ws->close_reason, reason, copy);
                ws->close_reason[copy] = '\0';
                ws->close_reason_len   = copy;
            }
            if (force_closing || ws->close_received)
                ws->closing = true;
            else
                ws->close_deadline_ms = summa_http_ws__now_ms() + 1000u;
        }
    }
    summa_http_ws__mu_unlock(&ws->send_mu);
    free(frame);

    if (ok)
        summa_http_ws__hub_wake(ws->hub);
    return ok;
}

bool summa_http_ws_close(SummaHttpWsSession* ws, uint16_t code, const char* reason) {
    size_t rlen = reason ? strlen(reason) : 0u;
    return summa_http_ws__enqueue_close(ws, code, reason, rlen, false);
}

static void summa_http_ws__session_flush_nonblock(SummaHttpWsSession* ws) {
    if (!ws || ws->fd < 0)
        return;

    summa_http_ws__mu_lock(&ws->send_mu);
    while (!ws->closed && ws->out_pos < ws->out_len) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        ssize_t n = send(ws->fd, ws->out_buf + ws->out_pos, ws->out_len - ws->out_pos, flags);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            ws->closed = true;
            if (ws->close_code == 0u)
                ws->close_code = SUMMA_HTTP_WS_CLOSE_ABNORMAL;
            break;
        }
        if (n == 0) {
            ws->closed = true;
            if (ws->close_code == 0u)
                ws->close_code = SUMMA_HTTP_WS_CLOSE_ABNORMAL;
            break;
        }
        ws->out_pos += (size_t)n;
    }
    if (ws->out_pos >= ws->out_len) {
        ws->out_pos = 0u;
        ws->out_len = 0u;
        if (ws->closing)
            ws->closed = true;
    }
    summa_http_ws__mu_unlock(&ws->send_mu);
}

static void summa_http_ws__session_process_bytes(SummaHttpWsSession* ws, const uint8_t* data, size_t len) {
    size_t off = 0u;
    while (off < len) {
        summa_http_ws__mu_lock(&ws->send_mu);
        bool stop = (ws->closed || ws->closing || ws->close_received);
        summa_http_ws__mu_unlock(&ws->send_mu);
        if (stop)
            break;

        size_t                  consumed = 0u;
        SummaHttpWsEvent        ev       = {0};
        SummaHttpWsDecodeStatus st = summa_http_ws_decoder_feed(&ws->decoder, data + off, len - off, &consumed, &ev);
        off += consumed;

        if (st == SUMMA_HTTP_WS_DECODE_OK)
            break;

        if (st == SUMMA_HTTP_WS_DECODE_ERROR) {
            uint16_t err_code = ws->decoder.error_code ? ws->decoder.error_code : SUMMA_HTTP_WS_CLOSE_PROTOCOL_ERROR;
            const char* err_msg =
                (err_code == SUMMA_HTTP_WS_CLOSE_INVALID_PAYLOAD)
                    ? "invalid utf-8"
                    : (err_code == SUMMA_HTTP_WS_CLOSE_MESSAGE_TOO_BIG ? "message too big" : "protocol error");
            (void)summa_http_ws__enqueue_close(ws, err_code, err_msg, strlen(err_msg), true);
            summa_http_ws__session_flush_nonblock(ws);
            break;
        }

        /* SUMMA_HTTP_WS_DECODE_EVENT */
        switch (ev.kind) {
        case SUMMA_HTTP_WS_EVENT_TEXT:
            if (ws->callbacks.on_message) {
                ws->callbacks.on_message(ws, SUMMA_HTTP_WS_OPCODE_TEXT, ev.data, ev.len, ws->callbacks.userdata);
                summa_http_ws__session_flush_nonblock(ws);
            }
            break;
        case SUMMA_HTTP_WS_EVENT_BINARY:
            if (ws->callbacks.on_message) {
                ws->callbacks.on_message(ws, SUMMA_HTTP_WS_OPCODE_BINARY, ev.data, ev.len, ws->callbacks.userdata);
                summa_http_ws__session_flush_nonblock(ws);
            }
            break;
        case SUMMA_HTTP_WS_EVENT_PING:
            (void)summa_http_ws_send_pong(ws, ev.data, ev.len);
            if (ws->callbacks.on_ping)
                ws->callbacks.on_ping(ws, ev.data, ev.len, ws->callbacks.userdata);
            summa_http_ws__session_flush_nonblock(ws);
            break;
        case SUMMA_HTTP_WS_EVENT_PONG:
            if (ws->callbacks.on_pong)
                ws->callbacks.on_pong(ws, ev.data, ev.len, ws->callbacks.userdata);
            break;
        case SUMMA_HTTP_WS_EVENT_CLOSE: {
            summa_http_ws__mu_lock(&ws->send_mu);
            ws->close_received = true;
            ws->close_code     = ev.close_code;
            size_t copy        = (ev.len < sizeof(ws->close_reason) - 1u) ? ev.len : (sizeof(ws->close_reason) - 1u);
            if (copy > 0u && ev.data)
                memcpy(ws->close_reason, ev.data, copy);
            ws->close_reason[copy] = '\0';
            ws->close_reason_len   = copy;
            bool already_sent      = ws->close_sent;
            if (already_sent)
                ws->closing = true;
            summa_http_ws__mu_unlock(&ws->send_mu);

            if (!already_sent) {
                uint16_t reply_code =
                    summa_http_ws_close_code_is_valid_wire(ev.close_code) ? ev.close_code : (uint16_t)0u;
                (void)summa_http_ws__enqueue_close(ws, reply_code, nullptr, 0u, true);
            }
            summa_http_ws__session_flush_nonblock(ws);
            return;
        }
        case SUMMA_HTTP_WS_EVENT_NONE:
        default:
            break;
        }
    }
}

static void summa_http_ws__finalize_session(SummaHttpWsSession* ws) {
    if (!ws)
        return;
    if (ws->fd >= 0) {
        close(ws->fd);
        ws->fd = -1;
    }
    if (!ws->close_called) {
        ws->close_called = true;
        if (ws->callbacks.on_close) {
            uint16_t code = ws->close_code ? ws->close_code : SUMMA_HTTP_WS_CLOSE_ABNORMAL;
            ws->callbacks.on_close(ws, code, ws->close_reason, ws->close_reason_len, ws->callbacks.userdata);
        }
    }
    summa_http_ws_session_release(ws);
}

static SUMMA_HTTP_WS__THREAD_RET summa_http_ws__hub_poll_main(void* raw) {
    SummaHttpWsHub* hub      = raw;
    struct pollfd*  pfds     = nullptr;
    size_t          pfds_cap = 0u;

    for (;;) {
        if (atomic_load(&hub->stop_requested))
            break;

        /* 1. Move any newly adopted pending sessions into active list. */
        SummaHttpWsSession** newly_added = nullptr;
        size_t               newly_count = 0u;

        summa_http_ws__mu_lock(&hub->mu);
        if (hub->pending_count > 0u) {
            if (hub->session_count + hub->pending_count > hub->session_cap) {
                size_t ncap = hub->session_cap ? hub->session_cap * 2u : 16u;
                while (ncap < hub->session_count + hub->pending_count)
                    ncap *= 2u;
                SummaHttpWsSession** ns = realloc(hub->sessions, ncap * sizeof(*ns));
                if (ns) {
                    hub->sessions    = ns;
                    hub->session_cap = ncap;
                }
            }
            newly_added = malloc(hub->pending_count * sizeof(*newly_added));
            for (size_t i = 0u; i < hub->pending_count; ++i) {
                SummaHttpWsSession* ws = hub->pending[i];
                if (hub->session_count < hub->session_cap) {
                    hub->sessions[hub->session_count++] = ws;
                    if (newly_added) {
                        summa_http_ws_session_retain(ws);
                        newly_added[newly_count++] = ws;
                    }
                } else {
                    summa_http_ws__finalize_session(ws);
                }
            }
            hub->pending_count = 0u;
        }
        summa_http_ws__mu_unlock(&hub->mu);

        for (size_t i = 0u; i < newly_count; ++i) {
            SummaHttpWsSession* ws = newly_added[i];
            if (ws->callbacks.on_open)
                ws->callbacks.on_open(ws, ws->callbacks.userdata);
            if (ws->initial_bytes && ws->initial_len > 0u) {
                uint8_t* init_b   = ws->initial_bytes;
                size_t   init_len = ws->initial_len;
                ws->initial_bytes = nullptr;
                ws->initial_len   = 0u;
                summa_http_ws__session_process_bytes(ws, init_b, init_len);
                free(init_b);
            }
            summa_http_ws__session_flush_nonblock(ws);
            summa_http_ws_session_release(ws);
        }
        free(newly_added);

        /* 2. Remove any closed sessions & check close handshake deadlines. */
        uint64_t             now_ms     = summa_http_ws__now_ms();
        SummaHttpWsSession** to_drop    = nullptr;
        size_t               drop_count = 0u;

        summa_http_ws__mu_lock(&hub->mu);
        size_t keep = 0u;
        for (size_t i = 0u; i < hub->session_count; ++i) {
            SummaHttpWsSession* ws = hub->sessions[i];
            summa_http_ws__mu_lock(&ws->send_mu);
            bool has_out = (ws->out_pos < ws->out_len);
            if (!ws->closed && ws->closing && !has_out)
                ws->closed = true;
            if (!ws->closed && ws->close_sent && !ws->close_received && ws->close_deadline_ms > 0u &&
                now_ms >= ws->close_deadline_ms && !has_out) {
                ws->closed = true;
            }
            bool is_closed = ws->closed;
            summa_http_ws__mu_unlock(&ws->send_mu);

            if (is_closed) {
                SummaHttpWsSession** nd = realloc(to_drop, (drop_count + 1u) * sizeof(*nd));
                if (nd) {
                    to_drop               = nd;
                    to_drop[drop_count++] = ws;
                } else {
                    hub->sessions[keep++] = ws;
                }
            } else {
                hub->sessions[keep++] = ws;
            }
        }
        hub->session_count = keep;

        /* 3. Build pollfd set for wake_pipe + active sessions. */
        size_t nfds = 1u + hub->session_count;
        if (nfds > pfds_cap) {
            size_t ncap = pfds_cap ? pfds_cap * 2u : 32u;
            while (ncap < nfds)
                ncap *= 2u;
            struct pollfd* np = realloc(pfds, ncap * sizeof(*np));
            if (np) {
                pfds     = np;
                pfds_cap = ncap;
            } else {
                nfds = pfds_cap;
            }
        }
        if (nfds > 0u) {
            pfds[0].fd      = hub->wake_pipe[0];
            pfds[0].events  = POLLIN;
            pfds[0].revents = 0;
        }
        size_t polled_sessions = (nfds > 1u) ? (nfds - 1u) : 0u;
        for (size_t i = 0u; i < polled_sessions; ++i) {
            SummaHttpWsSession* ws = hub->sessions[i];
            summa_http_ws__mu_lock(&ws->send_mu);
            bool has_out = (ws->out_pos < ws->out_len);
            summa_http_ws__mu_unlock(&ws->send_mu);
            pfds[1u + i].fd      = ws->fd;
            pfds[1u + i].events  = (short)(POLLIN | (has_out ? POLLOUT : 0));
            pfds[1u + i].revents = 0;
        }
        summa_http_ws__mu_unlock(&hub->mu);

        for (size_t i = 0u; i < drop_count; ++i)
            summa_http_ws__finalize_session(to_drop[i]);
        free(to_drop);

        if (atomic_load(&hub->stop_requested))
            break;

        int timeout =
            (hub->cfg.poll_timeout_ms > 0) ? hub->cfg.poll_timeout_ms : SUMMA_HTTP_WS_DEFAULT_POLL_TIMEOUT_MS;
        int pr = poll(pfds, (nfds_t)nfds, timeout);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pr == 0)
            continue;

        if (nfds > 0u && (pfds[0].revents & POLLIN)) {
            uint8_t drain[64];
            while (read(hub->wake_pipe[0], drain, sizeof(drain)) > 0) {
            }
        }

        /* 4. Handle ready sessions (snapshot active list safely since only poll thread mutates hub->sessions). */
        for (size_t i = 0u; i < polled_sessions; ++i) {
            short revents = pfds[1u + i].revents;
            if (revents == 0)
                continue;

            SummaHttpWsSession* ws = hub->sessions[i];
            if (revents & POLLOUT)
                summa_http_ws__session_flush_nonblock(ws);

            if (revents & (POLLIN | POLLHUP | POLLERR)) {
                uint8_t rbuf[8192];
                size_t  budget = 65536u;
                while (budget > 0u) {
                    summa_http_ws__mu_lock(&ws->send_mu);
                    bool done_reading = (ws->closed || ws->closing || ws->close_received);
                    summa_http_ws__mu_unlock(&ws->send_mu);
                    if (done_reading)
                        break;

                    size_t  want = (budget < sizeof(rbuf)) ? budget : sizeof(rbuf);
                    ssize_t n    = recv(ws->fd, rbuf, want, 0);
                    if (n > 0) {
                        budget -= (size_t)n;
                        summa_http_ws__session_process_bytes(ws, rbuf, (size_t)n);
                    } else if (n == 0) {
                        summa_http_ws__mu_lock(&ws->send_mu);
                        ws->closed = true;
                        if (ws->close_code == 0u)
                            ws->close_code = SUMMA_HTTP_WS_CLOSE_ABNORMAL;
                        summa_http_ws__mu_unlock(&ws->send_mu);
                        break;
                    } else {
                        if (errno == EINTR)
                            continue;
                        if (errno == EAGAIN || errno == EWOULDBLOCK)
                            break;
                        summa_http_ws__mu_lock(&ws->send_mu);
                        ws->closed = true;
                        if (ws->close_code == 0u)
                            ws->close_code = SUMMA_HTTP_WS_CLOSE_ABNORMAL;
                        summa_http_ws__mu_unlock(&ws->send_mu);
                        break;
                    }
                }
            }
        }
    }

    /* Clean shutdown: gracefully close and finalize all active & pending sessions. */
    SummaHttpWsSession** remaining = nullptr;
    size_t               rem_count = 0u;
    summa_http_ws__mu_lock(&hub->mu);
    rem_count = hub->session_count + hub->pending_count;
    if (rem_count > 0u) {
        remaining = malloc(rem_count * sizeof(*remaining));
        size_t k  = 0u;
        for (size_t i = 0u; i < hub->session_count; ++i) {
            if (remaining)
                remaining[k++] = hub->sessions[i];
        }
        for (size_t i = 0u; i < hub->pending_count; ++i) {
            if (remaining)
                remaining[k++] = hub->pending[i];
        }
        hub->session_count = 0u;
        hub->pending_count = 0u;
    }
    summa_http_ws__mu_unlock(&hub->mu);

    for (size_t i = 0u; i < rem_count; ++i) {
        if (!remaining)
            break;
        SummaHttpWsSession* ws = remaining[i];
        (void)summa_http_ws__enqueue_close(ws, SUMMA_HTTP_WS_CLOSE_GOING_AWAY, "Going Away", 10u, true);
        summa_http_ws__session_flush_nonblock(ws);
        summa_http_ws__finalize_session(ws);
    }
    free(remaining);
    free(pfds);
    if (hub->cfg.on_poll_thread_exit)
        hub->cfg.on_poll_thread_exit(hub->cfg.poll_thread_userdata);
    return SUMMA_HTTP_WS__THREAD_EXIT;
}

SummaHttpWsHubConfig summa_http_ws_hub_config_default(void) {
    return (SummaHttpWsHubConfig){
        .max_sessions      = SUMMA_HTTP_WS_DEFAULT_MAX_SESSIONS,
        .max_frame_bytes   = SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES,
        .max_message_bytes = SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES,
        .max_send_queue    = SUMMA_HTTP_WS_DEFAULT_MAX_SEND_QUEUE,
        .poll_timeout_ms   = SUMMA_HTTP_WS_DEFAULT_POLL_TIMEOUT_MS,
    };
}

SummaHttpWsHub* summa_http_ws_hub_create(const SummaHttpWsHubConfig* cfg) {
    SummaHttpWsHubConfig c = cfg ? *cfg : summa_http_ws_hub_config_default();
    if (c.max_sessions == 0u)
        c.max_sessions = SUMMA_HTTP_WS_DEFAULT_MAX_SESSIONS;
    if (c.max_frame_bytes == 0u)
        c.max_frame_bytes = SUMMA_HTTP_WS_DEFAULT_MAX_FRAME_BYTES;
    if (c.max_message_bytes == 0u)
        c.max_message_bytes = SUMMA_HTTP_WS_DEFAULT_MAX_MESSAGE_BYTES;
    if (c.max_send_queue == 0u)
        c.max_send_queue = SUMMA_HTTP_WS_DEFAULT_MAX_SEND_QUEUE;
    if (c.poll_timeout_ms <= 0)
        c.poll_timeout_ms = SUMMA_HTTP_WS_DEFAULT_POLL_TIMEOUT_MS;

    SummaHttpWsHub* hub = calloc(1u, sizeof(*hub));
    if (!hub)
        return nullptr;
    hub->cfg             = c;
    hub->wake_pipe[0]    = -1;
    hub->wake_pipe[1]    = -1;
    hub->next_session_id = 1u;
    atomic_init(&hub->running, false);
    atomic_init(&hub->stop_requested, false);
    summa_http_ws__mu_init(&hub->mu);
    return hub;
}

bool summa_http_ws_hub_start(SummaHttpWsHub* hub) {
    if (!hub)
        return false;
    if (atomic_load(&hub->running))
        return true;

    if (pipe(hub->wake_pipe) != 0)
        return false;
    for (int i = 0; i < 2; ++i) {
        int fl = fcntl(hub->wake_pipe[i], F_GETFL, 0);
        if (fl >= 0)
            fcntl(hub->wake_pipe[i], F_SETFL, fl | O_NONBLOCK);
    }

    atomic_store(&hub->stop_requested, false);
    atomic_store(&hub->running, true);

#if SUMMA_WP_C11_THREADS
    if (thrd_create(&hub->poll_thread, summa_http_ws__hub_poll_main, hub) != thrd_success) {
        atomic_store(&hub->running, false);
        close(hub->wake_pipe[0]);
        close(hub->wake_pipe[1]);
        hub->wake_pipe[0] = -1;
        hub->wake_pipe[1] = -1;
        return false;
    }
#else
    if (pthread_create(&hub->poll_thread, nullptr, summa_http_ws__hub_poll_main, hub) != 0) {
        atomic_store(&hub->running, false);
        close(hub->wake_pipe[0]);
        close(hub->wake_pipe[1]);
        hub->wake_pipe[0] = -1;
        hub->wake_pipe[1] = -1;
        return false;
    }
#endif
    hub->thread_started = true;
    return true;
}

void summa_http_ws_hub_stop(SummaHttpWsHub* hub) {
    if (!hub)
        return;
    atomic_store(&hub->stop_requested, true);
    summa_http_ws__hub_wake(hub);
    if (hub->thread_started) {
#if SUMMA_WP_C11_THREADS
        thrd_join(hub->poll_thread, nullptr);
#else
        pthread_join(hub->poll_thread, nullptr);
#endif
        hub->thread_started = false;
    }
    atomic_store(&hub->running, false);
    if (hub->wake_pipe[0] >= 0) {
        close(hub->wake_pipe[0]);
        hub->wake_pipe[0] = -1;
    }
    if (hub->wake_pipe[1] >= 0) {
        close(hub->wake_pipe[1]);
        hub->wake_pipe[1] = -1;
    }
}

void summa_http_ws_hub_destroy(SummaHttpWsHub* hub) {
    if (!hub)
        return;
    summa_http_ws_hub_stop(hub);
    free(hub->pending);
    free(hub->sessions);
    summa_http_ws__mu_destroy(&hub->mu);
    free(hub);
}

bool summa_http_ws_hub_is_running(const SummaHttpWsHub* hub) {
    return hub && atomic_load(&hub->running);
}

size_t summa_http_ws_hub_session_count(SummaHttpWsHub* hub) {
    if (!hub)
        return 0u;
    summa_http_ws__mu_lock(&hub->mu);
    size_t n = hub->session_count + hub->pending_count;
    summa_http_ws__mu_unlock(&hub->mu);
    return n;
}

bool summa_http_ws_hub_adopt(SummaHttpWsHub*             hub,
                             int                         fd,
                             SummaHttpWsRole             role,
                             const uint8_t*              initial_bytes,
                             size_t                      initial_len,
                             const char*                 path,
                             const char*                 protocol,
                             const char*                 remote_addr,
                             const SummaHttpWsCallbacks* callbacks,
                             void*                       session_userdata) {
    if (!hub || fd < 0 || !atomic_load(&hub->running) || atomic_load(&hub->stop_requested))
        return false;

    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0)
        fcntl(fd, F_SETFL, fl | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif

    SummaHttpWsSession* ws = calloc(1u, sizeof(*ws));
    if (!ws)
        return false;

    ws->hub              = hub;
    ws->role             = role;
    ws->fd               = fd;
    ws->path             = summa_http_ws__strdup_n(path ? path : "/", path ? strlen(path) : 1u);
    ws->protocol         = protocol ? summa_http_ws__strdup_n(protocol, strlen(protocol)) : nullptr;
    ws->session_userdata = session_userdata;
    if (callbacks)
        ws->callbacks = *callbacks;
    if (remote_addr)
        snprintf(ws->remote_addr, sizeof(ws->remote_addr), "%.63s", remote_addr);

    if (!ws->path || (protocol && !ws->protocol)) {
        free(ws->path);
        free(ws->protocol);
        free(ws);
        return false;
    }

    if (initial_bytes && initial_len > 0u) {
        ws->initial_bytes = malloc(initial_len);
        if (!ws->initial_bytes) {
            free(ws->path);
            free(ws->protocol);
            free(ws);
            return false;
        }
        memcpy(ws->initial_bytes, initial_bytes, initial_len);
        ws->initial_len = initial_len;
    }

    SummaHttpWsDecoderConfig dcfg = {
        .role              = role,
        .max_frame_bytes   = hub->cfg.max_frame_bytes,
        .max_message_bytes = hub->cfg.max_message_bytes,
    };
    summa_http_ws_decoder_init(&ws->decoder, &dcfg);
    summa_http_ws__mu_init(&ws->send_mu);
    atomic_init(&ws->refcount, 1u);

    summa_http_ws__mu_lock(&hub->mu);
    if (atomic_load(&hub->stop_requested) || hub->session_count + hub->pending_count >= hub->cfg.max_sessions) {
        summa_http_ws__mu_unlock(&hub->mu);
        ws->fd = -1; /* caller still owns fd on false return */
        summa_http_ws__session_destroy(ws);
        return false;
    }
    if (hub->pending_count == hub->pending_cap) {
        size_t               ncap = hub->pending_cap ? hub->pending_cap * 2u : 16u;
        SummaHttpWsSession** np   = realloc(hub->pending, ncap * sizeof(*np));
        if (!np) {
            summa_http_ws__mu_unlock(&hub->mu);
            ws->fd = -1;
            summa_http_ws__session_destroy(ws);
            return false;
        }
        hub->pending     = np;
        hub->pending_cap = ncap;
    }
    ws->id                             = hub->next_session_id++;
    hub->pending[hub->pending_count++] = ws;
    summa_http_ws__mu_unlock(&hub->mu);

    summa_http_ws__hub_wake(hub);
    return true;
}

bool summa_http_ws_hub_upgrade(SummaHttpWsHub* hub, SummaHttpConn* conn, const SummaHttpWsUpgradeOpts* opts) {
    if (!hub || !conn || !conn->req || !atomic_load(&hub->running))
        return false;

    const char* selected = nullptr;
    int         fd       = summa_http_ws_accept_handshake(
        conn, opts ? opts->protocols : nullptr, opts ? opts->protocol_count : 0u, &selected);
    if (fd < 0)
        return false;

    const uint8_t* init_bytes = nullptr;
    size_t         init_len   = 0u;
    if (conn->body_prefix && conn->body_prefix_pos < conn->body_prefix_len) {
        init_bytes = (const uint8_t*)(conn->body_prefix + conn->body_prefix_pos);
        init_len   = conn->body_prefix_len - conn->body_prefix_pos;
    }

    bool ok = summa_http_ws_hub_adopt(hub,
                                      fd,
                                      SUMMA_HTTP_WS_ROLE_SERVER,
                                      init_bytes,
                                      init_len,
                                      conn->req->path,
                                      selected,
                                      conn->req->remote_addr,
                                      opts ? &opts->callbacks : nullptr,
                                      opts ? opts->session_userdata : nullptr);
    if (!ok)
        close(fd);
    return ok;
}

static size_t summa_http_ws__hub_broadcast(SummaHttpWsHub* hub, bool is_text, const uint8_t* data, size_t len) {
    if (!hub || (len > 0u && !data))
        return 0u;
    if (is_text && len > 0u && !summa_utf8_validate((const char*)data, len, nullptr))
        return 0u;

    SummaHttpWsSession** snap  = nullptr;
    size_t               count = 0u;

    summa_http_ws__mu_lock(&hub->mu);
    size_t total = hub->session_count + hub->pending_count;
    if (total > 0u) {
        snap = malloc(total * sizeof(*snap));
        if (snap) {
            for (size_t i = 0u; i < hub->session_count; ++i) {
                summa_http_ws_session_retain(hub->sessions[i]);
                snap[count++] = hub->sessions[i];
            }
            for (size_t i = 0u; i < hub->pending_count; ++i) {
                summa_http_ws_session_retain(hub->pending[i]);
                snap[count++] = hub->pending[i];
            }
        }
    }
    summa_http_ws__mu_unlock(&hub->mu);

    size_t sent = 0u;
    for (size_t i = 0u; i < count; ++i) {
        bool ok = is_text ? summa_http_ws_send_text(snap[i], (const char*)data, len)
                          : summa_http_ws_send_binary(snap[i], data, len);
        if (ok)
            sent++;
        summa_http_ws_session_release(snap[i]);
    }
    free(snap);
    return sent;
}

size_t summa_http_ws_hub_broadcast_text(SummaHttpWsHub* hub, const char* text, size_t len) {
    return summa_http_ws__hub_broadcast(hub, true, (const uint8_t*)text, len);
}

size_t summa_http_ws_hub_broadcast_binary(SummaHttpWsHub* hub, const uint8_t* data, size_t len) {
    return summa_http_ws__hub_broadcast(hub, false, data, len);
}

#endif /* SUMMA_HTTP_WS_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_WS_IMPLEMENTATION */

/* ── Scheme WebSocket Bindings ────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef SUMMA_HTTP_SCHEME_H
#include <summa/http/http_scheme.h>
#endif
#include <sys/socket.h>

#ifndef SUMMA_HTTP_WS_SCHEME_DECL
#define SUMMA_HTTP_WS_SCHEME_DECL
bool summa_http_ws_scheme_register(SummaSchemeEnvironment env);
void summa_http_ws_scheme_shutdown_all(void);
#endif

/* ── Scheme Closure Serializer (Isolated for WS Poll Thread VM) ───────────── */

typedef struct SummaHttpWsScmStrBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpWsScmStrBuf;

static bool summa_http_ws_scm__sb_append_n(SummaHttpWsScmStrBuf* sb, const char* s, size_t n) {
    if (sb->len + n + 1u > sb->cap) {
        size_t ncap = sb->cap ? sb->cap * 2u : 256u;
        while (ncap < sb->len + n + 1u)
            ncap *= 2u;
        char* np = realloc(sb->data, ncap);
        if (!np)
            return false;
        sb->data = np;
        sb->cap  = ncap;
    }
    if (n > 0u && s)
        memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

static bool summa_http_ws_scm__sb_append(SummaHttpWsScmStrBuf* sb, const char* s) {
    return summa_http_ws_scm__sb_append_n(sb, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_http_ws_scm__sb_putc(SummaHttpWsScmStrBuf* sb, char c) {
    return summa_http_ws_scm__sb_append_n(sb, &c, 1u);
}

static bool summa_http_ws_scm__sym_needs_pipes(const char* s, size_t len) {
    if (!s || len == 0u)
        return true;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x21u || c >= 0x7fu || c == '(' || c == ')' || c == '[' || c == ']' || c == '"' || c == '\'' ||
            c == '`' || c == ',' || c == ';' || c == '|' || c == '\\') {
            return true;
        }
    }
    return false;
}

static bool summa_http_ws_scm__write_sym(SummaHttpWsScmStrBuf* sb, const char* s, size_t len) {
    if (!summa_http_ws_scm__sym_needs_pipes(s, len))
        return summa_http_ws_scm__sb_append_n(sb, s, len);
    if (!summa_http_ws_scm__sb_putc(sb, '|'))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        if ((s[i] == '|' || s[i] == '\\') && !summa_http_ws_scm__sb_putc(sb, '\\'))
            return false;
        if (!summa_http_ws_scm__sb_putc(sb, s[i]))
            return false;
    }
    return summa_http_ws_scm__sb_putc(sb, '|');
}

static bool summa_http_ws_scm__write_str(SummaHttpWsScmStrBuf* sb, const char* s, size_t len) {
    if (!summa_http_ws_scm__sb_putc(sb, '"'))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') {
            if (!summa_http_ws_scm__sb_append(sb, "\\\""))
                return false;
        } else if (c == '\\') {
            if (!summa_http_ws_scm__sb_append(sb, "\\\\"))
                return false;
        } else if (c == '\n') {
            if (!summa_http_ws_scm__sb_append(sb, "\\n"))
                return false;
        } else if (c == '\r') {
            if (!summa_http_ws_scm__sb_append(sb, "\\r"))
                return false;
        } else if (c == '\t') {
            if (!summa_http_ws_scm__sb_append(sb, "\\t"))
                return false;
        } else if (c < 0x20u || c == 0x7fu) {
            char hex[16];
            snprintf(hex, sizeof(hex), "\\x%x;", (unsigned)c);
            if (!summa_http_ws_scm__sb_append(sb, hex))
                return false;
        } else {
            if (!summa_http_ws_scm__sb_putc(sb, (char)c))
                return false;
        }
    }
    return summa_http_ws_scm__sb_putc(sb, '"');
}

static bool
summa_http_ws_scm__write_val(SummaHttpWsScmStrBuf* sb, const SummaSchemeValue* val, bool quote_datum, int depth) {
    if (!val || depth > 96)
        return false;
    switch (val->type) {
    case SummaSchemeNullType:
        return summa_http_ws_scm__sb_append(sb, quote_datum ? "'()" : "()");
    case SummaSchemeBooleanType:
        return summa_http_ws_scm__sb_append(sb, val->value.boolean.value ? "#t" : "#f");
    case SummaSchemeCharacterType: {
        uint32_t cp = val->value.character.value;
        if (cp == '\n')
            return summa_http_ws_scm__sb_append(sb, "#\\newline");
        if (cp == '\t')
            return summa_http_ws_scm__sb_append(sb, "#\\tab");
        if (cp == '\r')
            return summa_http_ws_scm__sb_append(sb, "#\\return");
        if (cp == ' ')
            return summa_http_ws_scm__sb_append(sb, "#\\space");
        if (cp > 0x20u && cp < 0x7fu) {
            char buf[4] = {'#', '\\', (char)cp, '\0'};
            return summa_http_ws_scm__sb_append(sb, buf);
        }
        char hex[24];
        snprintf(hex, sizeof(hex), "#\\x%x", (unsigned)cp);
        return summa_http_ws_scm__sb_append(sb, hex);
    }
    case SummaSchemeIntegerType:
    case SummaSchemeFloatingType:
    case SummaSchemeBigIntType:
    case SummaSchemeRationalType:
    case SummaSchemeComplexType: {
        char* s = summa_scheme_number_to_cstr(val, 10);
        if (!s)
            return false;
        bool ok = summa_http_ws_scm__sb_append(sb, s);
        free(s);
        return ok;
    }
    case SummaSchemeSymbolType:
        if (!val->value.symbol.value)
            return false;
        if (quote_datum && !summa_http_ws_scm__sb_putc(sb, '\''))
            return false;
        return summa_http_ws_scm__write_sym(sb, val->value.symbol.value->value, val->value.symbol.value->length);
    case SummaSchemeStringType: {
        SummaString str = val->value.string.value;
        return summa_http_ws_scm__write_str(sb, (str && str->value) ? str->value : "", str ? str->length : 0u);
    }
    case SummaSchemeBytevectorType: {
        SummaSchemeBytevectorData bv = val->value.bytevector.value;
        if (!summa_http_ws_scm__sb_append(sb, "#u8("))
            return false;
        for (size_t i = 0u; bv && i < bv->length; ++i) {
            char num[16];
            snprintf(num, sizeof(num), "%s%u", i > 0u ? " " : "", (unsigned)bv->data[i]);
            if (!summa_http_ws_scm__sb_append(sb, num))
                return false;
        }
        return summa_http_ws_scm__sb_putc(sb, ')');
    }
    case SummaSchemeVectorType: {
        SummaList vec = val->value.vector.value;
        if (quote_datum && !summa_http_ws_scm__sb_putc(sb, '\''))
            return false;
        if (!summa_http_ws_scm__sb_append(sb, "#("))
            return false;
        for (size_t i = 0u; vec && i < vec->length; ++i) {
            if (i > 0u && !summa_http_ws_scm__sb_putc(sb, ' '))
                return false;
            if (!summa_http_ws_scm__write_val(sb, &vec->value[i], false, depth + 1))
                return false;
        }
        return summa_http_ws_scm__sb_putc(sb, ')');
    }
    case SummaSchemePairType: {
        if (!val->value.pair)
            return false;
        if (quote_datum && !summa_http_ws_scm__sb_putc(sb, '\''))
            return false;
        if (!summa_http_ws_scm__sb_putc(sb, '('))
            return false;
        const struct SummaSchemePair_t* p = val->value.pair;
        if (!summa_http_ws_scm__write_val(sb, &p->car, false, depth + 1))
            return false;
        SummaSchemeValue cur = p->cdr;
        int              len = 1;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            if (++len > 4096)
                return false;
            if (!summa_http_ws_scm__sb_putc(sb, ' '))
                return false;
            if (!summa_http_ws_scm__write_val(sb, &cur.value.pair->car, false, depth + 1))
                return false;
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            if (!summa_http_ws_scm__sb_append(sb, " . "))
                return false;
            if (!summa_http_ws_scm__write_val(sb, &cur, false, depth + 1))
                return false;
        }
        return summa_http_ws_scm__sb_putc(sb, ')');
    }
    case SummaSchemeProcedureType: {
        SummaSchemeProcedure p = val->value.procedure;
        if (!p || p->is_static || p->native != nullptr || !p->body)
            return false;
        if (!summa_http_ws_scm__sb_append(sb, "(lambda "))
            return false;
        size_t bc = p->bindings ? p->bindings->length : 0u;
        if (p->rest_param && bc == 0u) {
            if (!summa_http_ws_scm__write_sym(sb, p->rest_param->value, p->rest_param->length))
                return false;
        } else {
            if (!summa_http_ws_scm__sb_putc(sb, '('))
                return false;
            for (size_t i = 0u; i < bc; ++i) {
                if (i > 0u && !summa_http_ws_scm__sb_putc(sb, ' '))
                    return false;
                SummaSchemeSymbolName sym = p->bindings->value[i].value;
                if (!summa_http_ws_scm__write_sym(sb, sym->value, sym->length))
                    return false;
            }
            if (p->rest_param) {
                if (!summa_http_ws_scm__sb_append(sb, " . "))
                    return false;
                if (!summa_http_ws_scm__write_sym(sb, p->rest_param->value, p->rest_param->length))
                    return false;
            }
            if (!summa_http_ws_scm__sb_putc(sb, ')'))
                return false;
        }
        for (size_t i = 0u; i < p->body->length; ++i) {
            if (!summa_http_ws_scm__sb_putc(sb, ' '))
                return false;
            if (!summa_http_ws_scm__write_val(sb, &p->body->value[i], false, depth + 1))
                return false;
        }
        return summa_http_ws_scm__sb_putc(sb, ')');
    }
    default:
        return false;
    }
}

static char* summa_http_ws_scm__serialize_cb(const SummaSchemeValue* val) {
    if (!val)
        return nullptr;
    if (val->type == SummaSchemeStringType && val->value.string.value && val->value.string.value->value)
        return summa_http_ws__strdup_n(val->value.string.value->value, val->value.string.value->length);
    if (val->type != SummaSchemeProcedureType || !val->value.procedure)
        return nullptr;

    SummaSchemeProcedure   proc = val->value.procedure;
    SummaSchemeEnvironment chain[32];
    size_t                 chain_len = 0u;
    for (SummaSchemeEnvironment e = proc->closure; e && chain_len < 32u; e = e->parent)
        chain[chain_len++] = e;

    SummaHttpWsScmStrBuf sb   = {0};
    size_t               lets = 0u;

    /* Capture user-defined top-level bindings (excluding built-ins) into an outer let*. */
    if (chain_len > 0u) {
        SummaSchemeEnvironment probe = summa_scheme_environment_make_global();
        if (probe) {
            (void)summa_http_scheme_register(probe);
            SummaSchemeEnvironment root    = chain[chain_len - 1u];
            SummaHttpWsScmStrBuf   root_sb = {0};
            size_t                 emitted = 0u;
            summa_http_ws_scm__sb_append(&root_sb, "(let* (");
            for (int pass = 0; pass < 2; ++pass) {
                for (size_t j = 0u; j < root->bindings.length; ++j) {
                    const SummaSchemeBinding* b = &root->bindings.value[j];
                    if (!b->name)
                        continue;
                    bool is_proc = (b->value.type == SummaSchemeProcedureType);
                    if ((pass == 0 && is_proc) || (pass == 1 && !is_proc))
                        continue;
                    SummaSchemeBinding pb = {0};
                    SummaSchemeError   ge = summa_scheme_environment_get_name(probe, b->name, &pb);
                    if (!ge.had)
                        continue;
                    SummaHttpWsScmStrBuf one = {0};
                    if (!summa_http_ws_scm__sb_putc(&one, '(') ||
                        !summa_http_ws_scm__write_sym(&one, b->name->value, b->name->length) ||
                        !summa_http_ws_scm__sb_putc(&one, ' ') ||
                        !summa_http_ws_scm__write_val(&one, &b->value, true, 0) ||
                        !summa_http_ws_scm__sb_putc(&one, ')')) {
                        free(one.data);
                        continue;
                    }
                    if (emitted > 0u)
                        summa_http_ws_scm__sb_putc(&root_sb, ' ');
                    summa_http_ws_scm__sb_append(&root_sb, one.data);
                    free(one.data);
                    emitted++;
                }
            }
            if (emitted > 0u) {
                summa_http_ws_scm__sb_append(&root_sb, ") ");
                summa_http_ws_scm__sb_append(&sb, root_sb.data);
                lets++;
            }
            free(root_sb.data);
            summa_scheme_environment_release(probe);
            summa_scheme_collect_cycles();
        }
    }

    if (chain_len > 1u) {
        for (size_t idx = chain_len - 1u; idx > 0u; --idx) {
            SummaSchemeEnvironment f        = chain[idx - 1u];
            SummaHttpWsScmStrBuf   frame_sb = {0};
            summa_http_ws_scm__sb_append(&frame_sb, "(let (");
            size_t emitted = 0u;
            for (size_t j = 0u; j < f->bindings.length; ++j) {
                const SummaSchemeBinding* b = &f->bindings.value[j];
                if (!b->name)
                    continue;
                SummaHttpWsScmStrBuf one = {0};
                if (!summa_http_ws_scm__sb_putc(&one, '(') ||
                    !summa_http_ws_scm__write_sym(&one, b->name->value, b->name->length) ||
                    !summa_http_ws_scm__sb_putc(&one, ' ') ||
                    !summa_http_ws_scm__write_val(&one, &b->value, true, 0) ||
                    !summa_http_ws_scm__sb_putc(&one, ')')) {
                    free(one.data);
                    continue;
                }
                if (emitted > 0u)
                    summa_http_ws_scm__sb_putc(&frame_sb, ' ');
                summa_http_ws_scm__sb_append(&frame_sb, one.data);
                free(one.data);
                emitted++;
            }
            if (emitted > 0u) {
                summa_http_ws_scm__sb_append(&frame_sb, ") ");
                summa_http_ws_scm__sb_append(&sb, frame_sb.data);
                lets++;
            }
            free(frame_sb.data);
        }
    }

    if (!summa_http_ws_scm__write_val(&sb, val, false, 0)) {
        free(sb.data);
        return nullptr;
    }
    for (size_t i = 0u; i < lets; ++i)
        summa_http_ws_scm__sb_putc(&sb, ')');
    return sb.data;
}

/* ── Scheme WS Hub & Session Registry ─────────────────────────────────────── */

#define SUMMA_HTTP_WS_SCM__MAX_SESSIONS 1024u

typedef struct SummaHttpWsScmSlot {
    uint64_t            id;
    SummaHttpWsSession* ws;
} SummaHttpWsScmSlot;

typedef struct SummaHttpWsScmSessionCtx {
    char*            on_open_src;
    char*            on_message_src;
    char*            on_ping_src;
    char*            on_pong_src;
    char*            on_close_src;
    SummaSchemeValue on_open_proc;
    SummaSchemeValue on_message_proc;
    SummaSchemeValue on_ping_proc;
    SummaSchemeValue on_pong_proc;
    SummaSchemeValue on_close_proc;
    bool             compiled;
} SummaHttpWsScmSessionCtx;

static SummaHttpWsHub*        SUMMA_HTTP_WS_SCM__HUB      = nullptr;
static SummaSchemeEnvironment SUMMA_HTTP_WS_SCM__POLL_ENV = nullptr;
static SummaHttpWsScmSlot     SUMMA_HTTP_WS_SCM__SLOTS[SUMMA_HTTP_WS_SCM__MAX_SESSIONS];

#if SUMMA_WP_C11_THREADS
static mtx_t     SUMMA_HTTP_WS_SCM__MU;
static once_flag SUMMA_HTTP_WS_SCM__ONCE = ONCE_FLAG_INIT;
static void      summa_http_ws_scm__mu_init(void) {
    mtx_init(&SUMMA_HTTP_WS_SCM__MU, mtx_plain);
}
static void summa_http_ws_scm__lock(void) {
    call_once(&SUMMA_HTTP_WS_SCM__ONCE, summa_http_ws_scm__mu_init);
    mtx_lock(&SUMMA_HTTP_WS_SCM__MU);
}
static void summa_http_ws_scm__unlock(void) {
    mtx_unlock(&SUMMA_HTTP_WS_SCM__MU);
}
#else
static pthread_mutex_t SUMMA_HTTP_WS_SCM__MU = PTHREAD_MUTEX_INITIALIZER;
static void            summa_http_ws_scm__lock(void) {
    pthread_mutex_lock(&SUMMA_HTTP_WS_SCM__MU);
}
static void summa_http_ws_scm__unlock(void) {
    pthread_mutex_unlock(&SUMMA_HTTP_WS_SCM__MU);
}
#endif

static void summa_http_ws_scm__register_slot(SummaHttpWsSession* ws) {
    if (!ws)
        return;
    summa_http_ws_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_WS_SCM__MAX_SESSIONS; ++i) {
        if (!SUMMA_HTTP_WS_SCM__SLOTS[i].ws) {
            summa_http_ws_session_retain(ws);
            SUMMA_HTTP_WS_SCM__SLOTS[i].id = summa_http_ws_session_id(ws);
            SUMMA_HTTP_WS_SCM__SLOTS[i].ws = ws;
            break;
        }
    }
    summa_http_ws_scm__unlock();
}

static void summa_http_ws_scm__unregister_slot(uint64_t id) {
    SummaHttpWsSession* found = nullptr;
    summa_http_ws_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_WS_SCM__MAX_SESSIONS; ++i) {
        if (SUMMA_HTTP_WS_SCM__SLOTS[i].ws && SUMMA_HTTP_WS_SCM__SLOTS[i].id == id) {
            found                          = SUMMA_HTTP_WS_SCM__SLOTS[i].ws;
            SUMMA_HTTP_WS_SCM__SLOTS[i].ws = nullptr;
            SUMMA_HTTP_WS_SCM__SLOTS[i].id = 0u;
            break;
        }
    }
    summa_http_ws_scm__unlock();
    if (found)
        summa_http_ws_session_release(found);
}

static SummaHttpWsSession* summa_http_ws_scm__lookup_retain(const SummaSchemeValue* handle) {
    if (!handle || handle->type != SummaSchemePairType || !handle->value.pair)
        return nullptr;
    const struct SummaSchemePair_t* p = handle->value.pair;
    if (p->car.type != SummaSchemeSymbolType || !p->car.value.symbol.value ||
        strcmp(p->car.value.symbol.value->value, "%summa-ws-session") != 0 || p->cdr.type != SummaSchemeIntegerType ||
        p->cdr.value.integer.value <= 0) {
        return nullptr;
    }
    uint64_t            id    = (uint64_t)p->cdr.value.integer.value;
    SummaHttpWsSession* found = nullptr;
    summa_http_ws_scm__lock();
    for (size_t i = 0u; i < SUMMA_HTTP_WS_SCM__MAX_SESSIONS; ++i) {
        if (SUMMA_HTTP_WS_SCM__SLOTS[i].ws && SUMMA_HTTP_WS_SCM__SLOTS[i].id == id) {
            found = SUMMA_HTTP_WS_SCM__SLOTS[i].ws;
            summa_http_ws_session_retain(found);
            break;
        }
    }
    summa_http_ws_scm__unlock();
    return found;
}

static SummaSchemeValue summa_http_ws_scm__make_handle(SummaHttpWsSession* ws) {
    return summa_scheme_pair_make(summa_make_scheme_symbol("%summa-ws-session"),
                                  summa_make_scheme_integer((int64_t)summa_http_ws_session_id(ws)));
}

static SummaSchemeEnvironment summa_http_ws_scm__ensure_poll_env(void) {
    if (!SUMMA_HTTP_WS_SCM__POLL_ENV) {
        SUMMA_HTTP_WS_SCM__POLL_ENV = summa_scheme_environment_make_global();
        if (SUMMA_HTTP_WS_SCM__POLL_ENV)
            (void)summa_http_scheme_register(SUMMA_HTTP_WS_SCM__POLL_ENV);
    }
    return SUMMA_HTTP_WS_SCM__POLL_ENV;
}

static void summa_http_ws_scm__compile_one(SummaSchemeEnvironment env, const char* src, SummaSchemeValue* out) {
    *out = summa_make_scheme_unspecified();
    if (!env || !src || !*src)
        return;
    SummaSchemeValue v   = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_scheme_eval_cstr(env, src, &v);
    if (!err.had && v.type == SummaSchemeProcedureType && v.value.procedure)
        *out = v;
    else
        summa_scheme_value_free(&v);
}

static void summa_http_ws_scm__ctx_compile(SummaHttpWsScmSessionCtx* ctx) {
    if (!ctx || ctx->compiled)
        return;
    ctx->compiled              = true;
    SummaSchemeEnvironment env = summa_http_ws_scm__ensure_poll_env();
    summa_http_ws_scm__compile_one(env, ctx->on_open_src, &ctx->on_open_proc);
    summa_http_ws_scm__compile_one(env, ctx->on_message_src, &ctx->on_message_proc);
    summa_http_ws_scm__compile_one(env, ctx->on_ping_src, &ctx->on_ping_proc);
    summa_http_ws_scm__compile_one(env, ctx->on_pong_src, &ctx->on_pong_proc);
    summa_http_ws_scm__compile_one(env, ctx->on_close_src, &ctx->on_close_proc);
}

static void summa_http_ws_scm__ctx_free(SummaHttpWsScmSessionCtx* ctx) {
    if (!ctx)
        return;
    free(ctx->on_open_src);
    free(ctx->on_message_src);
    free(ctx->on_ping_src);
    free(ctx->on_pong_src);
    free(ctx->on_close_src);
    summa_scheme_value_free(&ctx->on_open_proc);
    summa_scheme_value_free(&ctx->on_message_proc);
    summa_scheme_value_free(&ctx->on_ping_proc);
    summa_scheme_value_free(&ctx->on_pong_proc);
    summa_scheme_value_free(&ctx->on_close_proc);
    free(ctx);
}

static void summa_http_ws_scm__cb_open(SummaHttpWsSession* ws, void* userdata) {
    SummaHttpWsScmSessionCtx* ctx = userdata;
    summa_http_ws_scm__register_slot(ws);
    if (!ctx)
        return;
    summa_http_ws_scm__ctx_compile(ctx);
    if (ctx->on_open_proc.type == SummaSchemeProcedureType && ctx->on_open_proc.value.procedure &&
        SUMMA_HTTP_WS_SCM__POLL_ENV) {
        SummaSchemeValue arg_arr[1] = {summa_http_ws_scm__make_handle(ws)};
        SummaList_t      args       = {.value = arg_arr, .length = 1u, .capacity = 1u};
        SummaSchemeValue res        = summa_make_scheme_unspecified();
        (void)summa_scheme_call_procedure(SUMMA_HTTP_WS_SCM__POLL_ENV, ctx->on_open_proc.value.procedure, &args, &res);
        summa_scheme_value_free(&arg_arr[0]);
        summa_scheme_value_free(&res);
    }
}

static void summa_http_ws_scm__cb_message(
    SummaHttpWsSession* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* userdata) {
    SummaHttpWsScmSessionCtx* ctx = userdata;
    if (!ctx || ctx->on_message_proc.type != SummaSchemeProcedureType || !ctx->on_message_proc.value.procedure ||
        !SUMMA_HTTP_WS_SCM__POLL_ENV) {
        return;
    }
    SummaSchemeValue payload =
        (opcode == SUMMA_HTTP_WS_OPCODE_TEXT)
            ? (SummaSchemeValue){.type               = SummaSchemeStringType,
                                 .value.string.value = summa_scheme_string_make_n(data ? (const char*)data : "", len)}
            : summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(data, len));
    SummaSchemeValue arg_arr[3] = {
        summa_http_ws_scm__make_handle(ws),
        summa_make_scheme_symbol(opcode == SUMMA_HTTP_WS_OPCODE_TEXT ? "text" : "binary"),
        payload,
    };
    SummaList_t      args = {.value = arg_arr, .length = 3u, .capacity = 3u};
    SummaSchemeValue res  = summa_make_scheme_unspecified();
    (void)summa_scheme_call_procedure(SUMMA_HTTP_WS_SCM__POLL_ENV, ctx->on_message_proc.value.procedure, &args, &res);
    for (size_t i = 0u; i < 3u; ++i)
        summa_scheme_value_free(&arg_arr[i]);
    summa_scheme_value_free(&res);
    if (summa_scheme_gc_live_count() > 256u)
        summa_scheme_collect_cycles();
}

static void summa_http_ws_scm__cb_ping(SummaHttpWsSession* ws, const uint8_t* data, size_t len, void* userdata) {
    SummaHttpWsScmSessionCtx* ctx = userdata;
    if (!ctx || ctx->on_ping_proc.type != SummaSchemeProcedureType || !ctx->on_ping_proc.value.procedure ||
        !SUMMA_HTTP_WS_SCM__POLL_ENV) {
        return;
    }
    SummaSchemeValue arg_arr[2] = {
        summa_http_ws_scm__make_handle(ws),
        summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(data, len)),
    };
    SummaList_t      args = {.value = arg_arr, .length = 2u, .capacity = 2u};
    SummaSchemeValue res  = summa_make_scheme_unspecified();
    (void)summa_scheme_call_procedure(SUMMA_HTTP_WS_SCM__POLL_ENV, ctx->on_ping_proc.value.procedure, &args, &res);
    summa_scheme_value_free(&arg_arr[0]);
    summa_scheme_value_free(&arg_arr[1]);
    summa_scheme_value_free(&res);
}

static void summa_http_ws_scm__cb_pong(SummaHttpWsSession* ws, const uint8_t* data, size_t len, void* userdata) {
    SummaHttpWsScmSessionCtx* ctx = userdata;
    if (!ctx || ctx->on_pong_proc.type != SummaSchemeProcedureType || !ctx->on_pong_proc.value.procedure ||
        !SUMMA_HTTP_WS_SCM__POLL_ENV) {
        return;
    }
    SummaSchemeValue arg_arr[2] = {
        summa_http_ws_scm__make_handle(ws),
        summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(data, len)),
    };
    SummaList_t      args = {.value = arg_arr, .length = 2u, .capacity = 2u};
    SummaSchemeValue res  = summa_make_scheme_unspecified();
    (void)summa_scheme_call_procedure(SUMMA_HTTP_WS_SCM__POLL_ENV, ctx->on_pong_proc.value.procedure, &args, &res);
    summa_scheme_value_free(&arg_arr[0]);
    summa_scheme_value_free(&arg_arr[1]);
    summa_scheme_value_free(&res);
}

static void summa_http_ws_scm__cb_close(
    SummaHttpWsSession* ws, uint16_t code, const char* reason, size_t reason_len, void* userdata) {
    SummaHttpWsScmSessionCtx* ctx = userdata;
    if (ctx && ctx->on_close_proc.type == SummaSchemeProcedureType && ctx->on_close_proc.value.procedure &&
        SUMMA_HTTP_WS_SCM__POLL_ENV) {
        SummaSchemeValue arg_arr[3] = {
            summa_http_ws_scm__make_handle(ws),
            summa_make_scheme_integer((int64_t)code),
            (SummaSchemeValue){.type               = SummaSchemeStringType,
                               .value.string.value = summa_scheme_string_make_n(reason ? reason : "", reason_len)},
        };
        SummaList_t      args = {.value = arg_arr, .length = 3u, .capacity = 3u};
        SummaSchemeValue res  = summa_make_scheme_unspecified();
        (void)summa_scheme_call_procedure(
            SUMMA_HTTP_WS_SCM__POLL_ENV, ctx->on_close_proc.value.procedure, &args, &res);
        for (size_t i = 0u; i < 3u; ++i)
            summa_scheme_value_free(&arg_arr[i]);
        summa_scheme_value_free(&res);
    }
    summa_http_ws_scm__unregister_slot(summa_http_ws_session_id(ws));
    summa_http_ws_scm__ctx_free(ctx);
}

static void summa_http_ws_scm__on_poll_thread_exit(void* userdata) {
    (void)userdata;
    if (SUMMA_HTTP_WS_SCM__POLL_ENV) {
        summa_scheme_environment_release(SUMMA_HTTP_WS_SCM__POLL_ENV);
        SUMMA_HTTP_WS_SCM__POLL_ENV = nullptr;
        summa_scheme_collect_cycles();
    }
}

static SummaHttpWsHub* summa_http_ws_scm__ensure_hub(void) {
    summa_http_ws_scm__lock();
    if (!SUMMA_HTTP_WS_SCM__HUB) {
        SummaHttpWsHubConfig cfg = summa_http_ws_hub_config_default();
        cfg.on_poll_thread_exit  = summa_http_ws_scm__on_poll_thread_exit;
        SUMMA_HTTP_WS_SCM__HUB   = summa_http_ws_hub_create(&cfg);
        if (SUMMA_HTTP_WS_SCM__HUB && !summa_http_ws_hub_start(SUMMA_HTTP_WS_SCM__HUB)) {
            summa_http_ws_hub_destroy(SUMMA_HTTP_WS_SCM__HUB);
            SUMMA_HTTP_WS_SCM__HUB = nullptr;
        }
    }
    SummaHttpWsHub* hub = SUMMA_HTTP_WS_SCM__HUB;
    summa_http_ws_scm__unlock();
    return hub;
}

void summa_http_ws_scheme_shutdown_all(void) {
    summa_http_ws_scm__lock();
    SummaHttpWsHub* hub    = SUMMA_HTTP_WS_SCM__HUB;
    SUMMA_HTTP_WS_SCM__HUB = nullptr;
    summa_http_ws_scm__unlock();

    if (hub)
        summa_http_ws_hub_destroy(hub);

    /* Release any lingering slot references. */
    for (size_t i = 0u; i < SUMMA_HTTP_WS_SCM__MAX_SESSIONS; ++i) {
        summa_http_ws_scm__lock();
        SummaHttpWsSession* ws         = SUMMA_HTTP_WS_SCM__SLOTS[i].ws;
        SUMMA_HTTP_WS_SCM__SLOTS[i].ws = nullptr;
        SUMMA_HTTP_WS_SCM__SLOTS[i].id = 0u;
        summa_http_ws_scm__unlock();
        if (ws)
            summa_http_ws_session_release(ws);
    }

    if (SUMMA_HTTP_WS_SCM__POLL_ENV) {
        summa_scheme_environment_release(SUMMA_HTTP_WS_SCM__POLL_ENV);
        SUMMA_HTTP_WS_SCM__POLL_ENV = nullptr;
        summa_scheme_collect_cycles();
    }
}

/* ── Fallback Stream Body Reader for make-web-server ──────────────────────── */

static bool summa_http_ws_scm__read_body(SummaHttpConn* conn, int* out_err_status) {
    if (out_err_status)
        *out_err_status = 0;
    if (!conn || !conn->req)
        return false;

    const char* cl_s = summa_http_request_header(conn->req, "content-length");
    if (!cl_s || !*cl_s)
        return true; /* GET / WebSocket upgrade: leave body_prefix untouched */

    size_t cl = 0u;
    for (const char* p = cl_s; *p != '\0'; ++p) {
        if (!isdigit((unsigned char)*p)) {
            if (out_err_status)
                *out_err_status = 400;
            return false;
        }
        size_t d = (size_t)(*p - '0');
        if (cl > (SIZE_MAX - d) / 10u) {
            if (out_err_status)
                *out_err_status = 413;
            return false;
        }
        cl = cl * 10u + d;
    }
    if (conn->max_body_bytes > 0u && cl > conn->max_body_bytes) {
        if (out_err_status)
            *out_err_status = 413;
        return false;
    }
    char* buf = malloc(cl + 1u);
    if (!buf) {
        if (out_err_status)
            *out_err_status = 500;
        return false;
    }
    size_t got = 0u;
    if (conn->body_prefix && conn->body_prefix_pos < conn->body_prefix_len) {
        size_t avail = conn->body_prefix_len - conn->body_prefix_pos;
        size_t take  = (avail < cl) ? avail : cl;
        memcpy(buf, conn->body_prefix + conn->body_prefix_pos, take);
        conn->body_prefix_pos += take;
        got += take;
    }
    int max_wait = conn->read_timeout_ms > 0 ? conn->read_timeout_ms : 5000;
    int elapsed  = 0;
    while (got < cl) {
        if ((conn->stop_requested && atomic_load(conn->stop_requested)) || elapsed >= max_wait) {
            free(buf);
            if (out_err_status)
                *out_err_status = 408;
            return false;
        }
        struct pollfd pfd   = {.fd = conn->client_fd, .events = POLLIN};
        int           slice = (max_wait - elapsed < 100) ? (max_wait - elapsed) : 100;
        int           pr    = poll(&pfd, 1u, slice);
        if (pr == 0) {
            elapsed += slice;
            continue;
        }
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            free(buf);
            if (out_err_status)
                *out_err_status = 400;
            return false;
        }
        ssize_t n = recv(conn->client_fd, buf + got, cl - got, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            free(buf);
            if (out_err_status)
                *out_err_status = 400;
            return false;
        }
        got += (size_t)n;
    }
    buf[got] = '\0';
    free(conn->req->body);
    conn->req->body     = buf;
    conn->req->body_len = got;
    return true;
}

/* ── Stream Response Hook for `(http-response-websocket ...)` ─────────────── */

static bool summa_http_ws_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return strcmp(k->value.symbol.value->value, target) == 0;
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_ws__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_ws_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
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

static bool
summa_http_ws_scm__response_hook(SummaHttpConn* conn, const SummaSchemeValue* res_val, SummaHttpResponse* resp) {
    (void)resp;
    if (!conn || !res_val || res_val->type != SummaSchemePairType || !res_val->value.pair)
        return false;

    bool                    is_ws      = false;
    const SummaSchemeValue* protos_ent = nullptr;
    SummaSchemeValue        v_open     = summa_make_scheme_unspecified();
    SummaSchemeValue        v_msg      = summa_make_scheme_unspecified();
    SummaSchemeValue        v_ping     = summa_make_scheme_unspecified();
    SummaSchemeValue        v_pong     = summa_make_scheme_unspecified();
    SummaSchemeValue        v_close    = summa_make_scheme_unspecified();

    SummaSchemeValue cur = *res_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_ws_scm__entry_val(entry, &tmp);
            if (v && summa_http_ws_scm__key_matches(key, "type")) {
                if ((v->type == SummaSchemeSymbolType && v->value.symbol.value &&
                     strcmp(v->value.symbol.value->value, "websocket") == 0) ||
                    (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value &&
                     strcmp(v->value.string.value->value, "websocket") == 0)) {
                    is_ws = true;
                }
            } else if (summa_http_ws_scm__key_matches(key, "protocols")) {
                protos_ent = entry;
            } else if (v && summa_http_ws_scm__key_matches(key, "on-open")) {
                v_open = *v;
            } else if (v && summa_http_ws_scm__key_matches(key, "on-message")) {
                v_msg = *v;
            } else if (v && summa_http_ws_scm__key_matches(key, "on-ping")) {
                v_ping = *v;
            } else if (v && summa_http_ws_scm__key_matches(key, "on-pong")) {
                v_pong = *v;
            } else if (v && summa_http_ws_scm__key_matches(key, "on-close")) {
                v_close = *v;
            }
        }
        cur = cur.value.pair->cdr;
    }

    if (!is_ws)
        return false;

    SummaHttpWsHub* hub = summa_http_ws_scm__ensure_hub();
    if (!hub)
        return false;

    const char* protos[16]  = {nullptr};
    size_t      proto_count = 0u;
    if (protos_ent && protos_ent->value.pair) {
        SummaSchemeValue pc = protos_ent->value.pair->cdr;
        if (pc.type == SummaSchemePairType && pc.value.pair && pc.value.pair->cdr.type == SummaSchemeNullType &&
            (pc.value.pair->car.type == SummaSchemeNullType || pc.value.pair->car.type == SummaSchemePairType)) {
            pc = pc.value.pair->car;
        }
        while (pc.type == SummaSchemePairType && pc.value.pair && proto_count < 16u) {
            const SummaSchemeValue* item = &pc.value.pair->car;
            if (item->type == SummaSchemeStringType && item->value.string.value && item->value.string.value->value)
                protos[proto_count++] = item->value.string.value->value;
            pc = pc.value.pair->cdr;
        }
    }

    SummaHttpWsScmSessionCtx* ctx = calloc(1u, sizeof(*ctx));
    if (!ctx)
        return true;
    ctx->on_open_proc    = summa_make_scheme_unspecified();
    ctx->on_message_proc = summa_make_scheme_unspecified();
    ctx->on_ping_proc    = summa_make_scheme_unspecified();
    ctx->on_pong_proc    = summa_make_scheme_unspecified();
    ctx->on_close_proc   = summa_make_scheme_unspecified();
    ctx->on_open_src     = summa_http_ws_scm__serialize_cb(&v_open);
    ctx->on_message_src  = summa_http_ws_scm__serialize_cb(&v_msg);
    ctx->on_ping_src     = summa_http_ws_scm__serialize_cb(&v_ping);
    ctx->on_pong_src     = summa_http_ws_scm__serialize_cb(&v_pong);
    ctx->on_close_src    = summa_http_ws_scm__serialize_cb(&v_close);

    SummaHttpWsUpgradeOpts opts = {
        .protocols      = proto_count > 0u ? protos : nullptr,
        .protocol_count = proto_count,
        .callbacks =
            {
                .on_open    = summa_http_ws_scm__cb_open,
                .on_message = summa_http_ws_scm__cb_message,
                .on_ping    = summa_http_ws_scm__cb_ping,
                .on_pong    = summa_http_ws_scm__cb_pong,
                .on_close   = summa_http_ws_scm__cb_close,
                .userdata   = ctx,
            },
    };

    if (!summa_http_ws_hub_upgrade(hub, conn, &opts))
        summa_http_ws_scm__ctx_free(ctx);

    return true;
}

/* ── Scheme Native Procedures ─────────────────────────────────────────────── */

static bool summa_http_ws_scm__alist_get_str(const SummaSchemeValue* alist, const char* key, const char** out_str) {
    *out_str = nullptr;
    if (!alist || alist->type != SummaSchemePairType)
        return false;
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_ws_scm__key_matches(&entry->value.pair->car, key)) {
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_ws_scm__entry_val(entry, &tmp);
            if (v && v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                *out_str = v->value.string.value->value;
                return true;
            }
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return false;
}

static bool
summa_http_ws_scm__req_headers_have_token(const SummaSchemeValue* alist, const char* hdr_name, const char* token) {
    if (!alist || alist->type != SummaSchemePairType)
        return false;
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_ws_scm__key_matches(&entry->value.pair->car, "headers")) {
            SummaSchemeValue hc = entry->value.pair->cdr;
            if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
                (hc.value.pair->car.type == SummaSchemeNullType ||
                 (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
                  hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
                hc = hc.value.pair->car;
            }
            while (hc.type == SummaSchemePairType && hc.value.pair) {
                const SummaSchemeValue* he = &hc.value.pair->car;
                if (he->type == SummaSchemePairType && he->value.pair) {
                    const SummaSchemeValue* hk = &he->value.pair->car;
                    const char*             kn = nullptr;
                    if (hk->type == SummaSchemeStringType && hk->value.string.value)
                        kn = hk->value.string.value->value;
                    else if (hk->type == SummaSchemeSymbolType && hk->value.symbol.value)
                        kn = hk->value.symbol.value->value;
                    if (kn && summa_http_ws__eq_ci(kn, hdr_name)) {
                        SummaSchemeValue        tmp = {0};
                        const SummaSchemeValue* hv  = summa_http_ws_scm__entry_val(he, &tmp);
                        if (hv && hv->type == SummaSchemeStringType && hv->value.string.value &&
                            hv->value.string.value->value &&
                            summa_http_ws__csv_has_token_ci(hv->value.string.value->value, token)) {
                            return true;
                        }
                    }
                }
                hc = hc.value.pair->cdr;
            }
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return false;
}

static SummaSchemeError summa_http_ws_scm__native_is_ws_req([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-websocket-request? - expects 1 request alist argument");
    const SummaSchemeValue* req = &args->value[0];
    const char*             m   = nullptr;
    const char*             ver = nullptr;
    bool ok = summa_http_ws_scm__alist_get_str(req, "method", &m) && m && strcmp(m, "GET") == 0 &&
              summa_http_ws_scm__alist_get_str(req, "version", &ver) && summa_http_ws__version_at_least_1_1(ver) &&
              summa_http_ws_scm__req_headers_have_token(req, "upgrade", "websocket") &&
              summa_http_ws_scm__req_headers_have_token(req, "connection", "upgrade");
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_compute_accept([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 [[maybe_unused]] void* userdata,
                                                                 SummaSchemeValue*      out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("ws-compute-accept - expects 1 string key argument");
    }
    char accept[32];
    if (!summa_http_ws_compute_accept(args->value[0].value.string.value->value, accept))
        return summa_make_error("ws-compute-accept - invalid key");
    *out = summa_make_scheme_string(accept);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_verify_accept([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        args->value[1].type != SummaSchemeStringType || !args->value[0].value.string.value ||
        !args->value[1].value.string.value) {
        return summa_make_error("ws-verify-accept - expects 2 string arguments (key accept)");
    }
    bool ok = summa_http_ws_verify_accept(args->value[0].value.string.value->value,
                                          args->value[1].value.string.value->value);
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

static bool summa_http_ws_scm__parse_opcode(const SummaSchemeValue* v, SummaHttpWsOpcode* out_op) {
    if (!v)
        return false;
    if (v->type == SummaSchemeIntegerType) {
        int64_t n = v->value.integer.value;
        if (n >= 0 && n <= 15 && summa_http_ws__opcode_is_valid((uint8_t)n)) {
            *out_op = (SummaHttpWsOpcode)n;
            return true;
        }
        return false;
    }
    const char* name = nullptr;
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value)
        name = v->value.symbol.value->value;
    else if (v->type == SummaSchemeStringType && v->value.string.value)
        name = v->value.string.value->value;
    if (!name)
        return false;
    if (summa_http_ws__eq_ci(name, "cont") || summa_http_ws__eq_ci(name, "continuation")) {
        *out_op = SUMMA_HTTP_WS_OPCODE_CONT;
        return true;
    }
    if (summa_http_ws__eq_ci(name, "text")) {
        *out_op = SUMMA_HTTP_WS_OPCODE_TEXT;
        return true;
    }
    if (summa_http_ws__eq_ci(name, "binary")) {
        *out_op = SUMMA_HTTP_WS_OPCODE_BINARY;
        return true;
    }
    if (summa_http_ws__eq_ci(name, "close")) {
        *out_op = SUMMA_HTTP_WS_OPCODE_CLOSE;
        return true;
    }
    if (summa_http_ws__eq_ci(name, "ping")) {
        *out_op = SUMMA_HTTP_WS_OPCODE_PING;
        return true;
    }
    if (summa_http_ws__eq_ci(name, "pong")) {
        *out_op = SUMMA_HTTP_WS_OPCODE_PONG;
        return true;
    }
    return false;
}

static SummaSchemeError summa_http_ws_scm__native_encode_frame([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u)
        return summa_make_error("ws-encode-frame - expects (opcode payload [masked?])");

    SummaHttpWsOpcode op = SUMMA_HTTP_WS_OPCODE_TEXT;
    if (!summa_http_ws_scm__parse_opcode(&args->value[0], &op))
        return summa_make_error("ws-encode-frame - invalid opcode");

    const uint8_t*          payload = nullptr;
    size_t                  plen    = 0u;
    const SummaSchemeValue* pv      = &args->value[1];
    if (pv->type == SummaSchemeStringType && pv->value.string.value) {
        payload = (const uint8_t*)pv->value.string.value->value;
        plen    = pv->value.string.value->length;
    } else if (pv->type == SummaSchemeBytevectorType && pv->value.bytevector.value) {
        payload = pv->value.bytevector.value->data;
        plen    = pv->value.bytevector.value->length;
    } else if (pv->type == SummaSchemeNullType || (pv->type == SummaSchemeBooleanType && !pv->value.boolean.value)) {
        payload = nullptr;
        plen    = 0u;
    } else {
        return summa_make_error("ws-encode-frame - payload must be string or bytevector");
    }

    bool masked = false;
    if (args->length == 3u)
        masked = !(args->value[2].type == SummaSchemeBooleanType && !args->value[2].value.boolean.value);

    uint8_t* wire     = nullptr;
    size_t   wire_len = 0u;
    if (!summa_http_ws_encode_frame_alloc(true, op, masked, nullptr, payload, plen, &wire, &wire_len))
        return summa_make_error("ws-encode-frame - failed encoding frame");

    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(wire, wire_len);
    free(wire);
    if (!bv)
        return summa_make_error("ws-encode-frame - out of memory");
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_decode_frames([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("ws-decode-frames - expects (bytes [role])");

    const uint8_t* raw     = nullptr;
    size_t         raw_len = 0u;
    if (args->value[0].type == SummaSchemeBytevectorType && args->value[0].value.bytevector.value) {
        raw     = args->value[0].value.bytevector.value->data;
        raw_len = args->value[0].value.bytevector.value->length;
    } else if (args->value[0].type == SummaSchemeStringType && args->value[0].value.string.value) {
        raw     = (const uint8_t*)args->value[0].value.string.value->value;
        raw_len = args->value[0].value.string.value->length;
    } else {
        return summa_make_error("ws-decode-frames - first argument must be bytevector or string");
    }

    SummaHttpWsRole role = SUMMA_HTTP_WS_ROLE_SERVER;
    if (args->length == 2u) {
        const char* rname = nullptr;
        if (args->value[1].type == SummaSchemeSymbolType && args->value[1].value.symbol.value)
            rname = args->value[1].value.symbol.value->value;
        else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value)
            rname = args->value[1].value.string.value->value;
        if (rname && summa_http_ws__eq_ci(rname, "client"))
            role = SUMMA_HTTP_WS_ROLE_CLIENT;
        else if (rname && summa_http_ws__eq_ci(rname, "server"))
            role = SUMMA_HTTP_WS_ROLE_SERVER;
        else
            return summa_make_error("ws-decode-frames - role must be 'server or 'client");
    } else if (raw_len >= 2u) {
        role = ((raw[1] & 0x80u) != 0u) ? SUMMA_HTTP_WS_ROLE_SERVER : SUMMA_HTTP_WS_ROLE_CLIENT;
    }

    SummaHttpWsDecoder       dec;
    SummaHttpWsDecoderConfig dcfg = {.role = role};
    summa_http_ws_decoder_init(&dec, &dcfg);

    SummaSchemeValue* items        = nullptr;
    size_t            item_cnt     = 0u;
    size_t            item_cap     = 0u;
    size_t            off          = 0u;
    char              err_msg[128] = {0};

    while (off < raw_len) {
        size_t                  consumed = 0u;
        SummaHttpWsEvent        ev       = {0};
        SummaHttpWsDecodeStatus st       = summa_http_ws_decoder_feed(&dec, raw + off, raw_len - off, &consumed, &ev);
        off += consumed;

        if (st == SUMMA_HTTP_WS_DECODE_ERROR) {
            snprintf(err_msg, sizeof(err_msg), "ws-decode-frames - decode error (%u)", (unsigned)dec.error_code);
            break;
        }
        if (st == SUMMA_HTTP_WS_DECODE_OK)
            break;

        if (item_cnt == item_cap) {
            size_t            nc = item_cap ? item_cap * 2u : 8u;
            SummaSchemeValue* ni = realloc(items, nc * sizeof(*ni));
            if (!ni) {
                snprintf(err_msg, sizeof(err_msg), "ws-decode-frames - out of memory");
                break;
            }
            items    = ni;
            item_cap = nc;
        }

        if (ev.kind == SUMMA_HTTP_WS_EVENT_TEXT) {
            SummaSchemeValue entry[2] = {
                summa_scheme_pair_make(summa_make_scheme_symbol("type"), summa_make_scheme_symbol("text")),
                summa_scheme_pair_make(summa_make_scheme_symbol("data"),
                                       (SummaSchemeValue){.type               = SummaSchemeStringType,
                                                          .value.string.value = summa_scheme_string_make_n(
                                                              (const char*)ev.data, ev.len)}),
            };
            items[item_cnt++] = summa_scheme_list_from_array(entry, 2u);
        } else if (ev.kind == SUMMA_HTTP_WS_EVENT_BINARY) {
            SummaSchemeValue entry[2] = {
                summa_scheme_pair_make(summa_make_scheme_symbol("type"), summa_make_scheme_symbol("binary")),
                summa_scheme_pair_make(
                    summa_make_scheme_symbol("data"),
                    summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(ev.data, ev.len))),
            };
            items[item_cnt++] = summa_scheme_list_from_array(entry, 2u);
        } else if (ev.kind == SUMMA_HTTP_WS_EVENT_PING || ev.kind == SUMMA_HTTP_WS_EVENT_PONG) {
            SummaSchemeValue entry[2] = {
                summa_scheme_pair_make(
                    summa_make_scheme_symbol("type"),
                    summa_make_scheme_symbol(ev.kind == SUMMA_HTTP_WS_EVENT_PING ? "ping" : "pong")),
                summa_scheme_pair_make(
                    summa_make_scheme_symbol("data"),
                    summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(ev.data, ev.len))),
            };
            items[item_cnt++] = summa_scheme_list_from_array(entry, 2u);
        } else if (ev.kind == SUMMA_HTTP_WS_EVENT_CLOSE) {
            SummaSchemeValue entry[3] = {
                summa_scheme_pair_make(summa_make_scheme_symbol("type"), summa_make_scheme_symbol("close")),
                summa_scheme_pair_make(summa_make_scheme_symbol("code"),
                                       summa_make_scheme_integer((int64_t)ev.close_code)),
                summa_scheme_pair_make(summa_make_scheme_symbol("reason"),
                                       (SummaSchemeValue){.type               = SummaSchemeStringType,
                                                          .value.string.value = summa_scheme_string_make_n(
                                                              (const char*)ev.data, ev.len)}),
            };
            items[item_cnt++] = summa_scheme_list_from_array(entry, 3u);
        }
    }

    summa_http_ws_decoder_free(&dec);
    if (err_msg[0] != '\0') {
        for (size_t i = 0u; i < item_cnt; ++i)
            summa_scheme_value_free(&items[i]);
        free(items);
        return summa_make_error(err_msg);
    }

    *out = summa_scheme_list_from_array(items, item_cnt);
    free(items);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_send_text([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("ws-send-text! - expects (ws text-string)");
    }
    SummaHttpWsSession* ws = summa_http_ws_scm__lookup_retain(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString s  = args->value[1].value.string.value;
    bool        ok = summa_http_ws_send_text(ws, s->value ? s->value : "", s->length);
    summa_http_ws_session_release(ws);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_send_binary([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("ws-send-binary! - expects (ws bytevector-or-string)");
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (args->value[1].type == SummaSchemeBytevectorType && args->value[1].value.bytevector.value) {
        data = args->value[1].value.bytevector.value->data;
        len  = args->value[1].value.bytevector.value->length;
    } else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
        data = (const uint8_t*)args->value[1].value.string.value->value;
        len  = args->value[1].value.string.value->length;
    } else {
        return summa_make_error("ws-send-binary! - payload must be bytevector or string");
    }
    SummaHttpWsSession* ws = summa_http_ws_scm__lookup_retain(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool ok = summa_http_ws_send_binary(ws, data, len);
    summa_http_ws_session_release(ws);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_ping([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("ws-ping! - expects (ws [data])");
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (args->length == 2u) {
        if (args->value[1].type == SummaSchemeBytevectorType && args->value[1].value.bytevector.value) {
            data = args->value[1].value.bytevector.value->data;
            len  = args->value[1].value.bytevector.value->length;
        } else if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
            data = (const uint8_t*)args->value[1].value.string.value->value;
            len  = args->value[1].value.string.value->length;
        } else {
            return summa_make_error("ws-ping! - data must be string or bytevector");
        }
    }
    SummaHttpWsSession* ws = summa_http_ws_scm__lookup_retain(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool ok = summa_http_ws_send_ping(ws, data, len);
    summa_http_ws_session_release(ws);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 3u)
        return summa_make_error("ws-close! - expects (ws [code [reason]])");
    uint16_t    code   = SUMMA_HTTP_WS_CLOSE_NORMAL;
    const char* reason = "";
    if (args->length >= 2u) {
        int64_t c = 1000;
        if (!summa_scheme_number_to_i64(&args->value[1], &c) || c < 0 || c > 65535)
            return summa_make_error("ws-close! - invalid close code");
        code = (uint16_t)c;
    }
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeStringType || !args->value[2].value.string.value)
            return summa_make_error("ws-close! - reason must be string");
        reason = args->value[2].value.string.value->value ? args->value[2].value.string.value->value : "";
    }
    SummaHttpWsSession* ws = summa_http_ws_scm__lookup_retain(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool ok = summa_http_ws_close(ws, code, reason);
    summa_http_ws_session_release(ws);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_session_id([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ws-session-id - expects (ws)");
    SummaHttpWsSession* ws = summa_http_ws_scm__lookup_retain(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_integer((int64_t)summa_http_ws_session_id(ws));
    summa_http_ws_session_release(ws);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_session_protocol([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                   const SummaList                               args,
                                                                   [[maybe_unused]] void* userdata,
                                                                   SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("ws-session-protocol - expects (ws)");
    SummaHttpWsSession* ws = summa_http_ws_scm__lookup_retain(&args->value[0]);
    if (!ws) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const char* proto = summa_http_ws_session_protocol(ws);
    *out              = proto ? summa_make_scheme_string(proto) : summa_make_scheme_boolean(false);
    summa_http_ws_session_release(ws);
    return summa_success();
}

static SummaSchemeError summa_http_ws_scm__native_hub_shutdown([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (args && args->length != 0u)
        return summa_make_error("ws-hub-shutdown! - expects 0 arguments");
    summa_http_ws_scheme_shutdown_all();
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static const char* const SUMMA_HTTP_WS_SCHEME_PRELUDES[] = {
    "(define (http-response-websocket . rest)\n"
    "  (let ((opts (if (null? rest) '() (car rest))))\n"
    "    (cons (cons 'type 'websocket) opts)))\n"
    "\n"
    "(define (http-response-websocket? x)\n"
    "  (and (pair? x)\n"
    "       (let ((t (assq 'type x)))\n"
    "         (and t (eq? (cdr t) 'websocket)))))\n",
};

bool summa_http_ws_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    if (!summa_http_scheme_register_extension(summa_http_ws_scheme_register))
        return false;
    (void)summa_http_scheme_set_stream_body_reader(summa_http_ws_scm__read_body);
    if (!summa_http_scheme_register_stream_response_hook(summa_http_ws_scm__response_hook))
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-websocket-request?", summa_http_ws_scm__native_is_ws_req},
        {"ws-compute-accept", summa_http_ws_scm__native_compute_accept},
        {"ws-verify-accept", summa_http_ws_scm__native_verify_accept},
        {"ws-encode-frame", summa_http_ws_scm__native_encode_frame},
        {"ws-decode-frames", summa_http_ws_scm__native_decode_frames},
        {"ws-send-text!", summa_http_ws_scm__native_send_text},
        {"ws-send-binary!", summa_http_ws_scm__native_send_binary},
        {"ws-ping!", summa_http_ws_scm__native_ping},
        {"ws-close!", summa_http_ws_scm__native_close},
        {"ws-session-id", summa_http_ws_scm__native_session_id},
        {"ws-session-protocol", summa_http_ws_scm__native_session_protocol},
        {"ws-hub-shutdown!", summa_http_ws_scm__native_hub_shutdown},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_WS_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_WS_SCHEME_PRELUDES[0]); ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_WS_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION */
