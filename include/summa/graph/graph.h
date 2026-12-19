#ifndef SUMMA_GRAPH_H
#define SUMMA_GRAPH_H

/*
 * summa/graph/graph.h — Directed & undirected graph algorithms: BFS, DFS,
 * Dijkstra, A*, Bellman-Ford, deterministic Kahn toposort, cycle detection,
 * iterative Tarjan SCC, connected components, Kruskal MST, and Graphviz DOT.
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_GRAPH_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_GRAPH_OK = 0,
    SUMMA_GRAPH_ERR_INVALID_ARG,
    SUMMA_GRAPH_ERR_OOM,
    SUMMA_GRAPH_ERR_OUT_OF_RANGE,
    SUMMA_GRAPH_ERR_CYCLE,
    SUMMA_GRAPH_ERR_NEGATIVE_WEIGHT,
    SUMMA_GRAPH_ERR_NEGATIVE_CYCLE,
} SummaGraphError;

typedef struct {
    size_t from;
    size_t to;
    double weight;
} SummaGraphEdge;

typedef struct {
    size_t to;
    double weight;
} SummaGraphAdjEdge;

typedef struct {
    SummaGraphAdjEdge* items;
    size_t             count;
    size_t             cap;
} SummaGraphAdjList;

typedef struct {
    bool               directed;
    size_t             node_count;
    size_t             node_cap;
    char**             labels;
    size_t*            label_lens;
    SummaGraphAdjList* adj;
    SummaGraphEdge*    edges;
    size_t             edge_count;
    size_t             edge_cap;
} SummaGraph;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaGraphBuffer;

typedef struct {
    size_t* nodes;
    size_t  len;
} SummaGraphOrder;

typedef struct {
    bool    found;
    double  cost;
    size_t* nodes;
    size_t  len;
} SummaGraphPathResult;

typedef struct {
    size_t* comp_of;
    size_t  comp_count;
    size_t* order;
    size_t* offsets;
    size_t  node_count;
} SummaGraphSccResult;

typedef struct {
    SummaGraphEdge* edges;
    size_t          edge_count;
    double          total_weight;
} SummaGraphMstResult;

typedef double (*SummaGraphHeuristicFn)(size_t node, size_t goal, void* userdata);

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_graph_error_str(SummaGraphError err);

void summa_graph_buffer_free(SummaGraphBuffer* buf);
void summa_graph_order_free(SummaGraphOrder* ord);
void summa_graph_path_result_free(SummaGraphPathResult* res);
void summa_graph_scc_result_free(SummaGraphSccResult* res);
void summa_graph_mst_result_free(SummaGraphMstResult* res);

void            summa_graph_init(SummaGraph* g, bool directed);
void            summa_graph_free(SummaGraph* g);
SummaGraphError summa_graph_add_node(SummaGraph* g, const char* label, size_t label_len, size_t* out_id);
size_t          summa_graph_find_node(const SummaGraph* g, const char* label, size_t label_len);
SummaGraphError summa_graph_add_edge(SummaGraph* g, size_t from, size_t to, double weight);

SummaGraphError summa_graph_bfs(const SummaGraph* g, size_t start, SummaGraphOrder* out);
SummaGraphError summa_graph_dfs(const SummaGraph* g, size_t start, SummaGraphOrder* out);

SummaGraphError summa_graph_dijkstra(const SummaGraph* g, size_t start, size_t goal, SummaGraphPathResult* out);
SummaGraphError summa_graph_astar(const SummaGraph*     g,
                                  size_t                start,
                                  size_t                goal,
                                  SummaGraphHeuristicFn heuristic,
                                  void*                 userdata,
                                  SummaGraphPathResult* out);
SummaGraphError summa_graph_bellman_ford(const SummaGraph* g, size_t start, size_t goal, SummaGraphPathResult* out);

SummaGraphError summa_graph_toposort(const SummaGraph* g, SummaGraphOrder* out);
bool            summa_graph_has_cycle(const SummaGraph* g);

SummaGraphError summa_graph_tarjan_scc(const SummaGraph* g, SummaGraphSccResult* out);
SummaGraphError summa_graph_connected_components(const SummaGraph* g, SummaGraphSccResult* out);
SummaGraphError summa_graph_kruskal_mst(const SummaGraph* g, SummaGraphMstResult* out);

SummaGraphError summa_graph_to_dot(const SummaGraph* g, const char* name, SummaGraphBuffer* out);

#endif /* SUMMA_GRAPH_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_GRAPH_IMPLEMENTATION
#ifndef SUMMA_GRAPH_IMPLEMENTATION_ONCE
#define SUMMA_GRAPH_IMPLEMENTATION_ONCE

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Errors & Memory Cleanup ──────────────────────────────────────────────── */

