#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_kernel.h>
#include <komodo/km_bundle.h>
#include <komodo/km_cartridge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_app.h>
#include <studio/studio_export.h>
#include <studio/studio_settings.h>
#include <unistd.h>

static const char* test_settings_file(void) {
    static char buf[256] = {0};
    if (!buf[0])
        snprintf(buf, sizeof(buf), "/tmp/summa_studio_test_settings_%ld.dron", (long)getpid());
    return buf;
}

static void reset_test_settings(void) {
    remove(test_settings_file());
    setenv("SUMMA_STUDIO_SETTINGS_PATH", test_settings_file(), 1);
    unsetenv("SUMMA_STUDIO_NO_SETTINGS");
}

static StudioApp* make_studio(uint32_t workers, const char* layout) {
    StudioApp* app = calloc(1u, sizeof(*app));
    if (!app)
        return nullptr;
    char err[256] = {0};
    if (!studio_app_init(app, 1280u, 800u, workers, nullptr, layout, err, sizeof(err))) {
        free(app);
        return nullptr;
    }
    return app;
}

static void free_studio(StudioApp* app) {
    if (!app)
        return;
    studio_app_destroy(app);
    free(app);
}

typedef StudioApp* StudioAppPtr;

#define SCOPED_STUDIO(var, workers, layout) \
    SUMMA_TEST_SCOPED_VALUE(StudioAppPtr, var, make_studio(workers, layout), free_studio)

typedef struct {
    KmZipEntryInfo* items;
    size_t          count;
} ScopedZipList;

static ScopedZipList make_zip_list(const char* path) {
    ScopedZipList z = {0};
    km_zip_list_entries(path, &z.items, &z.count);
    return z;
}

static void free_zip_list(ScopedZipList z) {
    free(z.items);
}

#define SCOPED_ZIP_LIST(var, path) SUMMA_TEST_SCOPED_VALUE(ScopedZipList, var, make_zip_list(path), free_zip_list)

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
    bool         eng_ok;
} ScopedCart;

typedef ScopedCart* ScopedCartPtr;

static ScopedCartPtr make_cart(uint32_t w, uint32_t h) {
    ScopedCartPtr c = calloc(1u, sizeof(*c));
    if (!c)
        return nullptr;
    c->eng_ok = km_engine_init(&c->eng, w, h, 1ULL);
    if (c->eng_ok)
        c->cart = km_cartridge_create(&c->eng);
    return c;
}

static void free_cart(ScopedCartPtr c) {
    if (!c)
        return;
    if (c->cart)
        km_cartridge_destroy(c->cart);
    if (c->eng_ok)
        km_engine_free(&c->eng);
    free(c);
}

#define SCOPED_CART(var, w, h) SUMMA_TEST_SCOPED_VALUE(ScopedCartPtr, var, make_cart(w, h), free_cart)

static void rm_tree_test_dir(const char* dir) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "rm -rf \"%s\"", dir);
    int rc = system(cmd);
    (void)rc;
}

static void call_mcp(StudioApp* app, const char* req, char* resp, size_t cap) {
    memset(resp, 0, cap);
    SUMMA_TEST_ASSERT(studio_app_mcp_handle_line(app, req, resp, cap));
}

