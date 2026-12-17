#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_WS_SCHEME_IMPLEMENTATION

#include <summa/http/http_ws.h>
#include <summa/http/http_ws.h> /* verify include guard */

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

typedef SummaHttpWsHub* ScopedWsHub;

static void destroy_scoped_ws_hub(ScopedWsHub h) {
    summa_http_ws_hub_destroy(h);
}

#define SCOPED_WS_HUB(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedWsHub, var, summa_http_ws_hub_create(cfg), destroy_scoped_ws_hub)

typedef SummaSchemeEnvironment ScopedScmEnv;

static void destroy_scoped_env(ScopedScmEnv e) {
    summa_http_ws_scheme_shutdown_all();
    summa_http_scheme_shutdown_all();
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
}

#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

typedef uint8_t* ScopedBytes;

static void free_scoped_bytes(ScopedBytes p) {
    free(p);
}

#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, (init), free_scoped_bytes)

typedef SummaHttpWsDecoder* ScopedWsDecoder;

static SummaHttpWsDecoder* alloc_ws_decoder(const SummaHttpWsDecoderConfig* cfg) {
    SummaHttpWsDecoder* d = calloc(1u, sizeof(*d));
    if (d)
        summa_http_ws_decoder_init(d, cfg);
    return d;
}

static void destroy_ws_decoder(ScopedWsDecoder d) {
    if (d) {
        summa_http_ws_decoder_free(d);
        free(d);
    }
}

#define SCOPED_WS_DECODER(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedWsDecoder, var, alloc_ws_decoder(cfg), destroy_ws_decoder)

typedef SummaHttpRequest* ScopedHttpReq;

static SummaHttpRequest* alloc_http_req(void) {
    SummaHttpRequest* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_request_init(r);
    return r;
}

static void destroy_http_req(ScopedHttpReq r) {
    if (r) {
        summa_http_request_free(r);
        free(r);
    }
}

#define SCOPED_HTTP_REQ(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpReq, var, alloc_http_req(), destroy_http_req)

typedef int ScopedFd;

static void close_scoped_fd(ScopedFd fd) {
    if (fd >= 0)
        close(fd);
}

#define SCOPED_FD(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedFd, var, (init), close_scoped_fd)

/* ── Loopback TCP & Raw WS Client Helpers ─────────────────────────────────── */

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
    const uint8_t* p    = data;
    size_t         sent = 0u;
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

static ssize_t tcp_recv_timeout(int fd, void* dst, size_t cap, int timeout_ms) {
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    int           pr  = poll(&pfd, 1u, timeout_ms);
    if (pr <= 0)
        return -1;
    return recv(fd, dst, cap, 0);
}

static bool tcp_recv_http_response(int fd, char* buf, size_t cap, size_t* out_len) {
    size_t used = 0u;
    while (used + 1u < cap) {
        ssize_t n = tcp_recv_timeout(fd, buf + used, cap - 1u - used, 3000);
        if (n < 0)
            break;
        if (n == 0)
            break;
        used += (size_t)n;
    }
    buf[used] = '\0';
    if (out_len)
        *out_len = used;
    return used > 0u;
}

/* Reads until \r\n\r\n, saving any extra bytes after headers into `extra_buf`. */
static bool tcp_recv_http_headers(
    int fd, char* hdr_buf, size_t hdr_cap, uint8_t* extra_buf, size_t extra_cap, size_t* out_extra_len) {
    if (out_extra_len)
        *out_extra_len = 0u;
    size_t used = 0u;
    while (used + 1u < hdr_cap) {
        ssize_t n = tcp_recv_timeout(fd, hdr_buf + used, hdr_cap - 1u - used, 3000);
        if (n <= 0)
            return false;
        used += (size_t)n;
        hdr_buf[used] = '\0';
        char* sep     = strstr(hdr_buf, "\r\n\r\n");
        if (sep) {
            size_t hlen  = (size_t)((sep + 4) - hdr_buf);
            size_t extra = used - hlen;
            if (extra > 0u && extra_buf && extra <= extra_cap) {
                memcpy(extra_buf, hdr_buf + hlen, extra);
                if (out_extra_len)
                    *out_extra_len = extra;
            }
            hdr_buf[hlen] = '\0';
            return true;
        }
    }
    return false;
}

typedef struct TestWsClient {
    int                fd;
    SummaHttpWsDecoder dec;
    uint8_t            rx_buf[8192];
    size_t             rx_pos;
    size_t             rx_len;
} TestWsClient;

static TestWsClient* test_ws_client_connect(
    uint16_t port, const char* path, const char* protocols, const char* key, char* out_hdr, size_t out_hdr_cap) {
    int fd = tcp_connect_loopback(port);
    if (fd < 0)
        return nullptr;

    const char* use_key = key ? key : "dGhlIHNhbXBsZSBub25jZQ==";
    char        req[1024];
    int         rlen = 0;
    if (protocols && *protocols) {
        rlen = snprintf(req,
                        sizeof(req),
                        "GET %s HTTP/1.1\r\n"
                        "Host: 127.0.0.1:%u\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: keep-alive, Upgrade\r\n"
                        "Sec-WebSocket-Key: %s\r\n"
                        "Sec-WebSocket-Version: 13\r\n"
                        "Sec-WebSocket-Protocol: %s\r\n\r\n",
                        path,
                        (unsigned)port,
                        use_key,
                        protocols);
    } else {
        rlen = snprintf(req,
                        sizeof(req),
                        "GET %s HTTP/1.1\r\n"
                        "Host: 127.0.0.1:%u\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: Upgrade\r\n"
                        "Sec-WebSocket-Key: %s\r\n"
                        "Sec-WebSocket-Version: 13\r\n\r\n",
                        path,
                        (unsigned)port,
                        use_key);
    }
    if (rlen <= 0 || !tcp_send_all(fd, req, (size_t)rlen)) {
        close(fd);
        return nullptr;
    }

    TestWsClient* c = calloc(1u, sizeof(*c));
    if (!c) {
        close(fd);
        return nullptr;
    }
    c->fd                         = fd;
    SummaHttpWsDecoderConfig dcfg = {.role = SUMMA_HTTP_WS_ROLE_CLIENT};
    summa_http_ws_decoder_init(&c->dec, &dcfg);

    char   local_hdr[2048];
    char*  hbuf = out_hdr ? out_hdr : local_hdr;
    size_t hcap = out_hdr ? out_hdr_cap : sizeof(local_hdr);
    if (!tcp_recv_http_headers(fd, hbuf, hcap, c->rx_buf, sizeof(c->rx_buf), &c->rx_len) ||
        strstr(hbuf, "HTTP/1.1 101 Switching Protocols") == nullptr) {
        summa_http_ws_decoder_free(&c->dec);
        close(fd);
        free(c);
        return nullptr;
    }
    return c;
}

static void test_ws_client_destroy(TestWsClient* c) {
    if (!c)
        return;
    if (c->fd >= 0)
        close(c->fd);
    summa_http_ws_decoder_free(&c->dec);
    free(c);
}

typedef TestWsClient* ScopedWsClient;
#define SCOPED_WS_CLIENT(var, port, path, protos, key, hdr, hcap)                                   \
    SUMMA_TEST_SCOPED_VALUE(ScopedWsClient,                                                         \
                            var,                                                                    \
                            test_ws_client_connect((port), (path), (protos), (key), (hdr), (hcap)), \
                            test_ws_client_destroy)

