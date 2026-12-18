#ifndef SUMMA_HTTP_H
#define SUMMA_HTTP_H

/*
 * summa/http/http.h — zero-dependency C23 TCP/HTTP/1.1 server built on summa/worker_pool.
 * C23, zero external dependencies.
 */

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/worker_pool/worker_pool.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_HEADER_ACCEPT_QUERY "Accept-Query"

typedef enum SummaHttpMethod {
    SUMMA_HTTP_METHOD_UNKNOWN = 0,
    SUMMA_HTTP_METHOD_GET,
    SUMMA_HTTP_METHOD_HEAD,
    SUMMA_HTTP_METHOD_POST,
    SUMMA_HTTP_METHOD_PUT,
    SUMMA_HTTP_METHOD_DELETE,
    SUMMA_HTTP_METHOD_CONNECT,
    SUMMA_HTTP_METHOD_OPTIONS,
    SUMMA_HTTP_METHOD_TRACE,
    SUMMA_HTTP_METHOD_PATCH,
    SUMMA_HTTP_METHOD_QUERY, /* RFC 10008: safe, idempotent method with request content */
} SummaHttpMethod;

typedef struct SummaHttpHeader {
    char* name;
    char* value;
} SummaHttpHeader;

typedef struct SummaHttpRequest {
    char*            method;
    SummaHttpMethod  method_kind;
    char*            raw_target;
    char*            path;
    char*            query;
    char*            version;
    SummaHttpHeader* headers;
    size_t           header_count;
    char*            body;
    size_t           body_len;
    char             remote_addr[64];
} SummaHttpRequest;

typedef struct SummaHttpResponse {
    int              status;
    SummaHttpHeader* headers;
    size_t           header_count;
    char*            body;
    size_t           body_len;
} SummaHttpResponse;

typedef enum {
    SUMMA_HTTP_PARSE_OK = 0,
    SUMMA_HTTP_PARSE_INCOMPLETE,
    SUMMA_HTTP_PARSE_BAD_REQUEST,
    SUMMA_HTTP_PARSE_TOO_LARGE,
    SUMMA_HTTP_PARSE_ERR_MEM,
} SummaHttpParseStatus;

typedef struct SummaHttpConn {
    int                client_fd;
    SummaHttpRequest*  req;
    const char*        body_prefix;
    size_t             body_prefix_len;
    size_t             body_prefix_pos;
    const atomic_bool* stop_requested;
    bool               hijacked;
    bool               response_sent;
    bool               sent_100_continue;
    int                read_timeout_ms;
    size_t             max_body_bytes;
    bool               body_drained;
} SummaHttpConn;

typedef void (*SummaHttpHandlerFn)(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata);

typedef void (*SummaHttpStreamHandlerFn)(
    SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata);

typedef struct SummaHttpServerConfig {
    const char*              host;
    uint16_t                 port; /* 0 = OS-assigned ephemeral port */
    uint32_t                 thread_count;
    size_t                   queue_capacity;
    int                      backlog;
    size_t                   max_header_bytes;
    size_t                   max_body_bytes;
    int                      read_timeout_ms;
    SummaHttpHandlerFn       handler;
    void*                    handler_userdata;
    SummaWorkerInitFn        on_worker_start;
    SummaWorkerCleanupFn     on_worker_stop;
    void*                    worker_hook_ctx;
    SummaHttpStreamHandlerFn stream_handler;
    bool     keep_alive;            /* opt-in HTTP/1.1 persistent connections (default false for raw-socket compat) */
    int      keep_alive_timeout_ms; /* idle timeout when keep_alive=true (default 5000 ms) */
    uint32_t keep_alive_max_requests; /* max requests per conn when keep_alive=true (default 100) */
    size_t   max_idle_connections;    /* max parked idle keep-alive sockets (default 128) */
} SummaHttpServerConfig;

typedef struct SummaHttpServerStats {
    uint16_t             port;
    uint32_t             thread_count;
    uint64_t             connections_accepted;
    uint64_t             requests_handled;
    uint64_t             bad_requests;
    uint64_t             overloaded_503;
    SummaWorkerPoolStats pool;
    uint64_t             keep_alive_reuses;
    uint64_t             active_idle_keepalive;
} SummaHttpServerStats;

typedef struct SummaHttpServer SummaHttpServer;

/* ── API ──────────────────────────────────────────────────────────────────── */

void        summa_http_request_init(SummaHttpRequest* req);
void        summa_http_request_free(SummaHttpRequest* req);
const char* summa_http_request_header(const SummaHttpRequest* req, const char* name);
size_t summa_http_request_header_all(const SummaHttpRequest* req, const char* name, const char** out_vals, size_t cap);

void summa_http_response_init(SummaHttpResponse* resp);
bool summa_http_response_set_header(SummaHttpResponse* resp, const char* name, const char* value);
bool summa_http_response_add_header(SummaHttpResponse* resp, const char* name, const char* value);
bool summa_http_response_set_body(SummaHttpResponse* resp, const char* data, size_t len);
bool summa_http_response_set_body_cstr(SummaHttpResponse* resp, const char* cstr);
void summa_http_response_free(SummaHttpResponse* resp);

int  summa_http_conn_hijack(SummaHttpConn* conn);
bool summa_http_conn_send_100_continue(SummaHttpConn* conn);

SummaHttpMethod summa_http_method_parse(const char* method);
const char*     summa_http_method_name(SummaHttpMethod method);
bool            summa_http_method_is_safe(const char* method);
bool            summa_http_method_is_idempotent(const char* method);
bool            summa_http_method_is_cacheable(const char* method);
/* Returns true iff req is a QUERY request carrying a non-empty Content-Type header per RFC 10008 §2. */
bool summa_http_request_validate_query(const SummaHttpRequest* req);

const char* summa_http_status_reason(int status);

SummaHttpParseStatus summa_http_parse_request_headers(
    const char* raw, size_t raw_len, size_t max_header_bytes, SummaHttpRequest* out_req, size_t* out_body_offset);

SummaHttpParseStatus summa_http_parse_request(const char*       raw,
                                              size_t            raw_len,
                                              size_t            max_header_bytes,
                                              size_t            max_body_bytes,
                                              SummaHttpRequest* out_req,
                                              size_t*           out_consumed);

bool summa_http_serialize_response(const SummaHttpResponse* resp, char** out_buf, size_t* out_len);
bool summa_http_serialize_response_ex(const SummaHttpResponse* resp, bool omit_body, char** out_buf, size_t* out_len);

SummaHttpServerConfig summa_http_server_config_default(void);
SummaHttpServer*      summa_http_server_create(const SummaHttpServerConfig* cfg);
bool                  summa_http_server_start(SummaHttpServer* srv);
void                  summa_http_server_stop(SummaHttpServer* srv);
void                  summa_http_server_destroy(SummaHttpServer* srv);
uint16_t              summa_http_server_port(const SummaHttpServer* srv);
bool                  summa_http_server_is_running(const SummaHttpServer* srv);
SummaHttpServerStats  summa_http_server_stats(const SummaHttpServer* srv);

#endif /* SUMMA_HTTP_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_IMPLEMENTATION
#ifndef SUMMA_HTTP_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_IMPLEMENTATION_ONCE

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static char* summa_http_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_http_strdup_lower_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    for (size_t i = 0u; i < n; ++i)
        p[i] = (char)tolower((unsigned char)s[i]);
    p[n] = '\0';
    return p;
}

static bool summa_http_eq_ci(const char* a, const char* b) {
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

static bool summa_http_contains_ci(const char* hay, const char* needle) {
    if (!hay || !needle)
        return false;
    size_t nlen = strlen(needle);
    if (nlen == 0u)
        return true;
    for (size_t i = 0u; hay[i] != '\0'; ++i) {
        size_t j = 0u;
        while (j < nlen && hay[i + j] != '\0' &&
               tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j]))
            ++j;
        if (j == nlen)
            return true;
    }
    return false;
}

void summa_http_request_init(SummaHttpRequest* req) {
    if (!req)
        return;
    memset(req, 0, sizeof(*req));
}

void summa_http_request_free(SummaHttpRequest* req) {
    if (!req)
        return;
    free(req->method);
    free(req->raw_target);
    free(req->path);
    free(req->query);
    free(req->version);
    for (size_t i = 0u; i < req->header_count; ++i) {
        free(req->headers[i].name);
        free(req->headers[i].value);
    }
    free(req->headers);
    free(req->body);
    memset(req, 0, sizeof(*req));
}

const char* summa_http_request_header(const SummaHttpRequest* req, const char* name) {
    if (!req || !name)
        return nullptr;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (summa_http_eq_ci(req->headers[i].name, name))
            return req->headers[i].value;
    }
    return nullptr;
}

size_t
summa_http_request_header_all(const SummaHttpRequest* req, const char* name, const char** out_vals, size_t cap) {
    if (!req || !name)
        return 0u;
    size_t count = 0u;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (summa_http_eq_ci(req->headers[i].name, name)) {
            if (out_vals && count < cap)
                out_vals[count] = req->headers[i].value;
            count++;
        }
    }
    return count;
}

void summa_http_response_init(SummaHttpResponse* resp) {
    if (!resp)
        return;
    memset(resp, 0, sizeof(*resp));
    resp->status = 200;
    resp->body   = summa_http_strdup_n("", 0u);
}

bool summa_http_response_add_header(SummaHttpResponse* resp, const char* name, const char* value) {
    if (!resp || !name || !*name || !value)
        return false;
    char* nk = summa_http_strdup_n(name, strlen(name));
    char* nv = summa_http_strdup_n(value, strlen(value));
    if (!nk || !nv) {
        free(nk);
        free(nv);
        return false;
    }
    SummaHttpHeader* nh = realloc(resp->headers, (resp->header_count + 1u) * sizeof(*nh));
    if (!nh) {
        free(nk);
        free(nv);
        return false;
    }
    resp->headers                           = nh;
    resp->headers[resp->header_count].name  = nk;
    resp->headers[resp->header_count].value = nv;
    resp->header_count++;
    return true;
}