void test_studio_quad_parallel_threading(void) {
    SCOPED_STUDIO(app, 4u, "quad") {
        SUMMA_TEST_ASSERT(app != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("quad", app->dock.current_layout);
        SUMMA_TEST_ASSERT(app->threaded);

        for (int i = 0; i < 5; ++i) {
            studio_app_step(app, 1.0f / 60.0f, i == 4);
        }

        SUMMA_TEST_ASSERT(app->total_frames == 5u);
        KmJobTelemetry tel = {0};
        km_job_system_telemetry(app->jobs, &tel);
        SUMMA_TEST_ASSERT(tel.worker_count == 4u);
        SUMMA_TEST_ASSERT(tel.frame_jobs_ran >= 10u);

        SUMMA_TEST_ASSERT(app->workspaces[STUDIO_WS_SCENE].frame_runs == 5u);
        SUMMA_TEST_ASSERT(app->workspaces[STUDIO_WS_BRED].frame_runs == 5u);
        SUMMA_TEST_ASSERT(atomic_load(&app->workspaces[STUDIO_WS_SCENE].surface.last_worker_id) == 0);
        SUMMA_TEST_ASSERT(atomic_load(&app->workspaces[STUDIO_WS_BRED].surface.last_worker_id) == 0);

        SUMMA_TEST_ASSERT(app->workspaces[STUDIO_WS_MODELER].frame_runs == 5u);
        SUMMA_TEST_ASSERT(app->workspaces[STUDIO_WS_TEXTURE].frame_runs == 5u);
        SUMMA_TEST_ASSERT(app->engine.draw.count > 0u);

        size_t clip_cmds = 0u;
        for (size_t c = 0; c < app->engine.draw.count; ++c) {
            if (app->engine.draw.cmds[c].kind == KM_CMD_CLIP)
                clip_cmds++;
        }
        SUMMA_TEST_ASSERT(app->engine.draw.clip_depth == 0u);
        SUMMA_TEST_ASSERT(clip_cmds >= 8u);
    }
}

void test_studio_dock_tab_drag_drop_and_close(void) {
    reset_test_settings();
    SCOPED_STUDIO(app, 0u, nullptr) {
        SUMMA_TEST_ASSERT(app != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("engine", app->dock.current_layout);

        /* Clean classic game-engine default layout: middle [Scene, Bred], bottom [Assets, Terminal], right [Hierarchy]
         */
        int leaves[STUDIO_DOCK_MAX_NODES];
        int n = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);
        SUMMA_TEST_ASSERT(n == 3);
        int mid_leaf   = leaves[0];
        int bot_leaf   = leaves[1];
        int right_leaf = leaves[2];
        SUMMA_TEST_ASSERT(app->dock.nodes[mid_leaf].tab_count == 2u);
        SUMMA_TEST_ASSERT(app->dock.nodes[mid_leaf].tabs[0] == STUDIO_WS_SCENE);
        SUMMA_TEST_ASSERT(app->dock.nodes[mid_leaf].tabs[1] == STUDIO_WS_BRED);
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app->dock, mid_leaf) == STUDIO_WS_SCENE);

        SUMMA_TEST_ASSERT(app->dock.nodes[bot_leaf].tab_count == 2u);
        SUMMA_TEST_ASSERT(app->dock.nodes[bot_leaf].tabs[0] == STUDIO_WS_ASSETS);
        SUMMA_TEST_ASSERT(app->dock.nodes[bot_leaf].tabs[1] == STUDIO_WS_TERMINAL);
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app->dock, bot_leaf) == STUDIO_WS_ASSETS);

        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tab_count == 1u);
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app->dock, right_leaf) == STUDIO_WS_HIERARCHY);
        SUMMA_TEST_ASSERT(!studio_dock_is_ws_open(&app->dock, STUDIO_WS_TEXTURE));

        /* Bred starts with main.scm scene script active (NOT factorial *scratch*) */
        BredKernelState* bks = app->workspaces[STUDIO_WS_BRED].kernel.state;
        BredEditor*      ed  = bred_kernel_editor(bks);
        BredBuffer*      ab  = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(ab != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("main.scm", ab->name);
        char* btxt = bred_buffer_to_string(ab, nullptr);
        SUMMA_TEST_ASSERT(btxt != nullptr && strstr(btxt, "km-draw") != nullptr && strstr(btxt, "(fact ") == nullptr);
        free(btxt);

        /* Reorder tabs in bottom leaf, drag Terminal across to right Hierarchy leaf, then split root left */
        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app->dock, bot_leaf, 1u, bot_leaf, STUDIO_DROP_CENTER, 0u));
        SUMMA_TEST_ASSERT(app->dock.nodes[bot_leaf].tabs[0] == STUDIO_WS_TERMINAL);
        SUMMA_TEST_ASSERT(app->dock.nodes[bot_leaf].tabs[1] == STUDIO_WS_ASSETS);

        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app->dock, bot_leaf, 0u, right_leaf, STUDIO_DROP_CENTER, 1u));
        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tab_count == 2u);
        SUMMA_TEST_ASSERT(app->dock.nodes[bot_leaf].tab_count == 1u);

        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app->dock, right_leaf, 1u, -1, STUDIO_DROP_ROOT_LEFT, 0u));
        n = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);
        SUMMA_TEST_ASSERT(n == 4);
        int root_left_term = app->dock.focused_leaf;
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app->dock, root_left_term) == STUDIO_WS_TERMINAL);

        /* Drag unopened Texture workspace from + Tools into Scene leaf as a tab, then close both */
        SUMMA_TEST_ASSERT(studio_dock_dock_workspace(&app->dock, STUDIO_WS_TEXTURE, mid_leaf, STUDIO_DROP_CENTER, 2u));
        SUMMA_TEST_ASSERT(app->dock.nodes[mid_leaf].tab_count == 3u);
        SUMMA_TEST_ASSERT(studio_dock_close_tab(&app->dock, mid_leaf, 2u));
        SUMMA_TEST_ASSERT(studio_dock_close_leaf(&app->dock, root_left_term));
        SUMMA_TEST_ASSERT(studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES) == 3);

        /* Starter preset still available */
        SUMMA_TEST_ASSERT(studio_dock_apply_preset(&app->dock, "starter"));
        SUMMA_TEST_ASSERT_EQ_STR("starter", app->dock.current_layout);
        SUMMA_TEST_ASSERT(studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES) == 2);
    }
    reset_test_settings();
}

