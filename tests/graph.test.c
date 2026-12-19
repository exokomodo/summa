#define SUMMA_GRAPH_IMPLEMENTATION
#include <summa/graph/graph.h>
#include <summa/graph/graph.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_graph(SummaGraph g) {
    summa_graph_free(&g);
}
#define SCOPED_GRAPH(var, dir) \
    SUMMA_TEST_SCOPED_VALUE(SummaGraph, var, ((SummaGraph){.directed = (dir)}), destroy_graph)

static void destroy_order(SummaGraphOrder o) {
    summa_graph_order_free(&o);
}
#define SCOPED_ORDER(var) SUMMA_TEST_SCOPED_VALUE(SummaGraphOrder, var, ((SummaGraphOrder){0}), destroy_order)

static void destroy_path(SummaGraphPathResult p) {
    summa_graph_path_result_free(&p);
}
#define SCOPED_PATH(var) SUMMA_TEST_SCOPED_VALUE(SummaGraphPathResult, var, ((SummaGraphPathResult){0}), destroy_path)

static void destroy_scc(SummaGraphSccResult s) {
    summa_graph_scc_result_free(&s);
}
#define SCOPED_SCC(var) SUMMA_TEST_SCOPED_VALUE(SummaGraphSccResult, var, ((SummaGraphSccResult){0}), destroy_scc)

static void destroy_mst(SummaGraphMstResult m) {
    summa_graph_mst_result_free(&m);
}
#define SCOPED_MST(var) SUMMA_TEST_SCOPED_VALUE(SummaGraphMstResult, var, ((SummaGraphMstResult){0}), destroy_mst)

static void destroy_gbuf(SummaGraphBuffer b) {
    summa_graph_buffer_free(&b);
}
#define SCOPED_GBUF(var) SUMMA_TEST_SCOPED_VALUE(SummaGraphBuffer, var, ((SummaGraphBuffer){0}), destroy_gbuf)

static double manhattan_3x1(size_t node, size_t goal, [[maybe_unused]] void* userdata) {
    int dx = (int)node - (int)goal;
    return (double)(dx < 0 ? -dx : dx);
}

void test_graph_traversal_and_shortest_paths(void) {
    SCOPED_GRAPH(g, true) {
        size_t a = 0, b = 0, c = 0, d = 0, iso = 0;
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "a", 1u, &a) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "b", 1u, &b) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "c", 1u, &c) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "d", 1u, &d) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "iso", 3u, &iso) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, a, b, 2.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, a, c, 5.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, b, c, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, c, d, 3.0) == SUMMA_GRAPH_OK);

        SCOPED_ORDER(bfs) {
            SUMMA_TEST_ASSERT(summa_graph_bfs(&g, a, &bfs) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT_EQ_INT(4, (int)bfs.len);
            SUMMA_TEST_ASSERT(bfs.nodes[0] == a && bfs.nodes[1] == b && bfs.nodes[2] == c && bfs.nodes[3] == d);
        }
        SCOPED_ORDER(dfs) {
            SUMMA_TEST_ASSERT(summa_graph_dfs(&g, a, &dfs) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT_EQ_INT(4, (int)dfs.len);
            SUMMA_TEST_ASSERT(dfs.nodes[0] == a && dfs.nodes[1] == b && dfs.nodes[2] == c && dfs.nodes[3] == d);
        }
        SCOPED_PATH(dp) {
            SUMMA_TEST_ASSERT(summa_graph_dijkstra(&g, a, d, &dp) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT(dp.found && dp.cost == 6.0 && dp.len == 4u);
            SUMMA_TEST_ASSERT(dp.nodes[0] == a && dp.nodes[1] == b && dp.nodes[2] == c && dp.nodes[3] == d);
        }
        SCOPED_PATH(ap) {
            SUMMA_TEST_ASSERT(summa_graph_astar(&g, a, d, manhattan_3x1, nullptr, &ap) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT(ap.found && ap.cost == 6.0 && ap.len == 4u);
        }
        SCOPED_PATH(unreach) {
            SUMMA_TEST_ASSERT(summa_graph_dijkstra(&g, a, iso, &unreach) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT(!unreach.found);
        }
        SCOPED_ORDER(topo) {
            SUMMA_TEST_ASSERT(summa_graph_toposort(&g, &topo) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT_EQ_INT(5, (int)topo.len);
            SUMMA_TEST_ASSERT(topo.nodes[0] == a && topo.nodes[1] == b && topo.nodes[2] == c && topo.nodes[3] == d &&
                              topo.nodes[4] == iso);
            SUMMA_TEST_ASSERT(!summa_graph_has_cycle(&g));
        }
        SCOPED_GBUF(dot) {
            SUMMA_TEST_ASSERT(summa_graph_to_dot(&g, "demo\"1", &dot) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT(strstr(dot.data, "digraph \"demo\\\"1\" {") != nullptr);
            SUMMA_TEST_ASSERT(strstr(dot.data, "\"a\" -> \"b\" [label=\"2\"];") != nullptr);
        }
    }
}

void test_graph_bellman_ford_and_negative_cycle(void) {
    SCOPED_GRAPH(g, true) {
        size_t a = 0, b = 0, c = 0;
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "a", 1u, &a) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "b", 1u, &b) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_node(&g, "c", 1u, &c) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, a, b, 4.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, a, c, 2.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, b, c, -5.0) == SUMMA_GRAPH_OK);

        SCOPED_PATH(dp) {
            SUMMA_TEST_ASSERT(summa_graph_dijkstra(&g, a, c, &dp) == SUMMA_GRAPH_ERR_NEGATIVE_WEIGHT);
        }
        SCOPED_PATH(bf) {
            SUMMA_TEST_ASSERT(summa_graph_bellman_ford(&g, a, c, &bf) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT(bf.found && bf.cost == -1.0 && bf.len == 3u);
        }
        /* Close negative cycle c -> b (-1) -> c (-5) = -6. */
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&g, c, b, -1.0) == SUMMA_GRAPH_OK);
        SCOPED_PATH(cyc) {
            SUMMA_TEST_ASSERT(summa_graph_bellman_ford(&g, a, c, &cyc) == SUMMA_GRAPH_ERR_NEGATIVE_CYCLE);
        }
    }
}

