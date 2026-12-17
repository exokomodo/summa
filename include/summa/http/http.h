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
} SummaHttpServerConfig;

typedef struct SummaHttpServerStats {
    uint16_t             port;
    uint32_t             thread_count;
    uint64_t             connections_accepted;
    uint64_t             requests_handled;
    uint64_t             bad_requests;
    uint64_t             overloaded_503;
    SummaWorkerPoolStats pool;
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

bool summa_http_serialize_response_ex(const SummaHttpResponse* resp, bool omit_body, char** out_buf, size_t* out_len) {
    if (!resp || !out_buf)
        return false;
    int         status         = (resp->status >= 100 && resp->status <= 599) ? resp->status : 200;
    const char* reason         = summa_http_status_reason(status);
    bool        no_body_status = (status >= 100 && status <= 199) || status == 204 || status == 304;
    bool        write_body     = !omit_body && !no_body_status;

    bool   has_cl   = false;
    bool   has_conn = false;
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
        hdr_sz += strlen(k) + strlen(v) + 4u;
    }

    size_t blen           = resp->body ? resp->body_len : 0u;
    size_t body_write_len = (write_body && resp->body) ? blen : 0u;
    size_t cap            = hdr_sz + 128u + body_write_len + 1u;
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
    if (!has_cl && !(status >= 100 && status <= 199) && status != 204)
        w += (size_t)snprintf(buf + w, cap - w, "Content-Length: %zu\r\n", blen);
    if (!has_conn)
        w += (size_t)snprintf(buf + w, cap - w, "Connection: close\r\n");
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

bool summa_http_serialize_response(const SummaHttpResponse* resp, char** out_buf, size_t* out_len) {
    return summa_http_serialize_response_ex(resp, false, out_buf, out_len);
}

/* ── Server & Socket Runtime ──────────────────────────────────────────────── */

#if SUMMA_WP_C11_THREADS
typedef thrd_t summa_http_thread_t;
#define SUMMA_HTTP_THREAD_RET int
#define SUMMA_HTTP_THREAD_EXIT 0
#else
typedef pthread_t summa_http_thread_t;
#define SUMMA_HTTP_THREAD_RET void*
#define SUMMA_HTTP_THREAD_EXIT nullptr
#endif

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

    atomic_uint_fast64_t connections_accepted;
    atomic_uint_fast64_t requests_handled;
    atomic_uint_fast64_t bad_requests;
    atomic_uint_fast64_t overloaded_503;
};

typedef struct SummaHttpWorkItem {
    SummaHttpServer* srv;
    int              client_fd;
    SummaHttpRequest req;
    char*            body_prefix;
    size_t           body_prefix_len;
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

static void summa_http_worker_job(void* raw_item, uint32_t worker_id, void* worker_tls) {
    SummaHttpWorkItem* item = raw_item;
    SummaHttpServer*   srv  = item->srv;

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
        };
        srv->cfg.stream_handler(&conn, &resp, worker_id, worker_tls, srv->cfg.handler_userdata);
        if (!conn.hijacked && !conn.response_sent && conn.client_fd >= 0) {
            bool   omit_body = (item->req.method_kind == SUMMA_HTTP_METHOD_HEAD);
            char*  wire      = nullptr;
            size_t wire_len  = 0u;
            if (summa_http_serialize_response_ex(&resp, omit_body, &wire, &wire_len)) {
                summa_http_send_all(conn.client_fd, wire, wire_len);
                free(wire);
            }
        }
        atomic_fetch_add(&srv->requests_handled, 1u);

        summa_http_response_free(&resp);
        summa_http_request_free(&item->req);
        if (!conn.hijacked && conn.client_fd >= 0)
            close(conn.client_fd);
        free(item->body_prefix);
        free(item);
        return;
    }

    if (srv->cfg.handler) {
        srv->cfg.handler(&item->req, &resp, worker_id, worker_tls, srv->cfg.handler_userdata);
    } else {
        resp.status = 501;
        summa_http_response_set_body_cstr(&resp, "No handler configured\n");
    }

    bool   omit_body = (item->req.method_kind == SUMMA_HTTP_METHOD_HEAD);
    char*  wire      = nullptr;
    size_t wire_len  = 0u;
    if (summa_http_serialize_response_ex(&resp, omit_body, &wire, &wire_len)) {
        summa_http_send_all(item->client_fd, wire, wire_len);
        free(wire);
    }
    atomic_fetch_add(&srv->requests_handled, 1u);

    summa_http_response_free(&resp);
    summa_http_request_free(&item->req);
    close(item->client_fd);
    free(item->body_prefix);
    free(item);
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

