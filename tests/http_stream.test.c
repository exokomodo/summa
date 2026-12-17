#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION

#include <summa/http/http_stream.h>
#include <summa/http/http_stream.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <netdb.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef SummaHttpServer* ScopedHttpSrv;

static void destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}

#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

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

typedef FILE* ScopedFile;

static void close_scoped_file(ScopedFile f) {
    if (f)
        fclose(f);
}

#define SCOPED_FILE(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedFile, var, (init), close_scoped_file)

typedef struct ScopedTempPath {
    char path[256];
} ScopedTempPath;

static ScopedTempPath make_temp_disk_file(uint64_t size, uint64_t* out_hash) {
    ScopedTempPath tp = {{0}};
    snprintf(tp.path, sizeof(tp.path), "/tmp/summa_http_stream_test_%d_%u.bin", (int)getpid(), (unsigned)rand());
    FILE* f = fopen(tp.path, "wb");
    if (!f) {
        tp.path[0] = '\0';
        return tp;
    }
    uint8_t  buf[16384];
    uint64_t hash = 14695981039346656037ULL;
    uint64_t off  = 0u;
    while (off < size) {
        size_t chunk = (size - off < sizeof(buf)) ? (size_t)(size - off) : sizeof(buf);
        for (size_t i = 0u; i < chunk; ++i) {
            uint8_t b = (uint8_t)(((off + i) * 131u + 17u) & 0xffu);
            buf[i]    = b;
            hash ^= b;
            hash *= 1099511628211ULL;
        }
        if (fwrite(buf, 1u, chunk, f) != chunk) {
            fclose(f);
            unlink(tp.path);
            tp.path[0] = '\0';
            return tp;
        }
        off += chunk;
    }
    fclose(f);
    if (out_hash)
        *out_hash = hash;
    return tp;
}

static void destroy_scoped_temp_path(ScopedTempPath tp) {
    if (tp.path[0] != '\0')
        unlink(tp.path);
}

#define SCOPED_TEMP_FILE_PATH(var, sz, hash_ptr) \
    SUMMA_TEST_SCOPED_VALUE(ScopedTempPath, var, make_temp_disk_file((sz), (hash_ptr)), destroy_scoped_temp_path)

static void destroy_scoped_req(SummaHttpRequest* r) {
    summa_http_request_free(r);
    free(r);
}

static SummaHttpRequest* alloc_http_req(void) {
    SummaHttpRequest* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_request_init(r);
    return r;
}

typedef SummaHttpRequest* ScopedHttpReq;
#define SCOPED_HTTP_REQ(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpReq, var, alloc_http_req(), destroy_scoped_req)

static void destroy_scoped_resp(SummaHttpResponse* r) {
    summa_http_response_free(r);
    free(r);
}

static SummaHttpResponse* alloc_http_resp(void) {
    SummaHttpResponse* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_response_init(r);
    return r;
}

typedef SummaHttpResponse* ScopedHttpResp;
#define SCOPED_HTTP_RESP(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpResp, var, alloc_http_resp(), destroy_scoped_resp)

typedef int ScopedFd;

static void close_scoped_fd(ScopedFd fd) {
    if (fd >= 0)
        close(fd);
}

#define SCOPED_FD(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedFd, var, (init), close_scoped_fd)

/* ── Deterministic Pattern & Checksum Helpers ─────────────────────────────── */

static uint8_t pattern_byte(uint64_t offset) {
    return (uint8_t)((offset * 131u + 17u) & 0xffu);
}

