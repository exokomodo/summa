#ifndef STUDIO_STUDIO_SETTINGS_H
#define STUDIO_STUDIO_SETTINGS_H

/*
 * studio/studio_settings.h — persistent user preferences & recursive dock layout DRON
 * (~/.config/exokomodo/studio/settings.dron, ^StudioSettings).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <studio/studio_dock.h>

enum {
    STUDIO_SETTINGS_MAX_RECENT = 8,
};

typedef struct {
    uint32_t version;
    uint32_t window_width;
    uint32_t window_height;
    bool     show_perf_hud;
    bool     snap_grid;
    bool     auto_save_layout;
    float    font_size;
    char     theme[32];
    char     recent_projects[STUDIO_SETTINGS_MAX_RECENT][512];
    size_t   recent_project_count;
} StudioUserSettings;

void studio_settings_init_defaults(StudioUserSettings* s);
bool studio_settings_default_path(char* out, size_t cap);
void studio_settings_add_recent_project(StudioUserSettings* s, const char* dir_path);

bool studio_settings_serialize_dron(const StudioUserSettings* s,
                                    const StudioDockTree*     dock,
                                    char**                    out_text,
                                    size_t*                   out_len);
bool studio_settings_deserialize_dron(
    const char* text, StudioUserSettings* out_s, StudioDockTree* out_dock_or_null, char* err_buf, size_t err_cap);

bool studio_settings_save_file(
    const StudioUserSettings* s, const StudioDockTree* dock, const char* path_or_null, char* err_buf, size_t err_cap);
bool studio_settings_load_file(StudioUserSettings* out_s,
                               StudioDockTree*     out_dock_or_null,
                               const char*         path_or_null,
                               char*               err_buf,
                               size_t              err_cap);

#endif /* STUDIO_STUDIO_SETTINGS_H */