bool summa_http_response_set_header(SummaHttpResponse* resp, const char* name, const char* value) {
    if (!resp || !name || !*name || !value)
        return false;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (summa_http_eq_ci(resp->headers[i].name, name)) {
            char* nv = summa_http_strdup_n(value, strlen(value));
            if (!nv)
                return false;
            free(resp->headers[i].value);
            resp->headers[i].value = nv;
            return true;
        }
    }
    return summa_http_response_add_header(resp, name, value);
}

bool summa_http_response_set_body(SummaHttpResponse* resp, const char* data, size_t len) {
    if (!resp)
        return false;
    char* copy = summa_http_strdup_n(data ? data : "", data ? len : 0u);
    if (!copy)
        return false;
    free(resp->body);
    resp->body     = copy;
    resp->body_len = data ? len : 0u;
    return true;
}

bool summa_http_response_set_body_cstr(SummaHttpResponse* resp, const char* cstr) {
    return summa_http_response_set_body(resp, cstr ? cstr : "", cstr ? strlen(cstr) : 0u);
}

void summa_http_response_free(SummaHttpResponse* resp) {
    if (!resp)
        return;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        free(resp->headers[i].name);
        free(resp->headers[i].value);
    }
    free(resp->headers);
    free(resp->body);
    memset(resp, 0, sizeof(*resp));
}

SummaHttpMethod summa_http_method_parse(const char* method) {
    if (!method)
        return SUMMA_HTTP_METHOD_UNKNOWN;
    if (strcmp(method, "GET") == 0)
        return SUMMA_HTTP_METHOD_GET;
    if (strcmp(method, "HEAD") == 0)
        return SUMMA_HTTP_METHOD_HEAD;
    if (strcmp(method, "POST") == 0)
        return SUMMA_HTTP_METHOD_POST;
    if (strcmp(method, "PUT") == 0)
        return SUMMA_HTTP_METHOD_PUT;
    if (strcmp(method, "DELETE") == 0)
        return SUMMA_HTTP_METHOD_DELETE;
    if (strcmp(method, "CONNECT") == 0)
        return SUMMA_HTTP_METHOD_CONNECT;
    if (strcmp(method, "OPTIONS") == 0)
        return SUMMA_HTTP_METHOD_OPTIONS;
    if (strcmp(method, "TRACE") == 0)
        return SUMMA_HTTP_METHOD_TRACE;
    if (strcmp(method, "PATCH") == 0)
        return SUMMA_HTTP_METHOD_PATCH;
    if (strcmp(method, "QUERY") == 0)
        return SUMMA_HTTP_METHOD_QUERY;
    return SUMMA_HTTP_METHOD_UNKNOWN;
}

const char* summa_http_method_name(SummaHttpMethod method) {
    switch (method) {
    case SUMMA_HTTP_METHOD_GET:
        return "GET";
    case SUMMA_HTTP_METHOD_HEAD:
        return "HEAD";
    case SUMMA_HTTP_METHOD_POST:
        return "POST";
    case SUMMA_HTTP_METHOD_PUT:
        return "PUT";
    case SUMMA_HTTP_METHOD_DELETE:
        return "DELETE";
    case SUMMA_HTTP_METHOD_CONNECT:
        return "CONNECT";
    case SUMMA_HTTP_METHOD_OPTIONS:
        return "OPTIONS";
    case SUMMA_HTTP_METHOD_TRACE:
        return "TRACE";
    case SUMMA_HTTP_METHOD_PATCH:
        return "PATCH";
    case SUMMA_HTTP_METHOD_QUERY:
        return "QUERY";
    case SUMMA_HTTP_METHOD_UNKNOWN:
    default:
        return "";
    }
}

bool summa_http_method_is_safe(const char* method) {
    switch (summa_http_method_parse(method)) {
    case SUMMA_HTTP_METHOD_GET:
    case SUMMA_HTTP_METHOD_HEAD:
    case SUMMA_HTTP_METHOD_OPTIONS:
    case SUMMA_HTTP_METHOD_TRACE:
    case SUMMA_HTTP_METHOD_QUERY:
        return true;
    default:
        return false;
    }
}

bool summa_http_method_is_idempotent(const char* method) {
    switch (summa_http_method_parse(method)) {
    case SUMMA_HTTP_METHOD_GET:
    case SUMMA_HTTP_METHOD_HEAD:
    case SUMMA_HTTP_METHOD_OPTIONS:
    case SUMMA_HTTP_METHOD_TRACE:
    case SUMMA_HTTP_METHOD_PUT:
    case SUMMA_HTTP_METHOD_DELETE:
    case SUMMA_HTTP_METHOD_QUERY:
        return true;
    default:
        return false;
    }
}

bool summa_http_method_is_cacheable(const char* method) {
    switch (summa_http_method_parse(method)) {
    case SUMMA_HTTP_METHOD_GET:
    case SUMMA_HTTP_METHOD_HEAD:
    case SUMMA_HTTP_METHOD_POST:
    case SUMMA_HTTP_METHOD_QUERY:
        return true;
    default:
        return false;
    }
}

bool summa_http_request_validate_query(const SummaHttpRequest* req) {
    if (!req)
        return false;
    if (req->method_kind != SUMMA_HTTP_METHOD_QUERY && !(req->method && strcmp(req->method, "QUERY") == 0))
        return false;
    const char* ct = summa_http_request_header(req, "content-type");
    return ct != nullptr && *ct != '\0';
}

const char* summa_http_status_reason(int status) {
    switch (status) {
    case 100:
        return "Continue";
    case 101:
        return "Switching Protocols";
    case 200:
        return "OK";
    case 201:
        return "Created";
    case 202:
        return "Accepted";
    case 204:
        return "No Content";
    case 206:
        return "Partial Content";
    case 301:
        return "Moved Permanently";
    case 302:
        return "Found";
    case 303:
        return "See Other";
    case 304:
        return "Not Modified";
    case 307:
        return "Temporary Redirect";
    case 308:
        return "Permanent Redirect";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 408:
        return "Request Timeout";
    case 409:
        return "Conflict";
    case 411:
        return "Length Required";
    case 412:
        return "Precondition Failed";
    case 413:
        return "Content Too Large";
    case 414:
        return "URI Too Long";
    case 415:
        return "Unsupported Media Type";
    case 416:
        return "Range Not Satisfiable";
    case 422:
        return "Unprocessable Content";
    case 426:
        return "Upgrade Required";
    case 429:
        return "Too Many Requests";
    case 500:
        return "Internal Server Error";
    case 501:
        return "Not Implemented";
    case 503:
        return "Service Unavailable";
    default:
        return "OK";
    }
}

/* ── Request Parser ───────────────────────────────────────────────────────── */

