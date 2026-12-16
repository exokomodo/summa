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
#include <unistd.h>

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
    SCOPED_STUDIO(app, 0u, nullptr) {
        SUMMA_TEST_ASSERT(app != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("starter", app->dock.current_layout);

        /* Clean uncluttered starter layout: 2 leaves (Scene | Bred), 1 tab each, no hidden tabs */
        int leaves[STUDIO_DOCK_MAX_NODES];
        int n = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);
        SUMMA_TEST_ASSERT(n == 2);
        SUMMA_TEST_ASSERT(app->dock.nodes[leaves[0]].tab_count == 1u);
        SUMMA_TEST_ASSERT(app->dock.nodes[leaves[1]].tab_count == 1u);
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app->dock, leaves[0]) == STUDIO_WS_SCENE);
        SUMMA_TEST_ASSERT(studio_dock_leaf_active_ws(&app->dock, leaves[1]) == STUDIO_WS_BRED);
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

        /* Open Terminal as a 2nd tab in right pane, reorder tabs, then edge-split BOTTOM */
        int right_leaf         = leaves[1];
        app->dock.focused_leaf = right_leaf;
        int term_leaf          = studio_dock_focus_workspace(&app->dock, STUDIO_WS_TERMINAL);
        SUMMA_TEST_ASSERT(term_leaf == right_leaf);
        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tab_count == 2u);
        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tabs[0] == STUDIO_WS_BRED);
        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tabs[1] == STUDIO_WS_TERMINAL);

        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app->dock, right_leaf, 1u, right_leaf, STUDIO_DROP_CENTER, 0u));
        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tabs[0] == STUDIO_WS_TERMINAL);
        SUMMA_TEST_ASSERT(app->dock.nodes[right_leaf].tabs[1] == STUDIO_WS_BRED);

        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app->dock, right_leaf, 0u, right_leaf, STUDIO_DROP_BOTTOM, 0u));
        n = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);
        SUMMA_TEST_ASSERT(n == 3);

        /* Drag a tab across panes into Scene leaf header, then close it back */
        int bot_term_leaf = app->dock.focused_leaf;
        int left_scene    = leaves[0];
        SUMMA_TEST_ASSERT(studio_dock_move_tab(&app->dock, bot_term_leaf, 0u, left_scene, STUDIO_DROP_CENTER, 1u));
        n = studio_dock_visible_leaves(&app->dock, leaves, STUDIO_DOCK_MAX_NODES);
        SUMMA_TEST_ASSERT(n == 2); /* bot_term_leaf collapsed automatically! */
        SUMMA_TEST_ASSERT(app->dock.nodes[left_scene].tab_count == 2u);
        SUMMA_TEST_ASSERT(studio_dock_close_tab(&app->dock, left_scene, 1u));
        SUMMA_TEST_ASSERT(app->dock.nodes[left_scene].tab_count == 1u);
    }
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

int main(int argc, char** argv) {
    summa_test_begin("studio", argc, argv);
    SUMMA_TEST_RUN(test_studio_quad_parallel_threading);
    SUMMA_TEST_RUN(test_studio_dock_tab_drag_drop_and_close);
    SUMMA_TEST_RUN(test_studio_scene_play_live_cartridge_and_stop_restore);
    SUMMA_TEST_RUN(test_studio_asset_bus_hot_reload);
    SUMMA_TEST_RUN(test_studio_embedded_terminal);
    SUMMA_TEST_RUN(test_studio_ai_agent_mcp_build_export_and_boot);
    return summa_test_end();
}
