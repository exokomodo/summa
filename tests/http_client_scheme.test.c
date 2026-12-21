#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION

#include <summa/http/http_scheme.h>
#include <summa/http/http_router.h>
#include <summa/http/http_client_scheme.h>
#include <summa/http/http_client_scheme.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef SummaHttpServer* ScopedHttpSrv;
typedef SummaHttpRouter* ScopedHttpRouter;
typedef SummaHttpWsHub*  ScopedWsHub;
typedef char*            ScopedTempPath;

static void destroy_scoped_http_srv(ScopedHttpSrv s) {
    summa_http_server_destroy(s);
}

#define SCOPED_HTTP_SRV(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpSrv, var, summa_http_server_create(cfg), destroy_scoped_http_srv)

static void destroy_scoped_router(ScopedHttpRouter r) {
    summa_http_router_destroy(r);
}

#define SCOPED_ROUTER(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHttpRouter, var, summa_http_router_create(), destroy_scoped_router)

static void destroy_scoped_ws_hub(ScopedWsHub h) {
    summa_http_ws_hub_destroy(h);
}

#define SCOPED_WS_HUB(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(ScopedWsHub, var, summa_http_ws_hub_create(cfg), destroy_scoped_ws_hub)

static void destroy_scoped_env(SummaSchemeEnvironment e) {
    summa_http_client_scheme_shutdown_all();
    summa_http_scheme_shutdown_all();
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
}

#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}

#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

static char* make_temp_download_path(void) {
    char tmpl[] = "/tmp/summa_http_cli_scm_dl_XXXXXX";
    int  fd     = mkstemp(tmpl);
    if (fd >= 0)
        close(fd);
    size_t len = strlen(tmpl);
    char*  p   = malloc(len + 1u);
    if (p)
        memcpy(p, tmpl, len + 1u);
    return p;
}

static void destroy_scoped_temp_path(ScopedTempPath p) {
    if (p) {
        (void)unlink(p);
        free(p);
    }
}

#define SCOPED_TEMP_PATH(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedTempPath, var, make_temp_download_path(), destroy_scoped_temp_path)

static void destroy_scoped_deflate_res(SummaDeflateResult r) {
    summa_deflate_result_free(&r);
}
#define SCOPED_DEFLATE_RES(var, expr) \
    SUMMA_TEST_SCOPED_VALUE(SummaDeflateResult, var, (expr), destroy_scoped_deflate_res)

/* ── Helper: Define Base URL in Scheme Environment ────────────────────────── */

static bool define_base_url(SummaSchemeEnvironment env, const char* var_name, const char* scheme, uint16_t port) {
    char expr[160];
    snprintf(expr, sizeof(expr), "(define %s \"%s://127.0.0.1:%u\")", var_name, scheme, (unsigned)port);
    SummaSchemeValue tmp = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &tmp);
    summa_scheme_value_free(&tmp);
    return !err.had;
}

static bool define_cstr_var(SummaSchemeEnvironment env, const char* var_name, const char* value) {
    char expr[512];
    snprintf(expr, sizeof(expr), "(define %s \"%s\")", var_name, value);
    SummaSchemeValue tmp = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &tmp);
    summa_scheme_value_free(&tmp);
    return !err.had;
}

/* ── Loopback HTTP Router Handlers ────────────────────────────────────────── */

static void route_echo(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    const char* xhdr = summa_http_request_header(req, "x-test-hdr");
    if (xhdr)
        summa_http_response_set_header(resp, "X-Echo-Hdr", xhdr);
    summa_http_response_set_header(resp, "Content-Type", "text/plain; charset=utf-8");

    char out[1024];
    int  n       = snprintf(out,
                            sizeof(out),
                            "%s %s|%.*s",
                            req->method ? req->method : "",
                            req->path ? req->path : "/",
                            (int)(req->body_len < 512u ? req->body_len : 512u),
                            req->body ? req->body : "");
    resp->status = 200;
    summa_http_response_set_body(resp, out, n > 0 ? (size_t)n : 0u);
}

static void
route_redirect(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 302;
    summa_http_response_set_header(resp, "Location", "/final");
    summa_http_response_set_body_cstr(resp, "redirecting");
}

static void
route_final(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body_cstr(resp, "arrived-at-final");
}

static void
route_query_text(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    const char* ct = summa_http_request_header(req, "content-type");
    summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, "text/plain, application/json");
    if (!ct || !*ct) {
        resp->status = 400;
        summa_http_response_set_body_cstr(resp, "missing content-type");
        return;
    }
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_header(resp, "X-Query-CT", ct);
    char buf[512];
    int  n = snprintf(buf,
                      sizeof(buf),
                      "QUERY:%.*s",
                      (int)(req->body_len < 400u ? req->body_len : 400u),
                      req->body ? req->body : "");
    summa_http_response_set_body(resp, buf, n > 0 ? (size_t)n : 0u);
}

