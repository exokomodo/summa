#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_HTTP_IMPLEMENTATION
#define SUMMA_HTTP_BENCH_ITERS 50000

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/http/http.h>
#include <time.h>

static double now_sec(void) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: http_bench [--help]\nBenchmarks HTTP/1.1 request parsing and response serialization.\n");
            return 0;
        }
    }

    static const char REQ[] = "POST /api/v1/echo?trace=1 HTTP/1.1\r\n"
                              "Host: localhost:8080\r\n"
                              "Content-Type: text/plain\r\n"
                              "Content-Length: 13\r\n\r\n"
                              "hello, summa!";
    size_t            rlen  = strlen(REQ);

    double t0 = now_sec();
    for (int i = 0; i < SUMMA_HTTP_BENCH_ITERS; ++i) {
        SummaHttpRequest req;
        size_t           consumed = 0u;
        if (summa_http_parse_request(REQ, rlen, 65536u, 65536u, &req, &consumed) != SUMMA_HTTP_PARSE_OK)
            return 1;
        summa_http_request_free(&req);
    }
    double t1 = now_sec();

    SummaHttpResponse resp;
    summa_http_response_init(&resp);
    summa_http_response_set_header(&resp, "Content-Type", "text/plain; charset=utf-8");
    summa_http_response_set_body_cstr(&resp, "hello, summa!");
    double t2 = now_sec();
    for (int i = 0; i < SUMMA_HTTP_BENCH_ITERS; ++i) {
        char*  wire = nullptr;
        size_t len  = 0u;
        if (!summa_http_serialize_response(&resp, &wire, &len))
            return 1;
        free(wire);
    }
    double t3 = now_sec();
    summa_http_response_free(&resp);

    printf("parse_request     %8d iters  %8.2f ms  %10.0f req/s\n",
           SUMMA_HTTP_BENCH_ITERS,
           (t1 - t0) * 1000.0,
           (double)SUMMA_HTTP_BENCH_ITERS / (t1 - t0));
    printf("serialize_resp    %8d iters  %8.2f ms  %10.0f resp/s\n",
           SUMMA_HTTP_BENCH_ITERS,
           (t3 - t2) * 1000.0,
           (double)SUMMA_HTTP_BENCH_ITERS / (t3 - t2));
    return 0;
}
