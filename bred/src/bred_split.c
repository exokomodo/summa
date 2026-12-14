#include <bred/bred_split.h>
#include <math.h>
#include <stdlib.h>

static float bred_clamp_ratio(float r) {
    if (r < 0.15f)
        return 0.15f;
    if (r > 0.85f)
        return 0.85f;
    return r;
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

    float r = bred_clamp_ratio(node->ratio);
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
    target->ratio      = bred_clamp_ratio(target->ratio + signed_delta);
    return true;
}

static size_t bred_split_count_leaves(const BredSplitNode* node) {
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
        float dx = node->rect.x + floorf(node->rect.w * bred_clamp_ratio(node->ratio));
        if (fabsf(x - dx) <= tol && y >= node->rect.y && y <= node->rect.y + node->rect.h)
            return node;
    } else if (node->dir == BRED_SPLIT_BELOW) {
        float dy = node->rect.y + floorf(node->rect.h * bred_clamp_ratio(node->ratio));
        if (fabsf(y - dy) <= tol && x >= node->rect.x && x <= node->rect.x + node->rect.w)
            return node;
    }
    return nullptr;
}