static void
route_json_get(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;

    SummaJsonValue obj = summa_json_object();
    summa_json_object_set(&obj, "service", summa_json_string("summa"));
    summa_json_object_set(&obj, "version", summa_json_number(23.0));
    summa_json_object_set(&obj, "ok", summa_json_bool(true));
    summa_json_object_set(&obj, "empty", summa_json_null());

    SummaJsonValue arr = summa_json_array();
    summa_json_array_push(&arr, summa_json_number(10.0));
    summa_json_array_push(&arr, summa_json_number(20.0));
    summa_json_object_set(&obj, "items", arr);

    resp->status = 200;
    summa_http_response_set_json(resp, &obj);
    summa_json_free(&obj);
}

static void
route_json_query(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    summa_http_response_set_header(resp, SUMMA_HTTP_HEADER_ACCEPT_QUERY, "application/json");
    SummaJsonResult     jres = {0};
    SummaHttpJsonStatus st   = summa_http_request_parse_json(req, nullptr, &jres);
    if (st != SUMMA_HTTP_JSON_OK) {
        summa_http_response_set_json_error(resp, summa_http_json_status_http_code(st, req), jres.error.message);
        summa_json_free(&jres.value);
        return;
    }

    SummaJsonValue reply = summa_json_object();
    summa_json_object_set(&reply, "method", summa_json_string(req->method ? req->method : ""));
    summa_json_object_set(&reply, "received", jres.value);
    jres.value = summa_json_null();

    resp->status = 200;
    summa_http_response_set_json(resp, &reply);
    summa_json_free(&reply);
}

static void
route_form_post(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    SummaHttpFormParams params;
    summa_http_form_params_init(&params);
    if (!summa_http_request_form_params(req, 64u, &params)) {
        resp->status = 400;
        summa_http_response_set_body_cstr(resp, "invalid form");
        summa_http_form_params_free(&params);
        return;
    }

    const char* user = summa_http_form_get(&params, "user");
    const char* note = summa_http_form_get(&params, "note");
    const char* num  = summa_http_form_get(&params, "count");
    char        buf[256];
    int n = snprintf(buf, sizeof(buf), "user=%s;note=%s;count=%s", user ? user : "", note ? note : "", num ? num : "");
    summa_http_form_params_free(&params);

    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body(resp, buf, n > 0 ? (size_t)n : 0u);
}

static void
route_download(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;

    static const char PAYLOAD[] = "summa-download-line-1\nsumma-download-line-2\n0123456789abcdef\n";
    resp->status                = 200;
    summa_http_response_set_header(resp, "Content-Type", "application/octet-stream");
    summa_http_response_set_body(resp, PAYLOAD, sizeof(PAYLOAD) - 1u);
}

static void
route_set_cookie(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;

    resp->status = 200;
    summa_http_response_set_header(resp, "Set-Cookie", "sid=abc123; Path=/");
    summa_http_response_set_body_cstr(resp, "cookie-set");
}

static void
route_check_cookie(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    const char* cookie = summa_http_request_header(req, "cookie");
    resp->status       = 200;
    summa_http_response_set_body_cstr(resp, cookie ? cookie : "no-cookie");
}

static void route_item(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    (void)userdata;

    const char* id = summa_http_router_param(req, "id");
    char        buf[128];
    int         n = snprintf(buf, sizeof(buf), "item:%s", id ? id : "");
    resp->status  = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body(resp, buf, n > 0 ? (size_t)n : 0u);
}

static void route_slow(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;

    struct timespec ts = {.tv_sec = 0, .tv_nsec = 400000000L}; /* 400ms */
    (void)nanosleep(&ts, nullptr);
    resp->status = 200;
    summa_http_response_set_body_cstr(resp, "slow-ok");
}

static bool build_http_test_router(SummaHttpRouter* r) {
    return summa_http_router_get(r, "/echo", route_echo, nullptr) &&
           summa_http_router_post(r, "/echo", route_echo, nullptr) &&
           summa_http_router_put(r, "/echo", route_echo, nullptr) &&
           summa_http_router_delete(r, "/echo", route_echo, nullptr) &&
           summa_http_router_get(r, "/redirect", route_redirect, nullptr) &&
           summa_http_router_get(r, "/final", route_final, nullptr) &&
           summa_http_router_query(r, "/query", route_query_text, nullptr, "text/plain") &&
           summa_http_router_get(r, "/json", route_json_get, nullptr) &&
           summa_http_router_query(r, "/json-query", route_json_query, nullptr, "application/json") &&
           summa_http_router_post(r, "/json-post", route_json_query, nullptr) &&
           summa_http_router_post(r, "/form", route_form_post, nullptr) &&
           summa_http_router_get(r, "/download", route_download, nullptr) &&
           summa_http_router_get(r, "/set-cookie", route_set_cookie, nullptr) &&
           summa_http_router_get(r, "/check-cookie", route_check_cookie, nullptr) &&
           summa_http_router_get(r, "/items/:id", route_item, nullptr) &&
           summa_http_router_get(r, "/slow", route_slow, nullptr);
}

