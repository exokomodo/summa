#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_browser.h>
#include <studio/studio_dock.h>
#include <sys/stat.h>

static void* browser_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    StudioBrowserState* b = calloc(1u, sizeof(*b));
    if (b) {
        b->selected_idx     = -1;
        b->drag_item_idx    = -1;
        b->focus_ws_request = -1;
        b->needs_rescan     = true;
    }
    return b;
}

static void browser_destroy(void* ptr) {
    free(ptr);
}

void studio_browser_bind(StudioBrowserState* b, StudioProject* project, StudioAssetBus* bus, StudioSceneState* scene) {
    if (!b)
        return;
    b->project      = project;
    b->asset_bus    = bus;
    b->scene        = scene;
    b->needs_rescan = true;
}

static bool browser_path_is_file(const char* p) {
    struct stat st = {0};
    return p && *p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static bool browser_classify_file(const char* name, const char** out_kind, int* out_ws_id) {
    if (!name || !*name)
        return false;
    if (strcmp(name, "project.dron") == 0)
        return false;
    size_t len = strlen(name);
    if (len > 4u && strcmp(name + len - 4u, ".scm") == 0) {
        *out_kind  = "script";
        *out_ws_id = STUDIO_WS_BRED;
        return true;
    }
    if (strstr(name, ".scene.dron") || strcmp(name, "scene.dron") == 0) {
        *out_kind  = "scene";
        *out_ws_id = STUDIO_WS_SCENE;
        return true;
    }
    if (strstr(name, ".sprite.dron")) {
        *out_kind  = "sprite";
        *out_ws_id = STUDIO_WS_PIXELART;
        return true;
    }
    if (strstr(name, ".tex.dron")) {
        *out_kind  = "texture";
        *out_ws_id = STUDIO_WS_TEXTURE;
        return true;
    }
    if (strstr(name, ".mesh.dron") || strstr(name, ".obj") || strstr(name, ".gltf") || strstr(name, ".glb")) {
        *out_kind  = "mesh";
        *out_ws_id = STUDIO_WS_MODELER;
        return true;
    }
    if (strstr(name, ".sfx.dron")) {
        *out_kind  = "sfx";
        *out_ws_id = STUDIO_WS_SFX;
        return true;
    }
    if (strstr(name, ".song.dron")) {
        *out_kind  = "daw";
        *out_ws_id = STUDIO_WS_DAW;
        return true;
    }
    if (strstr(name, ".physics.dron")) {
        *out_kind  = "spitball";
        *out_ws_id = STUDIO_WS_SPITBALL;
        return true;
    }
    return false;
}

static int browser_ws_for_kind(const char* kind) {
    if (!kind)
        return STUDIO_WS_SCENE;
    if (strcmp(kind, "script") == 0 || strcmp(kind, "bred") == 0)
        return STUDIO_WS_BRED;
    if (strcmp(kind, "scene") == 0)
        return STUDIO_WS_SCENE;
    if (strcmp(kind, "sprite") == 0 || strcmp(kind, "pixelart") == 0)
        return STUDIO_WS_PIXELART;
    if (strcmp(kind, "texture") == 0)
        return STUDIO_WS_TEXTURE;
    if (strcmp(kind, "mesh") == 0 || strcmp(kind, "modeler") == 0)
        return STUDIO_WS_MODELER;
    if (strcmp(kind, "sfx") == 0)
        return STUDIO_WS_SFX;
    if (strcmp(kind, "daw") == 0 || strcmp(kind, "song") == 0)
        return STUDIO_WS_DAW;
    if (strcmp(kind, "spitball") == 0 || strcmp(kind, "physics") == 0)
        return STUDIO_WS_SPITBALL;
    return STUDIO_WS_SCENE;
}

static void browser_upsert_item(StudioBrowserState* b,
                                const char*         kind,
                                const char*         name,
                                const char*         path,
                                int                 ws_id,
                                uint64_t            version,
                                bool                on_disk) {
    if (!b || !kind || !name || !*name)
        return;
    for (size_t i = 0u; i < b->item_count; ++i) {
        StudioAssetItem* it        = &b->items[i];
        bool             same_path = (path && *path && it->path[0] && strcmp(it->path, path) == 0);
        bool             same_key  = (strcmp(it->kind, kind) == 0 && strcmp(it->name, name) == 0);
        if (same_path || same_key) {
            if (path && *path && (!it->path[0] || on_disk))
                snprintf(it->path, sizeof(it->path), "%.511s", path);
            if (version > it->version)
                it->version = version;
            if (on_disk)
                it->on_disk = true;
            return;
        }
    }
    if (b->item_count >= STUDIO_BROWSER_MAX_ITEMS)
        return;
    StudioAssetItem* it = &b->items[b->item_count++];
    memset(it, 0, sizeof(*it));
    snprintf(it->kind, sizeof(it->kind), "%.31s", kind);
    snprintf(it->name, sizeof(it->name), "%.127s", name);
    if (path && *path)
        snprintf(it->path, sizeof(it->path), "%.511s", path);
    it->ws_id   = ws_id;
    it->version = version;
    it->on_disk = on_disk;
}

static void browser_scan_dir(StudioBrowserState* b, const char* dir_path) {
    if (!b || !dir_path || !*dir_path)
        return;
    DIR* d = opendir(dir_path);
    if (!d)
        return;
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr && b->item_count < STUDIO_BROWSER_MAX_ITEMS) {
        if (ent->d_name[0] == '.')
            continue;
        const char* kind  = nullptr;
        int         ws_id = STUDIO_WS_SCENE;
        if (!browser_classify_file(ent->d_name, &kind, &ws_id))
            continue;
        char full[768];
        snprintf(full, sizeof(full), "%.500s/%.250s", dir_path, ent->d_name);
        if (!browser_path_is_file(full))
            continue;
        browser_upsert_item(b, kind, ent->d_name, full, ws_id, 1u, true);
    }
    closedir(d);
}

