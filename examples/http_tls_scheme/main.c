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

#include <stdio.h>
#include <summa/http/http_tls_scheme.h>

int main(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    if (!env || !summa_http_scheme_register(env) || !summa_http_client_scheme_register(env) ||
        !summa_http_tls_scheme_register(env)) {
        fprintf(stderr, "Failed registering Scheme HTTP/TLS environment\n");
        if (env)
            summa_scheme_environment_release(env);
        return 1;
    }

    const char* script =
        "(let* ((ca (tls-generate-self-signed-cert '((cn . \"Example CA\") (is-ca? . #t))))\n"
        "       (leaf (tls-generate-self-signed-cert\n"
        "               (list (cons 'cn \"demo.summa.local\")\n"
        "                     (cons 'dns-sans '(\"demo.summa.local\"))\n"
        "                     (cons 'issuer-cert-pem (cdr (assq 'cert-pem ca)))\n"
        "                     (cons 'issuer-key-pem (cdr (assq 'key-pem ca))))))\n"
        "       (srv (make-https-server\n"
        "              (list (cons 'host \"127.0.0.1\")\n"
        "                    (cons 'port 0)\n"
        "                    (cons 'threads 2)\n"
        "                    (cons 'cert-pem (cdr (assq 'cert-pem leaf)))\n"
        "                    (cons 'key-pem (cdr (assq 'key-pem leaf)))\n"
        "                    (cons 'handler (lambda (req)\n"
        "                                     (http-response 200 '((\"Content-Type\" . \"text/plain\"))\n"
        "                                                    (string-append \"hello over TLS 1.3 from \"\n"
        "                                                                   (http-request-path req)))))))))\n"
        "  (https-server-start! srv)\n"
        "  (let* ((url (string-append \"https://127.0.0.1:\" (number->string (https-server-port srv)) \"/summa\"))\n"
        "         (resp (http-get url (list (cons 'tls (list (cons 'ca-pem (cdr (assq 'cert-pem ca)))\n"
        "                                                    (cons 'sni \"demo.summa.local\")))))))\n"
        "    (https-server-stop! srv)\n"
        "    (let ((stats (https-server-stats srv)))\n"
        "      (https-server-destroy! srv)\n"
        "      (list (http-response-status resp)\n"
        "            (http-response-body resp)\n"
        "            (cdr (assq 'tls-handshakes-ok stats))))))\n";

    SummaSchemeValue res = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_scheme_eval_cstr(env, script, &res);
    int              rc  = 0;
    if (err.had) {
        fprintf(stderr, "Error: %s\n", err.message ? err.message : "(null)");
        rc = 1;
    } else {
        SummaSchemeValue status_v = res.value.pair->car;
        SummaSchemeValue body_v   = res.value.pair->cdr.value.pair->car;
        SummaSchemeValue hs_v     = res.value.pair->cdr.value.pair->cdr.value.pair->car;
        printf("HTTP %lld: %s (tls_handshakes_ok=%lld)\n",
               (long long)status_v.value.integer.value,
               body_v.value.string.value->value,
               (long long)hs_v.value.integer.value);
    }

    summa_scheme_value_free(&res);
    summa_http_tls_scheme_shutdown_all();
    summa_http_client_scheme_shutdown_all();
    summa_http_scheme_shutdown_all();
    summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
    return rc;
}
