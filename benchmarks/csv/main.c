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
#define SUMMA_CSV_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/csv/csv.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static bool count_row_cb([[maybe_unused]] size_t row_index, const SummaCsvRow* row, void* ctx) {
    volatile size_t* acc = (volatile size_t*)ctx;
    *acc += row->count;
    return true;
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

    const char* plain     = "id,first,last,email,score\n"
                            "1,Ada,Lovelace,ada@example.org,99.5\n"
                            "2,Grace,Hopper,grace@example.org,98.7\n"
                            "3,Alan,Turing,alan@example.org,97.2\n"
                            "4,Barbara,Liskov,barbara@example.org,96.8\n"
                            "5,Leslie,Lamport,leslie@example.org,96.1\n";
    size_t      plain_len = strlen(plain);

    const char* quoted     = "\"id\",\"notes\",\"meta\"\r\n"
                             "\"1\",\"Alpha, \"\"beta\"\", gamma\",\"multi\nline\r\ntext\"\r\n"
                             "\"2\",\"Delta, epsilon\",\"quoted \"\"val\"\"\"\r\n";
    size_t      quoted_len = strlen(quoted);

    volatile size_t sink = 0u;
    SummaCsvDoc     doc  = {0};

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_csv_parse(plain, plain_len, nullptr, &doc, nullptr) == SUMMA_CSV_OK)
            sink += doc.row_count;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "csv-parse-dom", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_csv_parse_stream(plain, plain_len, nullptr, count_row_cb, (void*)&sink, nullptr) != SUMMA_CSV_OK)
            break;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "csv-parse-stream", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        if (summa_csv_parse(quoted, quoted_len, nullptr, &doc, nullptr) == SUMMA_CSV_OK)
            sink += doc.row_count;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "csv-parse-quoted", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)summa_csv_parse(plain, plain_len, nullptr, &doc, nullptr);
    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t flen = 0u;
        char*  out  = summa_csv_format_doc(&doc, nullptr, &flen);
        sink += flen;
        free(out);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "csv-write", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_csv_doc_free(&doc);
    (void)sink;
    return 0;
}
