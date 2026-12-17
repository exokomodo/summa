#define _POSIX_C_SOURCE 200809L

#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_app.h>
#include <studio/studio_export.h>
#include <unistd.h>

struct StudioMcpBridge {
    pthread_mutex_t mu;
    pthread_cond_t  cv;
    pthread_t       thread;
    bool            thread_started;
    bool            has_request;
    bool            has_response;
    bool            stop;
    char            req_line[16384];
    char            resp_line[65536];
};

static KmRect studio_mcp_work_area(const StudioApp* app) {
    float ch = (float)(STUDIO_TOOLBAR_H + STUDIO_STATUS_BAR_H);
    float wh = ((float)app->engine.height > ch + 40.0f) ? ((float)app->engine.height - ch) : 100.0f;
    return (KmRect){0.0f, (float)STUDIO_TOOLBAR_H, (float)app->engine.width, wh};
}

static bool studio_mcp_project_info(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    (void)args;
    *out_is_error         = false;
    StudioApp*        app = userdata;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    snprintf(out_text,
             out_cap,
             "{\"name\":\"%s\",\"root_dir\":\"%s\",\"layout\":\"%s\",\"workers\":%u,\"assets\":%zu,\"entities\":%zu}",
             app->project.name,
             app->project.root_dir,
             app->dock.current_layout,
             app->jobs ? (unsigned)km_job_system_worker_count(app->jobs) : 0u,
             app->project.asset_count,
             sc ? sc->entity_count : 0u);
    return true;
}

static bool studio_mcp_project_new(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app    = userdata;
    const char* name   = km_mcp_arg_str(args, "name");
    const char* dir    = km_mcp_arg_str(args, "dir");
    const char* layout = km_mcp_arg_str(args, "layout");
    studio_project_init(&app->project, (name && *name) ? name : "SummaApp", (dir && *dir) ? dir : ".");
    char err[256] = {0};
    if (dir && *dir && !studio_project_scaffold_dir(&app->project, dir, err, sizeof(err))) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "project_new failed: %s", err);
        return true;
    }
    if (layout && *layout) {
        studio_dock_apply_preset(&app->dock, layout);
        studio_dock_layout(&app->dock, studio_mcp_work_area(app));
    }
    *out_is_error = false;
    snprintf(
        out_text, out_cap, "{\"ok\":true,\"name\":\"%s\",\"dir\":\"%s\"}", app->project.name, app->project.root_dir);
    return true;
}

static bool studio_mcp_open_workspace(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app = userdata;
    const char* ws  = km_mcp_arg_str(args, "workspace");
    int         id  = studio_workspace_from_name(ws);
    if (id < 0) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "unknown workspace '%s'", ws ? ws : "");
        return true;
    }
    int lf = studio_dock_focus_workspace(&app->dock, id);
    studio_dock_layout(&app->dock, studio_mcp_work_area(app));
    *out_is_error = false;
    snprintf(out_text, out_cap, "{\"ok\":true,\"workspace\":\"%s\",\"leaf\":%d}", studio_workspace_short_name(id), lf);
    return true;
}

static bool
studio_mcp_set_layout(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app    = userdata;
    const char* layout = km_mcp_arg_str(args, "layout");
    bool        ok     = studio_dock_apply_preset(&app->dock, layout ? layout : "engine");
    studio_dock_layout(&app->dock, studio_mcp_work_area(app));
    *out_is_error = !ok;
    snprintf(out_text, out_cap, "{\"ok\":%s,\"layout\":\"%s\"}", ok ? "true" : "false", app->dock.current_layout);
    return true;
}

