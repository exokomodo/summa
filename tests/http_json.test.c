#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_json.h>
#include <summa/http/http_json.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <arpa/inet.h>
#include <math.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef SummaHttpServer*   ScopedHttpSrv;
typedef SummaHttpRequest*  ScopedHttpReq;
typedef SummaHttpResponse* ScopedHttpResp;
typedef char*              ScopedStr;

static void destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}

#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

static SummaHttpRequest* alloc_http_req(void) {
    SummaHttpRequest* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_request_init(r);
    return r;
}

static void destroy_scoped_req(ScopedHttpReq r) {
    summa_http_request_free(r);
    free(r);
}

#define SCOPED_HTTP_REQ(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpReq, var, alloc_http_req(), destroy_scoped_req)

static SummaHttpResponse* alloc_http_resp(void) {
    SummaHttpResponse* r = calloc(1u, sizeof(*r));
    if (r)
        summa_http_response_init(r);
    return r;
}

static void destroy_scoped_resp(ScopedHttpResp r) {
    summa_http_response_free(r);
    free(r);
}

#define SCOPED_HTTP_RESP(var) SUMMA_TEST_SCOPED_VALUE(ScopedHttpResp, var, alloc_http_resp(), destroy_scoped_resp)

static void destroy_scoped_json(SummaJsonValue v) {
    summa_json_free(&v);
}

#define SCOPED_JSON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaJsonValue, var, (init), destroy_scoped_json)

static void destroy_scoped_json_result(SummaJsonResult r) {
    summa_json_free(&r.value);
}

#define SCOPED_JSON_RESULT(var, init) SUMMA_TEST_SCOPED_VALUE(SummaJsonResult, var, (init), destroy_scoped_json_result)

static void destroy_scoped_env(SummaSchemeEnvironment e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_http_scheme_shutdown_all();
}

#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}

#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

static void free_scoped_str(ScopedStr s) {
    free(s);
}

#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedStr, var, (init), free_scoped_str)

/* ── Loopback TCP Helper ──────────────────────────────────────────────────── */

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

/* ── Test 1: Media Type Detection ─────────────────────────────────────────── */

