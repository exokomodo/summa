#ifndef STUDIO_STUDIO_SCENE_H
#define STUDIO_STUDIO_SCENE_H

/*
 * studio/studio_scene.h — Studio Scene workspace kernel (KM_KERNEL_THREAD_MAIN_ONLY):
 * entity hierarchy & transforms, embedded Spitball physics preview, live Komodo Scheme
 * cartridge REPL evaluation, and cross-pane asset hot-reload observer (^StudioScene).
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/spitball/spitball.h>

enum {
    STUDIO_SCENE_MAX_ENTITIES = 128,
};

typedef struct {
    bool                active;
    uint32_t            id;
    char                name[64];
    char                kind[24];
    float               x, y, z;
    float               rx, ry, rz;
    float               sx, sy, sz;
    uint8_t             r, g, b, a;
    char                asset_ref[128];
    bool                dynamic_body;
    SummaSpitballBodyId phys_body;
    bool                has_phys_body;
} StudioSceneEntity;

typedef struct StudioSceneState {
    StudioSceneEntity entities[STUDIO_SCENE_MAX_ENTITIES];
    size_t            entity_count;
    uint32_t          next_id;

    bool     playing;
    uint64_t step_count;
    float    sim_time;
    float    gravity_y;
    float    cam_yaw;
    float    cam_pitch;
    float    cam_zoom;
    bool     orbit_drag;
    float    last_mx;
    float    last_my;

    SummaSpitballWorld* phys_world;
    KmEngine            sim_eng;
    KmCartridge*        cart;

    char eval_expr[256];
    char eval_output[2048];
    char eval_error[512];

    uint64_t hot_mesh_ver;
    uint64_t hot_tex_ver;
    uint64_t hot_sprite_ver;
    uint64_t hot_sfx_ver;
    uint64_t hot_daw_ver;
    uint64_t hot_circuit_ver;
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

bool studio_scene_eval_scheme(
    StudioSceneState* st, const char* expr, char* out_buf, size_t out_cap, char* err_buf, size_t err_cap);

void studio_scene_rebuild_physics(StudioSceneState* st);
void studio_scene_step_sim(StudioSceneState* st, float dt);

#endif /* STUDIO_STUDIO_SCENE_H */