/* RFC 9110 §5.6.2 token character (`tchar`). */
static bool summa_http_is_tchar(unsigned char c) {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
        return true;
    switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

static bool
summa_http_find_header_end(const char* raw, size_t len, size_t max_hdr, size_t* out_end, size_t* out_sep_len) {
    size_t limit = (max_hdr > 0u && len > max_hdr) ? max_hdr : len;
    for (size_t i = 0u; i < limit; ++i) {
        if (i + 3u < limit && raw[i] == '\r' && raw[i + 1u] == '\n' && raw[i + 2u] == '\r' && raw[i + 3u] == '\n') {
            *out_end     = i;
            *out_sep_len = 4u;
            return true;
        }
        if (i + 1u < limit && raw[i] == '\n' && raw[i + 1u] == '\n') {
            *out_end     = i;
            *out_sep_len = 2u;
            return true;
        }
    }
    return false;
}

static SummaHttpParseStatus summa_http_decode_chunked(const char* raw,
                                                      size_t      avail,
                                                      size_t      max_body_bytes,
                                                      char**      out_body,
                                                      size_t*     out_body_len,
                                                      size_t*     out_consumed) {
    size_t pos  = 0u;
    size_t bcap = 256u;
    size_t blen = 0u;
    char*  buf  = malloc(bcap);
    if (!buf)
        return SUMMA_HTTP_PARSE_ERR_MEM;

    for (;;) {
        size_t line_start = pos;
        size_t line_end   = pos;
        bool   found_nl   = false;
        while (line_end < avail) {
            if (raw[line_end] == '\n') {
                found_nl = true;
                break;
            }
            ++line_end;
        }
        if (!found_nl) {
            free(buf);
            return SUMMA_HTTP_PARSE_INCOMPLETE;
        }
        size_t content_end = (line_end > line_start && raw[line_end - 1u] == '\r') ? (line_end - 1u) : line_end;
        size_t hex_end     = line_start;
        while (hex_end < content_end && raw[hex_end] != ';')
            ++hex_end;
        while (hex_end > line_start && (raw[hex_end - 1u] == ' ' || raw[hex_end - 1u] == '\t'))
            --hex_end;
        if (hex_end == line_start) {
            free(buf);
            return SUMMA_HTTP_PARSE_BAD_REQUEST;
        }
        size_t chunk_sz = 0u;
        for (size_t k = line_start; k < hex_end; ++k) {
            unsigned char c = (unsigned char)raw[k];
            size_t        d = 0u;
            if (c >= '0' && c <= '9')
                d = (size_t)(c - '0');
            else if (c >= 'a' && c <= 'f')
                d = (size_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                d = (size_t)(c - 'A' + 10);
            else {
                free(buf);
                return SUMMA_HTTP_PARSE_BAD_REQUEST;
            }
            if (chunk_sz > (SIZE_MAX - d) / 16u) {
                free(buf);
                return SUMMA_HTTP_PARSE_TOO_LARGE;
            }
            chunk_sz = chunk_sz * 16u + d;
        }
        pos = line_end + 1u;
        if (chunk_sz == 0u) {
            /* Consume empty trailer terminator `\r\n` or `\n` or trailer headers ending with blank line. */
            if (pos >= avail) {
                free(buf);
                return SUMMA_HTTP_PARSE_INCOMPLETE;
            }
            if (raw[pos] == '\r' && pos + 1u < avail && raw[pos + 1u] == '\n') {
                pos += 2u;
            } else if (raw[pos] == '\n') {
                pos += 1u;
            } else {
                size_t dummy_end = 0u, dummy_sep = 0u;
                if (!summa_http_find_header_end(raw + pos, avail - pos, avail - pos, &dummy_end, &dummy_sep)) {
                    free(buf);
                    return SUMMA_HTTP_PARSE_INCOMPLETE;
                }
                pos += dummy_end + dummy_sep;
            }
            break;
        }
        if (max_body_bytes > 0u && (chunk_sz > max_body_bytes || blen + chunk_sz > max_body_bytes)) {
            free(buf);
            return SUMMA_HTTP_PARSE_TOO_LARGE;
        }
        if (avail - pos < chunk_sz + 1u) {
            free(buf);
            return SUMMA_HTTP_PARSE_INCOMPLETE;
        }
        if (blen + chunk_sz + 1u > bcap) {
            size_t ncap = bcap;
            while (ncap < blen + chunk_sz + 1u)
                ncap *= 2u;
            char* nb = realloc(buf, ncap);
            if (!nb) {
                free(buf);
                return SUMMA_HTTP_PARSE_ERR_MEM;
            }
            buf  = nb;
            bcap = ncap;
        }
        memcpy(buf + blen, raw + pos, chunk_sz);
        blen += chunk_sz;
        pos += chunk_sz;
        if (pos < avail && raw[pos] == '\r') {
            if (pos + 1u >= avail) {
                free(buf);
                return SUMMA_HTTP_PARSE_INCOMPLETE;
            }
            if (raw[pos + 1u] != '\n') {
                free(buf);
                return SUMMA_HTTP_PARSE_BAD_REQUEST;
            }
            pos += 2u;
        } else if (pos < avail && raw[pos] == '\n') {
            pos += 1u;
        } else {
            free(buf);
            return SUMMA_HTTP_PARSE_BAD_REQUEST;
        }
    }

    buf[blen]     = '\0';
    *out_body     = buf;
    *out_body_len = blen;
    *out_consumed = pos;
    return SUMMA_HTTP_PARSE_OK;
}

SummaHttpParseStatus summa_http_parse_request_headers(
    const char* raw, size_t raw_len, size_t max_header_bytes, SummaHttpRequest* out_req, size_t* out_body_offset) {
    if (!raw || !out_req)
        return SUMMA_HTTP_PARSE_BAD_REQUEST;
    summa_http_request_init(out_req);
    if (out_body_offset)
        *out_body_offset = 0u;

    size_t hdr_end = 0u;
    size_t sep_len = 0u;
    if (!summa_http_find_header_end(raw, raw_len, max_header_bytes, &hdr_end, &sep_len)) {
        if (max_header_bytes > 0u && raw_len >= max_header_bytes)
            return SUMMA_HTTP_PARSE_TOO_LARGE;
        return SUMMA_HTTP_PARSE_INCOMPLETE;
    }

    for (size_t i = 0u; i < hdr_end; ++i) {
        if (raw[i] == '\0')
            return SUMMA_HTTP_PARSE_BAD_REQUEST;
    }

    /* Request line: METHOD SP TARGET SP VERSION */
    size_t pos   = 0u;
    size_t r_end = pos;
    while (r_end < hdr_end && raw[r_end] != '\n')
        ++r_end;
    size_t rl_len = (r_end > pos && raw[r_end - 1u] == '\r') ? (r_end - 1u) : r_end;

    const char* sp1 = memchr(raw + pos, ' ', rl_len);
    if (!sp1 || sp1 == raw + pos) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_BAD_REQUEST;
    }
    size_t method_len = (size_t)(sp1 - (raw + pos));
    for (size_t i = 0u; i < method_len; ++i) {
        if (!summa_http_is_tchar((unsigned char)raw[pos + i])) {
            summa_http_request_free(out_req);
            return SUMMA_HTTP_PARSE_BAD_REQUEST;
        }
    }
    const char* tgt_start = sp1 + 1;
    size_t      rem       = rl_len - method_len - 1u;
    const char* sp2       = memchr(tgt_start, ' ', rem);
    if (!sp2 || sp2 == tgt_start) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_BAD_REQUEST;
    }
    size_t      tgt_len   = (size_t)(sp2 - tgt_start);
    const char* ver_start = sp2 + 1;
    size_t      ver_len   = (size_t)((raw + rl_len) - ver_start);
    if (ver_len < 6u || strncmp(ver_start, "HTTP/", 5u) != 0 || memchr(ver_start, ' ', ver_len) != nullptr) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_BAD_REQUEST;
    }

    out_req->method     = summa_http_strdup_n(raw + pos, method_len);
    out_req->raw_target = summa_http_strdup_n(tgt_start, tgt_len);
    out_req->version    = summa_http_strdup_n(ver_start, ver_len);
    if (!out_req->method || !out_req->raw_target || !out_req->version) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_ERR_MEM;
    }
    out_req->method_kind = summa_http_method_parse(out_req->method);
    const char* q        = memchr(tgt_start, '?', tgt_len);
    if (q) {
        size_t plen    = (size_t)(q - tgt_start);
        out_req->path  = summa_http_strdup_n(tgt_start, plen);
        out_req->query = summa_http_strdup_n(q + 1, tgt_len - plen - 1u);
    } else {
        out_req->path  = summa_http_strdup_n(tgt_start, tgt_len);
        out_req->query = summa_http_strdup_n("", 0u);
    }
    if (!out_req->path || !out_req->query) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_ERR_MEM;
    }

    /* Header lines */
    pos          = (r_end < hdr_end) ? (r_end + 1u) : hdr_end;
    size_t h_cap = 0u;
    while (pos < hdr_end) {
        size_t le = pos;
        while (le < hdr_end && raw[le] != '\n')
            ++le;
        size_t line_end = (le > pos && raw[le - 1u] == '\r') ? (le - 1u) : le;
        if (line_end > pos) {
            const char* colon = memchr(raw + pos, ':', line_end - pos);
            if (!colon || colon == raw + pos) {
                summa_http_request_free(out_req);
                return SUMMA_HTTP_PARSE_BAD_REQUEST;
            }
            size_t klen = (size_t)(colon - (raw + pos));
            size_t vs   = (size_t)((colon + 1) - raw);
            size_t ve   = line_end;
            while (vs < ve && (raw[vs] == ' ' || raw[vs] == '\t'))
                ++vs;
            while (ve > vs && (raw[ve - 1u] == ' ' || raw[ve - 1u] == '\t'))
                --ve;

            if (out_req->header_count == h_cap) {
                size_t           nc = h_cap ? h_cap * 2u : 8u;
                SummaHttpHeader* nh = realloc(out_req->headers, nc * sizeof(*nh));
                if (!nh) {
                    summa_http_request_free(out_req);
                    return SUMMA_HTTP_PARSE_ERR_MEM;
                }
                out_req->headers = nh;
                h_cap            = nc;
            }
            char* hk = summa_http_strdup_lower_n(raw + pos, klen);
            char* hv = summa_http_strdup_n(raw + vs, ve - vs);
            if (!hk || !hv) {
                free(hk);
                free(hv);
                summa_http_request_free(out_req);
                return SUMMA_HTTP_PARSE_ERR_MEM;
            }
            out_req->headers[out_req->header_count].name  = hk;
            out_req->headers[out_req->header_count].value = hv;
            out_req->header_count++;
        }
        pos = (le < hdr_end) ? (le + 1u) : hdr_end;
    }

    if (out_body_offset)
        *out_body_offset = hdr_end + sep_len;
    return SUMMA_HTTP_PARSE_OK;
}

SummaHttpParseStatus summa_http_parse_request(const char*       raw,
                                              size_t            raw_len,
                                              size_t            max_header_bytes,
                                              size_t            max_body_bytes,
                                              SummaHttpRequest* out_req,
                                              size_t*           out_consumed) {
    if (out_consumed)
        *out_consumed = 0u;
    size_t               body_off = 0u;
    SummaHttpParseStatus hst = summa_http_parse_request_headers(raw, raw_len, max_header_bytes, out_req, &body_off);
    if (hst != SUMMA_HTTP_PARSE_OK)
        return hst;

    const char* te = summa_http_request_header(out_req, "transfer-encoding");
    const char* cl = summa_http_request_header(out_req, "content-length");

    if (te && summa_http_contains_ci(te, "chunked")) {
        size_t               chunk_consumed = 0u;
        SummaHttpParseStatus cst            = summa_http_decode_chunked(
            raw + body_off, raw_len - body_off, max_body_bytes, &out_req->body, &out_req->body_len, &chunk_consumed);
        if (cst != SUMMA_HTTP_PARSE_OK) {
            summa_http_request_free(out_req);
            return cst;
        }
        if (out_consumed)
            *out_consumed = body_off + chunk_consumed;
        return SUMMA_HTTP_PARSE_OK;
    }

    size_t content_len = 0u;
    if (cl && *cl) {
        for (const char* p = cl; *p != '\0'; ++p) {
            if (!isdigit((unsigned char)*p)) {
                summa_http_request_free(out_req);
                return SUMMA_HTTP_PARSE_BAD_REQUEST;
            }
            size_t d = (size_t)(*p - '0');
            if (content_len > (SIZE_MAX - d) / 10u) {
                summa_http_request_free(out_req);
                return SUMMA_HTTP_PARSE_TOO_LARGE;
            }
            content_len = content_len * 10u + d;
        }
        if (max_body_bytes > 0u && content_len > max_body_bytes) {
            summa_http_request_free(out_req);
            return SUMMA_HTTP_PARSE_TOO_LARGE;
        }
    }

    if (raw_len - body_off < content_len) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_INCOMPLETE;
    }
    out_req->body     = summa_http_strdup_n(raw + body_off, content_len);
    out_req->body_len = content_len;
    if (!out_req->body) {
        summa_http_request_free(out_req);
        return SUMMA_HTTP_PARSE_ERR_MEM;
    }
    if (out_consumed)
        *out_consumed = body_off + content_len;
    return SUMMA_HTTP_PARSE_OK;
}

