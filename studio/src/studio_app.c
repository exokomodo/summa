#include <bred/bred_kernel.h>
#include <daw/daw_kernel.h>
#include <modeler/modeler_kernel.h>
#include <pixelart/pixelart_kernel.h>
#include <sfx/sfx_kernel.h>
#include <spitball/spitball_kernel.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_app.h>
#include <studio/studio_export.h>
#include <terminal/terminal_kernel.h>
#include <texture/texture_kernel.h>

typedef const KmAppKernelVTable* (*StudioVTableFn)(void);

static const StudioVTableFn STUDIO_VTABLES[STUDIO_WS_COUNT] = {
    [STUDIO_WS_SCENE]    = studio_scene_kernel_vtable,
    [STUDIO_WS_BRED]     = bred_kernel_vtable,
    [STUDIO_WS_TERMINAL] = terminal_kernel_vtable,
    [STUDIO_WS_MODELER]  = modeler_kernel_vtable,
    [STUDIO_WS_TEXTURE]  = texture_kernel_vtable,
    [STUDIO_WS_PIXELART] = pixelart_kernel_vtable,
    [STUDIO_WS_SFX]      = sfx_kernel_vtable,
    [STUDIO_WS_DAW]      = daw_kernel_vtable,
    [STUDIO_WS_SPITBALL] = spitball_kernel_vtable,
};

typedef struct {
    StudioWorkspace* ws;
    float            dt;
    bool             ran;
} StudioPhase2Task;

static KmFontId studio_load_default_font(KmEngine* eng, float pixel_height) {
    static const char* const SYSTEM_FONTS[] = {
        "/System/Library/Fonts/SFNSMono.ttf",
        "/System/Library/Fonts/Monaco.ttf",
        "/System/Library/Fonts/Supplemental/Andale Mono.ttf",
        "/System/Library/Fonts/Menlo.ttc",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/liberation-mono/LiberationMono-Regular.ttf",
        "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
    };
    for (size_t i = 0; i < sizeof(SYSTEM_FONTS) / sizeof(SYSTEM_FONTS[0]); ++i) {
        KmFontId id = km_font_load_ttf_file(&eng->fonts, &eng->textures, SYSTEM_FONTS[i], pixel_height);
        if (id != 0u)
            return id;
    }
    return 0u;
}

static void
studio_draw_text_ui(KmDrawList* dl, KmFontId font, const char* text, float x, float y, float scale, KmColor c) {
    if (!text || !*text)
        return;
    if (font != 0u)
        km_draw_text_font(dl, font, text, x, y, c);
    else
        km_draw_text(dl, text, x, y, scale, c);
}

static const char* studio_ext_of(const char* path) {
    if (!path)
        return "";
    const char* slash = strrchr(path, '/');
    const char* base  = slash ? slash + 1 : path;
    const char* dot   = strchr(base, '.');
    return dot ? dot : "";
}

char* studio_app_copy_live_script(const StudioApp* app) {
    if (!app)
        return nullptr;
    BredKernelState* bks = app->workspaces[STUDIO_WS_BRED].kernel.state;
    BredEditor*      ed  = bred_kernel_editor(bks);
    if (!ed)
        return nullptr;

    BredBuffer* target = nullptr;
    size_t      idx    = bred_editor_find_buffer(ed, "main.scm");
    if (idx != BRED_INVALID_IDX) {
        target = &ed->buffers[idx];
    } else {
        BredBuffer* ab = bred_editor_active_buffer(ed);
        if (ab && ab->mode == BRED_MODE_SCHEME)
            target = ab;
    }
    if (!target)
        return nullptr;
    return bred_buffer_to_string(target, nullptr);
}

bool studio_app_push_script_to_bred(StudioApp* app, const char* script) {
    if (!app || !script)
        return false;
    BredKernelState* bks = app->workspaces[STUDIO_WS_BRED].kernel.state;
    BredEditor*      ed  = bred_kernel_editor(bks);
    if (!ed)
        return false;

    size_t idx = bred_editor_find_or_create_buffer(ed, "main.scm");
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];
    if (!bred_buffer_set_text(buf, script))
        return false;
    buf->mode  = BRED_MODE_SCHEME;
    buf->dirty = false;
    bred_editor_switch_to_buffer_idx(ed, idx);
    snprintf(ed->echo, sizeof(ed->echo), "main.scm loaded — edit & hit Play in Studio");
    return true;
}

