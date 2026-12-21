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
#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_HASH_MAP_IMPLEMENTATION
#define SUMMA_RHEMA_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/rhema/rhema.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--nodes N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int nodes = 100;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--nodes") == 0 && i + 1 < argc) {
            nodes = atoi(argv[++i]);
            if (nodes <= 0) {
                fprintf(stderr, "error: --nodes must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    SummaRhema* r = summa_rhema_make();
    if (!r) {
        fprintf(stderr, "error: out of memory\n");
        return 1;
    }

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < nodes; ++i) {
        char fact[64];
        snprintf(fact, sizeof(fact), "(edge %d %d)", i, i + 1);
        (void)summa_rhema_assert_cstr(r, fact, nullptr);
    }
    printf("%-20s %6d nodes  %10.2f ms\n", "assert-chain", nodes, summa_stopwatch_elapsed_ms(&sw));

    (void)summa_rhema_add_rule_cstr(r, "((path ?x ?y) (edge ?x ?y))");
    (void)summa_rhema_add_rule_cstr(r, "((path ?x ?z) (path ?x ?y) (edge ?y ?z))");
    static const char* const CASES[][2] = {
        {"transitive-closure", "(path ?x ?y)"}, /* pays for evaluation */
        {"cached-scan", "(path 0 ?y)"},
        {"cached-lookup", "(path 0 1)"},
    };
    for (size_t i = 0u; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
        SummaDron facts            = summa_dron_make_nil();
        sw                         = summa_stopwatch_start();
        const SummaRhemaStatus st  = summa_rhema_query_cstr(r, CASES[i][1], &facts);
        const double           ms  = summa_stopwatch_elapsed_ms(&sw);
        const size_t           len = st == SUMMA_RHEMA_OK ? facts.as.list.len : 0u;
        printf("%-20s %6d nodes  %10.2f ms  %zu facts\n", CASES[i][0], nodes, ms, len);
        summa_dron_free(&facts);
    }
    summa_rhema_free(r);
    return 0;
}
