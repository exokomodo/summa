#ifndef BRED_BRED_SPLIT_H
#define BRED_BRED_SPLIT_H

/*
 * bred/bred_split.h — binary split tree and per-pane cursor/viewport state.
 */

#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    BRED_SPLIT_LEAF = 0,
    BRED_SPLIT_BELOW, /* stacked top/bottom (C-x 2) */
    BRED_SPLIT_RIGHT, /* side-by-side (C-x 3) */
} BredSplitDir;

/* Edge of the frame a side window is docked to; BRED_SIDE_NONE is an ordinary window. */
typedef enum {
    BRED_SIDE_NONE = 0,
    BRED_SIDE_LEFT,
    BRED_SIDE_RIGHT,
    BRED_SIDE_TOP,
    BRED_SIDE_BOTTOM,
} BredSide;

typedef struct {
    size_t   id;
    size_t   buffer_idx;
    size_t   cursor_line;
    size_t   cursor_col;
    size_t   goal_col;
    size_t   scroll_line;
    size_t   scroll_col;
    bool     mark_active;
    bool     mark_from_shift;
    size_t   mark_line;
    size_t   mark_col;
    bool     ensure_cursor_visible;
    KmRect   rect;
    float    gutter_w;
    size_t   visible_lines;
    size_t   visible_cols;
    BredSide side;
} BredPane;

typedef struct BredSplitNode {
    BredSplitDir          dir;
    BredSide              dock; /* set when the child on that side is a docked leaf */
    float                 ratio;
    size_t                pane_id;
    struct BredSplitNode* first;
    struct BredSplitNode* second;
    KmRect                rect;
} BredSplitNode;

BredSplitNode* bred_split_make_leaf(size_t pane_id);
void           bred_split_free(BredSplitNode* node);

bool bred_split_leaf(BredSplitNode* root, size_t target_pane_id, BredSplitDir dir, size_t new_pane_id);
bool bred_split_delete_leaf(BredSplitNode** root_ptr, size_t target_pane_id, size_t* out_fallback_pane_id);
bool bred_split_keep_only(BredSplitNode** root_ptr, size_t keep_pane_id);

/* Docked leaves wrap the root, so everything else lives in one subtree: the main area. Pass bred_split_main() to the
 * functions here to confine them to it. */
bool            bred_split_dock(BredSplitNode** root_ptr, BredSide side, size_t new_pane_id);
BredSplitNode*  bred_split_dock_node(BredSplitNode* root, BredSide side);
BredSplitNode** bred_split_main(BredSplitNode** root_ptr);
size_t          bred_split_count_leaves(const BredSplitNode* node);
/* The split whose direct child is that pane's leaf, or null when the pane is the root or absent. */
BredSplitNode* bred_split_parent(BredSplitNode* node, size_t pane_id);

void           bred_split_layout(BredSplitNode* node, KmRect area, BredPane* panes, size_t pane_count);
size_t         bred_split_collect_order(const BredSplitNode* node, size_t* out_ids, size_t cap);
bool           bred_split_resize(BredSplitNode* root, size_t active_pane_id, BredSplitDir axis, float delta);
void           bred_split_balance(BredSplitNode* node);
BredSplitNode* bred_split_hit_divider(BredSplitNode* node, float x, float y, float tol);
/* The limits a divider drag or layout keeps node's ratio within: tighter for ordinary splits than for side windows. */
float bred_split_clamp_node_ratio(const BredSplitNode* node, float r);
bool  bred_split_swap_panes(BredSplitNode* root, size_t pane_a, size_t pane_b);
bool  bred_split_rotate_panes(BredSplitNode* root, bool reverse);
bool  bred_split_transpose_parent(BredSplitNode* root, size_t pane_id);
bool  bred_split_find_neighbor(const BredSplitNode* root, size_t active_pane_id, int dx, int dy, size_t* out_pane_id);

#endif /* BRED_BRED_SPLIT_H */
