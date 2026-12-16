#define SUMMA_MODELER_IMPLEMENTATION
#include <math.h>
#include <modeler/modeler_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ModelerKernelState {
    SummaModelerMesh mesh;
    SummaModelerMesh evaluated;
    float            cam_yaw;
    float            cam_pitch;
    float            cam_dist;
    float            pan_x;
    float            pan_y;
    int              drag_mode; /* 0=none, 1=orbit/pick, 2=pan */
    float            last_mx;
    float            last_my;
    float            drag_start_x;
    float            drag_start_y;
    bool             drag_moved;
    float            scroll_y;

    KmTextureId vp_tex;
    uint32_t    vp_w;
    uint32_t    vp_h;
    uint8_t*    vp_rgba;

    uint8_t* linked_tex_rgba;
    uint32_t linked_tex_w;
    uint32_t linked_tex_h;

    bool     dirty_eval;
    bool     dirty_publish;
    bool     render_dirty;
    bool     smooth_shading;
    uint64_t asset_version;
    char     file_path[512];
};

static void mod_mark_changed(ModelerKernelState* st) {
    st->dirty_eval    = true;
    st->dirty_publish = true;
    st->render_dirty  = true;
}

static void mod_select_default_face(ModelerKernelState* st) {
    if (st->mesh.face_count > 0u)
        summa_modeler_select_face(&st->mesh, 0u, true);
    mod_mark_changed(st);
}

static void mod_rebuild_eval(ModelerKernelState* st) {
    summa_modeler_mesh_free(&st->evaluated);
    if (st->mesh.modifier_count > 0u) {
        summa_modeler_eval_modifiers(&st->mesh, &st->evaluated);
    } else {
        summa_modeler_mesh_init(&st->evaluated);
        summa_modeler_mesh_copy_geom(&st->evaluated, &st->mesh);
    }
    st->dirty_eval   = false;
    st->render_dirty = true;
}

static bool mod_mirror_enabled(const SummaModelerMesh* m) {
    if (!m)
        return false;
    for (size_t i = 0; i < m->modifier_count; ++i) {
        if (m->modifiers[i].kind == SUMMA_MODELER_MOD_MIRROR && m->modifiers[i].enabled)
            return true;
    }
    return false;
}

static void mod_toggle_mirror(SummaModelerMesh* m) {
    if (!m)
        return;
    for (size_t i = 0; i < m->modifier_count; ++i) {
        if (m->modifiers[i].kind == SUMMA_MODELER_MOD_MIRROR) {
            m->modifiers[i].enabled = !m->modifiers[i].enabled;
            return;
        }
    }
    summa_modeler_add_modifier(m, SUMMA_MODELER_MOD_MIRROR, 0, 1, 0.0f);
}

static float mod_pick_edge(float ax, float ay, float bx, float by, float cx, float cy) {
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

static int32_t mod_pick_face(const SummaModelerMesh* m,
                             float                   cam_yaw,
                             float                   cam_pitch,
                             float                   cam_dist,
                             float                   pan_x,
                             float                   pan_y,
                             uint32_t                w,
                             uint32_t                h,
                             float                   px,
                             float                   py) {
    if (!m || m->face_count == 0u || w == 0u || h == 0u)
        return -1;
    float   cy = cosf(cam_yaw), sy = sinf(cam_yaw), cp = cosf(cam_pitch), sp = sinf(cam_pitch);
    float   dist = cam_dist > 0.6f ? cam_dist : 0.6f;
    float   f    = (float)(w < h ? w : h) * 0.92f;
    float   hw = (float)w * 0.5f, hh = (float)h * 0.5f;
    float   best_z    = 1e9f;
    int32_t best_face = -1;

    for (uint32_t fi = 0; fi < m->face_count; ++fi) {
        const SummaModelerFace* fa = &m->faces[fi];
        if (fa->vert_count < 3u)
            continue;
        uint32_t off = fa->vert_offset;
        for (uint32_t k = 1u; k + 1u < fa->vert_count; ++k) {
            uint32_t idxs[3] = {m->corners[off], m->corners[off + k], m->corners[off + k + 1u]};
            float    sx[3], sy2[3], zc[3];
            for (int t = 0; t < 3; ++t) {
                SummaModelerVec3 p  = m->verts[idxs[t]].pos;
                float            rx = p.x * cy - p.z * sy;
                float            rz = p.x * sy + p.z * cy;
                float            ry = p.y * cp - rz * sp;
                zc[t]               = p.y * sp + rz * cp + dist;
                if (zc[t] < 0.15f)
                    zc[t] = 0.15f;
                sx[t]  = hw + ((rx + pan_x) / zc[t]) * f;
                sy2[t] = hh - ((ry + pan_y) / zc[t]) * f;
            }
            float area = mod_pick_edge(sx[0], sy2[0], sx[1], sy2[1], sx[2], sy2[2]);
            if (fabsf(area) < 0.25f)
                continue;
            float inv = 1.0f / area;
            float w0  = mod_pick_edge(sx[1], sy2[1], sx[2], sy2[2], px, py) * inv;
            float w1  = mod_pick_edge(sx[2], sy2[2], sx[0], sy2[0], px, py) * inv;
            float w2  = mod_pick_edge(sx[0], sy2[0], sx[1], sy2[1], px, py) * inv;
            if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
                float z = w0 * zc[0] + w1 * zc[1] + w2 * zc[2];
                if (z < best_z) {
                    best_z    = z;
                    best_face = (int32_t)fi;
                }
            }
        }
    }
    return best_face;
}

