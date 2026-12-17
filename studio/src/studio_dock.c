#include <math.h>
#include <stdio.h>
#include <string.h>
#include <studio/studio_dock.h>

const char* studio_workspace_short_name(int ws_id) {
    static const char* const NAMES[STUDIO_WS_COUNT] = {
        "Scene", "Bred", "Terminal", "Modeler", "Texture", "PixelArt", "SFX", "DAW", "Physics", "Hierarchy", "Assets"};
    if (ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return "Pane";
    return NAMES[ws_id];
}

const char* studio_workspace_key_name(int ws_id) {
    static const char* const KEYS[STUDIO_WS_COUNT] = {"scene",
                                                      "bred",
                                                      "terminal",
                                                      "modeler",
                                                      "texture",
                                                      "pixelart",
                                                      "sfx",
                                                      "daw",
                                                      "spitball",
                                                      "hierarchy",
                                                      "assets"};
    if (ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return "unknown";
    return KEYS[ws_id];
}

int studio_workspace_from_name(const char* name) {
    if (!name || !*name)
        return -1;
    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        if (strcmp(name, studio_workspace_key_name(i)) == 0)
            return i;
    }
    if (strcmp(name, "physics") == 0)
        return STUDIO_WS_SPITBALL;
    if (strcmp(name, "code") == 0)
        return STUDIO_WS_BRED;
    if (strcmp(name, "term") == 0)
        return STUDIO_WS_TERMINAL;
    if (strcmp(name, "scene-graph") == 0 || strcmp(name, "scenegraph") == 0 || strcmp(name, "inspector") == 0 ||
        strcmp(name, "outliner") == 0)
        return STUDIO_WS_HIERARCHY;
    if (strcmp(name, "browser") == 0 || strcmp(name, "content") == 0 || strcmp(name, "files") == 0 ||
        strcmp(name, "project") == 0)
        return STUDIO_WS_ASSETS;
    return -1;
}

static int dock_alloc_node(StudioDockTree* tree) {
    for (int i = 0; i < STUDIO_DOCK_MAX_NODES; ++i) {
        if (tree->nodes[i].kind == STUDIO_DOCK_EMPTY) {
            memset(&tree->nodes[i], 0, sizeof(tree->nodes[i]));
            tree->nodes[i].parent = -1;
            tree->nodes[i].left   = -1;
            tree->nodes[i].right  = -1;
            tree->nodes[i].ratio  = 0.5f;
            return i;
        }
    }
    return -1;
}

static int dock_make_leaf(StudioDockTree* tree, int parent, const int* tabs, size_t tab_count, size_t active_tab) {
    int idx = dock_alloc_node(tree);
    if (idx < 0)
        return -1;
    StudioDockNode* n = &tree->nodes[idx];
    n->kind           = STUDIO_DOCK_LEAF;
    n->parent         = parent;
    n->tab_count      = tab_count < STUDIO_DOCK_MAX_TABS ? tab_count : STUDIO_DOCK_MAX_TABS;
    for (size_t i = 0; i < n->tab_count; ++i)
        n->tabs[i] = tabs[i];
    n->active_tab = (active_tab < n->tab_count) ? active_tab : 0u;
    return idx;
}

static int dock_make_split(StudioDockTree* tree, int parent, StudioDockNodeKind kind, float ratio) {
    int idx = dock_alloc_node(tree);
    if (idx < 0)
        return -1;
    tree->nodes[idx].kind   = kind;
    tree->nodes[idx].parent = parent;
    tree->nodes[idx].ratio  = ratio;
    return idx;
}

static void dock_clear_drag(StudioDockTree* tree) {
    tree->tab_drag_pending  = false;
    tree->tab_dragging      = false;
    tree->drag_external     = false;
    tree->drag_src_leaf     = -1;
    tree->drag_src_tab      = 0u;
    tree->drag_ws_id        = -1;
    tree->drop_target_leaf  = -1;
    tree->drop_zone         = STUDIO_DROP_NONE;
    tree->drop_insert_idx   = 0u;
    tree->drop_preview_rect = (KmRect){0};
}

void studio_dock_init(StudioDockTree* tree) {
    if (!tree)
        return;
    studio_dock_apply_preset(tree, "engine");
}

bool studio_dock_apply_preset(StudioDockTree* tree, const char* preset_name) {
    if (!tree)
        return false;
    const char* name    = (preset_name && *preset_name) ? preset_name : "engine";
    KmRect      prev_wa = tree->work_area;

    memset(tree, 0, sizeof(*tree));
    tree->root_node       = -1;
    tree->focused_leaf    = -1;
    tree->maximized_leaf  = -1;
    tree->drag_split_node = -1;
    tree->capture_leaf    = -1;
    tree->work_area       = prev_wa;
    dock_clear_drag(tree);
    snprintf(tree->current_layout, sizeof(tree->current_layout), "%.63s", name);

    if (strcmp(name, "quad") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_V, 0.52f);
        int       top           = dock_make_split(tree, root, STUDIO_DOCK_SPLIT_H, 0.50f);
        int       bot           = dock_make_split(tree, root, STUDIO_DOCK_SPLIT_H, 0.50f);
        const int tl            = STUDIO_WS_SCENE;
        const int tr            = STUDIO_WS_BRED;
        const int bl            = STUDIO_WS_MODELER;
        const int br            = STUDIO_WS_TEXTURE;
        tree->nodes[root].left  = top;
        tree->nodes[root].right = bot;
        tree->nodes[top].left   = dock_make_leaf(tree, top, &tl, 1u, 0u);
        tree->nodes[top].right  = dock_make_leaf(tree, top, &tr, 1u, 0u);
        tree->nodes[bot].left   = dock_make_leaf(tree, bot, &bl, 1u, 0u);
        tree->nodes[bot].right  = dock_make_leaf(tree, bot, &br, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[top].left;
    } else if (strcmp(name, "code+term") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_V, 0.62f);
        const int top_w         = STUDIO_WS_BRED;
        const int bot_w         = STUDIO_WS_TERMINAL;
        tree->nodes[root].left  = dock_make_leaf(tree, root, &top_w, 1u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, &bot_w, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "modeler+texture") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.55f);
        const int left_w        = STUDIO_WS_MODELER;
        const int right_w       = STUDIO_WS_TEXTURE;
        tree->nodes[root].left  = dock_make_leaf(tree, root, &left_w, 1u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, &right_w, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "pixelart+scene") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.50f);
        const int left_w        = STUDIO_WS_PIXELART;
        const int right_w       = STUDIO_WS_SCENE;
        tree->nodes[root].left  = dock_make_leaf(tree, root, &left_w, 1u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, &right_w, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "daw+sfx") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.58f);
        const int left_w        = STUDIO_WS_DAW;
        const int right_w       = STUDIO_WS_SFX;
        tree->nodes[root].left  = dock_make_leaf(tree, root, &left_w, 1u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, &right_w, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "starter") == 0 || strcmp(name, "scene+code") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.54f);
        const int left_w        = STUDIO_WS_SCENE;
        const int right_w       = STUDIO_WS_BRED;
        tree->nodes[root].left  = dock_make_leaf(tree, root, &left_w, 1u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, &right_w, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else {
        bool valid = (strcmp(name, "engine") == 0 || strcmp(name, "classic") == 0 || strcmp(name, "default") == 0);
        snprintf(tree->current_layout, sizeof(tree->current_layout), "engine");
        int       root              = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.75f);
        int       left_col          = dock_make_split(tree, root, STUDIO_DOCK_SPLIT_V, 0.70f);
        const int mid_tabs[2]       = {STUDIO_WS_SCENE, STUDIO_WS_BRED};
        const int bot_tabs[2]       = {STUDIO_WS_ASSETS, STUDIO_WS_TERMINAL};
        const int right_tabs[1]     = {STUDIO_WS_HIERARCHY};
        tree->nodes[root].left      = left_col;
        tree->nodes[root].right     = dock_make_leaf(tree, root, right_tabs, 1u, 0u);
        tree->nodes[left_col].left  = dock_make_leaf(tree, left_col, mid_tabs, 2u, 0u);
        tree->nodes[left_col].right = dock_make_leaf(tree, left_col, bot_tabs, 2u, 0u);
        tree->root_node             = root;
        tree->focused_leaf          = tree->nodes[left_col].left;
        tree->layout_dirty          = true;
        if (prev_wa.w > 1.0f && prev_wa.h > 1.0f)
            studio_dock_layout(tree, prev_wa);
        return valid;
    }
    tree->layout_dirty = true;
    if (prev_wa.w > 1.0f && prev_wa.h > 1.0f)
        studio_dock_layout(tree, prev_wa);
    return true;
}