bool studio_app_set_playing(StudioApp* app, bool play) {
    if (!app)
        return false;
    StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    if (!sc)
        return false;

    if (!play) {
        studio_scene_stop_play(sc);
        snprintf(app->status_msg, sizeof(app->status_msg), "Stopped — restored stage entities");
        return true;
    }

    char*       live = studio_app_copy_live_script(app);
    const char* src  = (live && strstr(live, "km-draw") != nullptr) ? live : nullptr;
    bool        ok   = studio_scene_start_play(sc, src);
    free(live);
    studio_dock_focus_workspace(&app->dock, STUDIO_WS_SCENE);
    if (ok) {
        snprintf(app->status_msg, sizeof(app->status_msg), "Playing main.scm — WASD/Arrows + Space in Scene");
    } else {
        snprintf(app->status_msg, sizeof(app->status_msg), "Script error: %.180s", sc->runtime_err);
    }
    return ok;
}

bool studio_app_open_file(StudioApp* app, const char* kind_or_null, const char* path, char* err_buf, size_t err_cap) {
    if (!app || !path || !*path)
        return false;

    const char* ext    = studio_ext_of(path);
    int         target = -1;

    if (kind_or_null && *kind_or_null) {
        target = studio_workspace_from_name(kind_or_null);
    }
    if (target < 0) {
        if (strstr(ext, ".scene.dron") || strcmp(path, "scene.dron") == 0)
            target = STUDIO_WS_SCENE;
        else if (strstr(ext, ".sprite.dron"))
            target = STUDIO_WS_PIXELART;
        else if (strstr(ext, ".tex.dron"))
            target = STUDIO_WS_TEXTURE;
        else if (strstr(ext, ".mesh.dron") || strstr(ext, ".obj") || strstr(ext, ".gltf") || strstr(ext, ".glb"))
            target = STUDIO_WS_MODELER;
        else if (strstr(ext, ".sfx.dron"))
            target = STUDIO_WS_SFX;
        else if (strstr(ext, ".song.dron"))
            target = STUDIO_WS_DAW;
        else if (strstr(ext, ".physics.dron"))
            target = STUDIO_WS_SPITBALL;
        else if (strstr(ext, ".term.dron"))
            target = STUDIO_WS_TERMINAL;
        else
            target = STUDIO_WS_BRED;
    }

    StudioWorkspace* ws = &app->workspaces[target];
    if (!ws->kernel.vt || !ws->kernel.vt->open_file || !ws->kernel.state) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "workspace %s cannot open files", studio_workspace_short_name(target));
        return false;
    }
    bool ok = ws->kernel.vt->open_file(ws->kernel.state, path, err_buf, err_cap);
    if (ok) {
        studio_dock_focus_workspace(&app->dock, target);
        snprintf(app->status_msg,
                 sizeof(app->status_msg),
                 "Opened %.180s in %s",
                 path,
                 studio_workspace_short_name(target));
    }
    return ok;
}

bool studio_app_save_all(StudioApp* app, const char* dir_or_null, char* err_buf, size_t err_cap) {
    if (!app)
        return false;
    const char* dir = (dir_or_null && *dir_or_null) ? dir_or_null : app->project.root_dir;
    if (!studio_export_cartridge_dir(app, dir, err_buf, err_cap))
        return false;
    snprintf(app->status_msg, sizeof(app->status_msg), "Saved .dron project + assets to %.160s", dir);
    return true;
}