/* ── Response Serializer ──────────────────────────────────────────────────── */

static void summa_http_append_sanitized(char* dst, size_t* io_w, const char* s) {
    for (size_t i = 0u; s && s[i] != '\0'; ++i) {
        char c         = s[i];
        dst[(*io_w)++] = (c == '\r' || c == '\n') ? ' ' : c;
    }
}

static bool summa_http_serialize_response_internal(const SummaHttpResponse* resp,
                                                   bool                     omit_body,
                                                   bool                     keep_alive,
                                                   int                      ka_timeout_sec,
                                                   uint32_t                 ka_max_rem,
                                                   char**                   out_buf,
                                                   size_t*                  out_len) {
    if (!resp || !out_buf)
        return false;
    int         status         = (resp->status >= 100 && resp->status <= 599) ? resp->status : 200;
    const char* reason         = summa_http_status_reason(status);
    bool        no_body_status = (status >= 100 && status <= 199) || status == 204 || status == 304;
    bool        write_body     = !omit_body && !no_body_status;

    bool   has_cl   = false;
    bool   has_conn = false;
    bool   has_ka   = false;
    bool   has_te   = false;
    size_t hdr_sz   = 128u;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        const char* k = resp->headers[i].name;
        const char* v = resp->headers[i].value;
        if (!k || !v)
            continue;
        if (summa_http_eq_ci(k, "content-length"))
            has_cl = true;
        if (summa_http_eq_ci(k, "connection"))
            has_conn = true;
        if (summa_http_eq_ci(k, "keep-alive"))
            has_ka = true;
        if (summa_http_eq_ci(k, "transfer-encoding"))
            has_te = true;
        hdr_sz += strlen(k) + strlen(v) + 4u;
    }

    size_t blen           = resp->body ? resp->body_len : 0u;
    size_t body_write_len = (write_body && resp->body) ? blen : 0u;
    size_t cap            = hdr_sz + 256u + body_write_len + 1u;
    char*  buf            = malloc(cap);
    if (!buf)
        return false;

    size_t w = (size_t)snprintf(buf, cap, "HTTP/1.1 %d %s\r\n", status, reason);
    for (size_t i = 0u; i < resp->header_count; ++i) {
        const char* k = resp->headers[i].name;
        const char* v = resp->headers[i].value;
        if (!k || !v)
            continue;
        summa_http_append_sanitized(buf, &w, k);
        buf[w++] = ':';
        buf[w++] = ' ';
        summa_http_append_sanitized(buf, &w, v);
        buf[w++] = '\r';
        buf[w++] = '\n';
    }
    if (!has_cl && !has_te && !(status >= 100 && status <= 199) && status != 204)
        w += (size_t)snprintf(buf + w, cap - w, "Content-Length: %zu\r\n", blen);
    if (!has_conn) {
        if (keep_alive) {
            w += (size_t)snprintf(buf + w, cap - w, "Connection: keep-alive\r\n");
            if (!has_ka && ka_timeout_sec > 0) {
                if (ka_max_rem > 0u) {
                    w += (size_t)snprintf(
                        buf + w, cap - w, "Keep-Alive: timeout=%d, max=%u\r\n", ka_timeout_sec, ka_max_rem);
                } else {
                    w += (size_t)snprintf(buf + w, cap - w, "Keep-Alive: timeout=%d\r\n", ka_timeout_sec);
                }
            }
        } else {
            w += (size_t)snprintf(buf + w, cap - w, "Connection: close\r\n");
        }
    }
    buf[w++] = '\r';
    buf[w++] = '\n';
    if (body_write_len > 0u) {
        memcpy(buf + w, resp->body, body_write_len);
        w += body_write_len;
    }
    buf[w]   = '\0';
    *out_buf = buf;
    if (out_len)
        *out_len = w;
    return true;
}

bool summa_http_serialize_response_ex(const SummaHttpResponse* resp, bool omit_body, char** out_buf, size_t* out_len) {
    return summa_http_serialize_response_internal(resp, omit_body, false, 0, 0u, out_buf, out_len);
}

bool summa_http_serialize_response(const SummaHttpResponse* resp, char** out_buf, size_t* out_len) {
    return summa_http_serialize_response_ex(resp, false, out_buf, out_len);
}

/* ── Server & Socket Runtime ──────────────────────────────────────────────── */

#if SUMMA_WP_C11_THREADS
typedef thrd_t summa_http_thread_t;
typedef mtx_t  summa_http_mutex_t;
#define SUMMA_HTTP_THREAD_RET int
#define SUMMA_HTTP_THREAD_EXIT 0
#else
typedef pthread_t       summa_http_thread_t;
typedef pthread_mutex_t summa_http_mutex_t;
#define SUMMA_HTTP_THREAD_RET void*
#define SUMMA_HTTP_THREAD_EXIT nullptr
#endif

static bool summa_http_mu_init(summa_http_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    return mtx_init(mu, mtx_plain) == thrd_success;
#else
    return pthread_mutex_init(mu, nullptr) == 0;
#endif
}

static void summa_http_mu_destroy(summa_http_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_destroy(mu);
#else
    pthread_mutex_destroy(mu);
#endif
}

static void summa_http_mu_lock(summa_http_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_lock(mu);
#else
    pthread_mutex_lock(mu);
#endif
}

static void summa_http_mu_unlock(summa_http_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_unlock(mu);
#else
    pthread_mutex_unlock(mu);
#endif
}

static int64_t summa_http_now_ms(void) {
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000L);
}

static void summa_http_set_nonblock(int fd, bool nonblock) {
    if (fd < 0)
        return;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0)
        return;
    if (nonblock) {
        if (!(fl & O_NONBLOCK))
            fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    } else {
        if (fl & O_NONBLOCK)
            fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    }
}

typedef struct SummaHttpKaReturn {
    int      fd;
    char     remote[64];
    char*    leftover;
    size_t   leftover_len;
    uint32_t requests_served;
} SummaHttpKaReturn;

struct SummaHttpServer {
    SummaHttpServerConfig cfg;
    SummaWorkerPool*      pool;
    int                   listen_fd;
    int                   wake_pipe[2];
    uint16_t              bound_port;
    atomic_bool           running;
    atomic_bool           stop_requested;
    bool                  thread_started;
    summa_http_thread_t   accept_thread;

    summa_http_mutex_t ka_mtx;
    bool               ka_mtx_init;
    bool               ka_accepting;
    SummaHttpKaReturn* ka_queue;
    size_t             ka_queue_len;
    size_t             ka_queue_cap;

    atomic_uint_fast64_t connections_accepted;
    atomic_uint_fast64_t requests_handled;
    atomic_uint_fast64_t bad_requests;
    atomic_uint_fast64_t overloaded_503;
    atomic_uint_fast64_t keep_alive_reuses;
    atomic_uint_fast64_t active_idle_keepalive;
};

typedef struct SummaHttpWorkItem {
    SummaHttpServer* srv;
    int              client_fd;
    SummaHttpRequest req;
    char             remote[64];
    char*            body_prefix;
    size_t           body_prefix_len;
    char*            leftover;
    size_t           leftover_len;
    uint32_t         requests_served;
} SummaHttpWorkItem;

static bool summa_http_send_all(int fd, const char* data, size_t len) {
    size_t sent = 0u;
    while (sent < len) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        ssize_t n = send(fd, data + sent, len - sent, flags);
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

int summa_http_conn_hijack(SummaHttpConn* conn) {
    if (!conn || conn->client_fd < 0)
        return -1;
    int fd          = conn->client_fd;
    conn->hijacked  = true;
    conn->client_fd = -1;
    return fd;
}

bool summa_http_conn_send_100_continue(SummaHttpConn* conn) {
    if (!conn || conn->client_fd < 0 || !conn->req)
        return false;
    if (conn->sent_100_continue)
        return true;
    if (!conn->req->version || strcmp(conn->req->version, "HTTP/1.1") != 0)
        return true;
    bool wants_100 = false;
    for (size_t i = 0u; i < conn->req->header_count; ++i) {
        if (summa_http_eq_ci(conn->req->headers[i].name, "expect") &&
            summa_http_contains_ci(conn->req->headers[i].value, "100-continue")) {
            wants_100 = true;
            break;
        }
    }
    if (!wants_100)
        return true;
    static const char CONT[] = "HTTP/1.1 100 Continue\r\n\r\n";
    if (!summa_http_send_all(conn->client_fd, CONT, sizeof(CONT) - 1u))
        return false;
    conn->sent_100_continue = true;
    return true;
}

static void summa_http_send_simple_error(int fd, int status, const char* msg) {
    SummaHttpResponse resp;
    summa_http_response_init(&resp);
    resp.status = status;
    summa_http_response_set_header(&resp, "Content-Type", "text/plain; charset=utf-8");
    summa_http_response_set_body_cstr(&resp, msg ? msg : summa_http_status_reason(status));
    char*  raw = nullptr;
    size_t len = 0u;
    if (summa_http_serialize_response(&resp, &raw, &len)) {
        summa_http_send_all(fd, raw, len);
        free(raw);
    }
    summa_http_response_free(&resp);
}

static bool summa_http_slice_eq_ci(const char* a, size_t alen, const char* b) {
    size_t blen = strlen(b);
    if (alen != blen)
        return false;
    for (size_t i = 0u; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static bool summa_http_header_has_token_ci(const char* val, const char* token) {
    if (!val || !token || !*token)
        return false;
    size_t i = 0u;
    while (val[i] != '\0') {
        while (val[i] == ',' || val[i] == ' ' || val[i] == '\t')
            ++i;
        size_t start = i;
        while (val[i] != '\0' && val[i] != ',')
            ++i;
        size_t end = i;
        while (end > start && (val[end - 1u] == ' ' || val[end - 1u] == '\t'))
            --end;
        if (end > start && summa_http_slice_eq_ci(val + start, end - start, token))
            return true;
    }
    return false;
}

static bool summa_http_req_has_conn_token(const SummaHttpRequest* req, const char* token) {
    if (!req || !token)
        return false;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (summa_http_eq_ci(req->headers[i].name, "connection") &&
            summa_http_header_has_token_ci(req->headers[i].value, token))
            return true;
    }
    return false;
}

static bool summa_http_resp_has_conn_token(const SummaHttpResponse* resp, const char* token) {
    if (!resp || !token)
        return false;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (summa_http_eq_ci(resp->headers[i].name, "connection") &&
            summa_http_header_has_token_ci(resp->headers[i].value, token))
            return true;
    }
    return false;
}

static bool summa_http_resp_has_header(const SummaHttpResponse* resp, const char* name) {
    if (!resp || !name)
        return false;
    for (size_t i = 0u; i < resp->header_count; ++i) {
        if (summa_http_eq_ci(resp->headers[i].name, name))
            return true;
    }
    return false;
}

static bool summa_http_request_has_body(const SummaHttpRequest* req) {
    if (!req)
        return false;
    if (summa_http_request_header(req, "transfer-encoding") != nullptr)
        return true;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (!summa_http_eq_ci(req->headers[i].name, "content-length"))
            continue;
        const char* cl = req->headers[i].value;
        if (!cl || !*cl)
            return true;
        for (const char* p = cl; *p != '\0'; ++p) {
            if (!isdigit((unsigned char)*p) || *p != '0')
                return true;
        }
    }
    return false;
}