void test_http_json_media_type_detection(void) {
    /* Valid JSON media types */
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("application/json"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("APPLICATION/JSON"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("Application/Json; charset=utf-8"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("  application/json ; charset=\"UTF-8\"  "));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("application/vnd.api+json"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("application/vnd.api+json; charset=utf-8"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("application/problem+json; charset=utf-8"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("application/merge-patch+JSON; version=1"));
    SUMMA_TEST_ASSERT(summa_http_media_type_is_json("text/custom+json"));

    /* Rejected media types */
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json(nullptr));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json(""));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("   "));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("; charset=utf-8"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("text/plain"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("text/plain; charset=utf-8"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application/xml"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application/jsonp"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application/json-seq"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application/+json"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("text/json"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application / json"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application/json/extra"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("json"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("/json"));
    SUMMA_TEST_ASSERT(!summa_http_media_type_is_json("application/"));
}

/* ── Test 2: C Request Parsing & Response Serialization ───────────────────── */

void test_http_json_request_parse_and_response(void) {
    /* 1. Valid POST with application/vnd.api+json; charset=utf-8 */
    SCOPED_HTTP_REQ(req) {
        static const char BODY[] = "{\"name\":\"widget\",\"count\":42}";
        char              raw[256];
        int               rlen = snprintf(raw,
                                          sizeof(raw),
                                          "POST /items HTTP/1.1\r\n"
                                          "Host: localhost\r\n"
                                          "Content-Type: application/vnd.api+json; charset=utf-8\r\n"
                                          "Content-Length: %zu\r\n\r\n%s",
                                          strlen(BODY),
                                          BODY);
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(raw, (size_t)rlen, 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(summa_http_request_is_json(req));

        SCOPED_JSON_RESULT(jres, ((SummaJsonResult){0})) {
            SummaHttpJsonStatus st = summa_http_request_parse_json(req, nullptr, &jres);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_JSON_OK, st);
            SUMMA_TEST_ASSERT_EQ_INT(200, summa_http_json_status_http_code(st, req));
            SUMMA_TEST_ASSERT(jres.ok);
            const SummaJsonValue* name = summa_json_object_get(&jres.value, "name");
            SUMMA_TEST_ASSERT_NOT_NULL(name);
            SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_STRING, name->type);
            SUMMA_TEST_ASSERT_EQ_STR("widget", name->as.string.data);
            const SummaJsonValue* count = summa_json_object_get(&jres.value, "count");
            SUMMA_TEST_ASSERT_NOT_NULL(count);
            SUMMA_TEST_ASSERT_EQ(SUMMA_JSON_NUMBER, count->type);
            SUMMA_TEST_ASSERT(count->as.number == 42.0);
        }
    }

    /* 2. Missing Content-Type: POST -> 415, QUERY -> 400 per RFC 10008 */
    static const char POST_NO_CT[]  = "POST /items HTTP/1.1\r\nContent-Length: 2\r\n\r\n{}";
    static const char QUERY_NO_CT[] = "QUERY /search HTTP/1.1\r\nContent-Length: 2\r\n\r\n{}";
    SCOPED_HTTP_REQ(req) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(POST_NO_CT, strlen(POST_NO_CT), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_request_is_json(req));
        SCOPED_JSON_RESULT(jres, ((SummaJsonResult){0})) {
            SummaHttpJsonStatus st = summa_http_request_parse_json(req, nullptr, &jres);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE, st);
            SUMMA_TEST_ASSERT_EQ_INT(415, summa_http_json_status_http_code(st, req));
            SUMMA_TEST_ASSERT(!jres.ok);
            SUMMA_TEST_ASSERT(strlen(jres.error.message) > 0u);
        }
    }
    SCOPED_HTTP_REQ(req) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(QUERY_NO_CT, strlen(QUERY_NO_CT), 65536u, 65536u, req, nullptr));
        SUMMA_TEST_ASSERT(!summa_http_request_is_json(req));
        SCOPED_JSON_RESULT(jres, ((SummaJsonResult){0})) {
            SummaHttpJsonStatus st = summa_http_request_parse_json(req, nullptr, &jres);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE, st);
            SUMMA_TEST_ASSERT_EQ_INT(400, summa_http_json_status_http_code(st, req));
            SUMMA_TEST_ASSERT(!jres.ok);
        }
    }

    /* 3. Unsupported Content-Type -> 415 */
    static const char BAD_CT[] = "POST /items HTTP/1.1\r\nContent-Type: text/plain\r\nContent-Length: 2\r\n\r\n{}";
    SCOPED_HTTP_REQ(req) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_PARSE_OK,
                             summa_http_parse_request(BAD_CT, strlen(BAD_CT), 65536u, 65536u, req, nullptr));
        SCOPED_JSON_RESULT(jres, ((SummaJsonResult){0})) {
            SummaHttpJsonStatus st = summa_http_request_parse_json(req, nullptr, &jres);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE, st);
            SUMMA_TEST_ASSERT_EQ_INT(415, summa_http_json_status_http_code(st, req));
        }
    }

    /* 4. Response helpers: compact, pretty, and error */
    SCOPED_HTTP_RESP(resp)
    SCOPED_JSON(obj, summa_json_object()) {
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "ok", summa_json_bool(true)));
        SUMMA_TEST_ASSERT(summa_json_object_set(&obj, "n", summa_json_number(7.0)));
        SUMMA_TEST_ASSERT(summa_http_response_set_json(resp, &obj));
        SUMMA_TEST_ASSERT_EQ_STR("{\"ok\":true,\"n\":7}", resp->body);

        char*  wire     = nullptr;
        size_t wire_len = 0u;
        SUMMA_TEST_ASSERT(summa_http_serialize_response(resp, &wire, &wire_len));
        SCOPED_STR(owned, wire) {
            SUMMA_TEST_ASSERT(strstr(owned, "Content-Type: application/json; charset=utf-8\r\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned, "\r\n\r\n{\"ok\":true,\"n\":7}") != nullptr);
        }

        SUMMA_TEST_ASSERT(summa_http_response_set_json_pretty(resp, &obj, true));
        SUMMA_TEST_ASSERT(strstr(resp->body, "\n  \"ok\": true") != nullptr);
    }

    SCOPED_HTTP_RESP(resp) {
        SUMMA_TEST_ASSERT(summa_http_response_set_json_error(resp, 415, "only JSON allowed"));
        SUMMA_TEST_ASSERT_EQ_INT(415, resp->status);
        SCOPED_JSON_RESULT(parsed, summa_json_parse(resp->body, resp->body_len)) {
            SUMMA_TEST_ASSERT(parsed.ok);
            const SummaJsonValue* err_v = summa_json_object_get(&parsed.value, "error");
            const SummaJsonValue* st_v  = summa_json_object_get(&parsed.value, "status");
            SUMMA_TEST_ASSERT_NOT_NULL(err_v);
            SUMMA_TEST_ASSERT_EQ_STR("only JSON allowed", err_v->as.string.data);
            SUMMA_TEST_ASSERT_NOT_NULL(st_v);
            SUMMA_TEST_ASSERT(st_v->as.number == 415.0);
        }
    }
}

