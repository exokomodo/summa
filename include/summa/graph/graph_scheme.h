#ifndef SUMMA_GRAPH_SCHEME_H
#define SUMMA_GRAPH_SCHEME_H

/*
 * summa/graph/graph_scheme.h — (summa graph) R7RS Scheme bindings.
 *
 * Exposes:
 *   graph-bfs, graph-shortest-path, graph-toposort, graph-scc,
 *   graph-mst, graph-has-cycle?, graph-to-dot
 *
 * Zero external dependencies. C23.
 * Define SUMMA_GRAPH_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_GRAPH_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/graph/graph.h>

bool summa_graph_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_GRAPH_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_GRAPH_SCHEME_IMPLEMENTATION
#ifndef SUMMA_GRAPH_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_GRAPH_SCHEME_IMPLEMENTATION_ONCE

#include <string.h>

static bool summa_graph_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static void summa_graph_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static bool summa_graph_scm__build(bool                    directed,
                                   const SummaSchemeValue* nodes_v,
                                   const SummaSchemeValue* edges_v,
                                   SummaGraph*             out_g,
                                   bool*                   out_has_neg,
                                   const char**            out_err) {
    summa_graph_init(out_g, directed);
    if (out_has_neg) {
        *out_has_neg = false;
    }
    SummaSchemeValue cur = *nodes_v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* nv = &cur.value.pair->car;
        if (nv->type != SummaSchemeStringType || !nv->value.string.value) {
            summa_graph_free(out_g);
            *out_err = "node names must be strings";
            return false;
        }
        SummaString ns = nv->value.string.value;
        if (summa_graph_find_node(out_g, ns->value, ns->length) == SIZE_MAX) {
            if (summa_graph_add_node(out_g, ns->value, ns->length, nullptr) != SUMMA_GRAPH_OK) {
                summa_graph_free(out_g);
                *out_err = "out of memory";
                return false;
            }
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_graph_free(out_g);
        *out_err = "nodes must be a proper list of strings";
        return false;
    }

    cur = *edges_v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* ev = &cur.value.pair->car;
        if (ev->type != SummaSchemePairType || !ev->value.pair) {
            summa_graph_free(out_g);
            *out_err = "edge must be (from to) or (from to weight)";
            return false;
        }
        const SummaSchemeValue* fv = &ev->value.pair->car;
        SummaSchemeValue        r1 = ev->value.pair->cdr;
        if (fv->type != SummaSchemeStringType || !fv->value.string.value || r1.type != SummaSchemePairType ||
            !r1.value.pair || r1.value.pair->car.type != SummaSchemeStringType ||
            !r1.value.pair->car.value.string.value) {
            summa_graph_free(out_g);
            *out_err = "edge endpoints must be strings";
            return false;
        }
        SummaString      fs     = fv->value.string.value;
        SummaString      ts     = r1.value.pair->car.value.string.value;
        double           weight = 1.0;
        SummaSchemeValue r2     = r1.value.pair->cdr;
        if (r2.type == SummaSchemePairType && r2.value.pair) {
            const SummaSchemeValue* wv = &r2.value.pair->car;
            if (wv->type == SummaSchemeIntegerType) {
                weight = (double)wv->value.integer.value;
            } else if (wv->type == SummaSchemeFloatingType) {
                weight = wv->value.floating.value;
            } else {
                summa_graph_free(out_g);
                *out_err = "edge weight must be a number";
                return false;
            }
            if (r2.value.pair->cdr.type != SummaSchemeNullType) {
                summa_graph_free(out_g);
                *out_err = "edge must have 2 or 3 elements";
                return false;
            }
        } else if (r2.type != SummaSchemeNullType) {
            summa_graph_free(out_g);
            *out_err = "edge must be a proper list";
            return false;
        }
        size_t fid = summa_graph_find_node(out_g, fs->value, fs->length);
        size_t tid = summa_graph_find_node(out_g, ts->value, ts->length);
        if (fid == SIZE_MAX || tid == SIZE_MAX) {
            summa_graph_free(out_g);
            *out_err = "edge references unknown node";
            return false;
        }
        if (weight < 0.0 && out_has_neg) {
            *out_has_neg = true;
        }
        if (summa_graph_add_edge(out_g, fid, tid, weight) != SUMMA_GRAPH_OK) {
            summa_graph_free(out_g);
            *out_err = "out of memory";
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_graph_free(out_g);
        *out_err = "edges must be a proper list";
        return false;
    }
    return true;
}

static bool summa_graph_scm__nodes_to_list(const SummaGraph* g, const size_t* ids, size_t len, SummaSchemeValue* out) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = len; i > 0u; --i) {
        size_t           id = ids[i - 1u];
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_graph_scm__make_str(g->labels[id], g->label_lens[id], &sv)) {
            summa_scheme_value_free(&list);
            return false;
        }
        list = summa_scheme_pair_make(sv, list);
    }
    *out = list;
    return true;
}

static SummaSchemeError summa_graph_scm_bfs([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 4u || args->value[0].type != SummaSchemeBooleanType ||
        args->value[3].type != SummaSchemeStringType || !args->value[3].value.string.value) {
        return summa_make_error("graph-bfs - expects (directed? nodes edges start)");
    }
    SummaGraph  g;
    const char* emsg = nullptr;
    if (!summa_graph_scm__build(
            args->value[0].value.boolean.value, &args->value[1], &args->value[2], &g, nullptr, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaString ss    = args->value[3].value.string.value;
    size_t      start = summa_graph_find_node(&g, ss->value, ss->length);
    if (start == SIZE_MAX) {
        summa_graph_free(&g);
        return summa_make_error("graph-bfs - unknown start node");
    }
    SummaGraphOrder ord = {0};
    SummaGraphError err = summa_graph_bfs(&g, start, &ord);
    if (err != SUMMA_GRAPH_OK) {
        summa_graph_free(&g);
        return summa_make_error(summa_graph_error_str(err));
    }
    bool ok = summa_graph_scm__nodes_to_list(&g, ord.nodes, ord.len, out);
    summa_graph_order_free(&ord);
    summa_graph_free(&g);
    return ok ? summa_success() : summa_make_error("graph-bfs - out of memory");
}

static SummaSchemeError summa_graph_scm_shortest_path([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 5u || args->value[0].type != SummaSchemeBooleanType ||
        args->value[3].type != SummaSchemeStringType || !args->value[3].value.string.value ||
        args->value[4].type != SummaSchemeStringType || !args->value[4].value.string.value) {
        return summa_make_error("graph-shortest-path - expects (directed? nodes edges start goal)");
    }
    SummaGraph  g;
    bool        has_neg = false;
    const char* emsg    = nullptr;
    if (!summa_graph_scm__build(
            args->value[0].value.boolean.value, &args->value[1], &args->value[2], &g, &has_neg, &emsg)) {
        return summa_make_error(emsg);
    }
    size_t start =
        summa_graph_find_node(&g, args->value[3].value.string.value->value, args->value[3].value.string.value->length);
    size_t goal =
        summa_graph_find_node(&g, args->value[4].value.string.value->value, args->value[4].value.string.value->length);
    if (start == SIZE_MAX || goal == SIZE_MAX) {
        summa_graph_free(&g);
        return summa_make_error("graph-shortest-path - unknown start or goal node");
    }
    SummaGraphPathResult res = {0};
    SummaGraphError      err =
        has_neg ? summa_graph_bellman_ford(&g, start, goal, &res) : summa_graph_dijkstra(&g, start, goal, &res);
    if (err != SUMMA_GRAPH_OK) {
        summa_graph_path_result_free(&res);
        summa_graph_free(&g);
        return summa_make_error(summa_graph_error_str(err));
    }
    if (!res.found) {
        summa_graph_path_result_free(&res);
        summa_graph_free(&g);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeValue path = summa_make_scheme_null();
    bool             ok   = summa_graph_scm__nodes_to_list(&g, res.nodes, res.len, &path);
    double           cost = res.cost;
    summa_graph_path_result_free(&res);
    summa_graph_free(&g);
    if (!ok) {
        return summa_make_error("graph-shortest-path - out of memory");
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_graph_scm__push_kv(&alist, "path", path);
    summa_graph_scm__push_kv(&alist, "cost", summa_make_scheme_floating(cost));
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_graph_scm_toposort([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("graph-toposort - expects (nodes edges)");
    }
    SummaGraph  g;
    const char* emsg = nullptr;
    if (!summa_graph_scm__build(true, &args->value[0], &args->value[1], &g, nullptr, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaGraphOrder ord = {0};
    SummaGraphError err = summa_graph_toposort(&g, &ord);
    if (err == SUMMA_GRAPH_ERR_CYCLE) {
        summa_graph_free(&g);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (err != SUMMA_GRAPH_OK) {
        summa_graph_free(&g);
        return summa_make_error(summa_graph_error_str(err));
    }
    bool ok = summa_graph_scm__nodes_to_list(&g, ord.nodes, ord.len, out);
    summa_graph_order_free(&ord);
    summa_graph_free(&g);
    return ok ? summa_success() : summa_make_error("graph-toposort - out of memory");
}

static SummaSchemeError summa_graph_scm_scc([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("graph-scc - expects (nodes edges)");
    }
    SummaGraph  g;
    const char* emsg = nullptr;
    if (!summa_graph_scm__build(true, &args->value[0], &args->value[1], &g, nullptr, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaGraphSccResult scc = {0};
    SummaGraphError     err = summa_graph_tarjan_scc(&g, &scc);
    if (err != SUMMA_GRAPH_OK) {
        summa_graph_free(&g);
        return summa_make_error(summa_graph_error_str(err));
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t c = scc.comp_count; c > 0u; --c) {
        size_t           idx  = c - 1u;
        size_t           off  = scc.offsets[idx];
        size_t           len  = scc.offsets[idx + 1u] - off;
        SummaSchemeValue comp = summa_make_scheme_null();
        if (!summa_graph_scm__nodes_to_list(&g, scc.order + off, len, &comp)) {
            summa_scheme_value_free(&list);
            summa_graph_scc_result_free(&scc);
            summa_graph_free(&g);
            return summa_make_error("graph-scc - out of memory");
        }
        list = summa_scheme_pair_make(comp, list);
    }
    summa_graph_scc_result_free(&scc);
    summa_graph_free(&g);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_graph_scm_mst([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("graph-mst - expects (nodes edges)");
    }
    SummaGraph  g;
    const char* emsg = nullptr;
    if (!summa_graph_scm__build(false, &args->value[0], &args->value[1], &g, nullptr, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaGraphMstResult mst = {0};
    SummaGraphError     err = summa_graph_kruskal_mst(&g, &mst);
    if (err != SUMMA_GRAPH_OK) {
        summa_graph_free(&g);
        return summa_make_error(summa_graph_error_str(err));
    }
    SummaSchemeValue edges = summa_make_scheme_null();
    for (size_t i = mst.edge_count; i > 0u; --i) {
        const SummaGraphEdge* e  = &mst.edges[i - 1u];
        SummaSchemeValue      fv = summa_make_scheme_unspecified();
        SummaSchemeValue      tv = summa_make_scheme_unspecified();
        if (!summa_graph_scm__make_str(g.labels[e->from], g.label_lens[e->from], &fv) ||
            !summa_graph_scm__make_str(g.labels[e->to], g.label_lens[e->to], &tv)) {
            summa_scheme_value_free(&fv);
            summa_scheme_value_free(&tv);
            summa_scheme_value_free(&edges);
            summa_graph_mst_result_free(&mst);
            summa_graph_free(&g);
            return summa_make_error("graph-mst - out of memory");
        }
        SummaSchemeValue row = summa_scheme_pair_make(
            fv,
            summa_scheme_pair_make(
                tv, summa_scheme_pair_make(summa_make_scheme_floating(e->weight), summa_make_scheme_null())));
        edges = summa_scheme_pair_make(row, edges);
    }
    double total = mst.total_weight;
    summa_graph_mst_result_free(&mst);
    summa_graph_free(&g);
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_graph_scm__push_kv(&alist, "edges", edges);
    summa_graph_scm__push_kv(&alist, "weight", summa_make_scheme_floating(total));
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_graph_scm_has_cycle_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 3u || args->value[0].type != SummaSchemeBooleanType) {
        return summa_make_error("graph-has-cycle? - expects (directed? nodes edges)");
    }
    SummaGraph  g;
    const char* emsg = nullptr;
    if (!summa_graph_scm__build(
            args->value[0].value.boolean.value, &args->value[1], &args->value[2], &g, nullptr, &emsg)) {
        return summa_make_error(emsg);
    }
    bool cyc = summa_graph_has_cycle(&g);
    summa_graph_free(&g);
    *out = summa_make_scheme_boolean(cyc);
    return summa_success();
}

static SummaSchemeError summa_graph_scm_to_dot([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u) || args->value[0].type != SummaSchemeBooleanType) {
        return summa_make_error("graph-to-dot - expects (directed? nodes edges [name])");
    }
    const char* name = "G";
    if (args->length == 4u) {
        if (args->value[3].type != SummaSchemeStringType || !args->value[3].value.string.value) {
            return summa_make_error("graph-to-dot - name must be a string");
        }
        name = args->value[3].value.string.value->value;
    }
    SummaGraph  g;
    const char* emsg = nullptr;
    if (!summa_graph_scm__build(
            args->value[0].value.boolean.value, &args->value[1], &args->value[2], &g, nullptr, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaGraphBuffer buf = {0};
    SummaGraphError  err = summa_graph_to_dot(&g, name, &buf);
    summa_graph_free(&g);
    if (err != SUMMA_GRAPH_OK) {
        return summa_make_error(summa_graph_error_str(err));
    }
    bool ok = summa_graph_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_graph_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("graph-to-dot - out of memory");
}

bool summa_graph_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"graph-bfs", summa_graph_scm_bfs},
        {"graph-shortest-path", summa_graph_scm_shortest_path},
        {"graph-toposort", summa_graph_scm_toposort},
        {"graph-scc", summa_graph_scm_scc},
        {"graph-mst", summa_graph_scm_mst},
        {"graph-has-cycle?", summa_graph_scm_has_cycle_p},
        {"graph-to-dot", summa_graph_scm_to_dot},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_GRAPH_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_GRAPH_SCHEME_IMPLEMENTATION */