bool studio_app_init(StudioApp*  app,
                     uint32_t    width,
                     uint32_t    height,
                     uint32_t    workers,
                     const char* project_dir_or_null,
                     const char* layout_or_null,
                     char*       err_buf,
                     size_t      err_cap) {
    if (!app)
        return false;
    memset(app, 0, sizeof(*app));
    if (width < 320u)
        width = 1440u;
    if (height < 240u)
        height = 900u;
    if (workers > 4u)
        workers = 4u;

    if (!km_engine_init(&app->engine, width, height, 1ULL)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "km_engine_init failed");
        return false;
    }

    app->ui_font                 = studio_load_default_font(&app->engine, 14.0f);
    app->engine.ui.theme.font_id = app->ui_font;

    app->jobs     = workers > 0u ? km_job_system_create(workers) : nullptr;
    app->threaded = (workers > 0u && app->jobs != nullptr);

    studio_asset_bus_init(&app->asset_bus);
    studio_dock_init(&app->dock);

    if (project_dir_or_null && *project_dir_or_null) {
        if (!studio_project_load(&app->project, project_dir_or_null, err_buf, err_cap)) {
            studio_project_init(&app->project, "SummaApp", project_dir_or_null);
            studio_project_scaffold_dir(&app->project, project_dir_or_null, nullptr, 0u);
        }
    } else {
        studio_project_init(&app->project, "SummaApp", ".");
    }

    const char* chosen_layout = (layout_or_null && *layout_or_null) ? layout_or_null : app->project.default_layout;
    if (!studio_dock_apply_preset(&app->dock, chosen_layout)) {
        snprintf(app->status_msg, sizeof(app->status_msg), "Unknown layout '%.40s'; using starter", chosen_layout);
    } else {
        snprintf(app->status_msg,
                 sizeof(app->status_msg),
                 "Studio ready (%s | %u workers) — Drag tabs to rearrange or open + Tools",
                 app->dock.current_layout,
                 app->jobs ? (unsigned)km_job_system_worker_count(app->jobs) : 0u);
    }

    KmRect work_area = {0.0f,
                        (float)STUDIO_TOOLBAR_H,
                        (float)width,
                        (height > STUDIO_TOOLBAR_H) ? (float)(height - STUDIO_TOOLBAR_H) : 100.0f};
    studio_dock_layout(&app->dock, work_area);

    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        app->workspaces[i].id       = (StudioWorkspaceId)i;
        const KmAppKernelVTable* vt = STUDIO_VTABLES[i] ? STUDIO_VTABLES[i]() : nullptr;
        if (!vt || !km_app_kernel_init(&app->workspaces[i].kernel, vt, &app->engine, app->jobs)) {
            if (err_buf && err_cap)
                snprintf(err_buf, err_cap, "failed initializing workspace %d", i);
            studio_app_destroy(app);
            return false;
        }
        KmRect init_vp = {0.0f, 0.0f, (float)width * 0.5f, (float)height * 0.5f};
        km_pane_surface_init(&app->workspaces[i].surface, init_vp, &app->engine.fonts);
        app->workspaces[i].surface.ui.theme.font_id = app->ui_font;
    }

    bool opened_project_main = false;
    if (project_dir_or_null && *project_dir_or_null) {
        char sc_path[1024];
        snprintf(sc_path, sizeof(sc_path), "%.750s/%.250s", app->project.root_dir, app->project.scene_file);
        FILE* sf = fopen(sc_path, "rb");
        if (sf) {
            fclose(sf);
            app->workspaces[STUDIO_WS_SCENE].kernel.vt->open_file(
                app->workspaces[STUDIO_WS_SCENE].kernel.state, sc_path, nullptr, 0u);
        }
        char main_path[1024];
        snprintf(main_path, sizeof(main_path), "%.750s/%.250s", app->project.root_dir, app->project.entry_script);
        FILE* mf = fopen(main_path, "rb");
        if (mf) {
            fclose(mf);
            opened_project_main = app->workspaces[STUDIO_WS_BRED].kernel.vt->open_file(
                app->workspaces[STUDIO_WS_BRED].kernel.state, main_path, nullptr, 0u);
        }
    }
    if (!opened_project_main) {
        studio_app_push_script_to_bred(app, studio_scene_starter_script());
    }

    studio_app_init_mcp(app, nullptr);
    return true;
}

void studio_app_destroy(StudioApp* app) {
    if (!app)
        return;
    studio_app_stop_gui_mcp_thread(app);
    km_engine_set_audio_ring(&app->engine, nullptr);

    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        if (app->workspaces[i].kernel.state) {
            km_cancel_token_bump(&app->workspaces[i].kernel.cancel);
        }
    }
    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        km_pane_surface_free(&app->workspaces[i].surface, &app->engine);
        km_app_kernel_destroy(&app->workspaces[i].kernel);
    }
    if (app->jobs) {
        km_job_system_destroy(app->jobs);
        app->jobs = nullptr;
    }
    studio_asset_bus_free(&app->asset_bus);
    studio_project_free(&app->project);
    km_engine_free(&app->engine);
    memset(app, 0, sizeof(*app));
}

static void studio_worker_job(void* ud, int worker_id) {
    StudioPhase2Task* task = ud;
    if (!task || !task->ws || !task->ws->kernel.vt || !task->ws->kernel.state)
        return;
    StudioWorkspace* ws = task->ws;
    uint64_t         t0 = km_time_now_us();
    if (ws->kernel.vt->tick_and_draw) {
        ws->kernel.vt->tick_and_draw(ws->kernel.state, &ws->surface, task->dt, &ws->kernel.cancel);
    }
    km_ui_end(&ws->surface.ui);
    uint64_t t1 = km_time_now_us();
    atomic_store_explicit(&ws->surface.last_tick_us, t1 - t0, memory_order_relaxed);
    atomic_store_explicit(&ws->surface.last_worker_id, worker_id, memory_order_relaxed);
    ws->frame_runs++;
    task->ran = true;
}

typedef struct {
    const char* label;
    const char* preset;
    int         action_id; /* 0 = layout, 1 = play/stop, 2 = export, 3 = save, 4 = + Tools */
    KmRect      rect;
} StudioToolbarBtn;