static StudioDockDropZone studio_mcp_parse_zone(const char* s) {
    if (!s || !*s || strcmp(s, "center") == 0)
        return STUDIO_DROP_CENTER;
    if (strcmp(s, "left") == 0)
        return STUDIO_DROP_LEFT;
    if (strcmp(s, "right") == 0)
        return STUDIO_DROP_RIGHT;
    if (strcmp(s, "top") == 0)
        return STUDIO_DROP_TOP;
    if (strcmp(s, "bottom") == 0)
        return STUDIO_DROP_BOTTOM;
    if (strcmp(s, "root-left") == 0)
        return STUDIO_DROP_ROOT_LEFT;
    if (strcmp(s, "root-right") == 0)
        return STUDIO_DROP_ROOT_RIGHT;
    if (strcmp(s, "root-top") == 0)
        return STUDIO_DROP_ROOT_TOP;
    if (strcmp(s, "root-bottom") == 0)
        return STUDIO_DROP_ROOT_BOTTOM;
    return STUDIO_DROP_NONE;
}

static bool
studio_mcp_move_tab(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app    = userdata;
    const char* ws_str = km_mcp_arg_str(args, "workspace");
    const char* tgt_ws = km_mcp_arg_str(args, "target_workspace");
    const char* z_str  = km_mcp_arg_str(args, "zone");
    int64_t     tgt_lf = -1;
    km_mcp_arg_i64(args, "target_leaf", &tgt_lf);
    int                ws_id = studio_workspace_from_name(ws_str);
    StudioDockDropZone zone  = studio_mcp_parse_zone(z_str);
    if (ws_id < 0 || zone == STUDIO_DROP_NONE) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "invalid workspace or zone");
        return true;
    }
    int dst_leaf = (int)tgt_lf;
    if (tgt_ws && *tgt_ws) {
        int tw = studio_workspace_from_name(tgt_ws);
        if (tw >= 0)
            studio_dock_find_ws_location(&app->dock, tw, &dst_leaf, nullptr);
    }
    if (dst_leaf < 0)
        dst_leaf = app->dock.focused_leaf;
    bool ok = studio_dock_dock_workspace(&app->dock, ws_id, dst_leaf, zone, STUDIO_DOCK_MAX_TABS);
    studio_dock_layout(&app->dock, studio_mcp_work_area(app));
    *out_is_error = !ok;
    snprintf(out_text,
             out_cap,
             "{\"ok\":%s,\"workspace\":\"%s\",\"focused_leaf\":%d}",
             ok ? "true" : "false",
             studio_workspace_key_name(ws_id),
             app->dock.focused_leaf);
    return true;
}

static bool studio_mcp_get_dock_tree(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    (void)args;
    StudioApp* app = userdata;
    int        leaves[STUDIO_DOCK_MAX_NODES];
    int        n = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);
    size_t     w = 0u;
    w += (size_t)snprintf(out_text,
                          out_cap,
                          "{\"layout\":\"%s\",\"focused_leaf\":%d,\"leaves\":[",
                          app->dock.current_layout,
                          app->dock.focused_leaf);
    for (int i = 0; i < n && w + 128u < out_cap; ++i) {
        const StudioDockNode* lf = &app->dock.nodes[leaves[i]];
        w += (size_t)snprintf(out_text + w,
                              out_cap - w,
                              "%s{\"id\":%d,\"active\":\"%s\",\"tabs\":[",
                              i > 0 ? "," : "",
                              leaves[i],
                              studio_workspace_key_name(studio_dock_leaf_active_ws(&app->dock, leaves[i])));
        for (size_t t = 0u; t < lf->tab_count && w + 32u < out_cap; ++t) {
            w += (size_t)snprintf(
                out_text + w, out_cap - w, "%s\"%s\"", t > 0u ? "," : "", studio_workspace_key_name(lf->tabs[t]));
        }
        w += (size_t)snprintf(out_text + w, out_cap - w, "]}");
    }
    snprintf(out_text + w, out_cap - w, "]}");
    *out_is_error = false;
    return true;
}

