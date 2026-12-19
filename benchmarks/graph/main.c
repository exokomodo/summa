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
#define SUMMA_GRAPH_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/graph/graph.h>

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

    const size_t n = 64u;
    SummaGraph   g;
    summa_graph_init(&g, true);
    for (size_t i = 0u; i < n; ++i) {
        (void)summa_graph_add_node(&g, nullptr, 0u, nullptr);
    }
    for (size_t i = 0u; i + 1u < n; ++i) {
        (void)summa_graph_add_edge(&g, i, i + 1u, 1.0);
        if (i + 3u < n) {
            (void)summa_graph_add_edge(&g, i, i + 3u, 2.5);
        }
    }

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaGraphPathResult p = {0};
        if (summa_graph_dijkstra(&g, 0u, n - 1u, &p) == SUMMA_GRAPH_OK) {
            sink += p.len;
            summa_graph_path_result_free(&p);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "graph-dijkstra", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaGraphSccResult scc = {0};
        if (summa_graph_tarjan_scc(&g, &scc) == SUMMA_GRAPH_OK) {
            sink += scc.comp_count;
            summa_graph_scc_result_free(&scc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "graph-tarjan-scc", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaGraphMstResult mst = {0};
        if (summa_graph_kruskal_mst(&g, &mst) == SUMMA_GRAPH_OK) {
            sink += mst.edge_count;
            summa_graph_mst_result_free(&mst);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "graph-kruskal-mst", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_graph_free(&g);
    (void)sink;
    return 0;
}
