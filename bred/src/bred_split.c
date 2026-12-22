#include <bred/bred_split.h>
#include <math.h>
#include <stdlib.h>

static float bred_clamp_ratio(float r) {
    return fminf(fmaxf(r, 0.15f), 0.85f);
}

float bred_split_clamp_node_ratio(const BredSplitNode* node, float r) {
    /* A side window may be a few columns wide or a few lines tall. */
    return node->dock == BRED_SIDE_NONE ? bred_clamp_ratio(r) : fminf(fmaxf(r, 0.02f), 0.98f);
}

static float bred_node_ratio(const BredSplitNode* node) {
    return bred_split_clamp_node_ratio(node, node->ratio);
}

BredSplitNode* bred_split_make_leaf(size_t pane_id) {
    BredSplitNode* node = calloc(1, sizeof(*node));
    if (!node)
        return nullptr;
    node->dir     = BRED_SPLIT_LEAF;
    node->ratio   = 0.5f;
    node->pane_id = pane_id;
    return node;
}

void bred_split_free(BredSplitNode* node) {
    if (!node)
        return;
    bred_split_free(node->first);
    bred_split_free(node->second);
    free(node);
}

static BredSplitNode* bred_split_find_leaf(BredSplitNode* node, size_t pane_id) {
    if (!node)
        return nullptr;
    if (node->dir == BRED_SPLIT_LEAF) {
        return (node->pane_id == pane_id) ? node : nullptr;
    }
    BredSplitNode* found = bred_split_find_leaf(node->first, pane_id);
    if (found)
        return found;
    return bred_split_find_leaf(node->second, pane_id);
}

BredSplitNode* bred_split_parent(BredSplitNode* node, size_t pane_id) {
    if (!node || node->dir == BRED_SPLIT_LEAF)
        return nullptr;
    if (bred_split_find_leaf(node->first, pane_id) == node->first ||
        bred_split_find_leaf(node->second, pane_id) == node->second)
        return node;
    BredSplitNode* found = bred_split_parent(node->first, pane_id);
    return found ? found : bred_split_parent(node->second, pane_id);
}

static bool bred_split_contains(const BredSplitNode* node, size_t pane_id) {
    if (!node)
        return false;
    if (node->dir == BRED_SPLIT_LEAF)
        return node->pane_id == pane_id;
    return bred_split_contains(node->first, pane_id) || bred_split_contains(node->second, pane_id);
}

static size_t bred_split_first_leaf_id(const BredSplitNode* node) {
    while (node && node->dir != BRED_SPLIT_LEAF) {
        node = node->first;
    }
    return node ? node->pane_id : 0;
}

bool bred_split_leaf(BredSplitNode* root, size_t target_pane_id, BredSplitDir dir, size_t new_pane_id) {
    if (!root || dir == BRED_SPLIT_LEAF)
        return false;
    BredSplitNode* target = bred_split_find_leaf(root, target_pane_id);
    if (!target)
        return false;
    BredSplitNode* first  = bred_split_make_leaf(target_pane_id);
    BredSplitNode* second = bred_split_make_leaf(new_pane_id);
    if (!first || !second) {
        bred_split_free(first);
        bred_split_free(second);
        return false;
    }
    target->dir     = dir;
    target->ratio   = 0.5f;
    target->pane_id = 0;
    target->first   = first;
    target->second  = second;
    return true;
}

static bool bred_split_delete_rec(BredSplitNode** slot, size_t target_pane_id, size_t* out_fallback_pane_id) {
    BredSplitNode* node = *slot;
    if (!node || node->dir == BRED_SPLIT_LEAF)
        return false;

    if (node->first && node->first->dir == BRED_SPLIT_LEAF && node->first->pane_id == target_pane_id) {
        BredSplitNode* keep = node->second;
        node->second        = nullptr;
        if (out_fallback_pane_id)
            *out_fallback_pane_id = bred_split_first_leaf_id(keep);
        bred_split_free(node);
        *slot = keep;
        return true;
    }
    if (node->second && node->second->dir == BRED_SPLIT_LEAF && node->second->pane_id == target_pane_id) {
        BredSplitNode* keep = node->first;
        node->first         = nullptr;
        if (out_fallback_pane_id)
            *out_fallback_pane_id = bred_split_first_leaf_id(keep);
        bred_split_free(node);
        *slot = keep;
        return true;
    }
    if (bred_split_delete_rec(&node->first, target_pane_id, out_fallback_pane_id))
        return true;
    return bred_split_delete_rec(&node->second, target_pane_id, out_fallback_pane_id);
}

bool bred_split_delete_leaf(BredSplitNode** root_ptr, size_t target_pane_id, size_t* out_fallback_pane_id) {
    if (!root_ptr || !*root_ptr || (*root_ptr)->dir == BRED_SPLIT_LEAF)
        return false;
    return bred_split_delete_rec(root_ptr, target_pane_id, out_fallback_pane_id);
}