static bool test_ws_client_send_frame(TestWsClient* c, bool fin, SummaHttpWsOpcode op, const void* data, size_t len) {
    uint8_t* frame = nullptr;
    size_t   flen  = 0u;
    if (!summa_http_ws_encode_frame_alloc(fin, op, true, nullptr, data, len, &frame, &flen))
        return false;
    bool ok = false;
    SCOPED_BYTES(owned, frame) {
        ok = tcp_send_all(c->fd, owned, flen);
    }
    return ok;
}

static bool test_ws_client_send_close(TestWsClient* c, uint16_t code, const char* reason) {
    uint8_t* frame = nullptr;
    size_t   flen  = 0u;
    size_t   rlen  = reason ? strlen(reason) : 0u;
    if (!summa_http_ws_encode_close_alloc(true, nullptr, code, reason, rlen, &frame, &flen))
        return false;
    bool ok = false;
    SCOPED_BYTES(owned, frame) {
        ok = tcp_send_all(c->fd, owned, flen);
    }
    return ok;
}

static bool test_ws_client_recv_event(TestWsClient* c, SummaHttpWsEvent* out_ev, int timeout_ms) {
    for (;;) {
        if (c->rx_pos < c->rx_len) {
            size_t                  consumed = 0u;
            SummaHttpWsDecodeStatus st =
                summa_http_ws_decoder_feed(&c->dec, c->rx_buf + c->rx_pos, c->rx_len - c->rx_pos, &consumed, out_ev);
            c->rx_pos += consumed;
            if (st == SUMMA_HTTP_WS_DECODE_EVENT)
                return true;
            if (st == SUMMA_HTTP_WS_DECODE_ERROR)
                return false;
        }
        c->rx_pos = 0u;
        c->rx_len = 0u;
        ssize_t n = tcp_recv_timeout(c->fd, c->rx_buf, sizeof(c->rx_buf), timeout_ms);
        if (n <= 0)
            return false;
        c->rx_len = (size_t)n;
    }
}

/* ── Test 1: SHA-1, Base64, and RFC 6455 §1.3 Accept Vector ───────────────── */

static void hex_encode(const uint8_t* bytes, size_t len, char* out) {
    static const char HEX[] = "0123456789abcdef";
    for (size_t i = 0u; i < len; ++i) {
        out[i * 2u]      = HEX[(bytes[i] >> 4) & 0x0Fu];
        out[i * 2u + 1u] = HEX[bytes[i] & 0x0Fu];
    }
    out[len * 2u] = '\0';
}

void test_ws_sha1_base64_and_rfc6455_accept(void) {
    uint8_t digest[20];
    char    hex[41];

    /* Standard SHA-1 vectors */
    summa_http_ws_sha1((const uint8_t*)"", 0u, digest);
    hex_encode(digest, 20u, hex);
    SUMMA_TEST_ASSERT_EQ_STR("da39a3ee5e6b4b0d3255bfef95601890afd80709", hex);

    summa_http_ws_sha1((const uint8_t*)"abc", 3u, digest);
    hex_encode(digest, 20u, hex);
    SUMMA_TEST_ASSERT_EQ_STR("a9993e364706816aba3e25717850c26c9cd0d89d", hex);

    /* Multi-block (>64 bytes) SHA-1 vector from FIPS 180-4 / RFC 3174 */
    static const char MULTI[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    summa_http_ws_sha1((const uint8_t*)MULTI, sizeof(MULTI) - 1u, digest);
    hex_encode(digest, 20u, hex);
    SUMMA_TEST_ASSERT_EQ_STR("84983e441c3bd26ebaae4aa1f95129e5e54670f1", hex);

    /* Base64 encode/decode vectors */
    char    b64[64];
    uint8_t dec[64];
    size_t  dlen = 0u;

    SUMMA_TEST_ASSERT_EQ(0u, summa_http_ws_base64_encode((const uint8_t*)"", 0u, b64, sizeof(b64)));
    SUMMA_TEST_ASSERT_EQ_STR("", b64);
    SUMMA_TEST_ASSERT_EQ(4u, summa_http_ws_base64_encode((const uint8_t*)"f", 1u, b64, sizeof(b64)));
    SUMMA_TEST_ASSERT_EQ_STR("Zg==", b64);
    SUMMA_TEST_ASSERT_EQ(8u, summa_http_ws_base64_encode((const uint8_t*)"foobar", 6u, b64, sizeof(b64)));
    SUMMA_TEST_ASSERT_EQ_STR("Zm9vYmFy", b64);

    SUMMA_TEST_ASSERT(summa_http_ws_base64_decode("dGhlIHNhbXBsZSBub25jZQ==", 24u, dec, sizeof(dec), &dlen));
    SUMMA_TEST_ASSERT_EQ(16u, dlen);
    SUMMA_TEST_ASSERT(memcmp(dec, "the sample nonce", 16u) == 0);

    /* Reject malformed / non-canonical Base64 */
    SUMMA_TEST_ASSERT(!summa_http_ws_base64_decode("abc", 3u, dec, sizeof(dec), &dlen));
    SUMMA_TEST_ASSERT(!summa_http_ws_base64_decode("Zg=!", 4u, dec, sizeof(dec), &dlen));
    SUMMA_TEST_ASSERT(!summa_http_ws_base64_decode("Zh==", 4u, dec, sizeof(dec), &dlen)); /* non-zero pad bits */

    /* RFC 6455 §1.3 exact vector */
    char accept[32] = {0};
    SUMMA_TEST_ASSERT(summa_http_ws_compute_accept("dGhlIHNhbXBsZSBub25jZQ==", accept));
    SUMMA_TEST_ASSERT_EQ_STR("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", accept);
    SUMMA_TEST_ASSERT(summa_http_ws_verify_accept("dGhlIHNhbXBsZSBub25jZQ==", "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
    SUMMA_TEST_ASSERT(summa_http_ws_verify_accept("  dGhlIHNhbXBsZSBub25jZQ==  ", " s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\t"));
    SUMMA_TEST_ASSERT(!summa_http_ws_verify_accept("dGhlIHNhbXBsZSBub25jZQ==", "wrongacceptvalue12345678901="));
    SUMMA_TEST_ASSERT(!summa_http_ws_compute_accept("", accept));
}

/* ── Test 2: 7-bit, 16-bit (200B), and 64-bit (70000B) Framing & Masking ─── */

void test_ws_frame_encode_decode_sizes_and_masking(void) {
    static const size_t TEST_SIZES[] = {0u, 1u, 17u, 125u, 126u, 200u, 70000u};
    const uint8_t       mask[4]      = {0x37u, 0xFAu, 0x21u, 0x3Du};

    for (size_t si = 0u; si < sizeof(TEST_SIZES) / sizeof(TEST_SIZES[0]); ++si) {
        size_t   plen    = TEST_SIZES[si];
        uint8_t* payload = malloc(plen > 0u ? plen : 1u);
        SUMMA_TEST_ASSERT_NOT_NULL(payload);
        SCOPED_BYTES(owned_payload, payload) {
            for (size_t i = 0u; i < plen; ++i)
                owned_payload[i] = (uint8_t)('A' + (i % 26u));

            /* Client->Server (masked) */
            uint8_t* wire_c2s = nullptr;
            size_t   len_c2s  = 0u;
            SUMMA_TEST_ASSERT(summa_http_ws_encode_frame_alloc(
                true, SUMMA_HTTP_WS_OPCODE_TEXT, true, mask, owned_payload, plen, &wire_c2s, &len_c2s));
            SCOPED_BYTES(owned_c2s, wire_c2s) {
                /* Verify wire length encoding marker */
                uint8_t len7 = (uint8_t)(owned_c2s[1] & 0x7Fu);
                SUMMA_TEST_ASSERT((owned_c2s[1] & 0x80u) != 0u);
                if (plen <= 125u)
                    SUMMA_TEST_ASSERT_EQ(plen, len7);
                else if (plen <= 65535u)
                    SUMMA_TEST_ASSERT_EQ(126u, len7);
                else
                    SUMMA_TEST_ASSERT_EQ(127u, len7);

                /* Feed incrementally in small odd chunks to test streaming parser */
                SummaHttpWsDecoderConfig cfg = {.role = SUMMA_HTTP_WS_ROLE_SERVER};
                SCOPED_WS_DECODER(dec, &cfg) {
                    size_t           off    = 0u;
                    bool             got_ev = false;
                    SummaHttpWsEvent ev     = {0};
                    size_t           step   = (plen > 1000u) ? 997u : 1u;
                    while (off < len_c2s) {
                        size_t                  chunk    = (len_c2s - off < step) ? (len_c2s - off) : step;
                        size_t                  consumed = 0u;
                        SummaHttpWsDecodeStatus st =
                            summa_http_ws_decoder_feed(dec, owned_c2s + off, chunk, &consumed, &ev);
                        off += consumed;
                        if (st == SUMMA_HTTP_WS_DECODE_EVENT) {
                            got_ev = true;
                            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
                            SUMMA_TEST_ASSERT_EQ(plen, ev.len);
                            if (plen > 0u)
                                SUMMA_TEST_ASSERT(memcmp(ev.data, owned_payload, plen) == 0);
                            SUMMA_TEST_ASSERT_EQ('\0', ev.data[plen]);
                        } else {
                            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_DECODE_OK, st);
                        }
                    }
                    SUMMA_TEST_ASSERT(got_ev);
                }
            }

            /* Server->Client (unmasked, binary) */
            uint8_t* wire_s2c = nullptr;
            size_t   len_s2c  = 0u;
            SUMMA_TEST_ASSERT(summa_http_ws_encode_frame_alloc(
                true, SUMMA_HTTP_WS_OPCODE_BINARY, false, nullptr, owned_payload, plen, &wire_s2c, &len_s2c));
            SCOPED_BYTES(owned_s2c, wire_s2c) {
                SUMMA_TEST_ASSERT((owned_s2c[1] & 0x80u) == 0u);
                SummaHttpWsDecoderConfig cfg = {.role = SUMMA_HTTP_WS_ROLE_CLIENT};
                SCOPED_WS_DECODER(dec, &cfg) {
                    size_t                  consumed = 0u;
                    SummaHttpWsEvent        ev       = {0};
                    SummaHttpWsDecodeStatus st = summa_http_ws_decoder_feed(dec, owned_s2c, len_s2c, &consumed, &ev);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_DECODE_EVENT, st);
                    SUMMA_TEST_ASSERT_EQ(len_s2c, consumed);
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_BINARY, ev.kind);
                    SUMMA_TEST_ASSERT_EQ(plen, ev.len);
                    if (plen > 0u)
                        SUMMA_TEST_ASSERT(memcmp(ev.data, owned_payload, plen) == 0);
                }
            }
        }
    }
}

