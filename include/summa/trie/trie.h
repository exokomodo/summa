#ifndef SUMMA_TRIE_H
#define SUMMA_TRIE_H

/*
 * summa/trie/trie.h — compressed radix/Patricia trie & Aho-Corasick DFA matcher.
 *
 * Includes:
 *   - SummaRadixTrie: binary-safe path-compressed radix/Patricia trie with
 *     edge splitting, coalescing delete, lexicographical traversal, prefix
 *     search, longest-prefix match, and C-string wrappers.
 *   - SummaAhoCorasick: compiled 256-entry DFA multi-pattern string matcher
 *     with dictionary suffix links for linear-time overlapping/nested matches.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_TRIE_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaTrieStatus {
    SUMMA_TRIE_OK = 0,
    SUMMA_TRIE_ERR_INVALID_ARG,
    SUMMA_TRIE_ERR_NOT_COMPILED,
    SUMMA_TRIE_ERR_ALREADY_COMPILED,
    SUMMA_TRIE_ERR_OUT_OF_MEMORY,
} SummaTrieStatus;

typedef struct SummaRadixNode SummaRadixNode;

typedef struct SummaRadixTrie {
    SummaRadixNode* root;
    size_t          count;
    size_t          node_count;
} SummaRadixTrie;

typedef bool (*SummaRadixVisitFn)(const uint8_t* key, size_t key_len, uint64_t value, void* userdata);

typedef struct SummaAcNode SummaAcNode;
typedef struct SummaAcOut  SummaAcOut;

typedef struct SummaAcMatch {
    uint32_t pattern_id;
    size_t   start;
    size_t   end;
} SummaAcMatch;

typedef bool (*SummaAcMatchFn)(const SummaAcMatch* match, void* userdata);

typedef struct SummaAhoCorasick {
    SummaAcNode* nodes;
    size_t       node_count;
    size_t       node_cap;
    SummaAcOut*  outputs;
    size_t       output_count;
    size_t       output_cap;
    size_t*      pattern_lens;
    size_t       pattern_count;
    size_t       pattern_cap;
    bool         compiled;
} SummaAhoCorasick;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_trie_status_str(SummaTrieStatus status);

/* Compressed Radix / Patricia Trie */
void   summa_radix_init(SummaRadixTrie* t);
void   summa_radix_free(SummaRadixTrie* t);
size_t summa_radix_count(const SummaRadixTrie* t);
size_t summa_radix_node_count(const SummaRadixTrie* t);
SummaTrieStatus
summa_radix_put(SummaRadixTrie* t, const uint8_t* key, size_t key_len, uint64_t value, bool* out_replaced);
bool summa_radix_get(const SummaRadixTrie* t, const uint8_t* key, size_t key_len, uint64_t* out_value);
bool summa_radix_delete(SummaRadixTrie* t, const uint8_t* key, size_t key_len, uint64_t* out_value);
bool summa_radix_longest_prefix(
    const SummaRadixTrie* t, const uint8_t* input, size_t input_len, size_t* out_prefix_len, uint64_t* out_value);
SummaTrieStatus summa_radix_each(const SummaRadixTrie* t, SummaRadixVisitFn fn, void* userdata);
SummaTrieStatus summa_radix_prefix_search(
    const SummaRadixTrie* t, const uint8_t* prefix, size_t prefix_len, SummaRadixVisitFn fn, void* userdata);

SummaTrieStatus summa_radix_put_cstr(SummaRadixTrie* t, const char* key, uint64_t value, bool* out_replaced);
bool            summa_radix_get_cstr(const SummaRadixTrie* t, const char* key, uint64_t* out_value);
bool            summa_radix_delete_cstr(SummaRadixTrie* t, const char* key, uint64_t* out_value);
bool            summa_radix_longest_prefix_cstr(const SummaRadixTrie* t,
                                                const char*           input,
                                                size_t*               out_prefix_len,
                                                uint64_t*             out_value);
SummaTrieStatus
summa_radix_prefix_search_cstr(const SummaRadixTrie* t, const char* prefix, SummaRadixVisitFn fn, void* userdata);

/* Aho-Corasick Multi-Pattern DFA */
void   summa_ac_init(SummaAhoCorasick* ac);
void   summa_ac_free(SummaAhoCorasick* ac);
size_t summa_ac_pattern_count(const SummaAhoCorasick* ac);
size_t summa_ac_state_count(const SummaAhoCorasick* ac);
SummaTrieStatus
summa_ac_add_pattern(SummaAhoCorasick* ac, const uint8_t* pattern, size_t len, uint32_t* out_pattern_id);
SummaTrieStatus summa_ac_add_pattern_cstr(SummaAhoCorasick* ac, const char* pattern, uint32_t* out_pattern_id);
SummaTrieStatus summa_ac_compile(SummaAhoCorasick* ac);
SummaTrieStatus
summa_ac_search(const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, SummaAcMatchFn fn, void* userdata);
SummaTrieStatus summa_ac_search_cstr(const SummaAhoCorasick* ac, const char* text, SummaAcMatchFn fn, void* userdata);
SummaTrieStatus summa_ac_find_first(
    const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, SummaAcMatch* out_match, bool* out_found);
