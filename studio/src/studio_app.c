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
    [STUDIO_WS_SCENE]     = studio_scene_kernel_vtable,
    [STUDIO_WS_BRED]      = bred_kernel_vtable,
    [STUDIO_WS_TERMINAL]  = terminal_kernel_vtable,
    [STUDIO_WS_MODELER]   = modeler_kernel_vtable,
    [STUDIO_WS_TEXTURE]   = texture_kernel_vtable,
    [STUDIO_WS_PIXELART]  = pixelart_kernel_vtable,
    [STUDIO_WS_SFX]       = sfx_kernel_vtable,
    [STUDIO_WS_DAW]       = daw_kernel_vtable,
    [STUDIO_WS_SPITBALL]  = spitball_kernel_vtable,
    [STUDIO_WS_HIERARCHY] = studio_hierarchy_kernel_vtable,
    [STUDIO_WS_ASSETS]    = studio_browser_kernel_vtable,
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
    snprintf(ed->echo, sizeof(ed->echo), "main.scm loaded -- edit & hit Play in Studio");
    return true;
}

bool studio_app_sync_scene_to_bred(StudioApp* app, char* out_summary, size_t summary_cap) {
    if (!app)
        return false;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    BredKernelState*  bks = app->workspaces[STUDIO_WS_BRED].kernel.state;
    BredEditor*       ed  = bred_kernel_editor(bks);
    if (!sc || !ed)
        return false;

    size_t idx = bred_editor_find_or_create_buffer(ed, "main.scm");
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];

    char*             live = bred_buffer_to_string(buf, nullptr);
    StudioScriptPatch patch;
    bool              planned = studio_scene_plan_script_patches(sc, live, app->project.name, &patch);
    free(live);
    if (!planned) {
        studio_script_patch_free(&patch);
        return false;
    }

    if (patch.full_rewrite_fallback && patch.fallback_script) {
        if (!bred_buffer_set_text(buf, patch.fallback_script)) {
            studio_script_patch_free(&patch);
            return false;
        }
        buf->mode  = BRED_MODE_SCHEME;
        buf->dirty = true;
    } else if (patch.edit_count > 0u) {
        bred_buffer_undo_begin_group(buf);
        for (size_t i = 0u; i < patch.edit_count; ++i) {
            const StudioScriptEdit* e   = &patch.edits[i];
            const char*             rep = e->replacement ? e->replacement : "";
            bred_buffer_replace_range(
                buf, e->start_line, e->start_col, e->end_line, e->end_col, rep, strlen(rep), true);
        }
        bred_buffer_undo_end_group(buf);
        buf->mode = BRED_MODE_SCHEME;
        if (buf->line_count > 0u) {
            buf->cursor_line =
                (patch.first_changed_line < buf->line_count) ? patch.first_changed_line : (buf->line_count - 1u);
            buf->cursor_col = 0u;
            buf->goal_col   = 0u;
        }
    } else {
        buf->mode = BRED_MODE_SCHEME;
    }

    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap || ap->buffer_idx != idx)
        bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    ap = bred_editor_active_pane(ed);
    if (ap && patch.edit_count > 0u)
        ap->scroll_line = (ap->cursor_line > 8u) ? (ap->cursor_line - 6u) : 0u;

    studio_scene_record_sync_baseline(sc);

    snprintf(ed->echo, sizeof(ed->echo), "%.240s", patch.summary);
    snprintf(app->status_msg, sizeof(app->status_msg), "%.240s", patch.summary);
    app->status_is_error = false;
    app->status_timer    = 4.0;
    if (out_summary && summary_cap > 0u)
        snprintf(out_summary, summary_cap, "%s", patch.summary);

    studio_script_patch_free(&patch);
    return true;
}

bool studio_app_set_playing(StudioApp* app, bool play) {
    if (!app)
        return false;
    StudioSceneState* sc        = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    bool              prev_snap = sc ? sc->snap_grid : false;
    (void)prev_snap;
    if (!sc)
        return false;

    if (!play) {
        studio_scene_stop_play(sc);
        snprintf(app->status_msg, sizeof(app->status_msg), "Stopped -- restored stage entities");
        app->status_is_error = false;
        app->status_timer    = 4.0;
        return true;
    }

    char*       live = studio_app_copy_live_script(app);
    const char* src  = live;
    bool        ok   = studio_scene_start_play(sc, src);
    free(live);
    if (ok)
        app->workspaces[STUDIO_WS_SCENE].surface.ui.focus_id = 0u;
    studio_dock_focus_workspace(&app->dock, STUDIO_WS_SCENE);
    if (ok) {
        snprintf(app->status_msg, sizeof(app->status_msg), "Playing main.scm -- WASD/Arrows + Space in Scene");
        app->status_is_error = false;
    } else {
        snprintf(app->status_msg, sizeof(app->status_msg), "Script error: %.180s", sc->runtime_err);
        app->status_is_error = true;
    }
    app->status_timer = 5.0;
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
        app->status_is_error = false;
        app->status_timer    = 4.0;
    }
    return ok;
}

bool studio_app_save_all(StudioApp* app, const char* dir_or_null, char* err_buf, size_t err_cap) {
    if (!app)
        return false;
    const char* dir = (dir_or_null && *dir_or_null) ? dir_or_null : app->project.root_dir;
    if (!studio_export_cartridge_dir(app, dir, err_buf, err_cap))
        return false;
    StudioBrowserState* br = app->workspaces[STUDIO_WS_ASSETS].kernel.state;
    if (br)
        br->needs_rescan = true;
    snprintf(app->status_msg, sizeof(app->status_msg), "Saved .dron project + assets to %.160s", dir);
    app->status_is_error = false;
    app->status_timer    = 4.0;
    return true;
}

static void studio_app_sync_settings_from_app(StudioApp* app) {
    if (!app)
        return;
    if (app->engine.width >= 320u)
        app->settings.window_width = app->engine.width;
    if (app->engine.height >= 240u)
        app->settings.window_height = app->engine.height;
    app->settings.show_perf_hud = app->show_perf_hud;
    const StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    if (sc)
        app->settings.snap_grid = sc->snap_grid;
}

bool studio_app_save_settings(StudioApp* app, const char* path_or_null, char* err_buf, size_t err_cap) {
    if (!app)
        return false;
    studio_app_sync_settings_from_app(app);
    const char* path = (path_or_null && *path_or_null) ? path_or_null : app->settings_path;
    bool        ok   = studio_settings_save_file(&app->settings, &app->dock, path, err_buf, err_cap);
    if (ok)
        app->settings_dirty = false;
    return ok;
}

bool studio_app_load_settings(StudioApp* app, const char* path_or_null, char* err_buf, size_t err_cap) {
    if (!app)
        return false;
    const char* path = (path_or_null && *path_or_null) ? path_or_null : app->settings_path;
    if (!studio_settings_load_file(&app->settings, &app->dock, path, err_buf, err_cap))
        return false;
    app->show_perf_hud   = app->settings.show_perf_hud;
    StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    if (sc)
        sc->snap_grid = app->settings.snap_grid;
    if (app->dock.work_area.w > 1.0f && app->dock.work_area.h > 1.0f)
        studio_dock_layout(&app->dock, app->dock.work_area);
    app->dock.layout_dirty = false;
    app->settings_dirty    = false;
    return true;
}