static bool summa_http_should_keep_alive(const SummaHttpServer*   srv,
                                         const SummaHttpRequest*  req,
                                         const SummaHttpResponse* resp,
                                         uint32_t                 next_served) {
    if (!srv || !req || !resp || !srv->cfg.keep_alive || atomic_load(&srv->stop_requested))
        return false;
    if (resp->status == 101)
        return false;
    if (srv->cfg.keep_alive_max_requests > 0u && next_served >= srv->cfg.keep_alive_max_requests)
        return false;

    size_t te_cnt = summa_http_request_header_all(req, "transfer-encoding", nullptr, 0u);
    size_t cl_cnt = summa_http_request_header_all(req, "content-length", nullptr, 0u);
    if ((te_cnt > 0u && cl_cnt > 0u) || cl_cnt > 1u)
        return false;

    if (summa_http_req_has_conn_token(req, "close"))
        return false;

    bool is_http11    = (req->version && strcmp(req->version, "HTTP/1.1") == 0);
    bool is_http10    = (req->version && strcmp(req->version, "HTTP/1.0") == 0);
    bool client_wants = is_http11 || (is_http10 && summa_http_req_has_conn_token(req, "keep-alive"));
    if (!client_wants)
        return false;

    if (summa_http_resp_has_conn_token(resp, "close") || summa_http_resp_has_header(resp, "transfer-encoding"))
        return false;

    return true;
}

static bool summa_http_return_keepalive(
    SummaHttpServer* srv, int fd, const char* remote, char* leftover, size_t leftover_len, uint32_t requests_served) {
    if (!srv || fd < 0) {
        free(leftover);
        return false;
    }
    summa_http_set_nonblock(fd, true);

    bool queued = false;
    summa_http_mu_lock(&srv->ka_mtx);
    if (srv->ka_accepting && !atomic_load(&srv->stop_requested)) {
        if (srv->ka_queue_len == srv->ka_queue_cap) {
            size_t             ncap = srv->ka_queue_cap ? (srv->ka_queue_cap * 2u) : 16u;
            SummaHttpKaReturn* nq   = realloc(srv->ka_queue, ncap * sizeof(*nq));
            if (nq) {
                srv->ka_queue     = nq;
                srv->ka_queue_cap = ncap;
            }
        }
        if (srv->ka_queue_len < srv->ka_queue_cap) {
            SummaHttpKaReturn* dst = &srv->ka_queue[srv->ka_queue_len++];
            dst->fd                = fd;
            snprintf(dst->remote, sizeof(dst->remote), "%s", remote ? remote : "unknown");
            dst->leftover        = leftover;
            dst->leftover_len    = leftover_len;
            dst->requests_served = requests_served;
            queued               = true;
            if (srv->wake_pipe[1] >= 0) {
                char    b = 1;
                ssize_t r = write(srv->wake_pipe[1], &b, 1u);
                (void)r;
            }
        }
    }
    summa_http_mu_unlock(&srv->ka_mtx);

    if (!queued) {
        close(fd);
        free(leftover);
        return false;
    }
    return true;
}

static bool summa_http_send_and_maybe_reuse(SummaHttpServer*         srv,
                                            int*                     io_fd,
                                            const char*              remote,
                                            const SummaHttpRequest*  req,
                                            const SummaHttpResponse* resp,
                                            bool                     can_reuse,
                                            uint32_t                 next_served,
                                            char*                    leftover_owned,
                                            size_t                   leftover_len) {
    bool     omit_body = (req->method_kind == SUMMA_HTTP_METHOD_HEAD);
    int      ka_sec    = can_reuse ? ((srv->cfg.keep_alive_timeout_ms + 999) / 1000) : 0;
    uint32_t ka_rem    = (can_reuse && srv->cfg.keep_alive_max_requests > next_served)
                             ? (srv->cfg.keep_alive_max_requests - next_served)
                             : 0u;
    char*    wire      = nullptr;
    size_t   wire_len  = 0u;
    bool     sent_ok   = false;
    if (summa_http_serialize_response_internal(resp, omit_body, can_reuse, ka_sec, ka_rem, &wire, &wire_len)) {
        sent_ok = summa_http_send_all(*io_fd, wire, wire_len);
        free(wire);
    }
    atomic_fetch_add(&srv->requests_handled, 1u);
    if (next_served > 1u)
        atomic_fetch_add(&srv->keep_alive_reuses, 1u);

    if (can_reuse && sent_ok &&
        summa_http_return_keepalive(srv, *io_fd, remote, leftover_owned, leftover_len, next_served)) {
        *io_fd = -1;
        return true;
    }
    free(leftover_owned);
    return false;
}

static void summa_http_worker_job(void* raw_item, uint32_t worker_id, void* worker_tls) {
    SummaHttpWorkItem* item        = raw_item;
    SummaHttpServer*   srv         = item->srv;
    uint32_t           next_served = item->requests_served + 1u;

    SummaHttpResponse resp;
    summa_http_response_init(&resp);

    if (srv->cfg.stream_handler) {
        SummaHttpConn conn = {
            .client_fd         = item->client_fd,
            .req               = &item->req,
            .body_prefix       = item->body_prefix,
            .body_prefix_len   = item->body_prefix_len,
            .body_prefix_pos   = 0u,
            .stop_requested    = &srv->stop_requested,
            .hijacked          = false,
            .response_sent     = false,
            .sent_100_continue = false,
            .read_timeout_ms   = srv->cfg.read_timeout_ms,
            .max_body_bytes    = srv->cfg.max_body_bytes,
            .body_drained      = false,
        };
        srv->cfg.stream_handler(&conn, &resp, worker_id, worker_tls, srv->cfg.handler_userdata);
        if (!conn.hijacked && !conn.response_sent && conn.client_fd >= 0) {
            bool   can_reuse = (!summa_http_request_has_body(&item->req) || conn.body_drained) &&
                               summa_http_should_keep_alive(srv, &item->req, &resp, next_served);
            char*  rem_buf   = nullptr;
            size_t rem_len   = 0u;
            if (can_reuse && item->body_prefix && conn.body_prefix_pos < item->body_prefix_len) {
                rem_len = item->body_prefix_len - conn.body_prefix_pos;
                rem_buf = summa_http_strdup_n(item->body_prefix + conn.body_prefix_pos, rem_len);
                if (!rem_buf) {
                    rem_len   = 0u;
                    can_reuse = false;
                }
            }
            (void)summa_http_send_and_maybe_reuse(
                srv, &conn.client_fd, item->remote, &item->req, &resp, can_reuse, next_served, rem_buf, rem_len);
        } else {
            atomic_fetch_add(&srv->requests_handled, 1u);
            if (item->requests_served > 0u)
                atomic_fetch_add(&srv->keep_alive_reuses, 1u);
        }

        summa_http_response_free(&resp);
        summa_http_request_free(&item->req);
        if (!conn.hijacked && conn.client_fd >= 0)
            close(conn.client_fd);
        free(item->body_prefix);
        free(item->leftover);
        free(item);
        return;
    }

    if (srv->cfg.handler) {
        srv->cfg.handler(&item->req, &resp, worker_id, worker_tls, srv->cfg.handler_userdata);
    } else {
        resp.status = 501;
        summa_http_response_set_body_cstr(&resp, "No handler configured\n");
    }

    bool   can_reuse   = summa_http_should_keep_alive(srv, &item->req, &resp, next_served);
    char*  rem_buf     = item->leftover;
    size_t rem_len     = item->leftover_len;
    item->leftover     = nullptr;
    item->leftover_len = 0u;
    (void)summa_http_send_and_maybe_reuse(
        srv, &item->client_fd, item->remote, &item->req, &resp, can_reuse, next_served, rem_buf, rem_len);

    summa_http_response_free(&resp);
    summa_http_request_free(&item->req);
    if (item->client_fd >= 0)
        close(item->client_fd);
    free(item->body_prefix);
    free(item->leftover);
    free(item);
}

static bool summa_http_slice_contains_ci(const char* hay, size_t hlen, const char* needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0u)
        return true;
    if (hlen < nlen)
        return false;
    for (size_t i = 0u; i + nlen <= hlen; ++i) {
        size_t j = 0u;
        while (j < nlen && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j]))
            ++j;
        if (j == nlen)
            return true;
    }
    return false;
}

