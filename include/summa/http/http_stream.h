#ifndef SUMMA_HTTP_STREAM_H
#define SUMMA_HTTP_STREAM_H

/*
 * summa/http/http_stream.h — streaming HTTP/1.1 request body reader, chunked/fixed response
 *                            writer, Range/HEAD file streamer, and optional Scheme bindings.
 * Zero external dependencies. C23 + POSIX.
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
#include <stdio.h>
#include <summa/http/http.h>
#include <sys/types.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaHttpBodyMode {
    SUMMA_HTTP_BODY_NONE = 0,
    SUMMA_HTTP_BODY_FIXED,
    SUMMA_HTTP_BODY_CHUNKED,
} SummaHttpBodyMode;

typedef enum SummaHttpChunkState {
    SUMMA_HTTP_CHUNK_SIZE = 0,
    SUMMA_HTTP_CHUNK_DATA,
    SUMMA_HTTP_CHUNK_DATA_CRLF,
    SUMMA_HTTP_CHUNK_TRAILERS,
    SUMMA_HTTP_CHUNK_DONE,
} SummaHttpChunkState;

typedef struct SummaHttpBodyReader {
    SummaHttpConn*      conn;
    SummaHttpBodyMode   mode;
    SummaHttpChunkState chunk_state;
    size_t              max_bytes;
    size_t              remaining;
    size_t              total_read;
    int                 err_status;
    bool                started;
    bool                eof;
    uint8_t             raw_buf[4096];
    size_t              raw_pos;
    size_t              raw_len;
} SummaHttpBodyReader;

/* Sink callback invoked for each chunk of request body bytes. Return false to abort. */
typedef bool (*SummaHttpBodySinkFn)(const void* data, size_t len, void* ctx);

/* Source callback generating response body bytes into dst[0..cap).
 * Return > 0 for bytes produced, 0 for clean EOF, < 0 for error. */
typedef ssize_t (*SummaHttpBodySourceFn)(void* dst, size_t cap, void* ctx);

typedef struct SummaHttpBodyWriter {
    SummaHttpConn* conn;
    bool           headers_sent;
    bool           chunked;
    bool           omit_body;
    bool           finished;
    bool           failed;
    uint64_t       expected_len;
    uint64_t       bytes_written;
} SummaHttpBodyWriter;

typedef enum SummaHttpStreamRangeStatus {
    SUMMA_HTTP_STREAM_RANGE_NONE = 0,
    SUMMA_HTTP_STREAM_RANGE_OK,
    SUMMA_HTTP_STREAM_RANGE_INVALID,
} SummaHttpStreamRangeStatus;

/* ── API ──────────────────────────────────────────────────────────────────── */

bool    summa_http_body_reader_init(SummaHttpBodyReader* r, SummaHttpConn* conn, size_t max_bytes);
ssize_t summa_http_body_read_chunk(SummaHttpBodyReader* r, void* dst, size_t cap, int* out_err_status);
bool    summa_http_body_pipe_to_callback(
    SummaHttpBodyReader* r, SummaHttpBodySinkFn cb, void* ctx, size_t* out_written, int* out_err_status);
bool summa_http_body_pipe_to_file(SummaHttpBodyReader* r, FILE* f, size_t* out_written, int* out_err_status);
bool summa_http_body_spool_temp_file(
    SummaHttpBodyReader* r, size_t max_bytes, FILE** out_tmp, size_t* out_len, int* out_err_status);

void summa_http_body_writer_init(SummaHttpBodyWriter* w, SummaHttpConn* conn);
bool summa_http_body_writer_begin_response(SummaHttpBodyWriter*   w,
                                           int                    status,
                                           const SummaHttpHeader* headers,
                                           size_t                 header_count,
                                           bool                   known_length,
                                           uint64_t               content_length);
bool summa_http_body_writer_write_chunk(SummaHttpBodyWriter* w, const void* data, size_t len);
bool summa_http_body_writer_end_response(SummaHttpBodyWriter* w);
bool summa_http_body_writer_stream_callback(SummaHttpBodyWriter*   w,
                                            int                    status,
                                            const SummaHttpHeader* headers,
                                            size_t                 header_count,
                                            bool                   known_length,
                                            uint64_t               content_length,
                                            SummaHttpBodySourceFn  src,
                                            void*                  ctx);

SummaHttpStreamRangeStatus
summa_http_stream_parse_range(const char* range_hdr, uint64_t file_size, uint64_t* out_start, uint64_t* out_end);

bool summa_http_stream_send_file(SummaHttpConn*         conn,
                                 FILE*                  f,
                                 uint64_t               file_size,
                                 const char*            content_type,
                                 const SummaHttpHeader* extra_headers,
                                 size_t                 extra_count);

#ifdef SUMMA_HTTP_SCHEME_H
bool summa_http_stream_scheme_register(SummaSchemeEnvironment env);
#endif

#endif /* SUMMA_HTTP_STREAM_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_STREAM_IMPLEMENTATION
#ifndef SUMMA_HTTP_STREAM_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_STREAM_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static bool summa_http_stream_eq_ci(const char* a, const char* b) {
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

static bool summa_http_stream_contains_ci(const char* hay, const char* needle) {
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

static bool summa_http_stream_send_all(int fd, const void* data, size_t len) {
    const char* p    = data;
    size_t      sent = 0u;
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

static void summa_http_stream_append_sanitized(char* dst, size_t* io_w, const char* s) {
    for (size_t i = 0u; s && s[i] != '\0'; ++i) {
        char c         = s[i];
        dst[(*io_w)++] = (c == '\r' || c == '\n') ? ' ' : c;
    }
}

/* Waits for socket readability respecting conn->read_timeout_ms and conn->stop_requested,
 * then performs a single recv into dst[0..cap). Returns >0 on bytes read, -1 on error/EOF/timeout
 * (setting *out_err_status to 400 or 408). */
static ssize_t summa_http_stream_recv_some(SummaHttpConn* conn, void* dst, size_t cap, int* out_err_status) {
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
            /* Clean peer EOF before body framing completed => truncated request. */
            if (out_err_status)
                *out_err_status = 400;
            return -1;
        }
        return n;
    }
}

