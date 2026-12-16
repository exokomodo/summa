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
#define SUMMA_CLI_IMPLEMENTATION

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/cli/cli.h>
#include <summa/http/http_scheme.h>
#include <unistd.h>

static volatile sig_atomic_t HTTP_EX_STOP = 0;

static void handle_sig(int sig) {
    (void)sig;
    HTTP_EX_STOP = 1;
}

int main(int argc, char** argv) {
    const char* host    = "127.0.0.1";
    int64_t     port    = 8080;
    int64_t     threads = 4;

    const SummaCliOptDef opts[] = {
        {
            .short_name    = 'H',
            .long_name     = "host",
            .value_name    = "ADDR",
            .help          = "Bind hostname/IP (default: 127.0.0.1)",
            .kind          = SUMMA_CLI_STRING,
            .default_value = {.str = "127.0.0.1"},
            .out_str       = &host,
        },
        {
            .short_name    = 'p',
            .long_name     = "port",
            .value_name    = "PORT",
            .help          = "TCP port to listen on (0 for ephemeral, default: 8080)",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 8080},
            .out_i64       = &port,
        },
        {
            .short_name    = 't',
            .long_name     = "threads",
            .value_name    = "N",
            .help          = "Worker queue thread count (default: 4)",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 4},
            .out_i64       = &threads,
        },
    };

    const SummaCliApp app = {
        .name         = "summa-http-echo",
        .version      = "1.0.0",
        .summary      = "Summa HTTP/1.1 Scheme Echo Server built on summa/worker_pool",
        .options      = opts,
        .option_count = sizeof(opts) / sizeof(opts[0]),
    };

    SummaCliResult parsed = summa_cli_parse(&app, argc, argv);
    if (parsed.status == SUMMA_CLI_HELP) {
        printf("%s", parsed.help_text);
        summa_cli_result_free(&parsed);
        return 0;
    }
    if (parsed.status == SUMMA_CLI_VERSION) {
        printf("%s %s\n", app.name, app.version);
        summa_cli_result_free(&parsed);
        return 0;
    }
    if (parsed.status != SUMMA_CLI_OK) {
        fprintf(stderr, "error: %s\n", parsed.error_message);
        summa_cli_print_help(&app, nullptr, stderr);
        summa_cli_result_free(&parsed);
        return 2;
    }
    summa_cli_result_free(&parsed);

    if (port < 0 || port > 65535) {
        fprintf(stderr, "invalid port: %lld\n", (long long)port);
        return 2;
    }
    if (threads <= 0 || threads > 128) {
        fprintf(stderr, "invalid threads: %lld\n", (long long)threads);
        return 2;
    }

    struct sigaction sa = {0};
    sa.sa_handler       = handle_sig;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    if (!env || !summa_http_scheme_register(env)) {
        fprintf(stderr, "failed initializing Scheme HTTP environment\n");
        if (env)
            summa_scheme_environment_release(env);
        return 1;
    }

    char prog_src[4096];
    snprintf(
        prog_src,
        sizeof(prog_src),
        "(define accept-query-types '(\"text/plain\" \"application/x-www-form-urlencoded\" \"application/json\"))\n"
        "(define (format-headers hdrs)\n"
        "  (let loop ((hs hdrs) (acc \"\"))\n"
        "    (if (null? hs)\n"
        "        acc\n"
        "        (loop (cdr hs)\n"
        "              (string-append acc \"  \" (caar hs) \": \" (cdar hs) \"\\n\")))))\n"
        "\n"
        "(define (echo-handler req)\n"
        "  (let* ((m (http-request-method req))\n"
        "         (ct (http-request-content-type req))\n"
        "         (base (http-response-with-accept-query\n"
        "                 (http-response-with-headers (http-response)\n"
        "                   '((\"Content-Type\" . \"text/plain; charset=utf-8\")\n"
        "                     (\"X-Powered-By\" . \"summa-http\")\n"
        "                     (\"Allow\" . \"GET, HEAD, POST, PUT, DELETE, PATCH, OPTIONS, QUERY\")))\n"
        "                 accept-query-types)))\n"
        "    (if (and (http-request-query-method? req) (or (not ct) (string=? ct \"\")))\n"
        "        (http-response-with-status\n"
        "          (http-response-with-body base\n"
        "            \"400 Bad Request: RFC 10008 requires a Content-Type header on QUERY requests\\n\")\n"
        "          400)\n"
        "        (let ((body (string-append\n"
        "                      \"Method:     \" m \"\\n\"\n"
        "                      \"Safe:       \" (if (http-method-safe? m) \"yes\" \"no\") \"\\n\"\n"
        "                      \"Idempotent: \" (if (http-method-idempotent? m) \"yes\" \"no\") \"\\n\"\n"
        "                      \"Path:       \" (http-request-path req) \"\\n\"\n"
        "                      \"Query:      \" (http-request-query req) \"\\n\"\n"
        "                      \"Version:    \" (http-request-version req) \"\\n\"\n"
        "                      \"Remote:     \" (http-request-remote req) \"\\n\"\n"
        "                      \"Headers:\\n\" (format-headers (http-request-headers req))\n"
        "                      \"Body:\\n\" (http-request-body req) \"\\n\")))\n"
        "          (http-response-with-body base body)))))\n"
        "\n"
        "(define server\n"
        "  (make-web-server\n"
        "    `((hostname . \"%s\")\n"
        "      (port . %lld)\n"
        "      (thread-count . %lld)\n"
        "      (queue-cap . 256)\n"
        "      (handler . ,echo-handler))))\n"
        "(web-server-start! server)\n"
        "(web-server-port server)\n",
        host,
        (long long)port,
        (long long)threads);

    SummaSchemeValue port_val = summa_make_scheme_unspecified();
    SummaSchemeError err      = summa_scheme_eval_cstr(env, prog_src, &port_val);
    if (err.had) {
        fprintf(stderr, "HTTP echo server failed: %s\n", err.message ? err.message : "unknown error");
        summa_scheme_value_free(&port_val);
        summa_scheme_environment_release(env);
        summa_scheme_collect_cycles();
        summa_http_scheme_shutdown_all();
        return 1;
    }

    int64_t bound = (port_val.type == SummaSchemeIntegerType) ? port_val.value.integer.value : port;
    summa_scheme_value_free(&port_val);

    printf("Summa HTTP Echo Server listening on http://%s:%lld (threads=%lld)\n",
           host,
           (long long)bound,
           (long long)threads);
    printf("Try:\n");
    printf("  curl -i \"http://%s:%lld/hello?name=summa\"\n", host, (long long)bound);
    printf("  curl -i -X POST -H \"X-Custom: test\" -d \"ping from curl\" \"http://%s:%lld/echo\"\n",
           host,
           (long long)bound);
    printf("  curl -i -X QUERY -H \"Content-Type: text/plain\" -d \"select * from items\" "
           "\"http://%s:%lld/search?limit=10\"\n",
           host,
           (long long)bound);
    fflush(stdout);

    while (!HTTP_EX_STOP) {
        sleep(1);
    }

    printf("\nShutting down...\n");
    fflush(stdout);
    SummaSchemeValue sv = summa_make_scheme_unspecified();
    summa_scheme_eval_cstr(env, "(begin (web-server-stop! server) (web-server-destroy! server))", &sv);
    summa_scheme_value_free(&sv);
    summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
    summa_http_scheme_shutdown_all();
    return 0;
}