static const char* studio_entity_kind_for_asset(const StudioAssetItem* item) {
    if (!item)
        return "box";
    if (strcmp(item->kind, "sprite") == 0)
        return "sprite";
    if (strcmp(item->kind, "mesh") == 0)
        return "mesh";
    if (strcmp(item->kind, "sfx") == 0 || strcmp(item->kind, "daw") == 0 || strcmp(item->kind, "song") == 0)
        return "sphere";
    return "box";
}

bool studio_app_drop_asset_at(StudioApp* app, const StudioAssetItem* item, float x, float y) {
    if (!app || !item)
        return false;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    const char*       ref = item->name[0] ? item->name : item->kind;

    KmRect scene_body = {0};
    if (sc && studio_dock_is_ws_visible(&app->dock, STUDIO_WS_SCENE, &scene_body) &&
        km_rect_contains(scene_body, x, y)) {
        float stg_x = (float)STUDIO_STAGE_W * 0.5f;
        float stg_y = (float)STUDIO_STAGE_H * 0.5f;
        studio_scene_screen_to_stage(sc, x, y, &stg_x, &stg_y);
        int32_t hit = studio_scene_hit_test_stage(sc, stg_x, stg_y);
        if (hit >= 0) {
            snprintf(sc->entities[hit].asset_ref, sizeof(sc->entities[hit].asset_ref), "%.127s", ref);
            sc->selected_idx = hit;
            snprintf(app->status_msg, sizeof(app->status_msg), "Bound %.60s to %s", ref, sc->entities[hit].name);
        } else {
            char ename[64];
            snprintf(ename, sizeof(ename), "%.36s_%u", item->kind[0] ? item->kind : "Asset", (unsigned)sc->next_id);
            const char* ekind = studio_entity_kind_for_asset(item);
            uint8_t     cr = 100u, cg = 210u, cb = 245u;
            if (strcmp(ekind, "sprite") == 0) {
                cr = 96u;
                cg = 225u;
                cb = 155u;
            } else if (strcmp(ekind, "mesh") == 0) {
                cr = 185u;
                cg = 132u;
                cb = 248u;
            } else if (strcmp(ekind, "sphere") == 0) {
                cr = 255u;
                cg = 205u;
                cb = 88u;
            }
            int32_t added = studio_scene_add_entity(
                sc, ename, ekind, stg_x, stg_y, 0.0f, 48.0f, 48.0f, 1.0f, cr, cg, cb, 255u, true, ref);
            if (added >= 0)
                sc->selected_idx = added;
            snprintf(app->status_msg, sizeof(app->status_msg), "Spawned %.60s on Stage", ename);
        }
        app->status_is_error = false;
        app->status_timer    = 4.0;
        studio_dock_focus_workspace(&app->dock, STUDIO_WS_SCENE);
        return true;
    }

    KmRect hg_body = {0};
    if (sc && studio_dock_is_ws_visible(&app->dock, STUDIO_WS_HIERARCHY, &hg_body) &&
        km_rect_contains(hg_body, x, y)) {
        const StudioHierarchyState* hg  = app->workspaces[STUDIO_WS_HIERARCHY].kernel.state;
        int32_t                     hit = studio_hierarchy_hit_entity_at(hg, x, y);
        if (hit >= 0 && (size_t)hit < sc->entity_count) {
            snprintf(sc->entities[hit].asset_ref, sizeof(sc->entities[hit].asset_ref), "%.127s", ref);
            sc->selected_idx = hit;
            snprintf(app->status_msg, sizeof(app->status_msg), "Bound %.60s to %s", ref, sc->entities[hit].name);
        } else {
            char ename[64];
            snprintf(ename, sizeof(ename), "%.36s_%u", item->kind[0] ? item->kind : "Asset", (unsigned)sc->next_id);
            int32_t added = studio_scene_add_entity(sc,
                                                    ename,
                                                    studio_entity_kind_for_asset(item),
                                                    (float)STUDIO_STAGE_W * 0.5f,
                                                    (float)STUDIO_STAGE_H * 0.5f,
                                                    0.0f,
                                                    48.0f,
                                                    48.0f,
                                                    1.0f,
                                                    110u,
                                                    200u,
                                                    255u,
                                                    255u,
                                                    true,
                                                    ref);
            if (added >= 0)
                sc->selected_idx = added;
            snprintf(app->status_msg, sizeof(app->status_msg), "Added %.60s to Hierarchy", ename);
        }
        app->status_is_error = false;
        app->status_timer    = 4.0;
        return true;
    }

    if (item->on_disk && item->path[0]) {
        char err[256] = {0};
        return studio_app_open_file(app, studio_workspace_key_name(item->ws_id), item->path, err, sizeof(err));
    }
    if (item->ws_id >= 0 && item->ws_id < STUDIO_WS_COUNT) {
        studio_dock_focus_workspace(&app->dock, item->ws_id);
        return true;
    }
    return false;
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
    studio_settings_init_defaults(&app->settings);
    studio_settings_default_path(app->settings_path, sizeof(app->settings_path));
    const char* no_set_env  = getenv("SUMMA_STUDIO_NO_SETTINGS");
    app->settings_auto_save = !(no_set_env && strcmp(no_set_env, "1") == 0);

    if (project_dir_or_null && *project_dir_or_null) {
        if (!studio_project_load(&app->project, project_dir_or_null, err_buf, err_cap)) {
            studio_project_init(&app->project, "SummaApp", project_dir_or_null);
            studio_project_scaffold_dir(&app->project, project_dir_or_null, nullptr, 0u);
        }
        studio_settings_add_recent_project(&app->settings, project_dir_or_null);
    } else {
        studio_project_init(&app->project, "SummaApp", ".");
    }

    bool applied_saved_dock = false;
    if (app->settings_auto_save) {
        if (layout_or_null && *layout_or_null) {
            studio_settings_load_file(&app->settings, nullptr, app->settings_path, nullptr, 0u);
        } else if (studio_settings_load_file(&app->settings, &app->dock, app->settings_path, nullptr, 0u) &&
                   app->dock.root_node >= 0) {
            applied_saved_dock = true;
        }
    }

    if (!applied_saved_dock) {
        const char* chosen_layout = (layout_or_null && *layout_or_null) ? layout_or_null : app->project.default_layout;
        if (!studio_dock_apply_preset(&app->dock, chosen_layout)) {
            snprintf(app->status_msg, sizeof(app->status_msg), "Unknown layout '%.40s'; using engine", chosen_layout);
        } else {
            snprintf(app->status_msg,
                     sizeof(app->status_msg),
                     "Ready (%s | %uW)",
                     app->dock.current_layout,
                     app->jobs ? (unsigned)km_job_system_worker_count(app->jobs) : 0u);
        }
    } else {
        snprintf(app->status_msg,
                 sizeof(app->status_msg),
                 "Restored settings (%s | %uW)",
                 app->dock.current_layout,
                 app->jobs ? (unsigned)km_job_system_worker_count(app->jobs) : 0u);
    }
    app->status_timer = 5.0;

    float  chrome_h  = (float)(STUDIO_TOOLBAR_H + STUDIO_STATUS_BAR_H);
    KmRect work_area = {0.0f,
                        (float)STUDIO_TOOLBAR_H,
                        (float)width,
                        ((float)height > chrome_h + 40.0f) ? ((float)height - chrome_h) : 100.0f};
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

    studio_hierarchy_bind(app->workspaces[STUDIO_WS_HIERARCHY].kernel.state,
                          app->workspaces[STUDIO_WS_SCENE].kernel.state,
                          &app->project);
    studio_browser_bind(app->workspaces[STUDIO_WS_ASSETS].kernel.state,
                        &app->project,
                        &app->asset_bus,
                        app->workspaces[STUDIO_WS_SCENE].kernel.state);

    app->show_perf_hud     = app->settings.show_perf_hud;
    StudioSceneState* sc_i = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    if (sc_i)
        sc_i->snap_grid = app->settings.snap_grid;
    app->dock.layout_dirty = false;
    app->settings_dirty    = false;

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
    if (app->settings_auto_save && app->settings.auto_save_layout &&
        (app->dock.layout_dirty || app->settings_dirty || app->engine.width != app->settings.window_width ||
         app->engine.height != app->settings.window_height)) {
        studio_app_save_settings(app, nullptr, nullptr, 0u);
    }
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

static float studio_measure_ui_w(const StudioApp* app, const char* text, float scale) {
    if (!text || !*text)
        return 0.0f;
    if (app && app->ui_font != 0u)
        return km_font_measure_text(&app->engine.fonts, app->ui_font, text).x;
    return km_measure_text(text, scale).x;
}

static size_t
studio_fit_ui_text(const StudioApp* app, const char* text, float max_w, float scale, char* out, size_t cap) {
    if (!out || cap == 0u)
        return 0u;
    out[0] = '\0';
    if (!text || !*text || max_w <= 0.0f)
        return 0u;
    size_t len = strlen(text);
    if (len < cap && studio_measure_ui_w(app, text, scale) <= max_w) {
        memcpy(out, text, len + 1u);
        return len;
    }
    if (cap >= 4u && studio_measure_ui_w(app, "...", scale) <= max_w) {
        size_t best = 0u;
        char   tmp[256];
        size_t limit = len < sizeof(tmp) - 4u ? len : sizeof(tmp) - 4u;
        for (size_t k = 1u; k <= limit; ++k) {
            memcpy(tmp, text, k);
            memcpy(tmp + k, "...", 4u);
            if (studio_measure_ui_w(app, tmp, scale) <= max_w)
                best = k;
            else
                break;
        }
        if (best >= cap - 3u)
            best = cap - 4u;
        if (best > 0u)
            memcpy(out, text, best);
        memcpy(out + best, "...", 4u);
        return best + 3u;
    }
    return 0u;
}

static size_t studio_build_toolbar_layout(const StudioApp* app, float win_w, StudioToolbarBtn* out, size_t cap) {
    static const struct {
        const char* full_lbl;
        const char* compact_lbl;
        const char* preset;
        int         action;
    } DEFS[] = {
        {"+ Tools v", "+ Tools", nullptr, 4},
        {"Engine", "Eng", "engine", 0},
        {"Starter", "Start", "starter", 0},
        {"Quad", "Quad", "quad", 0},
        {"Code+Term", "Code", "code+term", 0},
        {"Mod+Tex", "Mod", "modeler+texture", 0},
        {"Art+Scn", "Art", "pixelart+scene", 0},
        {"DAW+SFX", "DAW", "daw+sfx", 0},
        {"Play", "Play", nullptr, 1},
        {"Save", "Save", nullptr, 3},
        {"Export .zip", ".zip", nullptr, 2},
    };
    bool   compact = (win_w < 1030.0f);
    float  pad_x   = compact ? 9.0f : 16.0f;
    float  gap     = compact ? 3.0f : 5.0f;
    float  brand_w = studio_measure_ui_w(app, "SUMMA STUDIO", 1.35f);
    float  x       = 12.0f + brand_w + 12.0f + (compact ? 78.0f : 92.0f);
    size_t n       = 0u;
    for (size_t i = 0; i < sizeof(DEFS) / sizeof(DEFS[0]) && n < cap; ++i) {
        const char* lbl   = compact ? DEFS[i].compact_lbl : DEFS[i].full_lbl;
        const char* m_lbl = (DEFS[i].action == 1) ? "Play" : lbl;
        float       w     = floorf(studio_measure_ui_w(app, m_lbl, 1.05f) + pad_x);
        if (DEFS[i].action == 1) {
            float stop_w = floorf(studio_measure_ui_w(app, "Stop", 1.05f) + pad_x);
            if (stop_w > w)
                w = stop_w;
        }
        if (w < 44.0f)
            w = 44.0f;
        if (x + w > win_w - 6.0f && i > 0u)
            continue;
        out[n++] = (StudioToolbarBtn){
            .label     = lbl,
            .preset    = DEFS[i].preset,
            .action_id = DEFS[i].action,
            .rect      = {x, 7.0f, w, 26.0f},
        };
        x += w + gap;
    }
    return n;
}

static KmRect studio_tools_dropdown_rect(KmRect tools_btn_rect, float win_w, float win_h) {
    float w = 248.0f;
    float h = 12.0f + (float)(STUDIO_WS_COUNT + 1) * 26.0f + 24.0f;
    float x = tools_btn_rect.x;
    float y = (float)STUDIO_TOOLBAR_H;
    if (x + w > win_w - 4.0f)
        x = win_w - w - 4.0f;
    if (x < 4.0f)
        x = 4.0f;
    if (y + h > win_h - 4.0f)
        h = (win_h - 4.0f) - y;
    return (KmRect){x, y, w, h};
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

    KmRect spl_r = {0}, max_r = {0}, close_r = {0};
    studio_dock_header_buttons(&app->dock, lf_idx, &spl_r, &max_r, &close_r);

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

        float max_txt_w = (tclose_r.w > 0.0f ? (tclose_r.x - 3.0f) : (tab_r.x + tab_r.w - 5.0f)) - (tab_r.x + 7.0f);
        char  fitted_nm[64];
        if (studio_fit_ui_text(app, nm, max_txt_w, 1.15f, fitted_nm, sizeof(fitted_nm)) > 0u) {
            km_draw_push_clip(dl, tab_r);
            studio_draw_text_ui(dl,
                                app->ui_font,
                                fitted_nm,
                                tab_r.x + 7.0f,
                                tab_r.y + 4.0f,
                                1.15f,
                                act ? km_color_rgb(240, 246, 255) : km_color_rgb(152, 164, 184));
            km_draw_pop_clip(dl);
        }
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

    if (app->dock.tab_dragging && app->dock.drop_target_leaf == lf_idx && app->dock.drop_zone == STUDIO_DROP_CENTER &&
        km_rect_contains(lf->header_rect, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
        float ins_x = last_tab_right + 2.0f;
        if (app->dock.drop_insert_idx < lf->tab_count) {
            KmRect ins_tr = {0};
            if (studio_dock_tab_rect(&app->dock, lf_idx, app->dock.drop_insert_idx, &ins_tr, nullptr))
                ins_x = ins_tr.x - 2.0f;
        }
        km_draw_rect(dl,
                     (KmRect){ins_x, lf->header_rect.y + 3.0f, 3.0f, lf->header_rect.h - 6.0f},
                     km_color_rgb(108, 210, 255));
    }

    if (app->show_perf_hud && ws) {
        int      wid = atomic_load_explicit(&ws->surface.last_worker_id, memory_order_relaxed);
        uint64_t us  = atomic_load_explicit(&ws->surface.last_tick_us, memory_order_relaxed);
        char     badge[48];
        if (wid > 0)
            snprintf(badge, sizeof(badge), "[W%d %lluus]", wid, (unsigned long long)us);
        else
            snprintf(badge, sizeof(badge), "[MAIN %lluus]", (unsigned long long)us);
        float bw = studio_measure_ui_w(app, badge, 1.0f);
        if (spl_r.x - last_tab_right > bw + 14.0f) {
            KmColor bcol = (wid > 0) ? km_color_rgb(120, 230, 155) : km_color_rgb(245, 195, 105);
            studio_draw_text_ui(dl, app->ui_font, badge, spl_r.x - bw - 8.0f, lf->header_rect.y + 6.0f, 1.0f, bcol);
        }
    }

    float mx      = app->engine.input.mouse_x;
    float my      = app->engine.input.mouse_y;
    bool  spl_hov = !app->tools_menu_open && km_rect_contains(spl_r, mx, my);
    bool  max_hov = !app->tools_menu_open && km_rect_contains(max_r, mx, my);
    bool  cls_hov = !app->tools_menu_open && km_rect_contains(close_r, mx, my);
    bool  is_max  = (app->dock.maximized_leaf == lf_idx);
    bool  can_cls = studio_dock_can_close_tab(&app->dock, lf_idx);

    km_draw_rect(dl, spl_r, spl_hov ? km_color_rgb(72, 86, 112) : km_color_rgb(46, 54, 70));
    km_draw_rect(dl,
                 max_r,
                 is_max ? km_color_rgb(56, 102, 160)
                        : (max_hov ? km_color_rgb(72, 86, 112) : km_color_rgb(46, 54, 70)));
    km_draw_rect(dl,
                 close_r,
                 !can_cls ? km_color_rgb(38, 42, 52)
                          : (cls_hov ? km_color_rgb(148, 56, 64) : km_color_rgb(84, 42, 48)));
    studio_draw_text_ui(dl, app->ui_font, "|", spl_r.x + 6.0f, spl_r.y + 3.0f, 1.0f, km_color_rgb(210, 222, 240));
    studio_draw_text_ui(dl,
                        app->ui_font,
                        "M",
                        max_r.x + 6.0f,
                        max_r.y + 3.0f,
                        1.0f,
                        is_max ? km_color_rgb(245, 250, 255) : km_color_rgb(210, 222, 240));
    studio_draw_text_ui(dl,
                        app->ui_font,
                        "X",
                        close_r.x + 6.0f,
                        close_r.y + 3.0f,
                        1.0f,
                        can_cls ? km_color_rgb(255, 200, 205) : km_color_rgb(110, 118, 134));
}

void studio_app_step(StudioApp* app, float dt, bool rasterize) {
    if (!app)
        return;
    uint64_t frame_t0 = km_time_now_us();

    /* ── Phase 1 (T_MAIN): host input, + Tools dropdown, toolbar & dock layout, isolated pane reset ── */
    km_engine_begin_step(&app->engine, dt);
    if (app->status_timer > 0.0) {
        app->status_timer -= (double)dt;
        if (app->status_timer < 0.0)
            app->status_timer = 0.0;
    }

    bool any_btn_held_or_rel = false;
    for (int b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
        if (app->engine.input.mouse_down[b] || app->engine.input.mouse_released[b]) {
            any_btn_held_or_rel = true;
            break;
        }
    }
    if (!any_btn_held_or_rel)
        app->suppress_pane_mouse_until_release = false;

    float            win_w = (float)app->engine.width;
    float            win_h = (float)app->engine.height;
    StudioToolbarBtn btns[12];
    size_t           btn_cnt    = studio_build_toolbar_layout(app, win_w, btns, 12u);
    KmRect           menu_r     = studio_tools_dropdown_rect(btns[0].rect, win_w, win_h);
    KmRect           perf_btn_r = {
        win_w - 58.0f, win_h - (float)STUDIO_STATUS_BAR_H + 3.0f, 52.0f, (float)STUDIO_STATUS_BAR_H - 6.0f};
    bool overlay_consumed = app->suppress_pane_mouse_until_release;
    bool escape_consumed  = false;

    /* Global keyboard shortcuts */
    bool mod_cmd_or_ctrl = (app->engine.input.mods & (KM_MOD_GUI | KM_MOD_CTRL)) != 0u;
    int  focused_ws      = studio_dock_leaf_active_ws(&app->dock, app->dock.focused_leaf);
    if (app->engine.input.keys_pressed[KM_KEY_ESCAPE]) {
        if (app->tools_menu_open) {
            app->tools_menu_open    = false;
            app->tools_drag_pending = false;
            escape_consumed         = true;
        } else if (app->asset_drag.active) {
            app->asset_drag.active = false;
            escape_consumed        = true;
        } else if (app->dock.tab_dragging || app->dock.tab_drag_pending) {
            studio_dock_cancel_tab_drag(&app->dock);
            escape_consumed = true;
        } else if (focused_ws == STUDIO_WS_SCENE) {
            StudioSceneState* sc_esc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
            if (sc_esc && sc_esc->playing && app->workspaces[STUDIO_WS_SCENE].surface.ui.focus_id == 0u) {
                studio_app_set_playing(app, false);
                escape_consumed = true;
            }
        }
    }
    if (!app->tools_menu_open && app->engine.input.keys_pressed[KM_KEY_F5]) {
        StudioSceneState* sc_f5 = app->workspaces[STUDIO_WS_SCENE].kernel.state;
        studio_app_set_playing(app, !(sc_f5 && sc_f5->playing));
    }
    if (!app->tools_menu_open && mod_cmd_or_ctrl && app->engine.input.keys_pressed['s'] &&
        focused_ws != STUDIO_WS_TERMINAL &&
        ((app->engine.input.mods & KM_MOD_GUI) != 0u || focused_ws != STUDIO_WS_BRED)) {
        char err[256] = {0};
        if (!studio_app_save_all(app, nullptr, err, sizeof(err))) {
            snprintf(app->status_msg, sizeof(app->status_msg), "Save failed: %.150s", err);
            app->status_is_error = true;
            app->status_timer    = 5.0;
        }
    }

    /* Handle cross-pane Asset Drag-and-Drop */
    if (app->asset_drag.active) {
        overlay_consumed      = true;
        app->asset_drag.cur_x = app->engine.input.mouse_x;
        app->asset_drag.cur_y = app->engine.input.mouse_y;
        if (!app->engine.input.mouse_down[KM_MOUSE_LEFT] || app->engine.input.mouse_released[KM_MOUSE_LEFT]) {
            studio_app_drop_asset_at(app, &app->asset_drag.item, app->engine.input.mouse_x, app->engine.input.mouse_y);
            app->asset_drag.active                 = false;
            app->suppress_pane_mouse_until_release = true;
        }
    }

    /* Handle open + Tools dropdown (supports both click-to-open AND drag-to-dock!) */
    if (app->tools_drag_pending) {
        overlay_consumed = true;
        float mx         = app->engine.input.mouse_x;
        float my         = app->engine.input.mouse_y;
        float dx         = mx - app->tools_drag_x;
        float dy         = my - app->tools_drag_y;
        if (!app->engine.input.mouse_down[KM_MOUSE_LEFT] || app->engine.input.mouse_released[KM_MOUSE_LEFT]) {
            int  w     = app->tools_drag_ws;
            bool shift = (app->engine.input.mods & KM_MOD_SHIFT) != 0u;
            if (w >= 0 && w < STUDIO_WS_COUNT) {
                if (shift && app->dock.focused_leaf >= 0) {
                    int target_leaf = app->dock.focused_leaf;
                    if (studio_dock_is_ws_open(&app->dock, w)) {
                        if (!(app->dock.nodes[target_leaf].tab_count == 1u &&
                              app->dock.nodes[target_leaf].tabs[0] == w)) {
                            studio_dock_detach_ws_tab(&app->dock, w);
                        }
                    }
                    target_leaf = app->dock.focused_leaf;
                    if (!(studio_dock_leaf_active_ws(&app->dock, target_leaf) == w &&
                          app->dock.nodes[target_leaf].tab_count == 1u)) {
                        studio_dock_split_leaf_side(&app->dock, target_leaf, STUDIO_DOCK_SPLIT_H, false, w, 0.5f);
                    }
                } else {
                    studio_dock_focus_workspace(&app->dock, w);
                }
                snprintf(app->status_msg, sizeof(app->status_msg), "Opened %s", studio_workspace_short_name(w));
                app->status_is_error = false;
                app->status_timer    = 3.0;
            }
            app->tools_menu_open    = false;
            app->tools_drag_pending = false;
        } else if ((dx * dx + dy * dy) >= 36.0f) {
            int w                   = app->tools_drag_ws;
            app->tools_menu_open    = false;
            app->tools_drag_pending = false;
            studio_dock_begin_external_drag(&app->dock, w, mx, my);
        }
    } else if (app->tools_menu_open) {
        overlay_consumed = true;
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT]) {
            app->suppress_pane_mouse_until_release = true;
            if (km_rect_contains(menu_r, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                bool handled = false;
                for (int w = 0; w < STUDIO_WS_COUNT; ++w) {
                    KmRect ir = studio_tools_item_rect(menu_r, w);
                    if (km_rect_contains(ir, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                        app->tools_drag_pending = true;
                        app->tools_drag_ws      = w;
                        app->tools_drag_x       = app->engine.input.mouse_x;
                        app->tools_drag_y       = app->engine.input.mouse_y;
                        handled                 = true;
                        break;
                    }
                }
                if (!handled) {
                    KmRect reset_r = studio_tools_item_rect(menu_r, STUDIO_WS_COUNT);
                    if (km_rect_contains(reset_r, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                        studio_dock_apply_preset(&app->dock, "engine");
                        app->tools_menu_open = false;
                        app->settings_dirty  = true;
                        snprintf(app->status_msg, sizeof(app->status_msg), "Reset Layout -> engine");
                        app->status_is_error = false;
                        app->status_timer    = 3.0;
                    }
                }
            } else if (!km_rect_contains(btns[0].rect, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
                app->tools_menu_open = false;
            }
        }
    }

    if (win_h > (float)(STUDIO_TOOLBAR_H + STUDIO_STATUS_BAR_H) &&
        app->engine.input.mouse_y >= win_h - (float)STUDIO_STATUS_BAR_H) {
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT] || app->engine.input.mouse_down[KM_MOUSE_LEFT]) {
            overlay_consumed = true;
            if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT])
                app->suppress_pane_mouse_until_release = true;
        }
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT] &&
            km_rect_contains(perf_btn_r, app->engine.input.mouse_x, app->engine.input.mouse_y)) {
            app->show_perf_hud  = !app->show_perf_hud;
            app->settings_dirty = true;
        }
    }

    if (app->engine.input.mouse_y < (float)STUDIO_TOOLBAR_H) {
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT] || app->engine.input.mouse_down[KM_MOUSE_LEFT])
            overlay_consumed = true;
        if (app->engine.input.mouse_pressed[KM_MOUSE_LEFT]) {
            app->suppress_pane_mouse_until_release = true;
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
                        app->status_is_error = false;
                        app->status_timer    = 3.0;
                    } else if (btns[i].action_id == 1) {
                        StudioSceneState* sc        = app->workspaces[STUDIO_WS_SCENE].kernel.state;
                        bool              prev_snap = sc ? sc->snap_grid : false;
                        (void)prev_snap;
                        studio_app_set_playing(app, !(sc && sc->playing));
                    } else if (btns[i].action_id == 2) {
                        char zip_path[1024], err[256] = {0};
                        snprintf(zip_path, sizeof(zip_path), "%.800s/bundle.zip", app->project.root_dir);
                        if (studio_export_zip_bundle(app, zip_path, err, sizeof(err))) {
                            snprintf(app->status_msg, sizeof(app->status_msg), "Exported %.180s", zip_path);
                            app->status_is_error = false;
                        } else {
                            snprintf(app->status_msg, sizeof(app->status_msg), "Export failed: %.150s", err);
                            app->status_is_error = true;
                        }
                        app->status_timer = 4.0;
                    } else if (btns[i].action_id == 3) {
                        char err[256] = {0};
                        if (!studio_app_save_all(app, nullptr, err, sizeof(err))) {
                            snprintf(app->status_msg, sizeof(app->status_msg), "Save failed: %.150s", err);
                            app->status_is_error = true;
                            app->status_timer    = 5.0;
                        }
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
        int nxt = studio_dock_find_unopened_ws(&app->dock, cur + 1);
        if (nxt >= 0) {
            studio_dock_split_leaf(&app->dock, split_leaf, STUDIO_DOCK_SPLIT_H, nxt, 0.5f);
            snprintf(app->status_msg, sizeof(app->status_msg), "Split opened %s", studio_workspace_short_name(nxt));
            app->status_is_error = false;
        } else {
            snprintf(app->status_msg, sizeof(app->status_msg), "All %d workspaces are already open", STUDIO_WS_COUNT);
            app->status_is_error = false;
        }
        app->status_timer = 3.0;
    } else if (max_leaf >= 0) {
        studio_dock_toggle_maximize(&app->dock, max_leaf);
    } else if (close_leaf >= 0) {
        studio_dock_close_leaf(&app->dock, close_leaf);
    }

    float  chrome_h  = (float)(STUDIO_TOOLBAR_H + STUDIO_STATUS_BAR_H);
    KmRect work_area = {
        0.0f,
        (float)STUDIO_TOOLBAR_H,
        win_w,
        (win_h > chrome_h + 40.0f) ? (win_h - chrome_h) : 100.0f,
    };
    studio_dock_layout(&app->dock, work_area);

    int leaves[STUDIO_DOCK_MAX_NODES];
    int leaf_count = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);

    for (int i = 0; i < STUDIO_WS_COUNT; ++i)
        app->workspaces[i].active_this_frame = false;

    if ((app->engine.input.mods & (KM_MOD_CTRL | KM_MOD_GUI)) != 0u || (app->total_frames % 15u) == 0u) {
        char* clip_snap = km_engine_clipboard_get(&app->engine);
        if (clip_snap) {
            snprintf(app->clip_cache, sizeof(app->clip_cache), "%.4095s", clip_snap);
            free(clip_snap);
        } else {
            app->clip_cache[0] = '\0';
        }
    }
    StudioPhase2Task tasks[STUDIO_WS_COUNT];
    size_t           task_count       = 0u;
    bool             wait_before_main = false;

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
        if (escape_consumed)
            pane_in.keys_pressed[KM_KEY_ESCAPE] = false;
        if (ws_id == STUDIO_WS_BRED && (pane_in.mods & (KM_MOD_CTRL | KM_MOD_GUI)) != 0u)
            wait_before_main = true;
        km_pane_surface_reset_frame(&ws->surface,
                                    app->dock.nodes[lf_idx].body_rect,
                                    &app->engine.fonts,
                                    &pane_in,
                                    app->engine.pixel_scale,
                                    app->clip_cache);
        ws->surface.pane_focused = (lf_idx == app->dock.focused_leaf);
        tasks[task_count++]      = (StudioPhase2Task){.ws = ws, .dt = dt, .ran = false};
    }

    /* ── Phase 2 (T_WORKERS || T_MAIN) ── */
    KmJobFence fence = {0};
    km_job_fence_init(&fence, app->jobs);

    for (size_t i = 0; i < task_count; ++i) {
        StudioWorkspace* ws = tasks[i].ws;
        if (ws->kernel.vt->thread_policy == KM_KERNEL_THREAD_PARALLEL && app->jobs && ws->kernel.strand) {
            km_strand_submit(ws->kernel.strand, KM_JOB_PRIO_FRAME, studio_worker_job, &tasks[i], &fence);
        }
    }
    if (wait_before_main)
        km_job_fence_wait(&fence);
    for (size_t i = 0; i < task_count; ++i) {
        StudioWorkspace* ws = tasks[i].ws;
        if (ws->kernel.vt->thread_policy == KM_KERNEL_THREAD_MAIN_ONLY || !app->jobs || !ws->kernel.strand) {
            studio_worker_job(&tasks[i], 0);
        }
    }
    if (!wait_before_main)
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

    StudioSceneState* sc        = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    bool              prev_snap = sc ? sc->snap_grid : false;
    (void)prev_snap;
    if (sc && sc->play_toggle_requested) {
        sc->play_toggle_requested = false;
        if (sc->playing)
            studio_app_set_playing(app, false);
        else if (sc->has_play_frame && !sc->runtime_err[0]) {
            sc->playing                                          = true;
            app->workspaces[STUDIO_WS_SCENE].surface.ui.focus_id = 0u;
            snprintf(app->status_msg, sizeof(app->status_msg), "Resumed main.scm -- WASD/Arrows + Space in Scene");
            app->status_is_error = false;
            app->status_timer    = 4.0;
        } else {
            studio_app_set_playing(app, true);
        }
    }
    if (sc && sc->step_once_requested) {
        sc->step_once_requested = false;
        if (!sc->has_play_frame) {
            char* live = studio_app_copy_live_script(app);
            bool  ok   = studio_scene_start_play(sc, live);
            free(live);
            sc->playing = false;
            if (!ok) {
                snprintf(app->status_msg, sizeof(app->status_msg), "Script error: %.180s", sc->runtime_err);
                app->status_is_error = true;
                app->status_timer    = 5.0;
            }
        }
        if (sc->cart && !sc->runtime_err[0]) {
            sc->playing = false;
            studio_scene_step_sim(sc, 1.0f / 60.0f, true);
            if (sc->runtime_err[0])
                snprintf(app->status_msg, sizeof(app->status_msg), "Script error: %.180s", sc->runtime_err);
            else
                snprintf(app->status_msg,
                         sizeof(app->status_msg),
                         "Stepped 1 frame (%llu | t=%.2fs)",
                         (unsigned long long)sc->step_count,
                         (double)sc->sim_time);
            app->status_is_error = (sc->runtime_err[0] != '\0');
            app->status_timer    = 4.0;
        }
    }
    if (sc && sc->sync_to_bred_requested) {
        sc->sync_to_bred_requested = false;
        studio_app_sync_scene_to_bred(app, nullptr, 0u);
    }

    if (sc && sc->open_inspector_requested) {
        sc->open_inspector_requested = false;
        studio_dock_focus_workspace(&app->dock, STUDIO_WS_HIERARCHY);
    }

    StudioBrowserState* br = app->workspaces[STUDIO_WS_ASSETS].kernel.state;
    if (br) {
        if (br->focus_ws_request >= 0) {
            studio_dock_focus_workspace(&app->dock, br->focus_ws_request);
            br->focus_ws_request = -1;
        }
        if (br->drag_started_out) {
            br->drag_started_out   = false;
            app->asset_drag.active = true;
            app->asset_drag.item   = br->drag_item;
            app->asset_drag.cur_x  = app->engine.input.mouse_x;
            app->asset_drag.cur_y  = app->engine.input.mouse_y;
        }
    }

    if (sc && sc->snap_grid != app->settings.snap_grid)
        app->settings_dirty = true;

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
                KmRect hit = sp->splitter_rect;
                hit.x -= 2.0f;
                hit.y -= 2.0f;
                hit.w += 4.0f;
                hit.h += 4.0f;
                bool sp_hov = !app->tools_menu_open &&
                              km_rect_contains(hit, app->engine.input.mouse_x, app->engine.input.mouse_y);
                km_draw_rect(&app->engine.draw,
                             sp->splitter_rect,
                             (i == app->dock.drag_split_node)
                                 ? km_color_rgb(92, 184, 255)
                                 : (sp_hov ? km_color_rgb(66, 86, 118) : km_color_rgb(28, 33, 44)));
            }
        }
    }

    /* Live Drag-and-Drop Drop Preview + 5-Way Docking Compass + Floating Ghost Tab */
    if (app->dock.tab_dragging) {
        if (app->dock.drop_zone != STUDIO_DROP_NONE && app->dock.drop_preview_rect.w > 2.0f) {
            km_draw_rect(&app->engine.draw, app->dock.drop_preview_rect, km_color_rgba(78, 172, 255, 72));
            km_draw_rect_lines(&app->engine.draw, app->dock.drop_preview_rect, 2.0f, km_color_rgb(108, 200, 255));
        }

        if (app->dock.drop_target_leaf >= 0 && app->dock.drop_zone >= STUDIO_DROP_CENTER &&
            app->dock.drop_zone <= STUDIO_DROP_BOTTOM) {
            const StudioDockNode* tlf = &app->dock.nodes[app->dock.drop_target_leaf];
            if (tlf->kind == STUDIO_DOCK_LEAF && tlf->body_rect.w >= 110.0f && tlf->body_rect.h >= 110.0f) {
                bool   can_split = app->dock.drag_external ||
                                   !(app->dock.drop_target_leaf == app->dock.drag_src_leaf && tlf->tab_count <= 1u);
                KmRect cr, lr, rr, tr, dbr;
                studio_dock_compass_rects(tlf->body_rect, &cr, &lr, &rr, &tr, &dbr);
                const struct {
                    KmRect             r;
                    StudioDockDropZone z;
                    const char*        lbl;
                    bool               enabled;
                } PADS[5] = {
                    {cr, STUDIO_DROP_CENTER, "+", true},
                    {lr, STUDIO_DROP_LEFT, "<", can_split},
                    {rr, STUDIO_DROP_RIGHT, ">", can_split},
                    {tr, STUDIO_DROP_TOP, "^", can_split},
                    {dbr, STUDIO_DROP_BOTTOM, "v", can_split},
                };
                for (int p = 0; p < 5; ++p) {
                    if (!PADS[p].enabled)
                        continue;
                    bool active_pad = (app->dock.drop_zone == PADS[p].z);
                    km_draw_rect(&app->engine.draw,
                                 PADS[p].r,
                                 active_pad ? km_color_rgba(78, 172, 255, 230) : km_color_rgba(24, 32, 46, 215));
                    km_draw_rect_lines(&app->engine.draw,
                                       PADS[p].r,
                                       1.5f,
                                       active_pad ? km_color_rgb(235, 248, 255) : km_color_rgb(96, 174, 240));
                    studio_draw_text_ui(&app->engine.draw,
                                        app->ui_font,
                                        PADS[p].lbl,
                                        PADS[p].r.x + PADS[p].r.w * 0.5f - 4.0f,
                                        PADS[p].r.y + 4.0f,
                                        1.1f,
                                        km_color_rgb(240, 248, 255));
                }
            }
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
        case STUDIO_DROP_ROOT_LEFT:
            zname = "Dock Outer Left";
            break;
        case STUDIO_DROP_ROOT_RIGHT:
            zname = "Dock Outer Right";
            break;
        case STUDIO_DROP_ROOT_TOP:
            zname = "Dock Outer Top";
            break;
        case STUDIO_DROP_ROOT_BOTTOM:
            zname = "Dock Outer Bottom";
            break;
        default:
            break;
        }
        char ghost[64];
        snprintf(ghost, sizeof(ghost), "%s -> %s", studio_workspace_short_name(app->dock.drag_ws_id), zname);
        float gw = floorf(studio_measure_ui_w(app, ghost, 1.05f) + 18.0f);
        if (gw < 140.0f)
            gw = 140.0f;
        float gx = app->dock.drag_cur_x + 12.0f;
        float gy = app->dock.drag_cur_y + 12.0f;
        if (gx + gw > win_w - 4.0f)
            gx = win_w - gw - 4.0f;
        if (gy + 26.0f > win_h - 4.0f)
            gy = win_h - 30.0f;
        KmRect gr = {gx, gy, gw, 24.0f};
        km_draw_rect(&app->engine.draw, gr, km_color_rgba(24, 32, 46, 240));
        km_draw_rect_lines(&app->engine.draw, gr, 1.5f, km_color_rgb(108, 200, 255));
        studio_draw_text_ui(
            &app->engine.draw, app->ui_font, ghost, gr.x + 8.0f, gr.y + 4.0f, 1.05f, km_color_rgb(240, 246, 255));
    }

    /* Cross-pane Asset Drag Overlay & Floating Ghost Pill */
    if (app->asset_drag.active) {
        KmRect sc_r = {0}, hg_r = {0};
        if (studio_dock_is_ws_visible(&app->dock, STUDIO_WS_SCENE, &sc_r) &&
            km_rect_contains(sc_r, app->asset_drag.cur_x, app->asset_drag.cur_y)) {
            km_draw_rect(&app->engine.draw, sc_r, km_color_rgba(96, 225, 155, 32));
            km_draw_rect_lines(&app->engine.draw, sc_r, 2.0f, km_color_rgb(96, 225, 155));
        } else if (studio_dock_is_ws_visible(&app->dock, STUDIO_WS_HIERARCHY, &hg_r) &&
                   km_rect_contains(hg_r, app->asset_drag.cur_x, app->asset_drag.cur_y)) {
            km_draw_rect(&app->engine.draw, hg_r, km_color_rgba(108, 200, 255, 32));
            km_draw_rect_lines(&app->engine.draw, hg_r, 2.0f, km_color_rgb(108, 200, 255));
        }
        char aghost[96];
        snprintf(aghost, sizeof(aghost), "+ %.48s (%.16s)", app->asset_drag.item.name, app->asset_drag.item.kind);
        float gw = floorf(studio_measure_ui_w(app, aghost, 1.05f) + 18.0f);
        if (gw < 140.0f)
            gw = 140.0f;
        float gx = app->asset_drag.cur_x + 12.0f;
        float gy = app->asset_drag.cur_y + 12.0f;
        if (gx + gw > win_w - 4.0f)
            gx = win_w - gw - 4.0f;
        if (gy + 26.0f > win_h - 4.0f)
            gy = win_h - 30.0f;
        KmRect gr = {gx, gy, gw, 24.0f};
        km_draw_rect(&app->engine.draw, gr, km_color_rgba(24, 34, 42, 240));
        km_draw_rect_lines(&app->engine.draw, gr, 1.5f, km_color_rgb(96, 225, 155));
        studio_draw_text_ui(
            &app->engine.draw, app->ui_font, aghost, gr.x + 8.0f, gr.y + 4.0f, 1.05f, km_color_rgb(236, 250, 242));
    }

    /* Top Toolbar */
    km_draw_rect(&app->engine.draw, (KmRect){0.0f, 0.0f, win_w, (float)STUDIO_TOOLBAR_H}, km_color_rgb(20, 24, 33));
    km_draw_rect(
        &app->engine.draw, (KmRect){0.0f, (float)STUDIO_TOOLBAR_H - 1.0f, win_w, 1.0f}, km_color_rgb(56, 66, 86));
    float brand_end_x = 12.0f + studio_measure_ui_w(app, "SUMMA STUDIO", 1.35f) + 12.0f;
    studio_draw_text_ui(
        &app->engine.draw, app->ui_font, "SUMMA STUDIO", 12.0f, 11.0f, 1.35f, km_color_rgb(108, 198, 255));
    float proj_max_w = (btn_cnt > 0u ? (btns[0].rect.x - 8.0f - brand_end_x) : 80.0f);
    char  fitted_proj[128];
    if (studio_fit_ui_text(app, app->project.name, proj_max_w, 1.15f, fitted_proj, sizeof(fitted_proj)) > 0u) {
        studio_draw_text_ui(
            &app->engine.draw, app->ui_font, fitted_proj, brand_end_x, 11.0f, 1.15f, km_color_rgb(195, 208, 228));
    }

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
        float tw = studio_measure_ui_w(app, lbl, 1.05f);
        float tx = btns[i].rect.x + (btns[i].rect.w - tw) * 0.5f;
        if (tx < btns[i].rect.x + 4.0f)
            tx = btns[i].rect.x + 4.0f;
        studio_draw_text_ui(
            &app->engine.draw, app->ui_font, lbl, tx, btns[i].rect.y + 5.0f, 1.05f, km_color_rgb(235, 240, 248));
    }

    KmJobTelemetry tel = {0};
    if (app->jobs)
        km_job_system_telemetry(app->jobs, &tel);
    uint64_t frame_us  = km_time_now_us() - frame_t0;
    app->last_frame_ms = (double)frame_us / 1000.0;
    app->total_frames++;

    /* Bottom Status Bar (renders status_msg OR focused pane's surf->status_line + optional Perf toggle) */
    if (win_h > (float)(STUDIO_TOOLBAR_H + STUDIO_STATUS_BAR_H)) {
        KmRect sb_r = {0.0f, win_h - (float)STUDIO_STATUS_BAR_H, win_w, (float)STUDIO_STATUS_BAR_H};
        km_draw_rect(
            &app->engine.draw, sb_r, app->status_is_error ? km_color_rgb(44, 22, 26) : km_color_rgb(18, 22, 30));
        km_draw_rect(&app->engine.draw,
                     (KmRect){0.0f, sb_r.y, win_w, 1.0f},
                     app->status_is_error ? km_color_rgb(190, 72, 82) : km_color_rgb(48, 58, 76));

        int                    f_ws_id = studio_dock_leaf_active_ws(&app->dock, app->dock.focused_leaf);
        const StudioWorkspace* f_ws =
            (f_ws_id >= 0 && f_ws_id < STUDIO_WS_COUNT) ? &app->workspaces[f_ws_id] : nullptr;
        const char* pane_status = (f_ws && f_ws->surface.status_line[0]) ? f_ws->surface.status_line : "";
        char        bar_txt[320];
        if (app->status_is_error || (app->status_timer > 0.0 && app->status_msg[0]) || !pane_status[0]) {
            if (pane_status[0] && !app->status_is_error)
                snprintf(bar_txt,
                         sizeof(bar_txt),
                         "%.160s  |  %s: %.120s",
                         app->status_msg,
                         studio_workspace_short_name(f_ws_id),
                         pane_status);
            else
                snprintf(bar_txt, sizeof(bar_txt), "%s", app->status_msg[0] ? app->status_msg : "Ready");
        } else {
            snprintf(bar_txt, sizeof(bar_txt), "%s: %.260s", studio_workspace_short_name(f_ws_id), pane_status);
        }

        bool phov = km_rect_contains(perf_btn_r, app->engine.input.mouse_x, app->engine.input.mouse_y);
        km_draw_rect(&app->engine.draw,
                     perf_btn_r,
                     app->show_perf_hud ? km_color_rgb(56, 98, 152)
                                        : (phov ? km_color_rgb(46, 54, 72) : km_color_rgb(30, 36, 48)));
        km_draw_rect_lines(&app->engine.draw,
                           perf_btn_r,
                           1.0f,
                           app->show_perf_hud ? km_color_rgb(112, 198, 255) : km_color_rgb(60, 70, 90));
        float pw = studio_measure_ui_w(app, "Perf", 1.0f);
        studio_draw_text_ui(&app->engine.draw,
                            app->ui_font,
                            "Perf",
                            perf_btn_r.x + (perf_btn_r.w - pw) * 0.5f,
                            perf_btn_r.y + 2.0f,
                            1.0f,
                            km_color_rgb(218, 228, 244));

        float right_reserved = perf_btn_r.x - 10.0f;
        if (app->show_perf_hud) {
            char stats[128];
            snprintf(stats,
                     sizeof(stats),
                     "%uW | jobs:%llu | bus:%llu | %.1fms",
                     (unsigned)tel.worker_count,
                     (unsigned long long)tel.frame_jobs_ran,
                     (unsigned long long)app->asset_bus.total_dispatched,
                     app->last_frame_ms);
            float sw = studio_measure_ui_w(app, stats, 1.0f);
            float sx = perf_btn_r.x - sw - 12.0f;
            if (sx > 180.0f) {
                studio_draw_text_ui(
                    &app->engine.draw, app->ui_font, stats, sx, sb_r.y + 5.0f, 1.0f, km_color_rgb(156, 204, 245));
                right_reserved = sx - 12.0f;
            }
        }

        char    fitted_bar[320];
        float   bar_max_w = right_reserved - 10.0f;
        KmColor scol = app->status_is_error
                           ? km_color_rgb(255, 168, 174)
                           : (app->status_timer > 0.0 ? km_color_rgb(156, 224, 186) : km_color_rgb(186, 200, 222));
        if (studio_fit_ui_text(app, bar_txt, bar_max_w, 1.0f, fitted_bar, sizeof(fitted_bar)) > 0u) {
            studio_draw_text_ui(&app->engine.draw, app->ui_font, fitted_bar, 10.0f, sb_r.y + 5.0f, 1.0f, scol);
        }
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
                                ir.y + 4.0f,
                                1.1f,
                                km_color_rgb(235, 242, 252));
        }
        KmRect reset_r = studio_tools_item_rect(menu_r, STUDIO_WS_COUNT);
        bool   rhov    = km_rect_contains(reset_r, app->engine.input.mouse_x, app->engine.input.mouse_y);
        km_draw_rect(&app->engine.draw, reset_r, rhov ? km_color_rgb(66, 52, 72) : km_color_rgb(36, 30, 44));
        studio_draw_text_ui(&app->engine.draw,
                            app->ui_font,
                            "Reset Layout (Engine)",
                            reset_r.x + 10.0f,
                            reset_r.y + 4.0f,
                            1.05f,
                            km_color_rgb(235, 220, 250));
        studio_draw_text_ui(&app->engine.draw,
                            app->ui_font,
                            "Drag: Dock | Click: Tab",
                            menu_r.x + 10.0f,
                            menu_r.y + menu_r.h - 20.0f,
                            1.0f,
                            km_color_rgb(148, 168, 198));
    }

    /* Auto-save persistent user settings & dock layout to ~/.config/exokomodo/studio/settings.dron */
    if (app->settings_auto_save && app->settings.auto_save_layout &&
        (studio_dock_consume_dirty(&app->dock) || app->settings_dirty)) {
        studio_app_save_settings(app, nullptr, nullptr, 0u);
    }

    /* ── Phase 5 (T_MAIN) ── */
    km_engine_end_step(&app->engine, rasterize);
}