static uint64_t fnv1a_update(uint64_t hash, const void* data, size_t len) {
    const uint8_t* p = data;
    for (size_t i = 0u; i < len; ++i) {
        hash ^= p[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static uint64_t pattern_range_hash(uint64_t start, uint64_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (uint64_t i = 0u; i < len; ++i) {
        h ^= pattern_byte(start + i);
        h *= 1099511628211ULL;
    }
    return h;
}

/* ── TCP Client Helpers ───────────────────────────────────────────────────── */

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

/* Streams an HTTP response from fd, storing headers into hdr_buf and hashing all body bytes
 * without buffering the full body in RAM. */
static bool tcp_recv_headers_and_hash_body(
    int fd, char* hdr_buf, size_t hdr_cap, uint64_t* out_body_len, uint64_t* out_body_hash) {
    size_t   h_used    = 0u;
    bool     in_body   = false;
    uint64_t body_len  = 0u;
    uint64_t body_hash = 14695981039346656037ULL;
    uint8_t  scratch[16384];

    for (;;) {
        ssize_t n = recv(fd, scratch, sizeof(scratch), 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            break;
        if (!in_body) {
            size_t avail = (hdr_cap - 1u > h_used) ? (hdr_cap - 1u - h_used) : 0u;
            size_t take  = ((size_t)n < avail) ? (size_t)n : avail;
            if (take > 0u) {
                memcpy(hdr_buf + h_used, scratch, take);
                h_used += take;
                hdr_buf[h_used] = '\0';
            }
            const char* sep = strstr(hdr_buf, "\r\n\r\n");
            if (sep) {
                size_t hdr_total = (size_t)((sep + 4) - hdr_buf);
                size_t extra     = h_used - hdr_total;
                if (extra > 0u) {
                    body_hash = fnv1a_update(body_hash, hdr_buf + hdr_total, extra);
                    body_len += extra;
                }
                if ((size_t)n > take) {
                    body_hash = fnv1a_update(body_hash, scratch + take, (size_t)n - take);
                    body_len += (size_t)n - take;
                }
                hdr_buf[hdr_total] = '\0';
                in_body            = true;
            }
        } else {
            body_hash = fnv1a_update(body_hash, scratch, (size_t)n);
            body_len += (size_t)n;
        }
    }

    if (out_body_len)
        *out_body_len = body_len;
    if (out_body_hash)
        *out_body_hash = body_hash;
    return in_body;
}

/* ── Test 1: Multi-value headers, add_header, header-only parser, 416/426 ─── */

void test_http_headers_and_header_only_parse(void) {
    SUMMA_TEST_ASSERT_EQ_STR("Range Not Satisfiable", summa_http_status_reason(416));
    SUMMA_TEST_ASSERT_EQ_STR("Upgrade Required", summa_http_status_reason(426));

    static const char RAW[] = "POST /upload?part=1 HTTP/1.1\r\n"
                              "Host: example.com\r\n"
                              "X-Tag: alpha\r\n"
                              "X-Tag: beta\r\n"
                              "x-tag: gamma\r\n"
                              "Content-Length: 99999999\r\n"
                              "\r\n"
                              "partial-prefix";

    SCOPED_HTTP_REQ(req) {
        size_t body_off = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request_headers(RAW, strlen(RAW), 65536u, req, &body_off));
        SUMMA_TEST_ASSERT_EQ_STR("POST", req->method);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_METHOD_POST, req->method_kind);
        SUMMA_TEST_ASSERT_EQ_STR("/upload", req->path);
        SUMMA_TEST_ASSERT_EQ_STR("part=1", req->query);
        SUMMA_TEST_ASSERT_NULL(req->body);
        SUMMA_TEST_ASSERT_EQ(0u, req->body_len);
        SUMMA_TEST_ASSERT_EQ_STR("partial-prefix", RAW + body_off);

        /* Multi-value header inspection */
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_request_header_all(req, "X-TAG", nullptr, 0u));
        const char* vals[2] = {nullptr, nullptr};
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_request_header_all(req, "x-tag", vals, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("alpha", vals[0]);
        SUMMA_TEST_ASSERT_EQ_STR("beta", vals[1]);

        const char* all[4] = {nullptr};
        SUMMA_TEST_ASSERT_EQ(3u, summa_http_request_header_all(req, "X-Tag", all, 4u));
        SUMMA_TEST_ASSERT_EQ_STR("alpha", all[0]);
        SUMMA_TEST_ASSERT_EQ_STR("beta", all[1]);
        SUMMA_TEST_ASSERT_EQ_STR("gamma", all[2]);
        SUMMA_TEST_ASSERT_EQ(0u, summa_http_request_header_all(req, "X-Missing", all, 4u));
    }

    /* Duplicate response headers via summa_http_response_add_header */
    SCOPED_HTTP_RESP(resp) {
        resp->status = 200;
        SUMMA_TEST_ASSERT(summa_http_response_add_header(resp, "Set-Cookie", "a=1; Path=/"));
        SUMMA_TEST_ASSERT(summa_http_response_add_header(resp, "Set-Cookie", "b=2; HttpOnly"));
        SUMMA_TEST_ASSERT(summa_http_response_add_header(resp, "Vary", "Accept-Encoding"));
        SUMMA_TEST_ASSERT(summa_http_response_add_header(resp, "Vary", "Origin"));
        SUMMA_TEST_ASSERT(summa_http_response_set_header(resp, "X-Single", "first"));
        SUMMA_TEST_ASSERT(summa_http_response_set_header(resp, "X-Single", "second"));
        SUMMA_TEST_ASSERT_EQ(5u, resp->header_count);

        char*  wire     = nullptr;
        size_t wire_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_serialize_response(resp, &wire, &wire_len));
        SCOPED_STR(owned_wire, wire) {
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Set-Cookie: a=1; Path=/\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Set-Cookie: b=2; HttpOnly\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Vary: Accept-Encoding\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Vary: Origin\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "X-Single: second\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "X-Single: first\r\n") == nullptr);
        }
    }
}

/* ── Test 2: Multi-MB Streaming Uploads (Fixed + Chunked + Spool + 413) ───── */

typedef struct HashSinkCtx {
    uint64_t hash;
    uint64_t len;
} HashSinkCtx;

static bool hash_sink_cb(const void* data, size_t len, void* ctx) {
    HashSinkCtx* c = ctx;
    c->hash        = fnv1a_update(c->hash, data, len);
    c->len += (uint64_t)len;
    return true;
}

static void stream_upload_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;

    size_t max_bytes = 16u * 1024u * 1024u;
    if (strcmp(conn->req->path, "/upload-limit") == 0)
        max_bytes = 64u * 1024u;

    if (strcmp(conn->req->path, "/upload-spool") == 0) {
        SummaHttpBodyReader r;
        summa_http_body_reader_init(&r, conn, max_bytes);
        FILE*  tmp     = nullptr;
        size_t tmp_len = 0u;
        int    err     = 0;
        if (!summa_http_body_spool_temp_file(&r, max_bytes, &tmp, &tmp_len, &err)) {
            resp->status = err ? err : 400;
            summa_http_response_set_body_cstr(resp, summa_http_status_reason(resp->status));
            return;
        }
        SCOPED_FILE(scoped_tmp, tmp) {
            uint64_t hash = 14695981039346656037ULL;
            uint8_t  buf[16384];
            size_t   read_back = 0u;
            for (;;) {
                size_t n = fread(buf, 1u, sizeof(buf), scoped_tmp);
                if (n == 0u)
                    break;
                hash = fnv1a_update(hash, buf, n);
                read_back += n;
            }

            char body[128];
            snprintf(body, sizeof(body), "len=%zu read=%zu hash=%016" PRIx64, tmp_len, read_back, hash);
            resp->status = 200;
            summa_http_response_set_body_cstr(resp, body);
        }
        return;
    }

    SummaHttpBodyReader r;
    summa_http_body_reader_init(&r, conn, max_bytes);
    HashSinkCtx ctx     = {.hash = 14695981039346656037ULL, .len = 0u};
    size_t      written = 0u;
    int         err     = 0;
    if (!summa_http_body_pipe_to_callback(&r, hash_sink_cb, &ctx, &written, &err)) {
        resp->status = err ? err : 400;
        summa_http_response_set_body_cstr(resp, summa_http_status_reason(resp->status));
        return;
    }

    char body[128];
    snprintf(body, sizeof(body), "len=%" PRIu64 " written=%zu hash=%016" PRIx64, ctx.len, written, ctx.hash);
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, body);
}