/* ── Test 3: Live C SummaHttpServer Loopback (POST & QUERY) ───────────────── */

static void c_json_api_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    const size_t* max_depth_cfg = userdata;

    summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, "application/json");

    SummaJsonParseOptions opts = summa_json_default_parse_options();
    if (max_depth_cfg && *max_depth_cfg > 0u)
        opts.max_depth = *max_depth_cfg;

    SummaJsonResult     jres = {0};
    SummaHttpJsonStatus st   = summa_http_request_parse_json(req, &opts, &jres);
    if (st != SUMMA_HTTP_JSON_OK) {
        int  code = summa_http_json_status_http_code(st, req);
        char detail[256];
        if (st == SUMMA_HTTP_JSON_ERR_INVALID_JSON) {
            snprintf(
                detail, sizeof(detail), "line %zu, col %zu: %s", jres.error.line, jres.error.col, jres.error.message);
        } else {
            snprintf(detail, sizeof(detail), "%s", jres.error.message);
        }
        summa_http_response_set_json_error(resp, code, detail);
        summa_json_free(&jres.value);
        return;
    }

    SummaJsonValue reply = summa_json_object();
    summa_json_object_set(&reply, "method", summa_json_string(req->method ? req->method : ""));
    summa_json_object_set(&reply, "path", summa_json_string(req->path ? req->path : "/"));
    summa_json_object_set(&reply, "received", jres.value);
    jres.value = summa_json_null(); /* ownership transferred into reply */

    resp->status = 200;
    summa_http_response_set_json(resp, &reply);
    summa_json_free(&reply);
}

