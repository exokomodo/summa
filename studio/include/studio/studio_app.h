#ifndef STUDIO_STUDIO_APP_H
#define STUDIO_STUDIO_APP_H

/*
 * studio/studio_app.h — multi-threaded docked Studio host coordinating Komodo Engine,
 * JobSystem + per-pane KmStrands, isolated KmPaneSurfaces, StudioAssetBus, dock tree,
 * live Bred main.scm <-> Scene Play sync, and unified Studio MCP + --gui-mcp bridge.
 */

#include <komodo/km_engine.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <studio/studio_assets.h>
#include <studio/studio_browser.h>
#include <studio/studio_dock.h>
#include <studio/studio_hierarchy.h>
#include <studio/studio_project.h>
#include <studio/studio_scene.h>
#include <studio/studio_settings.h>

typedef struct StudioMcpBridge StudioMcpBridge;

typedef struct {
    StudioWorkspaceId id;
    KmAppKernel       kernel;
    KmPaneSurface     surface;
    bool              active_this_frame;
    uint64_t          frame_runs;
} StudioWorkspace;

typedef struct StudioApp {
    KmEngine         engine;
    KmJobSystem*     jobs;
    bool             threaded;
    KmFontId         ui_font;
    StudioProject    project;
    StudioAssetBus   asset_bus;
    StudioDockTree   dock;
    StudioWorkspace  workspaces[STUDIO_WS_COUNT];
    KmMcpServer      mcp;
    bool             mcp_initialized;
    StudioMcpBridge* mcp_bridge;
    char             status_msg[256];
    char             clip_cache[4096];
    double           status_timer;
    bool             status_is_error;
    bool             show_perf_hud;
    bool             suppress_pane_mouse_until_release;
    uint64_t         total_frames;
    double           last_frame_ms;
    bool             tools_menu_open;
    bool             tools_drag_pending;
    int              tools_drag_ws;
    float            tools_drag_x;
    float            tools_drag_y;

    struct {
        bool            active;
        StudioAssetItem item;
        float           cur_x;
        float           cur_y;
    } asset_drag;

    StudioUserSettings settings;
    char               settings_path[1024];
    bool               settings_auto_save;
    bool               settings_dirty;
} StudioApp;

bool studio_app_init(StudioApp*  app,
                     uint32_t    width,
                     uint32_t    height,
                     uint32_t    workers,
                     const char* project_dir_or_null,
                     const char* layout_or_null,
                     char*       err_buf,
                     size_t      err_cap);
void studio_app_destroy(StudioApp* app);

void studio_app_step(StudioApp* app, float dt, bool rasterize);
bool studio_app_save_all(StudioApp* app, const char* dir_or_null, char* err_buf, size_t err_cap);
bool studio_app_open_file(StudioApp* app, const char* kind_or_null, const char* path, char* err_buf, size_t err_cap);
bool studio_app_save_settings(StudioApp* app, const char* path_or_null, char* err_buf, size_t err_cap);
bool studio_app_load_settings(StudioApp* app, const char* path_or_null, char* err_buf, size_t err_cap);
bool studio_app_drop_asset_at(StudioApp* app, const StudioAssetItem* item, float x, float y);

/* Live Scene <-> Bred script & playback bridge */
char* studio_app_copy_live_script(const StudioApp* app);
bool  studio_app_push_script_to_bred(StudioApp* app, const char* script);
bool  studio_app_sync_scene_to_bred(StudioApp* app, char* out_summary, size_t summary_cap);
bool  studio_app_set_playing(StudioApp* app, bool play);

/* Unified MCP & --gui-mcp thread bridge (implemented in studio_mcp.c) */
void studio_app_init_mcp(StudioApp* app, const char* namespace_filter_or_null);
bool studio_app_mcp_handle_line(StudioApp* app, const char* json_line, char* out_buf, size_t out_cap);
int  studio_app_run_mcp_stdio(StudioApp* app);
bool studio_app_start_gui_mcp_thread(StudioApp* app);
void studio_app_stop_gui_mcp_thread(StudioApp* app);
void studio_app_drain_gui_mcp(StudioApp* app);

#endif /* STUDIO_STUDIO_APP_H */