const char* summa_graph_error_str(SummaGraphError err) {
    switch (err) {
    case SUMMA_GRAPH_OK:
        return "ok";
    case SUMMA_GRAPH_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_GRAPH_ERR_OOM:
        return "out of memory";
    case SUMMA_GRAPH_ERR_OUT_OF_RANGE:
        return "node index out of range";
    case SUMMA_GRAPH_ERR_CYCLE:
        return "graph contains a cycle";
    case SUMMA_GRAPH_ERR_NEGATIVE_WEIGHT:
        return "negative edge weight not allowed";
    case SUMMA_GRAPH_ERR_NEGATIVE_CYCLE:
        return "reachable negative-weight cycle detected";
    }
    return "unknown error";
}

void summa_graph_buffer_free(SummaGraphBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaGraphBuffer){0};
}

void summa_graph_order_free(SummaGraphOrder* ord) {
    if (!ord) {
        return;
    }
    free(ord->nodes);
    *ord = (SummaGraphOrder){0};
}

void summa_graph_path_result_free(SummaGraphPathResult* res) {
    if (!res) {
        return;
    }
    free(res->nodes);
    *res = (SummaGraphPathResult){0};
}

void summa_graph_scc_result_free(SummaGraphSccResult* res) {
    if (!res) {
        return;
    }
    free(res->comp_of);
    free(res->order);
    free(res->offsets);
    *res = (SummaGraphSccResult){0};
}

void summa_graph_mst_result_free(SummaGraphMstResult* res) {
    if (!res) {
        return;
    }
    free(res->edges);
    *res = (SummaGraphMstResult){0};
}

static char* summa_graph__dup_n(const char* s, size_t n) {
    char* p = (char*)malloc(n + 1u);
    if (!p) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(p, s, n);
    }
    p[n] = '\0';
    return p;
}

static bool summa_graph__buf_reserve(SummaGraphBuffer* b, size_t extra) {
    if (extra > SIZE_MAX - b->len - 1u) {
        return false;
    }
    size_t need = b->len + extra + 1u;
    if (need <= b->cap) {
        return true;
    }
    size_t ncap = b->cap ? b->cap : 64u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    char* p = (char*)realloc(b->data, ncap);
    if (!p) {
        return false;
    }
    b->data = p;
    b->cap  = ncap;
    return true;
}