static size_t studio_build_toolbar_layout(float win_w, StudioToolbarBtn* out, size_t cap) {
    (void)win_w;
    static const struct {
        const char* label;
        const char* preset;
        int         action;
        float       w;
    } DEFS[] = {
        {"+ Tools v", nullptr, 4, 80.0f},
        {"Starter", "starter", 0, 62.0f},
        {"Quad", "quad", 0, 48.0f},
        {"Code+Term", "code+term", 0, 82.0f},
        {"Mod+Tex", "modeler+texture", 0, 70.0f},
        {"Art+Scn", "pixelart+scene", 0, 68.0f},
        {"DAW+SFX", "daw+sfx", 0, 70.0f},
        {"Play", nullptr, 1, 68.0f},
        {"Save", nullptr, 3, 52.0f},
        {"Export .zip", nullptr, 2, 88.0f},
    };
    float  x = 198.0f;
    size_t n = 0u;
    for (size_t i = 0; i < sizeof(DEFS) / sizeof(DEFS[0]) && n < cap; ++i) {
        out[n++] = (StudioToolbarBtn){
            .label     = DEFS[i].label,
            .preset    = DEFS[i].preset,
            .action_id = DEFS[i].action,
            .rect      = {x, 7.0f, DEFS[i].w, 26.0f},
        };
        x += DEFS[i].w + 5.0f;
    }
    return n;
}

static KmRect studio_tools_dropdown_rect(KmRect tools_btn_rect) {
    float h = 12.0f + (float)STUDIO_WS_COUNT * 26.0f + 22.0f;
    return (KmRect){tools_btn_rect.x, (float)STUDIO_TOOLBAR_H, 212.0f, h};
}

static KmRect studio_tools_item_rect(KmRect menu_rect, int idx) {
    return (KmRect){menu_rect.x + 6.0f, menu_rect.y + 6.0f + (float)idx * 26.0f, menu_rect.w - 12.0f, 24.0f};
}

static void studio_render_leaf_header(const StudioApp*       app,
                                      int                    lf_idx,
                                      const StudioDockNode*  lf,
                                      bool                   focused,
                                      const StudioWorkspace* ws,
                                      KmDrawList*            dl) {
    KmColor hdr_bg = focused ? km_color_rgb(34, 42, 58) : km_color_rgb(24, 28, 37);
    km_draw_rect(dl, lf->header_rect, hdr_bg);
    km_draw_rect(dl,
                 (KmRect){lf->header_rect.x, lf->header_rect.y + lf->header_rect.h - 1.0f, lf->header_rect.w, 1.0f},
                 focused ? km_color_rgb(88, 174, 255) : km_color_rgb(52, 60, 78));

    float  btn_w   = 18.0f;
    float  rx      = lf->header_rect.x + lf->header_rect.w - 4.0f;
    KmRect close_r = {rx - btn_w, lf->header_rect.y + 4.0f, btn_w, lf->header_rect.h - 8.0f};
    KmRect max_r   = {rx - btn_w * 2.0f - 4.0f, lf->header_rect.y + 4.0f, btn_w, lf->header_rect.h - 8.0f};
    KmRect spl_r   = {rx - btn_w * 3.0f - 8.0f, lf->header_rect.y + 4.0f, btn_w, lf->header_rect.h - 8.0f};

    float last_tab_right = lf->header_rect.x + 6.0f;
    for (size_t t = 0; t < lf->tab_count; ++t) {
        KmRect tab_r = {0}, tclose_r = {0};
        if (!studio_dock_tab_rect(&app->dock, lf_idx, t, &tab_r, &tclose_r))
            continue;
        const char* nm  = studio_workspace_short_name(lf->tabs[t]);
        bool        act = (t == lf->active_tab);
        bool        dragging_this =
            app->dock.tab_dragging && app->dock.drag_src_leaf == lf_idx && app->dock.drag_src_tab == t;
        KmColor fill = dragging_this ? km_color_rgba(50, 62, 86, 120)
                                     : (act ? km_color_rgb(50, 62, 86) : km_color_rgb(30, 35, 46));
        km_draw_rect(dl, tab_r, fill);
        if (act)
            km_draw_rect(dl, (KmRect){tab_r.x, tab_r.y, tab_r.w, 2.0f}, km_color_rgb(96, 184, 255));
        studio_draw_text_ui(dl,
                            app->ui_font,
                            nm,
                            tab_r.x + 7.0f,
                            tab_r.y + 5.0f,
                            1.15f,
                            act ? km_color_rgb(240, 246, 255) : km_color_rgb(152, 164, 184));
        if (tclose_r.w > 0.0f) {
            bool chov = km_rect_contains(tclose_r, app->engine.input.mouse_x, app->engine.input.mouse_y);
            if (chov)
                km_draw_rect(dl, tclose_r, km_color_rgb(120, 52, 58));
            studio_draw_text_ui(dl,
                                app->ui_font,
                                "x",
                                tclose_r.x + 3.0f,
                                tclose_r.y + 1.0f,
                                1.0f,
                                chov ? km_color_rgb(255, 225, 225) : km_color_rgb(152, 164, 184));
        }
        last_tab_right = tab_r.x + tab_r.w;
    }

    if (ws && spl_r.x - last_tab_right > 106.0f) {
        int      wid = atomic_load_explicit(&ws->surface.last_worker_id, memory_order_relaxed);
        uint64_t us  = atomic_load_explicit(&ws->surface.last_tick_us, memory_order_relaxed);
        char     badge[48];
        if (wid > 0)
            snprintf(badge, sizeof(badge), "[W%d %lluus]", wid, (unsigned long long)us);
        else
            snprintf(badge, sizeof(badge), "[MAIN %lluus]", (unsigned long long)us);
        KmColor bcol = (wid > 0) ? km_color_rgb(120, 230, 155) : km_color_rgb(245, 195, 105);
        studio_draw_text_ui(dl, app->ui_font, badge, spl_r.x - 104.0f, lf->header_rect.y + 7.0f, 1.0f, bcol);
    }

    km_draw_rect(dl, spl_r, km_color_rgb(46, 54, 70));
    km_draw_rect(dl, max_r, km_color_rgb(46, 54, 70));
    km_draw_rect(dl, close_r, km_color_rgb(84, 42, 48));
    studio_draw_text_ui(dl, app->ui_font, "|", spl_r.x + 6.0f, spl_r.y + 4.0f, 1.0f, km_color_rgb(210, 222, 240));
    studio_draw_text_ui(dl, app->ui_font, "M", max_r.x + 5.0f, max_r.y + 4.0f, 1.0f, km_color_rgb(210, 222, 240));
    studio_draw_text_ui(dl, app->ui_font, "X", close_r.x + 5.0f, close_r.y + 4.0f, 1.0f, km_color_rgb(255, 200, 205));
}

