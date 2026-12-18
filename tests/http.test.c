#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_scheme.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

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

static bool
tcp_roundtrip(uint16_t port, const char* req_bytes, size_t req_len, char* out, size_t out_cap, size_t* out_len) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo("127.0.0.1", pstr, &hints, &res) != 0 || !res)
        return false;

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
    if (fd < 0)
        return false;

    size_t sent = 0u;
    while (sent < req_len) {
        ssize_t n = send(fd, req_bytes + sent, req_len - sent, 0);
        if (n <= 0) {
            close(fd);
            return false;
        }
        sent += (size_t)n;
    }

    size_t used = 0u;
    while (used + 1u < out_cap) {
        ssize_t n = recv(fd, out + used, out_cap - 1u - used, 0);
        if (n <= 0)
            break;
        used += (size_t)n;
    }
    out[used] = '\0';
    if (out_len)
        *out_len = used;
    close(fd);
    return used > 0u;
}

static bool tcp_expect_100_continue_roundtrip(uint16_t    port,
                                              const char* hdr_bytes,
                                              size_t      hdr_len,
                                              const char* body_bytes,
                                              size_t      body_len,
                                              char*       out_interim,
                                              size_t      interim_cap,
                                              char*       out_final,
                                              size_t      final_cap) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo("127.0.0.1", pstr, &hints, &res) != 0 || !res)
        return false;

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
    if (fd < 0)
        return false;

    size_t sent = 0u;
    while (sent < hdr_len) {
        ssize_t n = send(fd, hdr_bytes + sent, hdr_len - sent, 0);
        if (n <= 0) {
            close(fd);
            return false;
        }
        sent += (size_t)n;
    }

    size_t      i_used = 0u;
    const char* end_i  = nullptr;
    while (i_used + 1u < interim_cap) {
        ssize_t n = recv(fd, out_interim + i_used, interim_cap - 1u - i_used, 0);
        if (n <= 0)
            break;
        i_used += (size_t)n;
        out_interim[i_used] = '\0';
        end_i               = strstr(out_interim, "\r\n\r\n");
        if (end_i)
            break;
    }
    if (!end_i) {
        close(fd);
        return false;
    }

    size_t f_used  = 0u;
    size_t i_frame = (size_t)((end_i + 4) - out_interim);
    if (i_used > i_frame) {
        size_t extra = i_used - i_frame;
        if (extra >= final_cap)
            extra = final_cap - 1u;
        memcpy(out_final, out_interim + i_frame, extra);
        f_used = extra;
    }

    sent = 0u;
    while (sent < body_len) {
        ssize_t n = send(fd, body_bytes + sent, body_len - sent, 0);
        if (n <= 0) {
            close(fd);
            return false;
        }
        sent += (size_t)n;
    }

    while (f_used + 1u < final_cap) {
        ssize_t n = recv(fd, out_final + f_used, final_cap - 1u - f_used, 0);
        if (n <= 0)
            break;
        f_used += (size_t)n;
    }
    out_final[f_used] = '\0';
    close(fd);
    return f_used > 0u;
}

void test_http_parse_and_serialize(void) {
    /* 1. GET with query and mixed-case headers */
    static const char GET_RAW[] = "GET /items/search?q=scheme&n=10 HTTP/1.1\r\n"
                                  "Host: localhost:8080\r\n"
                                  "X-Custom-Token:   abc-123  \r\n"
                                  "\r\n";
    SCOPED_HTTP_REQ(req) {
        size_t consumed = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(GET_RAW, strlen(GET_RAW), 65536u, 65536u, req, &consumed));
        SUMMA_TEST_ASSERT_EQ(strlen(GET_RAW), consumed);
        SUMMA_TEST_ASSERT_EQ_STR("GET", req->method);
        SUMMA_TEST_ASSERT_EQ_STR("/items/search?q=scheme&n=10", req->raw_target);
        SUMMA_TEST_ASSERT_EQ_STR("/items/search", req->path);
        SUMMA_TEST_ASSERT_EQ_STR("q=scheme&n=10", req->query);
        SUMMA_TEST_ASSERT_EQ_STR("HTTP/1.1", req->version);
        SUMMA_TEST_ASSERT_EQ_STR("localhost:8080", summa_http_request_header(req, "HOST"));
        SUMMA_TEST_ASSERT_EQ_STR("abc-123", summa_http_request_header(req, "x-custom-token"));
        SUMMA_TEST_ASSERT_EQ(0u, req->body_len);
    }

    /* 2. POST with Content-Length */
    static const char POST_RAW[] = "POST /echo HTTP/1.1\r\n"
                                   "Content-Length: 11\r\n\r\n"
                                   "hello world";
    SCOPED_HTTP_REQ(req) {
        size_t consumed = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(POST_RAW, strlen(POST_RAW), 65536u, 65536u, req, &consumed));
        SUMMA_TEST_ASSERT_EQ(11u, req->body_len);
        SUMMA_TEST_ASSERT_EQ_STR("hello world", req->body);
    }

    /* 3. Chunked Transfer-Encoding */
    static const char CHUNK_RAW[] = "POST /chunk HTTP/1.1\r\n"
                                    "Transfer-Encoding: chunked\r\n\r\n"
                                    "5\r\nHello\r\n6\r\n World\r\n0\r\n\r\n";
    SCOPED_HTTP_REQ(req) {
        size_t consumed = 0u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(CHUNK_RAW, strlen(CHUNK_RAW), 65536u, 65536u, req, &consumed));
        SUMMA_TEST_ASSERT_EQ(11u, req->body_len);
        SUMMA_TEST_ASSERT_EQ_STR("Hello World", req->body);
    }

    /* 4. Bad request & too large bounds */
    SCOPED_HTTP_REQ(req) {
        static const char BAD_RAW[] = "INVALID_LINE\r\n\r\n";
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_BAD_REQUEST,
                             summa_http_parse_request(BAD_RAW, strlen(BAD_RAW), 65536u, 65536u, req, nullptr));
        static const char BIG_RAW[] = "POST / HTTP/1.1\r\nContent-Length: 5000\r\n\r\n";
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_TOO_LARGE,
                             summa_http_parse_request(BIG_RAW, strlen(BIG_RAW), 65536u, 1024u, req, nullptr));
    }

    /* 5. Serializer adds Content-Length and Connection: close */
    SCOPED_HTTP_RESP(resp) {
        resp->status = 201;
        SUMMA_TEST_ASSERT(summa_http_response_set_header(resp, "X-Test", "ok"));
        SUMMA_TEST_ASSERT(summa_http_response_set_body_cstr(resp, "created"));
        char*  wire     = nullptr;
        size_t wire_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_serialize_response(resp, &wire, &wire_len));
        SCOPED_STR(owned_wire, wire) {
            SUMMA_TEST_ASSERT(strstr(owned_wire, "HTTP/1.1 201 Created\r\n") == owned_wire);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "X-Test: ok\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Content-Length: 7\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Connection: close\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "\r\n\r\ncreated") != nullptr);
        }
    }
}