void studio_browser_rescan(StudioBrowserState* b) {
    if (!b)
        return;
    b->item_count   = 0u;
    b->needs_rescan = false;

    const char* root       = (b->project && b->project->root_dir[0]) ? b->project->root_dir : ".";
    const char* entry_scm  = (b->project && b->project->entry_script[0]) ? b->project->entry_script : "main.scm";
    const char* scene_file = (b->project && b->project->scene_file[0]) ? b->project->scene_file : "scene.dron";

    char main_p[768];
    char scene_p[768];
    snprintf(main_p, sizeof(main_p), "%.500s/%.250s", root, entry_scm);
    snprintf(scene_p, sizeof(scene_p), "%.500s/%.250s", root, scene_file);
    browser_upsert_item(b, "script", entry_scm, main_p, STUDIO_WS_BRED, 1u, browser_path_is_file(main_p));
    browser_upsert_item(b, "scene", scene_file, scene_p, STUDIO_WS_SCENE, 1u, browser_path_is_file(scene_p));

    /* Live authoring tools always appear as draggable / inspectable assets */
    browser_upsert_item(b, "sprite", "pixelart.sprite.dron", "", STUDIO_WS_PIXELART, 1u, false);
    browser_upsert_item(b, "texture", "texture.tex.dron", "", STUDIO_WS_TEXTURE, 1u, false);
    browser_upsert_item(b, "mesh", "modeler.mesh.dron", "", STUDIO_WS_MODELER, 1u, false);
    browser_upsert_item(b, "sfx", "sfx.sfx.dron", "", STUDIO_WS_SFX, 1u, false);
    browser_upsert_item(b, "daw", "daw.song.dron", "", STUDIO_WS_DAW, 1u, false);
    browser_upsert_item(b, "spitball", "spitball.physics.dron", "", STUDIO_WS_SPITBALL, 1u, false);

    if (b->project) {
        for (size_t i = 0u; i < b->project->asset_count; ++i) {
            const StudioProjectAsset* a = &b->project->assets[i];
            if (!a->active)
                continue;
            char full[768] = "";
            bool on_disk   = false;
            if (a->path[0]) {
                if (a->path[0] == '/')
                    snprintf(full, sizeof(full), "%.767s", a->path);
                else
                    snprintf(full, sizeof(full), "%.500s/%.250s", root, a->path);
                on_disk = browser_path_is_file(full);
            }
            const char* disp = a->path[0] ? a->path : a->name;
            const char* sl   = strrchr(disp, '/');
            if (sl && sl[1])
                disp = sl + 1;
            int ws_id = browser_ws_for_kind(a->kind);
            browser_upsert_item(b, a->kind, disp, full, ws_id, a->version, on_disk);
        }
    }

    if (b->project && b->project->root_dir[0] && strcmp(b->project->root_dir, ".") != 0) {
        browser_scan_dir(b, b->project->root_dir);
        char assets_dir[768];
        snprintf(assets_dir, sizeof(assets_dir), "%.700s/assets", b->project->root_dir);
        browser_scan_dir(b, assets_dir);
    }

    if (b->asset_bus) {
        for (size_t i = 0u; i < b->asset_bus->entry_count; ++i) {
            const StudioAssetEntry* e = &b->asset_bus->entries[i];
            if (!e->active)
                continue;
            const char* kind    = strcmp(e->kind, "song") == 0 ? "daw" : e->kind;
            int         ws      = browser_ws_for_kind(kind);
            bool        matched = false;
            for (size_t k = 0u; k < b->item_count; ++k) {
                if (strcmp(b->items[k].kind, kind) == 0) {
                    if (e->version > b->items[k].version)
                        b->items[k].version = e->version;
                    matched = true;
                }
            }
            if (!matched) {
                browser_upsert_item(b, kind, e->name, "", ws, e->version, false);
            }
        }
        b->last_bus_total = b->asset_bus->total_published;
    }

    if (b->selected_idx >= (int32_t)b->item_count)
        b->selected_idx = (int32_t)b->item_count - 1;
}