void test_http_stream_multi_mb_uploads(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.stream_handler        = stream_upload_handler;

    const uint64_t UPLOAD_SIZE = 4u * 1024u * 1024u + 12345u;
    const uint64_t EXP_HASH    = pattern_range_hash(0u, UPLOAD_SIZE);

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        /* 1. 4+ MiB fixed Content-Length upload piped to callback */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            char hdr[256];
            int  hlen = snprintf(hdr,
                                 sizeof(hdr),
                                 "POST /upload HTTP/1.1\r\n"
                                 "Host: localhost\r\n"
                                 "Content-Length: %" PRIu64 "\r\n\r\n",
                                 UPLOAD_SIZE);
            SUMMA_TEST_ASSERT(tcp_send_all(fd, hdr, (size_t)hlen));

            uint8_t  buf[16384];
            uint64_t off = 0u;
            while (off < UPLOAD_SIZE) {
                size_t chunk = (UPLOAD_SIZE - off < sizeof(buf)) ? (size_t)(UPLOAD_SIZE - off) : sizeof(buf);
                for (size_t i = 0u; i < chunk; ++i)
                    buf[i] = pattern_byte(off + i);
                SUMMA_TEST_ASSERT(tcp_send_all(fd, buf, chunk));
                off += chunk;
            }

            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            char expected[128];
            snprintf(expected,
                     sizeof(expected),
                     "len=%" PRIu64 " written=%" PRIu64 " hash=%016" PRIx64,
                     UPLOAD_SIZE,
                     UPLOAD_SIZE,
                     EXP_HASH);
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, expected) != nullptr);
        }

        /* 2. 4+ MiB fixed Content-Length upload spooled to tmpfile() */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            char hdr[256];
            int  hlen = snprintf(hdr,
                                 sizeof(hdr),
                                 "PUT /upload-spool HTTP/1.1\r\n"
                                 "Host: localhost\r\n"
                                 "Content-Length: %" PRIu64 "\r\n\r\n",
                                 UPLOAD_SIZE);
            SUMMA_TEST_ASSERT(tcp_send_all(fd, hdr, (size_t)hlen));

            uint8_t  buf[16384];
            uint64_t off = 0u;
            while (off < UPLOAD_SIZE) {
                size_t chunk = (UPLOAD_SIZE - off < sizeof(buf)) ? (size_t)(UPLOAD_SIZE - off) : sizeof(buf);
                for (size_t i = 0u; i < chunk; ++i)
                    buf[i] = pattern_byte(off + i);
                SUMMA_TEST_ASSERT(tcp_send_all(fd, buf, chunk));
                off += chunk;
            }

            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            char expected[128];
            snprintf(expected,
                     sizeof(expected),
                     "len=%" PRIu64 " read=%" PRIu64 " hash=%016" PRIx64,
                     UPLOAD_SIZE,
                     UPLOAD_SIZE,
                     EXP_HASH);
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, expected) != nullptr);
        }

        /* 3. 4+ MiB Transfer-Encoding: chunked upload with varied chunks + chunk ext + trailer */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char CHDR[] = "POST /upload HTTP/1.1\r\n"
                                       "Host: localhost\r\n"
                                       "Transfer-Encoding: chunked\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, CHDR, sizeof(CHDR) - 1u));

            uint8_t  buf[32768];
            uint64_t off      = 0u;
            size_t   sizes[4] = {137u, 4093u, 16384u, 32768u};
            size_t   si       = 0u;
            while (off < UPLOAD_SIZE) {
                size_t want  = sizes[si++ % 4u];
                size_t chunk = (UPLOAD_SIZE - off < want) ? (size_t)(UPLOAD_SIZE - off) : want;
                for (size_t i = 0u; i < chunk; ++i)
                    buf[i] = pattern_byte(off + i);
                char ch[64];
                int  clen = snprintf(ch, sizeof(ch), "%zx;ext=1\r\n", chunk);
                SUMMA_TEST_ASSERT(tcp_send_all(fd, ch, (size_t)clen));
                SUMMA_TEST_ASSERT(tcp_send_all(fd, buf, chunk));
                SUMMA_TEST_ASSERT(tcp_send_all(fd, "\r\n", 2u));
                off += chunk;
            }
            static const char END_CH[] = "0\r\nX-Trailer: done\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, END_CH, sizeof(END_CH) - 1u));

            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            char expected[128];
            snprintf(expected,
                     sizeof(expected),
                     "len=%" PRIu64 " written=%" PRIu64 " hash=%016" PRIx64,
                     UPLOAD_SIZE,
                     UPLOAD_SIZE,
                     EXP_HASH);
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, expected) != nullptr);
        }

        /* 4. Chunked upload exceeding max_bytes -> 413 */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char CHDR[] = "POST /upload-limit HTTP/1.1\r\n"
                                       "Host: localhost\r\n"
                                       "Transfer-Encoding: chunked\r\n\r\n"
                                       "10001\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, CHDR, sizeof(CHDR) - 1u));
            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 413 Content Too Large") != nullptr);
        }

        summa_http_server_stop(srv);
    }
}