void test_http_json_c_server_loopback(void) {
    size_t                max_depth = 4u;
    SummaHttpServerConfig cfg       = summa_http_server_config_default();
    cfg.port                        = 0u;
    cfg.thread_count                = 2u;
    cfg.handler                     = c_json_api_handler;
    cfg.handler_userdata            = &max_depth;

    SCOPED_HTTP_SRV(srv, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(srv);
        SUMMA_TEST_ASSERT(summa_http_server_start(srv));
        uint16_t port = summa_http_server_port(srv);
        SUMMA_TEST_ASSERT(port > 0u);

        char   resp_buf[2048];
        size_t got = 0u;

        /* 1. POST valid JSON -> 200 */
        char        post_ok_req[256];
        const char* post_body = "{\"item\":\"book\",\"qty\":3}";
        int         rlen      = snprintf(post_ok_req,
                                         sizeof(post_ok_req),
                                         "POST /echo HTTP/1.1\r\n"
                                         "Host: localhost\r\n"
                                         "Content-Type: application/json; charset=utf-8\r\n"
                                         "Content-Length: %zu\r\n\r\n%s",
                                         strlen(post_body),
                                         post_body);
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, post_ok_req, (size_t)rlen, resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Type: application/json; charset=utf-8\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "\"method\":\"POST\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "\"item\":\"book\"") != nullptr);

        /* 2. QUERY valid JSON (+json subtype) -> 200 + Accept-Query */
        const char* query_body = "{\"filter\":{\"active\":true},\"limit\":10}";
        char        query_ok_req[256];
        rlen = snprintf(query_ok_req,
                        sizeof(query_ok_req),
                        "QUERY /search HTTP/1.1\r\n"
                        "Host: localhost\r\n"
                        "Content-Type: application/vnd.api+json; charset=utf-8\r\n"
                        "Content-Length: %zu\r\n\r\n%s",
                        strlen(query_body),
                        query_body);
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, query_ok_req, (size_t)rlen, resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 200 OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: application/json\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "\"method\":\"QUERY\"") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "\"active\":true") != nullptr);

        /* 3. Wrong Content-Type -> 415 Unsupported Media Type */
        static const char WRONG_CT[] = "POST /echo HTTP/1.1\r\n"
                                       "Host: localhost\r\n"
                                       "Content-Type: text/plain\r\n"
                                       "Content-Length: 2\r\n\r\n"
                                       "{}";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, WRONG_CT, strlen(WRONG_CT), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 415 Unsupported Media Type") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Content-Type: application/json; charset=utf-8\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "\"status\":415") != nullptr);

        /* 4. Missing Content-Type on QUERY -> 400 Bad Request per RFC 10008 */
        static const char QUERY_NO_CT[] = "QUERY /search HTTP/1.1\r\n"
                                          "Host: localhost\r\n"
                                          "Content-Length: 2\r\n\r\n"
                                          "{}";
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, QUERY_NO_CT, strlen(QUERY_NO_CT), resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 400 Bad Request") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "Accept-Query: application/json\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "\"status\":400") != nullptr);

        /* 5. Malformed JSON syntax -> 400 with line/col error info */
        const char* bad_json = "{\n  \"a\": 1,\n  \"b\": [1, ]\n}";
        char        bad_json_req[256];
        rlen = snprintf(bad_json_req,
                        sizeof(bad_json_req),
                        "POST /echo HTTP/1.1\r\n"
                        "Host: localhost\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: %zu\r\n\r\n%s",
                        strlen(bad_json),
                        bad_json);
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, bad_json_req, (size_t)rlen, resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 400 Bad Request") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "line 3, col 12") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "trailing comma") != nullptr);

        /* 6. Max nesting depth exceeded -> 400 with depth error */
        const char* deep_json = "[[[[[1]]]]]";
        char        deep_req[256];
        rlen = snprintf(deep_req,
                        sizeof(deep_req),
                        "QUERY /search HTTP/1.1\r\n"
                        "Host: localhost\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: %zu\r\n\r\n%s",
                        strlen(deep_json),
                        deep_json);
        SUMMA_TEST_ASSERT(tcp_roundtrip(port, deep_req, (size_t)rlen, resp_buf, sizeof(resp_buf), &got));
        SUMMA_TEST_ASSERT(strstr(resp_buf, "HTTP/1.1 400 Bad Request") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp_buf, "maximum nesting depth exceeded") != nullptr);

        summa_http_server_stop(srv);
    }
}

/* ── Test 4: Bidirectional Scheme <-> JSON Conversions ────────────────────── */