static bool summa_http_headers_expect_100_continue(const char* raw, size_t hdr_end) {
    if (!raw || hdr_end == 0u)
        return false;
    size_t r_end = 0u;
    while (r_end < hdr_end && raw[r_end] != '\n')
        ++r_end;
    size_t rl_len = (r_end > 0u && raw[r_end - 1u] == '\r') ? (r_end - 1u) : r_end;
    if (rl_len < 9u || raw[rl_len - 9u] != ' ' || memcmp(raw + rl_len - 8u, "HTTP/1.1", 8u) != 0)
        return false;

    size_t pos = (r_end < hdr_end) ? (r_end + 1u) : hdr_end;
    while (pos < hdr_end) {
        size_t le = pos;
        while (le < hdr_end && raw[le] != '\n')
            ++le;
        size_t line_end = (le > pos && raw[le - 1u] == '\r') ? (le - 1u) : le;
        if (line_end > pos) {
            const char* colon = memchr(raw + pos, ':', line_end - pos);
            if (colon && colon > raw + pos) {
                size_t klen = (size_t)(colon - (raw + pos));
                if (summa_http_slice_eq_ci(raw + pos, klen, "expect")) {
                    size_t vs = (size_t)((colon + 1) - raw);
                    size_t ve = line_end;
                    while (vs < ve && (raw[vs] == ' ' || raw[vs] == '\t'))
                        ++vs;
                    while (ve > vs && (raw[ve - 1u] == ' ' || raw[ve - 1u] == '\t'))
                        --ve;
                    if (summa_http_slice_contains_ci(raw + vs, ve - vs, "100-continue"))
                        return true;
                }
            }
        }
        pos = (le < hdr_end) ? (le + 1u) : hdr_end;
    }
    return false;
}

typedef struct SummaHttpPendingConn {
    int      fd;
    char     remote[64];
    char*    buf;
    size_t   used;
    size_t   cap;
    int64_t  deadline_ms;
    bool     is_idle_keepalive;
    bool     sent_100_continue;
    uint32_t requests_served;
} SummaHttpPendingConn;

typedef struct SummaHttpAcceptLoopState {
    SummaHttpPendingConn* conns;
    size_t                count;
    size_t                cap;
    struct pollfd*        pfds;
    size_t                pfds_cap;
    size_t                max_pending;
} SummaHttpAcceptLoopState;

static void summa_http_pending_remove(SummaHttpAcceptLoopState* st, size_t idx, bool close_fd) {
    SummaHttpPendingConn* c = &st->conns[idx];
    if (close_fd && c->fd >= 0)
        close(c->fd);
    free(c->buf);
    if (idx + 1u < st->count)
        st->conns[idx] = st->conns[st->count - 1u];
    st->count--;
}

static bool summa_http_pending_add(SummaHttpAcceptLoopState* st, const SummaHttpPendingConn* entry, size_t* out_idx) {
    if (st->count == st->cap) {
        size_t                ncap = st->cap ? (st->cap * 2u) : 32u;
        SummaHttpPendingConn* nc   = realloc(st->conns, ncap * sizeof(*nc));
        if (!nc)
            return false;
        st->conns = nc;
        st->cap   = ncap;
    }
    size_t need_pfds = st->count + 3u;
    if (need_pfds > st->pfds_cap) {
        size_t npcap = st->pfds_cap ? (st->pfds_cap * 2u) : 64u;
        while (npcap < need_pfds)
            npcap *= 2u;
        struct pollfd* np = realloc(st->pfds, npcap * sizeof(*np));
        if (!np)
            return false;
        st->pfds     = np;
        st->pfds_cap = npcap;
    }
    st->conns[st->count] = *entry;
    if (out_idx)
        *out_idx = st->count;
    st->count++;
    return true;
}

static size_t summa_http_count_idle(const SummaHttpAcceptLoopState* st) {
    size_t idle = 0u;
    for (size_t i = 0u; i < st->count; ++i) {
        if (st->conns[i].is_idle_keepalive)
            idle++;
    }
    return idle;
}

static void summa_http_evict_oldest_idle(SummaHttpAcceptLoopState* st) {
    size_t  victim = SIZE_MAX;
    int64_t oldest = INT64_MAX;
    for (size_t i = 0u; i < st->count; ++i) {
        if (st->conns[i].is_idle_keepalive && st->conns[i].deadline_ms < oldest) {
            oldest = st->conns[i].deadline_ms;
            victim = i;
        }
    }
    if (victim != SIZE_MAX)
        summa_http_pending_remove(st, victim, true);
}

static void
summa_http_try_dispatch(SummaHttpServer* srv, SummaHttpAcceptLoopState* st, size_t idx, bool* out_removed) {
    *out_removed            = false;
    SummaHttpPendingConn* c = &st->conns[idx];
    if (!c->buf || c->used == 0u)
        return;

    SummaHttpRequest req;
    summa_http_request_init(&req);
    size_t               consumed = 0u;
    size_t               body_off = 0u;
    SummaHttpParseStatus pst      = SUMMA_HTTP_PARSE_INCOMPLETE;
    if (srv->cfg.stream_handler) {
        pst = summa_http_parse_request_headers(c->buf, c->used, srv->cfg.max_header_bytes, &req, &body_off);
    } else {
        pst = summa_http_parse_request(
            c->buf, c->used, srv->cfg.max_header_bytes, srv->cfg.max_body_bytes, &req, &consumed);
    }

    if (pst == SUMMA_HTTP_PARSE_INCOMPLETE) {
        if (!srv->cfg.stream_handler && !c->sent_100_continue) {
            size_t hdr_end = 0u, sep_len = 0u;
            if (summa_http_find_header_end(c->buf, c->used, srv->cfg.max_header_bytes, &hdr_end, &sep_len) &&
                summa_http_headers_expect_100_continue(c->buf, hdr_end)) {
                c->sent_100_continue     = true;
                static const char CONT[] = "HTTP/1.1 100 Continue\r\n\r\n";
                (void)summa_http_send_all(c->fd, CONT, sizeof(CONT) - 1u);
            }
        }
        return;
    }

    if (pst != SUMMA_HTTP_PARSE_OK) {
        atomic_fetch_add(&srv->bad_requests, 1u);
        if (pst == SUMMA_HTTP_PARSE_TOO_LARGE)
            summa_http_send_simple_error(c->fd, 413, "Content Too Large\n");
        else if (pst == SUMMA_HTTP_PARSE_BAD_REQUEST)
            summa_http_send_simple_error(c->fd, 400, "Bad Request\n");
        else
            summa_http_send_simple_error(c->fd, 500, "Out of memory\n");
        summa_http_request_free(&req);
        summa_http_pending_remove(st, idx, true);
        *out_removed = true;
        return;
    }

    SummaHttpWorkItem* item = calloc(1u, sizeof(*item));
    if (!item) {
        summa_http_request_free(&req);
        summa_http_send_simple_error(c->fd, 500, "Out of memory\n");
        summa_http_pending_remove(st, idx, true);
        *out_removed = true;
        return;
    }
    item->srv             = srv;
    item->client_fd       = c->fd;
    item->req             = req;
    item->requests_served = c->requests_served;
    snprintf(item->remote, sizeof(item->remote), "%s", c->remote);
    snprintf(item->req.remote_addr, sizeof(item->req.remote_addr), "%s", c->remote);

    if (srv->cfg.stream_handler) {
        if (c->used > body_off) {
            size_t rem        = c->used - body_off;
            item->body_prefix = summa_http_strdup_n(c->buf + body_off, rem);
            if (!item->body_prefix) {
                summa_http_request_free(&item->req);
                free(item);
                summa_http_send_simple_error(c->fd, 500, "Out of memory\n");
                summa_http_pending_remove(st, idx, true);
                *out_removed = true;
                return;
            }
            item->body_prefix_len = rem;
        }
        summa_http_set_nonblock(c->fd, false);
    } else if (srv->cfg.keep_alive && c->used > consumed) {
        size_t rem     = c->used - consumed;
        item->leftover = summa_http_strdup_n(c->buf + consumed, rem);
        if (!item->leftover) {
            summa_http_request_free(&item->req);
            free(item);
            summa_http_send_simple_error(c->fd, 500, "Out of memory\n");
            summa_http_pending_remove(st, idx, true);
            *out_removed = true;
            return;
        }
        item->leftover_len = rem;
    }

    if (!summa_worker_pool_submit(srv->pool, summa_http_worker_job, item, nullptr, SUMMA_WP_PRIO_NORMAL)) {
        atomic_fetch_add(&srv->overloaded_503, 1u);
        summa_http_send_simple_error(c->fd, 503, "Service Unavailable\n");
        summa_http_request_free(&item->req);
        free(item->body_prefix);
        free(item->leftover);
        free(item);
        summa_http_pending_remove(st, idx, true);
        *out_removed = true;
        return;
    }

    summa_http_pending_remove(st, idx, false);
    *out_removed = true;
}