/* ── Test 3: Multi-MB File Download Streaming (200, 206, 416, HEAD, Writer) ─ */

typedef struct FileSrvCtx {
    const char* file_path;
    uint64_t    file_size;
} FileSrvCtx;

typedef struct GenCtx {
    uint64_t total;
    uint64_t pos;
} GenCtx;

static ssize_t pattern_source_cb(void* dst, size_t cap, void* ctx) {
    GenCtx* g = ctx;
    if (g->pos >= g->total)
        return 0;
    size_t   want = (g->total - g->pos < cap) ? (size_t)(g->total - g->pos) : cap;
    uint8_t* p    = dst;
    for (size_t i = 0u; i < want; ++i)
        p[i] = pattern_byte(g->pos + i);
    g->pos += want;
    return (ssize_t)want;
}

static void stream_download_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    const FileSrvCtx* fctx = userdata;

    if (strcmp(conn->req->path, "/chunked-gen") == 0) {
        SummaHttpBodyWriter w;
        summa_http_body_writer_init(&w, conn);
        char            ct_k[]  = "Content-Type";
        char            ct_v[]  = "application/octet-stream";
        SummaHttpHeader hdrs[1] = {{.name = ct_k, .value = ct_v}};
        GenCtx          g       = {.total = 256u * 1024u + 777u, .pos = 0u};
        (void)summa_http_body_writer_stream_callback(&w, 200, hdrs, 1u, false, 0u, pattern_source_cb, &g);
        return;
    }

    if (strcmp(conn->req->path, "/chunked-manual") == 0) {
        SummaHttpBodyWriter w;
        summa_http_body_writer_init(&w, conn);
        char            ct_k[]  = "Content-Type";
        char            ct_v[]  = "text/plain";
        SummaHttpHeader hdrs[1] = {{.name = ct_k, .value = ct_v}};
        if (summa_http_body_writer_begin_response(&w, 200, hdrs, 1u, false, 0u)) {
            (void)summa_http_body_writer_write_chunk(&w, "hello ", 6u);
            (void)summa_http_body_writer_write_chunk(&w, "", 0u); /* no-op */
            (void)summa_http_body_writer_write_chunk(&w, "stream", 6u);
            (void)summa_http_body_writer_end_response(&w);
        }
        return;
    }

    SCOPED_FILE(f, fopen(fctx->file_path, "rb")) {
        if (!f) {
            resp->status = 500;
            summa_http_response_set_body_cstr(resp, "failed opening fixture\n");
        } else {
            char            xk[]     = "X-File-Mode";
            char            xv[]     = "streamed";
            SummaHttpHeader extra[1] = {{.name = xk, .value = xv}};
            (void)summa_http_stream_send_file(conn, f, fctx->file_size, "application/octet-stream", extra, 1u);
        }
    }
}