void test_http_json_scheme_conversions(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
        SUMMA_TEST_ASSERT(summa_http_json_scheme_register(env));

        /* 1. Nested object, array, int, double, booleans, 'null, Unicode escapes */
        SCOPED_SCM_VAL(res) {
            static const char PROG[] =
                "(let ((v (string->json\n"
                "           \"{\\\"int\\\":42,\\\"neg\\\":-7,\\\"flt\\\":3.25,\\\"t\\\":true,\\\"f\\\":false,\n"
                "             \\\"n\\\":null,\\\"arr\\\":[1,\\\"two\\\",null,true],\n"
                "             \\\"nested\\\":{\\\"u\\\":\\\"caf\\\\u00e9 \\\\uD83D\\\\uDE80\\\"}}\")))\n"
                "  (and (exact? (cdr (assoc \"int\" v)))\n"
                "       (= (cdr (assoc \"int\" v)) 42)\n"
                "       (exact? (cdr (assoc \"neg\" v)))\n"
                "       (= (cdr (assoc \"neg\" v)) -7)\n"
                "       (inexact? (cdr (assoc \"flt\" v)))\n"
                "       (= (cdr (assoc \"flt\" v)) 3.25)\n"
                "       (eq? (cdr (assoc \"t\" v)) #t)\n"
                "       (eq? (cdr (assoc \"f\" v)) #f)\n"
                "       (eq? (cdr (assoc \"n\" v)) 'null)\n"
                "       (equal? (cdr (assoc \"arr\" v)) '(1 \"two\" null #t))\n"
                "       (string=? (cdr (assoc \"u\" (cdr (assoc \"nested\" v)))) \"caf\xc3\xa9 \xf0\x9f\x9a\x80\")))";
            SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
            if (err.had)
                printf("scheme err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }

        /* 2. Scheme -> JSON: symbol keys, string keys, lists, vectors, 'null, booleans, pretty mode */
        SCOPED_SCM_VAL(res) {
            static const char PROG[] = "(let* ((obj `((name . \"summa\")\n"
                                       "              (\"version\" . 23)\n"
                                       "              (pi . 3.5)\n"
                                       "              (ok . #t)\n"
                                       "              (off . #f)\n"
                                       "              (empty . null)\n"
                                       "              (vec . #(10 20 30))\n"
                                       "              (lst . (\"a\" \"b\"))\n"
                                       "              (objs . (((id . 1)) ((id . 2))))))\n"
                                       "       (s (json->string obj))\n"
                                       "       (p (json->string obj #t))\n"
                                       "       (rt (string->json s)))\n"
                                       "  (and (string? s)\n"
                                       "       (> (string-length p) (string-length s))\n"
                                       "       (string=? (cdr (assoc \"name\" rt)) \"summa\")\n"
                                       "       (= (cdr (assoc \"version\" rt)) 23)\n"
                                       "       (= (cdr (assoc \"pi\" rt)) 3.5)\n"
                                       "       (eq? (cdr (assoc \"ok\" rt)) #t)\n"
                                       "       (eq? (cdr (assoc \"off\" rt)) #f)\n"
                                       "       (eq? (cdr (assoc \"empty\" rt)) 'null)\n"
                                       "       (equal? (cdr (assoc \"vec\" rt)) '(10 20 30))\n"
                                       "       (equal? (cdr (assoc \"lst\" rt)) '(\"a\" \"b\"))\n"
                                       "       (= (cdr (assoc \"id\" (car (cdr (assoc \"objs\" rt))))) 1)\n"
                                       "       (= (cdr (assoc \"id\" (cadr (cdr (assoc \"objs\" rt))))) 2)))";
            SummaSchemeError  err    = summa_scheme_eval_cstr(env, PROG, &res);
            if (err.had)
                printf("scheme err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }

        /* 3. Empty list & empty vector encode as "[]" */
        SCOPED_SCM_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(
                env, "(and (string=? (json->string '()) \"[]\") (string=? (json->string '#()) \"[]\"))", &res);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }

        /* 4. Error handling on invalid JSON string & unsupported Scheme values */
        SCOPED_SCM_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, "(string->json \"{bad\")", &res);
            SUMMA_TEST_ASSERT(err.had);
            SUMMA_TEST_ASSERT(strstr(err.message, "line 1") != nullptr);
        }
        SCOPED_SCM_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, "(json->string 'not-null)", &res);
            SUMMA_TEST_ASSERT(err.had);
        }
        SCOPED_SCM_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, "(json->string +nan.0)", &res);
            SUMMA_TEST_ASSERT(err.had);
        }

        /* 5. Direct C <-> Scheme conversion API with large int64 / boundary doubles */
        SCOPED_JSON(jnum, summa_json_number(9007199254740992.0))
        SCOPED_SCM_VAL(snum) {
            SUMMA_TEST_ASSERT(summa_http_json_to_scheme(&jnum, &snum));
            SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, snum.type);
            SUMMA_TEST_ASSERT_EQ(9007199254740992LL, snum.value.integer.value);
        }
        SCOPED_JSON(jbig, summa_json_number(1e30))
        SCOPED_SCM_VAL(sbig) {
            SUMMA_TEST_ASSERT(summa_http_json_to_scheme(&jbig, &sbig));
            SUMMA_TEST_ASSERT_EQ(SummaSchemeFloatingType, sbig.type);
            SUMMA_TEST_ASSERT(fabs(sbig.value.floating.value - 1e30) < 1e20);
        }
    }
}