void test_graph_scc_components_and_mst(void) {
    SCOPED_GRAPH(dg, true) {
        size_t n[5];
        for (size_t i = 0u; i < 5u; ++i) {
            SUMMA_TEST_ASSERT(summa_graph_add_node(&dg, nullptr, 0u, &n[i]) == SUMMA_GRAPH_OK);
        }
        /* SCC {0,1,2} -> {3} -> {4} */
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&dg, 0, 1, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&dg, 1, 2, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&dg, 2, 0, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&dg, 2, 3, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&dg, 3, 4, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_has_cycle(&dg));

        SCOPED_ORDER(topo) {
            SUMMA_TEST_ASSERT(summa_graph_toposort(&dg, &topo) == SUMMA_GRAPH_ERR_CYCLE);
        }
        SCOPED_SCC(scc) {
            SUMMA_TEST_ASSERT(summa_graph_tarjan_scc(&dg, &scc) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT_EQ_INT(3, (int)scc.comp_count);
            SUMMA_TEST_ASSERT(scc.comp_of[0] == scc.comp_of[1] && scc.comp_of[1] == scc.comp_of[2]);
            SUMMA_TEST_ASSERT(scc.comp_of[0] != scc.comp_of[3] && scc.comp_of[3] != scc.comp_of[4]);
        }
    }

    SCOPED_GRAPH(ug, false) {
        size_t n[5];
        for (size_t i = 0u; i < 5u; ++i) {
            SUMMA_TEST_ASSERT(summa_graph_add_node(&ug, nullptr, 0u, &n[i]) == SUMMA_GRAPH_OK);
        }
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&ug, 0, 1, 3.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&ug, 1, 2, 1.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&ug, 0, 2, 2.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_add_edge(&ug, 3, 4, 4.0) == SUMMA_GRAPH_OK);
        SUMMA_TEST_ASSERT(summa_graph_has_cycle(&ug));

        SCOPED_SCC(cc) {
            SUMMA_TEST_ASSERT(summa_graph_connected_components(&ug, &cc) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)cc.comp_count);
        }
        SCOPED_MST(mst) {
            SUMMA_TEST_ASSERT(summa_graph_kruskal_mst(&ug, &mst) == SUMMA_GRAPH_OK);
            SUMMA_TEST_ASSERT_EQ_INT(3, (int)mst.edge_count);
            SUMMA_TEST_ASSERT(mst.total_weight == 7.0); /* 1 + 2 + 4 */
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("graph", argc, argv);
    SUMMA_TEST_RUN(test_graph_traversal_and_shortest_paths);
    SUMMA_TEST_RUN(test_graph_bellman_ford_and_negative_cycle);
    SUMMA_TEST_RUN(test_graph_scc_components_and_mst);
    return summa_test_end();
}