static bool studio_mcp_scene_reparent(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*        app = userdata;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    const char*       en  = km_mcp_arg_str(args, "entity");
    const char*       par = km_mcp_arg_str(args, "parent");
    if (!sc || !en || !*en) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "entity required");
        return true;
    }
    uint32_t eid = 0u, pid = 0u;
    uint32_t en_num = (uint32_t)strtoul(en, nullptr, 10);
    for (size_t i = 0u; i < sc->entity_count; ++i) {
        if (sc->entities[i].active &&
            (strcmp(sc->entities[i].name, en) == 0 || (en_num > 0u && sc->entities[i].id == en_num))) {
            eid = sc->entities[i].id;
            break;
        }
    }
    if (par && *par && strcmp(par, "root") != 0 && strcmp(par, "0") != 0) {
        uint32_t par_num = (uint32_t)strtoul(par, nullptr, 10);
        for (size_t i = 0u; i < sc->entity_count; ++i) {
            if (sc->entities[i].active &&
                (strcmp(sc->entities[i].name, par) == 0 || (par_num > 0u && sc->entities[i].id == par_num))) {
                pid = sc->entities[i].id;
                break;
            }
        }
        if (pid == 0u) {
            *out_is_error = true;
            snprintf(out_text, out_cap, "parent '%s' not found", par);
            return true;
        }
    }
    bool ok       = studio_scene_reparent_entity(sc, eid, pid);
    *out_is_error = !ok;
    snprintf(out_text, out_cap, "{\"ok\":%s,\"entity_id\":%u,\"parent_id\":%u}", ok ? "true" : "false", eid, pid);
    return true;
}

static bool studio_mcp_save_settings(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app      = userdata;
    const char* path     = km_mcp_arg_str(args, "path");
    char        err[256] = {0};
    bool        ok       = studio_app_save_settings(app, path, err, sizeof(err));
    *out_is_error        = !ok;
    snprintf(
        out_text, out_cap, ok ? "{\"saved\":\"%s\"}" : "%s", ok ? ((path && *path) ? path : app->settings_path) : err);
    return true;
}

static bool studio_mcp_load_settings(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app      = userdata;
    const char* path     = km_mcp_arg_str(args, "path");
    char        err[256] = {0};
    bool        ok       = studio_app_load_settings(app, path, err, sizeof(err));
    *out_is_error        = !ok;
    snprintf(out_text, out_cap, ok ? "{\"loaded\":true}" : "%s", err[0] ? err : "failed loading settings");
    return true;
}

static bool
studio_mcp_scene_info(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    (void)args;
    StudioApp*        app = userdata;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    if (!sc) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "scene unavailable");
        return true;
    }
    *out_is_error = false;
    snprintf(out_text,
             out_cap,
             "{\"playing\":%s,\"steps\":%llu,\"time\":%.3f,\"entities\":%zu,\"hot_mesh\":%llu,\"hot_tex\":%llu,\"hot_"
             "sprite\":%llu,\"hot_sfx\":%llu,\"hot_last\":\"%s\"}",
             sc->playing ? "true" : "false",
             (unsigned long long)sc->step_count,
             (double)sc->sim_time,
             sc->entity_count,
             (unsigned long long)sc->hot_mesh_ver,
             (unsigned long long)sc->hot_tex_ver,
             (unsigned long long)sc->hot_sprite_ver,
             (unsigned long long)sc->hot_sfx_ver,
             sc->hot_last_event);
    return true;
}

