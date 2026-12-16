#ifndef STUDIO_STUDIO_PROJECT_H
#define STUDIO_STUDIO_PROJECT_H

/*
 * studio/studio_project.h — Studio project manifest (^StudioProject, project.dron),
 * scaffolding, and asset registry.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    STUDIO_PROJECT_MAX_ASSETS = 64,
};

typedef struct {
    bool     active;
    char     kind[32];
    char     name[128];
    char     path[256];
    uint64_t version;
} StudioProjectAsset;

typedef struct {
    char               name[128];
    char               root_dir[512];
    char               entry_script[256];
    char               scene_file[256];
    char               default_layout[64];
    StudioProjectAsset assets[STUDIO_PROJECT_MAX_ASSETS];
    size_t             asset_count;
} StudioProject;

bool studio_mkdir_p(const char* path);

void studio_project_init(StudioProject* proj, const char* name, const char* root_dir);
void studio_project_free(StudioProject* proj);

bool studio_project_register_asset(
    StudioProject* proj, const char* kind, const char* name, const char* rel_path, uint64_t version);

bool studio_project_scaffold_dir(StudioProject* proj, const char* dir_path, char* err_buf, size_t err_cap);

bool studio_project_serialize_dron(const StudioProject* proj, char** out_text, size_t* out_len);
bool studio_project_deserialize_dron(StudioProject* proj, const char* text, char* err_buf, size_t err_cap);

bool studio_project_save(const StudioProject* proj, const char* path_or_null, char* err_buf, size_t err_cap);
bool studio_project_load(StudioProject* proj, const char* dir_or_file_path, char* err_buf, size_t err_cap);

#endif /* STUDIO_STUDIO_PROJECT_H */