bool bred_split_keep_only(BredSplitNode** root_ptr, size_t keep_pane_id) {
    if (!root_ptr)
        return false;
    BredSplitNode* leaf = bred_split_make_leaf(keep_pane_id);
    if (!leaf)
        return false;
    bred_split_free(*root_ptr);
    *root_ptr = leaf;
    return true;
}

static bool bred_dock_side_is_first(BredSide side) {
    return side == BRED_SIDE_LEFT || side == BRED_SIDE_TOP;
}

bool bred_split_dock(BredSplitNode** root_ptr, BredSide side, size_t new_pane_id) {
    if (!root_ptr || !*root_ptr || side == BRED_SIDE_NONE)
        return false;
    BredSplitNode* node = bred_split_make_leaf(0);
    BredSplitNode* leaf = bred_split_make_leaf(new_pane_id);
    if (!node || !leaf) {
        bred_split_free(node);
        bred_split_free(leaf);
        return false;
    }
    const bool leaf_first = bred_dock_side_is_first(side);
    node->dir             = (side == BRED_SIDE_LEFT || side == BRED_SIDE_RIGHT) ? BRED_SPLIT_RIGHT : BRED_SPLIT_BELOW;
    node->dock            = side;
    node->ratio           = leaf_first ? 0.3f : 0.7f;
    node->first           = leaf_first ? leaf : *root_ptr;
    node->second          = leaf_first ? *root_ptr : leaf;
    *root_ptr             = node;
    return true;
}

BredSplitNode* bred_split_dock_node(BredSplitNode* root, BredSide side) {
    while (root && root->dock != BRED_SIDE_NONE) {
        if (root->dock == side)
            return root;
        root = bred_dock_side_is_first(root->dock) ? root->second : root->first;
    }
    return nullptr;
}

BredSplitNode** bred_split_main(BredSplitNode** root_ptr) {
    while (*root_ptr && (*root_ptr)->dock != BRED_SIDE_NONE)
        root_ptr = bred_dock_side_is_first((*root_ptr)->dock) ? &(*root_ptr)->second : &(*root_ptr)->first;
    return root_ptr;
}

void bred_split_layout(BredSplitNode* node, KmRect area, BredPane* panes, size_t pane_count) {
    if (!node)
        return;
    node->rect = area;
    if (node->dir == BRED_SPLIT_LEAF) {
        for (size_t i = 0; i < pane_count; ++i) {
            if (panes[i].id == node->pane_id) {
                panes[i].rect = area;
                break;
            }
        }
        return;
    }

    float r = bred_node_ratio(node);
    if (node->dir == BRED_SPLIT_RIGHT) {
        float  w1 = floorf(area.w * r);
        KmRect r1 = {area.x, area.y, w1, area.h};
        KmRect r2 = {area.x + w1, area.y, area.w - w1, area.h};
        bred_split_layout(node->first, r1, panes, pane_count);
        bred_split_layout(node->second, r2, panes, pane_count);
    } else {
        float  h1 = floorf(area.h * r);
        KmRect r1 = {area.x, area.y, area.w, h1};
        KmRect r2 = {area.x, area.y + h1, area.w, area.h - h1};
        bred_split_layout(node->first, r1, panes, pane_count);
        bred_split_layout(node->second, r2, panes, pane_count);
    }
}

static void bred_split_collect_rec(const BredSplitNode* node, size_t* out_ids, size_t* count, size_t cap) {
    if (!node || *count >= cap)
        return;
    if (node->dir == BRED_SPLIT_LEAF) {
        out_ids[(*count)++] = node->pane_id;
        return;
    }
    bred_split_collect_rec(node->first, out_ids, count, cap);
    bred_split_collect_rec(node->second, out_ids, count, cap);
}

size_t bred_split_collect_order(const BredSplitNode* node, size_t* out_ids, size_t cap) {
    size_t count = 0;
    if (out_ids && cap > 0)
        bred_split_collect_rec(node, out_ids, &count, cap);
    return count;
}

static void bred_split_find_nearest_ancestor(
    BredSplitNode* node, size_t pane_id, BredSplitDir axis, BredSplitNode** out_node, bool* out_in_second) {
    if (!node || node->dir == BRED_SPLIT_LEAF)
        return;
    bool in_first  = bred_split_contains(node->first, pane_id);
    bool in_second = !in_first && bred_split_contains(node->second, pane_id);
    if (!in_first && !in_second)
        return;
    if (node->dir == axis) {
        *out_node      = node;
        *out_in_second = in_second;
    }
    bred_split_find_nearest_ancestor(in_first ? node->first : node->second, pane_id, axis, out_node, out_in_second);
}