static bool browser_matches_filter(const StudioAssetItem* it, int filter_idx) {
    if (!it || filter_idx == 0)
        return true;
    switch (filter_idx) {
    case 1:
        return strcmp(it->kind, "script") == 0 || it->ws_id == STUDIO_WS_BRED;
    case 2:
        return strcmp(it->kind, "scene") == 0 || it->ws_id == STUDIO_WS_SCENE;
    case 3:
        return strcmp(it->kind, "sprite") == 0 || it->ws_id == STUDIO_WS_PIXELART;
    case 4:
        return strcmp(it->kind, "texture") == 0 || it->ws_id == STUDIO_WS_TEXTURE;
    case 5:
        return strcmp(it->kind, "mesh") == 0 || it->ws_id == STUDIO_WS_MODELER;
    case 6:
        return strcmp(it->kind, "sfx") == 0 || strcmp(it->kind, "daw") == 0 || it->ws_id == STUDIO_WS_SFX ||
               it->ws_id == STUDIO_WS_DAW;
    case 7:
        return strcmp(it->kind, "spitball") == 0 || strcmp(it->kind, "physics") == 0 ||
               it->ws_id == STUDIO_WS_SPITBALL;
    default:
        return true;
    }
}

static const char* browser_kind_badge(const char* kind, KmColor* out_col) {
    KmColor     c = km_color_rgb(108, 184, 255);
    const char* b = "AST";
    if (!kind)
        kind = "";
    if (strcmp(kind, "script") == 0) {
        c = km_color_rgb(92, 168, 255);
        b = "SCM";
    } else if (strcmp(kind, "scene") == 0) {
        c = km_color_rgb(80, 215, 225);
        b = "SCN";
    } else if (strcmp(kind, "sprite") == 0) {
        c = km_color_rgb(96, 225, 155);
        b = "SPR";
    } else if (strcmp(kind, "texture") == 0) {
        c = km_color_rgb(245, 165, 86);
        b = "TEX";
    } else if (strcmp(kind, "mesh") == 0) {
        c = km_color_rgb(185, 132, 248);
        b = "MSH";
    } else if (strcmp(kind, "sfx") == 0) {
        c = km_color_rgb(248, 208, 86);
        b = "SFX";
    } else if (strcmp(kind, "daw") == 0) {
        c = km_color_rgb(242, 122, 184);
        b = "DAW";
    } else if (strcmp(kind, "spitball") == 0 || strcmp(kind, "physics") == 0) {
        c = km_color_rgb(112, 228, 198);
        b = "PHY";
    }
    if (out_col)
        *out_col = c;
    return b;
}