static bool studio_mcp_scene_add_entity(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*        app = userdata;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    const char*       nm  = km_mcp_arg_str(args, "name");
    const char*       kd  = km_mcp_arg_str(args, "kind");
    const char*       ar  = km_mcp_arg_str(args, "asset_ref");
    double            x = 0.0, y = 1.0, z = 0.0, sx = 1.0, sy = 1.0, sz = 1.0;
    int64_t           r = 120, g = 200, b = 255;
    bool              dyn = false;
    km_mcp_arg_f64(args, "x", &x);
    km_mcp_arg_f64(args, "y", &y);
    km_mcp_arg_f64(args, "z", &z);
    km_mcp_arg_f64(args, "sx", &sx);
    km_mcp_arg_f64(args, "sy", &sy);
    km_mcp_arg_f64(args, "sz", &sz);
    km_mcp_arg_i64(args, "r", &r);
    km_mcp_arg_i64(args, "g", &g);
    km_mcp_arg_i64(args, "b", &b);
    km_mcp_arg_bool(args, "dynamic", &dyn);
    int32_t idx   = studio_scene_add_entity(sc,
                                            nm ? nm : "Entity",
                                            kd ? kd : "box",
                                            (float)x,
                                            (float)y,
                                            (float)z,
                                            (float)sx,
                                            (float)sy,
                                            (float)sz,
                                            (uint8_t)r,
                                            (uint8_t)g,
                                            (uint8_t)b,
                                            255u,
                                            dyn,
                                            ar);
    *out_is_error = (idx < 0);
    snprintf(out_text, out_cap, "{\"ok\":%s,\"index\":%d}", idx >= 0 ? "true" : "false", idx);
    return true;
}

static bool studio_mcp_scene_set_transform(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*        app = userdata;
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    const char*       en  = km_mcp_arg_str(args, "entity");
    double            x = 0.0, y = 0.0, z = 0.0, sx = 0.0, sy = 0.0, sz = 0.0;
    km_mcp_arg_f64(args, "x", &x);
    km_mcp_arg_f64(args, "y", &y);
    km_mcp_arg_f64(args, "z", &z);
    km_mcp_arg_f64(args, "sx", &sx);
    km_mcp_arg_f64(args, "sy", &sy);
    km_mcp_arg_f64(args, "sz", &sz);
    bool ok =
        studio_scene_set_transform(sc, en ? en : "1", (float)x, (float)y, (float)z, (float)sx, (float)sy, (float)sz);
    *out_is_error = !ok;
    snprintf(out_text, out_cap, "{\"ok\":%s}", ok ? "true" : "false");
    return true;
}

static bool studio_mcp_sync_scene_to_bred(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    (void)args;
    StudioApp* app          = userdata;
    char       summary[256] = "";
    bool       ok           = studio_app_sync_scene_to_bred(app, summary, sizeof(summary));
    *out_is_error           = !ok;
    if (!ok) {
        snprintf(out_text, out_cap, "failed syncing Scene to Bred main.scm");
        return true;
    }
    char   esc[512];
    size_t w = 0u;
    for (size_t i = 0u; summary[i] != '\0' && w + 2u < sizeof(esc); ++i) {
        unsigned char c = (unsigned char)summary[i];
        if (c == '"' || c == '\\') {
            esc[w++] = '\\';
            esc[w++] = (char)c;
        } else if (c >= 0x20u) {
            esc[w++] = (char)c;
        }
    }
    esc[w] = '\0';
    snprintf(out_text, out_cap, "{\"synced\":true,\"summary\":\"%s\"}", esc);
    return true;
}

static bool
studio_mcp_play(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    (void)args;
    StudioApp*        app = userdata;
    bool              ok  = studio_app_set_playing(app, true);
    StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    *out_is_error         = (sc == nullptr);
    snprintf(out_text,
             out_cap,
             "{\"playing\":%s,\"ok\":%s}",
             (sc && sc->playing) ? "true" : "false",
             ok ? "true" : "false");
    return true;
}

static bool
studio_mcp_pause(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    (void)args;
    StudioApp* app = userdata;
    studio_app_set_playing(app, false);
    *out_is_error = false;
    snprintf(out_text, out_cap, "{\"playing\":false}");
    return true;
}

static bool
studio_mcp_step(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp* app    = userdata;
    int64_t    frames = 1;
    bool       rast   = false;
    km_mcp_arg_i64(args, "frames", &frames);
    km_mcp_arg_bool(args, "rasterize", &rast);
    if (frames < 1)
        frames = 1;
    if (frames > 600)
        frames = 600;
    for (int64_t i = 0; i < frames; ++i) {
        studio_app_step(app, 1.0f / 60.0f, rast && (i + 1 == frames));
    }
    *out_is_error = false;
    snprintf(out_text,
             out_cap,
             "{\"stepped\":%lld,\"total_frames\":%llu}",
             (long long)frames,
             (unsigned long long)app->total_frames);
    return true;
}