static void* mod_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    ModelerKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    if (!summa_modeler_mesh_init(&st->mesh) || !summa_modeler_mesh_init(&st->evaluated)) {
        summa_modeler_mesh_free(&st->mesh);
        summa_modeler_mesh_free(&st->evaluated);
        free(st);
        return nullptr;
    }
    summa_modeler_make_cube(&st->mesh, 1.2f, 0u);
    summa_modeler_select_face(&st->mesh, 4u, true);
    summa_modeler_extrude_selected_faces(&st->mesh, 0.45f);
    summa_modeler_inset_selected_faces(&st->mesh, 0.25f);
    summa_modeler_unwrap_uv(&st->mesh, SUMMA_MODELER_UV_BOX);
    st->cam_yaw   = 0.6f;
    st->cam_pitch = 0.45f;
    st->cam_dist  = 3.2f;
    st->vp_w      = 320u;
    st->vp_h      = 240u;
    st->vp_rgba   = malloc((size_t)st->vp_w * st->vp_h * 4u);
    snprintf(st->file_path, sizeof(st->file_path), "untitled.mesh.dron");
    mod_rebuild_eval(st);
    st->dirty_publish = true;
    return st;
}

static void mod_destroy(void* ptr) {
    ModelerKernelState* st = ptr;
    if (!st)
        return;
    summa_modeler_mesh_free(&st->mesh);
    summa_modeler_mesh_free(&st->evaluated);
    free(st->vp_rgba);
    free(st->linked_tex_rgba);
    free(st);
}

SummaModelerMesh* modeler_kernel_mesh(ModelerKernelState* st) {
    return st ? &st->mesh : nullptr;
}

SummaSpitballShape modeler_kernel_collision_hull(const ModelerKernelState* st) {
    if (!st)
        return summa_spitball_shape_box((SummaSpitballVec3){0.5f, 0.5f, 0.5f});
    return summa_modeler_build_spitball_hull(&st->evaluated);
}

bool modeler_kernel_export_obj_file(const ModelerKernelState* st, const char* path) {
    if (!st || !path || !*path)
        return false;
    char*  txt = nullptr;
    size_t len = 0u;
    if (!summa_modeler_export_obj(&st->evaluated, &txt, &len))
        return false;
    FILE* f  = fopen(path, "wb");
    bool  ok = false;
    if (f) {
        ok = fwrite(txt, 1u, len, f) == len;
        fclose(f);
    }
    summa_modeler_free_ptr(txt);
    return ok;
}

bool modeler_kernel_export_gltf_file(const ModelerKernelState* st, const char* path) {
    if (!st || !path || !*path)
        return false;
    char*  txt = nullptr;
    size_t len = 0u;
    if (!summa_modeler_export_gltf_json(&st->evaluated, true, &txt, &len))
        return false;
    FILE* f  = fopen(path, "wb");
    bool  ok = false;
    if (f) {
        ok = fwrite(txt, 1u, len, f) == len;
        fclose(f);
    }
    summa_modeler_free_ptr(txt);
    return ok;
}

static bool mod_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const ModelerKernelState* st = ptr;
    return st && summa_modeler_to_dron_text(&st->mesh, true, out_text, out_len);
}