void test_http_stream_file_downloads_and_ranges(void) {
    const uint64_t FILE_SIZE = 4u * 1024u * 1024u + 54321u;
    uint64_t       file_hash = 0u;

    SCOPED_TEMP_FILE_PATH(tmp_file, FILE_SIZE, &file_hash) {
        SUMMA_TEST_ASSERT(tmp_file.path[0] != '\0');
        SUMMA_TEST_ASSERT_EQ(pattern_range_hash(0u, FILE_SIZE), file_hash);

        FileSrvCtx            fctx = {.file_path = tmp_file.path, .file_size = FILE_SIZE};
        SummaHttpServerConfig cfg  = summa_http_server_config_default();
        cfg.port                   = 0u;
        cfg.thread_count           = 2u;
        cfg.stream_handler         = stream_download_handler;
        cfg.handler_userdata       = &fctx;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);

            /* 1. Full 4+ MiB file download */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /file HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "Accept-Ranges: bytes\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "Content-Type: application/octet-stream\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "X-File-Mode: streamed\r\n") != nullptr);
                SUMMA_TEST_ASSERT_EQ(FILE_SIZE, blen);
                SUMMA_TEST_ASSERT_EQ(file_hash, bhash);
            }

            /* 2. Explicit Range: bytes=1000000-2048575 (1 MiB slice) */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] =
                    "GET /file HTTP/1.1\r\nHost: localhost\r\nRange: bytes=1000000-2048575\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 206 Partial Content\r\n") != nullptr);
                char exp_cr[128];
                snprintf(exp_cr, sizeof(exp_cr), "Content-Range: bytes 1000000-2048575/%" PRIu64 "\r\n", FILE_SIZE);
                SUMMA_TEST_ASSERT(strstr(hdrs, exp_cr) != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "Accept-Ranges: bytes\r\n") != nullptr);
                SUMMA_TEST_ASSERT_EQ(1048576ULL, blen);
                SUMMA_TEST_ASSERT_EQ(pattern_range_hash(1000000u, 1048576u), bhash);
            }

            /* 3. Suffix Range: bytes=-4096 */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /file HTTP/1.1\r\nHost: localhost\r\nRange: bytes=-4096\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 206 Partial Content\r\n") != nullptr);
                char exp_cr[128];
                snprintf(exp_cr,
                         sizeof(exp_cr),
                         "Content-Range: bytes %" PRIu64 "-%" PRIu64 "/%" PRIu64 "\r\n",
                         FILE_SIZE - 4096u,
                         FILE_SIZE - 1u,
                         FILE_SIZE);
                SUMMA_TEST_ASSERT(strstr(hdrs, exp_cr) != nullptr);
                SUMMA_TEST_ASSERT_EQ(4096ULL, blen);
                SUMMA_TEST_ASSERT_EQ(pattern_range_hash(FILE_SIZE - 4096u, 4096u), bhash);
            }

            /* 4. Open-ended Range: bytes=<FILE_SIZE-1024>- */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                char req[256];
                int  rlen = snprintf(req,
                                     sizeof(req),
                                     "GET /file HTTP/1.1\r\nHost: localhost\r\nRange: bytes=%" PRIu64 "-\r\n\r\n",
                                     FILE_SIZE - 1024u);
                SUMMA_TEST_ASSERT(tcp_send_all(fd, req, (size_t)rlen));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 206 Partial Content\r\n") != nullptr);
                SUMMA_TEST_ASSERT_EQ(1024ULL, blen);
                SUMMA_TEST_ASSERT_EQ(pattern_range_hash(FILE_SIZE - 1024u, 1024u), bhash);
            }

            /* 5. Invalid / unsatisfiable ranges -> 416 Range Not Satisfiable */
            static const char* const BAD_RANGES[] = {
                "bytes=99999999-",
                "bytes=500-200",
                "bytes=-0",
                "bytes=abc",
                "items=0-10",
            };
            for (size_t i = 0u; i < sizeof(BAD_RANGES) / sizeof(BAD_RANGES[0]); ++i) {
                SCOPED_FD(fd, tcp_connect_loopback(port)) {
                    SUMMA_TEST_ASSERT(fd >= 0);
                    char req[256];
                    int  rlen = snprintf(
                        req, sizeof(req), "GET /file HTTP/1.1\r\nHost: localhost\r\nRange: %s\r\n\r\n", BAD_RANGES[i]);
                    SUMMA_TEST_ASSERT(tcp_send_all(fd, req, (size_t)rlen));
                    char     hdrs[2048] = {0};
                    uint64_t blen       = 0u;
                    uint64_t bhash      = 0u;
                    SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                    SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 416 Range Not Satisfiable\r\n") != nullptr);
                    char exp_cr[128];
                    snprintf(exp_cr, sizeof(exp_cr), "Content-Range: bytes */%" PRIu64 "\r\n", FILE_SIZE);
                    SUMMA_TEST_ASSERT(strstr(hdrs, exp_cr) != nullptr);
                    SUMMA_TEST_ASSERT_EQ(0ULL, blen);
                }
            }

            /* 6. HEAD request -> headers + Content-Length, 0 body bytes */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "HEAD /file HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
                char exp_cl[64];
                snprintf(exp_cl, sizeof(exp_cl), "Content-Length: %" PRIu64 "\r\n", FILE_SIZE);
                SUMMA_TEST_ASSERT(strstr(hdrs, exp_cl) != nullptr);
                SUMMA_TEST_ASSERT_EQ(0ULL, blen);
            }

            /* 7. Manual chunked writer */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /chunked-manual HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char   resp[1024];
                size_t got = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp, "Transfer-Encoding: chunked\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp, "\r\n\r\n6\r\nhello \r\n6\r\nstream\r\n0\r\n\r\n") != nullptr);
            }

            /* 8. Callback generator chunked writer */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /chunked-gen HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t raw_blen   = 0u;
                uint64_t raw_hash   = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &raw_blen, &raw_hash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "Transfer-Encoding: chunked\r\n") != nullptr);
                SUMMA_TEST_ASSERT(raw_blen > 256u * 1024u + 777u);
            }

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 4: Expect: 100-continue Early Rejection & Accepted Streaming ────── */

static void expect_100_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;

    const char* ct = summa_http_request_header(conn->req, "content-type");
    if (!ct || strcmp(ct, "application/octet-stream") != 0) {
        resp->status = 415;
        summa_http_response_set_body_cstr(resp, "Unsupported Media Type\n");
        return;
    }

    const char* cl = summa_http_request_header(conn->req, "content-length");
    if (cl && strtoull(cl, nullptr, 10) > 4u * 1024u * 1024u) {
        resp->status = 413;
        summa_http_response_set_body_cstr(resp, "Too Large Before Continue\n");
        return;
    }

    /* Accepted: SummaHttpBodyReader sends 100 Continue automatically on first read! */
    SummaHttpBodyReader r;
    summa_http_body_reader_init(&r, conn, 4u * 1024u * 1024u);
    HashSinkCtx ctx     = {.hash = 14695981039346656037ULL, .len = 0u};
    size_t      written = 0u;
    int         err     = 0;
    if (!summa_http_body_pipe_to_callback(&r, hash_sink_cb, &ctx, &written, &err)) {
        resp->status = err ? err : 400;
        summa_http_response_set_body_cstr(resp, summa_http_status_reason(resp->status));
        return;
    }
    char out[128];
    snprintf(out, sizeof(out), "ok len=%" PRIu64 " hash=%016" PRIx64, ctx.len, ctx.hash);
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, out);
}