/* ── Loopback SSE & WebSocket Stream Server ───────────────────────────────── */

static void ws_server_on_message(
    SummaHttpWsSession* ws, SummaHttpWsOpcode opcode, const uint8_t* data, size_t len, void* userdata) {
    (void)userdata;
    if (opcode == SUMMA_HTTP_WS_OPCODE_TEXT) {
        char buf[512];
        int  n = snprintf(buf, sizeof(buf), "echo:%.*s", (int)(len < 480u ? len : 480u), (const char*)data);
        if (n >= 0)
            summa_http_ws_send_text(ws, buf, (size_t)n);
    } else if (opcode == SUMMA_HTTP_WS_OPCODE_BINARY) {
        summa_http_ws_send_binary(ws, data, len);
    }
}

static void
sse_ws_stream_handler(SummaHttpConn* conn, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)wid;
    (void)tls;
    SummaHttpWsHub* ws_hub = userdata;

    if (conn->req && conn->req->path && strcmp(conn->req->path, "/events") == 0) {
        SummaHttpSseWriter sse;
        if (!summa_http_sse_begin(&sse, conn, nullptr, 0u))
            return;

        const char* last_id = summa_http_sse_last_event_id(conn->req);
        const char* custom  = summa_http_request_header(conn->req, "x-sse-client");
        char        d1[128];
        snprintf(d1, sizeof(d1), "first|last=%s|hdr=%s", last_id ? last_id : "", custom ? custom : "");

        (void)summa_http_sse_send(&sse, "greeting", d1, "ev-1", 250);
        (void)summa_http_sse_send(&sse, "update", "second", "ev-2", -1);
        (void)summa_http_sse_send(&sse, "update", "third", "ev-3", -1);
        summa_http_sse_close(&sse);
        return;
    }

    if (conn->req && conn->req->path && strcmp(conn->req->path, "/ws") == 0 && ws_hub) {
        static const char* const PROTOS[] = {"chat.v1", "echo.v1"};
        SummaHttpWsUpgradeOpts   opts     = {
            .protocols      = PROTOS,
            .protocol_count = 2u,
            .callbacks =
                {
                    .on_message = ws_server_on_message,
                    .userdata   = nullptr,
                },
        };
        (void)summa_http_ws_hub_upgrade(ws_hub, conn, &opts);
        return;
    }

    resp->status = 404;
    summa_http_response_set_body_cstr(resp, "not found");
}

/* ── Test 1: One-Shot Fetch, Verbs, Redirects, & RFC 10008 QUERY ──────────── */