bool bred_split_resize(BredSplitNode* root, size_t active_pane_id, BredSplitDir axis, float delta) {
    if (!root || axis == BRED_SPLIT_LEAF)
        return false;
    BredSplitNode* target    = nullptr;
    bool           in_second = false;
    bred_split_find_nearest_ancestor(root, active_pane_id, axis, &target, &in_second);
    if (!target)
        return false;
    float signed_delta = in_second ? -delta : delta;
    target->ratio += signed_delta;
    target->ratio = bred_node_ratio(target);
    return true;
}

size_t bred_split_count_leaves(const BredSplitNode* node) {
    if (!node)
        return 0;
    if (node->dir == BRED_SPLIT_LEAF)
        return 1;
    return bred_split_count_leaves(node->first) + bred_split_count_leaves(node->second);
}

void bred_split_balance(BredSplitNode* node) {
    if (!node || node->dir == BRED_SPLIT_LEAF)
        return;
    bred_split_balance(node->first);
    bred_split_balance(node->second);
    size_t n1    = bred_split_count_leaves(node->first);
    size_t n2    = bred_split_count_leaves(node->second);
    size_t total = n1 + n2;
    if (total > 0) {
        node->ratio = bred_clamp_ratio((float)n1 / (float)total);
    }
}

BredSplitNode* bred_split_hit_divider(BredSplitNode* node, float x, float y, float tol) {
    if (!node || node->dir == BRED_SPLIT_LEAF)
        return nullptr;
    BredSplitNode* child = bred_split_hit_divider(node->first, x, y, tol);
    if (child)
        return child;
    child = bred_split_hit_divider(node->second, x, y, tol);
    if (child)
        return child;

    if (node->dir == BRED_SPLIT_RIGHT) {
        float dx = node->rect.x + floorf(node->rect.w * bred_node_ratio(node));
        if (fabsf(x - dx) <= tol && y >= node->rect.y && y <= node->rect.y + node->rect.h)
            return node;
    } else if (node->dir == BRED_SPLIT_BELOW) {
        float dy = node->rect.y + floorf(node->rect.h * bred_node_ratio(node));
        if (fabsf(y - dy) <= tol && x >= node->rect.x && x <= node->rect.x + node->rect.w)
            return node;
    }
    return nullptr;
}

bool bred_split_swap_panes(BredSplitNode* root, size_t pane_a, size_t pane_b) {
    if (!root)
        return false;
    BredSplitNode* na = bred_split_find_leaf(root, pane_a);
    BredSplitNode* nb = bred_split_find_leaf(root, pane_b);
    if (!na || !nb)
        return false;
    size_t tmp  = na->pane_id;
    na->pane_id = nb->pane_id;
    nb->pane_id = tmp;
    return true;
}

static void bred_split_collect_leaf_ptrs(BredSplitNode* node, BredSplitNode*** arr, size_t* count, size_t* cap) {
    if (!node)
        return;
    if (node->dir == BRED_SPLIT_LEAF) {
        if (*count == *cap) {
            size_t          nc    = *cap ? (*cap * 2u) : 16u;
            BredSplitNode** grown = realloc(*arr, nc * sizeof(BredSplitNode*));
            if (!grown)
                return;
            *arr = grown;
            *cap = nc;
        }
        (*arr)[(*count)++] = node;
        return;
    }
    bred_split_collect_leaf_ptrs(node->first, arr, count, cap);
    bred_split_collect_leaf_ptrs(node->second, arr, count, cap);
}

bool bred_split_rotate_panes(BredSplitNode* root, bool reverse) {
    if (!root || root->dir == BRED_SPLIT_LEAF)
        return false;
    BredSplitNode** leaves = nullptr;
    size_t          count  = 0;
    size_t          cap    = 0;
    bred_split_collect_leaf_ptrs(root, &leaves, &count, &cap);
    if (count < 2u) {
        free(leaves);
        return false;
    }
    if (!reverse) {
        size_t last = leaves[count - 1u]->pane_id;
        for (size_t i = count - 1u; i > 0u; --i) {
            leaves[i]->pane_id = leaves[i - 1u]->pane_id;
        }
        leaves[0]->pane_id = last;
    } else {
        size_t first = leaves[0]->pane_id;
        for (size_t i = 0u; i + 1u < count; ++i) {
            leaves[i]->pane_id = leaves[i + 1u]->pane_id;
        }
        leaves[count - 1u]->pane_id = first;
    }
    free(leaves);
    return true;
}

static bool bred_split_find_parent_of(const BredSplitNode* node, size_t pane_id, BredSplitNode** out_parent) {
    if (!node || node->dir == BRED_SPLIT_LEAF)
        return false;
    if ((node->first && node->first->dir == BRED_SPLIT_LEAF && node->first->pane_id == pane_id) ||
        (node->second && node->second->dir == BRED_SPLIT_LEAF && node->second->pane_id == pane_id)) {
        *out_parent = (BredSplitNode*)node;
        return true;
    }
    return bred_split_find_parent_of(node->first, pane_id, out_parent) ||
           bred_split_find_parent_of(node->second, pane_id, out_parent);
}