void studio_app_step(StudioApp* app, float dt, bool rasterize) {
    if (!app)
        return;
    uint64_t frame_t0 = km_time_now_us();

    /* ── Phase 1 (T_MAIN): host input, + Tools dropdown, toolbar & dock layout, isolated pane reset ── */
    km_engine_begin_step(&app->engine, dt);

    StudioToolbarBtn btns[12];
    size_t           btn_cnt          = studio_build_toolbar_layout((float)app->engine.width, btns, 12u);
    KmRect           menu_r           = studio_tools_dropdown_rect(btns[0].rect);
    bool             overlay_consumed = false;

    /* Handle open + Tools dropdown before panes or dock */
    if (app->tools_menu_open) {
        if (km_rect_contains(menu_r, app->engine.input.mouse_x, app->engine.input.mouse_y))
            overlay_consumed = true;
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT]) {
            if (km_rect_contains(menu_r, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                bool shift = (app->engine.input.mods & KM_MOD_SHIFT) != 0u;
                for (int w = 0; w < STUDIO_WS_COUNT; ++w) {
                    KmRect ir = studio_tools_item_rect(menu_r, w);
                    if (km_rect_contains(ir, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                        if (shift && app->dock.focused_leaf >= 0) {
                            studio_dock_split_leaf_side(
                                &app->dock, app->dock.focused_leaf, STUDIO_DOCK_SPLIT_H, false, w, 0.5f);
                        } else {
                            studio_dock_focus_workspace(&app->dock, w);
                        }
                        app->tools_menu_open = false;
                        snprintf(
                            app->status_msg, sizeof(app->status_msg), "Opened %s", studio_workspace_short_name(w));
                        break;
                    }
                }
                overlay_consumed = true;
            } else if (!km_rect_contains(btns[0].rect, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                app->tools_menu_open = false;
                overlay_consumed     = true;
            }
        }
    }

    if (app->engine.input.mouse_y < (float)STUDIO_TOOLBAR_H) {
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT] || app->engine.input.mouse_down[KM_MOUSE_LEFT])
            overlay_consumed = true;
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT]) {
            for (size_t i = 0; i < btn_cnt; ++i) {
                if (!km_rect_contains(btns[i].rect, app->engine.input.mouse_x, app->engine.input.mouse_y))
                    continue;
                if (btns[i].action_id == 4) {
                    app->tools_menu_open = !app->tools_menu_open;
                } else {
                    app->tools_menu_open = false;
                    if (btns[i].action_id == 0 && btns[i].preset) {
                        studio_dock_apply_preset(&app->dock, btns[i].preset);
                        snprintf(app->status_msg, sizeof(app->status_msg), "Layout -> %s", app->dock.current_layout);
                    } else if (btns[i].action_id == 1) {
                        StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
                        studio_app_set_playing(app, !(sc && sc->playing));
                    } else if (btns[i].action_id == 2) {
                        char zip_path[1024], err[256] = {0};
                        snprintf(zip_path, sizeof(zip_path), "%.800s/bundle.zip", app->project.root_dir);
                        if (studio_export_zip_bundle(app, zip_path, err, sizeof(err)))
                            snprintf(app->status_msg, sizeof(app->status_msg), "Exported %.180s", zip_path);
                        else
                            snprintf(app->status_msg, sizeof(app->status_msg), "Export failed: %.150s", err);
                    } else if (btns[i].action_id == 3) {
                        char err[256] = {0};
                        if (!studio_app_save_all(app, nullptr, err, sizeof(err)))
                            snprintf(app->status_msg, sizeof(app->status_msg), "Save failed: %.150s", err);
                    }
                }
                break;
            }
        }
    }

    int split_leaf = -1, close_leaf = -1, max_leaf = -1;
    studio_dock_handle_pointer(&app->dock, &app->engine.input, overlay_consumed, &split_leaf, &close_leaf, &max_leaf);
    if (split_leaf >= 0) {
        int cur = studio_dock_leaf_active_ws(&app->dock, split_leaf);
        int nxt = (cur + 1) % STUDIO_WS_COUNT;
        studio_dock_split_leaf(&app->dock, split_leaf, STUDIO_DOCK_SPLIT_H, nxt, 0.5f);
    } else if (max_leaf >= 0) {
        studio_dock_toggle_maximize(&app->dock, max_leaf);
    } else if (close_leaf >= 0) {
        studio_dock_close_leaf(&app->dock, close_leaf);
    }

    KmRect work_area = {
        0.0f,
        (float)STUDIO_TOOLBAR_H,
        (float)app->engine.width,
        (app->engine.height > STUDIO_TOOLBAR_H) ? (float)(app->engine.height - STUDIO_TOOLBAR_H) : 100.0f,
    };
    studio_dock_layout(&app->dock, work_area);

    int leaves[STUDIO_DOCK_MAX_NODES];
    int leaf_count = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);

    for (int i = 0; i < STUDIO_WS_COUNT; ++i)
        app->workspaces[i].active_this_frame = false;

    char*            clip_snap = km_engine_clipboard_get(&app->engine);
    StudioPhase2Task tasks[STUDIO_WS_COUNT];
    size_t           task_count = 0u;

    for (int i = 0; i < leaf_count; ++i) {
        int lf_idx = leaves[i];
        int ws_id  = studio_dock_leaf_active_ws(&app->dock, lf_idx);
        if (ws_id < 0 || ws_id >= STUDIO_WS_COUNT)
            continue;
        StudioWorkspace* ws = &app->workspaces[ws_id];
        if (ws->active_this_frame)
            continue;
        ws->active_this_frame = true;

        KmInputState pane_in = {0};
        studio_dock_route_input(&app->dock, &app->engine.input, lf_idx, overlay_consumed, &pane_in);
        km_pane_surface_reset_frame(&ws->surface,
                                    app->dock.nodes[lf_idx].body_rect,
                                    &app->engine.fonts,
                                    &pane_in,
                                    app->engine.pixel_scale,
                                    clip_snap);
        tasks[task_count++] = (StudioPhase2Task){.ws = ws, .dt = dt, .ran = false};
    }
    free(clip_snap);

    /* ── Phase 2 (T_WORKERS || T_MAIN) ── */
    KmJobFence fence = {0};
    km_job_fence_init(&fence, app->jobs);

    for (size_t i = 0; i < task_count; ++i) {
        StudioWorkspace* ws = tasks[i].ws;
        if (ws->kernel.vt->thread_policy == KM_KERNEL_THREAD_PARALLEL && app->jobs && ws->kernel.strand) {
            km_strand_submit(ws->kernel.strand, KM_JOB_PRIO_FRAME, studio_worker_job, &tasks[i], &fence);
        }
    }
    for (size_t i = 0; i < task_count; ++i) {
        StudioWorkspace* ws = tasks[i].ws;
        if (ws->kernel.vt->thread_policy == KM_KERNEL_THREAD_MAIN_ONLY || !app->jobs || !ws->kernel.strand) {
            studio_worker_job(&tasks[i], 0);
        }
    }
    km_job_fence_wait(&fence);

    /* ── Phase 3 (T_MAIN): commit surfaces, dispatch AssetBus, handle Scene <-> Bred requests, drain MCP ── */
    for (size_t i = 0; i < task_count; ++i) {
        StudioWorkspace* ws = tasks[i].ws;
        km_pane_surface_commit_to_engine(&ws->surface, &app->engine);

        for (size_t a = 0; a < ws->surface.staged_asset_count; ++a) {
            KmStagedAssetEvent* ev = &ws->surface.staged_assets[a];
            studio_asset_bus_publish(&app->asset_bus,
                                     (int)ws->id,
                                     ev->kind,
                                     ev->name,
                                     ev->version,
                                     ev->payload,
                                     ev->payload_size,
                                     ev->free_fn);
            ev->payload = nullptr;
            ev->free_fn = nullptr;
        }
        km_pane_surface_clear_staged_assets(&ws->surface);

        if (ws->surface.has_open_request) {
            char err[256] = {0};
            studio_app_open_file(app, ws->surface.open_request_kind, ws->surface.open_request_path, err, sizeof(err));
            ws->surface.has_open_request = false;
        }
    }

    StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    if (sc && sc->play_toggle_requested) {
        sc->play_toggle_requested = false;
        studio_app_set_playing(app, !sc->playing);
    }
    if (sc && sc->sync_to_bred_requested) {
        sc->sync_to_bred_requested = false;
        char* gen                  = studio_scene_generate_script(sc, app->project.name);
        if (gen) {
            studio_app_push_script_to_bred(app, gen);
            free(gen);
            snprintf(app->status_msg, sizeof(app->status_msg), "Synced Scene entities -> Bred main.scm");
        }
    }

    KmAppKernel kernels_snap[STUDIO_WS_COUNT];
    for (int i = 0; i < STUDIO_WS_COUNT; ++i)
        kernels_snap[i] = app->workspaces[i].kernel;
    studio_asset_bus_dispatch_pending(&app->asset_bus, kernels_snap, STUDIO_WS_COUNT);

    studio_app_drain_gui_mcp(app);

    /* ── Phase 4 (T_MAIN): composite panes, headers, splitters, toolbar, drag overlay, + Tools dropdown ── */
    km_clear(&app->engine.draw, km_color_rgb(12, 14, 19));

    for (int i = 0; i < leaf_count; ++i) {
        int                   lf_idx = leaves[i];
        const StudioDockNode* lf     = &app->dock.nodes[lf_idx];
        int                   ws_id  = studio_dock_leaf_active_ws(&app->dock, lf_idx);
        StudioWorkspace*      ws     = (ws_id >= 0 && ws_id < STUDIO_WS_COUNT) ? &app->workspaces[ws_id] : nullptr;

        if (ws) {
            km_draw_push_clip(&app->engine.draw, lf->body_rect);
            km_draw_list_append(&app->engine.draw, &ws->surface.dl);
            km_draw_pop_clip(&app->engine.draw);
        }

        bool focused = (lf_idx == app->dock.focused_leaf);
        studio_render_leaf_header(app, lf_idx, lf, focused, ws, &app->engine.draw);
        km_draw_rect_lines(&app->engine.draw,
                           lf->rect,
                           focused ? 1.5f : 1.0f,
                           focused ? km_color_rgb(92, 184, 255) : km_color_rgb(48, 56, 72));
    }

    if (app->dock.maximized_leaf < 0) {
        for (int i = 0; i < STUDIO_DOCK_MAX_NODES; ++i) {
            const StudioDockNode* sp = &app->dock.nodes[i];
            if (sp->kind == STUDIO_DOCK_SPLIT_H || sp->kind == STUDIO_DOCK_SPLIT_V) {
                km_draw_rect(&app->engine.draw,
                             sp->splitter_rect,
                             (i == app->dock.drag_split_node) ? km_color_rgb(92, 184, 255) : km_color_rgb(28, 33, 44));
            }
        }
    }

    /* Live Drag-and-Drop Drop Preview + Floating Ghost Tab */
    if (app->dock.tab_dragging) {
        if (app->dock.drop_target_leaf >= 0 && app->dock.drop_zone != STUDIO_DROP_NONE &&
            app->dock.drop_preview_rect.w > 2.0f) {
            km_draw_rect(&app->engine.draw, app->dock.drop_preview_rect, km_color_rgba(78, 172, 255, 72));
            km_draw_rect_lines(&app->engine.draw, app->dock.drop_preview_rect, 2.0f, km_color_rgb(108, 200, 255));
        }
        const char* zname = "Dock Tab";
        switch (app->dock.drop_zone) {
        case STUDIO_DROP_LEFT:
            zname = "Split Left";
            break;
        case STUDIO_DROP_RIGHT:
            zname = "Split Right";
            break;
        case STUDIO_DROP_TOP:
            zname = "Split Top";
            break;
        case STUDIO_DROP_BOTTOM:
            zname = "Split Bottom";
            break;
        default:
            break;
        }
        char ghost[64];
        snprintf(ghost, sizeof(ghost), "%s -> %s", studio_workspace_short_name(app->dock.drag_ws_id), zname);
        KmRect gr = {app->dock.drag_cur_x + 12.0f, app->dock.drag_cur_y + 12.0f, 162.0f, 24.0f};
        km_draw_rect(&app->engine.draw, gr, km_color_rgba(24, 32, 46, 238));
        km_draw_rect_lines(&app->engine.draw, gr, 1.5f, km_color_rgb(108, 200, 255));
        studio_draw_text_ui(
            &app->engine.draw, app->ui_font, ghost, gr.x + 8.0f, gr.y + 5.0f, 1.05f, km_color_rgb(240, 246, 255));
    }

    /* Top Toolbar */
    km_draw_rect(&app->engine.draw,
                 (KmRect){0.0f, 0.0f, (float)app->engine.width, (float)STUDIO_TOOLBAR_H},
                 km_color_rgb(20, 24, 33));
    km_draw_rect(&app->engine.draw,
                 (KmRect){0.0f, (float)STUDIO_TOOLBAR_H - 1.0f, (float)app->engine.width, 1.0f},
                 km_color_rgb(56, 66, 86));
    studio_draw_text_ui(
        &app->engine.draw, app->ui_font, "SUMMA STUDIO", 12.0f, 12.0f, 1.35f, km_color_rgb(108, 198, 255));
    studio_draw_text_ui(
        &app->engine.draw, app->ui_font, app->project.name, 120.0f, 12.0f, 1.15f, km_color_rgb(195, 208, 228));

    bool is_playing = (sc && sc->playing);
    for (size_t i = 0; i < btn_cnt; ++i) {
        const char* lbl = (btns[i].action_id == 1) ? (is_playing ? "Stop" : "Play") : btns[i].label;
        bool        active =
            (btns[i].action_id == 0 && btns[i].preset && strcmp(app->dock.current_layout, btns[i].preset) == 0) ||
            (btns[i].action_id == 1 && is_playing) || (btns[i].action_id == 4 && app->tools_menu_open);
        bool    hov = km_rect_contains(btns[i].rect, app->engine.input.mouse_x, app->engine.input.mouse_y);
        KmColor fill =
            (btns[i].action_id == 1 && is_playing)
                ? km_color_rgb(42, 132, 76)
                : (active ? km_color_rgb(56, 98, 152) : (hov ? km_color_rgb(50, 58, 76) : km_color_rgb(35, 41, 54)));
        km_draw_rect(&app->engine.draw, btns[i].rect, fill);
        km_draw_rect_lines(&app->engine.draw,
                           btns[i].rect,
                           1.0f,
                           (btns[i].action_id == 1 && is_playing)
                               ? km_color_rgb(102, 232, 148)
                               : (active ? km_color_rgb(112, 198, 255) : km_color_rgb(66, 76, 98)));
        studio_draw_text_ui(&app->engine.draw,
                            app->ui_font,
                            lbl,
                            btns[i].rect.x + 8.0f,
                            btns[i].rect.y + 6.0f,
                            1.05f,
                            km_color_rgb(235, 240, 248));
    }

    KmJobTelemetry tel = {0};
    if (app->jobs)
        km_job_system_telemetry(app->jobs, &tel);
    uint64_t frame_us  = km_time_now_us() - frame_t0;
    app->last_frame_ms = (double)frame_us / 1000.0;
    app->total_frames++;

    if (app->engine.width > 1120u) {
        char stats[128];
        snprintf(stats,
                 sizeof(stats),
                 "%uW | jobs:%llu | bus:%llu | %.1fms",
                 (unsigned)tel.worker_count,
                 (unsigned long long)tel.frame_jobs_ran,
                 (unsigned long long)app->asset_bus.total_dispatched,
                 app->last_frame_ms);
        studio_draw_text_ui(&app->engine.draw,
                            app->ui_font,
                            stats,
                            (float)app->engine.width - 246.0f,
                            12.0f,
                            1.05f,
                            km_color_rgb(156, 204, 245));
    }

    /* Floating + Tools Dropdown Menu drawn last so it sits cleanly above all panes */
    if (app->tools_menu_open) {
        km_draw_rect(&app->engine.draw, menu_r, km_color_rgba(22, 27, 37, 248));
        km_draw_rect_lines(&app->engine.draw, menu_r, 1.5f, km_color_rgb(96, 184, 255));
        for (int w = 0; w < STUDIO_WS_COUNT; ++w) {
            KmRect ir   = studio_tools_item_rect(menu_r, w);
            bool   hov  = km_rect_contains(ir, app->engine.input.mouse_x, app->engine.input.mouse_y);
            bool   open = studio_dock_is_ws_open(&app->dock, w);
            km_draw_rect(&app->engine.draw, ir, hov ? km_color_rgb(48, 62, 86) : km_color_rgb(28, 34, 46));
            KmRect dot = {ir.x + 8.0f, ir.y + 8.0f, 8.0f, 8.0f};
            km_draw_rect(&app->engine.draw, dot, open ? km_color_rgb(96, 225, 148) : km_color_rgb(76, 86, 108));
            studio_draw_text_ui(&app->engine.draw,
                                app->ui_font,
                                studio_workspace_short_name(w),
                                ir.x + 24.0f,
                                ir.y + 5.0f,
                                1.1f,
                                km_color_rgb(235, 242, 252));
        }
        studio_draw_text_ui(&app->engine.draw,
                            app->ui_font,
                            "Click: Tab | Shift: Split",
                            menu_r.x + 10.0f,
                            menu_r.y + menu_r.h - 18.0f,
                            1.0f,
                            km_color_rgb(148, 168, 198));
    }

    /* ── Phase 5 (T_MAIN) ── */
    km_engine_end_step(&app->engine, rasterize);
}
