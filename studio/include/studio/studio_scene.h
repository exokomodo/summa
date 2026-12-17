#ifndef STUDIO_STUDIO_SCENE_H
#define STUDIO_STUDIO_SCENE_H

/*
 * studio/studio_scene.h — Studio Scene Stage Editor & Live Komodo Cartridge Runner
 * (KM_KERNEL_THREAD_MAIN_ONLY): 2D 800x600 visual stage editor with direct click/drag
 * manipulation, entity snapshot save/restore on Play/Stop, live Bred main.scm execution,
 * embedded Scheme REPL, and cross-pane StudioAssetBus hot-reload observer (^StudioScene).
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    STUDIO_SCENE_MAX_ENTITIES = 128,
    STUDIO_STAGE_W            = 800,
    STUDIO_STAGE_H            = 600,
};

typedef struct {
    bool     active;
    uint32_t id;
    uint32_t parent_id; /* 0 = scene root */
    bool     expanded;  /* true when children shown in Scene Graph */
    char     name[64];
    char     kind[24]; /* "box" | "sphere" | "sprite" | "mesh" | "empty" */
    float    x, y, z;  /* Stage center X (0..800), Y (0..600) */
    float    rx, ry, rz;
    float    sx, sy, sz; /* Width, Height in stage pixels */
    uint8_t  r, g, b, a;
    char     asset_ref[128];
    bool     dynamic_body;
} StudioSceneEntity;

typedef struct StudioSceneState {
    StudioSceneEntity entities[STUDIO_SCENE_MAX_ENTITIES];
    size_t            entity_count;
    uint32_t          next_id;

    StudioSceneEntity edit_snapshot[STUDIO_SCENE_MAX_ENTITIES];
    size_t            edit_snapshot_count;
    bool              has_edit_snapshot;

    StudioSceneEntity synced_snapshot[STUDIO_SCENE_MAX_ENTITIES];
    size_t            synced_snapshot_count;
    bool              has_synced_snapshot;

    bool     playing;
    bool     has_play_frame;
    bool     play_toggle_requested;
    bool     step_once_requested;
    bool     sync_to_bred_requested;
    bool     open_inspector_requested;
    bool     snap_grid;
    uint64_t step_count;
    float    sim_time;
    float    gravity_y;

    bool   drag_entity;
    float  drag_off_x;
    float  drag_off_y;
    KmRect last_stage_rect;

    KmEngine     sim_eng;
    KmCartridge* cart;
    KmTextureId  play_fb_tex;
    char         runtime_err[256];

    char eval_expr[256];
    char eval_output[2048];
    char eval_error[512];

    uint64_t hot_mesh_ver;
    uint64_t hot_tex_ver;
    uint64_t hot_sprite_ver;
    uint64_t hot_sfx_ver;
    uint64_t hot_daw_ver;
    char     hot_last_event[128];

    uint8_t*    tex_preview_rgba;
    uint32_t    tex_preview_w;
    uint32_t    tex_preview_h;
    bool        tex_preview_dirty;
    KmTextureId tex_preview_id;

    int32_t selected_idx;
    float   scroll_y;
    char    file_path[512];
} StudioSceneState;

const KmAppKernelVTable* studio_scene_kernel_vtable(void);
const char*              studio_scene_starter_script(void);

int32_t studio_scene_add_entity(StudioSceneState* st,
                                const char*       name,
                                const char*       kind,
                                float             x,
                                float             y,
                                float             z,
                                float             sx,
                                float             sy,
                                float             sz,
                                uint8_t           r,
                                uint8_t           g,
                                uint8_t           b,
                                uint8_t           a,
                                bool              dynamic_body,
                                const char*       asset_ref);

bool studio_scene_set_transform(
    StudioSceneState* st, const char* name_or_id, float x, float y, float z, float sx, float sy, float sz);

int32_t studio_scene_find_index_by_id(const StudioSceneState* st, uint32_t id);
bool    studio_scene_is_ancestor(const StudioSceneState* st, uint32_t ancestor_id, uint32_t node_id);
bool    studio_scene_reparent_entity(StudioSceneState* st, uint32_t entity_id, uint32_t new_parent_id);
bool    studio_scene_reorder_entity(StudioSceneState* st, size_t from_idx, size_t to_idx);
void    studio_scene_delete_selected(StudioSceneState* st);
void    studio_scene_duplicate_selected(StudioSceneState* st);
void    studio_scene_translate_subtree(StudioSceneState* st, size_t root_idx, float dx, float dy);
bool    studio_scene_screen_to_stage(const StudioSceneState* st, float sx, float sy, float* out_x, float* out_y);
int32_t studio_scene_hit_test_stage(const StudioSceneState* st, float stg_x, float stg_y);

bool studio_scene_eval_scheme(
    StudioSceneState* st, const char* expr, char* out_buf, size_t out_cap, char* err_buf, size_t err_cap);

char* studio_scene_generate_script(const StudioSceneState* st, const char* app_name);
bool  studio_scene_start_play(StudioSceneState* st, const char* scm_src_or_null);
void  studio_scene_stop_play(StudioSceneState* st);
void  studio_scene_step_sim(StudioSceneState* st, float dt, bool rasterize);

typedef struct StudioScriptEdit {
    size_t start_byte;
    size_t end_byte;
    size_t start_line;
    size_t start_col;
    size_t end_line;
    size_t end_col;
    char*  replacement;
    char   label[96];
} StudioScriptEdit;

typedef struct StudioScriptPatch {
    StudioScriptEdit* edits;
    size_t            edit_count;
    bool              full_rewrite_fallback;
    char*             fallback_script;
    size_t            first_changed_line;
    char              summary[256];
} StudioScriptPatch;

void studio_scene_record_sync_baseline(StudioSceneState* st);
void studio_script_patch_free(StudioScriptPatch* patch);

bool studio_scene_plan_script_patches(const StudioSceneState* st,
                                      const char*             script_src,
                                      const char*             app_name,
                                      StudioScriptPatch*      out_patch);

char* studio_scene_patch_script(const StudioSceneState* st,
                                const char*             script_src,
                                const char*             app_name,
                                StudioScriptPatch*      opt_out_patch);

#endif /* STUDIO_STUDIO_SCENE_H */