static bool mod_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    ModelerKernelState* st = ptr;
    SummaModelerMesh    nm = {0};
    if (!st || !summa_modeler_from_dron_text(text, &nm, err_buf, err_cap))
        return false;
    summa_modeler_mesh_free(&st->mesh);
    st->mesh          = nm;
    st->dirty_eval    = true;
    st->dirty_publish = true;
    st->render_dirty  = true;
    return true;
}

static bool mod_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    ModelerKernelState* st = ptr;
    if (!st || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 32L * 1024L * 1024L) {
        fclose(f);
        snprintf(err_buf, err_cap, "invalid file size");
        return false;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n]  = '\0';
    bool ok = mod_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool mod_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    ModelerKernelState* st     = ptr;
    const char*         target = (path && *path) ? path : st->file_path;
    char*               txt    = nullptr;
    size_t              len    = 0u;
    if (!mod_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        summa_modeler_free_ptr(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    summa_modeler_free_ptr(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void mod_on_asset_event(
    void* ptr, const char* kind, const char* name, uint64_t version, const void* payload, size_t payload_size) {
    (void)name;
    (void)version;
    ModelerKernelState* st = ptr;
    if (!st || !kind || strcmp(kind, "texture") != 0 || !payload || payload_size < 12u)
        return;
    uint32_t hdr[3];
    memcpy(hdr, payload, 12u);
    if (hdr[0] != 0x54585042u || hdr[1] == 0u || hdr[2] == 0u || hdr[1] > 1024u || hdr[2] > 1024u)
        return;
    size_t need = 12u + (size_t)hdr[1] * hdr[2] * 4u;
    if (payload_size < need)
        return;
    uint8_t* copy = malloc((size_t)hdr[1] * hdr[2] * 4u);
    if (!copy)
        return;
    memcpy(copy, (const uint8_t*)payload + 12u, (size_t)hdr[1] * hdr[2] * 4u);
    free(st->linked_tex_rgba);
    st->linked_tex_rgba = copy;
    st->linked_tex_w    = hdr[1];
    st->linked_tex_h    = hdr[2];
    st->mesh.shade_mode = SUMMA_MODELER_SHADE_TEXTURED;
    st->render_dirty    = true;
}

static void mod_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    ModelerKernelState* st = ptr;
    if (!st || !surf)
        return;

    KmRect vp = surf->viewport;
    if (vp.w < 20.0f || vp.h < 20.0f)
        return;
    km_draw_rect(&surf->dl, vp, km_color_rgb(17, 20, 25));
    float left_w = vp.w * 0.34f;
    if (left_w < 216.0f)
        left_w = vp.w * 0.43f;
    if (left_w > 270.0f)
        left_w = 270.0f;
    if (left_w > vp.w * 0.6f)
        left_w = vp.w * 0.6f;
    KmRect ctrl_r = {vp.x + 6.0f, vp.y + 6.0f, left_w - 8.0f, vp.h - 12.0f};
    KmRect view_r = {vp.x + left_w + 2.0f, vp.y + 6.0f, vp.w - left_w - 8.0f, vp.h - 12.0f};
    if (ctrl_r.w < 40.0f || view_r.w < 40.0f)
        return;

    static const char* const SHADE_LABELS[4] = {"Sh: Wire", "Sh: Solid", "Sh: Tex", "Sh: XRay"};
    float                    scroll_h        = ctrl_r.h - 38.0f;
    if (scroll_h < 60.0f)
        scroll_h = 60.0f;

    km_ui_begin_panel(&surf->ui, "3D Modeler", ctrl_r);
    km_ui_row(&surf->ui, 22.0f, 1);
    km_ui_begin_scroll(&surf->ui, "mod_ops", scroll_h, &st->scroll_y);

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "p_cube", "Cube")) {
        summa_modeler_make_cube(&st->mesh, 1.2f, 0u);
        mod_select_default_face(st);
    }
    if (km_ui_button(&surf->ui, "p_sph", "Sphere")) {
        summa_modeler_make_sphere(&st->mesh, 0.8f, 12u, 8u);
        mod_select_default_face(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "p_ico", "Icosphere")) {
        summa_modeler_make_icosphere(&st->mesh, 0.85f, 1u);
        mod_select_default_face(st);
    }
    if (km_ui_button(&surf->ui, "p_cyl", "Cylinder")) {
        summa_modeler_make_cylinder(&st->mesh, 0.6f, 1.2f, 10u);
        mod_select_default_face(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "p_cone", "Cone")) {
        summa_modeler_make_cone(&st->mesh, 0.65f, 1.2f, 10u);
        mod_select_default_face(st);
    }
    if (km_ui_button(&surf->ui, "p_tor", "Torus")) {
        summa_modeler_make_torus(&st->mesh, 0.7f, 0.25f, 12u, 8u);
        mod_select_default_face(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "p_pln", "Plane")) {
        summa_modeler_make_plane(&st->mesh, 1.8f, 1u);
        mod_select_default_face(st);
    }
    if (km_ui_button(&surf->ui, "cam_rst", "Reset Cam")) {
        st->cam_yaw      = 0.6f;
        st->cam_pitch    = 0.45f;
        st->cam_dist     = 3.2f;
        st->pan_x        = 0.0f;
        st->pan_y        = 0.0f;
        st->render_dirty = true;
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "op_sel_all", "Select All")) {
        summa_modeler_select_all(&st->mesh, true);
        mod_mark_changed(st);
    }
    if (km_ui_button(&surf->ui, "op_sel_clr", "Clear Sel")) {
        summa_modeler_select_all(&st->mesh, false);
        mod_mark_changed(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "op_ext", "Extrude")) {
        if (summa_modeler_extrude_selected_faces(&st->mesh, 0.3f))
            mod_mark_changed(st);
    }
    if (km_ui_button(&surf->ui, "op_ins", "Inset")) {
        if (summa_modeler_inset_selected_faces(&st->mesh, 0.25f))
            mod_mark_changed(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "op_bev", "Bevel")) {
        if (summa_modeler_bevel_selected(&st->mesh, 0.15f))
            mod_mark_changed(st);
    }
    if (km_ui_button(&surf->ui, "op_sub", "Subdiv")) {
        if (summa_modeler_subdivide_faces(&st->mesh, false))
            mod_mark_changed(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "op_uv", "Box UV")) {
        summa_modeler_unwrap_uv(&st->mesh, SUMMA_MODELER_UV_BOX);
        mod_mark_changed(st);
    }
    if (km_ui_button(&surf->ui, "op_mir", mod_mirror_enabled(&st->mesh) ? "Mir: ON" : "Mir: OFF")) {
        mod_toggle_mirror(&st->mesh);
        mod_mark_changed(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "op_undo", "Undo")) {
        if (summa_modeler_undo(&st->mesh))
            mod_mark_changed(st);
    }
    if (km_ui_button(&surf->ui, "op_redo", "Redo")) {
        if (summa_modeler_redo(&st->mesh))
            mod_mark_changed(st);
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    int         sm        = (int)st->mesh.shade_mode;
    const char* shade_lbl = (sm >= 0 && sm < 4) ? SHADE_LABELS[sm] : "Sh: Solid";
    if (km_ui_button(&surf->ui, "sh_cycle", shade_lbl)) {
        st->mesh.shade_mode = (SummaModelerShadeMode)((sm + 1) % 4);
        st->render_dirty    = true;
    }
    if (km_ui_button(&surf->ui, "sh_nrm", st->mesh.show_normals ? "Norm: ON" : "Norm: OFF")) {
        st->mesh.show_normals = !st->mesh.show_normals;
        st->render_dirty      = true;
    }
    km_ui_row(&surf->ui, 22.0f, 1);
    if (km_ui_button(&surf->ui, "sh_smooth", st->smooth_shading ? "Smooth: ON" : "Smooth: OFF")) {
        st->smooth_shading = !st->smooth_shading;
        summa_modeler_set_smooth_shading(&st->mesh, st->smooth_shading, false);
        mod_mark_changed(st);
    }
    km_ui_row(&surf->ui, 22.0f, 1);
    float prev_dist = st->cam_dist;
    km_ui_slider(&surf->ui, "cam_d", "Zoom", &st->cam_dist, 1.2f, 8.0f);
    if (st->cam_dist != prev_dist)
        st->render_dirty = true;
    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    /* Aspect-correct software render target resize (capped at 768px per side) */
    uint32_t target_w = view_r.w > 64.0f ? (uint32_t)(view_r.w + 0.5f) : 64u;
    uint32_t target_h = view_r.h > 64.0f ? (uint32_t)(view_r.h + 0.5f) : 64u;
    if (target_w > 768u || target_h > 768u) {
        if (target_w >= target_h) {
            target_h = (uint32_t)((float)target_h * (768.0f / (float)target_w) + 0.5f);
            target_w = 768u;
        } else {
            target_w = (uint32_t)((float)target_w * (768.0f / (float)target_h) + 0.5f);
            target_h = 768u;
        }
        if (target_w < 64u)
            target_w = 64u;
        if (target_h < 64u)
            target_h = 64u;
    }
    if (target_w != st->vp_w || target_h != st->vp_h || !st->vp_rgba) {
        uint8_t* nr = realloc(st->vp_rgba, (size_t)target_w * (size_t)target_h * 4u);
        if (nr) {
            st->vp_rgba      = nr;
            st->vp_w         = target_w;
            st->vp_h         = target_h;
            st->render_dirty = true;
        }
    }

    /* Interactive 3D Viewport orbit / pan / click-to-pick face / wheel zoom */
    float mx = (float)surf->input.mouse_x, my = (float)surf->input.mouse_y;
    bool  inside = mx >= view_r.x && mx < view_r.x + view_r.w && my >= view_r.y && my < view_r.y + view_r.h;
    if (inside && (surf->input.mouse_pressed[1] || surf->input.mouse_pressed[2])) {
        st->drag_mode = 2;
        st->last_mx   = mx;
        st->last_my   = my;
    } else if (inside && surf->input.mouse_pressed[0]) {
        st->drag_mode    = 1;
        st->drag_start_x = mx;
        st->drag_start_y = my;
        st->last_mx      = mx;
        st->last_my      = my;
        st->drag_moved   = false;
    }

    if (st->drag_mode == 2) {
        if (surf->input.mouse_down[1] || surf->input.mouse_down[2]) {
            float dx = mx - st->last_mx;
            float dy = my - st->last_my;
            if (dx != 0.0f || dy != 0.0f) {
                float pscale = st->cam_dist * 0.0022f;
                st->pan_x += dx * pscale;
                st->pan_y -= dy * pscale;
                st->render_dirty = true;
            }
            st->last_mx = mx;
            st->last_my = my;
        } else {
            st->drag_mode = 0;
        }
    } else if (st->drag_mode == 1) {
        if (surf->input.mouse_down[0]) {
            float dx = mx - st->last_mx;
            float dy = my - st->last_my;
            if (fabsf(mx - st->drag_start_x) > 4.0f || fabsf(my - st->drag_start_y) > 4.0f)
                st->drag_moved = true;
            if (st->drag_moved && (dx != 0.0f || dy != 0.0f)) {
                if (surf->input.mods & KM_MOD_SHIFT) {
                    float pscale = st->cam_dist * 0.0022f;
                    st->pan_x += dx * pscale;
                    st->pan_y -= dy * pscale;
                } else {
                    st->cam_yaw += dx * 0.012f;
                    st->cam_pitch += dy * 0.012f;
                    if (st->cam_pitch > 1.45f)
                        st->cam_pitch = 1.45f;
                    if (st->cam_pitch < -1.45f)
                        st->cam_pitch = -1.45f;
                }
                st->render_dirty = true;
            }
            st->last_mx = mx;
            st->last_my = my;
        } else {
            if (!st->drag_moved && inside && st->vp_w > 0u && st->vp_h > 0u) {
                float   px  = (mx - view_r.x) * ((float)st->vp_w / view_r.w);
                float   py  = (my - view_r.y) * ((float)st->vp_h / view_r.h);
                int32_t hit = mod_pick_face(&st->mesh,
                                            st->cam_yaw,
                                            st->cam_pitch,
                                            st->cam_dist,
                                            st->pan_x,
                                            st->pan_y,
                                            st->vp_w,
                                            st->vp_h,
                                            px,
                                            py);
                bool    sh  = (surf->input.mods & KM_MOD_SHIFT) != 0u;
                if (hit >= 0 && (uint32_t)hit < st->mesh.face_count) {
                    if (sh && st->mesh.faces[hit].selected)
                        st->mesh.faces[hit].selected = false;
                    else
                        summa_modeler_select_face(&st->mesh, (uint32_t)hit, !sh);
                    mod_mark_changed(st);
                } else if (!sh) {
                    summa_modeler_select_all(&st->mesh, false);
                    mod_mark_changed(st);
                }
            }
            st->drag_mode = 0;
        }
    }

    if (inside && surf->input.scroll_y != 0.0f) {
        st->cam_dist -= surf->input.scroll_y * 0.25f;
        if (st->cam_dist < 1.2f)
            st->cam_dist = 1.2f;
        if (st->cam_dist > 10.0f)
            st->cam_dist = 10.0f;
        st->render_dirty = true;
    }

    if (st->dirty_eval)
        mod_rebuild_eval(st);

    if (st->vp_rgba && (st->render_dirty || st->vp_tex == 0u)) {
        summa_modeler_render_viewport(&st->evaluated,
                                      st->cam_yaw,
                                      st->cam_pitch,
                                      st->cam_dist,
                                      st->pan_x,
                                      st->pan_y,
                                      st->mesh.shade_mode,
                                      st->mesh.show_normals,
                                      st->linked_tex_rgba,
                                      st->linked_tex_w,
                                      st->linked_tex_h,
                                      st->vp_w,
                                      st->vp_h,
                                      st->vp_rgba);
        km_pane_surface_stage_texture_rgba8(surf, &st->vp_tex, st->vp_w, st->vp_h, KM_FILTER_LINEAR, st->vp_rgba);
        st->render_dirty = false;
    }
    if (st->vp_tex != 0u) {
        km_draw_texture_rect(&surf->dl, st->vp_tex, view_r, km_color_rgb(255, 255, 255));
        km_draw_rect_lines(&surf->dl, view_r, 1.0f, km_color_rgb(64, 74, 96));
    }
    const char* hint = view_r.w >= 260.0f ? "Orbit:L-Drag  Pan:R/Shift  Pick:Click" : "Drag:Orbit R:Pan Click:Pick";
    float       hw   = km_measure_text(hint, 1.0f).x + 12.0f;
    if (hw < view_r.w - 8.0f) {
        KmRect hr = {view_r.x + 6.0f, view_r.y + view_r.h - 22.0f, hw, 18.0f};
        km_draw_rect(&surf->dl, hr, km_color_rgba(14, 17, 24, 190));
        km_draw_text(&surf->dl, hint, hr.x + 6.0f, hr.y + 3.0f, 1.0f, km_color_rgb(172, 184, 210));
    }

    if (st->dirty_publish) {
        st->dirty_publish = false;
        st->asset_version++;
        char*  dron = nullptr;
        size_t dlen = 0u;
        if (summa_modeler_to_dron_text(&st->evaluated, false, &dron, &dlen)) {
            km_pane_surface_stage_asset_publish(
                surf, "mesh", st->file_path, st->asset_version, dron, dlen + 1u, summa_modeler_free_ptr);
        }
    }

    uint32_t sel_cnt = 0u;
    for (uint32_t fi = 0; fi < st->mesh.face_count; ++fi) {
        if (st->mesh.faces[fi].selected)
            sel_cnt++;
    }
    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "modeler V:%u F:%u Sel:%u%s%s | %.120s",
             st->evaluated.vert_count,
             st->evaluated.face_count,
             sel_cnt,
             mod_mirror_enabled(&st->mesh) ? " [Mir]" : "",
             st->linked_tex_rgba ? " [TexLinked]" : "",
             st->file_path);
}