/* ── Test 3: Fragmented Message + Split UTF-8 + Interleaved Ping/Pong ─────── */

void test_ws_fragmentation_and_interleaved_control_frames(void) {
    /* Split "Hi 😀!" across 3 fragments, splitting the 4-byte emoji (F0 9F 98 80) across frag 1 & 2! */
    const uint8_t f1_payload[] = {'H', 'i', ' ', 0xF0u, 0x9Fu};
    const uint8_t f2_payload[] = {0x98u, 0x80u, '!'};
    const uint8_t ping_data[]  = {'h', 'b', '1'};
    const uint8_t pong_data[]  = {'o', 'k'};
    const uint8_t mask[4]      = {0x11u, 0x22u, 0x33u, 0x44u};

    uint8_t stream[512];
    size_t  slen = 0u;
    slen += summa_http_ws_encode_frame(false,
                                       SUMMA_HTTP_WS_OPCODE_TEXT,
                                       true,
                                       mask,
                                       f1_payload,
                                       sizeof(f1_payload),
                                       stream + slen,
                                       sizeof(stream) - slen);
    slen += summa_http_ws_encode_frame(true,
                                       SUMMA_HTTP_WS_OPCODE_PING,
                                       true,
                                       mask,
                                       ping_data,
                                       sizeof(ping_data),
                                       stream + slen,
                                       sizeof(stream) - slen);
    slen += summa_http_ws_encode_frame(
        false, SUMMA_HTTP_WS_OPCODE_CONT, true, mask, nullptr, 0u, stream + slen, sizeof(stream) - slen);
    slen += summa_http_ws_encode_frame(true,
                                       SUMMA_HTTP_WS_OPCODE_PONG,
                                       true,
                                       mask,
                                       pong_data,
                                       sizeof(pong_data),
                                       stream + slen,
                                       sizeof(stream) - slen);
    slen += summa_http_ws_encode_frame(true,
                                       SUMMA_HTTP_WS_OPCODE_CONT,
                                       true,
                                       mask,
                                       f2_payload,
                                       sizeof(f2_payload),
                                       stream + slen,
                                       sizeof(stream) - slen);

    SummaHttpWsDecoderConfig cfg = {.role = SUMMA_HTTP_WS_ROLE_SERVER};
    SCOPED_WS_DECODER(dec, &cfg) {
        size_t off      = 0u;
        int    ev_count = 0;
        bool   got_ping = false;
        bool   got_pong = false;
        bool   got_text = false;

        while (off < slen) {
            size_t                  consumed = 0u;
            SummaHttpWsEvent        ev       = {0};
            SummaHttpWsDecodeStatus st = summa_http_ws_decoder_feed(dec, stream + off, slen - off, &consumed, &ev);
            off += consumed;
            SUMMA_TEST_ASSERT_NEQ(SUMMA_HTTP_WS_DECODE_ERROR, st);
            if (st == SUMMA_HTTP_WS_DECODE_EVENT) {
                ev_count++;
                if (ev.kind == SUMMA_HTTP_WS_EVENT_PING) {
                    got_ping = true;
                    SUMMA_TEST_ASSERT_EQ(3u, ev.len);
                    SUMMA_TEST_ASSERT(memcmp(ev.data, "hb1", 3u) == 0);
                } else if (ev.kind == SUMMA_HTTP_WS_EVENT_PONG) {
                    got_pong = true;
                    SUMMA_TEST_ASSERT_EQ(2u, ev.len);
                    SUMMA_TEST_ASSERT(memcmp(ev.data, "ok", 2u) == 0);
                } else if (ev.kind == SUMMA_HTTP_WS_EVENT_TEXT) {
                    got_text                 = true;
                    const uint8_t expected[] = {'H', 'i', ' ', 0xF0u, 0x9Fu, 0x98u, 0x80u, '!'};
                    SUMMA_TEST_ASSERT_EQ(sizeof(expected), ev.len);
                    SUMMA_TEST_ASSERT(memcmp(ev.data, expected, sizeof(expected)) == 0);
                }
            }
        }
        SUMMA_TEST_ASSERT_EQ_INT(3, ev_count);
        SUMMA_TEST_ASSERT(got_ping);
        SUMMA_TEST_ASSERT(got_pong);
        SUMMA_TEST_ASSERT(got_text);
    }
}

