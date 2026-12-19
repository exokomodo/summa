#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_STREAM_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_ROUTER_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_X509_IMPLEMENTATION
#define SUMMA_TLS13_IMPLEMENTATION
#define SUMMA_HTTP_TLS_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_SCHEME_IMPLEMENTATION
#define SUMMA_HTTP_TLS_SCHEME_IMPLEMENTATION

#include <summa/http/http_tls_scheme.h>
#include <summa/http/http_tls_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void destroy_scm_env(SummaSchemeEnvironment env) {
    summa_http_tls_scheme_shutdown_all();
    summa_http_client_scheme_shutdown_all();
    summa_http_scheme_shutdown_all();
    if (env)
        summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
}

static SummaSchemeEnvironment make_tls_test_env(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    if (!env)
        return nullptr;
    if (!summa_http_scheme_register(env) || !summa_http_client_scheme_register(env) ||
        !summa_http_tls_scheme_register(env)) {
        destroy_scm_env(env);
        return nullptr;
    }
    return env;
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, make_tls_test_env(), destroy_scm_env)

static void destroy_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}

#define SCOPED_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scm_val)

typedef struct TempPemPaths {
    char ca_path[128];
    char cert_path[128];
    char key_path[128];
} TempPemPaths;

static void destroy_temp_pems(TempPemPaths p) {
    if (p.ca_path[0])
        (void)unlink(p.ca_path);
    if (p.cert_path[0])
        (void)unlink(p.cert_path);
    if (p.key_path[0])
        (void)unlink(p.key_path);
}

#define SCOPED_TEMP_PEMS(var, init) SUMMA_TEST_SCOPED_VALUE(TempPemPaths, var, init, destroy_temp_pems)

static bool eval_ok(SummaSchemeEnvironment env, const char* src, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_eval_cstr(env, src, out);
    if (err.had) {
        fprintf(stderr, "Scheme eval error: %s\n", err.message ? err.message : "(null)");
        return false;
    }
    return true;
}

static bool write_text_file(const char* path, const char* content) {
    FILE* fp = fopen(path, "wb");
    if (!fp)
        return false;
    size_t len = strlen(content);
    bool   ok  = (fwrite(content, 1u, len, fp) == len);
    return fclose(fp) == 0 && ok;
}

static bool eval_str_to_file(SummaSchemeEnvironment env, const char* expr, const char* path) {
    bool ok = false;
    SCOPED_VAL(val) {
        if (eval_ok(env, expr, &val) && val.type == SummaSchemeStringType && val.value.string.value &&
            val.value.string.value->value) {
            ok = write_text_file(path, val.value.string.value->value);
        }
    }
    return ok;
}

void test_tls_scheme_cert_generate_and_parse(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        const char* code =
            "(let* ((ca (tls-generate-self-signed-cert\n"
            "             '((cn . \"Summa Test Root CA\")\n"
            "               (org . \"Summa\")\n"
            "               (is-ca? . #t)\n"
            "               (path-len . 0)\n"
            "               (valid-days . 30))))\n"
            "       (leaf (tls-generate-self-signed-cert\n"
            "               (list (cons 'cn \"api.summa.local\")\n"
            "                     (cons 'org \"Summa HTTP\")\n"
            "                     (cons 'dns-sans '(\"api.summa.local\" \"*.summa.local\"))\n"
            "                     (cons 'ip4-sans '(\"127.0.0.1\"))\n"
            "                     (cons 'issuer-cert-pem (cdr (assq 'cert-pem ca)))\n"
            "                     (cons 'issuer-key-pem (cdr (assq 'key-pem ca))))))\n"
            "       (parsed-ca (tls-parse-cert (cdr (assq 'cert-pem ca))))\n"
            "       (parsed-leaf (tls-parse-cert (cdr (assq 'cert-der leaf)))))\n"
            "  (and (equal? (cdr (assq 'subject-cn parsed-ca)) \"Summa Test Root CA\")\n"
            "       (equal? (cdr (assq 'subject-org parsed-ca)) \"Summa\")\n"
            "       (eq? (cdr (assq 'is-ca? parsed-ca)) #t)\n"
            "       (equal? (cdr (assq 'subject-cn parsed-leaf)) \"api.summa.local\")\n"
            "       (equal? (cdr (assq 'issuer-cn parsed-leaf)) \"Summa Test Root CA\")\n"
            "       (eq? (cdr (assq 'is-ca? parsed-leaf)) #f)\n"
            "       (equal? (cdr (assq 'dns-sans parsed-leaf)) '(\"api.summa.local\" \"*.summa.local\"))\n"
            "       (equal? (cdr (assq 'ip-sans parsed-leaf)) '(\"127.0.0.1\"))\n"
            "       (= (string-length (cdr (assq 'fingerprint-sha256 parsed-leaf))) 64)\n"
            "       (equal? (cdr (assq 'fingerprint-sha256 parsed-leaf))\n"
            "               (cdr (assq 'fingerprint-sha256 leaf)))))";
        SCOPED_VAL(res) {
            SUMMA_TEST_ASSERT(eval_ok(env, code, &res));
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }
}