/* ── Scheme Library: (summa modeler kernel) ──────────────────────────────── */

static bool mod_scm_prim(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    ModelerKernelState* st = ud;
    if (!st) {
        *out = km_host_bool(false);
        return true;
    }
    const char* kind = (argc > 0u && argv[0].kind == KM_HOST_STRING) ? argv[0].as.string : "cube";
    bool        ok   = false;
    if (strcmp(kind, "sphere") == 0)
        ok = summa_modeler_make_sphere(&st->mesh, 0.8f, 12u, 8u);
    else if (strcmp(kind, "icosphere") == 0)
        ok = summa_modeler_make_icosphere(&st->mesh, 0.85f, 1u);
    else if (strcmp(kind, "cylinder") == 0)
        ok = summa_modeler_make_cylinder(&st->mesh, 0.6f, 1.2f, 12u);
    else if (strcmp(kind, "cone") == 0)
        ok = summa_modeler_make_cone(&st->mesh, 0.65f, 1.2f, 12u);
    else if (strcmp(kind, "torus") == 0)
        ok = summa_modeler_make_torus(&st->mesh, 0.7f, 0.25f, 12u, 8u);
    else if (strcmp(kind, "plane") == 0)
        ok = summa_modeler_make_plane(&st->mesh, 2.0f, 1u);
    else
        ok = summa_modeler_make_cube(&st->mesh, 1.0f, 0u);
    if (ok) {
        mod_select_default_face(st);
        mod_rebuild_eval(st);
    }
    *out = km_host_bool(ok);
    return true;
}