void test_http_client_scheme_one_shot_and_query(void) {
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT_NOT_NULL(router);
        SUMMA_TEST_ASSERT(build_http_test_router(router));

        SummaHttpServerConfig cfg = summa_http_server_config_default();
        cfg.port                  = 0u;
        cfg.thread_count          = 2u;
        cfg.handler               = summa_http_router_handler;
        cfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            SCOPED_SCM_ENV(env) {
                SUMMA_TEST_ASSERT_NOT_NULL(env);
                SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
                SUMMA_TEST_ASSERT(summa_http_client_scheme_register(env));
                SUMMA_TEST_ASSERT(define_base_url(env, "base-url", "http", port));

                SCOPED_SCM_VAL(res) {
                    static const char PROG[] =
                        "(let* ((r-get (http-get (string-append base-url \"/echo\")\n"
                        "                '((headers . ((\"X-Test-Hdr\" . \"hello-hdr\"))))))\n"
                        "       (r-post (http-post (string-append base-url \"/echo\") \"post-body\"))\n"
                        "       (r-put (http-put (string-append base-url \"/echo\") \"put-body\"))\n"
                        "       (r-del (http-delete (string-append base-url \"/echo\")))\n"
                        "       (r-fetch (http-fetch `((url . ,(string-append base-url \"/echo\"))\n"
                        "                              (method . post)\n"
                        "                              (content-type . \"text/plain\")\n"
                        "                              (body . \"via-fetch\")\n"
                        "                              (timeout-ms . 3000))))\n"
                        "       (r-redir (http-get (string-append base-url \"/redirect\")))\n"
                        "       (r-noredir (http-get (string-append base-url \"/redirect\")\n"
                        "                    '((follow-redirects? . #f))))\n"
                        "       (r-query (http-query (string-append base-url \"/query\")\n"
                        "                   \"text/plain\" \"select * from books\")))\n"
                        "  (and (= (http-response-status r-get) 200)\n"
                        "       (string=? (http-response-reason r-get) \"OK\")\n"
                        "       (string=? (http-response-version r-get) \"HTTP/1.1\")\n"
                        "       (string=? (http-response-header r-get \"x-echo-hdr\") \"hello-hdr\")\n"
                        "       (pair? (http-response-headers r-get))\n"
                        "       (string=? (http-response-body r-get) \"GET /echo|\")\n"
                        "       (= (http-response-status r-post) 200)\n"
                        "       (string=? (http-response-body r-post) \"POST /echo|post-body\")\n"
                        "       (= (http-response-status r-put) 200)\n"
                        "       (string=? (http-response-body r-put) \"PUT /echo|put-body\")\n"
                        "       (= (http-response-status r-del) 200)\n"
                        "       (string=? (http-response-body r-del) \"DELETE /echo|\")\n"
                        "       (= (http-response-status r-fetch) 200)\n"
                        "       (string=? (http-response-body r-fetch) \"POST /echo|via-fetch\")\n"
                        "       (= (http-response-status r-redir) 200)\n"
                        "       (string=? (http-response-body r-redir) \"arrived-at-final\")\n"
                        "       (= (http-response-redirect-count r-redir) 1)\n"
                        "       (string=? (http-response-effective-url r-redir)\n"
                        "                 (string-append base-url \"/final\"))\n"
                        "       (= (http-response-status r-noredir) 302)\n"
                        "       (= (http-response-redirect-count r-noredir) 0)\n"
                        "       (= (http-response-status r-query) 200)\n"
                        "       (string=? (http-response-header r-query \"x-query-ct\") \"text/plain\")\n"
                        "       (string=? (http-response-body r-query) \"QUERY:select * from books\")))";
                    SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
                    if (err.had)
                        printf("one-shot scheme err: %s\n", err.message);
                    SUMMA_TEST_ASSERT(!err.had);
                    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                }

                /* RFC 10008 QUERY rejects blank Content-Type */
                SCOPED_SCM_VAL(res) {
                    SummaSchemeError err = summa_scheme_eval_cstr(
                        env, "(http-query (string-append base-url \"/query\") \"\" \"body\")", &res);
                    SUMMA_TEST_ASSERT(err.had);
                }
            }

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 2: JSON, Form POST, & File Download ─────────────────────────────── */

void test_http_client_scheme_json_form_download(void) {
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT_NOT_NULL(router);
        SUMMA_TEST_ASSERT(build_http_test_router(router));

        SummaHttpServerConfig cfg = summa_http_server_config_default();
        cfg.port                  = 0u;
        cfg.thread_count          = 2u;
        cfg.handler               = summa_http_router_handler;
        cfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            SCOPED_TEMP_PATH(dl_path) {
                SUMMA_TEST_ASSERT_NOT_NULL(dl_path);

                SCOPED_SCM_ENV(env) {
                    SUMMA_TEST_ASSERT_NOT_NULL(env);
                    SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
                    SUMMA_TEST_ASSERT(summa_http_client_scheme_register(env));
                    SUMMA_TEST_ASSERT(define_base_url(env, "base-url", "http", port));
                    SUMMA_TEST_ASSERT(define_cstr_var(env, "dl-path", dl_path));

                    SCOPED_SCM_VAL(res) {
                        static const char PROG[] =
                            "(let* ((rj (http-get-json (string-append base-url \"/json\")))\n"
                            "       (jd (http-response-data rj))\n"
                            "       (rq (http-query-json (string-append base-url \"/json-query\")\n"
                            "             '((tag . \"c23\") (limit . 5) (flags . #(1 2 3)) (opt . null))))\n"
                            "       (qd (cdr (assq 'json rq)))\n"
                            "       (qrec (cdr (assoc \"received\" qd)))\n"
                            "       (rf (http-post-form (string-append base-url \"/form\")\n"
                            "             '((user . \"alice\") (\"note\" . \"hello world\") (count . 42))))\n"
                            "       (rd (http-download (string-append base-url \"/download\") dl-path)))\n"
                            "  (and (= (http-response-status rj) 200)\n"
                            "       (string=? (cdr (assoc \"service\" jd)) \"summa\")\n"
                            "       (= (cdr (assoc \"version\" jd)) 23)\n"
                            "       (eq? (cdr (assoc \"ok\" jd)) #t)\n"
                            "       (eq? (cdr (assoc \"empty\" jd)) 'null)\n"
                            "       (equal? (cdr (assoc \"items\" jd)) '(10 20))\n"
                            "       (= (http-response-status rq) 200)\n"
                            "       (string=? (http-response-header rq \"accept-query\") \"application/json\")\n"
                            "       (string=? (cdr (assoc \"method\" qd)) \"QUERY\")\n"
                            "       (string=? (cdr (assoc \"tag\" qrec)) \"c23\")\n"
                            "       (= (cdr (assoc \"limit\" qrec)) 5)\n"
                            "       (equal? (cdr (assoc \"flags\" qrec)) '(1 2 3))\n"
                            "       (eq? (cdr (assoc \"opt\" qrec)) 'null)\n"
                            "       (= (http-response-status rf) 200)\n"
                            "       (string=? (http-response-body rf) \"user=alice;note=hello world;count=42\")\n"
                            "       (= (http-response-status rd) 200)))";
                        SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
                        if (err.had)
                            printf("json/form/dl err: %s\n", err.message);
                        SUMMA_TEST_ASSERT(!err.had);
                        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                    }

                    /* Verify exact bytes written to disk by http-download */
                    FILE* f = fopen(dl_path, "rb");
                    SUMMA_TEST_ASSERT_NOT_NULL(f);
                    if (f) {
                        char   buf[256] = {0};
                        size_t n        = fread(buf, 1u, sizeof(buf) - 1u, f);
                        fclose(f);
                        buf[n] = '\0';
                        SUMMA_TEST_ASSERT_EQ_STR("summa-download-line-1\nsumma-download-line-2\n0123456789abcdef\n",
                                                 buf);
                    }
                }
            }

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 3: Threaded Pool Client, Callbacks, Stats, Cookies, & Cancel ────── */

void test_http_client_scheme_pooled_client(void) {
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT_NOT_NULL(router);
        SUMMA_TEST_ASSERT(build_http_test_router(router));

        SummaHttpServerConfig cfg = summa_http_server_config_default();
        cfg.port                  = 0u;
        cfg.thread_count          = 4u;
        cfg.handler               = summa_http_router_handler;
        cfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            SCOPED_SCM_ENV(env) {
                SUMMA_TEST_ASSERT_NOT_NULL(env);
                SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
                SUMMA_TEST_ASSERT(summa_http_client_scheme_register(env));
                SUMMA_TEST_ASSERT(define_base_url(env, "base-url", "http", port));

                SCOPED_SCM_VAL(res) {
                    static const char PROG[] =
                        "(let* ((cli (make-http-client '((thread-count . 3)\n"
                        "                                (queue-cap . 32)\n"
                        "                                (cookie-jar? . #t)\n"
                        "                                (keep-alive? . #t)\n"
                        "                                (connect-timeout-ms . 3000)\n"
                        "                                (read-timeout-ms . 3000)\n"
                        "                                (max-redirects . 5))))\n"
                        "       (cb-hits 0)\n"
                        "       (err-caught #f)\n"
                        "       (h1 (http-client-submit! cli (string-append base-url \"/items/1\")\n"
                        "             `((on-complete . ,(lambda (resp)\n"
                        "                                 (when (= (http-response-status resp) 200)\n"
                        "                                   (set! cb-hits (+ cb-hits 1))))))))\n"
                        "       (h2 (http-client-submit! cli `((url . ,(string-append base-url \"/items/2\"))\n"
                        "                                      (method . \"GET\"))\n"
                        "             `((on-complete . ,(lambda (resp)\n"
                        "                                 (when (= (http-response-status resp) 200)\n"
                        "                                   (set! cb-hits (+ cb-hits 1))))))))\n"
                        "       (h3 (http-client-submit! cli (string-append base-url \"/items/3\")))\n"
                        "       (r1 (http-client-wait! h1))\n"
                        "       (r2 (http-client-wait! h2))\n"
                        "       (r3 (http-client-wait! h3))\n"
                        "       ;; Cookie jar roundtrip\n"
                        "       (hc1 (http-client-submit! cli (string-append base-url \"/set-cookie\")))\n"
                        "       (rc1 (http-client-wait! hc1))\n"
                        "       (hc2 (http-client-submit! cli (string-append base-url \"/check-cookie\")))\n"
                        "       (rc2 (http-client-wait! hc2))\n"
                        "       ;; Cooperative cancel + on-error callback on caller thread\n"
                        "       (hslow (http-client-submit! cli (string-append base-url \"/slow\")\n"
                        "                `((on-error . ,(lambda (code msg)\n"
                        "                                 (set! err-caught code)\n"
                        "                                 'handled-cancel)))))\n"
                        "       (did-cancel (http-client-cancel! hslow))\n"
                        "       (became-ready (let loop ((n 0))\n"
                        "                       (cond ((http-client-ready? hslow) #t)\n"
                        "                             ((> n 50000000) #f)\n"
                        "                             (else (loop (+ n 1))))))\n"
                        "       (rslow (http-client-wait! hslow))\n"
                        "       (st (http-client-stats cli))\n"
                        "       (closed (http-client-close! cli)))\n"
                        "  (and (string=? (http-response-body r1) \"item:1\")\n"
                        "       (string=? (http-response-body r2) \"item:2\")\n"
                        "       (string=? (http-response-body r3) \"item:3\")\n"
                        "       (= cb-hits 2)\n"
                        "       (= (http-response-status rc1) 200)\n"
                        "       (string=? (http-response-body rc2) \"sid=abc123\")\n"
                        "       did-cancel\n"
                        "       became-ready\n"
                        "       (guard (exn (#t #t)) (http-client-ready? hslow) #f)\n"
                        "       (or (eq? rslow 'handled-cancel)\n"
                        "           (and (pair? rslow) (= (http-response-status rslow) 200)))\n"
                        "       (>= (cdr (assq 'completed st)) 5)\n"
                        "       (= (cdr (assq 'active st)) 0)\n"
                        "       (>= (cdr (assq 'bytes-rx st)) 50)\n"
                        "       (>= (cdr (assq 'bytes-tx st)) 50)\n"
                        "       (integer? (cdr (assq 'pooled-conns st)))\n"
                        "       (integer? (cdr (assq 'failed st)))\n"
                        "       closed))";
                    SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
                    if (err.had)
                        printf("pooled client err: %s\n", err.message);
                    SUMMA_TEST_ASSERT(!err.had);
                    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                }
            }

            summa_http_server_stop(srv);
        }
    }
}