static bool summa_graph__buf_append(SummaGraphBuffer* b, const char* s, size_t n) {
    if (!summa_graph__buf_reserve(b, n)) {
        return false;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_graph__buf_append_cstr(SummaGraphBuffer* b, const char* s) {
    return summa_graph__buf_append(b, s, strlen(s));
}

static bool summa_graph__buf_append_ch(SummaGraphBuffer* b, char c) {
    return summa_graph__buf_append(b, &c, 1u);
}

/* ── Graph Construction ───────────────────────────────────────────────────── */

void summa_graph_init(SummaGraph* g, bool directed) {
    if (!g) {
        return;
    }
    *g = (SummaGraph){.directed = directed};
}

void summa_graph_free(SummaGraph* g) {
    if (!g) {
        return;
    }
    for (size_t i = 0u; i < g->node_count; ++i) {
        free(g->labels[i]);
        free(g->adj[i].items);
    }
    free(g->labels);
    free(g->label_lens);
    free(g->adj);
    free(g->edges);
    *g = (SummaGraph){0};
}

SummaGraphError summa_graph_add_node(SummaGraph* g, const char* label, size_t label_len, size_t* out_id) {
    if (!g || (!label && label_len > 0u)) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    if (g->node_count == g->node_cap) {
        size_t             ncap = g->node_cap ? g->node_cap * 2u : 8u;
        char**             nl   = (char**)realloc(g->labels, ncap * sizeof(char*));
        size_t*            nll  = (size_t*)realloc(g->label_lens, ncap * sizeof(size_t));
        SummaGraphAdjList* na   = (SummaGraphAdjList*)realloc(g->adj, ncap * sizeof(SummaGraphAdjList));
        if (nl) {
            g->labels = nl;
        }
        if (nll) {
            g->label_lens = nll;
        }
        if (na) {
            g->adj = na;
        }
        if (!nl || !nll || !na) {
            return SUMMA_GRAPH_ERR_OOM;
        }
        g->node_cap = ncap;
    }
    char* copy = (label_len > 0u) ? summa_graph__dup_n(label, label_len) : nullptr;
    if (label_len > 0u && !copy) {
        return SUMMA_GRAPH_ERR_OOM;
    }
    size_t id         = g->node_count++;
    g->labels[id]     = copy;
    g->label_lens[id] = label_len;
    g->adj[id]        = (SummaGraphAdjList){0};
    if (out_id) {
        *out_id = id;
    }
    return SUMMA_GRAPH_OK;
}

size_t summa_graph_find_node(const SummaGraph* g, const char* label, size_t label_len) {
    if (!g || (!label && label_len > 0u)) {
        return SIZE_MAX;
    }
    for (size_t i = 0u; i < g->node_count; ++i) {
        if (g->label_lens[i] == label_len && (label_len == 0u || memcmp(g->labels[i], label, label_len) == 0)) {
            return i;
        }
    }
    return SIZE_MAX;
}

static bool summa_graph__adj_push(SummaGraphAdjList* list, size_t to, double weight) {
    if (list->count == list->cap) {
        size_t             ncap = list->cap ? list->cap * 2u : 4u;
        SummaGraphAdjEdge* arr  = (SummaGraphAdjEdge*)realloc(list->items, ncap * sizeof(SummaGraphAdjEdge));
        if (!arr) {
            return false;
        }
        list->items = arr;
        list->cap   = ncap;
    }
    list->items[list->count++] = (SummaGraphAdjEdge){.to = to, .weight = weight};
    return true;
}

SummaGraphError summa_graph_add_edge(SummaGraph* g, size_t from, size_t to, double weight) {
    if (!g) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    if (from >= g->node_count || to >= g->node_count) {
        return SUMMA_GRAPH_ERR_OUT_OF_RANGE;
    }
    if (g->edge_count == g->edge_cap) {
        size_t          ncap = g->edge_cap ? g->edge_cap * 2u : 8u;
        SummaGraphEdge* arr  = (SummaGraphEdge*)realloc(g->edges, ncap * sizeof(SummaGraphEdge));
        if (!arr) {
            return SUMMA_GRAPH_ERR_OOM;
        }
        g->edges    = arr;
        g->edge_cap = ncap;
    }
    if (!summa_graph__adj_push(&g->adj[from], to, weight)) {
        return SUMMA_GRAPH_ERR_OOM;
    }
    if (!g->directed && from != to) {
        if (!summa_graph__adj_push(&g->adj[to], from, weight)) {
            g->adj[from].count--;
            return SUMMA_GRAPH_ERR_OOM;
        }
    }
    g->edges[g->edge_count++] = (SummaGraphEdge){.from = from, .to = to, .weight = weight};
    return SUMMA_GRAPH_OK;
}

/* ── Binary Min-Heap & Union-Find Helpers ─────────────────────────────────── */

typedef struct {
    size_t node;
    double key;
} SummaGraphHeapItem;

typedef struct {
    SummaGraphHeapItem* data;
    size_t              len;
    size_t              cap;
} SummaGraphHeap;

static bool summa_graph__heap_less(SummaGraphHeapItem a, SummaGraphHeapItem b) {
    if (a.key != b.key) {
        return a.key < b.key;
    }
    return a.node < b.node;
}

static bool summa_graph__heap_push(SummaGraphHeap* h, size_t node, double key) {
    if (h->len == h->cap) {
        size_t              ncap = h->cap ? h->cap * 2u : 16u;
        SummaGraphHeapItem* arr  = (SummaGraphHeapItem*)realloc(h->data, ncap * sizeof(SummaGraphHeapItem));
        if (!arr) {
            return false;
        }
        h->data = arr;
        h->cap  = ncap;
    }
    size_t i   = h->len++;
    h->data[i] = (SummaGraphHeapItem){.node = node, .key = key};
    while (i > 0u) {
        size_t p = (i - 1u) / 2u;
        if (!summa_graph__heap_less(h->data[i], h->data[p])) {
            break;
        }
        SummaGraphHeapItem tmp = h->data[i];
        h->data[i]             = h->data[p];
        h->data[p]             = tmp;
        i                      = p;
    }
    return true;
}

static SummaGraphHeapItem summa_graph__heap_pop(SummaGraphHeap* h) {
    SummaGraphHeapItem top = h->data[0];
    h->len--;
    if (h->len > 0u) {
        h->data[0] = h->data[h->len];
        size_t i   = 0u;
        for (;;) {
            size_t l = i * 2u + 1u;
            size_t r = i * 2u + 2u;
            size_t m = i;
            if (l < h->len && summa_graph__heap_less(h->data[l], h->data[m])) {
                m = l;
            }
            if (r < h->len && summa_graph__heap_less(h->data[r], h->data[m])) {
                m = r;
            }
            if (m == i) {
                break;
            }
            SummaGraphHeapItem tmp = h->data[i];
            h->data[i]             = h->data[m];
            h->data[m]             = tmp;
            i                      = m;
        }
    }
    return top;
}

static size_t summa_graph__uf_find(size_t* parent, size_t x) {
    size_t root = x;
    while (parent[root] != root) {
        root = parent[root];
    }
    while (parent[x] != root) {
        size_t next = parent[x];
        parent[x]   = root;
        x           = next;
    }
    return root;
}

static bool summa_graph__uf_union(size_t* parent, size_t* rank, size_t a, size_t b) {
    size_t ra = summa_graph__uf_find(parent, a);
    size_t rb = summa_graph__uf_find(parent, b);
    if (ra == rb) {
        return false;
    }
    if (rank[ra] < rank[rb]) {
        parent[ra] = rb;
    } else if (rank[ra] > rank[rb]) {
        parent[rb] = ra;
    } else {
        parent[rb] = ra;
        rank[ra]++;
    }
    return true;
}

/* ── BFS & Iterative DFS ──────────────────────────────────────────────────── */

SummaGraphError summa_graph_bfs(const SummaGraph* g, size_t start, SummaGraphOrder* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out = (SummaGraphOrder){0};
    if (start >= g->node_count) {
        return SUMMA_GRAPH_ERR_OUT_OF_RANGE;
    }
    bool*   vis   = (bool*)calloc(g->node_count, sizeof(bool));
    size_t* queue = (size_t*)malloc(g->node_count * sizeof(size_t));
    if (!vis || !queue) {
        free(vis);
        free(queue);
        return SUMMA_GRAPH_ERR_OOM;
    }
    size_t head   = 0u;
    size_t tail   = 0u;
    vis[start]    = true;
    queue[tail++] = start;
    while (head < tail) {
        size_t u = queue[head++];
        for (size_t i = 0u; i < g->adj[u].count; ++i) {
            size_t v = g->adj[u].items[i].to;
            if (!vis[v]) {
                vis[v]        = true;
                queue[tail++] = v;
            }
        }
    }
    free(vis);
    out->nodes = queue;
    out->len   = tail;
    return SUMMA_GRAPH_OK;
}

SummaGraphError summa_graph_dfs(const SummaGraph* g, size_t start, SummaGraphOrder* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out = (SummaGraphOrder){0};
    if (start >= g->node_count) {
        return SUMMA_GRAPH_ERR_OUT_OF_RANGE;
    }
    bool*   vis   = (bool*)calloc(g->node_count, sizeof(bool));
    size_t* order = (size_t*)malloc(g->node_count * sizeof(size_t));
    size_t* stk   = (size_t*)malloc(g->node_count * sizeof(size_t));
    size_t  scap  = g->node_count;
    if (!vis || !order || !stk) {
        free(vis);
        free(order);
        free(stk);
        return SUMMA_GRAPH_ERR_OOM;
    }
    size_t slen = 0u;
    size_t olen = 0u;
    stk[slen++] = start;
    while (slen > 0u) {
        size_t u = stk[--slen];
        if (vis[u]) {
            continue;
        }
        vis[u]        = true;
        order[olen++] = u;
        for (size_t i = g->adj[u].count; i > 0u; --i) {
            size_t v = g->adj[u].items[i - 1u].to;
            if (!vis[v]) {
                if (slen == scap) {
                    size_t  ncap = scap * 2u;
                    size_t* tmp  = (size_t*)realloc(stk, ncap * sizeof(size_t));
                    if (!tmp) {
                        free(vis);
                        free(order);
                        free(stk);
                        return SUMMA_GRAPH_ERR_OOM;
                    }
                    stk  = tmp;
                    scap = ncap;
                }
                stk[slen++] = v;
            }
        }
    }
    free(vis);
    free(stk);
    out->nodes = order;
    out->len   = olen;
    return SUMMA_GRAPH_OK;
}

/* ── Shortest Paths: Dijkstra, A*, Bellman-Ford ───────────────────────────── */

static SummaGraphError summa_graph__reconstruct_path(
    size_t n, size_t start, size_t goal, const size_t* prev, double cost, SummaGraphPathResult* out) {
    size_t* rev = (size_t*)malloc(n * sizeof(size_t));
    if (!rev) {
        return SUMMA_GRAPH_ERR_OOM;
    }
    size_t len = 0u;
    size_t cur = goal;
    while (len < n) {
        rev[len++] = cur;
        if (cur == start) {
            break;
        }
        cur = prev[cur];
    }
    if (cur != start) {
        free(rev);
        return SUMMA_GRAPH_ERR_NEGATIVE_CYCLE;
    }
    size_t* path = (size_t*)malloc(len * sizeof(size_t));
    if (!path) {
        free(rev);
        return SUMMA_GRAPH_ERR_OOM;
    }
    for (size_t i = 0u; i < len; ++i) {
        path[i] = rev[len - 1u - i];
    }
    free(rev);
    out->found = true;
    out->cost  = cost;
    out->nodes = path;
    out->len   = len;
    return SUMMA_GRAPH_OK;
}

SummaGraphError summa_graph_astar(const SummaGraph*     g,
                                  size_t                start,
                                  size_t                goal,
                                  SummaGraphHeuristicFn heuristic,
                                  void*                 userdata,
                                  SummaGraphPathResult* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out = (SummaGraphPathResult){0};
    if (start >= g->node_count || goal >= g->node_count) {
        return SUMMA_GRAPH_ERR_OUT_OF_RANGE;
    }
    for (size_t i = 0u; i < g->edge_count; ++i) {
        if (!(g->edges[i].weight >= 0.0)) {
            return SUMMA_GRAPH_ERR_NEGATIVE_WEIGHT;
        }
    }
    size_t  n       = g->node_count;
    double* dist    = (double*)malloc(n * sizeof(double));
    bool*   reached = (bool*)calloc(n, sizeof(bool));
    bool*   settled = (bool*)calloc(n, sizeof(bool));
    size_t* prev    = (size_t*)malloc(n * sizeof(size_t));
    if (!dist || !reached || !settled || !prev) {
        free(dist);
        free(reached);
        free(settled);
        free(prev);
        return SUMMA_GRAPH_ERR_OOM;
    }
    for (size_t i = 0u; i < n; ++i) {
        dist[i] = DBL_MAX;
        prev[i] = SIZE_MAX;
    }

    SummaGraphHeap heap = {0};
    dist[start]         = 0.0;
    reached[start]      = true;
    double h0           = heuristic ? heuristic(start, goal, userdata) : 0.0;
    if (!summa_graph__heap_push(&heap, start, h0)) {
        free(dist);
        free(reached);
        free(settled);
        free(prev);
        return SUMMA_GRAPH_ERR_OOM;
    }

    SummaGraphError err = SUMMA_GRAPH_OK;
    while (heap.len > 0u) {
        SummaGraphHeapItem cur = summa_graph__heap_pop(&heap);
        size_t             u   = cur.node;
        if (settled[u]) {
            continue;
        }
        settled[u] = true;
        if (u == goal) {
            err = summa_graph__reconstruct_path(n, start, goal, prev, dist[goal], out);
            break;
        }
        for (size_t i = 0u; i < g->adj[u].count; ++i) {
            size_t v  = g->adj[u].items[i].to;
            double nd = dist[u] + g->adj[u].items[i].weight;
            if (!reached[v] || nd < dist[v]) {
                reached[v] = true;
                dist[v]    = nd;
                prev[v]    = u;
                double hv  = heuristic ? heuristic(v, goal, userdata) : 0.0;
                if (!summa_graph__heap_push(&heap, v, nd + hv)) {
                    err = SUMMA_GRAPH_ERR_OOM;
                    goto done;
                }
            }
        }
    }

done:
    free(heap.data);
    free(dist);
    free(reached);
    free(settled);
    free(prev);
    return err;
}

SummaGraphError summa_graph_dijkstra(const SummaGraph* g, size_t start, size_t goal, SummaGraphPathResult* out) {
    return summa_graph_astar(g, start, goal, nullptr, nullptr, out);
}

SummaGraphError summa_graph_bellman_ford(const SummaGraph* g, size_t start, size_t goal, SummaGraphPathResult* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out = (SummaGraphPathResult){0};
    if (start >= g->node_count || goal >= g->node_count) {
        return SUMMA_GRAPH_ERR_OUT_OF_RANGE;
    }
    size_t  n       = g->node_count;
    double* dist    = (double*)malloc(n * sizeof(double));
    bool*   reached = (bool*)calloc(n, sizeof(bool));
    size_t* prev    = (size_t*)malloc(n * sizeof(size_t));
    if (!dist || !reached || !prev) {
        free(dist);
        free(reached);
        free(prev);
        return SUMMA_GRAPH_ERR_OOM;
    }
    for (size_t i = 0u; i < n; ++i) {
        dist[i] = DBL_MAX;
        prev[i] = SIZE_MAX;
    }
    dist[start]    = 0.0;
    reached[start] = true;

    for (size_t iter = 0u; iter + 1u < n; ++iter) {
        bool changed = false;
        for (size_t u = 0u; u < n; ++u) {
            if (!reached[u]) {
                continue;
            }
            for (size_t j = 0u; j < g->adj[u].count; ++j) {
                size_t v  = g->adj[u].items[j].to;
                double nd = dist[u] + g->adj[u].items[j].weight;
                if (!reached[v] || nd < dist[v]) {
                    reached[v] = true;
                    dist[v]    = nd;
                    prev[v]    = u;
                    changed    = true;
                }
            }
        }
        if (!changed) {
            break;
        }
    }

    SummaGraphError err = SUMMA_GRAPH_OK;
    for (size_t u = 0u; u < n; ++u) {
        if (!reached[u]) {
            continue;
        }
        for (size_t j = 0u; j < g->adj[u].count; ++j) {
            size_t v = g->adj[u].items[j].to;
            if (!reached[v] || dist[u] + g->adj[u].items[j].weight < dist[v]) {
                err = SUMMA_GRAPH_ERR_NEGATIVE_CYCLE;
                goto done;
            }
        }
    }

    if (reached[goal]) {
        err = summa_graph__reconstruct_path(n, start, goal, prev, dist[goal], out);
    }

done:
    free(dist);
    free(reached);
    free(prev);
    return err;
}

/* ── Toposort & Cycle Detection ───────────────────────────────────────────── */

SummaGraphError summa_graph_toposort(const SummaGraph* g, SummaGraphOrder* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out = (SummaGraphOrder){0};
    if (!g->directed) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    size_t n = g->node_count;
    if (n == 0u) {
        return SUMMA_GRAPH_OK;
    }
    size_t* indeg = (size_t*)calloc(n, sizeof(size_t));
    size_t* order = (size_t*)malloc(n * sizeof(size_t));
    if (!indeg || !order) {
        free(indeg);
        free(order);
        return SUMMA_GRAPH_ERR_OOM;
    }
    for (size_t u = 0u; u < n; ++u) {
        for (size_t j = 0u; j < g->adj[u].count; ++j) {
            indeg[g->adj[u].items[j].to]++;
        }
    }
    SummaGraphHeap heap = {0};
    for (size_t u = 0u; u < n; ++u) {
        if (indeg[u] == 0u && !summa_graph__heap_push(&heap, u, (double)u)) {
            free(heap.data);
            free(indeg);
            free(order);
            return SUMMA_GRAPH_ERR_OOM;
        }
    }
    size_t placed = 0u;
    while (heap.len > 0u) {
        size_t u        = summa_graph__heap_pop(&heap).node;
        order[placed++] = u;
        for (size_t j = 0u; j < g->adj[u].count; ++j) {
            size_t v = g->adj[u].items[j].to;
            if (--indeg[v] == 0u && !summa_graph__heap_push(&heap, v, (double)v)) {
                free(heap.data);
                free(indeg);
                free(order);
                return SUMMA_GRAPH_ERR_OOM;
            }
        }
    }
    free(heap.data);
    free(indeg);
    if (placed != n) {
        free(order);
        return SUMMA_GRAPH_ERR_CYCLE;
    }
    out->nodes = order;
    out->len   = placed;
    return SUMMA_GRAPH_OK;
}

bool summa_graph_has_cycle(const SummaGraph* g) {
    if (!g || g->node_count == 0u) {
        return false;
    }
    if (g->directed) {
        SummaGraphOrder ord = {0};
        SummaGraphError err = summa_graph_toposort(g, &ord);
        summa_graph_order_free(&ord);
        return err == SUMMA_GRAPH_ERR_CYCLE;
    }
    size_t* parent = (size_t*)malloc(g->node_count * sizeof(size_t));
    size_t* rank   = (size_t*)calloc(g->node_count, sizeof(size_t));
    if (!parent || !rank) {
        free(parent);
        free(rank);
        return false;
    }
    for (size_t i = 0u; i < g->node_count; ++i) {
        parent[i] = i;
    }
    bool cycle = false;
    for (size_t i = 0u; i < g->edge_count; ++i) {
        if (g->edges[i].from == g->edges[i].to ||
            !summa_graph__uf_union(parent, rank, g->edges[i].from, g->edges[i].to)) {
            cycle = true;
            break;
        }
    }
    free(parent);
    free(rank);
    return cycle;
}

/* ── Tarjan SCC & Connected Components (CSR Layout) ───────────────────────── */

static SummaGraphError summa_graph__build_csr(size_t n, size_t comp_count, size_t* comp_of, SummaGraphSccResult* out) {
    size_t* offsets = (size_t*)calloc(comp_count + 1u, sizeof(size_t));
    size_t* cursor  = (size_t*)malloc((comp_count ? comp_count : 1u) * sizeof(size_t));
    size_t* order   = (size_t*)malloc((n ? n : 1u) * sizeof(size_t));
    if (!offsets || !cursor || !order) {
        free(offsets);
        free(cursor);
        free(order);
        free(comp_of);
        return SUMMA_GRAPH_ERR_OOM;
    }
    for (size_t i = 0u; i < n; ++i) {
        offsets[comp_of[i] + 1u]++;
    }
    for (size_t c = 0u; c < comp_count; ++c) {
        offsets[c + 1u] += offsets[c];
        cursor[c] = offsets[c];
    }
    for (size_t i = 0u; i < n; ++i) {
        size_t c           = comp_of[i];
        order[cursor[c]++] = i;
    }
    free(cursor);
    out->comp_of    = comp_of;
    out->comp_count = comp_count;
    out->order      = order;
    out->offsets    = offsets;
    out->node_count = n;
    return SUMMA_GRAPH_OK;
}

typedef struct {
    size_t u;
    size_t edge_idx;
} SummaGraphTarjanFrame;

SummaGraphError summa_graph_tarjan_scc(const SummaGraph* g, SummaGraphSccResult* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out     = (SummaGraphSccResult){0};
    size_t n = g->node_count;
    if (n == 0u) {
        out->offsets = (size_t*)calloc(1u, sizeof(size_t));
        return out->offsets ? SUMMA_GRAPH_OK : SUMMA_GRAPH_ERR_OOM;
    }

    size_t*                index   = (size_t*)calloc(n, sizeof(size_t));
    size_t*                low     = (size_t*)calloc(n, sizeof(size_t));
    bool*                  vis     = (bool*)calloc(n, sizeof(bool));
    bool*                  on_stk  = (bool*)calloc(n, sizeof(bool));
    size_t*                tstk    = (size_t*)malloc(n * sizeof(size_t));
    size_t*                comp_of = (size_t*)calloc(n, sizeof(size_t));
    SummaGraphTarjanFrame* frames  = (SummaGraphTarjanFrame*)malloc(n * sizeof(SummaGraphTarjanFrame));
    if (!index || !low || !vis || !on_stk || !tstk || !comp_of || !frames) {
        free(index);
        free(low);
        free(vis);
        free(on_stk);
        free(tstk);
        free(comp_of);
        free(frames);
        return SUMMA_GRAPH_ERR_OOM;
    }

    size_t next_idx   = 0u;
    size_t tlen       = 0u;
    size_t comp_count = 0u;

    for (size_t s = 0u; s < n; ++s) {
        if (vis[s]) {
            continue;
        }
        size_t flen    = 0u;
        vis[s]         = true;
        index[s]       = next_idx;
        low[s]         = next_idx++;
        on_stk[s]      = true;
        tstk[tlen++]   = s;
        frames[flen++] = (SummaGraphTarjanFrame){.u = s, .edge_idx = 0u};

        while (flen > 0u) {
            SummaGraphTarjanFrame* f = &frames[flen - 1u];
            size_t                 u = f->u;
            if (f->edge_idx < g->adj[u].count) {
                size_t w = g->adj[u].items[f->edge_idx++].to;
                if (!vis[w]) {
                    vis[w]         = true;
                    index[w]       = next_idx;
                    low[w]         = next_idx++;
                    on_stk[w]      = true;
                    tstk[tlen++]   = w;
                    frames[flen++] = (SummaGraphTarjanFrame){.u = w, .edge_idx = 0u};
                } else if (on_stk[w] && index[w] < low[u]) {
                    low[u] = index[w];
                }
            } else {
                --flen;
                if (flen > 0u) {
                    size_t parent = frames[flen - 1u].u;
                    if (low[u] < low[parent]) {
                        low[parent] = low[u];
                    }
                }
                if (low[u] == index[u]) {
                    for (;;) {
                        size_t x   = tstk[--tlen];
                        on_stk[x]  = false;
                        comp_of[x] = comp_count;
                        if (x == u) {
                            break;
                        }
                    }
                    comp_count++;
                }
            }
        }
    }

    free(index);
    free(low);
    free(vis);
    free(on_stk);
    free(tstk);
    free(frames);
    return summa_graph__build_csr(n, comp_count, comp_of, out);
}

SummaGraphError summa_graph_connected_components(const SummaGraph* g, SummaGraphSccResult* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out     = (SummaGraphSccResult){0};
    size_t n = g->node_count;
    if (n == 0u) {
        out->offsets = (size_t*)calloc(1u, sizeof(size_t));
        return out->offsets ? SUMMA_GRAPH_OK : SUMMA_GRAPH_ERR_OOM;
    }
    size_t* parent  = (size_t*)malloc(n * sizeof(size_t));
    size_t* rank    = (size_t*)calloc(n, sizeof(size_t));
    size_t* root_id = (size_t*)malloc(n * sizeof(size_t));
    size_t* comp_of = (size_t*)malloc(n * sizeof(size_t));
    if (!parent || !rank || !root_id || !comp_of) {
        free(parent);
        free(rank);
        free(root_id);
        free(comp_of);
        return SUMMA_GRAPH_ERR_OOM;
    }
    for (size_t i = 0u; i < n; ++i) {
        parent[i]  = i;
        root_id[i] = SIZE_MAX;
    }
    for (size_t i = 0u; i < g->edge_count; ++i) {
        (void)summa_graph__uf_union(parent, rank, g->edges[i].from, g->edges[i].to);
    }
    size_t comp_count = 0u;
    for (size_t i = 0u; i < n; ++i) {
        size_t r = summa_graph__uf_find(parent, i);
        if (root_id[r] == SIZE_MAX) {
            root_id[r] = comp_count++;
        }
        comp_of[i] = root_id[r];
    }
    free(parent);
    free(rank);
    free(root_id);
    return summa_graph__build_csr(n, comp_count, comp_of, out);
}

/* ── Kruskal MST ──────────────────────────────────────────────────────────── */

static int summa_graph__edge_cmp(const void* a, const void* b) {
    const SummaGraphEdge* ea = (const SummaGraphEdge*)a;
    const SummaGraphEdge* eb = (const SummaGraphEdge*)b;
    if (ea->weight != eb->weight) {
        return (ea->weight < eb->weight) ? -1 : 1;
    }
    if (ea->from != eb->from) {
        return (ea->from < eb->from) ? -1 : 1;
    }
    if (ea->to != eb->to) {
        return (ea->to < eb->to) ? -1 : 1;
    }
    return 0;
}

SummaGraphError summa_graph_kruskal_mst(const SummaGraph* g, SummaGraphMstResult* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out = (SummaGraphMstResult){0};
    if (g->node_count == 0u || g->edge_count == 0u) {
        return SUMMA_GRAPH_OK;
    }
    SummaGraphEdge* sorted = (SummaGraphEdge*)malloc(g->edge_count * sizeof(SummaGraphEdge));
    size_t*         parent = (size_t*)malloc(g->node_count * sizeof(size_t));
    size_t*         rank   = (size_t*)calloc(g->node_count, sizeof(size_t));
    SummaGraphEdge* picked = (SummaGraphEdge*)malloc(g->node_count * sizeof(SummaGraphEdge));
    if (!sorted || !parent || !rank || !picked) {
        free(sorted);
        free(parent);
        free(rank);
        free(picked);
        return SUMMA_GRAPH_ERR_OOM;
    }
    memcpy(sorted, g->edges, g->edge_count * sizeof(SummaGraphEdge));
    qsort(sorted, g->edge_count, sizeof(SummaGraphEdge), summa_graph__edge_cmp);
    for (size_t i = 0u; i < g->node_count; ++i) {
        parent[i] = i;
    }
    size_t count = 0u;
    double total = 0.0;
    for (size_t i = 0u; i < g->edge_count; ++i) {
        if (summa_graph__uf_union(parent, rank, sorted[i].from, sorted[i].to)) {
            picked[count++] = sorted[i];
            total += sorted[i].weight;
            if (count + 1u == g->node_count) {
                break;
            }
        }
    }
    free(sorted);
    free(parent);
    free(rank);
    out->edges        = picked;
    out->edge_count   = count;
    out->total_weight = total;
    return SUMMA_GRAPH_OK;
}

/* ── Graphviz DOT Exporter ────────────────────────────────────────────────── */

static bool summa_graph__append_dot_escaped(SummaGraphBuffer* out, const char* s, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        switch (s[i]) {
        case '\\':
            if (!summa_graph__buf_append_cstr(out, "\\\\")) {
                return false;
            }
            break;
        case '"':
            if (!summa_graph__buf_append_cstr(out, "\\\"")) {
                return false;
            }
            break;
        case '\n':
            if (!summa_graph__buf_append_cstr(out, "\\n")) {
                return false;
            }
            break;
        case '\r':
            if (!summa_graph__buf_append_cstr(out, "\\r")) {
                return false;
            }
            break;
        case '\t':
            if (!summa_graph__buf_append_cstr(out, "\\t")) {
                return false;
            }
            break;
        default:
            if (!summa_graph__buf_append_ch(out, s[i])) {
                return false;
            }
            break;
        }
    }
    return true;
}

SummaGraphError summa_graph_to_dot(const SummaGraph* g, const char* name, SummaGraphBuffer* out) {
    if (!g || !out) {
        return SUMMA_GRAPH_ERR_INVALID_ARG;
    }
    *out              = (SummaGraphBuffer){0};
    const char* gn    = (name && name[0]) ? name : "G";
    const char* kind  = g->directed ? "digraph \"" : "graph \"";
    const char* arrow = g->directed ? "\" -> \"" : "\" -- \"";

    if (!summa_graph__buf_append_cstr(out, kind) || !summa_graph__append_dot_escaped(out, gn, strlen(gn)) ||
        !summa_graph__buf_append_cstr(out, "\" {\n")) {
        summa_graph_buffer_free(out);
        return SUMMA_GRAPH_ERR_OOM;
    }

    for (size_t i = 0u; i < g->node_count; ++i) {
        char        idbuf[64];
        int         n   = snprintf(idbuf, sizeof(idbuf), "n%zu", i);
        const char* lbl = (g->label_lens[i] > 0u) ? g->labels[i] : idbuf;
        size_t      ll  = (g->label_lens[i] > 0u) ? g->label_lens[i] : (size_t)n;
        if (n <= 0 || !summa_graph__buf_append_cstr(out, "  \"") || !summa_graph__append_dot_escaped(out, lbl, ll) ||
            !summa_graph__buf_append_cstr(out, "\";\n")) {
            summa_graph_buffer_free(out);
            return SUMMA_GRAPH_ERR_OOM;
        }
    }

    for (size_t i = 0u; i < g->edge_count; ++i) {
        char        fb[64];
        char        tb[64];
        char        wb[64];
        int         fn   = snprintf(fb, sizeof(fb), "n%zu", g->edges[i].from);
        int         tn   = snprintf(tb, sizeof(tb), "n%zu", g->edges[i].to);
        int         wn   = snprintf(wb, sizeof(wb), "%.15g", g->edges[i].weight);
        const char* flbl = (g->label_lens[g->edges[i].from] > 0u) ? g->labels[g->edges[i].from] : fb;
        size_t      fll  = (g->label_lens[g->edges[i].from] > 0u) ? g->label_lens[g->edges[i].from] : (size_t)fn;
        const char* tlbl = (g->label_lens[g->edges[i].to] > 0u) ? g->labels[g->edges[i].to] : tb;
        size_t      tll  = (g->label_lens[g->edges[i].to] > 0u) ? g->label_lens[g->edges[i].to] : (size_t)tn;
        if (fn <= 0 || tn <= 0 || wn <= 0 || !summa_graph__buf_append_cstr(out, "  \"") ||
            !summa_graph__append_dot_escaped(out, flbl, fll) || !summa_graph__buf_append_cstr(out, arrow) ||
            !summa_graph__append_dot_escaped(out, tlbl, tll) || !summa_graph__buf_append_cstr(out, "\" [label=\"") ||
            !summa_graph__buf_append(out, wb, (size_t)wn) || !summa_graph__buf_append_cstr(out, "\"];\n")) {
            summa_graph_buffer_free(out);
            return SUMMA_GRAPH_ERR_OOM;
        }
    }

    if (!summa_graph__buf_append_cstr(out, "}\n")) {
        summa_graph_buffer_free(out);
        return SUMMA_GRAPH_ERR_OOM;
    }
    return SUMMA_GRAPH_OK;
}

#endif /* SUMMA_GRAPH_IMPLEMENTATION_ONCE */
#endif /* SUMMA_GRAPH_IMPLEMENTATION */
