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
#define SUMMA_CIDR_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/cidr/cidr.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 10000;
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

    static const char V6_STR[] = "2001:0DB8:0000:0000:0001:0000:0000:0001";
    SummaIpAddr       v6;
    (void)summa_ip_parse_cstr(V6_STR, &v6);

    SummaCidr          table[8];
    static const char* ROUTES[8] = {
        "0.0.0.0/0",
        "10.0.0.0/8",
        "10.0.0.0/25",
        "10.0.0.128/25",
        "10.0.1.0/24",
        "172.16.0.0/12",
        "192.168.0.0/16",
        "10.0.1.42/32",
    };
    for (size_t i = 0u; i < 8u; ++i) {
        (void)summa_cidr_parse_cstr(ROUTES[i], true, &table[i]);
    }
    SummaIpAddr probe;
    (void)summa_ip_parse_cstr("10.0.1.42", &probe);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaIpAddr a;
        if (summa_ip_parse(V6_STR, sizeof(V6_STR) - 1u, &a) == SUMMA_CIDR_OK) {
            sink += a.bytes[15];
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "ip-parse-v6", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        char   buf[64];
        size_t len = 0u;
        if (summa_ip_format(&v6, buf, sizeof(buf), &len) == SUMMA_CIDR_OK) {
            sink += len;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "ip-format-rfc5952", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaCidrList list;
        if (summa_cidr_coalesce(table, 8u, &list) == SUMMA_CIDR_OK) {
            sink += list.count;
            summa_cidr_list_free(&list);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "cidr-coalesce", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t idx = 0u;
        if (summa_cidr_longest_match(table, 8u, &probe, &idx)) {
            sink += idx;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "cidr-longest-match", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
