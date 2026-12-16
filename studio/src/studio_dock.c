#include <math.h>
#include <stdio.h>
#include <string.h>
#include <studio/studio_dock.h>

const char* studio_workspace_short_name(int ws_id) {
    static const char* const NAMES[STUDIO_WS_COUNT] = {
        "Scene", "Bred", "Terminal", "Modeler", "Texture", "PixelArt", "SFX", "DAW", "Physics", "Simplogic"};
    if (ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
        return "Pane";
    return NAMES[ws_id];
}

int studio_workspace_from_name(const char* name) {
    if (!name || !*name)
        return -1;
    static const char* const KEYS[STUDIO_WS_COUNT] = {
        "scene", "bred", "terminal", "modeler", "texture", "pixelart", "sfx", "daw", "spitball", "simplogic"};
    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        if (strcmp(name, KEYS[i]) == 0)
            return i;
    }
    if (strcmp(name, "physics") == 0)
        return STUDIO_WS_SPITBALL;
    if (strcmp(name, "code") == 0)
        return STUDIO_WS_BRED;
    if (strcmp(name, "term") == 0)
        return STUDIO_WS_TERMINAL;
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

void studio_dock_init(StudioDockTree* tree) {
    if (!tree)
        return;
    studio_dock_apply_preset(tree, "quad");
}

bool studio_dock_apply_preset(StudioDockTree* tree, const char* preset_name) {
    if (!tree)
        return false;
    const char* name = (preset_name && *preset_name) ? preset_name : "quad";

    memset(tree, 0, sizeof(*tree));
    tree->root_node       = -1;
    tree->focused_leaf    = -1;
    tree->maximized_leaf  = -1;
    tree->drag_split_node = -1;
    snprintf(tree->current_layout, sizeof(tree->current_layout), "%.63s", name);

    if (strcmp(name, "scene+code") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.52f);
        const int left_t[4]     = {STUDIO_WS_SCENE, STUDIO_WS_PIXELART, STUDIO_WS_SPITBALL, STUDIO_WS_MODELER};
        const int right_t[3]    = {STUDIO_WS_BRED, STUDIO_WS_TERMINAL, STUDIO_WS_SIMPLOGIC};
        tree->nodes[root].left  = dock_make_leaf(tree, root, left_t, 4u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, right_t, 3u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "code+term") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_V, 0.60f);
        const int top_t[2]      = {STUDIO_WS_BRED, STUDIO_WS_SCENE};
        const int bot_t[1]      = {STUDIO_WS_TERMINAL};
        tree->nodes[root].left  = dock_make_leaf(tree, root, top_t, 2u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, bot_t, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "modeler+texture") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.55f);
        const int left_t[2]     = {STUDIO_WS_MODELER, STUDIO_WS_SPITBALL};
        const int right_t[2]    = {STUDIO_WS_TEXTURE, STUDIO_WS_SCENE};
        tree->nodes[root].left  = dock_make_leaf(tree, root, left_t, 2u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, right_t, 2u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "pixelart+scene") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.50f);
        const int left_t[2]     = {STUDIO_WS_PIXELART, STUDIO_WS_TEXTURE};
        const int right_t[3]    = {STUDIO_WS_SCENE, STUDIO_WS_SFX, STUDIO_WS_DAW};
        tree->nodes[root].left  = dock_make_leaf(tree, root, left_t, 2u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, right_t, 3u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else if (strcmp(name, "daw+sfx") == 0) {
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_H, 0.60f);
        const int left_t[2]     = {STUDIO_WS_DAW, STUDIO_WS_SCENE};
        const int right_t[2]    = {STUDIO_WS_SFX, STUDIO_WS_TERMINAL};
        tree->nodes[root].left  = dock_make_leaf(tree, root, left_t, 2u, 0u);
        tree->nodes[root].right = dock_make_leaf(tree, root, right_t, 2u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[root].left;
    } else {
        bool is_quad = (strcmp(name, "quad") == 0);
        snprintf(tree->current_layout, sizeof(tree->current_layout), "quad");
        int       root          = dock_make_split(tree, -1, STUDIO_DOCK_SPLIT_V, 0.52f);
        int       top           = dock_make_split(tree, root, STUDIO_DOCK_SPLIT_H, 0.50f);
        int       bot           = dock_make_split(tree, root, STUDIO_DOCK_SPLIT_H, 0.50f);
        const int tl_t[3]       = {STUDIO_WS_SCENE, STUDIO_WS_PIXELART, STUDIO_WS_SPITBALL};
        const int tr_t[3]       = {STUDIO_WS_BRED, STUDIO_WS_TERMINAL, STUDIO_WS_SIMPLOGIC};
        const int bl_t[3]       = {STUDIO_WS_MODELER, STUDIO_WS_SFX, STUDIO_WS_DAW};
        const int br_t[1]       = {STUDIO_WS_TEXTURE};
        tree->nodes[root].left  = top;
        tree->nodes[root].right = bot;
        tree->nodes[top].left   = dock_make_leaf(tree, top, tl_t, 3u, 0u);
        tree->nodes[top].right  = dock_make_leaf(tree, top, tr_t, 3u, 0u);
        tree->nodes[bot].left   = dock_make_leaf(tree, bot, bl_t, 3u, 0u);
        tree->nodes[bot].right  = dock_make_leaf(tree, bot, br_t, 1u, 0u);
        tree->root_node         = root;
        tree->focused_leaf      = tree->nodes[top].left;
        return is_quad;
    }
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
        float lw = floorf((rect.w - sp) * r);
        if (lw < 40.0f)
            lw = 40.0f;
        float rw = rect.w - sp - lw;
        if (rw < 40.0f) {
            rw = 40.0f;
            lw = rect.w - sp - rw;
        }
        n->splitter_rect = (KmRect){rect.x + lw, rect.y, sp, rect.h};
        dock_layout_node(tree, n->left, (KmRect){rect.x, rect.y, lw, rect.h});
        dock_layout_node(tree, n->right, (KmRect){rect.x + lw + sp, rect.y, rw, rect.h});
    } else if (n->kind == STUDIO_DOCK_SPLIT_V) {
        float th = floorf((rect.h - sp) * r);
        if (th < 40.0f)
            th = 40.0f;
        float bh = rect.h - sp - th;
        if (bh < 40.0f) {
            bh = 40.0f;
            th = rect.h - sp - bh;
        }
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

int studio_dock_split_leaf(
    StudioDockTree* tree, int leaf_idx, StudioDockNodeKind split_dir, int new_ws_id, float ratio) {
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

    tree->nodes[new_split].left  = leaf_idx;
    tree->nodes[new_split].right = new_leaf;
    tree->nodes[leaf_idx].parent = new_split;
    tree->maximized_leaf         = -1;
    tree->focused_leaf           = new_leaf;
    return new_leaf;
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
        return false; /* Keep at least one leaf */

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
    if (tree->focused_leaf == leaf_idx || tree->nodes[tree->focused_leaf].kind != STUDIO_DOCK_LEAF) {
        tree->focused_leaf = dock_first_leaf(tree, tree->root_node);
    }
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
    b->tab_count  = tmp_cnt;
    b->active_tab = tmp_active;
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
    return target;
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

void studio_dock_route_input(const StudioDockTree* tree,
                             const KmInputState*   global_in,
                             int                   leaf_idx,
                             KmInputState*         out_in) {
    if (!out_in)
        return;
    memset(out_in, 0, sizeof(*out_in));
    if (!tree || !global_in || leaf_idx < 0 || leaf_idx >= STUDIO_DOCK_MAX_NODES)
        return;
    const StudioDockNode* lf = &tree->nodes[leaf_idx];
    if (lf->kind != STUDIO_DOCK_LEAF)
        return;

    out_in->mouse_x  = global_in->mouse_x;
    out_in->mouse_y  = global_in->mouse_y;
    out_in->mouse_dx = global_in->mouse_dx;
    out_in->mouse_dy = global_in->mouse_dy;

    bool in_body =
        (tree->drag_split_node < 0) && km_rect_contains(lf->body_rect, global_in->mouse_x, global_in->mouse_y);
    if (in_body) {
        out_in->scroll_y = global_in->scroll_y;
        memcpy(out_in->mouse_down, global_in->mouse_down, sizeof(out_in->mouse_down));
        memcpy(out_in->mouse_pressed, global_in->mouse_pressed, sizeof(out_in->mouse_pressed));
        memcpy(out_in->mouse_released, global_in->mouse_released, sizeof(out_in->mouse_released));
        memcpy(out_in->mouse_clicks, global_in->mouse_clicks, sizeof(out_in->mouse_clicks));
    }

    if (leaf_idx == tree->focused_leaf) {
        out_in->mods = global_in->mods;
        memcpy(out_in->keys_down, global_in->keys_down, sizeof(out_in->keys_down));
        memcpy(out_in->keys_pressed, global_in->keys_pressed, sizeof(out_in->keys_pressed));
        memcpy(out_in->keys_released, global_in->keys_released, sizeof(out_in->keys_released));
        memcpy(out_in->text_input, global_in->text_input, sizeof(out_in->text_input));
        out_in->text_len = global_in->text_len;
    }
}

void studio_dock_handle_pointer(StudioDockTree*     tree,
                                const KmInputState* in,
                                bool                toolbar_consumed,
                                int*                out_split_leaf,
                                int*                out_close_leaf,
                                int*                out_max_leaf) {
    if (out_split_leaf)
        *out_split_leaf = -1;
    if (out_close_leaf)
        *out_close_leaf = -1;
    if (out_max_leaf)
        *out_max_leaf = -1;
    if (!tree || !in || toolbar_consumed)
        return;

    /* Continue active splitter drag */
    if (tree->drag_split_node >= 0 && tree->drag_split_node < STUDIO_DOCK_MAX_NODES) {
        StudioDockNode* sp = &tree->nodes[tree->drag_split_node];
        if (!in->mouse_down[KM_MOUSE_LEFT]) {
            tree->drag_split_node = -1;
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

    if (!in->mouse_pressed[KM_MOUSE_LEFT])
        return;

    /* Check splitters first when not maximized */
    if (tree->maximized_leaf < 0) {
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
            /* Action buttons on right of header: [Split] [Max] [X] */
            float  btn_w   = 18.0f;
            float  rx      = lf->header_rect.x + lf->header_rect.w - 4.0f;
            KmRect close_r = {rx - btn_w, lf->header_rect.y + 3.0f, btn_w, lf->header_rect.h - 6.0f};
            KmRect max_r   = {rx - btn_w * 2.0f - 4.0f, lf->header_rect.y + 3.0f, btn_w, lf->header_rect.h - 6.0f};
            KmRect spl_r   = {rx - btn_w * 3.0f - 8.0f, lf->header_rect.y + 3.0f, btn_w, lf->header_rect.h - 6.0f};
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

            /* Tab strip selection on left of header */
            float tx = lf->header_rect.x + 6.0f;
            for (size_t t = 0; t < lf->tab_count; ++t) {
                const char* nm = studio_workspace_short_name(lf->tabs[t]);
                float       tw = (float)strlen(nm) * 7.5f + 16.0f;
                if (tw < 54.0f)
                    tw = 54.0f;
                KmRect tab_r = {tx, lf->header_rect.y + 3.0f, tw, lf->header_rect.h - 4.0f};
                if (tx + tw < spl_r.x - 4.0f && km_rect_contains(tab_r, in->mouse_x, in->mouse_y)) {
                    lf->active_tab = t;
                    return;
                }
                tx += tw + 4.0f;
            }
        }
        return;
    }
}