static void summa_http_drain_ka_queue(SummaHttpServer* srv, SummaHttpAcceptLoopState* st, int64_t now_ms) {
    SummaHttpKaReturn* local     = nullptr;
    size_t             local_len = 0u;

    summa_http_mu_lock(&srv->ka_mtx);
    if (srv->ka_queue_len > 0u) {
        local             = srv->ka_queue;
        local_len         = srv->ka_queue_len;
        srv->ka_queue     = nullptr;
        srv->ka_queue_len = 0u;
        srv->ka_queue_cap = 0u;
    }
    summa_http_mu_unlock(&srv->ka_mtx);

    int read_ms = srv->cfg.read_timeout_ms > 0 ? srv->cfg.read_timeout_ms : 5000;
    int ka_ms   = srv->cfg.keep_alive_timeout_ms > 0 ? srv->cfg.keep_alive_timeout_ms : 5000;

    for (size_t i = 0u; i < local_len; ++i) {
        SummaHttpKaReturn* ret = &local[i];
        if (atomic_load(&srv->stop_requested)) {
            if (ret->fd >= 0)
                close(ret->fd);
            free(ret->leftover);
            continue;
        }
        if (ret->leftover_len == 0u) {
            if (srv->cfg.max_idle_connections == 0u) {
                if (ret->fd >= 0)
                    close(ret->fd);
                free(ret->leftover);
                continue;
            }
            while (summa_http_count_idle(st) >= srv->cfg.max_idle_connections)
                summa_http_evict_oldest_idle(st);

            SummaHttpPendingConn entry = {
                .fd                = ret->fd,
                .buf               = nullptr,
                .used              = 0u,
                .cap               = 0u,
                .deadline_ms       = now_ms + (int64_t)ka_ms,
                .is_idle_keepalive = true,
                .sent_100_continue = false,
                .requests_served   = ret->requests_served,
            };
            snprintf(entry.remote, sizeof(entry.remote), "%s", ret->remote);
            free(ret->leftover);
            if (!summa_http_pending_add(st, &entry, nullptr)) {
                if (entry.fd >= 0)
                    close(entry.fd);
            }
        } else {
            size_t buf_cap = (ret->leftover_len > 4096u) ? ret->leftover_len : 4096u;
            char*  buf     = malloc(buf_cap);
            if (!buf) {
                if (ret->fd >= 0)
                    close(ret->fd);
                free(ret->leftover);
                continue;
            }
            memcpy(buf, ret->leftover, ret->leftover_len);
            free(ret->leftover);

            SummaHttpPendingConn entry = {
                .fd                = ret->fd,
                .buf               = buf,
                .used              = ret->leftover_len,
                .cap               = buf_cap,
                .deadline_ms       = now_ms + (int64_t)read_ms,
                .is_idle_keepalive = false,
                .sent_100_continue = false,
                .requests_served   = ret->requests_served,
            };
            snprintf(entry.remote, sizeof(entry.remote), "%s", ret->remote);
            size_t added_idx = 0u;
            if (!summa_http_pending_add(st, &entry, &added_idx)) {
                if (entry.fd >= 0)
                    close(entry.fd);
                free(buf);
                continue;
            }
            bool removed = false;
            summa_http_try_dispatch(srv, st, added_idx, &removed);
        }
    }
    free(local);
}

static void summa_http_sweep_deadlines(SummaHttpServer* srv, SummaHttpAcceptLoopState* st, int64_t now_ms) {
    size_t i = st->count;
    while (i > 0u) {
        --i;
        SummaHttpPendingConn* c = &st->conns[i];
        if (c->deadline_ms <= now_ms) {
            if (!(c->is_idle_keepalive && c->used == 0u))
                atomic_fetch_add(&srv->bad_requests, 1u);
            summa_http_pending_remove(st, i, true);
        }
    }
}

static void summa_http_service_pending_read(
    SummaHttpServer* srv, SummaHttpAcceptLoopState* st, size_t idx, short revents, int64_t now_ms) {
    if (revents & POLLNVAL) {
        SummaHttpPendingConn* c = &st->conns[idx];
        if (!(c->is_idle_keepalive && c->used == 0u))
            atomic_fetch_add(&srv->bad_requests, 1u);
        summa_http_pending_remove(st, idx, true);
        return;
    }

    size_t max_total = srv->cfg.stream_handler ? (srv->cfg.max_header_bytes + 4096u)
                                               : (srv->cfg.max_header_bytes + srv->cfg.max_body_bytes + 4096u);
    int    read_ms   = srv->cfg.read_timeout_ms > 0 ? srv->cfg.read_timeout_ms : 5000;
    size_t read_tick = 0u;
    bool   peer_eof  = false;

    for (;;) {
        SummaHttpPendingConn* c = &st->conns[idx];
        if (c->cap - c->used < 2048u && c->cap < max_total) {
            size_t ncap = c->cap ? (c->cap * 2u) : 4096u;
            if (ncap > max_total)
                ncap = max_total;
            char* nb = realloc(c->buf, ncap);
            if (!nb) {
                atomic_fetch_add(&srv->bad_requests, 1u);
                summa_http_send_simple_error(c->fd, 500, "Out of memory\n");
                summa_http_pending_remove(st, idx, true);
                return;
            }
            c->buf = nb;
            c->cap = ncap;
        }
        if (c->used >= c->cap)
            break;

        size_t  avail = c->cap - c->used;
        size_t  chunk = (avail < (65536u - read_tick)) ? avail : (65536u - read_tick);
        ssize_t n     = recv(c->fd, c->buf + c->used, chunk, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            if (!(c->is_idle_keepalive && c->used == 0u))
                atomic_fetch_add(&srv->bad_requests, 1u);
            summa_http_pending_remove(st, idx, true);
            return;
        }
        if (n == 0) {
            peer_eof = true;
            break;
        }

        c->used += (size_t)n;
        read_tick += (size_t)n;
        if (c->is_idle_keepalive) {
            c->is_idle_keepalive = false;
            c->deadline_ms       = now_ms + (int64_t)read_ms;
            c->sent_100_continue = false;
        }
        if (read_tick >= 65536u)
            break;
    }

    if (st->conns[idx].used == 0u) {
        if (peer_eof) {
            if (!st->conns[idx].is_idle_keepalive)
                atomic_fetch_add(&srv->bad_requests, 1u);
            summa_http_pending_remove(st, idx, true);
        }
        return;
    }

    bool removed = false;
    summa_http_try_dispatch(srv, st, idx, &removed);
    if (!removed) {
        if (peer_eof) {
            atomic_fetch_add(&srv->bad_requests, 1u);
            summa_http_send_simple_error(st->conns[idx].fd, 400, "Bad Request\n");
            summa_http_pending_remove(st, idx, true);
        } else if (st->conns[idx].used >= max_total) {
            atomic_fetch_add(&srv->bad_requests, 1u);
            summa_http_send_simple_error(st->conns[idx].fd, 413, "Content Too Large\n");
            summa_http_pending_remove(st, idx, true);
        }
    }
}

static void summa_http_accept_new_conns(SummaHttpServer* srv, SummaHttpAcceptLoopState* st, int64_t now_ms) {
    int read_ms = srv->cfg.read_timeout_ms > 0 ? srv->cfg.read_timeout_ms : 5000;
    while (st->count < st->max_pending && !atomic_load(&srv->stop_requested)) {
        struct sockaddr_storage ss   = {0};
        socklen_t               slen = sizeof(ss);
        int                     cfd  = accept(srv->listen_fd, (struct sockaddr*)&ss, &slen);
        if (cfd < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            break;
        }
        atomic_fetch_add(&srv->connections_accepted, 1u);
        summa_http_set_nonblock(cfd, true);

#ifdef SO_NOSIGPIPE
        int one = 1;
        setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif

        char remote[64]  = "unknown";
        char hostbuf[48] = {0};
        char portbuf[12] = {0};
        if (getnameinfo((struct sockaddr*)&ss,
                        slen,
                        hostbuf,
                        sizeof(hostbuf),
                        portbuf,
                        sizeof(portbuf),
                        NI_NUMERICHOST | NI_NUMERICSERV) == 0) {
            snprintf(remote, sizeof(remote), "%.46s:%.10s", hostbuf, portbuf);
        }

        SummaHttpPendingConn entry = {
            .fd                = cfd,
            .buf               = nullptr,
            .used              = 0u,
            .cap               = 0u,
            .deadline_ms       = now_ms + (int64_t)read_ms,
            .is_idle_keepalive = false,
            .sent_100_continue = false,
            .requests_served   = 0u,
        };
        snprintf(entry.remote, sizeof(entry.remote), "%s", remote);
        if (!summa_http_pending_add(st, &entry, nullptr)) {
            summa_http_send_simple_error(cfd, 500, "Out of memory\n");
            close(cfd);
        }
    }
}

static SUMMA_HTTP_THREAD_RET summa_http_accept_main(void* raw) {
    SummaHttpServer*         srv = raw;
    SummaHttpAcceptLoopState st  = {0};
    st.max_pending               = srv->cfg.max_idle_connections + srv->cfg.queue_capacity + 64u;
    if (st.max_pending < 512u)
        st.max_pending = 512u;
    st.pfds_cap = 64u;
    st.pfds     = malloc(st.pfds_cap * sizeof(*st.pfds));
    if (!st.pfds)
        return SUMMA_HTTP_THREAD_EXIT;

    for (;;) {
        if (atomic_load(&srv->stop_requested))
            break;

        int64_t now_ms = summa_http_now_ms();
        summa_http_drain_ka_queue(srv, &st, now_ms);
        summa_http_sweep_deadlines(srv, &st, now_ms);
        atomic_store(&srv->active_idle_keepalive, (uint64_t)summa_http_count_idle(&st));

        size_t need_pfds = st.count + 2u;
        if (need_pfds > st.pfds_cap) {
            size_t npcap = st.pfds_cap * 2u;
            while (npcap < need_pfds)
                npcap *= 2u;
            struct pollfd* np = realloc(st.pfds, npcap * sizeof(*np));
            if (!np)
                break;
            st.pfds     = np;
            st.pfds_cap = npcap;
        }

        size_t nfds           = 0u;
        st.pfds[nfds++]       = (struct pollfd){.fd = srv->wake_pipe[0], .events = POLLIN};
        ssize_t listen_pfd_ix = -1;
        if (st.count < st.max_pending) {
            listen_pfd_ix   = (ssize_t)nfds;
            st.pfds[nfds++] = (struct pollfd){.fd = srv->listen_fd, .events = POLLIN};
        }
        size_t conn_base = nfds;
        for (size_t i = 0u; i < st.count; ++i)
            st.pfds[nfds++] = (struct pollfd){.fd = st.conns[i].fd, .events = POLLIN};

        int timeout_ms = 100;
        for (size_t i = 0u; i < st.count; ++i) {
            int64_t rem = st.conns[i].deadline_ms - now_ms;
            if (rem < 1)
                rem = 1;
            if (rem < timeout_ms)
                timeout_ms = (int)rem;
        }

        int pr = poll(st.pfds, (nfds_t)nfds, timeout_ms);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (st.pfds[0].revents & POLLIN) {
            char drain[64];
            for (;;) {
                ssize_t r = read(srv->wake_pipe[0], drain, sizeof(drain));
                if (r <= 0)
                    break;
            }
        }
        if (atomic_load(&srv->stop_requested))
            break;

        now_ms = summa_http_now_ms();
        /* Iterate backwards before accept() so swap-removals never invalidate earlier pfds indices. */
        size_t i = st.count;
        while (i > 0u) {
            --i;
            short revents = st.pfds[conn_base + i].revents;
            if (revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL))
                summa_http_service_pending_read(srv, &st, i, revents, now_ms);
        }

        if (listen_pfd_ix >= 0 && (st.pfds[(size_t)listen_pfd_ix].revents & POLLIN))
            summa_http_accept_new_conns(srv, &st, now_ms);
    }

    for (size_t i = 0u; i < st.count; ++i) {
        if (st.conns[i].fd >= 0)
            close(st.conns[i].fd);
        free(st.conns[i].buf);
    }
    free(st.conns);
    free(st.pfds);
    atomic_store(&srv->active_idle_keepalive, 0u);
    return SUMMA_HTTP_THREAD_EXIT;
}

