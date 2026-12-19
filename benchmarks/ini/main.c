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
#define SUMMA_INI_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/ini/ini.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 5000;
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

    static const char INI_SRC[] = "[app]\n"
                                  "name = summa-demo\n"
                                  "env = production\n"
                                  "workers = 8\n"
                                  "[server]\n"
                                  "host = 0.0.0.0\n"
                                  "port = 8443\n"
                                  "tls = true\n"
                                  "timeout = 3.25\n"
                                  "[db]\n"
                                  "dsn = postgres://user:pass@localhost:5432/app\n"
                                  "pool_size = 16\n";

    static const char ENV_SRC[] = "HOST=api.example.com\n"
                                  "PORT=443\n"
                                  "BASE=https://${HOST}:${PORT}\n"
                                  "ENDPOINT=${BASE}/v2/items\n"
                                  "FALLBACK=${MISSING:-default-value}\n";

    const size_t ini_len = strlen(INI_SRC);
    const size_t env_len = strlen(ENV_SRC);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaIniDoc doc = {0};
        if (summa_ini_parse(INI_SRC, ini_len, nullptr, &doc, nullptr) == SUMMA_INI_OK) {
            sink += doc.count;
            summa_ini_free(&doc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "ini-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaIniDoc base = {0};
    (void)summa_ini_parse(INI_SRC, ini_len, nullptr, &base, nullptr);
    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        const char* v = summa_ini_get(&base, "server", "host", "");
        sink += strlen(v);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "ini-lookup", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaIniDoc doc = {0};
        if (summa_ini_parse_dotenv(ENV_SRC, env_len, nullptr, nullptr, &doc, nullptr) == SUMMA_INI_OK) {
            sink += strlen(summa_ini_get(&doc, "", "ENDPOINT", ""));
            summa_ini_free(&doc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "dotenv-interp", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaIniBuffer buf = {0};
        if (summa_ini_write(&base, false, &buf) == SUMMA_INI_OK) {
            sink += buf.len;
            summa_ini_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "ini-write", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_ini_free(&base);
    (void)sink;
    return 0;
}
