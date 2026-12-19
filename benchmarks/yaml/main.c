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
#define SUMMA_YAML_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/yaml/yaml.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 1000;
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

    static const char BLOCK_DOC[] = "app: summa\n"
                                    "version: 2\n"
                                    "debug: false\n"
                                    "server:\n"
                                    "  host: 127.0.0.1\n"
                                    "  ports:\n"
                                    "    - 8080\n"
                                    "    - 8443\n"
                                    "    - 9090\n"
                                    "tags: [c23, zero-dep, yaml]\n";

    static const char FLOW_DOC[] = "{app: summa, version: 2, debug: false, server: {host: 127.0.0.1, ports: [8080, "
                                   "8443, 9090]}, tags: [c23, zero-dep, yaml]}\n";

    size_t         blen = strlen(BLOCK_DOC);
    size_t         flen = strlen(FLOW_DOC);
    SummaYamlValue base = summa_yaml_null();
    (void)summa_yaml_parse(BLOCK_DOC, blen, nullptr, &base, nullptr);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaYamlValue v = summa_yaml_null();
        if (summa_yaml_parse(BLOCK_DOC, blen, nullptr, &v, nullptr) == SUMMA_YAML_OK) {
            sink += v.as.map.len;
            summa_yaml_value_free(&v);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "yaml-parse-block", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaYamlValue v = summa_yaml_null();
        if (summa_yaml_parse(FLOW_DOC, flen, nullptr, &v, nullptr) == SUMMA_YAML_OK) {
            sink += v.as.map.len;
            summa_yaml_value_free(&v);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "yaml-parse-flow", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaYamlBuffer buf = {0};
        if (summa_yaml_emit(&base, nullptr, &buf) == SUMMA_YAML_OK) {
            sink += buf.len;
            summa_yaml_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "yaml-emit-block", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaYamlEmitOptions fopts = summa_yaml_emit_options_default();
    fopts.flow_style           = true;
    sw                         = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaYamlBuffer buf = {0};
        if (summa_yaml_emit(&base, &fopts, &buf) == SUMMA_YAML_OK) {
            sink += buf.len;
            summa_yaml_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "yaml-emit-flow", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_yaml_value_free(&base);
    (void)sink;
    return 0;
}