static void dock_layout_node(StudioDockTree* tree, int idx, KmRect rect) {
    if (idx < 0 || idx >= STUDIO_DOCK_MAX_NODES)
        return;
    StudioDockNode* n = &tree->nodes[idx];
    n->rect           = rect;
    if (n->kind == STUDIO_DOCK_LEAF) {
        float hh       = (float)STUDIO_PANE_HEADER_H;
        n->header_rect = (KmRect){rect.x, rect.y, rect.w, hh};
        float bh       = rect.h - hh;
        if (bh < 1.0f)
            bh = 1.0f;
        n->body_rect = (KmRect){rect.x, rect.y + hh, rect.w, bh};
        return;
    }

    float r = n->ratio;
    if (r < 0.15f)
        r = 0.15f;
    if (r > 0.85f)
        r = 0.85f;
    n->ratio = r;
    float sp = (float)STUDIO_SPLITTER_THICK_PX;

    if (n->kind == STUDIO_DOCK_SPLIT_H) {
        float min_sz = rect.w * 0.15f;
        if (min_sz > 40.0f)
            min_sz = 40.0f;
        float lw = floorf((rect.w - sp) * r);
        if (lw < min_sz)
            lw = min_sz;
        float rw = rect.w - sp - lw;
        if (rw < min_sz) {
            rw = min_sz;
            lw = rect.w - sp - rw;
        }
        if (lw < 1.0f)
            lw = 1.0f;
        if (rw < 1.0f)
            rw = 1.0f;
        n->splitter_rect = (KmRect){rect.x + lw, rect.y, sp, rect.h};
        dock_layout_node(tree, n->left, (KmRect){rect.x, rect.y, lw, rect.h});
        dock_layout_node(tree, n->right, (KmRect){rect.x + lw + sp, rect.y, rw, rect.h});
    } else if (n->kind == STUDIO_DOCK_SPLIT_V) {
        float min_sz = rect.h * 0.15f;
        if (min_sz > 40.0f)
            min_sz = 40.0f;
        float th = floorf((rect.h - sp) * r);
        if (th < min_sz)
            th = min_sz;
        float bh = rect.h - sp - th;
        if (bh < min_sz) {
            bh = min_sz;
            th = rect.h - sp - bh;
        }
        if (th < 1.0f)
            th = 1.0f;
        if (bh < 1.0f)
            bh = 1.0f;
        n->splitter_rect = (KmRect){rect.x, rect.y + th, rect.w, sp};
        dock_layout_node(tree, n->left, (KmRect){rect.x, rect.y, rect.w, th});
        dock_layout_node(tree, n->right, (KmRect){rect.x, rect.y + th + sp, rect.w, bh});
    }
}

void studio_dock_layout(StudioDockTree* tree, KmRect work_area) {
    if (!tree || tree->root_node < 0)
        return;
    tree->work_area = work_area;
    if (tree->maximized_leaf >= 0 && tree->maximized_leaf < STUDIO_DOCK_MAX_NODES &&
        tree->nodes[tree->maximized_leaf].kind == STUDIO_DOCK_LEAF) {
        StudioDockNode* m = &tree->nodes[tree->maximized_leaf];
        m->rect           = work_area;
        m->header_rect    = (KmRect){work_area.x, work_area.y, work_area.w, (float)STUDIO_PANE_HEADER_H};
        float bh          = work_area.h - (float)STUDIO_PANE_HEADER_H;
        m->body_rect =
            (KmRect){work_area.x, work_area.y + (float)STUDIO_PANE_HEADER_H, work_area.w, bh > 1.0f ? bh : 1.0f};
        return;
    }
    dock_layout_node(tree, tree->root_node, work_area);
}

int studio_dock_split_leaf_side(
    StudioDockTree* tree, int leaf_idx, StudioDockNodeKind split_dir, bool new_first, int new_ws_id, float ratio) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return -1;
    if (tree->nodes[leaf_idx].kind != STUDIO_DOCK_LEAF)
        return -1;
    if (split_dir != STUDIO_DOCK_SPLIT_H && split_dir != STUDIO_DOCK_SPLIT_V)
        return -1;

    int new_split = dock_make_split(tree, tree->nodes[leaf_idx].parent, split_dir, ratio);
    if (new_split < 0)
        return -1;
    int ws       = (new_ws_id >= 0 && new_ws_id < STUDIO_WS_COUNT) ? new_ws_id : STUDIO_WS_TERMINAL;
    int new_leaf = dock_make_leaf(tree, new_split, &ws, 1u, 0u);
    if (new_leaf < 0) {
        tree->nodes[new_split].kind = STUDIO_DOCK_EMPTY;
        return -1;
    }

    int parent = tree->nodes[leaf_idx].parent;
    if (parent < 0) {
        tree->root_node = new_split;
    } else if (tree->nodes[parent].left == leaf_idx) {
        tree->nodes[parent].left = new_split;
    } else {
        tree->nodes[parent].right = new_split;
    }

    tree->nodes[new_split].left  = new_first ? new_leaf : leaf_idx;
    tree->nodes[new_split].right = new_first ? leaf_idx : new_leaf;
    tree->nodes[leaf_idx].parent = new_split;
    tree->maximized_leaf         = -1;
    tree->focused_leaf           = new_leaf;
    tree->layout_dirty           = true;
    return new_leaf;
}

