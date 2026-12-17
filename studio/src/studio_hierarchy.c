#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_hierarchy.h>

static void* hierarchy_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    return calloc(1u, sizeof(StudioHierarchyState));
}

static void hierarchy_destroy(void* ptr) {
    free(ptr);
}

void studio_hierarchy_bind(StudioHierarchyState* h, StudioSceneState* scene, StudioProject* project) {
    if (!h)
        return;
    h->scene   = scene;
    h->project = project;
}

int32_t studio_hierarchy_hit_entity_at(const StudioHierarchyState* h, float x, float y) {
    if (!h)
        return -1;
    for (size_t i = 0u; i < h->row_count; ++i) {
        if (km_rect_contains(h->rows[i].row_rect, x, y))
            return (int32_t)h->rows[i].entity_idx;
    }
    return -1;
}

static void
hierarchy_draw_text(const KmPaneSurface* surf, const char* text, float x, float y, float scale, KmColor c) {
    if (!surf || !text || !*text)
        return;
    KmDrawList* dl = (KmDrawList*)&surf->dl;
    if (surf->ui.theme.font_id != 0u)
        km_draw_text_font(dl, surf->ui.theme.font_id, text, x, y, c);
    else
        km_draw_text(dl, text, x, y, scale, c);
}

typedef struct {
    size_t idx;
    int    depth;
    bool   has_children;
} HierarchyFlatRow;

static bool entity_has_children(const StudioSceneState* sc, uint32_t id) {
    if (!sc || id == 0u)
        return false;
    for (size_t i = 0u; i < sc->entity_count; ++i) {
        if (sc->entities[i].active && sc->entities[i].parent_id == id)
            return true;
    }
    return false;
}

static void hierarchy_collect_dfs(const StudioSceneState* sc,
                                  uint32_t                parent_id,
                                  int                     depth,
                                  uint8_t*                visited,
                                  HierarchyFlatRow*       out,
                                  size_t*                 out_count) {
    if (!sc || depth > 16 || *out_count >= STUDIO_SCENE_MAX_ENTITIES)
        return;
    for (size_t i = 0u; i < sc->entity_count && *out_count < STUDIO_SCENE_MAX_ENTITIES; ++i) {
        const StudioSceneEntity* e = &sc->entities[i];
        if (!e->active || visited[i])
            continue;
        bool matches = (e->parent_id == parent_id);
        if (!matches && parent_id == 0u && e->parent_id != 0u && studio_scene_find_index_by_id(sc, e->parent_id) < 0) {
            matches = true; /* Orphan safety fallback */
        }
        if (!matches)
            continue;
        visited[i]          = 1u;
        bool kids           = entity_has_children(sc, e->id);
        out[(*out_count)++] = (HierarchyFlatRow){
            .idx          = i,
            .depth        = depth,
            .has_children = kids,
        };
        if (kids && e->expanded) {
            hierarchy_collect_dfs(sc, e->id, depth + 1, visited, out, out_count);
        }
    }
}

static void hierarchy_cycle_kind(StudioSceneEntity* e) {
    static const char* const KINDS[] = {"box", "sphere", "sprite", "mesh", "empty"};
    size_t                   cur     = 0u;
    for (size_t i = 0u; i < sizeof(KINDS) / sizeof(KINDS[0]); ++i) {
        if (strcmp(e->kind, KINDS[i]) == 0) {
            cur = i;
            break;
        }
    }
    size_t nxt = (cur + 1u) % (sizeof(KINDS) / sizeof(KINDS[0]));
    snprintf(e->kind, sizeof(e->kind), "%s", KINDS[nxt]);
}