/* ── Test 4: Streaming SSE & WebSocket Client ─────────────────────────────── */

void test_http_client_scheme_sse_and_ws(void) {
    SummaHttpWsHubConfig wcfg = summa_http_ws_hub_config_default();
    SCOPED_WS_HUB(ws_hub, &wcfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(ws_hub);
        SUMMA_TEST_ASSERT(summa_http_ws_hub_start(ws_hub));

        SummaHttpServerConfig cfg = summa_http_server_config_default();
        cfg.port                  = 0u;
        cfg.thread_count          = 3u;
        cfg.stream_handler        = sse_ws_stream_handler;
        cfg.handler_userdata      = ws_hub;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            SCOPED_SCM_ENV(env) {
                SUMMA_TEST_ASSERT_NOT_NULL(env);
                SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
                SUMMA_TEST_ASSERT(summa_http_client_scheme_register(env));
                SUMMA_TEST_ASSERT(define_base_url(env, "http-base", "http", port));
                SUMMA_TEST_ASSERT(define_base_url(env, "ws-base", "ws", port));

                /* 1. SSE subscribe: read all events until server closes */
                SCOPED_SCM_VAL(res) {
                    static const char PROG[] =
                        "(let* ((seen '())\n"
                        "       (summary (http-sse-subscribe\n"
                        "                  (string-append http-base \"/events\")\n"
                        "                  '((headers . ((\"X-SSE-Client\" . \"scheme\")))\n"
                        "                    (last-event-id . \"ev-0\")\n"
                        "                    (max-reconnects . 0))\n"
                        "                  (lambda (ev)\n"
                        "                    (set! seen (append seen (list ev)))\n"
                        "                    #t))))\n"
                        "  (and (= (cdr (assq 'events summary)) 3)\n"
                        "       (eq? (cdr (assq 'reason summary)) 'closed)\n"
                        "       (= (length seen) 3)\n"
                        "       (string=? (cdr (assq 'event (car seen))) \"greeting\")\n"
                        "       (string=? (cdr (assq 'data (car seen))) \"first|last=ev-0|hdr=scheme\")\n"
                        "       (string=? (cdr (assq 'id (car seen))) \"ev-1\")\n"
                        "       (= (cdr (assq 'retry (car seen))) 250)\n"
                        "       (string=? (cdr (assq 'data (cadr seen))) \"second\")\n"
                        "       (string=? (cdr (assq 'data (caddr seen))) \"third\")))";
                    SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
                    if (err.had)
                        printf("sse full err: %s\n", err.message);
                    SUMMA_TEST_ASSERT(!err.had);
                    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                }

                /* 2. SSE subscribe: early stop when on-event returns #f */
                SCOPED_SCM_VAL(res) {
                    static const char PROG[] = "(let* ((count 0)\n"
                                               "       (summary (http-sse-subscribe\n"
                                               "                  (string-append http-base \"/events\")\n"
                                               "                  '()\n"
                                               "                  (lambda (ev)\n"
                                               "                    (set! count (+ count 1))\n"
                                               "                    (< count 2)))))\n"
                                               "  (and (= count 2)\n"
                                               "       (= (cdr (assq 'events summary)) 2)\n"
                                               "       (eq? (cdr (assq 'reason summary)) 'callback-stop)))";
                    SummaSchemeError  err    = summa_scheme_eval_cstr(env, PROG, &res);
                    if (err.had)
                        printf("sse stop err: %s\n", err.message);
                    SUMMA_TEST_ASSERT(!err.had);
                    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                }

                /* 3. WebSocket client: connect, negotiate subprotocol, text + binary echo, timeout, close */
                SCOPED_SCM_VAL(res) {
                    static const char PROG[] = "(let* ((ws (ws-connect (string-append ws-base \"/ws\")\n"
                                               "             '((protocols . (\"chat.v1\" \"echo.v1\"))\n"
                                               "               (read-timeout-ms . 3000))))\n"
                                               "       (is-open (ws-client-open? ws))\n"
                                               "       (proto (ws-client-protocol ws))\n"
                                               "       (stxt (ws-client-send-text! ws \"hello-ws\"))\n"
                                               "       (mtxt (ws-client-recv ws 3000))\n"
                                               "       (sbin (ws-client-send-binary! ws #u8(1 2 3 255)))\n"
                                               "       (mbin (ws-client-recv ws 3000))\n"
                                               "       (mto (ws-client-recv ws 50))\n"
                                               "       (closed (ws-client-close! ws 1000 \"bye\")))\n"
                                               "  (and is-open\n"
                                               "       (string=? proto \"chat.v1\")\n"
                                               "       stxt\n"
                                               "       (pair? mtxt)\n"
                                               "       (eq? (cdr (assq 'kind mtxt)) 'text)\n"
                                               "       (string=? (cdr (assq 'data mtxt)) \"echo:hello-ws\")\n"
                                               "       sbin\n"
                                               "       (pair? mbin)\n"
                                               "       (eq? (cdr (assq 'kind mbin)) 'binary)\n"
                                               "       (equal? (cdr (assq 'data mbin)) #u8(1 2 3 255))\n"
                                               "       (eq? mto #f)\n"
                                               "       closed\n"
                                               "       (not (ws-client-open? ws))))";
                    SummaSchemeError  err    = summa_scheme_eval_cstr(env, PROG, &res);
                    if (err.had)
                        printf("ws client err: %s\n", err.message);
                    SUMMA_TEST_ASSERT(!err.had);
                    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                }
            }

            summa_http_server_stop(srv);
        }

        summa_http_ws_hub_stop(ws_hub);
    }
}