static bool summa_http_read_request_from_fd(
    SummaHttpServer* srv, int fd, const char* remote, SummaHttpRequest* out_req, int* out_err_status) {
    size_t cap  = 4096u;
    size_t used = 0u;
    char*  buf  = malloc(cap);
    if (!buf) {
        *out_err_status = 500;
        return false;
    }

    int  elapsed_ms        = 0;
    int  max_wait          = srv->cfg.read_timeout_ms > 0 ? srv->cfg.read_timeout_ms : 5000;
    bool sent_100_continue = false;
    for (;;) {
        size_t               consumed = 0u;
        SummaHttpParseStatus pst      = summa_http_parse_request(
            buf, used, srv->cfg.max_header_bytes, srv->cfg.max_body_bytes, out_req, &consumed);
        if (pst == SUMMA_HTTP_PARSE_OK) {
            snprintf(out_req->remote_addr, sizeof(out_req->remote_addr), "%s", remote);
            free(buf);
            return true;
        }
        if (pst == SUMMA_HTTP_PARSE_BAD_REQUEST) {
            *out_err_status = 400;
            free(buf);
            return false;
        }
        if (pst == SUMMA_HTTP_PARSE_TOO_LARGE) {
            *out_err_status = 413;
            free(buf);
            return false;
        }
        if (pst == SUMMA_HTTP_PARSE_ERR_MEM) {
            *out_err_status = 500;
            free(buf);
            return false;
        }
        if (atomic_load(&srv->stop_requested) || elapsed_ms >= max_wait) {
            *out_err_status = 408;
            free(buf);
            return false;
        }

        if (!sent_100_continue) {
            size_t hdr_end = 0u, sep_len = 0u;
            if (summa_http_find_header_end(buf, used, srv->cfg.max_header_bytes, &hdr_end, &sep_len) &&
                summa_http_headers_expect_100_continue(buf, hdr_end)) {
                sent_100_continue        = true;
                static const char CONT[] = "HTTP/1.1 100 Continue\r\n\r\n";
                (void)summa_http_send_all(fd, CONT, sizeof(CONT) - 1u);
            }
        }

        struct pollfd pfd   = {.fd = fd, .events = POLLIN};
        int           slice = (max_wait - elapsed_ms < 100) ? (max_wait - elapsed_ms) : 100;
        int           pr    = poll(&pfd, 1u, slice);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            *out_err_status = 400;
            free(buf);
            return false;
        }
        if (pr == 0) {
            elapsed_ms += slice;
            continue;
        }

        if (cap - used < 2048u) {
            size_t max_total = srv->cfg.max_header_bytes + srv->cfg.max_body_bytes + 4096u;
            if (cap >= max_total) {
                *out_err_status = 413;
                free(buf);
                return false;
            }
            size_t ncap = cap * 2u;
            if (ncap > max_total)
                ncap = max_total;
            char* nb = realloc(buf, ncap);
            if (!nb) {
                *out_err_status = 500;
                free(buf);
                return false;
            }
            buf = nb;
            cap = ncap;
        }
        ssize_t n = recv(fd, buf + used, cap - used, 0);
        if (n <= 0) {
            *out_err_status = (used == 0u) ? 408 : 400;
            free(buf);
            return false;
        }
        used += (size_t)n;
    }
}