static void c_echo_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    char out[512];
    int  n = snprintf(out,
                      sizeof(out),
                      "%s %s|%s|%.*s",
                      req->method,
                      req->path,
                      req->query,
                      (int)(req->body_len < 200u ? req->body_len : 200u),
                      req->body ? req->body : "");
    summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
}

typedef struct {
    uint16_t port;
    int      tid;
    bool     ok;
} CClientArgs;

static SUMMA_TEST_THREAD_RESULT c_client_worker(void* raw) {
    CClientArgs* a = raw;
    a->ok          = true;
    for (int i = 0; i < 15; ++i) {
        char   req_buf[256];
        char   resp_buf[1024];
        int    rlen = snprintf(req_buf,
                               sizeof(req_buf),
                               "POST /echo/%d/%d?k=v HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nping",
                               a->tid,
                               i);
        size_t got  = 0u;
        if (!tcp_roundtrip(a->port, req_buf, (size_t)rlen, resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        char expected[128];
        snprintf(expected, sizeof(expected), "POST /echo/%d/%d|k=v|ping", a->tid, i);
        if (strstr(resp_buf, "HTTP/1.1 200 OK") == nullptr || strstr(resp_buf, expected) == nullptr) {
            a->ok = false;
            break;
        }
    }
    return SUMMA_TEST_THREAD_DONE;
}

void test_http_c_server_concurrent_worker_pool(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 4u;
    cfg.handler               = c_echo_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        SUMMA_TEST_ASSERT(port > 0u);

        summa_test_thread_t threads[4];
        CClientArgs         args[4] = {};
        for (int i = 0; i < 4; ++i) {
            args[i].port = port;
            args[i].tid  = i;
            summa_test_thread_start(&threads[i], c_client_worker, &args[i]);
        }
        for (int i = 0; i < 4; ++i) {
            summa_test_thread_join(&threads[i]);
            SUMMA_TEST_ASSERT(args[i].ok);
        }

        summa_http_server_stop(srv);
        SummaHttpServerStats st = summa_http_server_stats(srv);
        SUMMA_TEST_ASSERT_EQ(60ULL, st.requests_handled);
        SUMMA_TEST_ASSERT_EQ(0ULL, st.bad_requests);
    }
}

typedef struct {
    uint16_t port;
    int      tid;
    bool     ok;
} ScmClientArgs;

static SUMMA_TEST_THREAD_RESULT scm_client_worker(void* raw) {
    ScmClientArgs* a = raw;
    a->ok            = true;
    for (int i = 0; i < 10; ++i) {
        char   req_buf[256];
        char   resp_buf[1024];
        int    rlen = snprintf(req_buf,
                               sizeof(req_buf),
                               "POST /echo/%d/%d?who=test HTTP/1.1\r\n"
                               "Host: localhost\r\n"
                               "X-Client: worker-%d\r\n"
                               "Content-Length: 9\r\n\r\n"
                               "summa-req",
                               a->tid,
                               i,
                               a->tid);
        size_t got  = 0u;
        if (!tcp_roundtrip(a->port, req_buf, (size_t)rlen, resp_buf, sizeof(resp_buf), &got)) {
            a->ok = false;
            break;
        }
        char exp_hdr[64];
        char exp_body[128];
        snprintf(exp_hdr, sizeof(exp_hdr), "X-Echo-Client: worker-%d", a->tid);
        snprintf(exp_body, sizeof(exp_body), "POST:/echo/%d/%d?who=test:summa-req", a->tid, i);
        if (strstr(resp_buf, "HTTP/1.1 200 OK") == nullptr || strstr(resp_buf, "X-Server-Tag: summa-tag") == nullptr ||
            strstr(resp_buf, exp_hdr) == nullptr || strstr(resp_buf, exp_body) == nullptr) {
            a->ok = false;
            break;
        }
    }
    return SUMMA_TEST_THREAD_DONE;
}

void test_http_scheme_worker_queue_echo_server(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        /* Default empty 200 response helper contract */
        SummaSchemeValue def_r = summa_make_scheme_unspecified();
        SummaSchemeError err   = summa_scheme_eval_cstr(env,
                                                        "(let ((r (http-response)))"
                                                        "  (and (= (cdr (assq 'status r)) 200)"
                                                        "       (null? (cdr (assq 'headers r)))"
                                                        "       (string=? (cdr (assq 'body r)) \"\")))",
                                                        &def_r);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(def_r.type == SummaSchemeBooleanType && def_r.value.boolean.value);
        summa_scheme_value_free(&def_r);

        /* User helper variable + helper function captured via closure inside worker isolates */
        static const char SERVER_PROG[] =
            "(define user-tag \"summa-tag\")\n"
            "(define (format-echo req)\n"
            "  (string-append (http-request-method req) \":\"\n"
            "                 (http-request-path req) \"?\"\n"
            "                 (http-request-query req) \":\"\n"
            "                 (http-request-body req)))\n"
            "(define srv\n"
            "  (make-web-server\n"
            "    `((hostname . \"127.0.0.1\")\n"
            "      (port . 0)\n"
            "      (thread-count . 4)\n"
            "      (queue-cap . 64)\n"
            "      (handler . ,(lambda (req)\n"
            "                    (cond\n"
            "                      ((string=? (http-request-path req) \"/boom\")\n"
            "                       (error \"intentional kaboom\"))\n"
            "                      ((string=? (http-request-path req) \"/empty\")\n"
            "                       (http-response))\n"
            "                      (else\n"
            "                       (let* ((r0 (http-response))\n"
            "                              (r1 (http-response-with-header r0 \"X-Server-Tag\" user-tag))\n"
            "                              (cid (http-request-header req \"x-client\"))\n"
            "                              (r2 (if cid (http-response-with-header r1 \"X-Echo-Client\" cid) r1)))\n"
            "                         (http-response-with-body r2 (format-echo req))))))))))\n"
            "(web-server-start! srv)\n"
            "(web-server-port srv)\n";

        SummaSchemeValue port_val = summa_make_scheme_unspecified();
        err                       = summa_scheme_eval_cstr(env, SERVER_PROG, &port_val);
        if (err.had)
            printf("scheme eval err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(port_val.type == SummaSchemeIntegerType && port_val.value.integer.value > 0);
        uint16_t port = (uint16_t)port_val.value.integer.value;
        summa_scheme_value_free(&port_val);

        /* Concurrent load across 4 client threads against 4 worker isolates */
        summa_test_thread_t threads[4];
        ScmClientArgs       args[4] = {};
        for (int i = 0; i < 4; ++i) {
            args[i].port = port;
            args[i].tid  = i;
            summa_test_thread_start(&threads[i], scm_client_worker, &args[i]);
        }
        for (int i = 0; i < 4; ++i) {
            summa_test_thread_join(&threads[i]);
            SUMMA_TEST_ASSERT(args[i].ok);
        }

        /* Default empty 200 route */
        char              resp_buf[1024];
        size_t            got         = 0u;
        static const char EMPTY_REQ[] = "GET /empty HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, EMPTY_REQ, strlen(EMPTY_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Length: 0\r\n") != nullptr);

        /* Error isolation: uncaught Scheme error -> 500 */
        static const char BOOM_REQ[] = "GET /boom HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, BOOM_REQ, strlen(BOOM_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 500 Internal Server Error") != nullptr);

        /* Malformed HTTP -> 400 Bad Request */
        static const char BAD_REQ[] = "NOT_HTTP\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, BAD_REQ, strlen(BAD_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 400 Bad Request") != nullptr);

        /* Subsequent healthy request still works after 500 & 400 */
        static const char OK_REQ[] = "GET /ok HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, OK_REQ, strlen(OK_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "GET:/ok?:") != nullptr);

        SummaSchemeValue stop_v = summa_make_scheme_unspecified();
        err                     = summa_scheme_eval_cstr(env,
                                                         "(let ((st (web-server-stats srv)))"
                                                         "  (web-server-stop! srv)"
                                                         "  (let ((ok (and (not (web-server-running? srv))"
                                                         "                 (>= (cdr (assq 'handled st)) 43))))"
                                                         "    (web-server-destroy! srv)"
                                                         "    ok))",
                                                         &stop_v);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(stop_v.type == SummaSchemeBooleanType && stop_v.value.boolean.value);
        summa_scheme_value_free(&stop_v);
    }
}