SummaHttpServerConfig summa_http_server_config_default(void) {
    return (SummaHttpServerConfig){
        .host                    = "127.0.0.1",
        .port                    = 8080u,
        .thread_count            = 4u,
        .queue_capacity          = 256u,
        .backlog                 = 128,
        .max_header_bytes        = 65536u,
        .max_body_bytes          = 4u * 1024u * 1024u,
        .read_timeout_ms         = 5000,
        .keep_alive              = false,
        .keep_alive_timeout_ms   = 5000,
        .keep_alive_max_requests = 100u,
        .max_idle_connections    = 128u,
    };
}

SummaHttpServer* summa_http_server_create(const SummaHttpServerConfig* cfg) {
    SummaHttpServerConfig c = cfg ? *cfg : summa_http_server_config_default();
    if (!c.host || !*c.host)
        c.host = "127.0.0.1";
    if (c.thread_count == 0u)
        c.thread_count = 4u;
    if (c.queue_capacity == 0u)
        c.queue_capacity = 256u;
    if (c.backlog <= 0)
        c.backlog = 128;
    if (c.max_header_bytes == 0u)
        c.max_header_bytes = 65536u;
    if (c.max_body_bytes == 0u)
        c.max_body_bytes = 4u * 1024u * 1024u;
    if (c.read_timeout_ms <= 0)
        c.read_timeout_ms = 5000;
    if (c.keep_alive_timeout_ms <= 0)
        c.keep_alive_timeout_ms = 5000;

    SummaHttpServer* srv = calloc(1u, sizeof(*srv));
    if (!srv)
        return nullptr;
    srv->cfg          = c;
    srv->cfg.host     = summa_http_strdup_n(c.host, strlen(c.host));
    srv->listen_fd    = -1;
    srv->wake_pipe[0] = -1;
    srv->wake_pipe[1] = -1;
    if (!srv->cfg.host || !summa_http_mu_init(&srv->ka_mtx)) {
        free((void*)(uintptr_t)srv->cfg.host);
        free(srv);
        return nullptr;
    }
    srv->ka_mtx_init = true;
    return srv;
}

static bool summa_http_bind_listener(SummaHttpServer* srv) {
    struct addrinfo hints = {
        .ai_family   = AF_UNSPEC,
        .ai_socktype = SOCK_STREAM,
        .ai_flags    = AI_PASSIVE,
    };
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)srv->cfg.port);

    struct addrinfo* res = nullptr;
    if (getaddrinfo(srv->cfg.host, port_str, &hints, &res) != 0 || !res)
        return false;

    int lfd = -1;
    for (struct addrinfo* it = res; it; it = it->ai_next) {
        lfd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (lfd < 0)
            continue;
        int yes = 1;
        setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
        if (bind(lfd, it->ai_addr, it->ai_addrlen) == 0 && listen(lfd, srv->cfg.backlog) == 0) {
            struct sockaddr_storage ss   = {0};
            socklen_t               slen = sizeof(ss);
            if (getsockname(lfd, (struct sockaddr*)&ss, &slen) == 0) {
                if (ss.ss_family == AF_INET)
                    srv->bound_port = ntohs(((struct sockaddr_in*)&ss)->sin_port);
                else if (ss.ss_family == AF_INET6)
                    srv->bound_port = ntohs(((struct sockaddr_in6*)&ss)->sin6_port);
            }
            break;
        }
        close(lfd);
        lfd = -1;
    }
    freeaddrinfo(res);
    if (lfd < 0)
        return false;

    summa_http_set_nonblock(lfd, true);
    srv->listen_fd = lfd;
    return true;
}

bool summa_http_server_start(SummaHttpServer* srv) {
    if (!srv || atomic_load(&srv->running))
        return false;

    if (pipe(srv->wake_pipe) != 0) {
        srv->wake_pipe[0] = -1;
        srv->wake_pipe[1] = -1;
        return false;
    }
    for (int i = 0; i < 2; ++i)
        summa_http_set_nonblock(srv->wake_pipe[i], true);

    if (!summa_http_bind_listener(srv)) {
        close(srv->wake_pipe[0]);
        close(srv->wake_pipe[1]);
        srv->wake_pipe[0] = srv->wake_pipe[1] = -1;
        return false;
    }

    SummaWorkerPoolConfig wcfg = {
        .thread_count    = srv->cfg.thread_count,
        .queue_capacity  = srv->cfg.queue_capacity,
        .backpressure    = SUMMA_WP_TRY_FAIL,
        .on_worker_start = srv->cfg.on_worker_start,
        .on_worker_stop  = srv->cfg.on_worker_stop,
        .hook_ctx        = srv->cfg.worker_hook_ctx,
    };
    srv->pool = summa_worker_pool_create(&wcfg);
    if (!srv->pool) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
        close(srv->wake_pipe[0]);
        close(srv->wake_pipe[1]);
        srv->wake_pipe[0] = srv->wake_pipe[1] = -1;
        return false;
    }

    summa_http_mu_lock(&srv->ka_mtx);
    srv->ka_accepting = true;
    summa_http_mu_unlock(&srv->ka_mtx);

    atomic_store(&srv->stop_requested, false);
    atomic_store(&srv->active_idle_keepalive, 0u);
    atomic_store(&srv->running, true);
#if SUMMA_WP_C11_THREADS
    bool spawned = (thrd_create(&srv->accept_thread, summa_http_accept_main, srv) == thrd_success);
#else
    bool spawned = (pthread_create(&srv->accept_thread, nullptr, summa_http_accept_main, srv) == 0);
#endif
    if (!spawned) {
        atomic_store(&srv->running, false);
        summa_http_mu_lock(&srv->ka_mtx);
        srv->ka_accepting = false;
        summa_http_mu_unlock(&srv->ka_mtx);
        summa_worker_pool_destroy(srv->pool);
        srv->pool = nullptr;
        close(srv->listen_fd);
        srv->listen_fd = -1;
        close(srv->wake_pipe[0]);
        close(srv->wake_pipe[1]);
        srv->wake_pipe[0] = srv->wake_pipe[1] = -1;
        return false;
    }
    srv->thread_started = true;
    return true;
}

void summa_http_server_stop(SummaHttpServer* srv) {
    if (!srv)
        return;
    atomic_store(&srv->stop_requested, true);
    summa_http_mu_lock(&srv->ka_mtx);
    srv->ka_accepting = false;
    summa_http_mu_unlock(&srv->ka_mtx);

    if (srv->wake_pipe[1] >= 0) {
        char    b = 1;
        ssize_t r = write(srv->wake_pipe[1], &b, 1u);
        (void)r;
    }
    if (srv->thread_started) {
#if SUMMA_WP_C11_THREADS
        thrd_join(srv->accept_thread, nullptr);
#else
        pthread_join(srv->accept_thread, nullptr);
#endif
        srv->thread_started = false;
    }
    if (srv->pool) {
        summa_worker_pool_destroy(srv->pool);
        srv->pool = nullptr;
    }

    summa_http_mu_lock(&srv->ka_mtx);
    for (size_t i = 0u; i < srv->ka_queue_len; ++i) {
        if (srv->ka_queue[i].fd >= 0)
            close(srv->ka_queue[i].fd);
        free(srv->ka_queue[i].leftover);
    }
    free(srv->ka_queue);
    srv->ka_queue     = nullptr;
    srv->ka_queue_len = 0u;
    srv->ka_queue_cap = 0u;
    summa_http_mu_unlock(&srv->ka_mtx);

    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
    if (srv->wake_pipe[0] >= 0) {
        close(srv->wake_pipe[0]);
        srv->wake_pipe[0] = -1;
    }
    if (srv->wake_pipe[1] >= 0) {
        close(srv->wake_pipe[1]);
        srv->wake_pipe[1] = -1;
    }
    atomic_store(&srv->active_idle_keepalive, 0u);
    atomic_store(&srv->running, false);
}

void summa_http_server_destroy(SummaHttpServer* srv) {
    if (!srv)
        return;
    summa_http_server_stop(srv);
    if (srv->ka_mtx_init) {
        summa_http_mu_destroy(&srv->ka_mtx);
        srv->ka_mtx_init = false;
    }
    free((void*)(uintptr_t)srv->cfg.host);
    free(srv);
}

uint16_t summa_http_server_port(const SummaHttpServer* srv) {
    return srv ? srv->bound_port : 0u;
}

bool summa_http_server_is_running(const SummaHttpServer* srv) {
    return srv ? atomic_load(&srv->running) : false;
}

SummaHttpServerStats summa_http_server_stats(const SummaHttpServer* srv) {
    SummaHttpServerStats st = {0};
    if (!srv)
        return st;
    st.port                  = srv->bound_port;
    st.thread_count          = srv->cfg.thread_count;
    st.connections_accepted  = atomic_load(&srv->connections_accepted);
    st.requests_handled      = atomic_load(&srv->requests_handled);
    st.bad_requests          = atomic_load(&srv->bad_requests);
    st.overloaded_503        = atomic_load(&srv->overloaded_503);
    st.keep_alive_reuses     = atomic_load(&srv->keep_alive_reuses);
    st.active_idle_keepalive = atomic_load(&srv->active_idle_keepalive);
    if (srv->pool)
        st.pool = summa_worker_pool_stats(srv->pool);
    return st;
}

#endif /* SUMMA_HTTP_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_IMPLEMENTATION */
