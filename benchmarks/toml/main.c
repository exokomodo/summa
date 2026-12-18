#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_TOML_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/toml/toml.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 3000;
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

    const char* doc  = "title = \"summa-service\"\n"
                       "workers = 8\n"
                       "rate = 0.995\n"
                       "started = 2026-12-18T08:00:00Z\n"
                       "[server]\n"
                       "host = \"0.0.0.0\"\n"
                       "ports = [8080, 8443]\n"
                       "[[upstreams]]\n"
                       "name = \"api\"\n"
                       "weight = 10\n"
                       "[[upstreams]]\n"
                       "name = \"static\"\n"
                       "weight = 5\n";
    size_t      dlen = strlen(doc);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTomlResult r = summa_toml_parse(doc, dlen);
        if (r.ok) {
            sink += summa_toml_table_len(&r.value);
            summa_toml_free(&r.value);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "toml-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaTomlResult base = summa_toml_parse(doc, dlen);
    sw                   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTomlStringResult s = summa_toml_stringify(&base.value);
        if (s.ok) {
            sink += s.len;
            summa_toml_free_string(&s);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "toml-stringify", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        const SummaTomlValue* v = summa_toml_path_get(&base.value, "server.host");
        if (v && v->type == SUMMA_TOML_STRING) {
            sink += v->as.string.len;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "toml-path-get", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_toml_free(&base.value);
    (void)sink;
    return 0;
}