static void hierarchy_apply_drop(StudioHierarchyState* h, StudioSceneState* sc) {
    if (!h || !sc || !h->dragging || h->drop_invalid || h->drop_mode == 0)
        return;
    int32_t src_i = studio_scene_find_index_by_id(sc, h->drag_entity_id);
    if (src_i < 0)
        return;

    if (h->drop_mode == 1) {
        studio_scene_reparent_entity(sc, h->drag_entity_id, h->drop_target_id);
        sc->selected_idx = studio_scene_find_index_by_id(sc, h->drag_entity_id);
        return;
    }

    if ((h->drop_mode == 2 || h->drop_mode == 3) && h->drop_target_idx < sc->entity_count &&
        sc->entities[h->drop_target_idx].active) {
        uint32_t target_id     = sc->entities[h->drop_target_idx].id;
        uint32_t target_parent = sc->entities[h->drop_target_idx].parent_id;
        if (target_id == h->drag_entity_id)
            return;
        if (target_parent == 0u || !studio_scene_is_ancestor(sc, h->drag_entity_id, target_parent)) {
            studio_scene_reparent_entity(sc, h->drag_entity_id, target_parent);
        }
        int32_t cur_src = studio_scene_find_index_by_id(sc, h->drag_entity_id);
        int32_t cur_dst = studio_scene_find_index_by_id(sc, target_id);
        if (cur_src >= 0 && cur_dst >= 0 && cur_src != cur_dst) {
            size_t to_idx = (size_t)cur_dst;
            if (h->drop_mode == 2) {
                if (cur_src < cur_dst && to_idx > 0u)
                    to_idx--;
            } else {
                if (cur_src > cur_dst && to_idx + 1u < sc->entity_count)
                    to_idx++;
            }
            studio_scene_reorder_entity(sc, (size_t)cur_src, to_idx);
        }
    }
}