void test_http_stream_expect_100_continue(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.stream_handler        = expect_100_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        /* 1. Early 415 rejection WITHOUT 100 Continue */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char HDR[] = "POST /upload HTTP/1.1\r\n"
                                      "Host: localhost\r\n"
                                      "Content-Type: text/xml\r\n"
                                      "Expect: 100-continue\r\n"
                                      "Content-Length: 1000000\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, HDR, sizeof(HDR) - 1u));
            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "100 Continue") == nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 415 Unsupported Media Type") != nullptr);
        }

        /* 2. Early 413 rejection WITHOUT 100 Continue */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char HDR[] = "POST /upload HTTP/1.1\r\n"
                                      "Host: localhost\r\n"
                                      "Content-Type: application/octet-stream\r\n"
                                      "Expect: 100-continue\r\n"
                                      "Content-Length: 99999999\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, HDR, sizeof(HDR) - 1u));
            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "100 Continue") == nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 413 Content Too Large") != nullptr);
        }

        /* 3. Accepted Expect: 100-continue followed by 1 MiB streaming upload */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            const uint64_t SZ = 1024u * 1024u;
            char           hdr[256];
            int            hlen = snprintf(hdr,
                                           sizeof(hdr),
                                           "POST /upload HTTP/1.1\r\n"
                                           "Host: localhost\r\n"
                                           "Content-Type: application/octet-stream\r\n"
                                           "Expect: 100-continue\r\n"
                                           "Content-Length: %" PRIu64 "\r\n\r\n",
                                           SZ);
            SUMMA_TEST_ASSERT(tcp_send_all(fd, hdr, (size_t)hlen));

            /* Wait for 100 Continue before sending body */
            char   interim[256] = {0};
            size_t i_used       = 0u;
            while (i_used + 1u < sizeof(interim)) {
                ssize_t n = recv(fd, interim + i_used, sizeof(interim) - 1u - i_used, 0);
                if (n <= 0)
                    break;
                i_used += (size_t)n;
                interim[i_used] = '\0';
                if (strstr(interim, "\r\n\r\n") != nullptr)
                    break;
            }
            SUMMA_TEST_ASSERT(strstr(interim, "HTTP/1.1 100 Continue\r\n\r\n") != nullptr);

            uint8_t  buf[16384];
            uint64_t off = 0u;
            while (off < SZ) {
                size_t chunk = (SZ - off < sizeof(buf)) ? (size_t)(SZ - off) : sizeof(buf);
                for (size_t i = 0u; i < chunk; ++i)
                    buf[i] = pattern_byte(off + i);
                SUMMA_TEST_ASSERT(tcp_send_all(fd, buf, chunk));
                off += chunk;
            }

            char   final_resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, final_resp, sizeof(final_resp), &got));
            char exp[128];
            snprintf(exp, sizeof(exp), "ok len=%" PRIu64 " hash=%016" PRIx64, SZ, pattern_range_hash(0u, SZ));
            SUMMA_TEST_ASSERT(strstr(final_resp, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(final_resp, exp) != nullptr);
        }

        summa_http_server_stop(srv);
    }
}

/* ── Test 5: Truncated Client EOF & Timeout Handling ──────────────────────── */

static void truncated_and_timeout_handler(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    atomic_int* last_err = userdata;

    SummaHttpBodyReader r;
    summa_http_body_reader_init(&r, conn, 1024u * 1024u);
    HashSinkCtx ctx     = {.hash = 14695981039346656037ULL, .len = 0u};
    size_t      written = 0u;
    int         err     = 0;
    if (!summa_http_body_pipe_to_callback(&r, hash_sink_cb, &ctx, &written, &err)) {
        if (last_err)
            atomic_store(last_err, err);
        resp->status = err ? err : 400;
        summa_http_response_set_body_cstr(resp, summa_http_status_reason(resp->status));
        return;
    }
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, "ok");
}

void test_http_stream_truncated_eof_and_timeout(void) {
    atomic_int            last_err = 0;
    SummaHttpServerConfig cfg      = summa_http_server_config_default();
    cfg.port                       = 0u;
    cfg.thread_count               = 2u;
    cfg.read_timeout_ms            = 250;
    cfg.stream_handler             = truncated_and_timeout_handler;
    cfg.handler_userdata           = &last_err;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        /* 1. Truncated Content-Length (client shuts down write half early) -> 400 */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "POST /trunc HTTP/1.1\r\nHost: localhost\r\nContent-Length: 10000\r\n\r\nshort";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            shutdown(fd, SHUT_WR);

            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 400 Bad Request") != nullptr);
            SUMMA_TEST_ASSERT_EQ_INT(400, atomic_load(&last_err));
        }

        /* 2. Truncated chunked body -> 400 */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] =
                "POST /trunc HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n20\r\npartial";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            shutdown(fd, SHUT_WR);

            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 400 Bad Request") != nullptr);
            SUMMA_TEST_ASSERT_EQ_INT(400, atomic_load(&last_err));
        }

        /* 3. Stalled client mid-body -> 408 Request Timeout */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "POST /stall HTTP/1.1\r\nHost: localhost\r\nContent-Length: 500\r\n\r\nhi";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));

            char   resp[1024];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 408 Request Timeout") != nullptr);
            SUMMA_TEST_ASSERT_EQ_INT(408, atomic_load(&last_err));
        }

        summa_http_server_stop(srv);
    }
}