int studio_dock_split_root_side(
    StudioDockTree* tree, StudioDockNodeKind split_dir, bool new_first, int new_ws_id, float ratio) {
    if (!tree || tree->root_node < 0 || tree->root_node >= STUDIO_DOCK_MAX_NODES)
        return -1;
    if (split_dir != STUDIO_DOCK_SPLIT_H && split_dir != STUDIO_DOCK_SPLIT_V)
        return -1;

    int old_root  = tree->root_node;
    int new_split = dock_make_split(tree, -1, split_dir, ratio);
    if (new_split < 0)
        return -1;
    int ws       = (new_ws_id >= 0 && new_ws_id < STUDIO_WS_COUNT) ? new_ws_id : STUDIO_WS_TERMINAL;
    int new_leaf = dock_make_leaf(tree, new_split, &ws, 1u, 0u);
    if (new_leaf < 0) {
        tree->nodes[new_split].kind = STUDIO_DOCK_EMPTY;
        return -1;
    }

    tree->nodes[new_split].left  = new_first ? new_leaf : old_root;
    tree->nodes[new_split].right = new_first ? old_root : new_leaf;
    tree->nodes[old_root].parent = new_split;
    tree->root_node              = new_split;
    tree->maximized_leaf         = -1;
    tree->focused_leaf           = new_leaf;
    tree->layout_dirty           = true;
    return new_leaf;
}

int studio_dock_split_leaf(
    StudioDockTree* tree, int leaf_idx, StudioDockNodeKind split_dir, int new_ws_id, float ratio) {
    return studio_dock_split_leaf_side(tree, leaf_idx, split_dir, false, new_ws_id, ratio);
}

static int dock_first_leaf(const StudioDockTree* tree, int idx) {
    if (idx < 0 || idx >= STUDIO_DOCK_MAX_NODES)
        return -1;
    const StudioDockNode* n = &tree->nodes[idx];
    if (n->kind == STUDIO_DOCK_LEAF)
        return idx;
    if (n->kind == STUDIO_DOCK_SPLIT_H || n->kind == STUDIO_DOCK_SPLIT_V) {
        int l = dock_first_leaf(tree, n->left);
        if (l >= 0)
            return l;
        return dock_first_leaf(tree, n->right);
    }
    return -1;
}

bool studio_dock_close_leaf(StudioDockTree* tree, int leaf_idx) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return false;
    if (tree->nodes[leaf_idx].kind != STUDIO_DOCK_LEAF)
        return false;
    int parent = tree->nodes[leaf_idx].parent;
    if (parent < 0)
        return false;

    int sibling = (tree->nodes[parent].left == leaf_idx) ? tree->nodes[parent].right : tree->nodes[parent].left;
    int grand   = tree->nodes[parent].parent;

    tree->nodes[sibling].parent = grand;
    if (grand < 0) {
        tree->root_node = sibling;
    } else if (tree->nodes[grand].left == parent) {
        tree->nodes[grand].left = sibling;
    } else {
        tree->nodes[grand].right = sibling;
    }

    tree->nodes[leaf_idx].kind = STUDIO_DOCK_EMPTY;
    tree->nodes[parent].kind   = STUDIO_DOCK_EMPTY;
    if (tree->maximized_leaf == leaf_idx)
        tree->maximized_leaf = -1;
    if (tree->capture_leaf == leaf_idx)
        tree->capture_leaf = -1;
    if (tree->focused_leaf < 0 || tree->focused_leaf >= STUDIO_DOCK_MAX_NODES || tree->focused_leaf == leaf_idx ||
        tree->nodes[tree->focused_leaf].kind != STUDIO_DOCK_LEAF) {
        tree->focused_leaf = dock_first_leaf(tree, tree->root_node);
    }
    tree->layout_dirty = true;
    return true;
}

bool studio_dock_can_close_tab(const StudioDockTree* tree, int leaf_idx) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return false;
    const StudioDockNode* lf = &tree->nodes[leaf_idx];
    if (lf->kind != STUDIO_DOCK_LEAF)
        return false;
    return lf->tab_count > 1u || lf->parent >= 0;
}

static void dock_remove_tab_idx(StudioDockNode* lf, size_t tab_idx) {
    if (!lf || tab_idx >= lf->tab_count || lf->tab_count == 0u)
        return;
    for (size_t i = tab_idx; i + 1u < lf->tab_count; ++i)
        lf->tabs[i] = lf->tabs[i + 1u];
    lf->tab_count--;
    if (lf->tab_count == 0u)
        lf->active_tab = 0u;
    else if (lf->active_tab >= lf->tab_count)
        lf->active_tab = lf->tab_count - 1u;
}

bool studio_dock_close_tab(StudioDockTree* tree, int leaf_idx, size_t tab_idx) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return false;
    StudioDockNode* lf = &tree->nodes[leaf_idx];
    if (lf->kind != STUDIO_DOCK_LEAF || tab_idx >= lf->tab_count)
        return false;
    if (lf->tab_count <= 1u) {
        return studio_dock_close_leaf(tree, leaf_idx);
    }
    dock_remove_tab_idx(lf, tab_idx);
    tree->focused_leaf = leaf_idx;
    tree->layout_dirty = true;
    return true;
}

bool studio_dock_swap_leaves(StudioDockTree* tree, int leaf_a, int leaf_b) {
    if (!tree || leaf_a < 0 || leaf_b < 0 || leaf_a >= STUDIO_DOCK_MAX_NODES || leaf_b >= STUDIO_DOCK_MAX_NODES ||
        leaf_a == leaf_b)
        return false;
    StudioDockNode* a = &tree->nodes[leaf_a];
    StudioDockNode* b = &tree->nodes[leaf_b];
    if (a->kind != STUDIO_DOCK_LEAF || b->kind != STUDIO_DOCK_LEAF)
        return false;
    int    tmp_tabs[STUDIO_DOCK_MAX_TABS];
    size_t tmp_cnt    = a->tab_count;
    size_t tmp_active = a->active_tab;
    memcpy(tmp_tabs, a->tabs, sizeof(tmp_tabs));
    memcpy(a->tabs, b->tabs, sizeof(a->tabs));
    a->tab_count  = b->tab_count;
    a->active_tab = b->active_tab;
    memcpy(b->tabs, tmp_tabs, sizeof(b->tabs));
    b->tab_count       = tmp_cnt;
    b->active_tab      = tmp_active;
    tree->layout_dirty = true;
    return true;
}

void studio_dock_toggle_maximize(StudioDockTree* tree, int leaf_idx) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return;
    if (tree->nodes[leaf_idx].kind != STUDIO_DOCK_LEAF)
        return;
    if (tree->maximized_leaf == leaf_idx)
        tree->maximized_leaf = -1;
    else
        tree->maximized_leaf = leaf_idx;
    tree->focused_leaf = leaf_idx;
    tree->layout_dirty = true;
}

static bool dock_zone_to_split(StudioDockDropZone zone, StudioDockNodeKind* out_dir, bool* out_new_first) {
    switch (zone) {
    case STUDIO_DROP_LEFT:
    case STUDIO_DROP_ROOT_LEFT:
        *out_dir       = STUDIO_DOCK_SPLIT_H;
        *out_new_first = true;
        return true;
    case STUDIO_DROP_RIGHT:
    case STUDIO_DROP_ROOT_RIGHT:
        *out_dir       = STUDIO_DOCK_SPLIT_H;
        *out_new_first = false;
        return true;
    case STUDIO_DROP_TOP:
    case STUDIO_DROP_ROOT_TOP:
        *out_dir       = STUDIO_DOCK_SPLIT_V;
        *out_new_first = true;
        return true;
    case STUDIO_DROP_BOTTOM:
    case STUDIO_DROP_ROOT_BOTTOM:
        *out_dir       = STUDIO_DOCK_SPLIT_V;
        *out_new_first = false;
        return true;
    default:
        return false;
    }
}