void test_http_query_method_rfc10008(void) {
    /* 1. C method metadata & status reasons */
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_METHOD_QUERY, summa_http_method_parse("QUERY"));
    SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_METHOD_UNKNOWN, summa_http_method_parse("query"));
    SUMMA_TEST_ASSERT_EQ_STR("QUERY", summa_http_method_name(SUMMA_HTTP_METHOD_QUERY));
    SUMMA_TEST_ASSERT(summa_http_method_is_safe("QUERY"));
    SUMMA_TEST_ASSERT(!summa_http_method_is_safe("POST"));
    SUMMA_TEST_ASSERT(summa_http_method_is_idempotent("QUERY"));
    SUMMA_TEST_ASSERT(!summa_http_method_is_idempotent("POST"));
    SUMMA_TEST_ASSERT(!summa_http_method_is_idempotent("PATCH"));
    SUMMA_TEST_ASSERT(summa_http_method_is_cacheable("QUERY"));
    SUMMA_TEST_ASSERT(summa_http_method_is_cacheable("GET"));
    SUMMA_TEST_ASSERT(summa_http_method_is_cacheable("HEAD"));
    SUMMA_TEST_ASSERT(summa_http_method_is_cacheable("POST"));
    SUMMA_TEST_ASSERT(!summa_http_method_is_cacheable("PUT"));
    SUMMA_TEST_ASSERT(!summa_http_method_is_cacheable("DELETE"));
    SUMMA_TEST_ASSERT_EQ_STR("Continue", summa_http_status_reason(100));
    SUMMA_TEST_ASSERT_EQ_STR("See Other", summa_http_status_reason(303));
    SUMMA_TEST_ASSERT_EQ_STR("Unsupported Media Type", summa_http_status_reason(415));
    SUMMA_TEST_ASSERT_EQ_STR("Unprocessable Content", summa_http_status_reason(422));

    /* 2. Standalone parser with Content-Length, chunked, missing Content-Type, and invalid token */
    static const char QUERY_CL_RAW[] = "QUERY /contacts?limit=5 HTTP/1.1\r\n"
                                       "Host: localhost\r\n"
                                       "Content-Type: application/sql\r\n"
                                       "Content-Length: 27\r\n\r\n"
                                       "select surname, givenname\n\n";
    SCOPED_HTTP_REQ(req) {
        size_t consumed = 0u;
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_PARSE_OK,
            summa_http_parse_request(QUERY_CL_RAW, strlen(QUERY_CL_RAW), 65536u, 65536u, req, &consumed));
        SUMMA_TEST_ASSERT_EQ(strlen(QUERY_CL_RAW), consumed);
        SUMMA_TEST_ASSERT_EQ_STR("QUERY", req->method);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_METHOD_QUERY, req->method_kind);
        SUMMA_TEST_ASSERT_EQ_STR("/contacts", req->path);
        SUMMA_TEST_ASSERT_EQ_STR("limit=5", req->query);
        SUMMA_TEST_ASSERT(summa_http_request_validate_query(req));
        SUMMA_TEST_ASSERT_EQ(27u, req->body_len);
        SUMMA_TEST_ASSERT_EQ_STR("select surname, givenname\n\n", req->body);
    }

    static const char QUERY_CHUNK_RAW[] = "QUERY /contacts HTTP/1.1\r\n"
                                          "Content-Type: text/plain\r\n"
                                          "Transfer-Encoding: chunked\r\n\r\n"
                                          "6\r\nactive\r\n6\r\n=true\n\r\n0\r\n\r\n";
    SCOPED_HTTP_REQ(req) {
        size_t consumed = 0u;
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_PARSE_OK,
            summa_http_parse_request(QUERY_CHUNK_RAW, strlen(QUERY_CHUNK_RAW), 65536u, 65536u, req, &consumed));
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_METHOD_QUERY, req->method_kind);
        SUMMA_TEST_ASSERT(summa_http_request_validate_query(req));
        SUMMA_TEST_ASSERT_EQ(12u, req->body_len);
        SUMMA_TEST_ASSERT_EQ_STR("active=true\n", req->body);
    }

    static const char QUERY_NO_CT_RAW[] = "QUERY /contacts HTTP/1.1\r\nContent-Length: 4\r\n\r\nping";
    SCOPED_HTTP_REQ(req) {
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_PARSE_OK,
            summa_http_parse_request(QUERY_NO_CT_RAW, strlen(QUERY_NO_CT_RAW), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_METHOD_QUERY, req->method_kind);
        SUMMA_TEST_ASSERT(!summa_http_request_validate_query(req));
    }

    SCOPED_HTTP_REQ(req) {
        static const char BAD_CTRL[] = "QU\x01RY / HTTP/1.1\r\n\r\n";
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_BAD_REQUEST,
                             summa_http_parse_request(BAD_CTRL, sizeof(BAD_CTRL) - 1u, 65536u, 65536u, req, nullptr));
        static const char BAD_DELIM[] = "QU(RY / HTTP/1.1\r\n\r\n";
        SUMMA_TEST_ASSERT_EQ(
            SUMMA_HTTP_PARSE_BAD_REQUEST,
            summa_http_parse_request(BAD_DELIM, sizeof(BAD_DELIM) - 1u, 65536u, 65536u, req, nullptr));
    }

    /* 3. Serializer HEAD (omit_body) and 204 semantics */
    SCOPED_HTTP_RESP(resp) {
        resp->status = 200;
        SUMMA_TEST_ASSERT(summa_http_response_set_body_cstr(resp, "abcdef"));
        char*  wire     = nullptr;
        size_t wire_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_serialize_response_ex(resp, true, &wire, &wire_len));
        SCOPED_STR(owned_wire, wire) {
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Content-Length: 6\r\n") != nullptr);
            const char* sep = strstr(owned_wire, "\r\n\r\n");
            SUMMA_TEST_ASSERT_NOT_NULL(sep);
            SUMMA_TEST_ASSERT_EQ((size_t)((sep + 4) - owned_wire), wire_len);
        }
    }
    SCOPED_HTTP_RESP(resp) {
        resp->status    = 204;
        char*  wire     = nullptr;
        size_t wire_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_serialize_response_ex(resp, false, &wire, &wire_len));
        SCOPED_STR(owned_wire, wire) {
            SUMMA_TEST_ASSERT(strstr(owned_wire, "HTTP/1.1 204 No Content\r\n") == owned_wire);
            SUMMA_TEST_ASSERT(strstr(owned_wire, "Content-Length:") == nullptr);
        }
    }

    /* 4. Live Scheme (summa http) QUERY server end-to-end */
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        SummaSchemeValue pred_ok = summa_make_scheme_unspecified();
        SummaSchemeError err     = summa_scheme_eval_cstr(env,
                                                          "(and (http-method-safe? \"QUERY\")"
                                                          "     (http-method-idempotent? \"QUERY\")"
                                                          "     (http-method-cacheable? \"QUERY\")"
                                                          "     (not (http-method-safe? \"POST\")))",
                                                          &pred_ok);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(pred_ok.type == SummaSchemeBooleanType && pred_ok.value.boolean.value);
        summa_scheme_value_free(&pred_ok);

        static const char QUERY_PROG[] =
            "(define accepted-types '(\"text/plain\" \"application/json\"))\n"
            "(define (supported-ct? ct)\n"
            "  (or (string=? ct \"text/plain\") (string=? ct \"application/json\")))\n"
            "(define srv\n"
            "  (make-web-server\n"
            "    `((hostname . \"127.0.0.1\")\n"
            "      (port . 0)\n"
            "      (thread-count . 2)\n"
            "      (handler . ,(lambda (req)\n"
            "                    (let* ((m (http-request-method req))\n"
            "                           (ct (http-request-content-type req))\n"
            "                           (base (http-response-with-accept-query\n"
            "                                   (http-response)\n"
            "                                   accepted-types)))\n"
            "                      (cond\n"
            "                        ((and (http-request-query-method? req)\n"
            "                              (string=? (http-request-path req) \"/redirect\"))\n"
            "                         (http-response-query-redirect \"/results/42\"))\n"
            "                        ((and (http-request-query-method? req)\n"
            "                              (or (not ct) (string=? ct \"\")))\n"
            "                         (http-response-with-status\n"
            "                           (http-response-with-body base \"missing content-type\\n\")\n"
            "                           400))\n"
            "                        ((and (http-request-query-method? req) (not (supported-ct? ct)))\n"
            "                         (http-response-unsupported-query-media-type accepted-types))\n"
            "                        (else\n"
            "                         (http-response-with-body base\n"
            "                           (string-append m \"|\"\n"
            "                                          (http-request-path req) \"|\"\n"
            "                                          (http-request-query req) \"|\"\n"
            "                                          (if (http-method-safe? m) \"safe=yes\" \"safe=no\") \"|\"\n"
            "                                          (if (http-method-idempotent? m) \"idempotent=yes\" "
            "\"idempotent=no\") \"|\"\n"
            "                                          (http-request-body req)))))))))))\n"
            "(web-server-start! srv)\n"
            "(web-server-port srv)\n";

        SummaSchemeValue port_val = summa_make_scheme_unspecified();
        err                       = summa_scheme_eval_cstr(env, QUERY_PROG, &port_val);
        if (err.had)
            printf("scheme query eval err: %s\n", err.message);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(port_val.type == SummaSchemeIntegerType && port_val.value.integer.value > 0);
        uint16_t port = (uint16_t)port_val.value.integer.value;
        summa_scheme_value_free(&port_val);

        char   resp_buf[2048];
        size_t got = 0u;

        /* 4a. QUERY with Content-Length body */
        static const char Q_CL[] = "QUERY /search?limit=5 HTTP/1.1\r\n"
                                   "Host: localhost\r\n"
                                   "Content-Type: text/plain\r\n"
                                   "Content-Length: 13\r\n\r\n"
                                   "filter=active";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_CL, strlen(Q_CL), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: text/plain, application/json\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "QUERY|/search|limit=5|safe=yes|idempotent=yes|filter=active") != nullptr);

        /* 4b. QUERY with chunked body */
        static const char Q_CH[] = "QUERY /search HTTP/1.1\r\n"
                                   "Host: localhost\r\n"
                                   "Content-Type: application/json\r\n"
                                   "Transfer-Encoding: chunked\r\n\r\n"
                                   "8\r\n{\"tags\":\r\n10\r\n[\"c23\",\"http\"]}\r\n0\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_CH, strlen(Q_CH), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "{\"tags\":[\"c23\",\"http\"]}") != nullptr);

        /* 4c. QUERY missing Content-Type -> 400 + Accept-Query */
        static const char Q_NO_CT[] = "QUERY /search HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\ntest";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_NO_CT, strlen(Q_NO_CT), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 400 Bad Request") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: text/plain, application/json\r\n") != nullptr);

        /* 4d. QUERY unsupported Content-Type -> 415 + Accept-Query */
        static const char Q_415[] = "QUERY /search HTTP/1.1\r\n"
                                    "Host: localhost\r\n"
                                    "Content-Type: application/xml\r\n"
                                    "Content-Length: 4\r\n\r\n"
                                    "<q/>";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_415, strlen(Q_415), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 415 Unsupported Media Type") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: text/plain, application/json\r\n") != nullptr);

        /* 4e. QUERY 303 See Other redirect */
        static const char Q_303[] = "QUERY /redirect HTTP/1.1\r\n"
                                    "Host: localhost\r\n"
                                    "Content-Type: text/plain\r\n"
                                    "Content-Length: 4\r\n\r\n"
                                    "find";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, Q_303, strlen(Q_303), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 303 See Other") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Location: /results/42\r\n") != nullptr);

        /* 4f. HEAD discovery emits Content-Length and Accept-Query with 0 body bytes */
        static const char HEAD_REQ[] = "HEAD /search HTTP/1.1\r\nHost: localhost\r\n\r\n";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, HEAD_REQ, strlen(HEAD_REQ), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: text/plain, application/json\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Length: ") != nullptr);
        const char* hdr_sep = strstr(resp_buf, "\r\n\r\n");
        SUMMA_TEST_ASSERT_NOT_NULL(hdr_sep);
        if (hdr_sep)
            SUMMA_TEST_ASSERT_EQ((size_t)((hdr_sep + 4) - resp_buf), got);

        /* 4g. QUERY Expect: 100-continue handshake */
        static const char Q_100_HDR[]  = "QUERY /search HTTP/1.1\r\n"
                                         "Host: localhost\r\n"
                                         "Content-Type: text/plain\r\n"
                                         "Expect: 100-continue\r\n"
                                         "Content-Length: 14\r\n\r\n";
        static const char Q_100_BODY[] = "continued-body";
        char              interim[256] = {0};
        SUMMA_TEST_ASSERT(tcp_expect_100_continue_roundtrip(port,
                                                            Q_100_HDR,
                                                            strlen(Q_100_HDR),
                                                            Q_100_BODY,
                                                            strlen(Q_100_BODY),
                                                            interim,
                                                            sizeof(interim),
                                                            resp_buf,
                                                            sizeof(resp_buf)));
        SUMMA_TEST_ASSERT(strstr(interim, "HTTP/1.1 100 Continue\r\n\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "QUERY|/search||safe=yes|idempotent=yes|continued-body") != nullptr);

        SummaSchemeValue stop_v = summa_make_scheme_unspecified();
        err = summa_scheme_eval_cstr(env, "(begin (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
        SUMMA_TEST_ASSERT(!err.had);
        summa_scheme_value_free(&stop_v);
    }
}

static uint64_t test_now_ms(void) {
    struct timespec ts = {0};
#ifdef CLOCK_MONOTONIC
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void test_sleep_ms(int ms) {
    if (ms <= 0)
        return;
    struct timespec ts = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L};
    (void)nanosleep(&ts, nullptr);
}

typedef int ScopedSockFd;

static void close_scoped_sock(ScopedSockFd fd) {
    if (fd >= 0)
        close(fd);
}

static int connect_loopback_sock(uint16_t port) {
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

#define SCOPED_SOCK(var, port) \
    SUMMA_TEST_SCOPED_VALUE(ScopedSockFd, var, connect_loopback_sock(port), close_scoped_sock)

typedef struct ScopedSock6 {
    int fds[6];
} ScopedSock6;

static ScopedSock6 alloc_scoped_sock6(uint16_t port) {
    ScopedSock6 g = {{-1, -1, -1, -1, -1, -1}};
    for (int i = 0; i < 6; ++i)
        g.fds[i] = connect_loopback_sock(port);
    return g;
}

static void close_scoped_sock6(ScopedSock6 g) {
    for (int i = 0; i < 6; ++i) {
        if (g.fds[i] >= 0)
            close(g.fds[i]);
    }
}

#define SCOPED_SOCK6(var, port) SUMMA_TEST_SCOPED_VALUE(ScopedSock6, var, alloc_scoped_sock6(port), close_scoped_sock6)

static bool tcp_send_all(int fd, const char* data, size_t len) {
    size_t sent = 0u;
    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, 0);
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

static size_t parse_hdr_content_length(const char* hdrs, size_t hdr_len) {
    for (size_t i = 0u; i + 15u < hdr_len; ++i) {
        if ((i == 0u || hdrs[i - 1u] == '\n') && tolower((unsigned char)hdrs[i]) == 'c') {
            static const char CL[] = "content-length:";
            bool              eq   = true;
            for (size_t j = 0u; j < 15u; ++j) {
                if (tolower((unsigned char)hdrs[i + j]) != CL[j]) {
                    eq = false;
                    break;
                }
            }
            if (eq) {
                size_t p = i + 15u;
                while (p < hdr_len && (hdrs[p] == ' ' || hdrs[p] == '\t'))
                    ++p;
                size_t val = 0u;
                while (p < hdr_len && isdigit((unsigned char)hdrs[p])) {
                    val = val * 10u + (size_t)(hdrs[p] - '0');
                    ++p;
                }
                return val;
            }
        }
    }
    return 0u;
}

static bool
tcp_read_http_frame(int fd, char* stash, size_t stash_cap, size_t* io_len, char* out_resp, size_t out_cap) {
    for (;;) {
        if (*io_len > 0u) {
            stash[*io_len]  = '\0';
            const char* sep = strstr(stash, "\r\n\r\n");
            if (sep) {
                size_t hdr_len   = (size_t)((sep + 4) - stash);
                size_t cl        = parse_hdr_content_length(stash, hdr_len);
                size_t frame_len = hdr_len + cl;
                if (*io_len >= frame_len) {
                    if (frame_len >= out_cap)
                        return false;
                    memcpy(out_resp, stash, frame_len);
                    out_resp[frame_len] = '\0';
                    size_t rem          = *io_len - frame_len;
                    if (rem > 0u)
                        memmove(stash, stash + frame_len, rem);
                    *io_len = rem;
                    return true;
                }
            }
        }
        if (*io_len + 1u >= stash_cap)
            return false;
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
        int           pr  = poll(&pfd, 1u, 3000);
        if (pr <= 0)
            return false;
        ssize_t n = recv(fd, stash + *io_len, stash_cap - 1u - *io_len, 0);
        if (n <= 0)
            return false;
        *io_len += (size_t)n;
    }
}

static bool tcp_expect_clean_eof(int fd, int timeout_ms) {
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    int           pr  = poll(&pfd, 1u, timeout_ms);
    if (pr <= 0)
        return false;
    char    tmp[64];
    ssize_t n = recv(fd, tmp, sizeof(tmp), 0);
    return n == 0;
}

void test_http_nonblocking_accept_slowloris(void) {
    SummaHttpServerConfig cfg = summa_http_server_config_default();
    cfg.port                  = 0u;
    cfg.thread_count          = 2u;
    cfg.read_timeout_ms       = 600;
    cfg.handler               = c_echo_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        SUMMA_TEST_ASSERT(port > 0u);

        SCOPED_SOCK(slow_fd, port) {
            SUMMA_TEST_ASSERT(slow_fd >= 0);
            static const char PARTIAL[] = "GET /slow HTTP/1.1\r\nHost: loc";
            SUMMA_TEST_ASSERT(tcp_send_all(slow_fd, PARTIAL, sizeof(PARTIAL) - 1u));

            uint64_t          t0     = test_now_ms();
            static const char FAST[] = "GET /fast HTTP/1.1\r\nHost: localhost\r\n\r\n";
            char              resp_buf[1024];
            size_t            got = 0u;
            SUMMA_TEST_ASSERT(tcp_roundtrip(port, FAST, strlen(FAST), resp_buf, sizeof(resp_buf), &got));
            uint64_t elapsed = test_now_ms() - t0;

            SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp_buf, "GET /fast||") != nullptr);
            SUMMA_TEST_ASSERT(elapsed < 300u);
        }

        summa_http_server_stop(srv);
    }
}