void test_studio_scene_play_live_cartridge_and_stop_restore(void) {
    SCOPED_STUDIO(app, 0u, "starter") {
        SUMMA_TEST_ASSERT(app != nullptr);
        StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
        SUMMA_TEST_ASSERT(sc != nullptr && sc->entity_count >= 5u);

        float orig_x      = sc->entities[3].x;
        sc->entities[3].x = 222.0f;

        char resp[8192];
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/set_text\","
                 "\"arguments\":{\"buffer\":\"main.scm\",\"text\":"
                 "\"(define studio-tick 0)\\n(define (km-init) (km/seed 7))\\n"
                 "(define (km-update dt) (set! studio-tick (+ studio-tick 1)))\\n"
                 "(define (km-draw) (km/clear 10 20 30 255) (km/rect 100.0 100.0 80.0 80.0 250 120 60 255))\"}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\"isError\":false") != nullptr);

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/"
                 "play\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(sc->playing);

        studio_app_step(app, 1.0f / 60.0f, false);
        studio_app_step(app, 1.0f / 60.0f, false);
        SUMMA_TEST_ASSERT(sc->runtime_err[0] == '\0');
        SUMMA_TEST_ASSERT(sc->sim_eng.fb.pixels != nullptr);
        SUMMA_TEST_ASSERT(sc->play_fb_tex != 0u);

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/eval\","
                 "\"arguments\":{\"expr\":\"studio-tick\"}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\"isError\":false") != nullptr);

        /* Stopping Play restores edit-mode entity state cleanly */
        sc->entities[3].x = 999.0f;
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/"
                 "pause\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(!sc->playing);
        SUMMA_TEST_ASSERT(sc->entities[3].x == 222.0f && orig_x != 222.0f);
    }
}

void test_studio_asset_bus_hot_reload(void) {
    SCOPED_STUDIO(app, 2u, "quad") {
        SUMMA_TEST_ASSERT(app != nullptr);
        char resp[8192];

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"texture/set_preset\",\"arguments\":{\"preset\":\"metal\"}}}",
                 resp,
                 sizeof(resp));
        studio_app_step(app, 1.0f / 60.0f, false);
        studio_app_step(app, 1.0f / 60.0f, false);

        const StudioSceneState* sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
        SUMMA_TEST_ASSERT(sc != nullptr);
        SUMMA_TEST_ASSERT(sc->hot_tex_ver >= 1u);
        SUMMA_TEST_ASSERT(app->asset_bus.total_dispatched >= 1u);

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/open_workspace\",\"arguments\":{\"workspace\":\"pixelart\"}}}",
                 resp,
                 sizeof(resp));
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"pixelart/draw_pixel\",\"arguments\":{\"x\":2,\"y\":2,\"color_idx\":4}}}",
                 resp,
                 sizeof(resp));
        studio_app_step(app, 1.0f / 60.0f, false);
        studio_app_step(app, 1.0f / 60.0f, false);

        SUMMA_TEST_ASSERT(sc->hot_sprite_ver >= 1u);
    }
}

void test_studio_embedded_terminal(void) {
    SCOPED_STUDIO(app, 2u, "code+term") {
        SUMMA_TEST_ASSERT(app != nullptr);
        char resp[8192];

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/open_workspace\",\"arguments\":{\"workspace\":\"terminal\"}}}",
                 resp,
                 sizeof(resp));

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"terminal/send_input\",\"arguments\":{\"text\":\"echo STUDIO_TERM_OK\\n\"}}}",
                 resp,
                 sizeof(resp));

        bool found = false;
        for (int attempt = 0; attempt < 25; ++attempt) {
            struct timespec ts = {0, 15000000L};
            nanosleep(&ts, nullptr);
            studio_app_step(app, 1.0f / 60.0f, false);
            call_mcp(app,
                     "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"terminal/read_screen\",\"arguments\":{}}}",
                     resp,
                     sizeof(resp));
            if (strstr(resp, "STUDIO_TERM_OK") != nullptr) {
                found = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(found);
    }
}

