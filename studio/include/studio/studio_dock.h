#ifndef STUDIO_STUDIO_DOCK_H
#define STUDIO_STUDIO_DOCK_H

/*
 * studio/studio_dock.h — binary split-tree docking layout with tabbed leaves,
 * draggable splitters, maximize/swap/close, presets, and isolated per-pane input routing.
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
    STUDIO_WS_SIMPLOGIC = 9,
    STUDIO_WS_COUNT     = 10,
} StudioWorkspaceId;

typedef enum {
    STUDIO_DOCK_EMPTY   = 0,
    STUDIO_DOCK_LEAF    = 1,
    STUDIO_DOCK_SPLIT_H = 2,
    STUDIO_DOCK_SPLIT_V = 3,
} StudioDockNodeKind;

enum {
    STUDIO_DOCK_MAX_NODES    = 32,
    STUDIO_DOCK_MAX_TABS     = 12,
    STUDIO_TOOLBAR_H         = 40,
    STUDIO_PANE_HEADER_H     = 26,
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
    char           current_layout[64];
    KmRect         work_area;
} StudioDockTree;

const char* studio_workspace_short_name(int ws_id);
int         studio_workspace_from_name(const char* name);

void studio_dock_init(StudioDockTree* tree);
bool studio_dock_apply_preset(StudioDockTree* tree, const char* preset_name);
void studio_dock_layout(StudioDockTree* tree, KmRect work_area);

int studio_dock_split_leaf(
    StudioDockTree* tree, int leaf_idx, StudioDockNodeKind split_dir, int new_ws_id, float ratio);
bool studio_dock_close_leaf(StudioDockTree* tree, int leaf_idx);
bool studio_dock_swap_leaves(StudioDockTree* tree, int leaf_a, int leaf_b);
void studio_dock_toggle_maximize(StudioDockTree* tree, int leaf_idx);

int  studio_dock_focus_workspace(StudioDockTree* tree, int ws_id);
int  studio_dock_visible_leaves(const StudioDockTree* tree, int* out_leaves, size_t cap);
int  studio_dock_leaf_active_ws(const StudioDockTree* tree, int leaf_idx);
bool studio_dock_is_ws_visible(const StudioDockTree* tree, int ws_id, KmRect* out_body_rect);

void studio_dock_route_input(const StudioDockTree* tree,
                             const KmInputState*   global_in,
                             int                   leaf_idx,
                             KmInputState*         out_in);

void studio_dock_handle_pointer(StudioDockTree*     tree,
                                const KmInputState* in,
                                bool                toolbar_consumed,
                                int*                out_split_leaf,
                                int*                out_close_leaf,
                                int*                out_max_leaf);

#endif /* STUDIO_STUDIO_DOCK_H */