static void hierarchy_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    StudioHierarchyState* h = ptr;
    if (!h || !surf)
        return;

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 25));

    StudioSceneState* sc = h->scene;
    if (!sc) {
        km_ui_begin_panel(&surf->ui, "Hierarchy", vp);
        km_ui_row(&surf->ui, 22.0f, 1);
        km_ui_label(&surf->ui, "No scene bound");
        km_ui_end_panel(&surf->ui);
        return;
    }

    float tree_h = floorf(vp.h * 0.48f);
    if (tree_h < 150.0f && vp.h > 260.0f)
        tree_h = 150.0f;
    if (tree_h > vp.h - 110.0f)
        tree_h = vp.h * 0.5f;
    KmRect tree_r = {vp.x + 4.0f, vp.y + 4.0f, vp.w - 8.0f, tree_h - 6.0f};
    KmRect insp_r = {vp.x + 4.0f, vp.y + tree_h + 2.0f, vp.w - 8.0f, vp.h - tree_h - 6.0f};
    if (insp_r.h < 60.0f)
        insp_r.h = 60.0f;

    bool live_mode = sc->playing || sc->has_play_frame;

    /* ── Top Panel: Scene Graph Hierarchy Tree ── */
    km_ui_begin_panel(&surf->ui, "Scene Graph", tree_r);
    km_ui_row(&surf->ui, 22.0f, 4);
    if (km_ui_button_disabled(&surf->ui, "hg_addb", "+Box", live_mode)) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Box%u", (unsigned)sc->next_id);
        sc->selected_idx = studio_scene_add_entity(
            sc, nm, "box", 400.0f, 200.0f, 0.0f, 72.0f, 44.0f, 1.0f, 110, 200, 255, 255, true, "");
    }
    if (km_ui_button_disabled(&surf->ui, "hg_adds", "+Circle", live_mode)) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Orb%u", (unsigned)sc->next_id);
        sc->selected_idx = studio_scene_add_entity(
            sc, nm, "sphere", 400.0f, 200.0f, 0.0f, 36.0f, 36.0f, 1.0f, 255, 190, 90, 255, true, "");
    }
    if (km_ui_button_disabled(&surf->ui, "hg_addsp", "+Sprite", live_mode)) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Sprite%u", (unsigned)sc->next_id);
        sc->selected_idx = studio_scene_add_entity(
            sc, nm, "sprite", 400.0f, 300.0f, 0.0f, 48.0f, 48.0f, 1.0f, 96, 225, 155, 255, false, "");
    }
    if (km_ui_button_disabled(&surf->ui, "hg_addem", "+Empty", live_mode)) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Node%u", (unsigned)sc->next_id);
        sc->selected_idx = studio_scene_add_entity(
            sc, nm, "empty", 400.0f, 300.0f, 0.0f, 24.0f, 24.0f, 1.0f, 180, 195, 215, 255, false, "");
    }

    bool can_mod_sel = !live_mode && sc->selected_idx >= 0 && (size_t)sc->selected_idx < sc->entity_count;
    km_ui_row(&surf->ui, 22.0f, 3);
    if (km_ui_button_disabled(&surf->ui, "hg_dup", "Dup", !can_mod_sel))
        studio_scene_duplicate_selected(sc);
    if (km_ui_button_disabled(&surf->ui, "hg_del", "Del", !can_mod_sel))
        studio_scene_delete_selected(sc);
    if (km_ui_button(&surf->ui, "hg_sync", "-> Bred"))
        sc->sync_to_bred_requested = true;

    /* Root Node Header (acts as drop-to-root / unparent target) */
    float pad = surf->ui.theme.padding;
    float sp  = surf->ui.theme.spacing;
    h->root_rect =
        (KmRect){tree_r.x + pad, surf->ui.cursor_y + surf->ui.row_height + sp, tree_r.w - pad * 2.0f, 20.0f};
    bool root_drop = h->dragging && km_rect_contains(h->root_rect, surf->input.mouse_x, surf->input.mouse_y);
    km_draw_rect(&surf->dl, h->root_rect, root_drop ? km_color_rgb(44, 84, 134) : km_color_rgb(28, 34, 46));
    km_draw_rect_lines(
        &surf->dl, h->root_rect, 1.0f, root_drop ? km_color_rgb(108, 200, 255) : km_color_rgb(56, 66, 86));
    char root_lbl[160];
    snprintf(root_lbl,
             sizeof(root_lbl),
             "%s (%zu nodes)",
             (h->project && h->project->name[0]) ? h->project->name : "Scene Root",
             sc->entity_count);
    hierarchy_draw_text(
        surf, root_lbl, h->root_rect.x + 6.0f, h->root_rect.y + 3.0f, 1.0f, km_color_rgb(206, 224, 248));
    surf->ui.cursor_y    = h->root_rect.y + h->root_rect.h;
    surf->ui.row_col_idx = 0;

    float rem_h = (tree_r.y + tree_r.h - pad) - (surf->ui.cursor_y + sp);
    if (rem_h < 36.0f)
        rem_h = 36.0f;

    HierarchyFlatRow flat[STUDIO_SCENE_MAX_ENTITIES];
    size_t           flat_cnt                           = 0u;
    uint8_t          visited[STUDIO_SCENE_MAX_ENTITIES] = {0};
    hierarchy_collect_dfs(sc, 0u, 0, visited, flat, &flat_cnt);

    float mx = surf->input.mouse_x;
    float my = surf->input.mouse_y;
    if (h->drag_pending || h->dragging) {
        h->drag_cur_x = mx;
        h->drag_cur_y = my;
        float dx      = mx - h->drag_start_x;
        float dy      = my - h->drag_start_y;
        if (!h->dragging && (dx * dx + dy * dy) >= 36.0f)
            h->dragging = true;
    }

    h->row_count   = 0u;
    KmRect list_vp = {tree_r.x + pad, surf->ui.cursor_y + sp, tree_r.w - pad * 2.0f, rem_h};
    km_ui_begin_scroll(&surf->ui, "hg_tree_scr", rem_h, &h->tree_scroll_y);

    float row_h       = 22.0f;
    float inner_row_w = list_vp.w - 14.0f;
    if (inner_row_w < 40.0f)
        inner_row_w = 40.0f;

    if (h->dragging) {
        h->drop_mode       = 0;
        h->drop_target_id  = 0u;
        h->drop_target_idx = 0u;
        h->drop_invalid    = false;
        if (root_drop) {
            h->drop_mode      = 1;
            h->drop_target_id = 0u;
        }
    }

    for (size_t fi = 0u; fi < flat_cnt; ++fi) {
        size_t             ei     = flat[fi].idx;
        StudioSceneEntity* e      = &sc->entities[ei];
        KmRect             rr     = {list_vp.x + 4.0f, surf->ui.cursor_y, inner_row_w, row_h};
        KmRect             vis_rr = km_rect_intersect(rr, list_vp);
        bool               vis    = (vis_rr.w > 1.0f && vis_rr.h > 1.0f);

        if (vis && h->row_count < STUDIO_SCENE_MAX_ENTITIES) {
            h->rows[h->row_count++] = (StudioHierarchyRowHit){
                .entity_id  = e->id,
                .entity_idx = ei,
                .depth      = flat[fi].depth,
                .row_rect   = vis_rr,
            };
        }

        bool is_sel = ((int32_t)ei == sc->selected_idx);
        bool hov    = vis && km_rect_contains(vis_rr, mx, my);

        if (vis && h->dragging && km_rect_contains(vis_rr, mx, my)) {
            float rel_y = (my - rr.y) / row_h;
            if (rel_y < 0.24f) {
                h->drop_mode       = 2;
                h->drop_target_idx = ei;
                h->drop_invalid =
                    (e->id == h->drag_entity_id) ||
                    (e->parent_id != 0u && studio_scene_is_ancestor(sc, h->drag_entity_id, e->parent_id));
            } else if (rel_y > 0.76f) {
                h->drop_mode       = 3;
                h->drop_target_idx = ei;
                h->drop_invalid =
                    (e->id == h->drag_entity_id) ||
                    (e->parent_id != 0u && studio_scene_is_ancestor(sc, h->drag_entity_id, e->parent_id));
            } else {
                h->drop_mode       = 1;
                h->drop_target_id  = e->id;
                h->drop_target_idx = ei;
                h->drop_invalid =
                    (e->id == h->drag_entity_id) || studio_scene_is_ancestor(sc, h->drag_entity_id, e->id);
            }
        }

        if (vis) {
            KmColor bg = is_sel ? km_color_rgb(48, 86, 136)
                                : (hov ? km_color_rgb(36, 44, 60)
                                       : ((fi % 2u == 0u) ? km_color_rgb(20, 24, 32) : km_color_rgb(23, 27, 36)));
            km_draw_rect(&surf->dl, rr, bg);
            if (is_sel)
                km_draw_rect_lines(&surf->dl, rr, 1.0f, km_color_rgb(96, 184, 255));

            float indent = 6.0f + (float)flat[fi].depth * 14.0f;
            if (indent > inner_row_w - 48.0f)
                indent = inner_row_w - 48.0f;
            KmRect arrow_r = {rr.x + indent, rr.y + 3.0f, 16.0f, 16.0f};
            if (flat[fi].has_children) {
                hierarchy_draw_text(
                    surf, e->expanded ? "v" : ">", arrow_r.x + 2.0f, rr.y + 3.0f, 1.0f, km_color_rgb(176, 204, 242));
            } else {
                hierarchy_draw_text(surf, "-", arrow_r.x + 2.0f, rr.y + 3.0f, 1.0f, km_color_rgb(104, 118, 142));
            }

            KmRect sw = {arrow_r.x + 17.0f, rr.y + 5.0f, 10.0f, 10.0f};
            km_draw_rect(&surf->dl, sw, km_color_rgba(e->r, e->g, e->b, e->a));
            km_draw_rect_lines(&surf->dl, sw, 1.0f, km_color_rgb(190, 206, 228));

            char row_lbl[128];
            if (e->asset_ref[0]) {
                snprintf(row_lbl, sizeof(row_lbl), "%s [%s -> %.24s]", e->name, e->kind, e->asset_ref);
            } else {
                snprintf(row_lbl, sizeof(row_lbl), "%s [%s]", e->name, e->kind);
            }
            hierarchy_draw_text(surf,
                                row_lbl,
                                sw.x + 15.0f,
                                rr.y + 3.0f,
                                1.0f,
                                is_sel ? km_color_rgb(244, 249, 255) : km_color_rgb(212, 222, 238));

            /* Highlight active hierarchy D&D target */
            if (h->dragging && h->drop_mode == 1 && h->drop_target_id == e->id) {
                KmColor dcol = h->drop_invalid ? km_color_rgb(235, 86, 94) : km_color_rgb(102, 210, 255);
                km_draw_rect_lines(&surf->dl, rr, 1.5f, dcol);
            } else if (h->dragging && (h->drop_mode == 2 || h->drop_mode == 3) && h->drop_target_idx == ei) {
                KmColor dcol = h->drop_invalid ? km_color_rgb(235, 86, 94) : km_color_rgb(102, 210, 255);
                float   ly   = (h->drop_mode == 2) ? rr.y : (rr.y + row_h - 2.0f);
                km_draw_rect(&surf->dl, (KmRect){rr.x, ly, rr.w, 2.5f}, dcol);
            }

            if (surf->input.mouse_pressed[KM_MOUSE_LEFT] && !h->dragging && km_rect_contains(vis_rr, mx, my)) {
                if (flat[fi].has_children && km_rect_contains(arrow_r, mx, my)) {
                    e->expanded = !e->expanded;
                } else {
                    sc->selected_idx   = (int32_t)ei;
                    h->drag_pending    = !live_mode;
                    h->dragging        = false;
                    h->drag_entity_id  = e->id;
                    h->drag_entity_idx = ei;
                    h->drag_start_x    = mx;
                    h->drag_start_y    = my;
                    h->drag_cur_x      = mx;
                    h->drag_cur_y      = my;
                }
            }
        }

        surf->ui.cursor_y += row_h + 2.0f;
        surf->ui.row_col_idx = 0;
    }

    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    if ((h->drag_pending || h->dragging) &&
        (!surf->input.mouse_down[KM_MOUSE_LEFT] || surf->input.mouse_released[KM_MOUSE_LEFT])) {
        hierarchy_apply_drop(h, sc);
        h->drag_pending = false;
        h->dragging     = false;
        h->drop_mode    = 0;
    }

    /* ── Bottom Panel: Selected Entity Inspector & Live Scheme REPL ── */
    km_ui_begin_panel(&surf->ui, live_mode ? "Inspector [LIVE]" : "Inspector", insp_r);
    float insp_scr_h = (insp_r.y + insp_r.h - pad) - (surf->ui.cursor_y + sp);
    if (insp_scr_h < 32.0f)
        insp_scr_h = 32.0f;
    km_ui_begin_scroll(&surf->ui, "hg_insp_scr", insp_scr_h, &h->insp_scroll_y);

    if (sc->selected_idx >= 0 && (size_t)sc->selected_idx < sc->entity_count &&
        sc->entities[sc->selected_idx].active) {
        StudioSceneEntity* sel = &sc->entities[sc->selected_idx];

        if (!live_mode) {
            km_ui_row(&surf->ui, 20.0f, 1);
            km_ui_text_input(&surf->ui, "hi_name", sel->name, sizeof(sel->name));

            km_ui_row(&surf->ui, 20.0f, 2);
            char k_lbl[48];
            snprintf(k_lbl, sizeof(k_lbl), "Kind: %s", sel->kind);
            if (km_ui_button(&surf->ui, "hi_kind", k_lbl))
                hierarchy_cycle_kind(sel);

            if (sel->parent_id != 0u) {
                int32_t pi = studio_scene_find_index_by_id(sc, sel->parent_id);
                char    p_lbl[64];
                snprintf(p_lbl, sizeof(p_lbl), "Unparent (%s)", (pi >= 0) ? sc->entities[pi].name : "#");
                if (km_ui_button(&surf->ui, "hi_unpar", p_lbl))
                    sel->parent_id = 0u;
            } else {
                km_ui_label(&surf->ui, "Parent: Root");
            }

            km_ui_row(&surf->ui, 18.0f, 2);
            float prev_x = sel->x;
            float prev_y = sel->y;
            km_ui_slider(&surf->ui, "hi_x", "X", &sel->x, 0.0f, (float)STUDIO_STAGE_W);
            km_ui_slider(&surf->ui, "hi_y", "Y", &sel->y, 0.0f, (float)STUDIO_STAGE_H);
            float ddx = sel->x - prev_x;
            float ddy = sel->y - prev_y;
            if (ddx != 0.0f || ddy != 0.0f) {
                sel->x = prev_x;
                sel->y = prev_y;
                studio_scene_translate_subtree(sc, (size_t)sc->selected_idx, ddx, ddy);
            }

            km_ui_slider(&surf->ui, "hi_w", "W", &sel->sx, 8.0f, (float)STUDIO_STAGE_W);
            km_ui_slider(&surf->ui, "hi_h", "H", &sel->sy, 8.0f, (float)STUDIO_STAGE_H);

            float rf = (float)sel->r;
            float gf = (float)sel->g;
            float bf = (float)sel->b;
            km_ui_row(&surf->ui, 18.0f, 3);
            if (km_ui_slider(&surf->ui, "hi_cr", "R", &rf, 0.0f, 255.0f))
                sel->r = (uint8_t)rf;
            if (km_ui_slider(&surf->ui, "hi_cg", "G", &gf, 0.0f, 255.0f))
                sel->g = (uint8_t)gf;
            if (km_ui_slider(&surf->ui, "hi_cb", "B", &bf, 0.0f, 255.0f))
                sel->b = (uint8_t)bf;

            km_ui_row(&surf->ui, 20.0f, 1);
            km_ui_text_input(&surf->ui, "hi_asset", sel->asset_ref, sizeof(sel->asset_ref));

            km_ui_row(&surf->ui, 18.0f, 2);
            km_ui_checkbox(&surf->ui, "hi_dyn", "Dynamic Body", &sel->dynamic_body);
            km_ui_swatch(&surf->ui, "hi_sw", "Color", km_color_rgba(sel->r, sel->g, sel->b, sel->a), false);
        } else {
            km_ui_row(&surf->ui, 18.0f, 1);
            char live_lbl[128];
            snprintf(live_lbl,
                     sizeof(live_lbl),
                     "%s [%s] (%.0f, %.0f)",
                     sel->name,
                     sel->kind,
                     (double)sel->x,
                     (double)sel->y);
            km_ui_label(&surf->ui, live_lbl);
        }
    } else {
        km_ui_row(&surf->ui, 20.0f, 1);
        km_ui_label(&surf->ui, "Select a node in Scene Graph or Stage");
    }

    /* Compact Scheme REPL inside Inspector */
    km_ui_row(&surf->ui, 20.0f, 1);
    bool repl_had_focus = (surf->ui.focus_id != 0u && surf->ui.text_edit_id == surf->ui.focus_id);
    km_ui_text_input(&surf->ui, "hi_repl", sc->eval_expr, sizeof(sc->eval_expr));
    bool enter_submit = repl_had_focus && surf->input.keys_pressed[KM_KEY_ENTER];
    km_ui_row(&surf->ui, 20.0f, 1);
    if (km_ui_button(&surf->ui, "hi_eval", "Eval Scheme") || enter_submit) {
        char o[512] = {0}, e[256] = {0};
        studio_scene_eval_scheme(sc, sc->eval_expr, o, sizeof(o), e, sizeof(e));
    }
    if (sc->eval_error[0]) {
        char err_lbl[256];
        snprintf(err_lbl, sizeof(err_lbl), "ERR: %.240s", sc->eval_error);
        km_ui_label(&surf->ui, err_lbl);
    } else if (sc->eval_output[0]) {
        char out_lbl[256];
        snprintf(out_lbl, sizeof(out_lbl), "=> %.240s", sc->eval_output);
        km_ui_label(&surf->ui, out_lbl);
    }

    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    /* Floating ghost pill when dragging an entity inside Scene Graph */
    if (h->dragging) {
        const StudioSceneEntity* de =
            (h->drag_entity_idx < sc->entity_count && sc->entities[h->drag_entity_idx].active)
                ? &sc->entities[h->drag_entity_idx]
                : nullptr;
        char ghost[96];
        snprintf(ghost,
                 sizeof(ghost),
                 "%s -> %s",
                 de ? de->name : "Entity",
                 h->drop_invalid
                     ? "Invalid Cycle"
                     : (h->drop_mode == 1
                            ? (h->drop_target_id == 0u ? "Root" : "Reparent")
                            : (h->drop_mode == 2 ? "Move Before" : (h->drop_mode == 3 ? "Move After" : "Move"))));
        KmRect gr = {h->drag_cur_x + 10.0f, h->drag_cur_y + 10.0f, 176.0f, 22.0f};
        km_draw_rect(&surf->dl, gr, km_color_rgba(24, 32, 46, 238));
        km_draw_rect_lines(
            &surf->dl, gr, 1.5f, h->drop_invalid ? km_color_rgb(235, 86, 94) : km_color_rgb(108, 200, 255));
        hierarchy_draw_text(surf, ghost, gr.x + 6.0f, gr.y + 4.0f, 1.0f, km_color_rgb(240, 246, 255));
    }

    snprintf(surf->status_line, sizeof(surf->status_line), "Hierarchy (%zu nodes)", sc->entity_count);
}

static const KmAppKernelVTable STUDIO_HIERARCHY_VTABLE = {
    .name             = "hierarchy",
    .display_name     = "Hierarchy",
    .extension        = nullptr,
    .thread_policy    = KM_KERNEL_THREAD_MAIN_ONLY,
    .create           = hierarchy_create,
    .destroy          = hierarchy_destroy,
    .open_file        = nullptr,
    .save_file        = nullptr,
    .serialize_dron   = nullptr,
    .deserialize_dron = nullptr,
    .tick_and_draw    = hierarchy_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = nullptr,
    .register_scheme  = nullptr,
};

const KmAppKernelVTable* studio_hierarchy_kernel_vtable(void) {
    return &STUDIO_HIERARCHY_VTABLE;
}