/* ── Test 4: Protocol Errors (1002), Invalid UTF-8 (1007), Limits (1009) ─── */

static uint16_t
decode_expect_error(SummaHttpWsRole role, size_t max_frame, size_t max_msg, const uint8_t* wire, size_t wire_len) {
    SummaHttpWsDecoderConfig cfg = {
        .role              = role,
        .max_frame_bytes   = max_frame,
        .max_message_bytes = max_msg,
    };
    uint16_t code = 0u;
    SCOPED_WS_DECODER(dec, &cfg) {
        size_t off = 0u;
        while (off < wire_len) {
            size_t                  consumed = 0u;
            SummaHttpWsEvent        ev       = {0};
            SummaHttpWsDecodeStatus st = summa_http_ws_decoder_feed(dec, wire + off, wire_len - off, &consumed, &ev);
            off += consumed;
            if (st == SUMMA_HTTP_WS_DECODE_ERROR) {
                code = dec->error_code;
                break;
            }
            if (consumed == 0u)
                break;
        }
    }
    return code;
}

void test_ws_protocol_errors_utf8_and_limits(void) {
    const uint8_t mask[4] = {0xAAu, 0x55u, 0xCCu, 0x33u};

    /* 1. Unmasked client->server frame => 1002 */
    const uint8_t unmasked_c2s[] = {0x81u, 0x02u, 'h', 'i'};
    SUMMA_TEST_ASSERT_EQ_INT(
        1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, unmasked_c2s, sizeof(unmasked_c2s)));

    /* 2. Masked server->client frame => 1002 */
    uint8_t masked_s2c[16];
    size_t  m_len = summa_http_ws_encode_frame(
        true, SUMMA_HTTP_WS_OPCODE_TEXT, true, mask, (const uint8_t*)"hi", 2u, masked_s2c, sizeof(masked_s2c));
    SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_CLIENT, 0u, 0u, masked_s2c, m_len));

    /* 3. Non-zero RSV bits => 1002 */
    const uint8_t rsv_frame[] = {0xC1u, 0x80u, 0x01u, 0x02u, 0x03u, 0x04u};
    SUMMA_TEST_ASSERT_EQ_INT(1002,
                             decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, rsv_frame, sizeof(rsv_frame)));

    /* 4. Reserved opcode (0x3) => 1002 */
    const uint8_t bad_op[] = {0x83u, 0x80u, 0x01u, 0x02u, 0x03u, 0x04u};
    SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, bad_op, sizeof(bad_op)));

    /* 5. Fragmented control frame (FIN=0, PING) => 1002 */
    const uint8_t frag_ping[] = {0x09u, 0x80u, 0x01u, 0x02u, 0x03u, 0x04u};
    SUMMA_TEST_ASSERT_EQ_INT(1002,
                             decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, frag_ping, sizeof(frag_ping)));

    /* 6. Control frame payload > 125 (len7 = 126) => 1002 */
    const uint8_t big_ping[] = {0x89u, 0xFEu, 0x00u, 0x7Eu, 0x01u, 0x02u, 0x03u, 0x04u};
    SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, big_ping, sizeof(big_ping)));

    /* 7. Unexpected continuation frame when not fragmented => 1002 */
    const uint8_t stray_cont[] = {0x80u, 0x80u, 0x01u, 0x02u, 0x03u, 0x04u};
    SUMMA_TEST_ASSERT_EQ_INT(1002,
                             decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, stray_cont, sizeof(stray_cont)));

    /* 8. New TEXT frame while fragmented message still open => 1002 */
    uint8_t nested_data[32];
    size_t  nd_len = 0u;
    nd_len += summa_http_ws_encode_frame(false,
                                         SUMMA_HTTP_WS_OPCODE_TEXT,
                                         true,
                                         mask,
                                         (const uint8_t*)"a",
                                         1u,
                                         nested_data + nd_len,
                                         sizeof(nested_data) - nd_len);
    nd_len += summa_http_ws_encode_frame(true,
                                         SUMMA_HTTP_WS_OPCODE_TEXT,
                                         true,
                                         mask,
                                         (const uint8_t*)"b",
                                         1u,
                                         nested_data + nd_len,
                                         sizeof(nested_data) - nd_len);
    SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, nested_data, nd_len));

    /* 9. 64-bit length with MSB set => 1002 */
    const uint8_t msb_len[] = {0x82u, 0xFFu, 0x80u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 1u, 2u, 3u, 4u};
    SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, msb_len, sizeof(msb_len)));

    /* 10. 1-byte close payload => 1002 */
    uint8_t       close_1b[16];
    const uint8_t one_byte[1] = {0x03u};
    size_t        c1_len      = summa_http_ws_encode_frame(
        true, SUMMA_HTTP_WS_OPCODE_CLOSE, true, mask, one_byte, 1u, close_1b, sizeof(close_1b));
    SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, close_1b, c1_len));

    /* 11. Forbidden wire close codes (0, 999, 1004, 1005, 1006, 1015, 2999, 5000) => 1002 */
    static const uint16_t BAD_CODES[] = {0u, 999u, 1004u, 1005u, 1006u, 1015u, 2999u, 5000u};
    for (size_t i = 0u; i < sizeof(BAD_CODES) / sizeof(BAD_CODES[0]); ++i) {
        uint8_t cb[2] = {(uint8_t)(BAD_CODES[i] >> 8), (uint8_t)(BAD_CODES[i] & 0xFFu)};
        uint8_t frame[16];
        size_t  fl =
            summa_http_ws_encode_frame(true, SUMMA_HTTP_WS_OPCODE_CLOSE, true, mask, cb, 2u, frame, sizeof(frame));
        SUMMA_TEST_ASSERT_EQ_INT(1002, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, frame, fl));
    }

    /* 12. Invalid UTF-8 in TEXT payload => 1007 */
    const uint8_t bad_utf8[] = {'o', 'k', 0xC0u, 0xAFu};
    uint8_t       utf_frame[32];
    size_t        ul = summa_http_ws_encode_frame(
        true, SUMMA_HTTP_WS_OPCODE_TEXT, true, mask, bad_utf8, sizeof(bad_utf8), utf_frame, sizeof(utf_frame));
    SUMMA_TEST_ASSERT_EQ_INT(1007, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, utf_frame, ul));

    /* 13. Invalid UTF-8 in CLOSE reason => 1007 */
    const uint8_t bad_close_utf8[] = {0x03u, 0xE8u, 0xEDu, 0xA0u, 0x80u}; /* 1000 + lone surrogate */
    uint8_t       cu_frame[32];
    size_t        cul = summa_http_ws_encode_frame(true,
                                                   SUMMA_HTTP_WS_OPCODE_CLOSE,
                                                   true,
                                                   mask,
                                                   bad_close_utf8,
                                                   sizeof(bad_close_utf8),
                                                   cu_frame,
                                                   sizeof(cu_frame));
    SUMMA_TEST_ASSERT_EQ_INT(1007, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 0u, 0u, cu_frame, cul));

    /* 14. Frame exceeding max_frame_bytes => 1009 */
    uint8_t big_buf[128];
    memset(big_buf, 'x', sizeof(big_buf));
    uint8_t big_frame[256];
    size_t  bfl = summa_http_ws_encode_frame(
        true, SUMMA_HTTP_WS_OPCODE_BINARY, true, mask, big_buf, 100u, big_frame, sizeof(big_frame));
    SUMMA_TEST_ASSERT_EQ_INT(1009, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 64u, 1024u, big_frame, bfl));

    /* 15. Fragmented message exceeding max_message_bytes => 1009 */
    uint8_t frag_big[256];
    size_t  fbl = 0u;
    fbl += summa_http_ws_encode_frame(
        false, SUMMA_HTTP_WS_OPCODE_BINARY, true, mask, big_buf, 50u, frag_big + fbl, sizeof(frag_big) - fbl);
    fbl += summa_http_ws_encode_frame(
        true, SUMMA_HTTP_WS_OPCODE_CONT, true, mask, big_buf, 50u, frag_big + fbl, sizeof(frag_big) - fbl);
    SUMMA_TEST_ASSERT_EQ_INT(1009, decode_expect_error(SUMMA_HTTP_WS_ROLE_SERVER, 64u, 80u, frag_big, fbl));
}