/* ── SummaHttpBodyReader ──────────────────────────────────────────────────── */

static bool summa_http_stream_parse_size_t_dec(const char* s, size_t* out_val, int* out_err) {
    if (!s || !*s) {
        *out_err = 400;
        return false;
    }
    size_t val = 0u;
    for (const char* p = s; *p != '\0'; ++p) {
        if (!isdigit((unsigned char)*p)) {
            *out_err = 400;
            return false;
        }
        size_t d = (size_t)(*p - '0');
        if (val > (SIZE_MAX - d) / 10u) {
            *out_err = 413;
            return false;
        }
        val = val * 10u + d;
    }
    *out_val = val;
    return true;
}

bool summa_http_body_reader_init(SummaHttpBodyReader* r, SummaHttpConn* conn, size_t max_bytes) {
    if (!r)
        return false;
    memset(r, 0, sizeof(*r));
    if (!conn || !conn->req) {
        r->err_status = 400;
        return false;
    }

    r->conn      = conn;
    r->max_bytes = max_bytes;

    /* Check Transfer-Encoding headers (chunked takes precedence). */
    const char* te_vals[8];
    size_t      te_count   = summa_http_request_header_all(conn->req, "transfer-encoding", te_vals, 8u);
    bool        is_chunked = false;
    size_t      te_check   = (te_count < 8u) ? te_count : 8u;
    for (size_t i = 0u; i < te_check; ++i) {
        if (summa_http_stream_contains_ci(te_vals[i], "chunked")) {
            is_chunked = true;
            break;
        }
    }
    if (is_chunked) {
        r->mode        = SUMMA_HTTP_BODY_CHUNKED;
        r->chunk_state = SUMMA_HTTP_CHUNK_SIZE;
        return true;
    }

    /* Check Content-Length header(s). Multiple differing values => 400. */
    const char* cl_vals[8];
    size_t      cl_count = summa_http_request_header_all(conn->req, "content-length", cl_vals, 8u);
    if (cl_count > 0u) {
        size_t cl_check = (cl_count < 8u) ? cl_count : 8u;
        size_t parsed   = 0u;
        int    perr     = 400;
        if (!summa_http_stream_parse_size_t_dec(cl_vals[0], &parsed, &perr)) {
            r->err_status = perr;
            return true;
        }
        for (size_t i = 1u; i < cl_check; ++i) {
            size_t other = 0u;
            if (!summa_http_stream_parse_size_t_dec(cl_vals[i], &other, &perr) || other != parsed) {
                r->err_status = 400;
                return true;
            }
        }
        if (max_bytes > 0u && parsed > max_bytes) {
            r->err_status = 413;
            return true;
        }
        r->mode      = SUMMA_HTTP_BODY_FIXED;
        r->remaining = parsed;
        if (parsed == 0u)
            r->eof = true;
        return true;
    }

    r->mode = SUMMA_HTTP_BODY_NONE;
    r->eof  = true;
    return true;
}

static bool summa_http_br_refill_raw(SummaHttpBodyReader* r) {
    if (r->raw_pos < r->raw_len)
        return true;
    r->raw_pos = 0u;
    r->raw_len = 0u;

    if (r->conn->body_prefix && r->conn->body_prefix_pos < r->conn->body_prefix_len) {
        size_t avail = r->conn->body_prefix_len - r->conn->body_prefix_pos;
        size_t take  = (avail < sizeof(r->raw_buf)) ? avail : sizeof(r->raw_buf);
        memcpy(r->raw_buf, r->conn->body_prefix + r->conn->body_prefix_pos, take);
        r->conn->body_prefix_pos += take;
        r->raw_len = take;
        return true;
    }

    int     err = 400;
    ssize_t n   = summa_http_stream_recv_some(r->conn, r->raw_buf, sizeof(r->raw_buf), &err);
    if (n <= 0) {
        r->err_status = err;
        return false;
    }
    r->raw_len = (size_t)n;
    return true;
}

static bool summa_http_br_getc(SummaHttpBodyReader* r, uint8_t* out_c) {
    if (!summa_http_br_refill_raw(r))
        return false;
    *out_c = r->raw_buf[r->raw_pos++];
    return true;
}