void test_studio_ai_agent_mcp_build_export_and_boot(void) {
    const char* proj_dir    = "/tmp/summa_studio_test_proj";
    const char* export_dir  = "/tmp/summa_studio_test_cart";
    const char* bundle_zip  = "/tmp/summa_studio_test_bundle.zip";
    const char* extract_dir = "/tmp/summa_studio_test_unzipped";
    rm_tree_test_dir(proj_dir);
    rm_tree_test_dir(export_dir);
    rm_tree_test_dir(extract_dir);
    remove(bundle_zip);

    SCOPED_STUDIO(app, 2u, "quad") {
        SUMMA_TEST_ASSERT(app != nullptr);
        char resp[32768];

        call_mcp(app, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{}}", resp, sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "studio/export_zip") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "pixelart/draw_pixel") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "texture/set_preset") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "sfx/generate_preset") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "bred/get_text") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "terminal/send_input") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "modeler/info") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "daw/set_transport") != nullptr);
        SUMMA_TEST_ASSERT(strstr(resp, "simplogic/") == nullptr);

        char cmd[1024];
        snprintf(cmd,
                 sizeof(cmd),
                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/project_new\","
                 "\"arguments\":{\"name\":\"AgentQuest\",\"dir\":\"%s\",\"layout\":\"quad\"}}}",
                 proj_dir);
        call_mcp(app, cmd, resp, sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "AgentQuest") != nullptr);

        call_mcp(
            app,
            "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/scene_add_entity\","
            "\"arguments\":{\"name\":\"AgentBot\",\"kind\":\"box\",\"x\":320.0,\"y\":240.0,\"sx\":60.0,\"sy\":60.0,"
            "\"r\":90,\"g\":225,\"b\":150,\"dynamic\":true}}}",
            resp,
            sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"ok\\\":true") != nullptr && strstr(resp, "index") != nullptr);

        call_mcp(
            app,
            "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"pixelart/draw_pixel\","
            "\"arguments\":{\"x\":1,\"y\":1,\"color_idx\":5}}}",
            resp,
            sizeof(resp));
        call_mcp(
            app,
            "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"sfx/generate_preset\","
            "\"arguments\":{\"kind\":\"pickup\",\"seed\":9}}}",
            resp,
            sizeof(resp));
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"texture/set_preset\","
                 "\"arguments\":{\"preset\":\"stone\"}}}",
                 resp,
                 sizeof(resp));
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/eval\","
                 "\"arguments\":{\"expr\":\"(+ 20 22)\"}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "42") != nullptr);

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/hot_reload\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));

        snprintf(cmd,
                 sizeof(cmd),
                 "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/export_cartridge\",\"arguments\":{\"dir\":\"%s\"}}}",
                 export_dir);
        call_mcp(app, cmd, resp, sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "exported_dir") != nullptr);

        snprintf(cmd,
                 sizeof(cmd),
                 "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/export_zip\",\"arguments\":{\"path\":\"%s\"}}}",
                 bundle_zip);
        call_mcp(app, cmd, resp, sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "exported_zip") != nullptr);
    }

    SCOPED_ZIP_LIST(zlist, bundle_zip) {
        SUMMA_TEST_ASSERT(zlist.count >= 6u);
        bool has_proj = false, has_scene = false, has_main = false, has_sprite = false, has_sfx = false,
             has_tex = false;
        for (size_t i = 0; i < zlist.count; ++i) {
            if (strcmp(zlist.items[i].name, "project.dron") == 0)
                has_proj = true;
            else if (strcmp(zlist.items[i].name, "scene.dron") == 0)
                has_scene = true;
            else if (strcmp(zlist.items[i].name, "main.scm") == 0)
                has_main = true;
            else if (strcmp(zlist.items[i].name, "assets/pixelart.sprite.dron") == 0)
                has_sprite = true;
            else if (strcmp(zlist.items[i].name, "assets/sfx.sfx.dron") == 0)
                has_sfx = true;
            else if (strcmp(zlist.items[i].name, "assets/texture.tex.dron") == 0)
                has_tex = true;
        }
        SUMMA_TEST_ASSERT(has_proj && has_scene && has_main && has_sprite && has_sfx && has_tex);
    }

    SUMMA_TEST_ASSERT(km_zip_extract_to_dir(bundle_zip, extract_dir));

    SCOPED_CART(boot, 800u, 600u) {
        SUMMA_TEST_ASSERT(boot != nullptr && boot->eng_ok && boot->cart != nullptr);
        char main_path[512];
        snprintf(main_path, sizeof(main_path), "%s/main.scm", extract_dir);
        char err[256] = {0};
        SUMMA_TEST_ASSERT(km_cartridge_load_file(boot->cart, main_path, err, sizeof(err)));
        for (int f = 0; f < 5; ++f) {
            SUMMA_TEST_ASSERT(km_cartridge_step(boot->cart, 1.0f / 60.0f, f == 4, err, sizeof(err)));
        }
        SUMMA_TEST_ASSERT(boot->eng.draw.count >= 3u);
        SUMMA_TEST_ASSERT(boot->eng.fb.pixels != nullptr);
    }

    rm_tree_test_dir(proj_dir);
    rm_tree_test_dir(export_dir);
    rm_tree_test_dir(extract_dir);
    remove(bundle_zip);
}

typedef char* ScopedCstr;

static void free_cstr(ScopedCstr s) {
    free(s);
}

#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), free_cstr)

typedef StudioSceneState* ScopedScenePtr;

static ScopedScenePtr make_scoped_scene(void) {
    return calloc(1u, sizeof(StudioSceneState));
}

static void free_scoped_scene(ScopedScenePtr st) {
    free(st);
}

#define SCOPED_SCENE(var) SUMMA_TEST_SCOPED_VALUE(ScopedScenePtr, var, make_scoped_scene(), free_scoped_scene)

