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
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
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

int main(int argc, char** argv) {
    summa_test_begin("http", argc, argv);
    SUMMA_TEST_RUN(test_http_parse_and_serialize);
    SUMMA_TEST_RUN(test_http_c_server_concurrent_worker_pool);
    SUMMA_TEST_RUN(test_http_scheme_worker_queue_echo_server);
    return summa_test_end();
}