static bool summa_http_br_parse_chunk_size(SummaHttpBodyReader* r, size_t* out_chunk_sz) {
    size_t chunk_sz   = 0u;
    size_t line_bytes = 0u;
    bool   seen_digit = false;
    bool   seen_ws    = false;
    bool   in_ext     = false;

    for (;;) {
        uint8_t c = 0u;
        if (!summa_http_br_getc(r, &c))
            return false;
        if (++line_bytes > 4096u) {
            r->err_status = 400;
            return false;
        }
        if (c == '\n')
            break;
        if (c == '\r') {
            uint8_t next = 0u;
            if (!summa_http_br_getc(r, &next))
                return false;
            if (next != '\n') {
                r->err_status = 400;
                return false;
            }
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
            else {
                r->err_status = 400;
                return false;
            }
            continue;
        }
        if (seen_ws) {
            r->err_status = 400;
            return false;
        }
        size_t d = 0u;
        if (c >= '0' && c <= '9')
            d = (size_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (size_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            d = (size_t)(c - 'A' + 10);
        else {
            r->err_status = 400;
            return false;
        }
        if (chunk_sz > (SIZE_MAX - d) / 16u) {
            r->err_status = 413;
            return false;
        }
        chunk_sz   = chunk_sz * 16u + d;
        seen_digit = true;
    }

    if (!seen_digit) {
        r->err_status = 400;
        return false;
    }
    *out_chunk_sz = chunk_sz;
    return true;
}

static bool summa_http_br_consume_crlf(SummaHttpBodyReader* r) {
    uint8_t c = 0u;
    if (!summa_http_br_getc(r, &c))
        return false;
    if (c == '\n')
        return true;
    if (c == '\r') {
        uint8_t c2 = 0u;
        if (!summa_http_br_getc(r, &c2))
            return false;
        if (c2 == '\n')
            return true;
    }
    r->err_status = 400;
    return false;
}

static bool summa_http_br_consume_trailers(SummaHttpBodyReader* r) {
    size_t total = 0u;
    for (;;) {
        size_t line_len = 0u;
        for (;;) {
            uint8_t c = 0u;
            if (!summa_http_br_getc(r, &c))
                return false;
            if (++total > 65536u) {
                r->err_status = 413;
                return false;
            }
            if (c == '\n')
                break;
            if (c == '\r') {
                uint8_t next = 0u;
                if (!summa_http_br_getc(r, &next))
                    return false;
                if (++total > 65536u) {
                    r->err_status = 413;
                    return false;
                }
                if (next != '\n') {
                    r->err_status = 400;
                    return false;
                }
                break;
            }
            line_len++;
        }
        if (line_len == 0u)
            return true;
    }
}

ssize_t summa_http_body_read_chunk(SummaHttpBodyReader* r, void* dst, size_t cap, int* out_err_status) {
    if (out_err_status)
        *out_err_status = 0;
    if (!r || !dst || cap == 0u) {
        if (out_err_status)
            *out_err_status = 400;
        return -1;
    }
    if (r->err_status != 0) {
        if (out_err_status)
            *out_err_status = r->err_status;
        return -1;
    }
    if (r->eof || r->mode == SUMMA_HTTP_BODY_NONE) {
        r->eof = true;
        return 0;
    }

    if (!r->started) {
        if (!summa_http_conn_send_100_continue(r->conn)) {
            r->err_status = 400;
            if (out_err_status)
                *out_err_status = r->err_status;
            return -1;
        }
        r->started = true;
    }

    if (r->mode == SUMMA_HTTP_BODY_FIXED) {
        if (r->remaining == 0u) {
            r->eof = true;
            return 0;
        }
        size_t want = (cap < r->remaining) ? cap : r->remaining;

        /* Drain buffered prefix bytes first. */
        if (r->conn->body_prefix && r->conn->body_prefix_pos < r->conn->body_prefix_len) {
            size_t avail = r->conn->body_prefix_len - r->conn->body_prefix_pos;
            size_t take  = (avail < want) ? avail : want;
            memcpy(dst, r->conn->body_prefix + r->conn->body_prefix_pos, take);
            r->conn->body_prefix_pos += take;
            r->remaining -= take;
            r->total_read += take;
            if (r->remaining == 0u)
                r->eof = true;
            return (ssize_t)take;
        }

        int     err = 400;
        ssize_t n   = summa_http_stream_recv_some(r->conn, dst, want, &err);
        if (n <= 0) {
            r->err_status = err;
            if (out_err_status)
                *out_err_status = r->err_status;
            return -1;
        }
        r->remaining -= (size_t)n;
        r->total_read += (size_t)n;
        if (r->remaining == 0u)
            r->eof = true;
        return n;
    }

    /* Transfer-Encoding: chunked state machine */
    for (;;) {
        switch (r->chunk_state) {
        case SUMMA_HTTP_CHUNK_DATA_CRLF:
            if (!summa_http_br_consume_crlf(r)) {
                if (out_err_status)
                    *out_err_status = r->err_status;
                return -1;
            }
            r->chunk_state = SUMMA_HTTP_CHUNK_SIZE;
            break;

        case SUMMA_HTTP_CHUNK_SIZE: {
            size_t chunk_sz = 0u;
            if (!summa_http_br_parse_chunk_size(r, &chunk_sz)) {
                if (out_err_status)
                    *out_err_status = r->err_status;
                return -1;
            }
            if (chunk_sz == 0u) {
                r->chunk_state = SUMMA_HTTP_CHUNK_TRAILERS;
                break;
            }
            if (r->max_bytes > 0u && (chunk_sz > r->max_bytes || r->total_read > r->max_bytes - chunk_sz)) {
                r->err_status = 413;
                if (out_err_status)
                    *out_err_status = r->err_status;
                return -1;
            }
            r->remaining   = chunk_sz;
            r->chunk_state = SUMMA_HTTP_CHUNK_DATA;
            break;
        }

        case SUMMA_HTTP_CHUNK_DATA: {
            size_t want = (cap < r->remaining) ? cap : r->remaining;
            if (r->raw_pos < r->raw_len) {
                size_t avail = r->raw_len - r->raw_pos;
                size_t take  = (avail < want) ? avail : want;
                memcpy(dst, r->raw_buf + r->raw_pos, take);
                r->raw_pos += take;
                r->remaining -= take;
                r->total_read += take;
                if (r->remaining == 0u)
                    r->chunk_state = SUMMA_HTTP_CHUNK_DATA_CRLF;
                return (ssize_t)take;
            }
            /* Direct recv into caller buffer for large chunks once prefix is drained. */
            bool has_prefix = (r->conn->body_prefix && r->conn->body_prefix_pos < r->conn->body_prefix_len);
            if (!has_prefix && want >= sizeof(r->raw_buf)) {
                int     err = 400;
                ssize_t n   = summa_http_stream_recv_some(r->conn, dst, want, &err);
                if (n <= 0) {
                    r->err_status = err;
                    if (out_err_status)
                        *out_err_status = r->err_status;
                    return -1;
                }
                r->remaining -= (size_t)n;
                r->total_read += (size_t)n;
                if (r->remaining == 0u)
                    r->chunk_state = SUMMA_HTTP_CHUNK_DATA_CRLF;
                return n;
            }
            if (!summa_http_br_refill_raw(r)) {
                if (out_err_status)
                    *out_err_status = r->err_status;
                return -1;
            }
            break;
        }

        case SUMMA_HTTP_CHUNK_TRAILERS:
            if (!summa_http_br_consume_trailers(r)) {
                if (out_err_status)
                    *out_err_status = r->err_status;
                return -1;
            }
            r->chunk_state = SUMMA_HTTP_CHUNK_DONE;
            r->eof         = true;
            return 0;

        case SUMMA_HTTP_CHUNK_DONE:
            r->eof = true;
            return 0;
        }
    }
}

bool summa_http_body_pipe_to_callback(
    SummaHttpBodyReader* r, SummaHttpBodySinkFn cb, void* ctx, size_t* out_written, int* out_err_status) {
    if (out_written)
        *out_written = 0u;
    if (out_err_status)
        *out_err_status = 0;
    if (!r || !cb) {
        if (out_err_status)
            *out_err_status = 500;
        return false;
    }

    uint8_t buf[16384];
    size_t  total = 0u;
    for (;;) {
        int     err = 0;
        ssize_t n   = summa_http_body_read_chunk(r, buf, sizeof(buf), &err);
        if (n < 0) {
            if (out_written)
                *out_written = total;
            if (out_err_status)
                *out_err_status = err;
            return false;
        }
        if (n == 0)
            break;
        if (!cb(buf, (size_t)n, ctx)) {
            if (out_written)
                *out_written = total;
            if (out_err_status)
                *out_err_status = 500;
            return false;
        }
        total += (size_t)n;
    }
    if (out_written)
        *out_written = total;
    return true;
}

static bool summa_http_stream_file_sink(const void* data, size_t len, void* ctx) {
    FILE* f = ctx;
    return fwrite(data, 1u, len, f) == len;
}

bool summa_http_body_pipe_to_file(SummaHttpBodyReader* r, FILE* f, size_t* out_written, int* out_err_status) {
    if (out_written)
        *out_written = 0u;
    if (out_err_status)
        *out_err_status = 0;
    if (!r || !f) {
        if (out_err_status)
            *out_err_status = 500;
        return false;
    }
    if (!summa_http_body_pipe_to_callback(r, summa_http_stream_file_sink, f, out_written, out_err_status))
        return false;
    if (fflush(f) != 0) {
        if (out_err_status)
            *out_err_status = 500;
        return false;
    }
    return true;
}

bool summa_http_body_spool_temp_file(
    SummaHttpBodyReader* r, size_t max_bytes, FILE** out_tmp, size_t* out_len, int* out_err_status) {
    if (out_tmp)
        *out_tmp = nullptr;
    if (out_len)
        *out_len = 0u;
    if (out_err_status)
        *out_err_status = 0;
    if (!r || !out_tmp) {
        if (out_err_status)
            *out_err_status = 500;
        return false;
    }

    if (max_bytes > 0u) {
        if (r->max_bytes == 0u || max_bytes < r->max_bytes)
            r->max_bytes = max_bytes;
        if (r->err_status == 0 && r->mode == SUMMA_HTTP_BODY_FIXED && r->total_read + r->remaining > r->max_bytes) {
            r->err_status = 413;
        }
    }
    if (r->err_status != 0) {
        if (out_err_status)
            *out_err_status = r->err_status;
        return false;
    }

    FILE* tmp = tmpfile();
    if (!tmp) {
        if (out_err_status)
            *out_err_status = 500;
        return false;
    }

    size_t written = 0u;
    if (!summa_http_body_pipe_to_file(r, tmp, &written, out_err_status)) {
        fclose(tmp);
        return false;
    }
    rewind(tmp);
    *out_tmp = tmp;
    if (out_len)
        *out_len = written;
    return true;
}

/* ── SummaHttpBodyWriter ──────────────────────────────────────────────────── */

void summa_http_body_writer_init(SummaHttpBodyWriter* w, SummaHttpConn* conn) {
    if (!w)
        return;
    memset(w, 0, sizeof(*w));
    w->conn      = conn;
    w->omit_body = (conn && conn->req && conn->req->method_kind == SUMMA_HTTP_METHOD_HEAD);
}

bool summa_http_body_writer_begin_response(SummaHttpBodyWriter*   w,
                                           int                    status,
                                           const SummaHttpHeader* headers,
                                           size_t                 header_count,
                                           bool                   known_length,
                                           uint64_t               content_length) {
    if (!w || !w->conn || w->conn->client_fd < 0 || w->headers_sent)
        return false;

    int         code           = (status >= 100 && status <= 599) ? status : 200;
    const char* reason         = summa_http_status_reason(code);
    bool        no_body_status = (code >= 100 && code <= 199) || code == 204 || code == 304;
    if (no_body_status)
        w->omit_body = true;

    bool   has_cl   = false;
    bool   has_te   = false;
    bool   has_conn = false;
    size_t hdr_sz   = 160u;
    for (size_t i = 0u; i < header_count; ++i) {
        const char* k = headers[i].name;
        const char* v = headers[i].value;
        if (!k || !v)
            continue;
        if (summa_http_stream_eq_ci(k, "content-length"))
            has_cl = true;
        else if (summa_http_stream_eq_ci(k, "transfer-encoding"))
            has_te = true;
        else if (summa_http_stream_eq_ci(k, "connection"))
            has_conn = true;
        hdr_sz += strlen(k) + strlen(v) + 4u;
    }

    size_t cap = hdr_sz + 160u;
    char   stack_buf[2048];
    char*  buf = (cap <= sizeof(stack_buf)) ? stack_buf : malloc(cap);
    if (!buf) {
        w->failed = true;
        return false;
    }

    size_t pos = (size_t)snprintf(buf, cap, "HTTP/1.1 %d %s\r\n", code, reason);
    for (size_t i = 0u; i < header_count; ++i) {
        const char* k = headers[i].name;
        const char* v = headers[i].value;
        if (!k || !v)
            continue;
        summa_http_stream_append_sanitized(buf, &pos, k);
        buf[pos++] = ':';
        buf[pos++] = ' ';
        summa_http_stream_append_sanitized(buf, &pos, v);
        buf[pos++] = '\r';
        buf[pos++] = '\n';
    }

    if (known_length) {
        w->chunked      = false;
        w->expected_len = content_length;
        if (!has_cl && !has_te && !(code >= 100 && code <= 199) && code != 204)
            pos += (size_t)snprintf(buf + pos, cap - pos, "Content-Length: %" PRIu64 "\r\n", content_length);
    } else {
        w->chunked      = !no_body_status;
        w->expected_len = 0u;
        if (!has_te && !has_cl && !no_body_status)
            pos += (size_t)snprintf(buf + pos, cap - pos, "Transfer-Encoding: chunked\r\n");
    }

    if (!has_conn)
        pos += (size_t)snprintf(buf + pos, cap - pos, "Connection: close\r\n");
    buf[pos++] = '\r';
    buf[pos++] = '\n';

    w->conn->response_sent = true;
    w->headers_sent        = true;
    bool ok                = summa_http_stream_send_all(w->conn->client_fd, buf, pos);
    if (buf != stack_buf)
        free(buf);
    if (!ok) {
        w->failed = true;
        return false;
    }
    return true;
}

bool summa_http_body_writer_write_chunk(SummaHttpBodyWriter* w, const void* data, size_t len) {
    if (!w || !w->headers_sent || w->finished || w->failed || !w->conn || w->conn->client_fd < 0)
        return false;
    if (len == 0u)
        return true;
    if (!data) {
        w->failed = true;
        return false;
    }
    if (w->omit_body)
        return true;

    if (w->chunked) {
        char hdr[32];
        int  hlen = snprintf(hdr, sizeof(hdr), "%zx\r\n", len);
        if (hlen <= 0 || !summa_http_stream_send_all(w->conn->client_fd, hdr, (size_t)hlen) ||
            !summa_http_stream_send_all(w->conn->client_fd, data, len) ||
            !summa_http_stream_send_all(w->conn->client_fd, "\r\n", 2u)) {
            w->failed = true;
            return false;
        }
        w->bytes_written += (uint64_t)len;
        return true;
    }

    if ((uint64_t)len > w->expected_len || w->bytes_written > w->expected_len - (uint64_t)len) {
        w->failed = true;
        return false;
    }
    if (!summa_http_stream_send_all(w->conn->client_fd, data, len)) {
        w->failed = true;
        return false;
    }
    w->bytes_written += (uint64_t)len;
    return true;
}

bool summa_http_body_writer_end_response(SummaHttpBodyWriter* w) {
    if (!w || !w->headers_sent)
        return false;
    if (w->finished)
        return !w->failed;
    w->finished = true;
    if (w->failed)
        return false;

    if (!w->omit_body) {
        if (w->chunked) {
            if (!summa_http_stream_send_all(w->conn->client_fd, "0\r\n\r\n", 5u)) {
                w->failed = true;
                return false;
            }
        } else if (w->bytes_written != w->expected_len) {
            w->failed = true;
            return false;
        }
    }
    return true;
}

bool summa_http_body_writer_stream_callback(SummaHttpBodyWriter*   w,
                                            int                    status,
                                            const SummaHttpHeader* headers,
                                            size_t                 header_count,
                                            bool                   known_length,
                                            uint64_t               content_length,
                                            SummaHttpBodySourceFn  src,
                                            void*                  ctx) {
    if (!w || !src)
        return false;
    if (!summa_http_body_writer_begin_response(w, status, headers, header_count, known_length, content_length))
        return false;

    if (!w->omit_body) {
        uint8_t buf[16384];
        for (;;) {
            if (w->conn->stop_requested && atomic_load(w->conn->stop_requested)) {
                w->failed = true;
                return false;
            }
            ssize_t n = src(buf, sizeof(buf), ctx);
            if (n < 0) {
                w->failed = true;
                return false;
            }
            if (n == 0)
                break;
            if (!summa_http_body_writer_write_chunk(w, buf, (size_t)n))
                return false;
        }
    }
    return summa_http_body_writer_end_response(w);
}

/* ── Range Parser & File Streamer ─────────────────────────────────────────── */

static bool summa_http_stream_parse_u64_slice(const char* p, const char* end, uint64_t* out) {
    if (!p || !end || p >= end)
        return false;
    uint64_t v = 0u;
    for (const char* cur = p; cur < end; ++cur) {
        if (!isdigit((unsigned char)*cur))
            return false;
        uint64_t d = (uint64_t)(*cur - '0');
        if (v > (UINT64_MAX - d) / 10u)
            return false;
        v = v * 10u + d;
    }
    *out = v;
    return true;
}

SummaHttpStreamRangeStatus
summa_http_stream_parse_range(const char* range_hdr, uint64_t file_size, uint64_t* out_start, uint64_t* out_end) {
    if (out_start)
        *out_start = 0u;
    if (out_end)
        *out_end = 0u;
    if (!range_hdr || !*range_hdr)
        return SUMMA_HTTP_STREAM_RANGE_NONE;

    const char* p   = range_hdr;
    const char* end = range_hdr + strlen(range_hdr);
    while (p < end && (*p == ' ' || *p == '\t'))
        ++p;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
        --end;
    if (p == end)
        return SUMMA_HTTP_STREAM_RANGE_NONE;

    if ((size_t)(end - p) < 6u)
        return SUMMA_HTTP_STREAM_RANGE_INVALID;
    static const char PREFIX[] = "bytes=";
    for (size_t i = 0u; i < 6u; ++i) {
        if (tolower((unsigned char)p[i]) != PREFIX[i])
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
    }
    p += 6u;
    while (p < end && (*p == ' ' || *p == '\t'))
        ++p;
    if (p >= end || memchr(p, ',', (size_t)(end - p)) != nullptr)
        return SUMMA_HTTP_STREAM_RANGE_INVALID;

    const char* dash = memchr(p, '-', (size_t)(end - p));
    if (!dash)
        return SUMMA_HTTP_STREAM_RANGE_INVALID;

    const char* left_end    = dash;
    const char* right_start = dash + 1;
    while (left_end > p && (left_end[-1] == ' ' || left_end[-1] == '\t'))
        --left_end;
    while (right_start < end && (*right_start == ' ' || *right_start == '\t'))
        ++right_start;

    bool has_left  = (left_end > p);
    bool has_right = (end > right_start);
    if (!has_left && !has_right)
        return SUMMA_HTTP_STREAM_RANGE_INVALID;

    uint64_t start = 0u;
    uint64_t last  = 0u;

    if (!has_left) {
        /* Suffix range: "-N" */
        uint64_t suffix = 0u;
        if (!summa_http_stream_parse_u64_slice(right_start, end, &suffix))
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
        if (suffix == 0u || file_size == 0u)
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
        start = (suffix >= file_size) ? 0u : (file_size - suffix);
        last  = file_size - 1u;
    } else if (!has_right) {
        /* Open-ended range: "N-" */
        if (!summa_http_stream_parse_u64_slice(p, left_end, &start))
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
        if (file_size == 0u || start >= file_size)
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
        last = file_size - 1u;
    } else {
        /* Explicit range: "start-end" */
        if (!summa_http_stream_parse_u64_slice(p, left_end, &start) ||
            !summa_http_stream_parse_u64_slice(right_start, end, &last)) {
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
        }
        if (file_size == 0u || start >= file_size || start > last)
            return SUMMA_HTTP_STREAM_RANGE_INVALID;
        if (last >= file_size)
            last = file_size - 1u;
    }

    if (out_start)
        *out_start = start;
    if (out_end)
        *out_end = last;
    return SUMMA_HTTP_STREAM_RANGE_OK;
}

bool summa_http_stream_send_file(SummaHttpConn*         conn,
                                 FILE*                  f,
                                 uint64_t               file_size,
                                 const char*            content_type,
                                 const SummaHttpHeader* extra_headers,
                                 size_t                 extra_count) {
    if (!conn || conn->client_fd < 0 || !conn->req || !f)
        return false;

    const char*                range_hdr = summa_http_request_header(conn->req, "range");
    uint64_t                   r_start   = 0u;
    uint64_t                   r_end     = 0u;
    SummaHttpStreamRangeStatus r_status  = summa_http_stream_parse_range(range_hdr, file_size, &r_start, &r_end);

    SummaHttpBodyWriter w;
    summa_http_body_writer_init(&w, conn);

    if (r_status == SUMMA_HTTP_STREAM_RANGE_INVALID) {
        char cr_buf[96];
        snprintf(cr_buf, sizeof(cr_buf), "bytes */%" PRIu64, file_size);
        char            ar_name[] = "Accept-Ranges";
        char            ar_val[]  = "bytes";
        char            cr_name[] = "Content-Range";
        SummaHttpHeader hdrs[2]   = {
            {.name = ar_name, .value = ar_val},
            {.name = cr_name, .value = cr_buf},
        };
        if (!summa_http_body_writer_begin_response(&w, 416, hdrs, 2u, true, 0u))
            return false;
        return summa_http_body_writer_end_response(&w);
    }

    int      status   = (r_status == SUMMA_HTTP_STREAM_RANGE_OK) ? 206 : 200;
    uint64_t offset   = (r_status == SUMMA_HTTP_STREAM_RANGE_OK) ? r_start : 0u;
    uint64_t send_len = (r_status == SUMMA_HTTP_STREAM_RANGE_OK) ? ((r_end - r_start) + 1u) : file_size;

    bool extra_has_ct = false;
    bool extra_has_ar = false;
    for (size_t i = 0u; i < extra_count; ++i) {
        if (!extra_headers[i].name)
            continue;
        if (summa_http_stream_eq_ci(extra_headers[i].name, "content-type"))
            extra_has_ct = true;
        else if (summa_http_stream_eq_ci(extra_headers[i].name, "accept-ranges"))
            extra_has_ar = true;
    }

    size_t           max_hdrs = extra_count + 3u;
    SummaHttpHeader  stack_hdrs[24];
    SummaHttpHeader* hdrs = (max_hdrs <= 24u) ? stack_hdrs : malloc(max_hdrs * sizeof(*hdrs));
    if (!hdrs)
        return false;

    size_t hcount    = 0u;
    char   ct_name[] = "Content-Type";
    char   ar_name[] = "Accept-Ranges";
    char   ar_val[]  = "bytes";
    char   cr_name[] = "Content-Range";
    char   cr_buf[128];

    if (content_type && *content_type && !extra_has_ct) {
        hdrs[hcount].name  = ct_name;
        hdrs[hcount].value = (char*)(uintptr_t)content_type;
        hcount++;
    }
    if (!extra_has_ar) {
        hdrs[hcount].name  = ar_name;
        hdrs[hcount].value = ar_val;
        hcount++;
    }
    if (status == 206) {
        snprintf(cr_buf, sizeof(cr_buf), "bytes %" PRIu64 "-%" PRIu64 "/%" PRIu64, r_start, r_end, file_size);
        hdrs[hcount].name  = cr_name;
        hdrs[hcount].value = cr_buf;
        hcount++;
    }
    for (size_t i = 0u; i < extra_count; ++i) {
        if (extra_headers[i].name && extra_headers[i].value)
            hdrs[hcount++] = extra_headers[i];
    }

    if (!w.omit_body && send_len > 0u) {
        if (fseeko(f, (off_t)offset, SEEK_SET) != 0) {
            if (hdrs != stack_hdrs)
                free(hdrs);
            return false;
        }
    }

    bool began = summa_http_body_writer_begin_response(&w, status, hdrs, hcount, true, send_len);
    if (hdrs != stack_hdrs)
        free(hdrs);
    if (!began)
        return false;

    if (!w.omit_body && send_len > 0u) {
        uint8_t  buf[32768];
        uint64_t remaining = send_len;
        while (remaining > 0u) {
            if (conn->stop_requested && atomic_load(conn->stop_requested)) {
                w.failed = true;
                return false;
            }
            size_t want = (remaining < sizeof(buf)) ? (size_t)remaining : sizeof(buf);
            size_t got  = fread(buf, 1u, want, f);
            if (got == 0u) {
                w.failed = true;
                return false;
            }
            if (!summa_http_body_writer_write_chunk(&w, buf, got))
                return false;
            remaining -= (uint64_t)got;
        }
    }

    return summa_http_body_writer_end_response(&w);
}

#endif /* SUMMA_HTTP_STREAM_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_STREAM_IMPLEMENTATION */

/* ── Scheme Streaming Bindings ────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <summa/http/http_scheme.h>
#include <sys/stat.h>

bool summa_http_stream_scheme_register(SummaSchemeEnvironment env);

static bool summa_http_stream_scm_ext_eq_ci(const char* a, const char* b) {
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

static const char* summa_http_stream_guess_mime(const char* path) {
    if (!path)
        return "application/octet-stream";
    const char* dot   = strrchr(path, '.');
    const char* slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash))
        return "application/octet-stream";

    static const struct {
        const char* ext;
        const char* mime;
    } MAP[] = {
        {".html", "text/html; charset=utf-8"},
        {".htm", "text/html; charset=utf-8"},
        {".css", "text/css; charset=utf-8"},
        {".js", "application/javascript; charset=utf-8"},
        {".mjs", "application/javascript; charset=utf-8"},
        {".json", "application/json; charset=utf-8"},
        {".txt", "text/plain; charset=utf-8"},
        {".xml", "application/xml; charset=utf-8"},
        {".svg", "image/svg+xml"},
        {".png", "image/png"},
        {".jpg", "image/jpeg"},
        {".jpeg", "image/jpeg"},
        {".gif", "image/gif"},
        {".webp", "image/webp"},
        {".ico", "image/x-icon"},
        {".pdf", "application/pdf"},
        {".wasm", "application/wasm"},
        {".csv", "text/csv; charset=utf-8"},
    };
    for (size_t i = 0u; i < sizeof(MAP) / sizeof(MAP[0]); ++i) {
        if (summa_http_stream_scm_ext_eq_ci(dot, MAP[i].ext))
            return MAP[i].mime;
    }
    return "application/octet-stream";
}

static SummaSchemeError summa_http_stream_native_file_exists([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("http-file-exists? - expects 1 path string argument");
    }
    struct stat st;
    bool        ok = (stat(args->value[0].value.string.value->value, &st) == 0 && S_ISREG(st.st_mode));
    *out           = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_stream_native_file_size([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("http-file-size - expects 1 path string argument");
    }
    struct stat st;
    if (stat(args->value[0].value.string.value->value, &st) == 0 && S_ISREG(st.st_mode))
        *out = summa_make_scheme_integer((int64_t)st.st_size);
    else
        *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_http_stream_native_guess_ct([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("http-guess-content-type - expects 1 path string argument");
    }
    *out = summa_make_scheme_string(summa_http_stream_guess_mime(args->value[0].value.string.value->value));
    return summa_success();
}

typedef struct SummaHttpStreamScmBodyBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpStreamScmBodyBuf;

static bool summa_http_stream_scm_body_sink(const void* data, size_t len, void* ctx) {
    SummaHttpStreamScmBodyBuf* b = ctx;
    if (b->len + len + 1u > b->cap) {
        size_t ncap = b->cap ? b->cap * 2u : 4096u;
        while (ncap < b->len + len + 1u)
            ncap *= 2u;
        char* np = realloc(b->data, ncap);
        if (!np)
            return false;
        b->data = np;
        b->cap  = ncap;
    }
    memcpy(b->data + b->len, data, len);
    b->len += len;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_http_stream_scm_read_body(SummaHttpConn* conn, int* out_err_status) {
    SummaHttpBodyReader r;
    if (!summa_http_body_reader_init(&r, conn, conn->max_body_bytes)) {
        if (out_err_status)
            *out_err_status = r.err_status ? r.err_status : 400;
        return false;
    }
    SummaHttpStreamScmBodyBuf buf     = {0};
    size_t                    written = 0u;
    if (!summa_http_body_pipe_to_callback(&r, summa_http_stream_scm_body_sink, &buf, &written, out_err_status)) {
        free(buf.data);
        return false;
    }
    free(conn->req->body);
    conn->req->body     = buf.data;
    conn->req->body_len = buf.len;
    if (r.mode == SUMMA_HTTP_BODY_NONE || r.mode == SUMMA_HTTP_BODY_FIXED ||
        (r.mode == SUMMA_HTTP_BODY_CHUNKED && r.raw_pos == r.raw_len)) {
        conn->body_drained = true;
    }
    return true;
}

static bool summa_http_stream_scm_key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return strcmp(k->value.symbol.value->value, target) == 0;
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_stream_scm_ext_eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_stream_scm_entry_val(const SummaSchemeValue* entry,
                                                               SummaSchemeValue*       storage) {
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

static bool summa_http_stream_scm_file_response_hook(SummaHttpConn*          conn,
                                                     const SummaSchemeValue* res_val,
                                                     SummaHttpResponse*      resp) {
    if (!conn || !res_val || res_val->type != SummaSchemePairType || !res_val->value.pair)
        return false;

    bool                    is_file = false;
    const char*             path    = nullptr;
    const char*             ct      = nullptr;
    const SummaSchemeValue* hdr_ent = nullptr;

    SummaSchemeValue cur = *res_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_stream_scm_entry_val(entry, &tmp);
            if (v && summa_http_stream_scm_key_matches(key, "type")) {
                if ((v->type == SummaSchemeSymbolType && v->value.symbol.value &&
                     strcmp(v->value.symbol.value->value, "file") == 0) ||
                    (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value &&
                     strcmp(v->value.string.value->value, "file") == 0)) {
                    is_file = true;
                }
            } else if (v && summa_http_stream_scm_key_matches(key, "path")) {
                if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value)
                    path = v->value.string.value->value;
            } else if (v && summa_http_stream_scm_key_matches(key, "content-type")) {
                if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value)
                    ct = v->value.string.value->value;
            } else if (summa_http_stream_scm_key_matches(key, "headers")) {
                hdr_ent = entry;
            }
        }
        cur = cur.value.pair->cdr;
    }

    if (!is_file)
        return false;
    if (!path || !*path) {
        resp->status = 404;
        summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
        summa_http_response_set_body_cstr(resp, "404 Not Found\n");
        return true;
    }

    FILE*       f = fopen(path, "rb");
    struct stat st;
    if (!f || fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode)) {
        if (f)
            fclose(f);
        resp->status = 404;
        summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");
        summa_http_response_set_body_cstr(resp, "404 Not Found\n");
        return true;
    }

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
                const SummaSchemeValue* hv  = summa_http_stream_scm_entry_val(he, &hvs);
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

    const char* mime = (ct && *ct) ? ct : summa_http_stream_guess_mime(path);
    (void)summa_http_stream_send_file(conn, f, (uint64_t)st.st_size, mime, extras, extra_count);
    fclose(f);
    free(extras);
    for (size_t i = 0u; i < owned_count; ++i)
        free(owned_nums[i]);
    free(owned_nums);
    return true;
}

static const char* const SUMMA_HTTP_STREAM_SCHEME_PRELUDES[] = {
    "(define (summa-http-stream-opt-ref opts key default)\n"
    "  (let loop ((cur opts))\n"
    "    (if (not (pair? cur))\n"
    "        default\n"
    "        (let ((entry (car cur)))\n"
    "          (if (and (pair? entry)\n"
    "                   (or (eq? (car entry) key)\n"
    "                       (and (string? (car entry))\n"
    "                            (string-ci=? (car entry) (symbol->string key)))))\n"
    "              (if (and (pair? (cdr entry)) (null? (cddr entry)))\n"
    "                  (cadr entry)\n"
    "                  (cdr entry))\n"
    "              (loop (cdr cur)))))))\n"
    "\n"
    "(define (summa-http-stream-opt-headers opts)\n"
    "  (let loop ((cur opts))\n"
    "    (if (not (pair? cur))\n"
    "        '()\n"
    "        (let ((entry (car cur)))\n"
    "          (if (and (pair? entry)\n"
    "                   (or (eq? (car entry) 'headers)\n"
    "                       (and (string? (car entry)) (string-ci=? (car entry) \"headers\"))))\n"
    "              (let ((v (cdr entry)))\n"
    "                (if (and (pair? v) (null? (cdr v))\n"
    "                         (or (null? (car v))\n"
    "                             (and (pair? (car v)) (pair? (caar v)))))\n"
    "                    (car v)\n"
    "                    v))\n"
    "              (loop (cdr cur)))))))\n"
    "\n"
    "(define (http-response-file path . rest)\n"
    "  (let* ((opts (if (null? rest) '() (car rest)))\n"
    "         (ct (cond\n"
    "               ((string? opts) opts)\n"
    "               ((pair? opts) (summa-http-stream-opt-ref opts 'content-type (http-guess-content-type path)))\n"
    "               (else (http-guess-content-type path))))\n"
    "         (hdrs (if (pair? opts) (summa-http-stream-opt-headers opts) '())))\n"
    "    (list (cons 'type 'file)\n"
    "          (cons 'path path)\n"
    "          (cons 'content-type ct)\n"
    "          (cons 'status 200)\n"
    "          (cons 'headers hdrs))))\n"
    "\n"
    "(define (http-response-file? x)\n"
    "  (and (pair? x)\n"
    "       (let ((t (assq 'type x))\n"
    "             (p (assq 'path x)))\n"
    "         (and t (eq? (cdr t) 'file) p (string? (cdr p))))))\n"
    "\n"
    "(define (http-response-file-path resp)\n"
    "  (let ((p (and (pair? resp) (assq 'path resp))))\n"
    "    (if p (cdr p) #f)))\n"
    "\n"
    "(define (http-response-file-content-type resp)\n"
    "  (let ((p (and (pair? resp) (assq 'content-type resp))))\n"
    "    (if p (cdr p) #f)))\n"
    "\n"
    "(define (http-response-file-headers resp)\n"
    "  (let ((p (and (pair? resp) (assq 'headers resp))))\n"
    "    (if p (cdr p) '())))\n",
};

bool summa_http_stream_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    if (!summa_http_scheme_register_extension(summa_http_stream_scheme_register))
        return false;
    (void)summa_http_scheme_set_stream_body_reader(summa_http_stream_scm_read_body);
    if (!summa_http_scheme_register_stream_response_hook(summa_http_stream_scm_file_response_hook))
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-file-exists?", summa_http_stream_native_file_exists},
        {"http-file-size", summa_http_stream_native_file_size},
        {"http-guess-content-type", summa_http_stream_native_guess_ct},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_STREAM_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_STREAM_SCHEME_PRELUDES[0]);
         ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_STREAM_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_STREAM_SCHEME_IMPLEMENTATION */