void test_studio_scene_surgical_script_sync(void) {
    /* 1 & 2 & 5: Starter script surgical patching, custom user code, undo group, add/delete, Cartridge boot */
    SCOPED_STUDIO(app, 0u, nullptr) {
        SUMMA_TEST_ASSERT(app != nullptr);
        StudioSceneState* sc  = app->workspaces[STUDIO_WS_SCENE].kernel.state;
        BredKernelState*  bks = app->workspaces[STUDIO_WS_BRED].kernel.state;
        BredEditor*       ed  = bred_kernel_editor(bks);
        SUMMA_TEST_ASSERT(sc != nullptr && ed != nullptr);

        size_t idx = bred_editor_find_or_create_buffer(ed, "main.scm");
        SUMMA_TEST_ASSERT(idx != BRED_INVALID_IDX);
        BredBuffer* buf = &ed->buffers[idx];

        /* Insert custom user helper right before (define (km-init) */
        size_t init_line = 0u;
        bool   found_fn  = false;
        for (size_t l = 0u; l < buf->line_count; ++l) {
            if (buf->lines[l].text && strstr(buf->lines[l].text, "(define (km-init)") != nullptr) {
                init_line = l;
                found_fn  = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(found_fn);
        static const char CUSTOM_USER_SNIPPET[] = "; custom user logic\n(define (my-custom-bonus x) (+ x 99))\n\n";
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(
            buf, init_line, 0u, init_line, 0u, CUSTOM_USER_SNIPPET, strlen(CUSTOM_USER_SNIPPET), true));

        char resp[4096];
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":101,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/scene_set_transform\","
                 "\"arguments\":{\"entity\":\"Coin\",\"x\":480,\"y\":180,\"sx\":40,\"sy\":40,\"sz\":1}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"ok\\\":true") != nullptr);

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":102,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/sync_scene_to_bred\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"synced\\\":true") != nullptr);

        SCOPED_CSTR(after_coin, studio_app_copy_live_script(app)) {
            SUMMA_TEST_ASSERT(after_coin != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "(define coin-x 480.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "(define coin-y 180.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "(define coin-r 20.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "(define (my-custom-bonus x) (+ x 99))") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "(define floor-x 400.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "(define player-x 140.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_coin, "400.00") == nullptr);
        }

        /* Cursor jumped cleanly to the modified @scene:entity Coin block */
        SUMMA_TEST_ASSERT(buf->cursor_line > 5u);

        /* Second sync without moves is a clean no-op */
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":103,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/sync_scene_to_bred\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "already up to date") != nullptr);

        /* Patched script compiles & runs cleanly in Komodo cartridge */
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":104,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/play\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"ok\\\":true") != nullptr);
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":105,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/step\",\"arguments\":{\"frames\":3,\"rasterize\":true}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(sc->playing && sc->runtime_err[0] == '\0');
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":106,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/pause\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));

        /* Atomic single Bred undo restores all 3 synced Coin changes at once */
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SCOPED_CSTR(after_undo, studio_app_copy_live_script(app)) {
            SUMMA_TEST_ASSERT(after_undo != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_undo, "(define coin-x 560.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_undo, "(define coin-y 268.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_undo, "(define coin-r 14.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(after_undo, "(define (my-custom-bonus x) (+ x 99))") != nullptr);
        }

        /* Restore Coin back & sync baseline, then test adding & deleting a new entity */
        studio_scene_record_sync_baseline(sc);
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":107,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/scene_add_entity\","
                 "\"arguments\":{\"name\":\"Crate\",\"kind\":\"box\",\"x\":320,\"y\":360,\"sx\":90,\"sy\":20,\"r\":"
                 "200,\"g\":130,\"b\":60}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"ok\\\":true") != nullptr);
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":108,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/sync_scene_to_bred\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"synced\\\":true") != nullptr);

        SCOPED_CSTR(with_crate, studio_app_copy_live_script(app)) {
            SUMMA_TEST_ASSERT(with_crate != nullptr);
            SUMMA_TEST_ASSERT(strstr(with_crate, "; @scene:entity Crate box") != nullptr);
            SUMMA_TEST_ASSERT(strstr(with_crate, "(define crate-x 320.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(with_crate, "(land-on crate-x crate-y crate-w crate-h)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(with_crate, "(draw-box crate-x crate-y crate-w crate-h") != nullptr);
            SUMMA_TEST_ASSERT(strstr(with_crate, "(define (my-custom-bonus x) (+ x 99))") != nullptr);
        }

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":109,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/play\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"ok\\\":true") != nullptr);
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":110,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/pause\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));

        /* Delete Crate and re-sync: only Crate spans are removed, user code stays intact */
        for (size_t i = 0u; i < sc->entity_count; ++i) {
            if (strcmp(sc->entities[i].name, "Crate") == 0)
                sc->entities[i].active = false;
        }
        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":111,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/sync_scene_to_bred\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"synced\\\":true") != nullptr);

        SCOPED_CSTR(without_crate, studio_app_copy_live_script(app)) {
            SUMMA_TEST_ASSERT(without_crate != nullptr);
            SUMMA_TEST_ASSERT(strstr(without_crate, "crate-x") == nullptr);
            SUMMA_TEST_ASSERT(strstr(without_crate, "@scene:entity Crate") == nullptr);
            SUMMA_TEST_ASSERT(strstr(without_crate, "(define (my-custom-bonus x) (+ x 99))") != nullptr);
        }

        call_mcp(app,
                 "{\"jsonrpc\":\"2.0\",\"id\":112,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"studio/play\",\"arguments\":{}}}",
                 resp,
                 sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "\\\"ok\\\":true") != nullptr);
    }

    /* 3: Tier 2 unannotated script — top-level (define ball-x ...) + (km-init) (set! ...) */
    SCOPED_SCENE(st) {
        SUMMA_TEST_ASSERT(st != nullptr);
        studio_scene_add_entity(
            st, "Ball", "sphere", 120.0f, 140.0f, 0.0f, 32.0f, 32.0f, 1.0f, 255, 200, 40, 255, false, "");
        studio_scene_record_sync_baseline(st);
        st->entities[0].x = 350.0f;
        st->entities[0].y = 260.0f;

        static const char USER_SCRIPT[] = "(define ball-x 120.0)\n"
                                          "(define ball-y 140.0)\n"
                                          "(define (km-init)\n"
                                          "  (set! ball-x 120.0)\n"
                                          "  (set! ball-y 140.0))\n"
                                          "(define (km-update dt)\n"
                                          "  (set! ball-x (+ ball-x (* 50.0 dt))))\n"
                                          "(define (km-draw)\n"
                                          "  (km/clear 0 0 0 255)\n"
                                          "  (km/circle ball-x ball-y 16.0 255 200 40 255))\n";

        SCOPED_CSTR(patched, studio_scene_patch_script(st, USER_SCRIPT, "UserGame", nullptr)) {
            SUMMA_TEST_ASSERT(patched != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(define ball-x 350.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(define ball-y 260.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(set! ball-x 350.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(set! ball-y 260.0)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(set! ball-x (+ ball-x (* 50.0 dt)))") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(km/circle ball-x ball-y 16.0 255 200 40 255)") != nullptr);
        }
    }

    /* 4: Tier 3 inline raw literals matched against synced_snapshot baseline */
    SCOPED_SCENE(st) {
        SUMMA_TEST_ASSERT(st != nullptr);
        studio_scene_add_entity(
            st, "Orb", "sphere", 120.0f, 140.0f, 0.0f, 32.0f, 32.0f, 1.0f, 255, 200, 40, 255, false, "");
        studio_scene_add_entity(
            st, "Wall", "box", 500.0f, 300.0f, 0.0f, 40.0f, 80.0f, 1.0f, 200, 200, 200, 255, false, "");
        studio_scene_record_sync_baseline(st);
        st->entities[0].x = 310.0f;
        st->entities[0].y = 220.0f;
        st->entities[1].x = 580.0f;
        st->entities[1].y = 340.0f;

        static const char INLINE_SCRIPT[] = "; custom inline art\n"
                                            "(define (km-draw)\n"
                                            "  (km/clear 0 0 0 255)\n"
                                            "  (km/rect 480.0 260.0 40.0 80.0 200 200 200 255)\n"
                                            "  (km/circle 120.0 140.0 16.0 255 200 40 255))\n";

        SCOPED_CSTR(patched, studio_scene_patch_script(st, INLINE_SCRIPT, "InlineGame", nullptr)) {
            SUMMA_TEST_ASSERT(patched != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "; custom inline art") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(km/circle 310.0 220.0 16.0 255 200 40 255)") != nullptr);
            SUMMA_TEST_ASSERT(strstr(patched, "(km/rect 560.0 300.0 40.0 80.0 200 200 200 255)") != nullptr);
        }
    }
}

void test_studio_settings_dron_persistence(void) {
    char spath[256];
    snprintf(spath, sizeof(spath), "/tmp/summa_studio_persist_%ld.dron", (long)getpid());
    remove(spath);
    setenv("SUMMA_STUDIO_SETTINGS_PATH", spath, 1);
    unsetenv("SUMMA_STUDIO_NO_SETTINGS");

    SCOPED_STUDIO(app1, 0u, nullptr) {
        SUMMA_TEST_ASSERT(app1 != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("engine", app1->dock.current_layout);

        /* Customize layout: dock Hierarchy on root left, dock Modeler at bottom edge, adjust root ratio, flip prefs */
        int hg_leaf = -1;
        SUMMA_TEST_ASSERT(studio_dock_find_ws_location(&app1->dock, STUDIO_WS_HIERARCHY, &hg_leaf, nullptr));
        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app1->dock, hg_leaf, 0u, -1, STUDIO_DROP_ROOT_LEFT, 0u));
        SUMMA_TEST_ASSERT(studio_dock_dock_workspace(&app1->dock, STUDIO_WS_MODELER, -1, STUDIO_DROP_ROOT_BOTTOM, 0u));
        SUMMA_TEST_ASSERT(studio_dock_focus_workspace(&app1->dock, STUDIO_WS_TERMINAL) >= 0);

        app1->dock.nodes[app1->dock.root_node].ratio = 0.68f;
        app1->dock.layout_dirty                      = true;
        app1->show_perf_hud                          = true;
        StudioSceneState* sc1                        = app1->workspaces[STUDIO_WS_SCENE].kernel.state;
        sc1->snap_grid                               = true;
        app1->settings_dirty                         = true;

        studio_app_step(app1, 1.0f / 60.0f, false);
        SUMMA_TEST_ASSERT(!app1->settings_dirty);
    }

    FILE* f = fopen(spath, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        char   fbuf[8192];
        size_t n = fread(fbuf, 1u, sizeof(fbuf) - 1u, f);
        fbuf[n]  = '\0';
        fclose(f);
        SUMMA_TEST_ASSERT(strstr(fbuf, "^StudioSettings") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fbuf, "^DockSplit") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fbuf, "^DockLeaf") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fbuf, ":show-perf-hud #t") != nullptr);
        SUMMA_TEST_ASSERT(strstr(fbuf, ":snap-grid #t") != nullptr);
    }

    /* Second fresh Studio session must restore the exact saved custom dock tree and prefs */
    SCOPED_STUDIO(app2, 0u, nullptr) {
        SUMMA_TEST_ASSERT(app2 != nullptr);
        SUMMA_TEST_ASSERT(app2->show_perf_hud);
        StudioSceneState* sc2 = app2->workspaces[STUDIO_WS_SCENE].kernel.state;
        SUMMA_TEST_ASSERT(sc2 != nullptr && sc2->snap_grid);
        SUMMA_TEST_ASSERT(app2->dock.nodes[app2->dock.root_node].ratio > 0.65f);
        SUMMA_TEST_ASSERT(studio_dock_is_ws_open(&app2->dock, STUDIO_WS_MODELER));
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app2->dock, app2->dock.focused_leaf) == STUDIO_WS_TERMINAL);

        /* Resilience: malformed DRON must not corrupt active dock tree */
        StudioUserSettings tmp_s = app2->settings;
        StudioDockTree     bak   = app2->dock;
        SUMMA_TEST_ASSERT(
            !studio_settings_deserialize_dron("^StudioSettings {invalid!", &tmp_s, &app2->dock, nullptr, 0u));
        SUMMA_TEST_ASSERT(app2->dock.root_node == bak.root_node);
    }

    remove(spath);
    reset_test_settings();
}