/* ── Test 5: Transparent Client Compression & Decompression Controls ──────── */

static void
route_big_json_comp(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;

    char items[1024];
    items[0]   = '[';
    size_t pos = 1u;
    for (int i = 0; i < 32 && pos + 32u < sizeof(items); ++i) {
        int n = snprintf(items + pos, sizeof(items) - pos, "%s\"item-compress-ok\"", i > 0 ? "," : "");
        if (n > 0)
            pos += (size_t)n;
    }
    if (pos + 2u < sizeof(items)) {
        items[pos++] = ']';
        items[pos]   = '\0';
    }

    char json[1200];
    int  jn      = snprintf(json, sizeof(json), "{\"ok\":true,\"count\":32,\"items\":%s}", items);
    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "application/json");
    summa_http_response_set_body(resp, json, (jn > 0) ? (size_t)jn : 0u);
}

static void
route_scheme_bomb(const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t wid, void* tls, void* userdata) {
    (void)req;
    (void)wid;
    (void)tls;
    (void)userdata;
    typedef uint8_t* ScopedBytes;
    SUMMA_TEST_SCOPED_VALUE(ScopedBytes, big, calloc(64u * 1024u, 1u), free) {
        if (big) {
            memset(big, 'Z', 64u * 1024u);
            SCOPED_DEFLATE_RES(gz, summa_gzip_compress(big, 64u * 1024u, nullptr)) {
                resp->status = 200;
                summa_http_response_set_header(resp, "Content-Type", "text/plain");
                summa_http_response_set_header(resp, "Content-Encoding", "gzip");
                summa_http_response_set_body(resp, (const char*)gz.data, gz.len);
            }
        }
    }
}