/* ── Test 6: Connection Hijack Handoff ────────────────────────────────────── */

static void
hijack_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;

    const char* upg = summa_http_request_header(conn->req, "upgrade");
    if (upg && strcmp(upg, "echo-proto") == 0) {
        int fd = summa_http_conn_hijack(conn);
        if (fd < 0)
            return;
        static const char SW[] = "HTTP/1.1 101 Switching Protocols\r\n"
                                 "Upgrade: echo-proto\r\n"
                                 "Connection: Upgrade\r\n\r\n";
        (void)tcp_send_all(fd, SW, sizeof(SW) - 1u);

        char    buf[64] = {0};
        ssize_t n       = recv(fd, buf, sizeof(buf) - 1u, 0);
        if (n > 0) {
            char reply[96];
            int  rlen = snprintf(reply, sizeof(reply), "HIJACK-ECHO:%.*s", (int)n, buf);
            if (rlen > 0)
                (void)tcp_send_all(fd, reply, (size_t)rlen);
        }
        close(fd);
        return;
    }

    resp->status = 200;
    summa_http_response_set_body_cstr(resp, "normal-ok");
}

void test_http_conn_hijack_handoff(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.stream_handler        = hijack_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        /* 1. Hijacked protocol upgrade + raw bidirectional exchange */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "GET /ws HTTP/1.1\r\n"
                                      "Host: localhost\r\n"
                                      "Connection: Upgrade\r\n"
                                      "Upgrade: echo-proto\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));

            char   hdr[256] = {0};
            size_t h_used   = 0u;
            while (h_used + 1u < sizeof(hdr)) {
                ssize_t n = recv(fd, hdr + h_used, sizeof(hdr) - 1u - h_used, 0);
                if (n <= 0)
                    break;
                h_used += (size_t)n;
                hdr[h_used] = '\0';
                if (strstr(hdr, "\r\n\r\n") != nullptr)
                    break;
            }
            SUMMA_TEST_ASSERT(strstr(hdr, "HTTP/1.1 101 Switching Protocols") != nullptr);
            SUMMA_TEST_ASSERT(tcp_send_all(fd, "ping!", 5u));

            char   echo[128] = {0};
            size_t got       = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, echo, sizeof(echo), &got));
            SUMMA_TEST_ASSERT_EQ_STR("HIJACK-ECHO:ping!", echo);
        }

        /* 2. Normal request still succeeds after hijack */
        SCOPED_FD(fd, tcp_connect_loopback(port)) {
            SUMMA_TEST_ASSERT(fd >= 0);
            static const char REQ[] = "GET /normal HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
            char   resp[512];
            size_t got = 0u;
            SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
            SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "normal-ok") != nullptr);
        }

        summa_http_server_stop(srv);
    }
}

/* ── Test 7: Scheme Extension Registry + Scheme Streaming File Responses ──── */

static SummaSchemeError test_ext_native_badge([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("test-ext-badge - expects 1 string");
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "ext[%s]", args->value[0].value.string.value->value);
    *out = summa_make_scheme_string(buf);
    return summa_success();
}

static bool register_test_scheme_ext(SummaSchemeEnvironment env) {
    SummaSchemeError err =
        summa_scheme_environment_define_native(env, "test-ext-badge", test_ext_native_badge, nullptr);
    return !err.had;
}