void test_https_scheme_server_and_oneshot_client(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        const char* code =
            "(let* ((ca (tls-generate-self-signed-cert\n"
            "             '((cn . \"Summa Local CA\") (is-ca? . #t) (path-len . 0))))\n"
            "       (leaf (tls-generate-self-signed-cert\n"
            "               (list (cons 'cn \"api.summa.local\")\n"
            "                     (cons 'dns-sans '(\"api.summa.local\"))\n"
            "                     (cons 'ip4-sans '(\"127.0.0.1\"))\n"
            "                     (cons 'issuer-cert-pem (cdr (assq 'cert-pem ca)))\n"
            "                     (cons 'issuer-key-pem (cdr (assq 'key-pem ca))))))\n"
            "       (handler\n"
            "         (lambda (req)\n"
            "           (let ((m (http-request-method req))\n"
            "                 (p (http-request-path req))\n"
            "                 (b (http-request-body req))\n"
            "                 (r (http-request-remote req)))\n"
            "             (cond\n"
            "               ((and (string=? m \"GET\") (string=? p \"/hello\"))\n"
            "                (http-response 200 '((\"Content-Type\" . \"text/plain\"))\n"
            "                               (string-append \"hi:\" r)))\n"
            "               ((and (string=? m \"POST\") (string=? p \"/echo\"))\n"
            "                (http-response 200 '((\"Content-Type\" . \"text/plain\")) b))\n"
            "               ((and (string=? m \"QUERY\") (string=? p \"/search\"))\n"
            "                (http-response 200 '((\"Content-Type\" . \"application/json\")) b))\n"
            "               ((and (string=? m \"GET\") (string=? p \"/info\"))\n"
            "                (http-response 200 '((\"Content-Type\" . \"application/json\"))\n"
            "                               \"{\\\"ok\\\":true,\\\"proto\\\":\\\"tls13\\\"}\"))\n"
            "               (else (http-response 404 '((\"Content-Type\" . \"text/plain\")) \"nope\"))))))\n"
            "       (srv (make-https-server\n"
            "              (list (cons 'host \"127.0.0.1\")\n"
            "                    (cons 'port 0)\n"
            "                    (cons 'threads 2)\n"
            "                    (cons 'cert-pem (string-append (cdr (assq 'cert-pem leaf)) (cdr (assq 'cert-pem "
            "ca))))\n"
            "                    (cons 'key-pem (cdr (assq 'key-pem leaf)))\n"
            "                    (cons 'handler handler)))))\n"
            "  (https-server-start! srv)\n"
            "  (let* ((port (https-server-port srv))\n"
            "         (base (string-append \"https://127.0.0.1:\" (number->string port)))\n"
            "         (tls-opts (list (cons 'ca-pem (cdr (assq 'cert-pem ca)))\n"
            "                         (cons 'sni \"api.summa.local\")))\n"
            "         (r-get (http-get (string-append base \"/hello\") (list (cons 'tls tls-opts))))\n"
            "         (r-post (http-post (string-append base \"/echo\") \"secret-payload\" (list (cons 'tls "
            "tls-opts))))\n"
            "         (r-qry (http-query-json (string-append base \"/search\")\n"
            "                                 '((\"filter\" . \"tls\") (\"limit\" . 3))\n"
            "                                 (list (cons 'tls tls-opts))))\n"
            "         (r-json (http-get-json (string-append base \"/info\") (list (cons 'tls tls-opts))))\n"
            "         (running (https-server-running? srv)))\n"
            "    (https-server-stop! srv)\n"
            "    (let ((stats (https-server-stats srv))\n"
            "          (destroyed (https-server-destroy! srv)))\n"
            "      (and running\n"
            "           destroyed\n"
            "           (= (http-response-status r-get) 200)\n"
            "           (> (string-length (http-response-body r-get)) 4)\n"
            "           (= (http-response-status r-post) 200)\n"
            "           (equal? (http-response-body r-post) \"secret-payload\")\n"
            "           (= (http-response-status r-qry) 200)\n"
            "           (equal? (cdr (assoc \"filter\" (http-response-data r-qry))) \"tls\")\n"
            "           (= (cdr (assoc \"limit\" (http-response-data r-qry))) 3)\n"
            "           (= (http-response-status r-json) 200)\n"
            "           (eq? (cdr (assoc \"ok\" (http-response-data r-json))) #t)\n"
            "           (equal? (cdr (assoc \"proto\" (http-response-data r-json))) \"tls13\")\n"
            "           (>= (cdr (assq 'tls-handshakes-ok stats)) 4)\n"
            "           (>= (cdr (assq 'handled stats)) 4)))))";
        SCOPED_VAL(res) {
            SUMMA_TEST_ASSERT(eval_ok(env, code, &res));
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }
}