void test_http_keep_alive_reuse_pipelining_limits_and_scheme(void) {
    /* 1. Sequential HTTP/1.1 reuse, Keep-Alive countdown, max-requests EOF & stats */
    SummaHttpServerConfig cfg   = summa_http_server_config_default();
    cfg.port                    = 0u;
    cfg.thread_count            = 2u;
    cfg.keep_alive              = true;
    cfg.keep_alive_timeout_ms   = 3000;
    cfg.keep_alive_max_requests = 4u;
    cfg.handler                 = c_echo_handler;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);

        SCOPED_SOCK(fd, port) {
            SUMMA_TEST_ASSERT(fd >= 0);
            char   stash[4096];
            char   resp[2048];
            size_t slen = 0u;

            static const char R1[] = "GET /k1?a=1 HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, R1, strlen(R1)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(fd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET /k1|a=1|") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Keep-Alive: timeout=3, max=3\r\n") != nullptr);

            static const char R2[] = "POST /k2 HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nhello";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, R2, strlen(R2)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(fd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "POST /k2||hello") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Keep-Alive: timeout=3, max=2\r\n") != nullptr);

            static const char R3[] =
                "POST /k3 HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, R3, strlen(R3)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(fd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "POST /k3||abc") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Keep-Alive: timeout=3, max=1\r\n") != nullptr);

            static const char R4[] = "QUERY /k4 HTTP/1.1\r\nHost: localhost\r\nContent-Type: text/plain\r\n"
                                     "Content-Length: 3\r\n\r\nq=1";
            SUMMA_TEST_ASSERT(tcp_send_all(fd, R4, strlen(R4)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(fd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "QUERY /k4||q=1") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: close\r\n") != nullptr);
            SUMMA_TEST_ASSERT(tcp_expect_clean_eof(fd, 2000));
        }

        SummaHttpServerStats st = summa_http_server_stats(srv);
        SUMMA_TEST_ASSERT_EQ(1ULL, st.connections_accepted);
        SUMMA_TEST_ASSERT_EQ(4ULL, st.requests_handled);
        SUMMA_TEST_ASSERT_EQ(3ULL, st.keep_alive_reuses);
        SUMMA_TEST_ASSERT_EQ(0ULL, st.bad_requests);
        summa_http_server_stop(srv);
    }

    /* 2. Pipelined 2-in-1 send() + HTTP/1.0 keep-alive opt-in */
    SummaHttpServerConfig pcfg   = summa_http_server_config_default();
    pcfg.port                    = 0u;
    pcfg.thread_count            = 2u;
    pcfg.keep_alive              = true;
    pcfg.keep_alive_max_requests = 10u;
    pcfg.handler                 = c_echo_handler;

    SCOPED_HTTP_SRV(psrv, &pcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(psrv);
        SUMMA_TEST_ASSERT(summa_http_server_start(psrv));
        uint16_t port = summa_http_server_port(psrv);

        SCOPED_SOCK(pfd, port) {
            SUMMA_TEST_ASSERT(pfd >= 0);
            static const char PIPE_REQ[] = "GET /p1 HTTP/1.1\r\nHost: localhost\r\n\r\n"
                                           "GET /p2 HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(pfd, PIPE_REQ, strlen(PIPE_REQ)));

            char   stash[4096];
            char   resp[2048];
            size_t slen = 0u;
            SUMMA_TEST_ASSERT(tcp_read_http_frame(pfd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET /p1||") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);

            SUMMA_TEST_ASSERT(tcp_read_http_frame(pfd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET /p2||") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: close\r\n") != nullptr);
            SUMMA_TEST_ASSERT(tcp_expect_clean_eof(pfd, 2000));
        }

        SCOPED_SOCK(h10fd, port) {
            SUMMA_TEST_ASSERT(h10fd >= 0);
            char   stash[4096];
            char   resp[2048];
            size_t slen = 0u;

            static const char T1[] = "GET /ten1 HTTP/1.0\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(h10fd, T1, strlen(T1)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(h10fd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET /ten1||") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);

            static const char T2[] = "GET /ten2 HTTP/1.0\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(h10fd, T2, strlen(T2)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(h10fd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET /ten2||") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: close\r\n") != nullptr);
            SUMMA_TEST_ASSERT(tcp_expect_clean_eof(h10fd, 2000));
        }

        SummaHttpServerStats pst = summa_http_server_stats(psrv);
        SUMMA_TEST_ASSERT_EQ(2ULL, pst.connections_accepted);
        SUMMA_TEST_ASSERT_EQ(4ULL, pst.requests_handled);
        SUMMA_TEST_ASSERT_EQ(2ULL, pst.keep_alive_reuses);
        SUMMA_TEST_ASSERT_EQ(0ULL, pst.bad_requests);
        summa_http_server_stop(psrv);
    }

    /* 3. Non-starvation + LRU idle eviction + silent idle timeout */
    SummaHttpServerConfig icfg = summa_http_server_config_default();
    icfg.port                  = 0u;
    icfg.thread_count          = 2u;
    icfg.keep_alive            = true;
    icfg.keep_alive_timeout_ms = 250;
    icfg.max_idle_connections  = 4u;
    icfg.handler               = c_echo_handler;

    SCOPED_HTTP_SRV(isrv, &icfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(isrv);
        SUMMA_TEST_ASSERT(summa_http_server_start(isrv));
        uint16_t port = summa_http_server_port(isrv);

        SCOPED_SOCK6(idle_grp, port) {
            for (int i = 0; i < 6; ++i) {
                SUMMA_TEST_ASSERT(idle_grp.fds[i] >= 0);
                static const char REQ[] = "GET /idle HTTP/1.1\r\nHost: localhost\r\n\r\n";
                char              stash[1024];
                char              resp[1024];
                size_t            slen = 0u;
                SUMMA_TEST_ASSERT(tcp_send_all(idle_grp.fds[i], REQ, strlen(REQ)));
                SUMMA_TEST_ASSERT(
                    tcp_read_http_frame(idle_grp.fds[i], stash, sizeof(stash), &slen, resp, sizeof(resp)));
                SUMMA_TEST_ASSERT(strstr(resp, "GET /idle||") != nullptr);
                test_sleep_ms(5);
            }

            for (int w = 0; w < 20 && summa_http_server_stats(isrv).active_idle_keepalive == 0ULL; ++w)
                test_sleep_ms(5);
            SummaHttpServerStats ist1 = summa_http_server_stats(isrv);
            SUMMA_TEST_ASSERT(ist1.active_idle_keepalive <= 4ULL);

            /* 7th request must succeed immediately even on 2 worker threads */
            char              r7[1024];
            size_t            g7   = 0u;
            static const char Q7[] = "GET /lucky7 HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
            uint64_t          t0   = test_now_ms();
            bool              ok7  = tcp_roundtrip(port, Q7, strlen(Q7), r7, sizeof(r7), &g7);
            uint64_t          el7  = test_now_ms() - t0;
            SUMMA_TEST_ASSERT(ok7);
            SUMMA_TEST_ASSERT(el7 < 300u);
            SUMMA_TEST_ASSERT(strstr(r7, "GET /lucky7||") != nullptr);

            /* Hold idle_grp open so server-side keep_alive_timeout_ms must expire & reap them */
            for (int w = 0; w < 40 && summa_http_server_stats(isrv).active_idle_keepalive > 0ULL; ++w)
                test_sleep_ms(25);
            SummaHttpServerStats ist2 = summa_http_server_stats(isrv);
            SUMMA_TEST_ASSERT_EQ(0ULL, ist2.active_idle_keepalive);
            SUMMA_TEST_ASSERT_EQ(0ULL, ist2.bad_requests);
        }
        summa_http_server_stop(isrv);
    }

    /* 4. Scheme make-web-server keep-alive config + web-server-stats */
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));

        static const char SCM_KA_PROG[] = "(define srv\n"
                                          "  (make-web-server\n"
                                          "    `((hostname . \"127.0.0.1\")\n"
                                          "      (port . 0)\n"
                                          "      (threads . 2)\n"
                                          "      (keep-alive . #t)\n"
                                          "      (keep-alive-timeout-ms . 3000)\n"
                                          "      (keep-alive-max-requests . 5)\n"
                                          "      (handler . ,(lambda (req)\n"
                                          "                    (http-response-with-body (http-response)\n"
                                          "                      (string-append (http-request-method req) \":\"\n"
                                          "                                     (http-request-path req) \":\"\n"
                                          "                                     (http-request-body req))))))))\n"
                                          "(web-server-start! srv)\n"
                                          "(web-server-port srv)\n";

        SummaSchemeValue pval = summa_make_scheme_unspecified();
        SummaSchemeError err  = summa_scheme_eval_cstr(env, SCM_KA_PROG, &pval);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(pval.type == SummaSchemeIntegerType && pval.value.integer.value > 0);
        uint16_t port = (uint16_t)pval.value.integer.value;
        summa_scheme_value_free(&pval);

        SCOPED_SOCK(sfd, port) {
            SUMMA_TEST_ASSERT(sfd >= 0);
            char   stash[4096];
            char   resp[2048];
            size_t slen = 0u;

            static const char S1[] = "GET /s1 HTTP/1.1\r\nHost: localhost\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(sfd, S1, strlen(S1)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(sfd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET:/s1:") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);

            static const char S2[] = "POST /s2 HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nbody2";
            SUMMA_TEST_ASSERT(tcp_send_all(sfd, S2, strlen(S2)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(sfd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "POST:/s2:body2") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: keep-alive\r\n") != nullptr);

            static const char S3[] = "GET /s3 HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
            SUMMA_TEST_ASSERT(tcp_send_all(sfd, S3, strlen(S3)));
            SUMMA_TEST_ASSERT(tcp_read_http_frame(sfd, stash, sizeof(stash), &slen, resp, sizeof(resp)));
            SUMMA_TEST_ASSERT(strstr(resp, "GET:/s3:") != nullptr);
            SUMMA_TEST_ASSERT(strstr(resp, "Connection: close\r\n") != nullptr);
            SUMMA_TEST_ASSERT(tcp_expect_clean_eof(sfd, 2000));
        }

        SummaSchemeValue stats_ok = summa_make_scheme_unspecified();
        err                       = summa_scheme_eval_cstr(env,
                                                           "(let ((st (web-server-stats srv)))\n"
                                                           "  (and (= (cdr (assq 'accepted st)) 1)\n"
                                                           "       (= (cdr (assq 'handled st)) 3)\n"
                                                           "       (= (cdr (assq 'keep-alive-reuses st)) 2)\n"
                                                           "       (= (cdr (assq 'bad-requests st)) 0)))",
                                                           &stats_ok);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(stats_ok.type == SummaSchemeBooleanType && stats_ok.value.boolean.value);
        summa_scheme_value_free(&stats_ok);

        SummaSchemeValue stop_v = summa_make_scheme_unspecified();
        err = summa_scheme_eval_cstr(env, "(begin (web-server-stop! srv) (web-server-destroy! srv))", &stop_v);
        SUMMA_TEST_ASSERT(!err.had);
        summa_scheme_value_free(&stop_v);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http", argc, argv);
    SUMMA_TEST_RUN(test_http_parse_and_serialize);
    SUMMA_TEST_RUN(test_http_c_server_concurrent_worker_pool);
    SUMMA_TEST_RUN(test_http_scheme_worker_queue_echo_server);
    SUMMA_TEST_RUN(test_http_query_method_rfc10008);
    SUMMA_TEST_RUN(test_http_nonblocking_accept_slowloris);
    SUMMA_TEST_RUN(test_http_keep_alive_reuse_pipelining_limits_and_scheme);
    return summa_test_end();
}