SummaTrieStatus summa_ac_contains(const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, bool* out_found);
SummaTrieStatus summa_ac_count(const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, size_t* out_count);

#endif /* SUMMA_TRIE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TRIE_IMPLEMENTATION
#ifndef SUMMA_TRIE_IMPLEMENTATION_ONCE
#define SUMMA_TRIE_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Status ───────────────────────────────────────────────────────────────── */

const char* summa_trie_status_str(SummaTrieStatus status) {
    switch (status) {
    case SUMMA_TRIE_OK:
        return "ok";
    case SUMMA_TRIE_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_TRIE_ERR_NOT_COMPILED:
        return "aho-corasick automaton not compiled";
    case SUMMA_TRIE_ERR_ALREADY_COMPILED:
        return "aho-corasick automaton already compiled";
    case SUMMA_TRIE_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

/* ── Radix / Patricia Trie Internals ──────────────────────────────────────── */

struct SummaRadixNode {
    uint8_t*         label;
    size_t           label_len;
    uint64_t         value;
    bool             has_value;
    SummaRadixNode** children;
    size_t           child_count;
    size_t           child_cap;
};

static SummaRadixNode* summa_radix__node_new(const uint8_t* label, size_t label_len) {
    SummaRadixNode* node = (SummaRadixNode*)calloc(1u, sizeof(SummaRadixNode));
    if (!node) {
        return nullptr;
    }
    if (label_len > 0u) {
        node->label = (uint8_t*)malloc(label_len + 1u);
        if (!node->label) {
            free(node);
            return nullptr;
        }
        memcpy(node->label, label, label_len);
        node->label[label_len] = 0u;
        node->label_len        = label_len;
    }
    return node;
}

static void summa_radix__node_free_single(SummaRadixNode* node) {
    if (!node) {
        return;
    }
    free(node->label);
    free(node->children);
    free(node);
}

static void summa_radix__node_free_subtree(SummaRadixNode* root) {
    if (!root) {
        return;
    }
    size_t           cap   = 32u;
    size_t           top   = 0u;
    SummaRadixNode** stack = (SummaRadixNode**)malloc(cap * sizeof(SummaRadixNode*));
    if (!stack) {
        /* Fallback recursive free only under extreme OOM. */
        for (size_t i = 0u; i < root->child_count; ++i) {
            summa_radix__node_free_subtree(root->children[i]);
        }
        summa_radix__node_free_single(root);
        return;
    }
    stack[top++] = root;
    while (top > 0u) {
        SummaRadixNode* cur = stack[--top];
        for (size_t i = 0u; i < cur->child_count; ++i) {
            if (top == cap) {
                size_t           ncap  = cap * 2u;
                SummaRadixNode** grown = (SummaRadixNode**)realloc(stack, ncap * sizeof(SummaRadixNode*));
                if (!grown) {
                    summa_radix__node_free_subtree(cur->children[i]);
                    continue;
                }
                stack = grown;
                cap   = ncap;
            }
            stack[top++] = cur->children[i];
        }
        summa_radix__node_free_single(cur);
    }
    free(stack);
}

static bool summa_radix__find_child(const SummaRadixNode* node, uint8_t first_byte, size_t* out_idx) {
    size_t lo = 0u;
    size_t hi = node->child_count;
    while (lo < hi) {
        size_t  mid = lo + (hi - lo) / 2u;
        uint8_t b   = node->children[mid]->label[0];
        if (b < first_byte) {
            lo = mid + 1u;
        } else if (b > first_byte) {
            hi = mid;
        } else {
            *out_idx = mid;
            return true;
        }
    }
    *out_idx = lo;
    return false;
}

static bool summa_radix__reserve_children(SummaRadixNode* node, size_t needed) {
    if (needed <= node->child_cap) {
        return true;
    }
    size_t ncap = node->child_cap == 0u ? 4u : node->child_cap;
    while (ncap < needed) {
        if (ncap > SIZE_MAX / 2u) {
            return false;
        }
        ncap *= 2u;
    }
    SummaRadixNode** grown = (SummaRadixNode**)realloc(node->children, ncap * sizeof(SummaRadixNode*));
    if (!grown) {
        return false;
    }
    node->children  = grown;
    node->child_cap = ncap;
    return true;
}

static bool summa_radix__insert_child(SummaRadixNode* parent, size_t idx, SummaRadixNode* child) {
    if (!summa_radix__reserve_children(parent, parent->child_count + 1u)) {
        return false;
    }
    if (idx < parent->child_count) {
        memmove(parent->children + idx + 1u,
                parent->children + idx,
                (parent->child_count - idx) * sizeof(SummaRadixNode*));
    }
    parent->children[idx] = child;
    parent->child_count += 1u;
    return true;
}

static size_t summa_radix__lcp(const uint8_t* a, size_t a_len, const uint8_t* b, size_t b_len) {
    size_t lim = a_len < b_len ? a_len : b_len;
    size_t i   = 0u;
    while (i < lim && a[i] == b[i]) {
        ++i;
    }
    return i;
}

/* ── Radix / Patricia Trie Public API ─────────────────────────────────────── */

void summa_radix_init(SummaRadixTrie* t) {
    if (!t) {
        return;
    }
    memset(t, 0, sizeof(*t));
}

void summa_radix_free(SummaRadixTrie* t) {
    if (!t) {
        return;
    }
    summa_radix__node_free_subtree(t->root);
    memset(t, 0, sizeof(*t));
}

size_t summa_radix_count(const SummaRadixTrie* t) {
    return t ? t->count : 0u;
}

size_t summa_radix_node_count(const SummaRadixTrie* t) {
    return t ? t->node_count : 0u;
}

SummaTrieStatus
summa_radix_put(SummaRadixTrie* t, const uint8_t* key, size_t key_len, uint64_t value, bool* out_replaced) {
    if (out_replaced) {
        *out_replaced = false;
    }
    if (!t || (key_len > 0u && !key)) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }

    if (!t->root) {
        SummaRadixNode* root = summa_radix__node_new(nullptr, 0u);
        if (!root) {
            return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
        }
        if (key_len == 0u) {
            root->has_value = true;
            root->value     = value;
            t->root         = root;
            t->count        = 1u;
            t->node_count   = 1u;
            return SUMMA_TRIE_OK;
        }
        SummaRadixNode* leaf = summa_radix__node_new(key, key_len);
        if (!leaf || !summa_radix__insert_child(root, 0u, leaf)) {
            summa_radix__node_free_single(leaf);
            summa_radix__node_free_single(root);
            return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
        }
        leaf->has_value = true;
        leaf->value     = value;
        t->root         = root;
        t->count        = 1u;
        t->node_count   = 2u;
        return SUMMA_TRIE_OK;
    }

    SummaRadixNode* cur = t->root;
    size_t          pos = 0u;
    for (;;) {
        if (pos == key_len) {
            if (cur->has_value) {
                if (out_replaced) {
                    *out_replaced = true;
                }
            } else {
                cur->has_value = true;
                t->count += 1u;
            }
            cur->value = value;
            return SUMMA_TRIE_OK;
        }

        size_t idx   = 0u;
        bool   found = summa_radix__find_child(cur, key[pos], &idx);
        if (!found) {
            SummaRadixNode* leaf = summa_radix__node_new(key + pos, key_len - pos);
            if (!leaf || !summa_radix__insert_child(cur, idx, leaf)) {
                summa_radix__node_free_single(leaf);
                return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
            }
            leaf->has_value = true;
            leaf->value     = value;
            t->count += 1u;
            t->node_count += 1u;
            return SUMMA_TRIE_OK;
        }

        SummaRadixNode* child = cur->children[idx];
        size_t          lcp   = summa_radix__lcp(child->label, child->label_len, key + pos, key_len - pos);
        if (lcp == child->label_len) {
            cur = child;
            pos += lcp;
            continue;
        }

        /* Partial edge match: allocate all replacements before mutating existing trie. */
        size_t          tail_len   = child->label_len - lcp;
        SummaRadixNode* mid        = summa_radix__node_new(child->label, lcp);
        uint8_t*        child_tail = (uint8_t*)malloc(tail_len + 1u);
        SummaRadixNode* leaf       = nullptr;
        bool            has_leaf   = (pos + lcp < key_len);
        if (has_leaf) {
            leaf = summa_radix__node_new(key + pos + lcp, key_len - (pos + lcp));
        }
        if (!mid || !child_tail || (has_leaf && !leaf) || !summa_radix__reserve_children(mid, has_leaf ? 2u : 1u)) {
            summa_radix__node_free_single(leaf);
            free(child_tail);
            summa_radix__node_free_single(mid);
            return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
        }

        memcpy(child_tail, child->label + lcp, tail_len);
        child_tail[tail_len] = 0u;
        free(child->label);
        child->label     = child_tail;
        child->label_len = tail_len;

        if (has_leaf) {
            leaf->has_value = true;
            leaf->value     = value;
            if (child->label[0] < leaf->label[0]) {
                mid->children[0] = child;
                mid->children[1] = leaf;
            } else {
                mid->children[0] = leaf;
                mid->children[1] = child;
            }
            mid->child_count = 2u;
            t->node_count += 2u;
        } else {
            mid->has_value   = true;
            mid->value       = value;
            mid->children[0] = child;
            mid->child_count = 1u;
            t->node_count += 1u;
        }
        cur->children[idx] = mid;
        t->count += 1u;
        return SUMMA_TRIE_OK;
    }
}

bool summa_radix_get(const SummaRadixTrie* t, const uint8_t* key, size_t key_len, uint64_t* out_value) {
    if (!t || !t->root || (key_len > 0u && !key)) {
        return false;
    }
    const SummaRadixNode* cur = t->root;
    size_t                pos = 0u;
    for (;;) {
        if (pos == key_len) {
            if (!cur->has_value) {
                return false;
            }
            if (out_value) {
                *out_value = cur->value;
            }
            return true;
        }
        size_t idx = 0u;
        if (!summa_radix__find_child(cur, key[pos], &idx)) {
            return false;
        }
        const SummaRadixNode* child = cur->children[idx];
        if (key_len - pos < child->label_len || memcmp(child->label, key + pos, child->label_len) != 0) {
            return false;
        }
        cur = child;
        pos += child->label_len;
    }
}

typedef struct SummaRadix__Ancestor {
    SummaRadixNode* parent;
    size_t          child_idx;
} SummaRadix__Ancestor;

bool summa_radix_delete(SummaRadixTrie* t, const uint8_t* key, size_t key_len, uint64_t* out_value) {
    if (!t || !t->root || (key_len > 0u && !key)) {
        return false;
    }

    SummaRadix__Ancestor  inline_stack[64];
    SummaRadix__Ancestor* stack = inline_stack;
    size_t                cap   = 64u;
    size_t                depth = 0u;

    SummaRadixNode* cur   = t->root;
    size_t          pos   = 0u;
    bool            found = false;
    for (;;) {
        if (pos == key_len) {
            found = cur->has_value;
            break;
        }
        size_t idx = 0u;
        if (!summa_radix__find_child(cur, key[pos], &idx)) {
            break;
        }
        SummaRadixNode* child = cur->children[idx];
        if (key_len - pos < child->label_len || memcmp(child->label, key + pos, child->label_len) != 0) {
            break;
        }
        if (depth == cap) {
            size_t                ncap  = cap * 2u;
            SummaRadix__Ancestor* grown = nullptr;
            if (stack == inline_stack) {
                grown = (SummaRadix__Ancestor*)malloc(ncap * sizeof(SummaRadix__Ancestor));
                if (grown) {
                    memcpy(grown, inline_stack, depth * sizeof(SummaRadix__Ancestor));
                }
            } else {
                grown = (SummaRadix__Ancestor*)realloc(stack, ncap * sizeof(SummaRadix__Ancestor));
            }
            if (!grown) {
                if (stack != inline_stack) {
                    free(stack);
                }
                return false;
            }
            stack = grown;
            cap   = ncap;
        }
        stack[depth].parent    = cur;
        stack[depth].child_idx = idx;
        depth += 1u;
        cur = child;
        pos += child->label_len;
    }

    if (!found) {
        if (stack != inline_stack) {
            free(stack);
        }
        return false;
    }

    if (out_value) {
        *out_value = cur->value;
    }
    cur->has_value = false;
    cur->value     = 0u;
    t->count -= 1u;

    while (depth > 0u) {
        SummaRadix__Ancestor anc    = stack[--depth];
        SummaRadixNode*      parent = anc.parent;
        SummaRadixNode*      node   = parent->children[anc.child_idx];

        if (!node->has_value && node->child_count == 0u) {
            if (anc.child_idx + 1u < parent->child_count) {
                memmove(parent->children + anc.child_idx,
                        parent->children + anc.child_idx + 1u,
                        (parent->child_count - anc.child_idx - 1u) * sizeof(SummaRadixNode*));
            }
            parent->child_count -= 1u;
            summa_radix__node_free_single(node);
            t->node_count -= 1u;
            continue;
        }

        if (!node->has_value && node->child_count == 1u) {
            SummaRadixNode* only      = node->children[0];
            size_t          total_len = node->label_len + only->label_len;
            uint8_t*        merged    = (uint8_t*)malloc(total_len + 1u);
            if (!merged) {
                break;
            }
            if (node->label_len > 0u) {
                memcpy(merged, node->label, node->label_len);
            }
            if (only->label_len > 0u) {
                memcpy(merged + node->label_len, only->label, only->label_len);
            }
            merged[total_len] = 0u;
            free(only->label);
            only->label                     = merged;
            only->label_len                 = total_len;
            parent->children[anc.child_idx] = only;
            summa_radix__node_free_single(node);
            t->node_count -= 1u;
            break;
        }

        break;
    }

    if (!t->root->has_value && t->root->child_count == 0u) {
        summa_radix__node_free_single(t->root);
        t->root       = nullptr;
        t->node_count = 0u;
    }

    if (stack != inline_stack) {
        free(stack);
    }
    return true;
}

bool summa_radix_longest_prefix(
    const SummaRadixTrie* t, const uint8_t* input, size_t input_len, size_t* out_prefix_len, uint64_t* out_value) {
    if (!t || !t->root || (input_len > 0u && !input)) {
        return false;
    }
    const SummaRadixNode* cur      = t->root;
    size_t                pos      = 0u;
    bool                  matched  = false;
    size_t                best_len = 0u;
    uint64_t              best_val = 0u;

    for (;;) {
        if (cur->has_value) {
            matched  = true;
            best_len = pos;
            best_val = cur->value;
        }
        if (pos == input_len) {
            break;
        }
        size_t idx = 0u;
        if (!summa_radix__find_child(cur, input[pos], &idx)) {
            break;
        }
        const SummaRadixNode* child = cur->children[idx];
        if (input_len - pos < child->label_len || memcmp(child->label, input + pos, child->label_len) != 0) {
            break;
        }
        cur = child;
        pos += child->label_len;
    }

    if (matched) {
        if (out_prefix_len) {
            *out_prefix_len = best_len;
        }
        if (out_value) {
            *out_value = best_val;
        }
    }
    return matched;
}

typedef struct SummaRadix__DfsFrame {
    const SummaRadixNode* node;
    size_t                key_len;
    size_t                next_child;
    bool                  visited_self;
} SummaRadix__DfsFrame;

typedef struct SummaRadix__ByteBuf {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaRadix__ByteBuf;

static bool summa_radix__buf_append(SummaRadix__ByteBuf* buf, const uint8_t* bytes, size_t n) {
    if (buf->len + n + 1u > buf->cap) {
        size_t ncap = buf->cap == 0u ? 64u : buf->cap;
        while (ncap < buf->len + n + 1u) {
            if (ncap > SIZE_MAX / 2u) {
                return false;
            }
            ncap *= 2u;
        }
        uint8_t* grown = (uint8_t*)realloc(buf->data, ncap);
        if (!grown) {
            return false;
        }
        buf->data = grown;
        buf->cap  = ncap;
    }
    if (n > 0u) {
        memcpy(buf->data + buf->len, bytes, n);
        buf->len += n;
    }
    buf->data[buf->len] = 0u;
    return true;
}

static SummaTrieStatus summa_radix__dfs(const SummaRadixNode* start,
                                        const uint8_t*        initial_key,
                                        size_t                initial_len,
                                        SummaRadixVisitFn     fn,
                                        void*                 userdata) {
    SummaRadix__ByteBuf buf = {0};
    if (!summa_radix__buf_append(&buf, initial_key, initial_len)) {
        return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
    }

    size_t                cap   = 32u;
    size_t                top   = 0u;
    SummaRadix__DfsFrame* stack = (SummaRadix__DfsFrame*)malloc(cap * sizeof(SummaRadix__DfsFrame));
    if (!stack) {
        free(buf.data);
        return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
    }

    stack[top++] = (SummaRadix__DfsFrame){
        .node         = start,
        .key_len      = initial_len,
        .next_child   = 0u,
        .visited_self = false,
    };

    SummaTrieStatus status = SUMMA_TRIE_OK;
    while (top > 0u) {
        SummaRadix__DfsFrame* f = &stack[top - 1u];
        if (!f->visited_self) {
            f->visited_self = true;
            if (f->node->has_value) {
                if (!fn(buf.data, f->key_len, f->node->value, userdata)) {
                    break;
                }
            }
        }
        if (f->next_child < f->node->child_count) {
            const SummaRadixNode* child = f->node->children[f->next_child++];
            buf.len                     = f->key_len;
            if (!summa_radix__buf_append(&buf, child->label, child->label_len)) {
                status = SUMMA_TRIE_ERR_OUT_OF_MEMORY;
                break;
            }
            if (top == cap) {
                size_t                ncap = cap * 2u;
                SummaRadix__DfsFrame* grown =
                    (SummaRadix__DfsFrame*)realloc(stack, ncap * sizeof(SummaRadix__DfsFrame));
                if (!grown) {
                    status = SUMMA_TRIE_ERR_OUT_OF_MEMORY;
                    break;
                }
                stack = grown;
                cap   = ncap;
            }
            stack[top++] = (SummaRadix__DfsFrame){
                .node         = child,
                .key_len      = buf.len,
                .next_child   = 0u,
                .visited_self = false,
            };
        } else {
            top -= 1u;
            if (top > 0u) {
                buf.len           = stack[top - 1u].key_len;
                buf.data[buf.len] = 0u;
            }
        }
    }

    free(stack);
    free(buf.data);
    return status;
}

SummaTrieStatus summa_radix_each(const SummaRadixTrie* t, SummaRadixVisitFn fn, void* userdata) {
    if (!t || !fn) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    if (!t->root) {
        return SUMMA_TRIE_OK;
    }
    return summa_radix__dfs(t->root, nullptr, 0u, fn, userdata);
}

SummaTrieStatus summa_radix_prefix_search(
    const SummaRadixTrie* t, const uint8_t* prefix, size_t prefix_len, SummaRadixVisitFn fn, void* userdata) {
    if (!t || !fn || (prefix_len > 0u && !prefix)) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    if (!t->root) {
        return SUMMA_TRIE_OK;
    }
    if (prefix_len == 0u) {
        return summa_radix__dfs(t->root, nullptr, 0u, fn, userdata);
    }

    const SummaRadixNode* cur = t->root;
    size_t                pos = 0u;
    for (;;) {
        if (pos == prefix_len) {
            return summa_radix__dfs(cur, prefix, prefix_len, fn, userdata);
        }
        size_t idx = 0u;
        if (!summa_radix__find_child(cur, prefix[pos], &idx)) {
            return SUMMA_TRIE_OK;
        }
        const SummaRadixNode* child = cur->children[idx];
        size_t                lcp   = summa_radix__lcp(child->label, child->label_len, prefix + pos, prefix_len - pos);
        if (lcp == child->label_len) {
            cur = child;
            pos += lcp;
            continue;
        }
        if (pos + lcp == prefix_len) {
            /* Mid-edge prefix match: emit full prefix + remaining child label. */
            size_t   rem_len  = child->label_len - lcp;
            size_t   full_len = prefix_len + rem_len;
            uint8_t* full_key = (uint8_t*)malloc(full_len + 1u);
            if (!full_key) {
                return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
            }
            memcpy(full_key, prefix, prefix_len);
            memcpy(full_key + prefix_len, child->label + lcp, rem_len);
            full_key[full_len] = 0u;
            SummaTrieStatus st = summa_radix__dfs(child, full_key, full_len, fn, userdata);
            free(full_key);
            return st;
        }
        return SUMMA_TRIE_OK;
    }
}

SummaTrieStatus summa_radix_put_cstr(SummaRadixTrie* t, const char* key, uint64_t value, bool* out_replaced) {
    if (!key) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    return summa_radix_put(t, (const uint8_t*)key, strlen(key), value, out_replaced);
}

bool summa_radix_get_cstr(const SummaRadixTrie* t, const char* key, uint64_t* out_value) {
    if (!key) {
        return false;
    }
    return summa_radix_get(t, (const uint8_t*)key, strlen(key), out_value);
}

bool summa_radix_delete_cstr(SummaRadixTrie* t, const char* key, uint64_t* out_value) {
    if (!key) {
        return false;
    }
    return summa_radix_delete(t, (const uint8_t*)key, strlen(key), out_value);
}

bool summa_radix_longest_prefix_cstr(const SummaRadixTrie* t,
                                     const char*           input,
                                     size_t*               out_prefix_len,
                                     uint64_t*             out_value) {
    if (!input) {
        return false;
    }
    return summa_radix_longest_prefix(t, (const uint8_t*)input, strlen(input), out_prefix_len, out_value);
}

SummaTrieStatus
summa_radix_prefix_search_cstr(const SummaRadixTrie* t, const char* prefix, SummaRadixVisitFn fn, void* userdata) {
    if (!prefix) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    return summa_radix_prefix_search(t, (const uint8_t*)prefix, strlen(prefix), fn, userdata);
}

/* ── Aho-Corasick Multi-Pattern DFA ───────────────────────────────────────── */

#define SUMMA_AC__NONE UINT32_MAX

struct SummaAcNode {
    uint32_t trans[256];
    uint32_t fail;
    uint32_t output_head;
    uint32_t dict_link;
};

struct SummaAcOut {
    uint32_t pattern_id;
    uint32_t next;
};

static bool summa_ac__push_node(SummaAhoCorasick* ac, uint32_t* out_id) {
    if (ac->node_count >= (size_t)UINT32_MAX - 1u) {
        return false;
    }
    if (ac->node_count == ac->node_cap) {
        size_t ncap = ac->node_cap == 0u ? 16u : ac->node_cap * 2u;
        if (ncap < ac->node_cap) {
            return false;
        }
        SummaAcNode* grown = (SummaAcNode*)realloc(ac->nodes, ncap * sizeof(SummaAcNode));
        if (!grown) {
            return false;
        }
        ac->nodes    = grown;
        ac->node_cap = ncap;
    }
    uint32_t     id   = (uint32_t)ac->node_count++;
    SummaAcNode* node = &ac->nodes[id];
    memset(node->trans, 0, sizeof(node->trans));
    node->fail        = 0u;
    node->output_head = SUMMA_AC__NONE;
    node->dict_link   = SUMMA_AC__NONE;
    if (out_id) {
        *out_id = id;
    }
    return true;
}

static bool summa_ac__push_out(SummaAhoCorasick* ac, uint32_t state, uint32_t pattern_id) {
    if (ac->output_count >= (size_t)UINT32_MAX - 1u) {
        return false;
    }
    if (ac->output_count == ac->output_cap) {
        size_t      ncap  = ac->output_cap == 0u ? 16u : ac->output_cap * 2u;
        SummaAcOut* grown = (SummaAcOut*)realloc(ac->outputs, ncap * sizeof(SummaAcOut));
        if (!grown) {
            return false;
        }
        ac->outputs    = grown;
        ac->output_cap = ncap;
    }
    uint32_t oi                  = (uint32_t)ac->output_count++;
    ac->outputs[oi].pattern_id   = pattern_id;
    ac->outputs[oi].next         = ac->nodes[state].output_head;
    ac->nodes[state].output_head = oi;
    return true;
}

static bool summa_ac__push_pat_len(SummaAhoCorasick* ac, size_t len, uint32_t* out_id) {
    if (ac->pattern_count >= (size_t)UINT32_MAX - 1u) {
        return false;
    }
    if (ac->pattern_count == ac->pattern_cap) {
        size_t  ncap  = ac->pattern_cap == 0u ? 16u : ac->pattern_cap * 2u;
        size_t* grown = (size_t*)realloc(ac->pattern_lens, ncap * sizeof(size_t));
        if (!grown) {
            return false;
        }
        ac->pattern_lens = grown;
        ac->pattern_cap  = ncap;
    }
    uint32_t pid          = (uint32_t)ac->pattern_count++;
    ac->pattern_lens[pid] = len;
    if (out_id) {
        *out_id = pid;
    }
    return true;
}

void summa_ac_init(SummaAhoCorasick* ac) {
    if (!ac) {
        return;
    }
    memset(ac, 0, sizeof(*ac));
}

void summa_ac_free(SummaAhoCorasick* ac) {
    if (!ac) {
        return;
    }
    free(ac->nodes);
    free(ac->outputs);
    free(ac->pattern_lens);
    memset(ac, 0, sizeof(*ac));
}

size_t summa_ac_pattern_count(const SummaAhoCorasick* ac) {
    return ac ? ac->pattern_count : 0u;
}

size_t summa_ac_state_count(const SummaAhoCorasick* ac) {
    return ac ? ac->node_count : 0u;
}

SummaTrieStatus
summa_ac_add_pattern(SummaAhoCorasick* ac, const uint8_t* pattern, size_t len, uint32_t* out_pattern_id) {
    if (!ac || !pattern || len == 0u) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    if (ac->compiled) {
        return SUMMA_TRIE_ERR_ALREADY_COMPILED;
    }
    if (ac->node_count == 0u && !summa_ac__push_node(ac, nullptr)) {
        return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
    }

    uint32_t state = 0u;
    for (size_t i = 0u; i < len; ++i) {
        uint8_t  c    = pattern[i];
        uint32_t next = ac->nodes[state].trans[c];
        if (next == 0u) {
            if (!summa_ac__push_node(ac, &next)) {
                return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
            }
            ac->nodes[state].trans[c] = next;
        }
        state = next;
    }

    uint32_t pid = 0u;
    if (!summa_ac__push_pat_len(ac, len, &pid)) {
        return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
    }
    if (!summa_ac__push_out(ac, state, pid)) {
        ac->pattern_count -= 1u;
        return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
    }
    if (out_pattern_id) {
        *out_pattern_id = pid;
    }
    return SUMMA_TRIE_OK;
}

SummaTrieStatus summa_ac_add_pattern_cstr(SummaAhoCorasick* ac, const char* pattern, uint32_t* out_pattern_id) {
    if (!pattern) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    return summa_ac_add_pattern(ac, (const uint8_t*)pattern, strlen(pattern), out_pattern_id);
}

SummaTrieStatus summa_ac_compile(SummaAhoCorasick* ac) {
    if (!ac) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    if (ac->compiled) {
        return SUMMA_TRIE_OK;
    }
    if (ac->node_count == 0u) {
        ac->compiled = true;
        return SUMMA_TRIE_OK;
    }

    uint32_t* queue = (uint32_t*)malloc(ac->node_count * sizeof(uint32_t));
    if (!queue) {
        return SUMMA_TRIE_ERR_OUT_OF_MEMORY;
    }

    size_t head = 0u;
    size_t tail = 0u;
    for (size_t c = 0u; c < 256u; ++c) {
        uint32_t v = ac->nodes[0].trans[c];
        if (v != 0u) {
            ac->nodes[v].fail      = 0u;
            ac->nodes[v].dict_link = SUMMA_AC__NONE;
            queue[tail++]          = v;
        } else {
            ac->nodes[0].trans[c] = 0u;
        }
    }

    while (head < tail) {
        uint32_t u             = queue[head++];
        uint32_t f             = ac->nodes[u].fail;
        ac->nodes[u].dict_link = (ac->nodes[f].output_head != SUMMA_AC__NONE) ? f : ac->nodes[f].dict_link;

        for (size_t c = 0u; c < 256u; ++c) {
            uint32_t v = ac->nodes[u].trans[c];
            if (v != 0u) {
                ac->nodes[v].fail = ac->nodes[f].trans[c];
                queue[tail++]     = v;
            } else {
                ac->nodes[u].trans[c] = ac->nodes[f].trans[c];
            }
        }
    }

    free(queue);
    ac->compiled = true;
    return SUMMA_TRIE_OK;
}

SummaTrieStatus
summa_ac_search(const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, SummaAcMatchFn fn, void* userdata) {
    if (!ac || !fn || (text_len > 0u && !text)) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    if (!ac->compiled) {
        return SUMMA_TRIE_ERR_NOT_COMPILED;
    }
    if (text_len == 0u || ac->node_count == 0u) {
        return SUMMA_TRIE_OK;
    }

    uint32_t state = 0u;
    for (size_t i = 0u; i < text_len; ++i) {
        state = ac->nodes[state].trans[text[i]];
        for (uint32_t s = state; s != SUMMA_AC__NONE; s = ac->nodes[s].dict_link) {
            for (uint32_t oi = ac->nodes[s].output_head; oi != SUMMA_AC__NONE; oi = ac->outputs[oi].next) {
                uint32_t     pid = ac->outputs[oi].pattern_id;
                SummaAcMatch m   = {
                    .pattern_id = pid,
                    .end        = i + 1u,
                    .start      = (i + 1u) - ac->pattern_lens[pid],
                };
                if (!fn(&m, userdata)) {
                    return SUMMA_TRIE_OK;
                }
            }
        }
    }
    return SUMMA_TRIE_OK;
}

SummaTrieStatus summa_ac_search_cstr(const SummaAhoCorasick* ac, const char* text, SummaAcMatchFn fn, void* userdata) {
    if (!text) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    return summa_ac_search(ac, (const uint8_t*)text, strlen(text), fn, userdata);
}

typedef struct SummaAc__FirstCtx {
    SummaAcMatch match;
    bool         found;
} SummaAc__FirstCtx;

static bool summa_ac__first_cb(const SummaAcMatch* m, void* userdata) {
    SummaAc__FirstCtx* ctx = (SummaAc__FirstCtx*)userdata;
    ctx->match             = *m;
    ctx->found             = true;
    return false;
}

SummaTrieStatus summa_ac_find_first(
    const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, SummaAcMatch* out_match, bool* out_found) {
    if (!out_found) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    *out_found            = false;
    SummaAc__FirstCtx ctx = {0};
    SummaTrieStatus   st  = summa_ac_search(ac, text, text_len, summa_ac__first_cb, &ctx);
    if (st != SUMMA_TRIE_OK) {
        return st;
    }
    if (ctx.found) {
        *out_found = true;
        if (out_match) {
            *out_match = ctx.match;
        }
    }
    return SUMMA_TRIE_OK;
}

SummaTrieStatus summa_ac_contains(const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, bool* out_found) {
    return summa_ac_find_first(ac, text, text_len, nullptr, out_found);
}

static bool summa_ac__count_cb([[maybe_unused]] const SummaAcMatch* m, void* userdata) {
    *(size_t*)userdata += 1u;
    return true;
}

SummaTrieStatus summa_ac_count(const SummaAhoCorasick* ac, const uint8_t* text, size_t text_len, size_t* out_count) {
    if (!out_count) {
        return SUMMA_TRIE_ERR_INVALID_ARG;
    }
    *out_count = 0u;
    return summa_ac_search(ac, text, text_len, summa_ac__count_cb, out_count);
}

#endif /* SUMMA_TRIE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TRIE_IMPLEMENTATION */