void test_studio_hierarchy_scene_graph_and_asset_dnd(void) {
    reset_test_settings();
    SCOPED_STUDIO(app, 0u, "engine") {
        SUMMA_TEST_ASSERT(app != nullptr);
        StudioSceneState*     sc = app->workspaces[STUDIO_WS_SCENE].kernel.state;
        StudioHierarchyState* hg = app->workspaces[STUDIO_WS_HIERARCHY].kernel.state;
        StudioBrowserState*   br = app->workspaces[STUDIO_WS_ASSETS].kernel.state;
        SUMMA_TEST_ASSERT(sc != nullptr && hg != nullptr && br != nullptr);

        studio_app_step(app, 1.0f / 60.0f, false);
        SUMMA_TEST_ASSERT(hg->row_count >= 5u);
        SUMMA_TEST_ASSERT(br->item_count >= 8u);
        SUMMA_TEST_ASSERT(sc->last_stage_rect.w > 10.0f);

        /* Reparent Coin under PlatformB + cycle check */
        int32_t  pb_idx   = 2;
        int32_t  coin_idx = 4;
        uint32_t pb_id    = sc->entities[pb_idx].id;
        uint32_t coin_id  = sc->entities[coin_idx].id;
        SUMMA_TEST_ASSERT(studio_scene_reparent_entity(sc, coin_id, pb_id));
        SUMMA_TEST_ASSERT(sc->entities[coin_idx].parent_id == pb_id);
        SUMMA_TEST_ASSERT(!studio_scene_reparent_entity(sc, pb_id, coin_id)); /* Cycle blocked! */

        /* Parent drag translates child subtree together */
        float pb_x0   = sc->entities[pb_idx].x;
        float coin_x0 = sc->entities[coin_idx].x;
        studio_scene_translate_subtree(sc, (size_t)pb_idx, 35.0f, -15.0f);
        SUMMA_TEST_ASSERT(sc->entities[pb_idx].x == pb_x0 + 35.0f);
        SUMMA_TEST_ASSERT(sc->entities[coin_idx].x == coin_x0 + 35.0f);

        /* Scene DRON round-trip preserves parent_id and expanded */
        sc->entities[pb_idx].expanded = false;
        char*  dron_txt               = nullptr;
        size_t dron_len               = 0u;
        SUMMA_TEST_ASSERT(app->workspaces[STUDIO_WS_SCENE].kernel.vt->serialize_dron(sc, &dron_txt, &dron_len));
        SCOPED_CSTR(owned_dron, dron_txt) {
            SUMMA_TEST_ASSERT(strstr(owned_dron, ":parent-id") != nullptr);
            SUMMA_TEST_ASSERT(strstr(owned_dron, ":expanded") != nullptr);
            SUMMA_TEST_ASSERT(
                app->workspaces[STUDIO_WS_SCENE].kernel.vt->deserialize_dron(sc, owned_dron, nullptr, 0u));
            int32_t new_pb_i   = studio_scene_find_index_by_id(sc, pb_id);
            int32_t new_coin_i = studio_scene_find_index_by_id(sc, coin_id);
            SUMMA_TEST_ASSERT(new_pb_i >= 0 && new_coin_i >= 0);
            SUMMA_TEST_ASSERT(!sc->entities[new_pb_i].expanded);
            SUMMA_TEST_ASSERT(sc->entities[new_coin_i].parent_id == pb_id);
        }

        /* Drag asset from Assets Browser onto empty point on Scene Stage -> spawns bound entity */
        size_t          before_cnt = sc->entity_count;
        StudioAssetItem mesh_item  = {
            .kind    = "mesh",
            .name    = "hero.mesh.dron",
            .path    = "",
            .ws_id   = STUDIO_WS_MODELER,
            .version = 1u,
            .on_disk = false,
        };
        float drop_sx = sc->last_stage_rect.x + sc->last_stage_rect.w * 0.25f;
        float drop_sy = sc->last_stage_rect.y + sc->last_stage_rect.h * 0.25f;
        SUMMA_TEST_ASSERT(studio_app_drop_asset_at(app, &mesh_item, drop_sx, drop_sy));
        SUMMA_TEST_ASSERT(sc->entity_count == before_cnt + 1u);
        SUMMA_TEST_ASSERT_EQ_STR("mesh", sc->entities[sc->entity_count - 1u].kind);
        SUMMA_TEST_ASSERT_EQ_STR("hero.mesh.dron", sc->entities[sc->entity_count - 1u].asset_ref);

        /* Drag asset onto rendered Hierarchy row -> binds onto that entity */
        sc->entities[studio_scene_find_index_by_id(sc, pb_id)].expanded = true;
        studio_app_step(app, 1.0f / 60.0f, false);
        SUMMA_TEST_ASSERT(hg->row_count > 0u);
        StudioAssetItem tex_item = {
            .kind    = "texture",
            .name    = "stone.tex.dron",
            .path    = "",
            .ws_id   = STUDIO_WS_TEXTURE,
            .version = 2u,
            .on_disk = false,
        };
        size_t tgt_ei = hg->rows[0].entity_idx;
        float  hmx    = hg->rows[0].row_rect.x + hg->rows[0].row_rect.w * 0.5f;
        float  hmy    = hg->rows[0].row_rect.y + hg->rows[0].row_rect.h * 0.5f;
        SUMMA_TEST_ASSERT(studio_app_drop_asset_at(app, &tex_item, hmx, hmy));
        SUMMA_TEST_ASSERT_EQ_STR("stone.tex.dron", sc->entities[tgt_ei].asset_ref);

        /* Deleting a parent re-parents its children cleanly */
        int32_t pb_cur = studio_scene_find_index_by_id(sc, pb_id);
        SUMMA_TEST_ASSERT(pb_cur >= 0);
        sc->selected_idx = pb_cur;
        studio_scene_delete_selected(sc);
        int32_t coin_after = studio_scene_find_index_by_id(sc, coin_id);
        SUMMA_TEST_ASSERT(coin_after >= 0 && sc->entities[coin_after].parent_id == 0u);

        /* Verify new MCP tools */
        char resp[8192];
        call_mcp(
            app,
            "{\"jsonrpc\":\"2.0\",\"id\":201,\"method\":\"tools/call\",\"params\":{\"name\":\"studio/get_dock_tree\","
            "\"arguments\":{}}}",
            resp,
            sizeof(resp));
        SUMMA_TEST_ASSERT(strstr(resp, "hierarchy") != nullptr && strstr(resp, "assets") != nullptr);
    }
    reset_test_settings();
}

int main(int argc, char** argv) {
    reset_test_settings();
    summa_test_begin("studio", argc, argv);
    SUMMA_TEST_RUN(test_studio_quad_parallel_threading);
    SUMMA_TEST_RUN(test_studio_dock_tab_drag_drop_and_close);
    SUMMA_TEST_RUN(test_studio_scene_play_live_cartridge_and_stop_restore);
    SUMMA_TEST_RUN(test_studio_asset_bus_hot_reload);
    SUMMA_TEST_RUN(test_studio_embedded_terminal);
    SUMMA_TEST_RUN(test_studio_ai_agent_mcp_build_export_and_boot);
    SUMMA_TEST_RUN(test_studio_scene_surgical_script_sync);
    SUMMA_TEST_RUN(test_studio_settings_dron_persistence);
    SUMMA_TEST_RUN(test_studio_hierarchy_scene_graph_and_asset_dnd);
    int rc = summa_test_end();
    remove(test_settings_file());
    return rc;
}
