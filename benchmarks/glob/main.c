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
#define SUMMA_GLOB_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/glob/glob.h>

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

    static const char PAT[]  = "include/summa/**/*.{h,c}";
    static const char PATH[] = "include/summa/glob/glob_scheme.h";
    static const char GI[]   = "# ignore\n*.o\n*.log\n!keep.log\nbuild/\nbazel-*/\n";

    SummaGlob* compiled = nullptr;
    (void)summa_glob_compile(PAT, strlen(PAT), SUMMA_GLOB_DEFAULT, &compiled);

    SummaGitignore gi;
    summa_gitignore_init(&gi);
    (void)summa_gitignore_parse(&gi, GI, strlen(GI));

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        sink += summa_glob_match_compiled(compiled, PATH, strlen(PATH)) ? 1u : 0u;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "glob-match-comp", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaGlobList list = {0};
        if (summa_glob_expand("src/{a,b,c}/{1..4}.{c,h}", 24u, 0u, &list) == SUMMA_GLOB_OK) {
            sink += list.count;
            summa_glob_list_free(&list);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "glob-expand", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        sink += summa_gitignore_is_ignored(&gi, "build/out/app.log", 17u, false) ? 1u : 0u;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "gitignore-check", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_gitignore_free(&gi);
    summa_glob_free(compiled);
    (void)sink;
    return 0;
}