void test_https_scheme_verify_failures_and_file_creds(void) {
    TempPemPaths init = {0};
    long         pid  = (long)getpid();
    snprintf(init.ca_path, sizeof(init.ca_path), "/tmp/summa_tls_scm_ca_%ld.pem", pid);
    snprintf(init.cert_path, sizeof(init.cert_path), "/tmp/summa_tls_scm_cert_%ld.pem", pid);
    snprintf(init.key_path, sizeof(init.key_path), "/tmp/summa_tls_scm_key_%ld.pem", pid);

    SCOPED_TEMP_PEMS(paths, init)
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        const char* setup =
            "(begin\n"
            "  (define ca (tls-generate-self-signed-cert '((cn . \"File CA\") (is-ca? . #t))))\n"
            "  (define other-ca (tls-generate-self-signed-cert '((cn . \"Wrong CA\") (is-ca? . #t))))\n"
            "  (define leaf (tls-generate-self-signed-cert\n"
            "                 (list (cons 'cn \"file.summa.local\")\n"
            "                       (cons 'dns-sans '(\"file.summa.local\"))\n"
            "                       (cons 'issuer-cert-pem (cdr (assq 'cert-pem ca)))\n"
            "                       (cons 'issuer-key-pem (cdr (assq 'key-pem ca))))))\n"
            "  #t)";
        SCOPED_VAL(sres) {
            SUMMA_TEST_ASSERT(eval_ok(env, setup, &sres));
        }
        SUMMA_TEST_ASSERT(eval_str_to_file(env, "(cdr (assq 'cert-pem ca))", paths.ca_path));
        SUMMA_TEST_ASSERT(eval_str_to_file(env, "(cdr (assq 'cert-pem leaf))", paths.cert_path));
        SUMMA_TEST_ASSERT(eval_str_to_file(env, "(cdr (assq 'key-pem leaf))", paths.key_path));

        char code[4096];
        snprintf(
            code,
            sizeof(code),
            "(let* ((srv (make-https-server\n"
            "              (list (cons 'host \"127.0.0.1\")\n"
            "                    (cons 'port 0)\n"
            "                    (cons 'threads 2)\n"
            "                    (cons 'cert-file \"%s\")\n"
            "                    (cons 'key-file \"%s\")\n"
            "                    (cons 'handler (lambda (req) (http-response 200 '() \"file-ok\")))))))\n"
            "  (https-server-start! srv)\n"
            "  (let* ((url (string-append \"https://127.0.0.1:\" (number->string (https-server-port srv)) \"/\"))\n"
            "         (bad-ca (guard (e (else #t))\n"
            "                   (http-get url (list (cons 'tls (list (cons 'ca-pem (cdr (assq 'cert-pem "
            "other-ca)))\n"
            "                                                      (cons 'sni \"file.summa.local\")))))\n"
            "                   #f))\n"
            "         (bad-sni (guard (e (else #t))\n"
            "                    (http-get url (list (cons 'tls (list (cons 'ca-file \"%s\")\n"
            "                                                       (cons 'sni \"evil.example\")))))\n"
            "                    #f))\n"
            "         (expired (guard (e (else #t))\n"
            "                    (http-get url (list (cons 'tls (list (cons 'ca-file \"%s\")\n"
            "                                                       (cons 'sni \"file.summa.local\")\n"
            "                                                       (cons 'now-unix 2000000000)))))\n"
            "                    #f))\n"
            "         (skip (http-get url (list (cons 'tls '((insecure-skip-verify? . #t))))))\n"
            "         (good (http-get url (list (cons 'tls (list (cons 'ca-file \"%s\")\n"
            "                                                    (cons 'sni \"file.summa.local\")))))))\n"
            "    (https-server-stop! srv)\n"
            "    (https-server-destroy! srv)\n"
            "    (and bad-ca bad-sni expired\n"
            "         (= (http-response-status skip) 200)\n"
            "         (equal? (http-response-body skip) \"file-ok\")\n"
            "         (= (http-response-status good) 200)\n"
            "         (equal? (http-response-body good) \"file-ok\"))))",
            paths.cert_path,
            paths.key_path,
            paths.ca_path,
            paths.ca_path,
            paths.ca_path);
        SCOPED_VAL(res) {
            SUMMA_TEST_ASSERT(eval_ok(env, code, &res));
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }
}