static bool dock_is_root_zone(StudioDockDropZone zone) {
    return zone == STUDIO_DROP_ROOT_LEFT || zone == STUDIO_DROP_ROOT_RIGHT || zone == STUDIO_DROP_ROOT_TOP ||
           zone == STUDIO_DROP_ROOT_BOTTOM;
}

bool studio_dock_move_tab(
    StudioDockTree* tree, int src_leaf, size_t src_tab, int dst_leaf, StudioDockDropZone zone, size_t insert_idx) {
    if (!tree || src_leaf < 0 || src_leaf >= STUDIO_DOCK_MAX_NODES || zone == STUDIO_DROP_NONE)
        return false;
    StudioDockNode* src = &tree->nodes[src_leaf];
    if (src->kind != STUDIO_DOCK_LEAF || src_tab >= src->tab_count)
        return false;

    int ws_id = src->tabs[src_tab];

    if (dock_is_root_zone(zone)) {
        StudioDockNodeKind dir       = STUDIO_DOCK_SPLIT_H;
        bool               new_first = false;
        if (!dock_zone_to_split(zone, &dir, &new_first))
            return false;
        if (src_leaf == tree->root_node && src->tab_count <= 1u)
            return false;
        bool close_src = (src->tab_count <= 1u);
        int  new_leaf  = studio_dock_split_root_side(tree, dir, new_first, ws_id, new_first ? 0.25f : 0.75f);
        if (new_leaf < 0)
            return false;
        if (close_src)
            studio_dock_close_leaf(tree, src_leaf);
        else
            dock_remove_tab_idx(src, src_tab);
        tree->focused_leaf = new_leaf;
        tree->layout_dirty = true;
        return true;
    }

    if (dst_leaf < 0 || dst_leaf >= STUDIO_DOCK_MAX_NODES)
        return false;
    StudioDockNode* dst = &tree->nodes[dst_leaf];
    if (dst->kind != STUDIO_DOCK_LEAF)
        return false;

    if (src_leaf == dst_leaf) {
        if (zone == STUDIO_DROP_CENTER) {
            if (src->tab_count <= 1u)
                return false;
            size_t target = insert_idx;
            if (target > src_tab && target > 0u)
                target--;
            dock_remove_tab_idx(src, src_tab);
            if (target > src->tab_count)
                target = src->tab_count;
            for (size_t i = src->tab_count; i > target; --i)
                src->tabs[i] = src->tabs[i - 1u];
            src->tabs[target] = ws_id;
            src->tab_count++;
            src->active_tab    = target;
            tree->focused_leaf = src_leaf;
            tree->layout_dirty = true;
            return true;
        }
        StudioDockNodeKind dir       = STUDIO_DOCK_SPLIT_H;
        bool               new_first = false;
        if (!dock_zone_to_split(zone, &dir, &new_first) || src->tab_count <= 1u)
            return false;
        dock_remove_tab_idx(src, src_tab);
        return studio_dock_split_leaf_side(tree, src_leaf, dir, new_first, ws_id, 0.5f) >= 0;
    }

    /* Moving between two different leaves */
    bool close_src_leaf = (src->tab_count <= 1u);
    if (zone == STUDIO_DROP_CENTER) {
        size_t existing = dst->tab_count;
        for (size_t i = 0; i < dst->tab_count; ++i) {
            if (dst->tabs[i] == ws_id) {
                existing = i;
                break;
            }
        }
        if (existing < dst->tab_count) {
            dst->active_tab = existing;
        } else {
            if (dst->tab_count >= STUDIO_DOCK_MAX_TABS)
                return false;
            size_t target = insert_idx <= dst->tab_count ? insert_idx : dst->tab_count;
            for (size_t i = dst->tab_count; i > target; --i)
                dst->tabs[i] = dst->tabs[i - 1u];
            dst->tabs[target] = ws_id;
            dst->tab_count++;
            dst->active_tab = target;
        }
        if (close_src_leaf)
            studio_dock_close_leaf(tree, src_leaf);
        else
            dock_remove_tab_idx(src, src_tab);
        tree->focused_leaf = dst_leaf;
        tree->layout_dirty = true;
        return true;
    }

    StudioDockNodeKind dir       = STUDIO_DOCK_SPLIT_H;
    bool               new_first = false;
    if (!dock_zone_to_split(zone, &dir, &new_first))
        return false;
    int new_leaf = studio_dock_split_leaf_side(tree, dst_leaf, dir, new_first, ws_id, 0.5f);
    if (new_leaf < 0)
        return false;
    if (close_src_leaf)
        studio_dock_close_leaf(tree, src_leaf);
    else
        dock_remove_tab_idx(src, src_tab);
    tree->focused_leaf = new_leaf;
    tree->layout_dirty = true;
    return true;
}

bool studio_dock_dock_workspace(
    StudioDockTree* tree, int ws_id, int dst_leaf, StudioDockDropZone zone, size_t insert_idx) {
    if (!tree || ws_id < 0 || ws_id >= STUDIO_WS_COUNT || zone == STUDIO_DROP_NONE)
        return false;

    int    old_leaf = -1;
    size_t old_tab  = 0u;
    if (studio_dock_find_ws_location(tree, ws_id, &old_leaf, &old_tab)) {
        if (old_leaf == dst_leaf && zone == STUDIO_DROP_CENTER && tree->nodes[old_leaf].tab_count == 1u) {
            tree->focused_leaf = old_leaf;
            return true;
        }
        return studio_dock_move_tab(tree, old_leaf, old_tab, dst_leaf, zone, insert_idx);
    }

    if (dock_is_root_zone(zone)) {
        StudioDockNodeKind dir       = STUDIO_DOCK_SPLIT_H;
        bool               new_first = false;
        if (!dock_zone_to_split(zone, &dir, &new_first))
            return false;
        return studio_dock_split_root_side(tree, dir, new_first, ws_id, new_first ? 0.25f : 0.75f) >= 0;
    }

    if (dst_leaf < 0 || dst_leaf >= STUDIO_DOCK_MAX_NODES || tree->nodes[dst_leaf].kind != STUDIO_DOCK_LEAF)
        return false;

    StudioDockNode* dst = &tree->nodes[dst_leaf];
    if (zone == STUDIO_DROP_CENTER) {
        if (dst->tab_count >= STUDIO_DOCK_MAX_TABS)
            return false;
        size_t target = insert_idx <= dst->tab_count ? insert_idx : dst->tab_count;
        for (size_t i = dst->tab_count; i > target; --i)
            dst->tabs[i] = dst->tabs[i - 1u];
        dst->tabs[target] = ws_id;
        dst->tab_count++;
        dst->active_tab    = target;
        tree->focused_leaf = dst_leaf;
        tree->layout_dirty = true;
        return true;
    }

    StudioDockNodeKind dir       = STUDIO_DOCK_SPLIT_H;
    bool               new_first = false;
    if (!dock_zone_to_split(zone, &dir, &new_first))
        return false;
    return studio_dock_split_leaf_side(tree, dst_leaf, dir, new_first, ws_id, 0.5f) >= 0;
}

static void dock_compute_drop_target(StudioDockTree* tree, float mx, float my);