static void browser_draw_text(const KmPaneSurface* surf, const char* text, float x, float y, float scale, KmColor c) {
    if (!surf || !text || !*text)
        return;
    KmDrawList* dl = (KmDrawList*)&surf->dl;
    if (surf->ui.theme.font_id != 0u)
        km_draw_text_font(dl, surf->ui.theme.font_id, text, x, y, c);
    else
        km_draw_text(dl, text, x, y, scale, c);
}

static void browser_fit_short(const KmPaneSurface* surf, const char* src, float max_w, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!src || !*src)
        return;
    if (surf->ui.theme.font_id != 0u) {
        if (km_ui_fit_text((KmUiContext*)&surf->ui, src, max_w, out, cap) > 0u)
            return;
    }
    size_t max_chars = (size_t)(max_w / 7.5f);
    if (max_chars >= cap)
        max_chars = cap - 1u;
    size_t slen = strlen(src);
    if (slen <= max_chars) {
        memcpy(out, src, slen + 1u);
    } else if (max_chars > 3u) {
        memcpy(out, src, max_chars - 3u);
        memcpy(out + (max_chars - 3u), "...", 4u);
    }
}

static void browser_request_open(StudioBrowserState* b, KmPaneSurface* surf, const StudioAssetItem* it) {
    if (!b || !it)
        return;
    if (it->on_disk && it->path[0]) {
        km_pane_surface_request_open(surf, studio_workspace_key_name(it->ws_id), it->path);
    } else {
        b->focus_ws_request = it->ws_id;
    }
}

