#ifndef STUDIO_STUDIO_BROWSER_H
#define STUDIO_STUDIO_BROWSER_H

/*
 * studio/studio_browser.h — Studio Assets Browser (project directory scan + live AssetBus
 * registry + category filtering + double-click open + cross-pane Asset Drag-and-Drop).
 */

#include <komodo/km_kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <studio/studio_assets.h>
#include <studio/studio_project.h>
#include <studio/studio_scene.h>

enum {
    STUDIO_BROWSER_MAX_ITEMS = 128,
};

typedef struct {
    char     kind[32];
    char     name[128];
    char     path[512];
    int      ws_id;
    uint64_t version;
    bool     on_disk;
} StudioAssetItem;

typedef struct StudioBrowserState {
    StudioProject*    project;
    StudioAssetBus*   asset_bus;
    StudioSceneState* scene;

    StudioAssetItem items[STUDIO_BROWSER_MAX_ITEMS];
    size_t          item_count;
    int             filter_idx; /* 0=All..7=Physics */
    int32_t         selected_idx;
    float           scroll_y;
    uint64_t        last_bus_total;
    bool            needs_rescan;

    bool            drag_pending;
    bool            drag_started_out;
    int32_t         drag_item_idx;
    float           drag_start_x;
    float           drag_start_y;
    StudioAssetItem drag_item;

    int  focus_ws_request;
    char open_file_req_kind[32];
    char open_file_req_path[512];
    bool has_open_file_req;
} StudioBrowserState;

const KmAppKernelVTable* studio_browser_kernel_vtable(void);
void studio_browser_bind(StudioBrowserState* b, StudioProject* project, StudioAssetBus* bus, StudioSceneState* scene);
void studio_browser_rescan(StudioBrowserState* b);

#endif /* STUDIO_STUDIO_BROWSER_H */