bool bred_split_transpose_parent(BredSplitNode* root, size_t pane_id) {
    BredSplitNode* parent = nullptr;
    if (!bred_split_find_parent_of(root, pane_id, &parent) || !parent)
        return false;
    parent->dir = (parent->dir == BRED_SPLIT_RIGHT) ? BRED_SPLIT_BELOW : BRED_SPLIT_RIGHT;
    return true;
}

static void
bred_split_collect_const_leaves(const BredSplitNode* node, const BredSplitNode*** arr, size_t* count, size_t* cap) {
    if (!node)
        return;
    if (node->dir == BRED_SPLIT_LEAF) {
        if (*count == *cap) {
            size_t                nc    = *cap ? (*cap * 2u) : 16u;
            const BredSplitNode** grown = realloc((void*)*arr, nc * sizeof(const BredSplitNode*));
            if (!grown)
                return;
            *arr = grown;
            *cap = nc;
        }
        (*arr)[(*count)++] = node;
        return;
    }
    bred_split_collect_const_leaves(node->first, arr, count, cap);
    bred_split_collect_const_leaves(node->second, arr, count, cap);
}

bool bred_split_find_neighbor(const BredSplitNode* root, size_t active_pane_id, int dx, int dy, size_t* out_pane_id) {
    if (!root || (dx == 0 && dy == 0) || !out_pane_id)
        return false;
    const BredSplitNode** leaves = nullptr;
    size_t                count  = 0;
    size_t                cap    = 0;
    bred_split_collect_const_leaves(root, &leaves, &count, &cap);
    const BredSplitNode* cur = nullptr;
    for (size_t i = 0; i < count; ++i) {
        if (leaves[i]->pane_id == active_pane_id) {
            cur = leaves[i];
            break;
        }
    }
    if (!cur) {
        free((void*)leaves);
        return false;
    }

    KmRect a   = cur->rect;
    float  acx = a.x + a.w * 0.5f;
    float  acy = a.y + a.h * 0.5f;

    const BredSplitNode* best      = nullptr;
    bool                 best_ov   = false;
    float                best_p    = 1e9f;
    float                best_orth = 1e9f;

    for (size_t i = 0; i < count; ++i) {
        const BredSplitNode* cand = leaves[i];
        if (cand == cur)
            continue;
        KmRect b        = cand->rect;
        float  bcx      = b.x + b.w * 0.5f;
        float  bcy      = b.y + b.h * 0.5f;
        bool   ok       = false;
        float  p_dist   = 1e9f;
        float  orth_gap = 1e9f;
        bool   has_ov   = false;

        if (dx > 0 && b.x >= a.x + a.w - 2.0f) {
            ok       = true;
            p_dist   = fabsf(b.x - (a.x + a.w));
            float t  = a.y > b.y ? a.y : b.y;
            float bt = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
            has_ov   = (bt > t + 0.5f);
            orth_gap = fabsf(bcy - acy);
        } else if (dx < 0 && b.x + b.w <= a.x + 2.0f) {
            ok       = true;
            p_dist   = fabsf(a.x - (b.x + b.w));
            float t  = a.y > b.y ? a.y : b.y;
            float bt = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
            has_ov   = (bt > t + 0.5f);
            orth_gap = fabsf(bcy - acy);
        } else if (dy > 0 && b.y >= a.y + a.h - 2.0f) {
            ok       = true;
            p_dist   = fabsf(b.y - (a.y + a.h));
            float l  = a.x > b.x ? a.x : b.x;
            float r  = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
            has_ov   = (r > l + 0.5f);
            orth_gap = fabsf(bcx - acx);
        } else if (dy < 0 && b.y + b.h <= a.y + 2.0f) {
            ok       = true;
            p_dist   = fabsf(a.y - (b.y + b.h));
            float l  = a.x > b.x ? a.x : b.x;
            float r  = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
            has_ov   = (r > l + 0.5f);
            orth_gap = fabsf(bcx - acx);
        }
        if (!ok)
            continue;
        bool better = !best || (has_ov && !best_ov) ||
                      (has_ov == best_ov &&
                       (p_dist < best_p - 0.5f || (fabsf(p_dist - best_p) <= 0.5f && orth_gap < best_orth)));
        if (better) {
            best      = cand;
            best_ov   = has_ov;
            best_p    = p_dist;
            best_orth = orth_gap;
        }
    }
    if (best)
        *out_pane_id = best->pane_id;
    free((void*)leaves);
    return best != nullptr;
}