static bool summa_http_read_headers_from_fd(SummaHttpServer*  srv,
                                            int               fd,
                                            const char*       remote,
                                            SummaHttpRequest* out_req,
                                            char**            out_prefix,
                                            size_t*           out_prefix_len,
                                            int*              out_err_status) {
    *out_prefix     = nullptr;
    *out_prefix_len = 0u;

    size_t cap  = 4096u;
    size_t used = 0u;
    char*  buf  = malloc(cap);
    if (!buf) {
        *out_err_status = 500;
        return false;
    }

    int elapsed_ms = 0;
    int max_wait   = srv->cfg.read_timeout_ms > 0 ? srv->cfg.read_timeout_ms : 5000;
    for (;;) {
        size_t               body_off = 0u;
        SummaHttpParseStatus pst =
            summa_http_parse_request_headers(buf, used, srv->cfg.max_header_bytes, out_req, &body_off);
        if (pst == SUMMA_HTTP_PARSE_OK) {
            snprintf(out_req->remote_addr, sizeof(out_req->remote_addr), "%s", remote);
            if (used > body_off) {
                size_t rem = used - body_off;
                char*  pfx = summa_http_strdup_n(buf + body_off, rem);
                if (!pfx) {
                    summa_http_request_free(out_req);
                    free(buf);
                    *out_err_status = 500;
                    return false;
                }
                *out_prefix     = pfx;
                *out_prefix_len = rem;
            }
            free(buf);
            return true;
        }
        if (pst == SUMMA_HTTP_PARSE_BAD_REQUEST) {
            *out_err_status = 400;
            free(buf);
            return false;
        }
        if (pst == SUMMA_HTTP_PARSE_TOO_LARGE) {
            *out_err_status = 413;
            free(buf);
            return false;
        }
        if (pst == SUMMA_HTTP_PARSE_ERR_MEM) {
            *out_err_status = 500;
            free(buf);
            return false;
        }
        if (atomic_load(&srv->stop_requested) || elapsed_ms >= max_wait) {
            *out_err_status = 408;
            free(buf);
            return false;
        }

        struct pollfd pfd   = {.fd = fd, .events = POLLIN};
        int           slice = (max_wait - elapsed_ms < 100) ? (max_wait - elapsed_ms) : 100;
        int           pr    = poll(&pfd, 1u, slice);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            *out_err_status = 400;
            free(buf);
            return false;
        }
        if (pr == 0) {
            elapsed_ms += slice;
            continue;
        }

        if (cap - used < 2048u) {
            size_t max_total = srv->cfg.max_header_bytes + 4096u;
            if (cap >= max_total) {
                *out_err_status = 413;
                free(buf);
                return false;
            }
            size_t ncap = cap * 2u;
            if (ncap > max_total)
                ncap = max_total;
            char* nb = realloc(buf, ncap);
            if (!nb) {
                *out_err_status = 500;
                free(buf);
                return false;
            }
            buf = nb;
            cap = ncap;
        }
        ssize_t n = recv(fd, buf + used, cap - used, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            *out_err_status = 400;
            free(buf);
            return false;
        }
        if (n == 0) {
            *out_err_status = (used == 0u) ? 408 : 400;
            free(buf);
            return false;
        }
        used += (size_t)n;
    }
}

