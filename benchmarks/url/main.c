#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_URL_IMPLEMENTATION
#include <summa/time/time.h>
#include <summa/url/url.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 100000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    volatile uint64_t sink   = 0u;
    const char*       sample = "https://alice:pw@api.example.com:8443/v1/a/./b/../items?filter=active&sort=desc#top";
    size_t            sample_len = strlen(sample);

    SummaUrl       parsed = {0};
    SummaStopwatch sw     = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_url_parse(sample, sample_len, &parsed))
            sink += parsed.port;
    }
    printf("%-16s %8d iters  %8.2f ms\n", "url-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t flen = 0u;
        char*  s    = summa_url_format(&parsed, &flen);
        sink += flen;
        free(s);
    }
    printf("%-16s %8d iters  %8.2f ms\n", "url-format", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaUrl base = {0}, rel = {0}, res = {0};
    (void)summa_url_parse_cstr("http://a/b/c/d;p?q", &base);
    (void)summa_url_parse_cstr("../../g;x=1/../y?k=2#h", &rel);
    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_url_resolve(&base, &rel, &res))
            sink += strlen(res.path);
    }
    printf("%-16s %8d iters  %8.2f ms\n", "url-resolve", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaUrl copy = {0};
        if (summa_url_clone(&parsed, &copy) && summa_url_normalize(&copy))
            sink += strlen(copy.path);
        summa_url_free(&copy);
    }
    printf("%-16s %8d iters  %8.2f ms\n", "url-normalize", iterations, summa_stopwatch_elapsed_ms(&sw));

    const char*   qstr = "page=3&tag=c23&tag=url&search=hello+world%21";
    size_t        qlen = strlen(qstr);
    SummaUrlQuery q    = {0};
    sw                 = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_url_query_parse(qstr, qlen, &q))
            sink += q.count;
    }
    printf("%-16s %8d iters  %8.2f ms\n", "query-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t elen = 0u;
        char*  enc  = summa_url_query_encode(&q, &elen);
        sink += elen;
        free(enc);
    }
    printf("%-16s %8d iters  %8.2f ms\n", "query-encode", iterations, summa_stopwatch_elapsed_ms(&sw));

    const char* raw  = "hello world /foo?bar=1&baz=2";
    size_t      rlen = strlen(raw);
    sw               = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t elen = 0u;
        char*  enc  = summa_url_percent_encode(raw, rlen, SUMMA_URL_ENCODE_COMPONENT, &elen);
        sink += elen;
        free(enc);
    }
    printf("%-16s %8d iters  %8.2f ms\n", "percent-encode", iterations, summa_stopwatch_elapsed_ms(&sw));

    const char* enc_s = "hello%20world%20%2Ffoo%3Fbar%3D1%26baz%3D2";
    size_t      enc_l = strlen(enc_s);
    sw                = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        char*  dec  = nullptr;
        size_t dlen = 0u;
        if (summa_url_percent_decode(enc_s, enc_l, false, &dec, &dlen))
            sink += dlen;
        free(dec);
    }
    printf("%-16s %8d iters  %8.2f ms\n", "percent-decode", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_url_query_free(&q);
    summa_url_free(&parsed);
    summa_url_free(&base);
    summa_url_free(&rel);
    summa_url_free(&res);
    (void)sink;
    return 0;
}