void test_http_client_scheme_compression(void) {
    SCOPED_ROUTER(router) {
        SUMMA_TEST_ASSERT_NOT_NULL(router);
        SUMMA_TEST_ASSERT(summa_http_router_use(router, summa_http_router_compress_middleware, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(router, "/big-json", route_big_json_comp, nullptr));
        SUMMA_TEST_ASSERT(summa_http_router_get(router, "/bomb", route_scheme_bomb, nullptr));

        SummaHttpServerConfig cfg = summa_http_server_config_default();
        cfg.port                  = 0u;
        cfg.thread_count          = 2u;
        cfg.handler               = summa_http_router_handler;
        cfg.handler_userdata      = router;

        SCOPED_HTTP_SRV(srv, &cfg) {
            SUMMA_TEST_ASSERT_NOT_NULL(srv);
            SUMMA_TEST_ASSERT(summa_http_server_start(srv));
            uint16_t port = summa_http_server_port(srv);
            SUMMA_TEST_ASSERT(port > 0u);

            SCOPED_SCM_ENV(env) {
                SUMMA_TEST_ASSERT_NOT_NULL(env);
                SUMMA_TEST_ASSERT(summa_http_scheme_register(env));
                SUMMA_TEST_ASSERT(summa_http_client_scheme_register(env));
                SUMMA_TEST_ASSERT(define_base_url(env, "base-url", "http", port));

                SCOPED_SCM_VAL(res) {
                    static const char PROG[] =
                        "(let* ((rj (http-get-json (string-append base-url \"/big-json\")))\n"
                        "       (jd (http-response-data rj))\n"
                        "       (raw (http-get (string-append base-url \"/big-json\")\n"
                        "             '((auto-decompress? . #f)\n"
                        "               (headers . ((\"Accept-Encoding\" . \"gzip\"))))))\n"
                        "       (rb (http-response-body raw))\n"
                        "       (cli (make-http-client '((auto-decompress? . #f))))\n"
                        "       (hc (http-client-submit! cli\n"
                        "             `((url . ,(string-append base-url \"/big-json\"))\n"
                        "               (headers . ((\"Accept-Encoding\" . \"gzip\"))))))\n"
                        "       (rc (http-client-wait! hc))\n"
                        "       (closed (http-client-close! cli))\n"
                        "       (cli2 (make-http-client))\n"
                        "       (hbomb (http-client-submit! cli2\n"
                        "                `((url . ,(string-append base-url \"/bomb\"))\n"
                        "                  (max-response-body-bytes . 4096))\n"
                        "                `((on-error . ,(lambda (code msg) code)))))\n"
                        "       (bomb-sym (http-client-wait! hbomb))\n"
                        "       (closed2 (http-client-close! cli2))\n"
                        "       (bomb-msg (guard (exn (else (if (error-object? exn)\n"
                        "                                      (error-object-message exn)\n"
                        "                                      \"\")))\n"
                        "                   (http-get (string-append base-url \"/bomb\")\n"
                        "                     '((max-response-body-bytes . 4096)))\n"
                        "                   \"\")))\n"
                        "  (and (= (http-response-status rj) 200)\n"
                        "       (string=? (http-response-header rj \"Content-Encoding\") \"gzip\")\n"
                        "       (eq? (cdr (assoc \"ok\" jd)) #t)\n"
                        "       (= (cdr (assoc \"count\" jd)) 32)\n"
                        "       (string=? (http-response-header raw \"Content-Encoding\") \"gzip\")\n"
                        "       (= (char->integer (string-ref rb 0)) 31)\n"
                        "       (< (string-length rb) (string-length (http-response-body rj)))\n"
                        "       (= (char->integer (string-ref (http-response-body rc) 0)) 31)\n"
                        "       closed\n"
                        "       closed2\n"
                        "       (eq? bomb-sym 'response-too-large)\n"
                        "       (> (string-length bomb-msg) 0)))";
                    SummaSchemeError err = summa_scheme_eval_cstr(env, PROG, &res);
                    if (err.had)
                        printf("scheme client compression err: %s\n", err.message);
                    SUMMA_TEST_ASSERT(!err.had);
                    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
                }
            }

            summa_http_server_stop(srv);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_client_scheme", argc, argv);
    SUMMA_TEST_RUN(test_http_client_scheme_one_shot_and_query);
    SUMMA_TEST_RUN(test_http_client_scheme_json_form_download);
    SUMMA_TEST_RUN(test_http_client_scheme_pooled_client);
    SUMMA_TEST_RUN(test_http_client_scheme_sse_and_ws);
    SUMMA_TEST_RUN(test_http_client_scheme_compression);
    return summa_test_end();
}