static bool
studio_mcp_hot_reload(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app = userdata;
    const char* ws  = km_mcp_arg_str(args, "workspace");
    int         wid = ws ? studio_workspace_from_name(ws) : -1;

    int fired = 0;
    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        if (wid >= 0 && i != wid)
            continue;
        if (i == STUDIO_WS_SCENE)
            continue;
        const KmAppKernel* k = &app->workspaces[i].kernel;
        if (!k->vt || !k->state || !k->vt->serialize_dron)
            continue;
        char*  dtxt = nullptr;
        size_t dlen = 0u;
        if (k->vt->serialize_dron(k->state, &dtxt, &dlen) && dtxt) {
            const char* kind = (i == STUDIO_WS_PIXELART) ? "sprite" : k->vt->name;
            studio_asset_bus_publish(&app->asset_bus, i, kind, k->vt->name, 0u, dtxt, dlen + 1u, free);
            fired++;
        }
    }

    KmAppKernel kernels_snap[STUDIO_WS_COUNT];
    for (int i = 0; i < STUDIO_WS_COUNT; ++i)
        kernels_snap[i] = app->workspaces[i].kernel;
    studio_asset_bus_dispatch_pending(&app->asset_bus, kernels_snap, STUDIO_WS_COUNT);

    *out_is_error = false;
    snprintf(out_text,
             out_cap,
             "{\"reloaded\":%d,\"dispatched\":%llu}",
             fired,
             (unsigned long long)app->asset_bus.total_dispatched);
    return true;
}

static bool
studio_mcp_eval(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*        app  = userdata;
    StudioSceneState* sc   = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    const char*       expr = km_mcp_arg_str(args, "expr");
    if (!sc || !expr || !*expr) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "expr required");
        return true;
    }
    char err[256] = {0};
    bool ok       = studio_scene_eval_scheme(sc, expr, out_text, out_cap, err, sizeof(err));
    *out_is_error = !ok;
    if (!ok)
        snprintf(out_text, out_cap, "%s", err[0] ? err : "eval failed");
    return true;
}

static bool
studio_mcp_screenshot(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app  = userdata;
    const char* path = km_mcp_arg_str(args, "path");
    if (!path || !*path) {
        *out_is_error = true;
        snprintf(out_text, out_cap, "path required");
        return true;
    }
    studio_app_step(app, 0.0f, true);
    bool ok       = km_engine_snapshot_png(&app->engine, path);
    *out_is_error = !ok;
    snprintf(out_text, out_cap, ok ? "{\"saved\":\"%s\"}" : "snapshot_png failed", path);
    return true;
}

static bool studio_mcp_export_cartridge(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app      = userdata;
    const char* dir      = km_mcp_arg_str(args, "dir");
    char        err[256] = {0};
    bool        ok       = studio_export_cartridge_dir(app, dir ? dir : app->project.root_dir, err, sizeof(err));
    *out_is_error        = !ok;
    snprintf(
        out_text, out_cap, ok ? "{\"exported_dir\":\"%s\"}" : "%s", ok ? (dir ? dir : app->project.root_dir) : err);
    return true;
}

static bool
studio_mcp_export_zip(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app      = userdata;
    const char* path     = km_mcp_arg_str(args, "path");
    char        err[256] = {0};
    bool        ok       = studio_export_zip_bundle(app, path ? path : "bundle.zip", err, sizeof(err));
    *out_is_error        = !ok;
    snprintf(out_text, out_cap, ok ? "{\"exported_zip\":\"%s\"}" : "%s", ok ? (path ? path : "bundle.zip") : err);
    return true;
}