/* ── Test 5: Handshake Validation, 426/400, Subprotocol & Body Prefix ─────── */

typedef struct EchoHubCtx {
    SummaHttpWsHub* hub;
    atomic_int      open_count;
    atomic_int      close_count;
    atomic_int      last_close_code;
    atomic_int      ping_count;
    char            last_protocol[64];
    char            last_close_reason[64];
} EchoHubCtx;

static void echo_on_open(SummaHttpWsSession* ws, void* userdata) {
    EchoHubCtx* ctx = userdata;
    atomic_fetch_add(&ctx->open_count, 1);
    const char* proto = summa_http_ws_session_protocol(ws);
    if (proto)
        snprintf(ctx->last_protocol, sizeof(ctx->last_protocol), "%.63s", proto);
}

static void
echo_on_message(SummaHttpWsSession* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* userdata) {
    (void)userdata;
    if (opcode == SUMMA_HTTP_WS_OPCODE_TEXT)
        (void)summa_http_ws_send_text(ws, (const char*)data, len);
    else
        (void)summa_http_ws_send_binary(ws, data, len);
}

static void echo_on_ping(SummaHttpWsSession* ws, const uint8_t* data, size_t len, void* userdata) {
    (void)ws;
    (void)data;
    (void)len;
    EchoHubCtx* ctx = userdata;
    atomic_fetch_add(&ctx->ping_count, 1);
}

static void
echo_on_close(SummaHttpWsSession* ws, uint16_t code, const char* reason, size_t reason_len, void* userdata) {
    (void)ws;
    EchoHubCtx* ctx = userdata;
    atomic_store(&ctx->last_close_code, (int)code);
    size_t c = (reason_len < sizeof(ctx->last_close_reason) - 1u) ? reason_len : (sizeof(ctx->last_close_reason) - 1u);
    if (c > 0u && reason)
        memcpy(ctx->last_close_reason, reason, c);
    ctx->last_close_reason[c] = '\0';
    atomic_fetch_add(&ctx->close_count, 1);
}

static void echo_stream_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    EchoHubCtx* ctx = userdata;

    if (strcmp(conn->req->path, "/ws") == 0) {
        static const char* const PROTOS[] = {"chat.v1", "echo"};
        SummaHttpWsUpgradeOpts   opts     = {
            .protocols      = PROTOS,
            .protocol_count = 2u,
            .callbacks =
                {
                    .on_open    = echo_on_open,
                    .on_message = echo_on_message,
                    .on_ping    = echo_on_ping,
                    .on_close   = echo_on_close,
                    .userdata   = ctx,
                },
        };
        (void)summa_http_ws_hub_upgrade(ctx->hub, conn, &opts);
        return;
    }

    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, "http-ok");
}