static SUMMA_HTTP_THREAD_RET summa_http_accept_main(void* raw) {
    SummaHttpServer* srv = raw;
    for (;;) {
        if (atomic_load(&srv->stop_requested))
            break;

        struct pollfd pfds[2] = {
            {.fd = srv->listen_fd, .events = POLLIN},
            {.fd = srv->wake_pipe[0], .events = POLLIN},
        };
        int pr = poll(pfds, 2u, 250);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pfds[1].revents & POLLIN)
            break;
        if (!(pfds[0].revents & POLLIN))
            continue;

        struct sockaddr_storage ss   = {0};
        socklen_t               slen = sizeof(ss);
        int                     cfd  = accept(srv->listen_fd, (struct sockaddr*)&ss, &slen);
        if (cfd < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            break;
        }
        atomic_fetch_add(&srv->connections_accepted, 1u);

        /* On BSD/macOS, accepted sockets inherit O_NONBLOCK from listen_fd; reset to blocking. */
        int cfl = fcntl(cfd, F_GETFL, 0);
        if (cfl >= 0 && (cfl & O_NONBLOCK))
            fcntl(cfd, F_SETFL, cfl & ~O_NONBLOCK);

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

        SummaHttpWorkItem* item = calloc(1u, sizeof(*item));
        if (!item) {
            summa_http_send_simple_error(cfd, 500, "Out of memory\n");
            close(cfd);
            continue;
        }
        item->srv       = srv;
        item->client_fd = cfd;

        int  err_status = 400;
        bool read_ok    = false;
        if (srv->cfg.stream_handler) {
            read_ok = summa_http_read_headers_from_fd(
                srv, cfd, remote, &item->req, &item->body_prefix, &item->body_prefix_len, &err_status);
        } else {
            read_ok = summa_http_read_request_from_fd(srv, cfd, remote, &item->req, &err_status);
        }
        if (!read_ok) {
            atomic_fetch_add(&srv->bad_requests, 1u);
            if (err_status == 413)
                summa_http_send_simple_error(cfd, 413, "Content Too Large\n");
            else if (err_status == 400)
                summa_http_send_simple_error(cfd, 400, "Bad Request\n");
            summa_http_request_free(&item->req);
            free(item->body_prefix);
            close(cfd);
            free(item);
            continue;
        }

        if (!summa_worker_pool_submit(srv->pool, summa_http_worker_job, item, nullptr, SUMMA_WP_PRIO_NORMAL)) {
            atomic_fetch_add(&srv->overloaded_503, 1u);
            summa_http_send_simple_error(cfd, 503, "Service Unavailable\n");
            summa_http_request_free(&item->req);
            free(item->body_prefix);
            close(cfd);
            free(item);
        }
    }
    return SUMMA_HTTP_THREAD_EXIT;
}

SummaHttpServerConfig summa_http_server_config_default(void) {
    return (SummaHttpServerConfig){
        .host             = "127.0.0.1",
        .port             = 8080u,
        .thread_count     = 4u,
        .queue_capacity   = 256u,
        .backlog          = 128,
        .max_header_bytes = 65536u,
        .max_body_bytes   = 4u * 1024u * 1024u,
        .read_timeout_ms  = 5000,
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

    SummaHttpServer* srv = calloc(1u, sizeof(*srv));
    if (!srv)
        return nullptr;
    srv->cfg          = c;
    srv->cfg.host     = summa_http_strdup_n(c.host, strlen(c.host));
    srv->listen_fd    = -1;
    srv->wake_pipe[0] = -1;
    srv->wake_pipe[1] = -1;
    if (!srv->cfg.host) {
        free(srv);
        return nullptr;
    }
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

    int fl = fcntl(lfd, F_GETFL, 0);
    if (fl >= 0)
        fcntl(lfd, F_SETFL, fl | O_NONBLOCK);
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
    for (int i = 0; i < 2; ++i) {
        int fl = fcntl(srv->wake_pipe[i], F_GETFL, 0);
        if (fl >= 0)
            fcntl(srv->wake_pipe[i], F_SETFL, fl | O_NONBLOCK);
    }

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

    atomic_store(&srv->stop_requested, false);
    atomic_store(&srv->running, true);
#if SUMMA_WP_C11_THREADS
    bool spawned = (thrd_create(&srv->accept_thread, summa_http_accept_main, srv) == thrd_success);
#else
    bool spawned = (pthread_create(&srv->accept_thread, nullptr, summa_http_accept_main, srv) == 0);
#endif
    if (!spawned) {
        atomic_store(&srv->running, false);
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
    if (srv->pool) {
        summa_worker_pool_destroy(srv->pool);
        srv->pool = nullptr;
    }
    atomic_store(&srv->running, false);
}

void summa_http_server_destroy(SummaHttpServer* srv) {
    if (!srv)
        return;
    summa_http_server_stop(srv);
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
    st.port                 = srv->bound_port;
    st.thread_count         = srv->cfg.thread_count;
    st.connections_accepted = atomic_load(&srv->connections_accepted);
    st.requests_handled     = atomic_load(&srv->requests_handled);
    st.bad_requests         = atomic_load(&srv->bad_requests);
    st.overloaded_503       = atomic_load(&srv->overloaded_503);
    if (srv->pool)
        st.pool = summa_worker_pool_stats(srv->pool);
    return st;
}

#endif /* SUMMA_HTTP_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_IMPLEMENTATION */
