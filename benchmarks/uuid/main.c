#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_UUID_IMPLEMENTATION
#include <summa/uuid/uuid.h>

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

    volatile uint64_t sink = 0u;
    SummaUuid         u    = {0};
    SummaUlid         ul   = {0};
    char              ubuf[SUMMA_UUID_STR_BUF_SIZE];
    char              lbuf[SUMMA_ULID_STR_BUF_SIZE];

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_uuid_v4(&u);
        sink += u.bytes[15];
    }
    printf("%-16s %8d iters  %8.2f ms\n", "uuid-v4", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_uuid_v5(SUMMA_UUID_NS_DNS, "www.example.com", 15u, &u);
        sink += u.bytes[0];
    }
    printf("%-16s %8d iters  %8.2f ms\n", "uuid-v5", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_uuid_v7(&u);
        sink += u.bytes[7];
    }
    printf("%-16s %8d iters  %8.2f ms\n", "uuid-v7", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        sink += summa_uuid_format(u, ubuf, sizeof(ubuf));
    printf("%-16s %8d iters  %8.2f ms\n", "uuid-format", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_uuid_parse(ubuf, SUMMA_UUID_STR_LEN, &u);
        sink += u.bytes[0];
    }
    printf("%-16s %8d iters  %8.2f ms\n", "uuid-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_ulid_new(&ul);
        sink += ul.bytes[15];
    }
    printf("%-16s %8d iters  %8.2f ms\n", "ulid-new", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        sink += summa_ulid_format(ul, lbuf, sizeof(lbuf));
    printf("%-16s %8d iters  %8.2f ms\n", "ulid-format", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_ulid_parse(lbuf, SUMMA_ULID_STR_LEN, &ul);
        sink += ul.bytes[0];
    }
    printf("%-16s %8d iters  %8.2f ms\n", "ulid-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