static bool mod_scm_extrude(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    ModelerKernelState* st = ud;
    if (!st) {
        *out = km_host_bool(false);
        return true;
    }
    float dist = (argc > 0u && argv[0].kind == KM_HOST_FLOAT) ? (float)argv[0].as.floating : 0.4f;
    summa_modeler_select_all(&st->mesh, true);
    bool ok = summa_modeler_extrude_selected_faces(&st->mesh, dist);
    if (ok) {
        mod_mark_changed(st);
        mod_rebuild_eval(st);
    }
    *out = km_host_bool(ok);
    return true;
}

static bool mod_scm_vcount(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    const ModelerKernelState* st = ud;
    *out                         = km_host_int(st ? (int64_t)st->evaluated.vert_count : 0);
    return true;
}

bool modeler_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    static const char* const LIB[3]    = {"summa", "modeler", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"modeler-primitive!", mod_scm_prim, state_or_null},
        {"modeler-extrude!", mod_scm_extrude, state_or_null},
        {"modeler-vertex-count", mod_scm_vcount, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

/* ── MCP Tools: modeler namespace ─────────────────────────────────────────── */

static bool mod_mcp_info(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    ModelerKernelState* st = ud;
    *is_err                = false;
    snprintf(out,
             cap,
             "verts=%u faces=%u half_edges=%u modifiers=%zu path=%s",
             st->evaluated.vert_count,
             st->evaluated.face_count,
             st->evaluated.half_edge_count,
             st->mesh.modifier_count,
             st->file_path);
    return true;
}

static bool mod_mcp_add_primitive(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    ModelerKernelState* st   = ud;
    const char*         kind = km_mcp_arg_str(args, "kind");
    double              sz   = 1.0;
    km_mcp_arg_f64(args, "size", &sz);
    bool ok = true;
    if (kind && strcmp(kind, "sphere") == 0)
        ok = summa_modeler_make_sphere(&st->mesh, (float)sz, 12u, 8u);
    else if (kind && strcmp(kind, "icosphere") == 0)
        ok = summa_modeler_make_icosphere(&st->mesh, (float)sz, 1u);
    else if (kind && strcmp(kind, "cylinder") == 0)
        ok = summa_modeler_make_cylinder(&st->mesh, (float)sz * 0.5f, (float)sz, 12u);
    else if (kind && strcmp(kind, "cone") == 0)
        ok = summa_modeler_make_cone(&st->mesh, (float)sz * 0.5f, (float)sz, 12u);
    else if (kind && strcmp(kind, "torus") == 0)
        ok = summa_modeler_make_torus(&st->mesh, (float)sz, (float)sz * 0.3f, 12u, 8u);
    else if (kind && strcmp(kind, "plane") == 0)
        ok = summa_modeler_make_plane(&st->mesh, (float)sz, 1u);
    else
        ok = summa_modeler_make_cube(&st->mesh, (float)sz, 0u);
    if (ok) {
        mod_select_default_face(st);
        mod_rebuild_eval(st);
    }
    *is_err = !ok;
    snprintf(out,
             cap,
             "primitive=%s verts=%u faces=%u",
             kind ? kind : "cube",
             st->evaluated.vert_count,
             st->evaluated.face_count);
    return true;
}

static bool mod_mcp_extrude(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    ModelerKernelState* st   = ud;
    double              dist = 0.4;
    int64_t             fidx = -1;
    km_mcp_arg_f64(args, "distance", &dist);
    if (km_mcp_arg_i64(args, "face", &fidx) && fidx >= 0)
        summa_modeler_select_face(&st->mesh, (uint32_t)fidx, true);
    else
        summa_modeler_select_all(&st->mesh, true);
    bool ok = summa_modeler_extrude_selected_faces(&st->mesh, (float)dist);
    if (ok) {
        mod_rebuild_eval(st);
        st->dirty_publish = true;
    }
    *is_err = !ok;
    snprintf(out, cap, "extruded verts=%u faces=%u", st->evaluated.vert_count, st->evaluated.face_count);
    return true;
}

static bool mod_mcp_subdivide(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    ModelerKernelState* st = ud;
    bool                ok = summa_modeler_subdivide_faces(&st->mesh, false);
    if (ok) {
        mod_rebuild_eval(st);
        st->dirty_publish = true;
    }
    *is_err = !ok;
    snprintf(out, cap, "subdivided faces=%u verts=%u", st->evaluated.face_count, st->evaluated.vert_count);
    return true;
}

static bool mod_mcp_unwrap_uv(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    ModelerKernelState* st = ud;
    summa_modeler_unwrap_uv(&st->mesh, SUMMA_MODELER_UV_BOX);
    mod_rebuild_eval(st);
    st->dirty_publish = true;
    *is_err           = false;
    snprintf(out, cap, "unwrapped UV box verts=%u", st->evaluated.vert_count);
    return true;
}

static bool mod_mcp_export_obj(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    ModelerKernelState* st   = ud;
    const char*         path = km_mcp_arg_str(args, "path");
    bool                ok   = modeler_kernel_export_obj_file(st, path);
    *is_err                  = !ok;
    snprintf(out, cap, ok ? "exported obj %.255s" : "obj export failed", path ? path : "");
    return true;
}

static bool mod_mcp_export_gltf(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    ModelerKernelState* st   = ud;
    const char*         path = km_mcp_arg_str(args, "path");
    bool                ok   = modeler_kernel_export_gltf_file(st, path);
    *is_err                  = !ok;
    snprintf(out, cap, ok ? "exported gltf %.255s" : "gltf export failed", path ? path : "");
    return true;
}

static bool mod_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    ModelerKernelState* st       = ud;
    const char*         path     = km_mcp_arg_str(args, "path");
    char                err[128] = {0};
    bool                ok       = mod_save_file(st, path, err, sizeof(err));
    *is_err                      = !ok;
    snprintf(out, cap, ok ? "saved %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

static bool mod_mcp_load_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    ModelerKernelState* st       = ud;
    const char*         path     = km_mcp_arg_str(args, "path");
    char                err[128] = {0};
    bool                ok       = mod_open_file(st, path, err, sizeof(err));
    *is_err                      = !ok;
    snprintf(out, cap, ok ? "loaded %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

void modeler_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "modeler";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"info", "Inspect evaluated 3D mesh topology and modifiers.", "{\"type\":\"object\"}", mod_mcp_info},
        {"add_primitive",
         "Create a 3D primitive (cube/sphere/icosphere/cylinder/cone/torus/plane).",
         "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"string\"},\"size\":{\"type\":\"number\"}}}",
         mod_mcp_add_primitive},
        {"extrude",
         "Extrude selected face(s).",
         "{\"type\":\"object\",\"properties\":{\"face\":{\"type\":\"integer\"},\"distance\":{\"type\":\"number\"}}}",
         mod_mcp_extrude},
        {"subdivide", "Subdivide mesh faces.", "{\"type\":\"object\"}", mod_mcp_subdivide},
        {"unwrap_uv", "Perform box UV unwrap.", "{\"type\":\"object\"}", mod_mcp_unwrap_uv},
        {"export_obj",
         "Export mesh to Wavefront .obj.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         mod_mcp_export_obj},
        {"export_gltf",
         "Export mesh to glTF 2.0 .gltf.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         mod_mcp_export_gltf},
        {"save_dron",
         "Save mesh as .mesh.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         mod_mcp_save_dron},
        {"load_dron",
         "Load mesh from .mesh.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         mod_mcp_load_dron},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable MODELER_VTABLE = {
    .name             = "modeler",
    .display_name     = "3D Modeler",
    .extension        = ".mesh.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = mod_create,
    .destroy          = mod_destroy,
    .open_file        = mod_open_file,
    .save_file        = mod_save_file,
    .serialize_dron   = mod_serialize,
    .deserialize_dron = mod_deserialize,
    .tick_and_draw    = mod_tick_and_draw,
    .on_asset_event   = mod_on_asset_event,
    .register_mcp     = modeler_kernel_register_mcp,
    .register_scheme  = modeler_kernel_register_scheme,
};

const KmAppKernelVTable* modeler_kernel_vtable(void) {
    return &MODELER_VTABLE;
}