void test_ws_handshake_validation_and_negotiation(void) {
    /* Pure request parser predicate checks */
    static const char GOOD_REQ[] = "GET /ws HTTP/1.1\r\n"
                                   "Host: example.com\r\n"
                                   "Connection: keep-alive, Upgrade\r\n"
                                   "Upgrade: WebSocket\r\n"
                                   "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                                   "Sec-WebSocket-Version: 13\r\n\r\n";
    SCOPED_HTTP_REQ(req) {
        size_t off = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request_headers(GOOD_REQ, sizeof(GOOD_REQ) - 1u, 8192u, req, &off));
        SUMMA_TEST_ASSERT(summa_http_ws_is_upgrade_request(req));
    }

    static const char BAD_CONN_REQ[] = "GET /ws HTTP/1.1\r\n"
                                       "Host: example.com\r\n"
                                       "Connection: keep-alive, myupgrade\r\n"
                                       "Upgrade: websocket\r\n\r\n";
    SCOPED_HTTP_REQ(req) {
        size_t off = 0u;
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_PARSE_OK,
            summa_http_parse_request_headers(BAD_CONN_REQ, sizeof(BAD_CONN_REQ) - 1u, 8192u, req, &off));
        SUMMA_TEST_ASSERT(!summa_http_ws_is_upgrade_request(req));
    }

    static const char HTTP10_REQ[] = "GET /ws HTTP/1.0\r\n"
                                     "Connection: Upgrade\r\n"
                                     "Upgrade: websocket\r\n\r\n";
    SCOPED_HTTP_REQ(req) {
        size_t off = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request_headers(HTTP10_REQ, sizeof(HTTP10_REQ) - 1u, 8192u, req, &off));
        SUMMA_TEST_ASSERT(!summa_http_ws_is_upgrade_request(req));
    }

    /* Live handshake tests (426, 400, subprotocol, and coalesced body_prefix frame) */
    SummaHttpWsHubConfig hcfg = summa_http_ws_hub_config_default();
    SCOPED_WS_HUB(hub, &hcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(hub);
        SUMMA_TEST_ASSERT(summa_http_ws_hub_start(hub));

        EchoHubCtx            ectx = {.hub = hub};
        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.stream_handler        = echo_stream_handler;
        scfg.handler_userdata      = &ectx;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);

            /* 1. Wrong Sec-WebSocket-Version (8) -> 426 Upgrade Required + Sec-WebSocket-Version: 13 */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ426[] = "GET /ws HTTP/1.1\r\n"
                                             "Host: localhost\r\n"
                                             "Upgrade: websocket\r\n"
                                             "Connection: Upgrade\r\n"
                                             "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                                             "Sec-WebSocket-Version: 8\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ426, sizeof(REQ426) - 1u));
                char   resp[1024];
                size_t got = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_http_response(fd, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 426 Upgrade Required\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp, "Sec-WebSocket-Version: 13\r\n") != nullptr);
            }

            /* 2. Bad Sec-WebSocket-Key (not 16 decoded bytes) -> 400 Bad Request */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ400[] = "GET /ws HTTP/1.1\r\n"
                                             "Host: localhost\r\n"
                                             "Upgrade: websocket\r\n"
                                             "Connection: Upgrade\r\n"
                                             "Sec-WebSocket-Key: c2hvcnQ=\r\n"
                                             "Sec-WebSocket-Version: 13\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ400, sizeof(REQ400) - 1u));
                char   resp[1024];
                size_t got = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_http_response(fd, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 400 Bad Request\r\n") != nullptr);
            }

            /* 3. Subprotocol negotiation + RFC 6455 Sec-WebSocket-Accept verification */
            char hdr[2048] = {0};
            SCOPED_WS_CLIENT(c, port, "/ws", "graphql-ws, chat.v1", "dGhlIHNhbXBsZSBub25jZQ==", hdr, sizeof(hdr)) {
                SUMMA_TEST_ASSERT_NOT_NULL(c);
                SUMMA_TEST_ASSERT(strstr(hdr, "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdr, "Sec-WebSocket-Protocol: chat.v1\r\n") != nullptr);
                SUMMA_TEST_ASSERT(test_ws_client_send_close(c, 1000u, "done"));
                SummaHttpWsEvent ev = {0};
                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_CLOSE, ev.kind);
                SUMMA_TEST_ASSERT_EQ_INT(1000, ev.close_code);
            }

            /* 4. Coalesced WS frame sent immediately with upgrade headers (conn->body_prefix path) */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char UPGRADE[] = "GET /ws HTTP/1.1\r\n"
                                              "Host: localhost\r\n"
                                              "Upgrade: websocket\r\n"
                                              "Connection: Upgrade\r\n"
                                              "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                                              "Sec-WebSocket-Version: 13\r\n\r\n";
                uint8_t           combined[512];
                size_t            ulen = sizeof(UPGRADE) - 1u;
                memcpy(combined, UPGRADE, ulen);
                const uint8_t mask[4] = {0x12u, 0x34u, 0x56u, 0x78u};
                size_t        flen    = summa_http_ws_encode_frame(true,
                                                                   SUMMA_HTTP_WS_OPCODE_TEXT,
                                                                   true,
                                                                   mask,
                                                                   (const uint8_t*)"pipelined!",
                                                                   10u,
                                                                   combined + ulen,
                                                                   sizeof(combined) - ulen);
                SUMMA_TEST_ASSERT(tcp_send_all(fd, combined, ulen + flen));

                char    rhdr[1024]  = {0};
                uint8_t extra[1024] = {0};
                size_t  elen        = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_http_headers(fd, rhdr, sizeof(rhdr), extra, sizeof(extra), &elen));
                SUMMA_TEST_ASSERT(strstr(rhdr, "HTTP/1.1 101 Switching Protocols") != nullptr);

                SummaHttpWsDecoderConfig dcfg = {.role = SUMMA_HTTP_WS_ROLE_CLIENT};
                SCOPED_WS_DECODER(dec, &dcfg) {
                    bool             got_echo = false;
                    SummaHttpWsEvent ev       = {0};
                    size_t           epos     = 0u;
                    for (int attempt = 0; attempt < 20 && !got_echo; ++attempt) {
                        while (epos < elen) {
                            size_t                  consumed = 0u;
                            SummaHttpWsDecodeStatus st =
                                summa_http_ws_decoder_feed(dec, extra + epos, elen - epos, &consumed, &ev);
                            epos += consumed;
                            if (st == SUMMA_HTTP_WS_DECODE_EVENT) {
                                got_echo = true;
                                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
                                SUMMA_TEST_ASSERT_EQ_STR("pipelined!", (const char*)ev.data);
                                break;
                            }
                        }
                        if (!got_echo) {
                            ssize_t n = tcp_recv_timeout(fd, extra, sizeof(extra), 1000);
                            if (n <= 0)
                                break;
                            epos = 0u;
                            elen = (size_t)n;
                        }
                    }
                    SUMMA_TEST_ASSERT(got_echo);
                }
            }

            summa_http_server_stop(srv);
        }
        summa_http_ws_hub_stop(hub);
    }
}

/* ── Test 6: Live Echo, Large 70KB Frame, Ping/Pong, Broadcast & Close ────── */

void test_ws_live_echo_ping_broadcast_and_close_handshake(void) {
    SummaHttpWsHubConfig hcfg = summa_http_ws_hub_config_default();
    SCOPED_WS_HUB(hub, &hcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(hub);
        SUMMA_TEST_ASSERT(summa_http_ws_hub_start(hub));

        EchoHubCtx            ectx = {.hub = hub};
        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u;
        scfg.stream_handler        = echo_stream_handler;
        scfg.handler_userdata      = &ectx;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);

            SCOPED_WS_CLIENT(c1, port, "/ws", "echo", nullptr, nullptr, 0u)
            SCOPED_WS_CLIENT(c2, port, "/ws", "echo", nullptr, nullptr, 0u) {
                SUMMA_TEST_ASSERT_NOT_NULL(c1);
                SUMMA_TEST_ASSERT_NOT_NULL(c2);

                /* 1. Text echo with UTF-8 */
                static const char UTF8_MSG[] = "hello 世界 🚀";
                SUMMA_TEST_ASSERT(
                    test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_TEXT, UTF8_MSG, sizeof(UTF8_MSG) - 1u));
                SummaHttpWsEvent ev = {0};
                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
                SUMMA_TEST_ASSERT_EQ_STR(UTF8_MSG, (const char*)ev.data);

                /* 2. Large 70,000-byte binary echo (64-bit length frame) */
                const size_t BIG_N   = 70000u;
                uint8_t*     big_msg = malloc(BIG_N);
                SUMMA_TEST_ASSERT_NOT_NULL(big_msg);
                SCOPED_BYTES(owned_big, big_msg) {
                    for (size_t i = 0u; i < BIG_N; ++i)
                        owned_big[i] = (uint8_t)((i * 37u + 11u) & 0xFFu);
                    SUMMA_TEST_ASSERT(
                        test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_BINARY, owned_big, BIG_N));
                    SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 3000));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_BINARY, ev.kind);
                    SUMMA_TEST_ASSERT_EQ(BIG_N, ev.len);
                    SUMMA_TEST_ASSERT(memcmp(ev.data, owned_big, BIG_N) == 0);
                }

                /* 3. Fragmented text + interleaved Ping -> automatic Pong + complete echo */
                SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, false, SUMMA_HTTP_WS_OPCODE_TEXT, "frag-", 5u));
                SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_PING, "keepalive", 9u));
                SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_CONT, "complete", 8u));

                bool got_pong = false;
                bool got_frag = false;
                for (int i = 0; i < 2; ++i) {
                    SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
                    if (ev.kind == SUMMA_HTTP_WS_EVENT_PONG) {
                        got_pong = true;
                        SUMMA_TEST_ASSERT_EQ(9u, ev.len);
                        SUMMA_TEST_ASSERT(memcmp(ev.data, "keepalive", 9u) == 0);
                    } else if (ev.kind == SUMMA_HTTP_WS_EVENT_TEXT) {
                        got_frag = true;
                        SUMMA_TEST_ASSERT_EQ_STR("frag-complete", (const char*)ev.data);
                    }
                }
                SUMMA_TEST_ASSERT(got_pong);
                SUMMA_TEST_ASSERT(got_frag);
                SUMMA_TEST_ASSERT(atomic_load(&ectx.ping_count) >= 1);

                /* 4. Broadcast text to both connected clients */
                for (int w = 0; w < 50 && summa_http_ws_hub_session_count(hub) < 2u; ++w)
                    sleep_ms(10);
                SUMMA_TEST_ASSERT_EQ(2u, summa_http_ws_hub_broadcast_text(hub, "news-flash", 10u));

                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
                SUMMA_TEST_ASSERT_EQ_STR("news-flash", (const char*)ev.data);

                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c2, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
                SUMMA_TEST_ASSERT_EQ_STR("news-flash", (const char*)ev.data);

                /* 5. Clean symmetric close handshake on c1 */
                SUMMA_TEST_ASSERT(test_ws_client_send_close(c1, 1000u, "goodbye"));
                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_CLOSE, ev.kind);
                SUMMA_TEST_ASSERT_EQ_INT(1000, ev.close_code);

                /* 6. Invalid UTF-8 on c2 -> server sends CLOSE(1007) */
                const uint8_t bad_u8[3] = {'x', 0xFFu, 'y'};
                SUMMA_TEST_ASSERT(test_ws_client_send_frame(c2, true, SUMMA_HTTP_WS_OPCODE_TEXT, bad_u8, 3u));
                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c2, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_CLOSE, ev.kind);
                SUMMA_TEST_ASSERT_EQ_INT(1007, ev.close_code);
            }

            /* 7. Clean shutdown while client still connected -> hub sends 1001 Going Away */
            SCOPED_WS_CLIENT(c3, port, "/ws", nullptr, nullptr, nullptr, 0u) {
                SUMMA_TEST_ASSERT_NOT_NULL(c3);
                for (int w = 0; w < 50 && summa_http_ws_hub_session_count(hub) < 1u; ++w)
                    sleep_ms(10);
                summa_http_ws_hub_stop(hub);
                SummaHttpWsEvent ev = {0};
                SUMMA_TEST_ASSERT(test_ws_client_recv_event(c3, &ev, 2000));
                SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_CLOSE, ev.kind);
                SUMMA_TEST_ASSERT_EQ_INT(1001, ev.close_code);
            }

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 7: Non-Starvation (4 Persistent WS Clients on 2-Thread HTTP Pool) ─ */

