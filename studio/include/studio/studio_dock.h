#ifndef STUDIO_STUDIO_DOCK_H
#define STUDIO_STUDIO_DOCK_H

/*
 * studio/studio_dock.h — binary split-tree docking layout with draggable & closeable tabs,
 * edge-split / center-merge drop zones, draggable splitters, maximize/swap/close, presets,
 * and isolated per-pane input routing.
 */

#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    STUDIO_WS_SCENE     = 0,
    STUDIO_WS_BRED      = 1,
    STUDIO_WS_TERMINAL  = 2,
    STUDIO_WS_MODELER   = 3,
    STUDIO_WS_TEXTURE   = 4,
    STUDIO_WS_PIXELART  = 5,
    STUDIO_WS_SFX       = 6,
    STUDIO_WS_DAW       = 7,
    STUDIO_WS_SPITBALL  = 8,
    STUDIO_WS_HIERARCHY = 9,
    STUDIO_WS_ASSETS    = 10,
    STUDIO_WS_COUNT     = 11,
} StudioWorkspaceId;

typedef enum {
    STUDIO_DOCK_EMPTY   = 0,
    STUDIO_DOCK_LEAF    = 1,
    STUDIO_DOCK_SPLIT_H = 2,
    STUDIO_DOCK_SPLIT_V = 3,
} StudioDockNodeKind;

typedef enum {
    STUDIO_DROP_NONE        = 0,
    STUDIO_DROP_CENTER      = 1,
    STUDIO_DROP_LEFT        = 2,
    STUDIO_DROP_RIGHT       = 3,
    STUDIO_DROP_TOP         = 4,
    STUDIO_DROP_BOTTOM      = 5,
    STUDIO_DROP_ROOT_LEFT   = 6,
    STUDIO_DROP_ROOT_RIGHT  = 7,
    STUDIO_DROP_ROOT_TOP    = 8,
    STUDIO_DROP_ROOT_BOTTOM = 9,
} StudioDockDropZone;

enum {
    STUDIO_DOCK_MAX_NODES    = 48,
    STUDIO_DOCK_MAX_TABS     = 16,
    STUDIO_TOOLBAR_H         = 40,
    STUDIO_STATUS_BAR_H      = 24,
    STUDIO_PANE_HEADER_H     = 28,
    STUDIO_SPLITTER_THICK_PX = 6,
};

typedef struct {
    StudioDockNodeKind kind;
    int                parent;
    int                left;
    int                right;
    float              ratio;
    KmRect             splitter_rect;

    int    tabs[STUDIO_DOCK_MAX_TABS];
    size_t tab_count;
    size_t active_tab;
    KmRect rect;
    KmRect header_rect;
    KmRect body_rect;
} StudioDockNode;

typedef struct {
    StudioDockNode nodes[STUDIO_DOCK_MAX_NODES];
    int            root_node;
    int            focused_leaf;
    int            maximized_leaf;
    int            drag_split_node;
    int            capture_leaf;

    bool               tab_drag_pending;
    bool               tab_dragging;
    bool               drag_external;
    int                drag_src_leaf;
    size_t             drag_src_tab;
    int                drag_ws_id;
    float              drag_start_x;
    float              drag_start_y;
    float              drag_cur_x;
    float              drag_cur_y;
    int                drop_target_leaf;
    StudioDockDropZone drop_zone;
    size_t             drop_insert_idx;
    KmRect             drop_preview_rect;

    bool   layout_dirty;
    char   current_layout[64];
    KmRect work_area;
} StudioDockTree;

const char* studio_workspace_short_name(int ws_id);
const char* studio_workspace_key_name(int ws_id);
int         studio_workspace_from_name(const char* name);

void studio_dock_init(StudioDockTree* tree);
bool studio_dock_apply_preset(StudioDockTree* tree, const char* preset_name);
void studio_dock_layout(StudioDockTree* tree, KmRect work_area);

int studio_dock_split_leaf(
    StudioDockTree* tree, int leaf_idx, StudioDockNodeKind split_dir, int new_ws_id, float ratio);
int studio_dock_split_leaf_side(
    StudioDockTree* tree, int leaf_idx, StudioDockNodeKind split_dir, bool new_first, int new_ws_id, float ratio);
int studio_dock_split_root_side(
    StudioDockTree* tree, StudioDockNodeKind split_dir, bool new_first, int new_ws_id, float ratio);
bool studio_dock_close_leaf(StudioDockTree* tree, int leaf_idx);
bool studio_dock_close_tab(StudioDockTree* tree, int leaf_idx, size_t tab_idx);
bool studio_dock_can_close_tab(const StudioDockTree* tree, int leaf_idx);
bool studio_dock_swap_leaves(StudioDockTree* tree, int leaf_a, int leaf_b);
void studio_dock_toggle_maximize(StudioDockTree* tree, int leaf_idx);

bool studio_dock_move_tab(
    StudioDockTree* tree, int src_leaf, size_t src_tab, int dst_leaf, StudioDockDropZone zone, size_t insert_idx);
bool studio_dock_begin_external_drag(StudioDockTree* tree, int ws_id, float start_x, float start_y);
bool studio_dock_dock_workspace(
    StudioDockTree* tree, int ws_id, int dst_leaf, StudioDockDropZone zone, size_t insert_idx);
int  studio_dock_find_unopened_ws(const StudioDockTree* tree, int preferred_start);
bool studio_dock_detach_ws_tab(StudioDockTree* tree, int ws_id);
bool studio_dock_find_ws_location(const StudioDockTree* tree, int ws_id, int* out_leaf, size_t* out_tab);
bool studio_dock_consume_dirty(StudioDockTree* tree);
void studio_dock_compass_rects(
    KmRect body_rect, KmRect* out_center, KmRect* out_left, KmRect* out_right, KmRect* out_top, KmRect* out_bottom);
void studio_dock_header_buttons(
    const StudioDockTree* tree, int leaf_idx, KmRect* out_split, KmRect* out_max, KmRect* out_close);
void studio_dock_cancel_tab_drag(StudioDockTree* tree);

bool studio_dock_tab_rect(
    const StudioDockTree* tree, int leaf_idx, size_t tab_idx, KmRect* out_tab, KmRect* out_close);

int  studio_dock_focus_workspace(StudioDockTree* tree, int ws_id);
int  studio_dock_visible_leaves(const StudioDockTree* tree, int* out_leaves, size_t cap);
int  studio_dock_leaf_active_ws(const StudioDockTree* tree, int leaf_idx);
bool studio_dock_is_ws_visible(const StudioDockTree* tree, int ws_id, KmRect* out_body_rect);
bool studio_dock_is_ws_open(const StudioDockTree* tree, int ws_id);

void studio_dock_route_input(const StudioDockTree* tree,
                             const KmInputState*   global_in,
                             int                   leaf_idx,
                             bool                  overlay_blocks_pointer,
                             KmInputState*         out_in);

void studio_dock_handle_pointer(StudioDockTree*     tree,
                                const KmInputState* in,
                                bool                overlay_blocks_pointer,
                                int*                out_split_leaf,
                                int*                out_close_leaf,
                                int*                out_max_leaf);

#endif /* STUDIO_STUDIO_DOCK_H */
