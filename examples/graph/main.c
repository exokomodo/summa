#define SUMMA_GRAPH_IMPLEMENTATION
#include <summa/graph/graph.h>

#include <stdio.h>

int main(void) {
    SummaGraph g;
    summa_graph_init(&g, true);
    size_t a = 0, b = 0, c = 0, d = 0;
    (void)summa_graph_add_node(&g, "a", 1u, &a);
    (void)summa_graph_add_node(&g, "b", 1u, &b);
    (void)summa_graph_add_node(&g, "c", 1u, &c);
    (void)summa_graph_add_node(&g, "d", 1u, &d);
    (void)summa_graph_add_edge(&g, a, b, 2.0);
    (void)summa_graph_add_edge(&g, a, c, 5.0);
    (void)summa_graph_add_edge(&g, b, c, 1.0);
    (void)summa_graph_add_edge(&g, c, d, 3.0);

    SummaGraphPathResult path = {0};
    if (summa_graph_dijkstra(&g, a, d, &path) == SUMMA_GRAPH_OK && path.found) {
        printf("shortest path cost=%.1f:", path.cost);
        for (size_t i = 0u; i < path.len; ++i) {
            printf(" %s", g.labels[path.nodes[i]]);
        }
        printf("\n");
    }
    summa_graph_path_result_free(&path);

    SummaGraphBuffer dot = {0};
    if (summa_graph_to_dot(&g, "example", &dot) == SUMMA_GRAPH_OK) {
        printf("%s", dot.data);
        summa_graph_buffer_free(&dot);
    }
    summa_graph_free(&g);
    return 0;
}