void test_ws_worker_pool_non_starvation(void) {
    SummaHttpWsHubConfig hcfg = summa_http_ws_hub_config_default();
    SCOPED_WS_HUB(hub, &hcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(hub);
        SUMMA_TEST_ASSERT(summa_http_ws_hub_start(hub));

        EchoHubCtx            ectx = {.hub = hub};
        SummaHttpServerConfig scfg = summa_http_server_config_default();
        scfg.port                  = 0u;
        scfg.thread_count          = 2u; /* deliberately smaller than 4 active WS clients */
        scfg.stream_handler        = echo_stream_handler;
        scfg.handler_userdata      = &ectx;

        SCOPED_HTTP_SRV(srv, &scfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);

            SCOPED_WS_CLIENT(w1, port, "/ws", nullptr, nullptr, nullptr, 0u)
            SCOPED_WS_CLIENT(w2, port, "/ws", nullptr, nullptr, nullptr, 0u)
            SCOPED_WS_CLIENT(w3, port, "/ws", nullptr, nullptr, nullptr, 0u)
            SCOPED_WS_CLIENT(w4, port, "/ws", nullptr, nullptr, nullptr, 0u) {
                SUMMA_TEST_ASSERT_NOT_NULL(w1);
                SUMMA_TEST_ASSERT_NOT_NULL(w2);
                SUMMA_TEST_ASSERT_NOT_NULL(w3);
                SUMMA_TEST_ASSERT_NOT_NULL(w4);

                for (int t = 0; t < 50 && summa_http_ws_hub_session_count(hub) < 4u; ++t)
                    sleep_ms(10);
                SUMMA_TEST_ASSERT_EQ(4u, summa_http_ws_hub_session_count(hub));

                /* All 4 WS connections remain open! Issue normal HTTP requests -> must succeed immediately! */
                for (int i = 0; i < 6; ++i) {
                    SCOPED_FD(fd, tcp_connect_loopback(port)) {
                        SUMMA_TEST_ASSERT(fd >= 0);
                        static const char REQ[] = "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
                        SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                        char   resp[512];
                        size_t got = 0u;
                        SUMMA_TEST_ASSERT(tcp_recv_http_response(fd, resp, sizeof(resp), &got));
                        SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
                        SUMMA_TEST_ASSERT(strstr(resp, "http-ok") != nullptr);
                    }
                }

                /* Verify all 4 WS sessions are still live and responsive. */
                TestWsClient* clients[4] = {w1, w2, w3, w4};
                for (int i = 0; i < 4; ++i) {
                    char msg[32];
                    int  mlen = snprintf(msg, sizeof(msg), "client-%d", i);
                    SUMMA_TEST_ASSERT(
                        test_ws_client_send_frame(clients[i], true, SUMMA_HTTP_WS_OPCODE_TEXT, msg, (size_t)mlen));
                    SummaHttpWsEvent ev = {0};
                    SUMMA_TEST_ASSERT(test_ws_client_recv_event(clients[i], &ev, 2000));
                    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
                    SUMMA_TEST_ASSERT_EQ_STR(msg, (const char*)ev.data);
                }
            }

            summa_http_server_stop(srv);
        }
        summa_http_ws_hub_stop(hub);
    }
}

/* ── Test 8: Scheme WebSocket API & Live Scheme WS Server ─────────────────── */