static void browser_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    StudioBrowserState* b = ptr;
    if (!b || !surf)
        return;

    if (b->needs_rescan || (b->asset_bus && b->asset_bus->total_published != b->last_bus_total)) {
        studio_browser_rescan(b);
    }

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 25));

    float  bar_h = 30.0f;
    KmRect bar_r = {vp.x + 4.0f, vp.y + 4.0f, vp.w - 8.0f, bar_h};
    km_draw_rect(&surf->dl, bar_r, km_color_rgb(24, 28, 37));
    km_draw_rect_lines(&surf->dl, bar_r, 1.0f, km_color_rgb(50, 58, 76));

    static const char* const FILTERS[8] = {"All", "Scm", "Scn", "Spr", "Tex", "Msh", "Sfx", "Phy"};
    float                    saved_pad  = surf->ui.theme.padding;
    float                    saved_sp   = surf->ui.theme.spacing;
    surf->ui.theme.padding              = 3.0f;
    surf->ui.theme.spacing              = 3.0f;
    surf->ui.panel_rect                 = bar_r;
    surf->ui.in_panel                   = false;
    surf->ui.cursor_x                   = bar_r.x + 3.0f;
    surf->ui.cursor_y                   = bar_r.y + 3.0f;
    surf->ui.row_height                 = 24.0f;
    surf->ui.row_cols                   = 10;
    surf->ui.row_col_idx                = 0;

    for (int f = 0; f < 8; ++f) {
        char bid[16];
        char lbl[24];
        snprintf(bid, sizeof(bid), "as_f%d", f);
        if (f == b->filter_idx)
            snprintf(lbl, sizeof(lbl), "[%s]", FILTERS[f]);
        else
            snprintf(lbl, sizeof(lbl), "%s", FILTERS[f]);
        if (km_ui_button(&surf->ui, bid, lbl))
            b->filter_idx = f;
    }
    if (km_ui_button(&surf->ui, "as_ref", "Scan"))
        b->needs_rescan = true;

    bool has_sel = (b->selected_idx >= 0 && (size_t)b->selected_idx < b->item_count);
    if (km_ui_button_disabled(&surf->ui, "as_open", "Open", !has_sel) && has_sel) {
        browser_request_open(b, surf, &b->items[b->selected_idx]);
    }

    surf->ui.theme.padding = saved_pad;
    surf->ui.theme.spacing = saved_sp;

    /* Collect filtered indices */
    size_t vis_idx[STUDIO_BROWSER_MAX_ITEMS];
    size_t vis_cnt = 0u;
    for (size_t i = 0u; i < b->item_count; ++i) {
        if (browser_matches_filter(&b->items[i], b->filter_idx))
            vis_idx[vis_cnt++] = i;
    }

    float grid_y = vp.y + bar_h + 6.0f;
    float grid_h = (vp.y + vp.h - 4.0f) - grid_y;
    if (grid_h < 36.0f)
        grid_h = 36.0f;
    KmRect grid_vp = {vp.x + 4.0f, grid_y, vp.w - 8.0f, grid_h};

    surf->ui.in_panel    = true;
    surf->ui.panel_rect  = (KmRect){grid_vp.x - saved_pad, grid_y, grid_vp.w + 2.0f * saved_pad, grid_h};
    surf->ui.cursor_x    = grid_vp.x;
    surf->ui.cursor_y    = grid_y;
    surf->ui.row_height  = 24.0f;
    surf->ui.row_cols    = 1;
    surf->ui.row_col_idx = 0;

    float mx = surf->input.mouse_x;
    float my = surf->input.mouse_y;
    if (b->drag_pending) {
        if (!surf->input.mouse_down[KM_MOUSE_LEFT] || surf->input.mouse_released[KM_MOUSE_LEFT]) {
            b->drag_pending = false;
        } else {
            float dx = mx - b->drag_start_x;
            float dy = my - b->drag_start_y;
            if ((dx * dx + dy * dy) >= 36.0f && b->drag_item_idx >= 0 && (size_t)b->drag_item_idx < b->item_count) {
                b->drag_item        = b->items[b->drag_item_idx];
                b->drag_started_out = true;
                b->drag_pending     = false;
            }
        }
    }

    km_ui_begin_scroll(&surf->ui, "as_grid_scr", grid_h, &b->scroll_y);

    float avail_w = grid_vp.w - 16.0f;
    if (avail_w < 80.0f)
        avail_w = 80.0f;
    int cols = (int)floorf((avail_w + 6.0f) / 146.0f);
    if (cols < 1)
        cols = 1;
    if (cols > 8)
        cols = 8;
    float tile_w = floorf((avail_w - (float)(cols - 1) * 6.0f) / (float)cols);
    if (tile_w < 64.0f)
        tile_w = 64.0f;
    float tile_h = 54.0f;

    float  start_x = grid_vp.x + 4.0f;
    size_t rows_n  = (vis_cnt + (size_t)cols - 1u) / (size_t)cols;

    for (size_t row = 0u; row < rows_n; ++row) {
        float ry = surf->ui.cursor_y;
        for (int col = 0; col < cols; ++col) {
            size_t k = row * (size_t)cols + (size_t)col;
            if (k >= vis_cnt)
                break;
            size_t                 idx   = vis_idx[k];
            const StudioAssetItem* it    = &b->items[idx];
            KmRect                 tr    = {start_x + (float)col * (tile_w + 6.0f), ry, tile_w, tile_h};
            KmRect                 vis_t = km_rect_intersect(tr, grid_vp);
            if (vis_t.w <= 1.0f || vis_t.h <= 1.0f)
                continue;

            bool        is_sel = ((int32_t)idx == b->selected_idx);
            bool        hov    = km_rect_contains(vis_t, mx, my);
            KmColor     kcol   = km_color_rgb(108, 184, 255);
            const char* badge  = browser_kind_badge(it->kind, &kcol);

            km_draw_rect(&surf->dl,
                         tr,
                         is_sel ? km_color_rgb(44, 68, 102)
                                : (hov ? km_color_rgb(36, 44, 58) : km_color_rgb(24, 29, 39)));
            km_draw_rect_lines(&surf->dl,
                               tr,
                               is_sel ? 1.5f : 1.0f,
                               is_sel ? km_color_rgb(108, 200, 255)
                                      : (hov ? km_color_rgb(86, 108, 146) : km_color_rgb(52, 62, 80)));
            km_draw_rect(&surf->dl, (KmRect){tr.x, tr.y, 4.0f, tr.h}, kcol);

            KmRect b_r = {tr.x + 8.0f, tr.y + 6.0f, 34.0f, 16.0f};
            km_draw_rect(&surf->dl, b_r, km_color_rgba(kcol.r, kcol.g, kcol.b, 46));
            km_draw_rect_lines(&surf->dl, b_r, 1.0f, kcol);
            browser_draw_text(surf, badge, b_r.x + 4.0f, b_r.y + 1.0f, 0.9f, kcol);

            char meta[32];
            if (it->on_disk)
                snprintf(meta, sizeof(meta), "v%llu*", (unsigned long long)it->version);
            else
                snprintf(meta, sizeof(meta), "v%llu", (unsigned long long)it->version);
            browser_draw_text(surf, meta, tr.x + 48.0f, tr.y + 7.0f, 0.9f, km_color_rgb(154, 170, 196));

            char fitted[64];
            browser_fit_short(surf, it->name, tr.w - 14.0f, fitted, sizeof(fitted));
            browser_draw_text(surf,
                              fitted,
                              tr.x + 8.0f,
                              tr.y + 28.0f,
                              1.0f,
                              is_sel ? km_color_rgb(245, 250, 255) : km_color_rgb(220, 228, 242));

            if (hov && surf->input.mouse_pressed[KM_MOUSE_LEFT]) {
                b->selected_idx = (int32_t)idx;
                if (surf->input.mouse_clicks[KM_MOUSE_LEFT] >= 2) {
                    browser_request_open(b, surf, it);
                    b->drag_pending = false;
                } else {
                    b->drag_pending  = true;
                    b->drag_item_idx = (int32_t)idx;
                    b->drag_start_x  = mx;
                    b->drag_start_y  = my;
                }
            }
        }
        surf->ui.cursor_y += tile_h + 6.0f;
        surf->ui.row_col_idx = 0;
    }

    km_ui_end_scroll(&surf->ui);
    surf->ui.in_panel = false;

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "Assets (%zu/%zu) | Drag onto Scene/Hierarchy or double-click",
             vis_cnt,
             b->item_count);
}

static const KmAppKernelVTable STUDIO_BROWSER_VTABLE = {
    .name             = "assets",
    .display_name     = "Assets",
    .extension        = nullptr,
    .thread_policy    = KM_KERNEL_THREAD_MAIN_ONLY,
    .create           = browser_create,
    .destroy          = browser_destroy,
    .open_file        = nullptr,
    .save_file        = nullptr,
    .serialize_dron   = nullptr,
    .deserialize_dron = nullptr,
    .tick_and_draw    = browser_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = nullptr,
    .register_scheme  = nullptr,
};

const KmAppKernelVTable* studio_browser_kernel_vtable(void) {
    return &STUDIO_BROWSER_VTABLE;
}