void test_http_scheme_extensions_and_file_streaming(void) {
    /* Deduplicating extension registration */
    SUMMA_TEST_ASSERT(!summa_http_scheme_register_extension(nullptr));
    SUMMA_TEST_ASSERT(summa_http_scheme_register_extension(register_test_scheme_ext));
    SUMMA_TEST_ASSERT(summa_http_scheme_register_extension(register_test_scheme_ext));

    const uint64_t FILE_SIZE = 512u * 1024u + 321u;
    uint64_t       file_hash = 0u;

    SCOPED_TEMP_FILE_PATH(tmp_file, FILE_SIZE, &file_hash) {
        SUMMA_TEST_ASSERT(tmp_file.path[0] != '\0');

        SCOPED_SCM_ENV(env) {
            SUMMA_TEST_ASSERT_NOT_NULL(env);
            SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
            SUMMA_TEST_ASSERT(summa_http_stream_scheme_register(env));

            /* Verify helper procedures & file descriptor construction in Scheme */
            char check_expr[1024];
            snprintf(check_expr,
                     sizeof(check_expr),
                     "(let* ((p \"%s\")\n"
                     "       (r (http-response-file p '((content-type . \"application/octet-stream\")\n"
                     "                                  (headers . ((\"X-Stream\" . \"yes\")))))))\n"
                     "  (and (http-file-exists? p)\n"
                     "       (= (http-file-size p) %" PRIu64 ")\n"
                     "       (not (http-file-exists? \"/tmp/definitely_missing_summa_file_99999.bin\"))\n"
                     "       (not (http-file-size \"/tmp/definitely_missing_summa_file_99999.bin\"))\n"
                     "       (string=? (http-guess-content-type \"index.html\") \"text/html; charset=utf-8\")\n"
                     "       (string=? (http-guess-content-type \"data.bin\") \"application/octet-stream\")\n"
                     "       (http-response-file? r)\n"
                     "       (string=? (http-response-file-path r) p)\n"
                     "       (string=? (http-response-file-content-type r) \"application/octet-stream\")\n"
                     "       (string=? (test-ext-badge \"ok\") \"ext[ok]\")))\n",
                     tmp_file.path,
                     FILE_SIZE);

            SummaSchemeValue chk = summa_make_scheme_unspecified();
            SummaSchemeError err = summa_scheme_eval_cstr(env, check_expr, &chk);
            if (err.had)
                printf("scheme check err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(chk.type == SummaSchemeBooleanType && chk.value.boolean.value);
            summa_scheme_value_free(&chk);

            /* Launch live Scheme server using both test-ext-badge (worker VM propagation) and http-response-file */
            char prog[2048];
            snprintf(prog,
                     sizeof(prog),
                     "(define asset-path \"%s\")\n"
                     "(define srv\n"
                     "  (make-web-server\n"
                     "    `((hostname . \"127.0.0.1\")\n"
                     "      (port . 0)\n"
                     "      (thread-count . 2)\n"
                     "      (handler . ,(lambda (req)\n"
                     "                    (cond\n"
                     "                      ((string=? (http-request-path req) \"/asset\")\n"
                     "                       (http-response-file asset-path\n"
                     "                         '((content-type . \"application/octet-stream\")\n"
                     "                           (headers . ((\"X-Stream-Scm\" . \"yes\"))))))\n"
                     "                      ((string=? (http-request-path req) \"/missing\")\n"
                     "                       (http-response-file \"/tmp/summa_no_such_asset_404.bin\"))\n"
                     "                      ((string=? (http-request-path req) \"/ext\")\n"
                     "                       (http-response 200 '((\"Content-Type\" . \"text/plain\"))\n"
                     "                                      (test-ext-badge (http-request-body req))))\n"
                     "                      (else (http-response 404 '() \"nope\"))))))))\n"
                     "(web-server-start! srv)\n"
                     "(web-server-port srv)\n",
                     tmp_file.path);

            SummaSchemeValue port_val = summa_make_scheme_unspecified();
            err                       = summa_scheme_eval_cstr(env, prog, &port_val);
            if (err.had)
                printf("scheme srv err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(port_val.type == SummaSchemeIntegerType && port_val.value.integer.value > 0);
            uint16_t port = (uint16_t)port_val.value.integer.value;
            summa_scheme_value_free(&port_val);

            /* 1. Full streamed file from Scheme handler */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /asset HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "X-Stream-Scm: yes\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(hdrs, "Accept-Ranges: bytes\r\n") != nullptr);
                SUMMA_TEST_ASSERT_EQ(FILE_SIZE, blen);
                SUMMA_TEST_ASSERT_EQ(file_hash, bhash);
            }

            /* 2. Range GET on Scheme-served file */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /asset HTTP/1.1\r\nHost: localhost\r\nRange: bytes=1000-2023\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 206 Partial Content\r\n") != nullptr);
                SUMMA_TEST_ASSERT_EQ(1024ULL, blen);
                SUMMA_TEST_ASSERT_EQ(pattern_range_hash(1000u, 1024u), bhash);
            }

            /* 3. HEAD on Scheme-served file */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "HEAD /asset HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char     hdrs[2048] = {0};
                uint64_t blen       = 0u;
                uint64_t bhash      = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_headers_and_hash_body(fd, hdrs, sizeof(hdrs), &blen, &bhash));
                SUMMA_TEST_ASSERT(strstr(hdrs, "HTTP/1.1 200 OK\r\n") != nullptr);
                SUMMA_TEST_ASSERT_EQ(0ULL, blen);
            }

            /* 4. Missing file -> 404 */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "GET /missing HTTP/1.1\r\nHost: localhost\r\n\r\n";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char   resp[1024];
                size_t got = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 404 Not Found") != nullptr);
            }

            /* 5. Extension propagation into worker VM + POST body reading */
            SCOPED_FD(fd, tcp_connect_loopback(port)) {
                SUMMA_TEST_ASSERT(fd >= 0);
                static const char REQ[] = "POST /ext HTTP/1.1\r\nHost: localhost\r\nContent-Length: 6\r\n\r\nworker";
                SUMMA_TEST_ASSERT(tcp_send_all(fd, REQ, sizeof(REQ) - 1u));
                char   resp[1024];
                size_t got = 0u;
                SUMMA_TEST_ASSERT(tcp_recv_all_small(fd, resp, sizeof(resp), &got));
                SUMMA_TEST_ASSERT(strstr(resp, "HTTP/1.1 200 OK") != nullptr);
                SUMMA_TEST_ASSERT(strstr(resp, "ext[worker]") != nullptr);
            }

            SummaSchemeValue stop_v = summa_make_scheme_unspecified();
            err = summa_scheme_eval_cstr(env, "(begin (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
            SUMMA_TEST_ASSERT(!err.had);
            summa_scheme_value_free(&stop_v);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_stream", argc, argv);
    SUMMA_TEST_RUN(test_http_headers_and_header_only_parse);
    SUMMA_TEST_RUN(test_http_stream_multi_mb_uploads);
    SUMMA_TEST_RUN(test_http_stream_file_downloads_and_ranges);
    SUMMA_TEST_RUN(test_http_stream_expect_100_continue);
    SUMMA_TEST_RUN(test_http_stream_truncated_eof_and_timeout);
    SUMMA_TEST_RUN(test_http_conn_hijack_handoff);
    SUMMA_TEST_RUN(test_http_scheme_extensions_and_file_streaming);
    return summa_test_end();
}