static bool
studio_mcp_save_dron(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app      = userdata;
    const char* dir      = km_mcp_arg_str(args, "dir");
    char        err[256] = {0};
    bool        ok       = studio_app_save_all(app, dir, err, sizeof(err));
    *out_is_error        = !ok;
    snprintf(out_text, out_cap, ok ? "{\"saved\":true}" : "%s", err);
    return true;
}

static bool
studio_mcp_load_dron(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata) {
    StudioApp*  app      = userdata;
    const char* kind     = km_mcp_arg_str(args, "workspace");
    const char* path     = km_mcp_arg_str(args, "path");
    char        err[256] = {0};
    bool        ok       = studio_app_open_file(app, kind, path, err, sizeof(err));
    *out_is_error        = !ok;
    snprintf(out_text, out_cap, ok ? "{\"loaded\":\"%s\"}" : "%s", ok ? (path ? path : "") : err);
    return true;
}

void studio_app_init_mcp(StudioApp* app, const char* namespace_filter_or_null) {
    if (!app)
        return;
    StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
    km_mcp_init(&app->mcp, &app->engine, sc ? sc->cart : nullptr);
    km_mcp_set_server_name(&app->mcp, "summa-studio");
    km_mcp_set_namespace_filter(&app->mcp, namespace_filter_or_null);

    struct {
        const char* name;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"studio/project_info",
         "Inspect project manifest, layout, workers, and workspace counts.",
         "{\"type\":\"object\"}",
         studio_mcp_project_info},
        {"studio/project_new",
         "Create/scaffold a new Studio project directory with project.dron, scene.dron, and main.scm.",
         "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"dir\":{\"type\":\"string\"},"
         "\"layout\":{\"type\":\"string\"}}}",
         studio_mcp_project_new},
        {"studio/open_workspace",
         "Focus or switch tab to a Studio workspace "
         "(scene/bred/terminal/modeler/texture/pixelart/sfx/daw/spitball/hierarchy/assets).",
         "{\"type\":\"object\",\"properties\":{\"workspace\":{\"type\":\"string\"}},\"required\":[\"workspace\"]}",
         studio_mcp_open_workspace},
        {"studio/set_layout",
         "Switch docking layout preset (engine, starter, quad, scene+code, code+term, modeler+texture, "
         "pixelart+scene, daw+sfx).",
         "{\"type\":\"object\",\"properties\":{\"layout\":{\"type\":\"string\"}},\"required\":[\"layout\"]}",
         studio_mcp_set_layout},
        {"studio/move_tab",
         "Move/dock a workspace tab onto another workspace/leaf or outer root edge.",
         "{\"type\":\"object\",\"properties\":{\"workspace\":{\"type\":\"string\"},"
         "\"target_workspace\":{\"type\":\"string\"},\"target_leaf\":{\"type\":\"integer\"},"
         "\"zone\":{\"type\":\"string\"}},\"required\":[\"workspace\"]}",
         studio_mcp_move_tab},
        {"studio/get_dock_tree",
         "Inspect current Studio dock tree leaves, tabs, and focused pane.",
         "{\"type\":\"object\"}",
         studio_mcp_get_dock_tree},
        {"studio/scene_info",
         "Inspect scene playback state, entities, and AssetBus hot-reload versions.",
         "{\"type\":\"object\"}",
         studio_mcp_scene_info},
        {"studio/scene_add_entity",
         "Add an entity to the Studio scene with transform, color, physics flag, and asset ref.",
         "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"kind\":{\"type\":\"string\"},\"x\":{"
         "\"type\":\"number\"},\"y\":{\"type\":\"number\"},\"z\":{\"type\":\"number\"},\"sx\":{\"type\":\"number\"},"
         "\"sy\":{\"type\":\"number\"},\"sz\":{\"type\":\"number\"},\"r\":{\"type\":\"integer\"},\"g\":{\"type\":"
         "\"integer\"},\"b\":{\"type\":\"integer\"},\"dynamic\":{\"type\":\"boolean\"},\"asset_ref\":{\"type\":"
         "\"string\"}}}",
         studio_mcp_scene_add_entity},
        {"studio/scene_set_transform",
         "Update entity position and scale by name or ID.",
         "{\"type\":\"object\",\"properties\":{\"entity\":{\"type\":\"string\"},\"x\":{\"type\":\"number\"},\"y\":{"
         "\"type\":\"number\"},\"z\":{\"type\":\"number\"},\"sx\":{\"type\":\"number\"},\"sy\":{\"type\":\"number\"},"
         "\"sz\":{\"type\":\"number\"}}}",
         studio_mcp_scene_set_transform},
        {"studio/scene_reparent",
         "Reparent a scene graph entity under another entity or root (\"root\"/\"0\").",
         "{\"type\":\"object\",\"properties\":{\"entity\":{\"type\":\"string\"},\"parent\":{\"type\":\"string\"}},"
         "\"required\":[\"entity\"]}",
         studio_mcp_scene_reparent},
        {"studio/sync_scene_to_bred",
         "Surgically patch Bred's main.scm to reflect current Stage entity transforms, additions, and deletions.",
         "{\"type\":\"object\"}",
         studio_mcp_sync_scene_to_bred},
        {"studio/play", "Start live Scene simulation playback.", "{\"type\":\"object\"}", studio_mcp_play},
        {"studio/pause", "Pause Scene simulation playback.", "{\"type\":\"object\"}", studio_mcp_pause},
        {"studio/step",
         "Step Studio scheduler N frames across visible worker threads and T_MAIN.",
         "{\"type\":\"object\",\"properties\":{\"frames\":{\"type\":\"integer\"},\"rasterize\":{\"type\":\"boolean\"}}"
         "}",
         studio_mcp_step},
        {"studio/hot_reload",
         "Trigger deterministic StudioAssetBus fanout and physics rebuild.",
         "{\"type\":\"object\",\"properties\":{\"workspace\":{\"type\":\"string\"}}}",
         studio_mcp_hot_reload},
        {"studio/eval",
         "Evaluate an R7RS Scheme expression inside Scene's live Komodo cartridge.",
         "{\"type\":\"object\",\"properties\":{\"expr\":{\"type\":\"string\"}},\"required\":[\"expr\"]}",
         studio_mcp_eval},
        {"studio/screenshot",
         "Rasterize Studio frame and write PNG.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}",
         studio_mcp_screenshot},
        {"studio/export_cartridge",
         "Export complete standalone Komodo cartridge directory (main.scm + .dron assets).",
         "{\"type\":\"object\",\"properties\":{\"dir\":{\"type\":\"string\"}}}",
         studio_mcp_export_cartridge},
        {"studio/export_zip",
         "Package project.dron, scene.dron, main.scm, and all workspace .dron assets into a PKZIP .zip archive.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         studio_mcp_export_zip},
        {"studio/save_dron",
         "Save project and all workspace .dron files.",
         "{\"type\":\"object\",\"properties\":{\"dir\":{\"type\":\"string\"}}}",
         studio_mcp_save_dron},
        {"studio/load_dron",
         "Open a .dron or script file in its matching Studio workspace.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"workspace\":{\"type\":\"string\"}},"
         "\"required\":[\"path\"]}",
         studio_mcp_load_dron},
        {"studio/save_settings",
         "Save user preferences & dock layout tree to settings.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         studio_mcp_save_settings},
        {"studio/load_settings",
         "Load user preferences & dock layout tree from settings.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         studio_mcp_load_settings},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        km_mcp_register_tool(&app->mcp, TOOLS[i].name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, app);
    }

    for (int i = 0; i < STUDIO_WS_COUNT; ++i) {
        const KmAppKernel* k = &app->workspaces[i].kernel;
        if (k->vt && k->vt->register_mcp && k->state) {
            k->vt->register_mcp(&app->mcp, k->state, k->vt->name);
        }
    }
    app->mcp_initialized = true;
}

bool studio_app_mcp_handle_line(StudioApp* app, const char* json_line, char* out_buf, size_t out_cap) {
    if (!app)
        return false;
    if (!app->mcp_initialized)
        studio_app_init_mcp(app, nullptr);
    return km_mcp_handle_line(&app->mcp, json_line, out_buf, out_cap);
}

int studio_app_run_mcp_stdio(StudioApp* app) {
    if (!app)
        return 1;
    if (!app->mcp_initialized)
        studio_app_init_mcp(app, nullptr);
    return km_mcp_run_stdio(&app->mcp);
}

static void* studio_gui_mcp_thread_main(void* ud) {
    StudioApp*       app = ud;
    StudioMcpBridge* br  = app->mcp_bridge;
    char             line[16384];

    for (;;) {
        pthread_mutex_lock(&br->mu);
        bool stopping = br->stop;
        pthread_mutex_unlock(&br->mu);
        if (stopping)
            break;

        struct pollfd pfd = {.fd = STDIN_FILENO, .events = POLLIN};
        int           rc  = poll(&pfd, 1, 50);
        if (rc < 0)
            break;
        if (rc == 0)
            continue;
        if (!(pfd.revents & POLLIN))
            break;
        if (!fgets(line, sizeof(line), stdin))
            break;

        size_t n = strlen(line);
        while (n > 0u && (line[n - 1u] == '\n' || line[n - 1u] == '\r'))
            line[--n] = '\0';
        if (n == 0u)
            continue;

        pthread_mutex_lock(&br->mu);
        if (br->stop) {
            pthread_mutex_unlock(&br->mu);
            break;
        }
        snprintf(br->req_line, sizeof(br->req_line), "%s", line);
        br->has_request  = true;
        br->has_response = false;
        while (!br->has_response && !br->stop) {
            pthread_cond_wait(&br->cv, &br->mu);
        }
        if (br->has_response && br->resp_line[0]) {
            fprintf(stdout, "%s\n", br->resp_line);
            fflush(stdout);
        }
        br->has_response = false;
        pthread_mutex_unlock(&br->mu);
    }
    return nullptr;
}

bool studio_app_start_gui_mcp_thread(StudioApp* app) {
    if (!app)
        return false;
    if (!app->mcp_initialized)
        studio_app_init_mcp(app, nullptr);
    if (!app->mcp_bridge) {
        StudioMcpBridge* br = calloc(1u, sizeof(*br));
        if (!br)
            return false;
        pthread_mutex_init(&br->mu, nullptr);
        pthread_cond_init(&br->cv, nullptr);
        app->mcp_bridge = br;
    }
    if (!app->mcp_bridge->thread_started) {
        if (pthread_create(&app->mcp_bridge->thread, nullptr, studio_gui_mcp_thread_main, app) != 0)
            return false;
        app->mcp_bridge->thread_started = true;
    }
    return true;
}

void studio_app_stop_gui_mcp_thread(StudioApp* app) {
    if (!app || !app->mcp_bridge)
        return;
    StudioMcpBridge* br = app->mcp_bridge;
    pthread_mutex_lock(&br->mu);
    br->stop = true;
    pthread_cond_broadcast(&br->cv);
    pthread_mutex_unlock(&br->mu);
    if (br->thread_started) {
        pthread_join(br->thread, nullptr);
        br->thread_started = false;
    }
    pthread_cond_destroy(&br->cv);
    pthread_mutex_destroy(&br->mu);
    free(br);
    app->mcp_bridge = nullptr;
}

void studio_app_drain_gui_mcp(StudioApp* app) {
    if (!app || !app->mcp_bridge)
        return;
    StudioMcpBridge* br = app->mcp_bridge;
    pthread_mutex_lock(&br->mu);
    if (br->has_request) {
        br->has_request  = false;
        br->resp_line[0] = '\0';
        km_mcp_handle_line(&app->mcp, br->req_line, br->resp_line, sizeof(br->resp_line));
        br->has_response = true;
        pthread_cond_broadcast(&br->cv);
    }
    pthread_mutex_unlock(&br->mu);
}