bool studio_dock_begin_external_drag(StudioDockTree* tree, int ws_id, float start_x, float start_y) {
    if (!tree || ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return false;
    if (tree->maximized_leaf >= 0) {
        tree->maximized_leaf = -1;
        if (tree->work_area.w > 1.0f && tree->work_area.h > 1.0f)
            studio_dock_layout(tree, tree->work_area);
    }
    tree->tab_drag_pending = false;
    tree->tab_dragging     = true;
    tree->drag_external    = true;
    tree->drag_src_leaf    = -1;
    tree->drag_src_tab     = 0u;
    tree->drag_ws_id       = ws_id;
    tree->drag_start_x     = start_x;
    tree->drag_start_y     = start_y;
    tree->drag_cur_x       = start_x;
    tree->drag_cur_y       = start_y;
    dock_compute_drop_target(tree, start_x, start_y);
    return true;
}

void studio_dock_cancel_tab_drag(StudioDockTree* tree) {
    if (tree)
        dock_clear_drag(tree);
}

int studio_dock_find_unopened_ws(const StudioDockTree* tree, int preferred_start) {
    if (!tree)
        return -1;
    int start = (preferred_start >= 0 && preferred_start < STUDIO_WS_COUNT) ? preferred_start : 0;
    for (int step = 0; step < STUDIO_WS_COUNT; ++step) {
        int w = (start + step) % STUDIO_WS_COUNT;
        if (!studio_dock_is_ws_open(tree, w))
            return w;
    }
    return -1;
}

static void dock_collect_leaves(const StudioDockTree* tree, int idx, int* out, size_t cap, int* count);

bool studio_dock_detach_ws_tab(StudioDockTree* tree, int ws_id) {
    if (!tree || ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return false;
    int all_leaves[STUDIO_DOCK_MAX_NODES];
    int n = 0;
    dock_collect_leaves(tree, tree->root_node, all_leaves, STUDIO_DOCK_MAX_NODES, &n);
    for (int i = 0; i < n; ++i) {
        const StudioDockNode* lf = &tree->nodes[all_leaves[i]];
        for (size_t t = 0; t < lf->tab_count; ++t) {
            if (lf->tabs[t] == ws_id) {
                return studio_dock_close_tab(tree, all_leaves[i], t);
            }
        }
    }
    return false;
}

void studio_dock_header_buttons(
    const StudioDockTree* tree, int leaf_idx, KmRect* out_split, KmRect* out_max, KmRect* out_close) {
    KmRect z = {0};
    if (out_split)
        *out_split = z;
    if (out_max)
        *out_max = z;
    if (out_close)
        *out_close = z;
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return;
    const StudioDockNode* lf = &tree->nodes[leaf_idx];
    if (lf->kind != STUDIO_DOCK_LEAF)
        return;
    float btn_w = 20.0f;
    float rx    = lf->header_rect.x + lf->header_rect.w - 4.0f;
    float by    = lf->header_rect.y + 4.0f;
    float bh    = lf->header_rect.h - 8.0f;
    if (bh < 8.0f)
        bh = 8.0f;
    if (out_close)
        *out_close = (KmRect){rx - btn_w, by, btn_w, bh};
    if (out_max)
        *out_max = (KmRect){rx - btn_w * 2.0f - 4.0f, by, btn_w, bh};
    if (out_split)
        *out_split = (KmRect){rx - btn_w * 3.0f - 8.0f, by, btn_w, bh};
}

bool studio_dock_tab_rect(
    const StudioDockTree* tree, int leaf_idx, size_t tab_idx, KmRect* out_tab, KmRect* out_close) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return false;
    const StudioDockNode* lf = &tree->nodes[leaf_idx];
    if (lf->kind != STUDIO_DOCK_LEAF || tab_idx >= lf->tab_count || lf->tab_count == 0u)
        return false;

    KmRect spl_r = {0};
    studio_dock_header_buttons(tree, leaf_idx, &spl_r, nullptr, nullptr);
    float right_limit = spl_r.x - 6.0f;
    float avail_w     = right_limit - (lf->header_rect.x + 6.0f);
    if (avail_w < 24.0f)
        avail_w = 24.0f;

    float natural[STUDIO_DOCK_MAX_TABS];
    float total_w = 0.0f;
    for (size_t i = 0; i < lf->tab_count; ++i) {
        const char* nm = studio_workspace_short_name(lf->tabs[i]);
        float       w  = (float)strlen(nm) * 8.6f + 30.0f;
        if (w < 68.0f)
            w = 68.0f;
        natural[i] = w;
        total_w += w + (i > 0u ? 4.0f : 0.0f);
    }
    float gaps_total = lf->tab_count > 1u ? (float)(lf->tab_count - 1u) * 4.0f : 0.0f;
    float usable_w   = avail_w - gaps_total;
    if (usable_w < 16.0f)
        usable_w = 16.0f;
    float tabs_sum = total_w - gaps_total;
    float scale    = (tabs_sum > usable_w && tabs_sum > 1.0f) ? (usable_w / tabs_sum) : 1.0f;

    float x = lf->header_rect.x + 6.0f;
    for (size_t i = 0; i < lf->tab_count; ++i) {
        float w = floorf(natural[i] * scale);
        if (w < 16.0f)
            w = 16.0f;
        KmRect tr = {x, lf->header_rect.y + 3.0f, w, lf->header_rect.h - 4.0f};
        if (i == tab_idx) {
            if (out_tab)
                *out_tab = tr;
            if (out_close) {
                if (studio_dock_can_close_tab(tree, leaf_idx) && w >= 42.0f) {
                    *out_close = (KmRect){tr.x + tr.w - 17.0f, tr.y + 4.0f, 14.0f, tr.h - 8.0f};
                } else {
                    *out_close = (KmRect){0.0f, 0.0f, 0.0f, 0.0f};
                }
            }
            return true;
        }
        x += w + 4.0f;
    }
    return false;
}

static void dock_collect_leaves(const StudioDockTree* tree, int idx, int* out, size_t cap, int* count) {
    if (idx < 0 || idx >= STUDIO_DOCK_MAX_NODES || (size_t)(*count) >= cap)
        return;
    const StudioDockNode* n = &tree->nodes[idx];
    if (n->kind == STUDIO_DOCK_LEAF) {
        out[(*count)++] = idx;
    } else if (n->kind == STUDIO_DOCK_SPLIT_H || n->kind == STUDIO_DOCK_SPLIT_V) {
        dock_collect_leaves(tree, n->left, out, cap, count);
        dock_collect_leaves(tree, n->right, out, cap, count);
    }
}

int studio_dock_visible_leaves(const StudioDockTree* tree, int* out_leaves, size_t cap) {
    if (!tree || !out_leaves || cap == 0u || tree->root_node < 0)
        return 0;
    if (tree->maximized_leaf >= 0 && tree->maximized_leaf < STUDIO_DOCK_MAX_NODES &&
        tree->nodes[tree->maximized_leaf].kind == STUDIO_DOCK_LEAF) {
        out_leaves[0] = tree->maximized_leaf;
        return 1;
    }
    int count = 0;
    dock_collect_leaves(tree, tree->root_node, out_leaves, cap, &count);
    return count;
}

int studio_dock_leaf_active_ws(const StudioDockTree* tree, int leaf_idx) {
    if (!tree || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return -1;
    const StudioDockNode* n = &tree->nodes[leaf_idx];
    if (n->kind != STUDIO_DOCK_LEAF || n->tab_count == 0u)
        return -1;
    size_t t = n->active_tab < n->tab_count ? n->active_tab : 0u;
    return n->tabs[t];
}

int studio_dock_focus_workspace(StudioDockTree* tree, int ws_id) {
    if (!tree || ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return -1;
    int all_leaves[STUDIO_DOCK_MAX_NODES];
    int n = 0;
    dock_collect_leaves(tree, tree->root_node, all_leaves, STUDIO_DOCK_MAX_NODES, &n);
    for (int i = 0; i < n; ++i) {
        StudioDockNode* lf = &tree->nodes[all_leaves[i]];
        for (size_t t = 0; t < lf->tab_count; ++t) {
            if (lf->tabs[t] == ws_id) {
                if (lf->active_tab != t || tree->focused_leaf != all_leaves[i] || tree->maximized_leaf >= 0)
                    tree->layout_dirty = true;
                lf->active_tab = t;
                if (tree->maximized_leaf >= 0 && tree->maximized_leaf != all_leaves[i])
                    tree->maximized_leaf = -1;
                tree->focused_leaf = all_leaves[i];
                return all_leaves[i];
            }
        }
    }

    int target = (tree->focused_leaf >= 0 && tree->nodes[tree->focused_leaf].kind == STUDIO_DOCK_LEAF)
                     ? tree->focused_leaf
                     : (n > 0 ? all_leaves[0] : -1);
    if (target < 0)
        return -1;
    StudioDockNode* lf = &tree->nodes[target];
    if (lf->tab_count < STUDIO_DOCK_MAX_TABS) {
        lf->tabs[lf->tab_count] = ws_id;
        lf->active_tab          = lf->tab_count;
        lf->tab_count++;
    } else {
        lf->tabs[lf->active_tab] = ws_id;
    }
    tree->focused_leaf = target;
    tree->layout_dirty = true;
    return target;
}

bool studio_dock_find_ws_location(const StudioDockTree* tree, int ws_id, int* out_leaf, size_t* out_tab) {
    if (out_leaf)
        *out_leaf = -1;
    if (out_tab)
        *out_tab = 0u;
    if (!tree || ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return false;
    int all_leaves[STUDIO_DOCK_MAX_NODES];
    int n = 0;
    dock_collect_leaves(tree, tree->root_node, all_leaves, STUDIO_DOCK_MAX_NODES, &n);
    for (int i = 0; i < n; ++i) {
        const StudioDockNode* lf = &tree->nodes[all_leaves[i]];
        for (size_t t = 0; t < lf->tab_count; ++t) {
            if (lf->tabs[t] == ws_id) {
                if (out_leaf)
                    *out_leaf = all_leaves[i];
                if (out_tab)
                    *out_tab = t;
                return true;
            }
        }
    }
    return false;
}

bool studio_dock_consume_dirty(StudioDockTree* tree) {
    if (!tree)
        return false;
    bool d             = tree->layout_dirty;
    tree->layout_dirty = false;
    return d;
}

void studio_dock_compass_rects(
    KmRect body_rect, KmRect* out_center, KmRect* out_left, KmRect* out_right, KmRect* out_top, KmRect* out_bottom) {
    float cx = floorf(body_rect.x + body_rect.w * 0.5f);
    float cy = floorf(body_rect.y + body_rect.h * 0.5f);
    if (out_center)
        *out_center = (KmRect){cx - 15.0f, cy - 15.0f, 30.0f, 30.0f};
    if (out_left)
        *out_left = (KmRect){cx - 46.0f, cy - 13.0f, 26.0f, 26.0f};
    if (out_right)
        *out_right = (KmRect){cx + 20.0f, cy - 13.0f, 26.0f, 26.0f};
    if (out_top)
        *out_top = (KmRect){cx - 13.0f, cy - 46.0f, 26.0f, 26.0f};
    if (out_bottom)
        *out_bottom = (KmRect){cx - 13.0f, cy + 20.0f, 26.0f, 26.0f};
}

bool studio_dock_is_ws_visible(const StudioDockTree* tree, int ws_id, KmRect* out_body_rect) {
    int leaves[STUDIO_DOCK_MAX_NODES];
    int n = studio_dock_visible_leaves(tree, leaves, STUDIO_DOCK_MAX_NODES);
    for (int i = 0; i < n; ++i) {
        if (studio_dock_leaf_active_ws(tree, leaves[i]) == ws_id) {
            if (out_body_rect)
                *out_body_rect = tree->nodes[leaves[i]].body_rect;
            return true;
        }
    }
    return false;
}

bool studio_dock_is_ws_open(const StudioDockTree* tree, int ws_id) {
    if (!tree || ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return false;
    int all_leaves[STUDIO_DOCK_MAX_NODES];
    int n = 0;
    dock_collect_leaves(tree, tree->root_node, all_leaves, STUDIO_DOCK_MAX_NODES, &n);
    for (int i = 0; i < n; ++i) {
        const StudioDockNode* lf = &tree->nodes[all_leaves[i]];
        for (size_t t = 0; t < lf->tab_count; ++t) {
            if (lf->tabs[t] == ws_id)
                return true;
        }
    }
    return false;
}

void studio_dock_route_input(const StudioDockTree* tree,
                             const KmInputState*   global_in,
                             int                   leaf_idx,
                             bool                  overlay_blocks_pointer,
                             KmInputState*         out_in) {
    if (!out_in)
        return;
    memset(out_in, 0, sizeof(*out_in));
    if (!tree || !global_in || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return;
    const StudioDockNode* lf = &tree->nodes[leaf_idx];
    if (lf->kind != STUDIO_DOCK_LEAF)
        return;

    bool blocked = overlay_blocks_pointer || (tree->drag_split_node >= 0) || tree->tab_dragging;
    bool any_btn = false;
    for (int b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
        if (global_in->mouse_down[b] || global_in->mouse_released[b]) {
            any_btn = true;
            break;
        }
    }

    bool capture_active = !blocked && (tree->capture_leaf >= 0) && any_btn;
    bool in_body        = !blocked && km_rect_contains(lf->body_rect, global_in->mouse_x, global_in->mouse_y);
    bool route_mouse    = capture_active ? (leaf_idx == tree->capture_leaf) : in_body;

    if (route_mouse) {
        out_in->mouse_x  = global_in->mouse_x;
        out_in->mouse_y  = global_in->mouse_y;
        out_in->mouse_dx = global_in->mouse_dx;
        out_in->mouse_dy = global_in->mouse_dy;
        out_in->scroll_y = in_body ? global_in->scroll_y : 0.0f;
        memcpy(out_in->mouse_down, global_in->mouse_down, sizeof(out_in->mouse_down));
        memcpy(out_in->mouse_pressed, global_in->mouse_pressed, sizeof(out_in->mouse_pressed));
        memcpy(out_in->mouse_released, global_in->mouse_released, sizeof(out_in->mouse_released));
        memcpy(out_in->mouse_clicks, global_in->mouse_clicks, sizeof(out_in->mouse_clicks));
    } else {
        out_in->mouse_x = -10000.0f;
        out_in->mouse_y = -10000.0f;
    }

    if (leaf_idx == tree->focused_leaf && !tree->tab_dragging && !overlay_blocks_pointer) {
        out_in->mods = global_in->mods;
        memcpy(out_in->keys_down, global_in->keys_down, sizeof(out_in->keys_down));
        memcpy(out_in->keys_pressed, global_in->keys_pressed, sizeof(out_in->keys_pressed));
        memcpy(out_in->keys_released, global_in->keys_released, sizeof(out_in->keys_released));
        memcpy(out_in->text_input, global_in->text_input, sizeof(out_in->text_input));
        out_in->text_len = global_in->text_len;
    }
}

static void dock_compute_drop_target(StudioDockTree* tree, float mx, float my) {
    tree->drop_target_leaf  = -1;
    tree->drop_zone         = STUDIO_DROP_NONE;
    tree->drop_insert_idx   = 0u;
    tree->drop_preview_rect = (KmRect){0};

    /* Outer root-edge docking strips around the Studio work area */
    bool can_root_split = tree->drag_external || tree->nodes[tree->root_node].kind != STUDIO_DOCK_LEAF ||
                          tree->nodes[tree->root_node].tab_count > 1u;
    if (can_root_split && tree->work_area.w > 100.0f && tree->work_area.h > 100.0f &&
        km_rect_contains(tree->work_area, mx, my)) {
        KmRect wa = tree->work_area;
        if (mx < wa.x + 16.0f) {
            tree->drop_target_leaf  = tree->root_node;
            tree->drop_zone         = STUDIO_DROP_ROOT_LEFT;
            tree->drop_preview_rect = (KmRect){wa.x, wa.y, wa.w * 0.25f, wa.h};
            return;
        }
        if (mx > wa.x + wa.w - 16.0f) {
            tree->drop_target_leaf  = tree->root_node;
            tree->drop_zone         = STUDIO_DROP_ROOT_RIGHT;
            tree->drop_preview_rect = (KmRect){wa.x + wa.w * 0.75f, wa.y, wa.w * 0.25f, wa.h};
            return;
        }
        if (my > wa.y + wa.h - 16.0f) {
            tree->drop_target_leaf  = tree->root_node;
            tree->drop_zone         = STUDIO_DROP_ROOT_BOTTOM;
            tree->drop_preview_rect = (KmRect){wa.x, wa.y + wa.h * 0.75f, wa.w, wa.h * 0.25f};
            return;
        }
        if (my < wa.y + 8.0f) {
            tree->drop_target_leaf  = tree->root_node;
            tree->drop_zone         = STUDIO_DROP_ROOT_TOP;
            tree->drop_preview_rect = (KmRect){wa.x, wa.y, wa.w, wa.h * 0.25f};
            return;
        }
    }

    int leaves[STUDIO_DOCK_MAX_NODES];
    int n = studio_dock_visible_leaves(tree, leaves, STUDIO_DOCK_MAX_NODES);
    for (int i = 0; i < n; ++i) {
        int                   idx = leaves[i];
        const StudioDockNode* lf  = &tree->nodes[idx];
        if (!km_rect_contains(lf->rect, mx, my))
            continue;

        tree->drop_target_leaf = idx;
        if (km_rect_contains(lf->header_rect, mx, my)) {
            tree->drop_zone         = STUDIO_DROP_CENTER;
            tree->drop_preview_rect = lf->header_rect;
            size_t ins              = lf->tab_count;
            for (size_t t = 0; t < lf->tab_count; ++t) {
                KmRect tr = {0};
                if (studio_dock_tab_rect(tree, idx, t, &tr, nullptr) && mx < tr.x + tr.w * 0.5f) {
                    ins = t;
                    break;
                }
            }
            tree->drop_insert_idx = ins;
            return;
        }

        KmRect br = lf->body_rect;
        float  rx = br.w > 1.0f ? (mx - br.x) / br.w : 0.5f;
        float  ry = br.h > 1.0f ? (my - br.y) / br.h : 0.5f;

        bool can_split_here  = tree->drag_external || !(idx == tree->drag_src_leaf && lf->tab_count <= 1u);
        StudioDockDropZone z = STUDIO_DROP_NONE;

        /* Check 5-way Docking Compass buttons when body is spacious enough */
        if (br.w >= 110.0f && br.h >= 110.0f) {
            KmRect cr, lr, rr, tr, dbr;
            studio_dock_compass_rects(br, &cr, &lr, &rr, &tr, &dbr);
            if (km_rect_contains(cr, mx, my)) {
                z = STUDIO_DROP_CENTER;
            } else if (can_split_here && km_rect_contains(lr, mx, my)) {
                z = STUDIO_DROP_LEFT;
            } else if (can_split_here && km_rect_contains(rr, mx, my)) {
                z = STUDIO_DROP_RIGHT;
            } else if (can_split_here && km_rect_contains(tr, mx, my)) {
                z = STUDIO_DROP_TOP;
            } else if (can_split_here && km_rect_contains(dbr, mx, my)) {
                z = STUDIO_DROP_BOTTOM;
            }
        }

        if (z == STUDIO_DROP_NONE && can_split_here && (rx < 0.25f || rx > 0.75f || ry < 0.25f || ry > 0.75f)) {
            float dl = rx;
            float dr = 1.0f - rx;
            float dt = ry;
            float db = 1.0f - ry;
            float mn = dl;
            z        = STUDIO_DROP_LEFT;
            if (dr < mn) {
                mn = dr;
                z  = STUDIO_DROP_RIGHT;
            }
            if (dt < mn) {
                mn = dt;
                z  = STUDIO_DROP_TOP;
            }
            if (db < mn) {
                z = STUDIO_DROP_BOTTOM;
            }
        }
        if (z == STUDIO_DROP_NONE)
            z = STUDIO_DROP_CENTER;

        tree->drop_zone = z;
        switch (z) {
        case STUDIO_DROP_LEFT:
            tree->drop_preview_rect = (KmRect){br.x, br.y, br.w * 0.5f, br.h};
            break;
        case STUDIO_DROP_RIGHT:
            tree->drop_preview_rect = (KmRect){br.x + br.w * 0.5f, br.y, br.w * 0.5f, br.h};
            break;
        case STUDIO_DROP_TOP:
            tree->drop_preview_rect = (KmRect){br.x, br.y, br.w, br.h * 0.5f};
            break;
        case STUDIO_DROP_BOTTOM:
            tree->drop_preview_rect = (KmRect){br.x, br.y + br.h * 0.5f, br.w, br.h * 0.5f};
            break;
        default:
            tree->drop_insert_idx   = lf->tab_count;
            tree->drop_preview_rect = br;
            break;
        }
        return;
    }
}

void studio_dock_handle_pointer(StudioDockTree*     tree,
                                const KmInputState* in,
                                bool                overlay_blocks_pointer,
                                int*                out_split_leaf,
                                int*                out_close_leaf,
                                int*                out_max_leaf) {
    if (out_split_leaf)
        *out_split_leaf = -1;
    if (out_close_leaf)
        *out_close_leaf = -1;
    if (out_max_leaf)
        *out_max_leaf = -1;
    if (!tree || !in)
        return;

    bool any_btn_held_or_rel = false;
    for (int b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
        if (in->mouse_down[b] || in->mouse_released[b]) {
            any_btn_held_or_rel = true;
            break;
        }
    }
    if (tree->capture_leaf >= 0) {
        if (!any_btn_held_or_rel || tree->capture_leaf >= STUDIO_DOCK_MAX_NODES ||
            tree->nodes[tree->capture_leaf].kind != STUDIO_DOCK_LEAF) {
            tree->capture_leaf = -1;
        }
    }

    /* Continue active splitter drag even if pointer moves over header/toolbar */
    if (tree->drag_split_node >= 0 && tree->drag_split_node < STUDIO_DOCK_MAX_NODES) {
        StudioDockNode* sp = &tree->nodes[tree->drag_split_node];
        if (!in->mouse_down[KM_MOUSE_LEFT]) {
            tree->drag_split_node = -1;
            tree->layout_dirty    = true;
        } else if (sp->kind == STUDIO_DOCK_SPLIT_H && sp->rect.w > 16.0f) {
            sp->ratio = (in->mouse_x - sp->rect.x) / sp->rect.w;
            if (sp->ratio < 0.15f)
                sp->ratio = 0.15f;
            if (sp->ratio > 0.85f)
                sp->ratio = 0.85f;
            return;
        } else if (sp->kind == STUDIO_DOCK_SPLIT_V && sp->rect.h > 16.0f) {
            sp->ratio = (in->mouse_y - sp->rect.y) / sp->rect.h;
            if (sp->ratio < 0.15f)
                sp->ratio = 0.15f;
            if (sp->ratio > 0.85f)
                sp->ratio = 0.85f;
            return;
        }
    }

    /* Continue active or pending tab drag */
    if (tree->tab_drag_pending || tree->tab_dragging) {
        tree->drag_cur_x = in->mouse_x;
        tree->drag_cur_y = in->mouse_y;
        if (!in->mouse_down[KM_MOUSE_LEFT] || in->mouse_released[KM_MOUSE_LEFT]) {
            if (tree->tab_dragging && tree->drop_zone != STUDIO_DROP_NONE) {
                if (tree->drag_external) {
                    studio_dock_dock_workspace(
                        tree, tree->drag_ws_id, tree->drop_target_leaf, tree->drop_zone, tree->drop_insert_idx);
                } else if (tree->drop_target_leaf >= 0) {
                    studio_dock_move_tab(tree,
                                         tree->drag_src_leaf,
                                         tree->drag_src_tab,
                                         tree->drop_target_leaf,
                                         tree->drop_zone,
                                         tree->drop_insert_idx);
                }
            }
            dock_clear_drag(tree);
            return;
        }
        float dx = in->mouse_x - tree->drag_start_x;
        float dy = in->mouse_y - tree->drag_start_y;
        if (!tree->tab_dragging && (dx * dx + dy * dy) >= 36.0f) {
            tree->tab_dragging = true;
            if (tree->maximized_leaf >= 0) {
                tree->maximized_leaf = -1;
                if (tree->work_area.w > 1.0f && tree->work_area.h > 1.0f)
                    studio_dock_layout(tree, tree->work_area);
                tree->layout_dirty = true;
            }
        }
        if (tree->tab_dragging) {
            dock_compute_drop_target(tree, in->mouse_x, in->mouse_y);
        }
        return;
    }

    if (overlay_blocks_pointer) {
        tree->capture_leaf = -1;
        return;
    }

    bool middle_click = in->mouse_pressed[KM_MOUSE_MIDDLE];
    bool any_press    = in->mouse_pressed[KM_MOUSE_LEFT] || middle_click || in->mouse_pressed[KM_MOUSE_RIGHT];
    if (!any_press)
        return;

    /* Check splitters first when not maximized */
    if (in->mouse_pressed[KM_MOUSE_LEFT] && tree->maximized_leaf < 0) {
        for (int i = 0; i < STUDIO_DOCK_MAX_NODES; ++i) {
            const StudioDockNode* sp = &tree->nodes[i];
            if (sp->kind != STUDIO_DOCK_SPLIT_H && sp->kind != STUDIO_DOCK_SPLIT_V)
                continue;
            KmRect hit = sp->splitter_rect;
            hit.x -= 2.0f;
            hit.y -= 2.0f;
            hit.w += 4.0f;
            hit.h += 4.0f;
            if (km_rect_contains(hit, in->mouse_x, in->mouse_y)) {
                tree->drag_split_node = i;
                return;
            }
        }
    }

    int leaves[STUDIO_DOCK_MAX_NODES];
    int n = studio_dock_visible_leaves(tree, leaves, STUDIO_DOCK_MAX_NODES);
    for (int i = 0; i < n; ++i) {
        int             idx = leaves[i];
        StudioDockNode* lf  = &tree->nodes[idx];
        if (!km_rect_contains(lf->rect, in->mouse_x, in->mouse_y))
            continue;
        tree->focused_leaf = idx;
        if (km_rect_contains(lf->header_rect, in->mouse_x, in->mouse_y)) {
            if (in->mouse_pressed[KM_MOUSE_LEFT]) {
                KmRect spl_r = {0}, max_r = {0}, close_r = {0};
                studio_dock_header_buttons(tree, idx, &spl_r, &max_r, &close_r);
                if (km_rect_contains(close_r, in->mouse_x, in->mouse_y)) {
                    if (out_close_leaf)
                        *out_close_leaf = idx;
                    return;
                }
                if (km_rect_contains(max_r, in->mouse_x, in->mouse_y)) {
                    if (out_max_leaf)
                        *out_max_leaf = idx;
                    return;
                }
                if (km_rect_contains(spl_r, in->mouse_x, in->mouse_y)) {
                    if (out_split_leaf)
                        *out_split_leaf = idx;
                    return;
                }
            }

            for (size_t t = 0; t < lf->tab_count; ++t) {
                KmRect tr = {0}, cr = {0};
                if (!studio_dock_tab_rect(tree, idx, t, &tr, &cr))
                    continue;
                if (middle_click && km_rect_contains(tr, in->mouse_x, in->mouse_y)) {
                    studio_dock_close_tab(tree, idx, t);
                    return;
                }
                if (in->mouse_pressed[KM_MOUSE_LEFT] && cr.w > 0.0f &&
                    km_rect_contains(cr, in->mouse_x, in->mouse_y)) {
                    studio_dock_close_tab(tree, idx, t);
                    return;
                }
                if (in->mouse_pressed[KM_MOUSE_LEFT] && km_rect_contains(tr, in->mouse_x, in->mouse_y)) {
                    if (lf->active_tab != t)
                        tree->layout_dirty = true;
                    lf->active_tab         = t;
                    tree->tab_drag_pending = true;
                    tree->tab_dragging     = false;
                    tree->drag_external    = false;
                    tree->drag_src_leaf    = idx;
                    tree->drag_src_tab     = t;
                    tree->drag_ws_id       = lf->tabs[t];
                    tree->drag_start_x     = in->mouse_x;
                    tree->drag_start_y     = in->mouse_y;
                    tree->drag_cur_x       = in->mouse_x;
                    tree->drag_cur_y       = in->mouse_y;
                    return;
                }
            }
            if (in->mouse_pressed[KM_MOUSE_LEFT] && in->mouse_clicks[KM_MOUSE_LEFT] >= 2) {
                if (out_max_leaf)
                    *out_max_leaf = idx;
                return;
            }
        } else if (km_rect_contains(lf->body_rect, in->mouse_x, in->mouse_y)) {
            tree->capture_leaf = idx;
        }
        return;
    }
}