void test_ws_scheme_bindings_and_live_server(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
        SUMMA_TEST_ASSERT(summa_http_ws_scheme_register(env));

        /* 1. Pure Scheme WS helpers: request predicate, accept vector, encode/decode */
        static const char UNIT_EXPR[] = "(let* ((ws-req '((method . \"GET\") (version . \"HTTP/1.1\")\n"
                                        "                 (headers . ((\"Connection\" . \"keep-alive, Upgrade\")\n"
                                        "                             (\"Upgrade\" . \"WebSocket\")))))\n"
                                        "       (plain-req '((method . \"GET\") (version . \"HTTP/1.1\")\n"
                                        "                    (headers . ((\"Connection\" . \"keep-alive\")))))\n"
                                        "       (acc (ws-compute-accept \"dGhlIHNhbXBsZSBub25jZQ==\"))\n"
                                        "       (f-txt (ws-encode-frame 'text \"hello-scm\" #t))\n"
                                        "       (f-bin (ws-encode-frame 'binary #u8(10 20 30) #f))\n"
                                        "       (d-txt (ws-decode-frames f-txt 'server))\n"
                                        "       (d-bin (ws-decode-frames f-bin 'client)))\n"
                                        "  (and (http-websocket-request? ws-req)\n"
                                        "       (not (http-websocket-request? plain-req))\n"
                                        "       (string=? acc \"s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\")\n"
                                        "       (ws-verify-accept \"dGhlIHNhbXBsZSBub25jZQ==\" acc)\n"
                                        "       (bytevector? f-txt)\n"
                                        "       (bytevector? f-bin)\n"
                                        "       (= (length d-txt) 1)\n"
                                        "       (eq? (cdr (assq 'type (car d-txt))) 'text)\n"
                                        "       (string=? (cdr (assq 'data (car d-txt))) \"hello-scm\")\n"
                                        "       (= (length d-bin) 1)\n"
                                        "       (eq? (cdr (assq 'type (car d-bin))) 'binary)\n"
                                        "       (= (bytevector-length (cdr (assq 'data (car d-bin)))) 3)\n"
                                        "       (= (bytevector-u8-ref (cdr (assq 'data (car d-bin))) 1) 20)\n"
                                        "       (http-response-websocket? (http-response-websocket '()))))\n";

        SummaSchemeValue chk = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, UNIT_EXPR, &chk);
        if (err.had)
            printf("scheme ws unit err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(chk.type == SummaSchemeBooleanType && chk.value.boolean.value);
        summa_scheme_value_free(&chk);

        /* 2. Live Scheme WebSocket server with 2 HTTP worker threads + 3 WS clients + HTTP health */
        static const char SRV_PROG[] =
            "(define ws-prefix \"scm:\")\n"
            "(define srv\n"
            "  (make-web-server\n"
            "    `((hostname . \"127.0.0.1\")\n"
            "      (port . 0)\n"
            "      (thread-count . 2)\n"
            "      (handler . ,(lambda (req)\n"
            "                    (cond\n"
            "                      ((and (string=? (http-request-path req) \"/ws\")\n"
            "                            (http-websocket-request? req))\n"
            "                       (http-response-websocket\n"
            "                         `((protocols . (\"scm.v1\"))\n"
            "                           (on-open . ,(lambda (ws)\n"
            "                                         (ws-send-text! ws (string-append \"welcome:\" (or "
            "(ws-session-protocol ws) \"none\")))))\n"
            "                           (on-message . ,(lambda (ws op payload)\n"
            "                                            (cond\n"
            "                                              ((and (eq? op 'text) (string=? payload \"ping-me\"))\n"
            "                                               (ws-ping! ws \"srv-hb\"))\n"
            "                                              ((and (eq? op 'text) (string=? payload \"bye\"))\n"
            "                                               (ws-close! ws 1000 \"scm-bye\"))\n"
            "                                              ((eq? op 'text)\n"
            "                                               (ws-send-text! ws (string-append ws-prefix payload)))\n"
            "                                              (else\n"
            "                                               (ws-send-binary! ws payload))))))))\n"
            "                      ((string=? (http-request-path req) \"/health\")\n"
            "                       (http-response 200 '((\"Content-Type\" . \"text/plain\")) \"scm-http-ok\"))\n"
            "                      (else (http-response 404 '() \"nope\"))))))))\n"
            "(web-server-start! srv)\n"
            "(web-server-port srv)\n";

        SummaSchemeValue pval = summa_make_scheme_unspecified();
        err                   = summa_scheme_eval_cstr(env, SRV_PROG, &pval);
        if (err.had)
            printf("scheme ws srv err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(pval.type == SummaSchemeIntegerType && pval.value.integer.value > 0);
        uint16_t port = (uint16_t)pval.value.integer.value;
        summa_scheme_value_free(&pval);

        char h1[1024] = {0};
        SCOPED_WS_CLIENT(c1, port, "/ws", "scm.v1", nullptr, h1, sizeof(h1))
        SCOPED_WS_CLIENT(c2, port, "/ws", nullptr, nullptr, nullptr, 0u)
        SCOPED_WS_CLIENT(c3, port, "/ws", nullptr, nullptr, nullptr, 0u) {
            SUMMA_TEST_ASSERT_NOT_NULL(c1);
            SUMMA_TEST_ASSERT_NOT_NULL(c2);
            SUMMA_TEST_ASSERT_NOT_NULL(c3);
            SUMMA_TEST_ASSERT(strstr(h1, "Sec-WebSocket-Protocol: scm.v1\r\n") != nullptr);

            /* Receive on-open welcome messages */
            SummaHttpWsEvent ev = {0};
            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
            SUMMA_TEST_ASSERT_EQ_STR("welcome:scm.v1", (const char*)ev.data);

            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c2, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("welcome:none", (const char*)ev.data);

            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c3, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ_STR("welcome:none", (const char*)ev.data);

            /* Normal HTTP /health works immediately while 3 WS clients are open on a 2-thread server */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char   resp[512];
                size_t got = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_http_response(fd, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp, "scm-http-ok") != nullptr);
            }

            /* Text echo with captured top-level ws-prefix */
            SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_TEXT, "ping", 4u));
            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_TEXT, ev.kind);
            SUMMA_TEST_ASSERT_EQ_STR("scm:ping", (const char*)ev.data);

            /* Binary echo */
            const uint8_t bin[4] = {0xDEu, 0xADu, 0xBEu, 0xEFu};
            SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_BINARY, bin, 4u));
            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_BINARY, ev.kind);
            SUMMA_TEST_ASSERT_EQ(4u, ev.len);
            SUMMA_TEST_ASSERT(memcmp(ev.data, bin, 4u) == 0);

            /* Server-initiated ping via (ws-ping! ws "srv-hb") */
            SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_TEXT, "ping-me", 7u));
            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_PING, ev.kind);
            SUMMA_TEST_ASSERT_EQ(6u, ev.len);
            SUMMA_TEST_ASSERT(memcmp(ev.data, "srv-hb", 6u) == 0);

            /* Server-initiated close via (ws-close! ws 1000 "scm-bye") */
            SUMMA_TEST_ASSERT(test_ws_client_send_frame(c1, true, SUMMA_HTTP_WS_OPCODE_TEXT, "bye", 3u));
            SUMMA_TEST_ASSERT(test_ws_client_recv_event(c1, &ev, 2000));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_WS_EVENT_CLOSE, ev.kind);
            SUMMA_TEST_ASSERT_EQ_INT(1000, ev.close_code);
            SUMMA_TEST_ASSERT_EQ_STR("scm-bye", (const char*)ev.data);
        }

        SummaSchemeValue stop_v = summa_make_scheme_unspecified();
        err                     = summa_scheme_eval_cstr(
            env, "(begin (ws-hub-shutdown!) (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
        SUMMA_TEST_ASSERT(!err.had);
        summa_scheme_value_free(&stop_v);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_ws", argc, argv);
    SUMMA_TEST_RUN(test_ws_sha1_base64_and_rfc6455_accept);
    SUMMA_TEST_RUN(test_ws_frame_encode_decode_sizes_and_masking);
    SUMMA_TEST_RUN(test_ws_fragmentation_and_interleaved_control_frames);
    SUMMA_TEST_RUN(test_ws_protocol_errors_utf8_and_limits);
    SUMMA_TEST_RUN(test_ws_handshake_validation_and_negotiation);
    SUMMA_TEST_RUN(test_ws_live_echo_ping_broadcast_and_close_handshake);
    SUMMA_TEST_RUN(test_ws_worker_pool_non_starvation);
    SUMMA_TEST_RUN(test_ws_scheme_bindings_and_live_server);
    return summa_test_end();
}