void test_https_scheme_pooled_client_and_keepalive(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        const char* code =
            "(let* ((ca (tls-generate-self-signed-cert '((cn . \"Pool CA\") (is-ca? . #t))))\n"
            "       (leaf (tls-generate-self-signed-cert\n"
            "               (list (cons 'cn \"pool.summa.local\")\n"
            "                     (cons 'dns-sans '(\"pool.summa.local\"))\n"
            "                     (cons 'issuer-cert-pem (cdr (assq 'cert-pem ca)))\n"
            "                     (cons 'issuer-key-pem (cdr (assq 'key-pem ca))))))\n"
            "       (srv (make-https-server\n"
            "              (list (cons 'host \"127.0.0.1\")\n"
            "                    (cons 'port 0)\n"
            "                    (cons 'threads 2)\n"
            "                    (cons 'keep-alive? #t)\n"
            "                    (cons 'cert-pem (cdr (assq 'cert-pem leaf)))\n"
            "                    (cons 'key-pem (cdr (assq 'key-pem leaf)))\n"
            "                    (cons 'handler (lambda (req)\n"
            "                                     (http-response 200 '() (http-request-path req)))))))\n"
            "       (cli (make-http-client\n"
            "              (list (cons 'threads 2)\n"
            "                    (cons 'keep-alive? #t)\n"
            "                    (cons 'tls (list (cons 'ca-pem (cdr (assq 'cert-pem ca)))\n"
            "                                     (cons 'sni \"pool.summa.local\")))))))\n"
            "  (https-server-start! srv)\n"
            "  (let* ((base (string-append \"https://127.0.0.1:\" (number->string (https-server-port srv))))\n"
            "         (r1 (http-client-wait! (http-client-submit! cli (list (cons 'url (string-append base "
            "\"/1\"))))))\n"
            "         (r2 (http-client-wait! (http-client-submit! cli (list (cons 'url (string-append base "
            "\"/2\"))))))\n"
            "         (r3 (http-client-wait! (http-client-submit! cli (list (cons 'url (string-append base "
            "\"/3\"))))))\n"
            "         (r4 (http-client-wait! (http-client-submit! cli (list (cons 'url (string-append base "
            "\"/4\")))))))\n"
            "    (http-client-close! cli)\n"
            "    (https-server-stop! srv)\n"
            "    (let ((stats (https-server-stats srv)))\n"
            "      (https-server-destroy! srv)\n"
            "      (and (equal? (http-response-body r1) \"/1\")\n"
            "           (equal? (http-response-body r2) \"/2\")\n"
            "           (equal? (http-response-body r3) \"/3\")\n"
            "           (equal? (http-response-body r4) \"/4\")\n"
            "           (>= (cdr (assq 'tls-handshakes-ok stats)) 1)\n"
            "           (>= (cdr (assq 'handled stats)) 4)\n"
            "           (>= (cdr (assq 'keep-alive-reuses stats)) 1)))))";
        SCOPED_VAL(res) {
            SUMMA_TEST_ASSERT(eval_ok(env, code, &res));
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("http_tls_scheme", argc, argv);
    SUMMA_TEST_RUN(test_tls_scheme_cert_generate_and_parse);
    SUMMA_TEST_RUN(test_https_scheme_server_and_oneshot_client);
    SUMMA_TEST_RUN(test_https_scheme_verify_failures_and_file_creds);
    SUMMA_TEST_RUN(test_https_scheme_pooled_client_and_keepalive);
    return summa_test_end();
}
