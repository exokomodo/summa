#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_CLI_IMPLEMENTATION
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_UTF8_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION
#define SUMMA_HTTP_JSON_IMPLEMENTATION
#define SUMMA_HTTP_FORM_IMPLEMENTATION
#define SUMMA_HTTP_SSE_IMPLEMENTATION
#define SUMMA_HTTP_WS_IMPLEMENTATION
#define SUMMA_HTTP_CLIENT_IMPLEMENTATION

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/cli/cli.h>
#include <summa/http/http_client.h>
#include <time.h>

static double now_sec(void) {
    struct timespec ts = {0};
#ifdef CLOCK_MONOTONIC
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void bench_handler(
    const SummaHttpRequest* req, SummaHttpResponse* resp, uint32_t worker_id, void* worker_tls, void* userdata) {
    (void)worker_id;
    (void)worker_tls;
    (void)userdata;

    if (req->method_kind == SUMMA_HTTP_METHOD_QUERY) {
        SummaJsonResult     jr = {0};
        SummaHttpJsonStatus st = summa_http_request_parse_json(req, nullptr, &jr);
        if (st == SUMMA_HTTP_JSON_OK) {
            resp->status = 200;
            summa_http_response_set_json(resp, &jr.value);
            summa_json_free(&jr.value);
        } else {
            summa_http_response_set_json_error(
                resp, summa_http_json_status_http_code(st, req), summa_http_json_status_message(st));
        }
        return;
    }

    resp->status = 200;
    summa_http_response_set_header(resp, "Content-Type", "text/plain");
    summa_http_response_set_body(resp, "ok", 2u);
}

int main(int argc, char** argv) {
    int64_t requests = 500;
    int64_t threads  = 4;

    const SummaCliOptDef opts[] = {
        {
            .short_name    = 'n',
            .long_name     = "requests",
            .value_name    = "N",
            .help          = "Number of requests per benchmark case",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 500},
            .out_i64       = &requests,
        },
        {
            .short_name    = 't',
            .long_name     = "threads",
            .value_name    = "N",
            .help          = "Worker thread count for threaded client benchmark",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 4},
            .out_i64       = &threads,
        },
    };

    const SummaCliApp app = {
        .name         = "http_client_bench",
        .version      = "1.0.0",
        .summary      = "Loopback throughput & latency benchmark for summa/http/http_client.h",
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

    if (requests <= 0 || requests > 1000000) {
        fprintf(stderr, "invalid requests: %lld\n", (long long)requests);
        return 2;
    }
    if (threads <= 0 || threads > 128) {
        fprintf(stderr, "invalid threads: %lld\n", (long long)threads);
        return 2;
    }

    SummaHttpServerConfig scfg = summa_http_server_config_default();
    scfg.host                  = "127.0.0.1";
    scfg.port                  = 0u;
    scfg.thread_count          = (uint32_t)(threads < 4 ? 4 : threads);
    scfg.queue_capacity        = (size_t)requests + 64u;
    if (scfg.queue_capacity < 256u)
        scfg.queue_capacity = 256u;
    scfg.backlog = 512;
    scfg.handler = bench_handler;

    SummaHttpServer* srv = summa_http_server_create(&scfg);
    if (!srv || !summa_http_server_start(srv)) {
        fprintf(stderr, "failed to start loopback HTTP server\n");
        summa_http_server_destroy(srv);
        return 1;
    }

    uint16_t port = summa_http_server_port(srv);
    char     get_url[128];
    char     query_url[128];
    snprintf(get_url, sizeof(get_url), "http://127.0.0.1:%u/ping", (unsigned)port);
    snprintf(query_url, sizeof(query_url), "http://127.0.0.1:%u/query", (unsigned)port);

    /* Case 1: One-shot blocking client (sequential summa_http_client_get) */
    double t0 = now_sec();
    for (int64_t i = 0; i < requests; ++i) {
        SummaHttpClientResponse resp;
        summa_http_client_response_init(&resp);
        (void)summa_http_client_get(get_url, nullptr, 0u, &resp);
        summa_http_client_response_free(&resp);
    }
    double t1         = now_sec();
    double dt_oneshot = t1 - t0;
    if (dt_oneshot <= 0.0)
        dt_oneshot = 1e-9;

    /* Case 2: Threaded SummaHttpClient (summa_http_client_submit + wait_all) */
    SummaHttpClientConfig ccfg = summa_http_client_config_default();
    ccfg.thread_count          = (uint32_t)threads;
    SummaHttpClient* client    = summa_http_client_create(&ccfg);
    if (!client) {
        fprintf(stderr, "failed to create threaded HTTP client\n");
        summa_http_server_stop(srv);
        summa_http_server_destroy(srv);
        return 1;
    }

    SummaHttpClientRequest treq = summa_http_client_request_default();
    treq.method                 = "GET";
    treq.url                    = get_url;

    double t2 = now_sec();
    for (int64_t i = 0; i < requests; ++i) {
        SummaHttpClientRequestHandle* h = summa_http_client_submit(client, &treq, nullptr, nullptr);
        if (h)
            summa_http_client_handle_destroy(h);
    }
    summa_http_client_wait_all(client);
    double t3          = now_sec();
    double dt_threaded = t3 - t2;
    if (dt_threaded <= 0.0)
        dt_threaded = 1e-9;

    summa_http_client_destroy(client);

    /* Case 3: HTTP QUERY JSON roundtrip (summa_http_client_query_json) */
    SummaJsonValue query_obj = summa_json_object();
    summa_json_object_set(&query_obj, "table", summa_json_string("items"));
    summa_json_object_set(&query_obj, "limit", summa_json_number(25.0));
    summa_json_object_set(&query_obj, "active", summa_json_bool(true));

    double t4 = now_sec();
    for (int64_t i = 0; i < requests; ++i) {
        SummaHttpClientResponse resp;
        summa_http_client_response_init(&resp);
        if (summa_http_client_query_json(query_url, &query_obj, nullptr, 0u, &resp) == SUMMA_HTTP_CLIENT_OK) {
            SummaJsonResult parsed_resp = {0};
            if (summa_http_client_response_parse_json(&resp, nullptr, &parsed_resp) == SUMMA_HTTP_CLIENT_OK)
                summa_json_free(&parsed_resp.value);
        }
        summa_http_client_response_free(&resp);
    }
    double t5       = now_sec();
    double dt_query = t5 - t4;
    if (dt_query <= 0.0)
        dt_query = 1e-9;

    summa_json_free(&query_obj);
    summa_http_server_stop(srv);
    summa_http_server_destroy(srv);

    double oneshot_rps  = (double)requests / dt_oneshot;
    double oneshot_us   = (dt_oneshot * 1e6) / (double)requests;
    double threaded_rps = (double)requests / dt_threaded;
    double speedup      = dt_oneshot / dt_threaded;
    double query_rps    = (double)requests / dt_query;

    printf("oneshot_get      %6lld reqs  %8.2f ms  %10.1f req/s  %8.1f us/req\n",
           (long long)requests,
           dt_oneshot * 1000.0,
           oneshot_rps,
           oneshot_us);
    printf("threaded_submit  %6lld reqs  %8.2f ms  %10.1f req/s  %6.2fx speedup (threads=%lld)\n",
           (long long)requests,
           dt_threaded * 1000.0,
           threaded_rps,
           speedup,
           (long long)threads);
    printf("query_json       %6lld reqs  %8.2f ms  %10.1f req/s\n", (long long)requests, dt_query * 1000.0, query_rps);
    return 0;
}