/* ── Test 5: Scheme HTTP JSON Request & Response Procedures ───────────────── */

void test_http_json_scheme_http_bridge(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
        SUMMA_TEST_ASSERT(summa_http_json_scheme_register(env));

        /* 1. (http-request-json?), (http-request-json), (http-request-try-json) on valid POST & QUERY */
        SCOPED_SCM_VAL(res) {
            static const char PROG[] =
                "(let* ((req-post `((method . \"POST\")\n"
                "                   (path . \"/api/items\")\n"
                "                   (headers . ((\"content-type\" . \"application/json; charset=utf-8\")))\n"
                "                   (body . "
                "\"{\\\"title\\\":\\\"demo\\\",\\\"tags\\\":[\\\"c23\\\",\\\"http\\\"]}\")))\n"
                "       (req-query `((method . \"QUERY\")\n"
                "                    (path . \"/api/search\")\n"
                "                    (headers . ((\"Content-Type\" . \"application/vnd.api+json\")))\n"
                "                    (body . \"{\\\"limit\\\":5}\")))\n"
                "       (req-plain `((method . \"POST\")\n"
                "                    (headers . ((\"content-type\" . \"text/plain\")))\n"
                "                    (body . \"hello\")))\n"
                "       (req-query-noct `((method . \"QUERY\")\n"
                "                         (headers . ())\n"
                "                         (body . \"{}\")))\n"
                "       (req-post-noct `((method . \"POST\")\n"
                "                        (headers . ())\n"
                "                        (body . \"{}\")))\n"
                "       (req-bad-json `((method . \"POST\")\n"
                "                       (headers . ((\"content-type\" . \"application/json\")))\n"
                "                       (body . \"{\\\"x\\\":}\")))\n"
                "       (d-post (http-request-json req-post))\n"
                "       (t-query (http-request-try-json req-query))\n"
                "       (t-plain (http-request-try-json req-plain))\n"
                "       (t-q-noct (http-request-try-json req-query-noct))\n"
                "       (t-p-noct (http-request-try-json req-post-noct))\n"
                "       (t-bad (http-request-try-json req-bad-json)))\n"
                "  (and (http-request-json? req-post)\n"
                "       (http-request-json? req-query)\n"
                "       (not (http-request-json? req-plain))\n"
                "       (not (http-request-json? req-query-noct))\n"
                "       (string=? (cdr (assoc \"title\" d-post)) \"demo\")\n"
                "       (equal? (cdr (assoc \"tags\" d-post)) '(\"c23\" \"http\"))\n"
                "       (eq? (car t-query) #t)\n"
                "       (= (cdr (assoc \"limit\" (cdr t-query))) 5)\n"
                "       (eq? (car t-plain) #f)\n"
                "       (= (cadr t-plain) 415)\n"
                "       (string? (cddr t-plain))\n"
                "       (eq? (car t-q-noct) #f)\n"
                "       (= (cadr t-q-noct) 400)\n"
                "       (eq? (car t-p-noct) #f)\n"
                "       (= (cadr t-p-noct) 415)\n"
                "       (eq? (car t-bad) #f)\n"
                "       (= (cadr t-bad) 400)\n"
                "       (string? (cddr t-bad))))";
            SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
            if (err.had)
                printf("scheme bridge err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }

        /* 2. (http-request-json req) raises descriptive error on missing CT and invalid JSON */
        SCOPED_SCM_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(
                env, "(http-request-json '((method . \"QUERY\") (headers . ()) (body . \"{}\")))", &res);
            SUMMA_TEST_ASSERT(err.had);
            SUMMA_TEST_ASSERT(strstr(err.message, "400") != nullptr);
            SUMMA_TEST_ASSERT(strstr(err.message, "Content-Type") != nullptr);
        }
        SCOPED_SCM_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(
                env,
                "(http-request-json '((method . \"POST\") (headers . ((\"content-type\" . \"application/json\"))) "
                "(body . \"[1,\")))",
                &res);
            SUMMA_TEST_ASSERT(err.had);
            SUMMA_TEST_ASSERT(strstr(err.message, "400") != nullptr);
            SUMMA_TEST_ASSERT(strstr(err.message, "line 1") != nullptr);
        }

        /* 3. (http-response-json data [status [headers]]) + Accept-Query + C wire serialization */
        SCOPED_SCM_VAL(res) {
            static const char PROG[] =
                "(let* ((r1 (http-response-json '((ok . #t) (count . 2))))\n"
                "       (r2 (http-response-json '((created . #t)) 201))\n"
                "       (r3 (http-response-json '((results . #(1 2 3))) 200\n"
                "             '((\"Accept-Query\" . \"application/json\") (\"X-Req\" . \"q1\"))))\n"
                "       (r4 (http-response-with-accept-query\n"
                "             (http-response-json '((error . \"bad media\")) 415)\n"
                "             '(\"application/json\"))))\n"
                "  (and (= (cdr (assq 'status r1)) 200)\n"
                "       (string=? (cdr (assoc \"Content-Type\" (cdr (assq 'headers r1))))\n"
                "                 \"application/json; charset=utf-8\")\n"
                "       (string=? (cdr (assq 'body r1)) \"{\\\"ok\\\":true,\\\"count\\\":2}\")\n"
                "       (= (cdr (assq 'status r2)) 201)\n"
                "       (string=? (cdr (assq 'body r2)) \"{\\\"created\\\":true}\")\n"
                "       (= (cdr (assq 'status r3)) 200)\n"
                "       (string=? (cdr (assoc \"Content-Type\" (cdr (assq 'headers r3))))\n"
                "                 \"application/json; charset=utf-8\")\n"
                "       (string=? (cdr (assoc \"Accept-Query\" (cdr (assq 'headers r3))))\n"
                "                 \"application/json\")\n"
                "       (string=? (cdr (assoc \"X-Req\" (cdr (assq 'headers r3)))) \"q1\")\n"
                "       (string=? (cdr (assq 'body r3)) \"{\\\"results\\\":[1,2,3]}\")\n"
                "       (= (cdr (assq 'status r4)) 415)\n"
                "       (string=? (cdr (assoc \"Accept-Query\" (cdr (assq 'headers r4))))\n"
                "                 \"application/json\")))";
            SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
            if (err.had)
                printf("scheme resp err: %s\n", err.message);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }

        /* 4. Verify (http-response-json ...) feeds cleanly into summa_http_apply_scheme_response */
        SCOPED_SCM_VAL(resp_val)
        SCOPED_HTTP_RESP(c_resp) {
            SummaSchemeError err =
                summa_scheme_eval_cstr(env,
                                       "(http-response-json '((items . (10 20)) (meta . ((total . 2)))) 200\n"
                                       "  '((\"Accept-Query\" . \"application/json\")))",
                                       &resp_val);
            SUMMA_TEST_ASSERT(!err.had);
            summa_http_apply_scheme_response(&resp_val, c_resp);
            SUMMA_TEST_ASSERT_EQ_INT(200, c_resp->status);
            char*  wire     = nullptr;
            size_t wire_len = 0u;
            SUMMA_TEST_ASSERT(summa_http_serialize_response(c_resp, &wire, &wire_len));
            SCOPED_STR(owned_wire, wire) {
                SUMMA_TEST_ASSERT(strstr(owned_wire, "HTTP/1.1 200 OK\r\n") == owned_wire);
                SUMMA_TEST_ASSERT(strstr(owned_wire, "Content-Type: application/json; charset=utf-8\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(owned_wire, "Accept-Query: application/json\r\n") != nullptr);
                SUMMA_TEST_ASSERT(strstr(owned_wire, "\r\n\r\n{\"items\":[10,20],\"meta\":{\"total\":2}}") != nullptr);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_json", argc, argv);
    SUMMA_TEST_RUN(test_http_json_media_type_detection);
    SUMMA_TEST_RUN(test_http_json_request_parse_and_response);
    SUMMA_TEST_RUN(test_http_json_c_server_loopback);
    SUMMA_TEST_RUN(test_http_json_scheme_conversions);
    SUMMA_TEST_RUN(test_http_json_scheme_http_bridge);
    return summa_test_end();
}
