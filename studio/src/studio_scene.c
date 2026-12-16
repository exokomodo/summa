#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_scene.h>
#include <summa/dron/dron.h>

static const char* const STUDIO_DEFAULT_CARTRIDGE_SCM =
    "(define studio-tick 0)\n"
    "(define (km-init) (km/seed 1))\n"
    "(define (km-update dt) (set! studio-tick (+ studio-tick 1)))\n"
    "(define (km-draw) #t)\n";

static void scene_clear_physics(StudioSceneState* st) {
    if (st->phys_world) {
        summa_spitball_world_destroy(st->phys_world);
        st->phys_world = nullptr;
    }
    for (size_t i = 0; i < st->entity_count; ++i)
        st->entities[i].has_phys_body = false;
}

void studio_scene_rebuild_physics(StudioSceneState* st) {
    if (!st)
        return;
    scene_clear_physics(st);
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = (SummaSpitballVec3){0.0f, st->gravity_y, 0.0f};
    st->phys_world               = summa_spitball_world_create(&cfg);
    if (!st->phys_world)
        return;

    /* Ground floor plane */
    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_box((SummaSpitballVec3){8.0f, 0.25f, 8.0f});
    ground.position              = (SummaSpitballVec3){0.0f, -2.0f, 0.0f};
    ground.restitution           = 0.4f;
    summa_spitball_world_create_body(st->phys_world, &ground);

    for (size_t i = 0; i < st->entity_count; ++i) {
        StudioSceneEntity* e = &st->entities[i];
        if (!e->active || !e->dynamic_body)
            continue;
        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        bd.type                  = SUMMA_SPITBALL_BODY_DYNAMIC;
        if (strcmp(e->kind, "sphere") == 0) {
            float rad = e->sx > 0.05f ? e->sx * 0.5f : 0.4f;
            bd.shape  = summa_spitball_shape_sphere(rad);
        } else {
            bd.shape = summa_spitball_shape_box((SummaSpitballVec3){e->sx > 0.05f ? e->sx * 0.5f : 0.4f,
                                                                    e->sy > 0.05f ? e->sy * 0.5f : 0.4f,
                                                                    e->sz > 0.05f ? e->sz * 0.5f : 0.4f});
        }
        bd.position      = (SummaSpitballVec3){e->x, e->y, e->z};
        bd.restitution   = 0.55f;
        e->phys_body     = summa_spitball_world_create_body(st->phys_world, &bd);
        e->has_phys_body = true;
    }
}

static void scene_seed_defaults(StudioSceneState* st) {
    memset(st->entities, 0, sizeof(st->entities));
    st->entity_count = 0u;
    st->next_id      = 1u;
    st->selected_idx = 0;
    studio_scene_add_entity(st, "Ground", "box", 0.0f, -2.0f, 0.0f, 7.0f, 0.4f, 7.0f, 64, 74, 92, 255, false, "");
    studio_scene_add_entity(
        st, "HeroBox", "mesh", -1.1f, 0.8f, 0.0f, 1.0f, 1.0f, 1.0f, 92, 184, 255, 255, true, "mesh");
    studio_scene_add_entity(
        st, "Orb", "sphere", 1.1f, 1.6f, 0.2f, 0.9f, 0.9f, 0.9f, 255, 165, 88, 255, true, "material");
    studio_scene_add_entity(
        st, "PlayerSprite", "sprite", 0.0f, 0.4f, 1.0f, 1.0f, 1.0f, 0.2f, 130, 235, 160, 255, false, "sprite");
}

static void* scene_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    StudioSceneState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->gravity_y    = -9.81f;
    st->cam_yaw      = 0.45f;
    st->cam_pitch    = 0.35f;
    st->cam_zoom     = 42.0f;
    st->playing      = false;
    st->selected_idx = 0;
    snprintf(st->file_path, sizeof(st->file_path), "scene.dron");
    snprintf(st->eval_expr, sizeof(st->eval_expr), "(+ studio-tick 40)");
    snprintf(st->hot_last_event, sizeof(st->hot_last_event), "AssetBus idle (edit Texture/Modeler/PixelArt)");

    if (km_engine_init(&st->sim_eng, 320u, 240u, 1ULL)) {
        st->cart = km_cartridge_create(&st->sim_eng);
        if (st->cart) {
            char err[256] = {0};
            km_cartridge_load_cstr(st->cart, STUDIO_DEFAULT_CARTRIDGE_SCM, err, sizeof(err));
        }
    }

    scene_seed_defaults(st);
    return st;
}

static void scene_destroy(void* ptr) {
    StudioSceneState* st = ptr;
    if (!st)
        return;
    scene_clear_physics(st);
    if (st->cart)
        km_cartridge_destroy(st->cart);
    km_engine_free(&st->sim_eng);
    free(st->tex_preview_rgba);
    free(st);
}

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
                                const char*       asset_ref) {
    if (!st || st->entity_count >= STUDIO_SCENE_MAX_ENTITIES)
        return -1;
    size_t             idx = st->entity_count++;
    StudioSceneEntity* e   = &st->entities[idx];
    memset(e, 0, sizeof(*e));
    e->active = true;
    e->id     = st->next_id++;
    snprintf(e->name, sizeof(e->name), "%.63s", (name && *name) ? name : "Entity");
    snprintf(e->kind, sizeof(e->kind), "%.23s", (kind && *kind) ? kind : "box");
    e->x            = x;
    e->y            = y;
    e->z            = z;
    e->sx           = sx > 0.01f ? sx : 1.0f;
    e->sy           = sy > 0.01f ? sy : 1.0f;
    e->sz           = sz > 0.01f ? sz : 1.0f;
    e->r            = r;
    e->g            = g;
    e->b            = b;
    e->a            = a;
    e->dynamic_body = dynamic_body;
    if (asset_ref && *asset_ref)
        snprintf(e->asset_ref, sizeof(e->asset_ref), "%.127s", asset_ref);

    if (dynamic_body && st->phys_world) {
        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        bd.type                  = SUMMA_SPITBALL_BODY_DYNAMIC;
        bd.shape     = strcmp(e->kind, "sphere") == 0
                           ? summa_spitball_shape_sphere(e->sx * 0.5f)
                           : summa_spitball_shape_box((SummaSpitballVec3){e->sx * 0.5f, e->sy * 0.5f, e->sz * 0.5f});
        bd.position  = (SummaSpitballVec3){e->x, e->y, e->z};
        e->phys_body = summa_spitball_world_create_body(st->phys_world, &bd);
        e->has_phys_body = true;
    }
    return (int32_t)idx;
}

bool studio_scene_set_transform(
    StudioSceneState* st, const char* name_or_id, float x, float y, float z, float sx, float sy, float sz) {
    if (!st || !name_or_id)
        return false;
    uint32_t target_id = (uint32_t)strtoul(name_or_id, nullptr, 10);
    for (size_t i = 0; i < st->entity_count; ++i) {
        StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;
        if (strcmp(e->name, name_or_id) == 0 || (target_id > 0u && e->id == target_id)) {
            e->x = x;
            e->y = y;
            e->z = z;
            if (sx > 0.01f)
                e->sx = sx;
            if (sy > 0.01f)
                e->sy = sy;
            if (sz > 0.01f)
                e->sz = sz;
            if (e->has_phys_body && st->phys_world && summa_spitball_body_is_valid(st->phys_world, e->phys_body)) {
                summa_spitball_body_set_position(st->phys_world, e->phys_body, (SummaSpitballVec3){e->x, e->y, e->z});
            }
            return true;
        }
    }
    return false;
}

bool studio_scene_eval_scheme(
    StudioSceneState* st, const char* expr, char* out_buf, size_t out_cap, char* err_buf, size_t err_cap) {
    if (!st || !st->cart || !expr || !*expr)
        return false;
    char res[1024] = {0};
    char sout[512] = {0};
    char serr[256] = {0};
    char ebuf[256] = {0};
    bool ok        = km_cartridge_eval_capture(
        st->cart, expr, res, sizeof(res), sout, sizeof(sout), serr, sizeof(serr), ebuf, sizeof(ebuf));
    if (ok) {
        if (sout[0]) {
            snprintf(st->eval_output, sizeof(st->eval_output), "%.900s => %.900s", sout, res);
        } else {
            snprintf(st->eval_output, sizeof(st->eval_output), "%.1800s", res);
        }
        st->eval_error[0] = '\0';
        if (out_buf && out_cap)
            snprintf(out_buf, out_cap, "%.*s", (int)(out_cap - 1u), st->eval_output);
    } else {
        snprintf(st->eval_error, sizeof(st->eval_error), "%.250s %.250s", ebuf, serr);
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "%.*s", (int)(err_cap - 1u), st->eval_error);
    }
    return ok;
}

void studio_scene_step_sim(StudioSceneState* st, float dt) {
    if (!st)
        return;
    float clamped = dt > 0.001f && dt < 0.05f ? dt : (1.0f / 60.0f);
    st->sim_time += clamped;
    st->step_count++;

    if (st->phys_world) {
        summa_spitball_world_step(st->phys_world, clamped);
        for (size_t i = 0; i < st->entity_count; ++i) {
            StudioSceneEntity* e = &st->entities[i];
            if (e->active && e->has_phys_body && summa_spitball_body_is_valid(st->phys_world, e->phys_body)) {
                SummaSpitballVec3 p = summa_spitball_body_get_position(st->phys_world, e->phys_body);
                e->x                = p.x;
                e->y                = p.y;
                e->z                = p.z;
            }
        }
    }
    if (st->cart) {
        char err[128] = {0};
        km_cartridge_step(st->cart, clamped, false, err, sizeof(err));
    }
}

static bool scene_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const StudioSceneState* st = ptr;
    if (!st || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    summa_dron_map_set(&root, summa_dron_make_keyword("gravity-y"), summa_dron_make_float(st->gravity_y));

    SummaDron list = summa_dron_make_list();
    for (size_t i = 0; i < st->entity_count; ++i) {
        const StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;
        SummaDron em = summa_dron_make_map();
        summa_dron_map_set(&em, summa_dron_make_keyword("id"), summa_dron_make_int((int64_t)e->id));
        summa_dron_map_set(&em, summa_dron_make_keyword("name"), summa_dron_make_string(e->name));
        summa_dron_map_set(&em, summa_dron_make_keyword("kind"), summa_dron_make_string(e->kind));
        summa_dron_map_set(&em, summa_dron_make_keyword("x"), summa_dron_make_float(e->x));
        summa_dron_map_set(&em, summa_dron_make_keyword("y"), summa_dron_make_float(e->y));
        summa_dron_map_set(&em, summa_dron_make_keyword("z"), summa_dron_make_float(e->z));
        summa_dron_map_set(&em, summa_dron_make_keyword("sx"), summa_dron_make_float(e->sx));
        summa_dron_map_set(&em, summa_dron_make_keyword("sy"), summa_dron_make_float(e->sy));
        summa_dron_map_set(&em, summa_dron_make_keyword("sz"), summa_dron_make_float(e->sz));
        summa_dron_map_set(&em, summa_dron_make_keyword("r"), summa_dron_make_int(e->r));
        summa_dron_map_set(&em, summa_dron_make_keyword("g"), summa_dron_make_int(e->g));
        summa_dron_map_set(&em, summa_dron_make_keyword("b"), summa_dron_make_int(e->b));
        summa_dron_map_set(&em, summa_dron_make_keyword("a"), summa_dron_make_int(e->a));
        summa_dron_map_set(&em, summa_dron_make_keyword("dynamic"), summa_dron_make_bool(e->dynamic_body));
        summa_dron_map_set(&em, summa_dron_make_keyword("asset"), summa_dron_make_string(e->asset_ref));
        summa_dron_list_push(&list, em);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("entities"), list);

    SummaDron            t   = summa_dron_make_tagged("StudioScene", root);
    SummaDronBytesResult res = summa_dron_format_text(&t, true);
    summa_dron_free(&t);
    if (!res.ok)
        return false;
    *out_text = malloc(res.buffer.len + 1u);
    if (!*out_text) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    memcpy(*out_text, res.buffer.data, res.buffer.len);
    (*out_text)[res.buffer.len] = '\0';
    if (out_len)
        *out_len = res.buffer.len;
    summa_dron_buffer_free(&res.buffer);
    return true;
}

static float dron_float_or(const SummaDron* m, const char* k, float def_v) {
    const SummaDron* v = summa_dron_map_get_keyword(m, k);
    if (!v)
        return def_v;
    if (v->type == SummaDronFloat)
        return (float)v->as.floating;
    if (v->type == SummaDronInt)
        return (float)v->as.integer;
    return def_v;
}

static int64_t dron_int_or(const SummaDron* m, const char* k, int64_t def_v) {
    const SummaDron* v = summa_dron_map_get_keyword(m, k);
    return (v && v->type == SummaDronInt) ? v->as.integer : def_v;
}

static bool scene_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    StudioSceneState* st = ptr;
    if (!st || !text)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "scene parse: %.180s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        summa_dron_free(&parsed.value);
        return false;
    }

    st->gravity_y = dron_float_or(m, "gravity-y", -9.81f);
    scene_clear_physics(st);
    memset(st->entities, 0, sizeof(st->entities));
    st->entity_count = 0u;
    st->next_id      = 1u;

    const SummaDron* list = summa_dron_map_get_keyword(m, "entities");
    if (list && list->type == SummaDronList) {
        for (size_t i = 0; i < list->as.list.len && i < STUDIO_SCENE_MAX_ENTITIES; ++i) {
            const SummaDron* em = &list->as.list.items[i];
            if (em->type != SummaDronMap)
                continue;
            const SummaDron* nv      = summa_dron_map_get_keyword(em, "name");
            const SummaDron* kv      = summa_dron_map_get_keyword(em, "kind");
            const SummaDron* av      = summa_dron_map_get_keyword(em, "asset");
            const SummaDron* dv      = summa_dron_map_get_keyword(em, "dynamic");
            char             nm[64]  = "Entity";
            char             kd[24]  = "box";
            char             as[128] = "";
            if (nv && nv->type == SummaDronString && nv->as.slice.len > 0u) {
                size_t n = nv->as.slice.len < 63u ? nv->as.slice.len : 63u;
                memcpy(nm, nv->as.slice.data, n);
                nm[n] = '\0';
            }
            if (kv && kv->type == SummaDronString && kv->as.slice.len > 0u) {
                size_t n = kv->as.slice.len < 23u ? kv->as.slice.len : 23u;
                memcpy(kd, kv->as.slice.data, n);
                kd[n] = '\0';
            }
            if (av && av->type == SummaDronString && av->as.slice.len > 0u) {
                size_t n = av->as.slice.len < 127u ? av->as.slice.len : 127u;
                memcpy(as, av->as.slice.data, n);
                as[n] = '\0';
            }
            bool dyn = (dv && dv->type == SummaDronBool) ? dv->as.boolean : false;
            studio_scene_add_entity(st,
                                    nm,
                                    kd,
                                    dron_float_or(em, "x", 0.0f),
                                    dron_float_or(em, "y", 0.0f),
                                    dron_float_or(em, "z", 0.0f),
                                    dron_float_or(em, "sx", 1.0f),
                                    dron_float_or(em, "sy", 1.0f),
                                    dron_float_or(em, "sz", 1.0f),
                                    (uint8_t)dron_int_or(em, "r", 120),
                                    (uint8_t)dron_int_or(em, "g", 180),
                                    (uint8_t)dron_int_or(em, "b", 240),
                                    (uint8_t)dron_int_or(em, "a", 255),
                                    dyn,
                                    as);
        }
    }
    if (st->entity_count == 0u)
        scene_seed_defaults(st);
    summa_dron_free(&parsed.value);
    return true;
}

static bool scene_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    StudioSceneState* st = ptr;
    if (!st || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) {
        fclose(f);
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
    bool ok = scene_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool scene_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    StudioSceneState* st     = ptr;
    const char*       target = (path && *path) ? path : st->file_path;
    char*             txt    = nullptr;
    size_t            len    = 0u;
    if (!scene_serialize(st, &txt, &len)) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "scene serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        free(txt);
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    bool ok = fwrite(txt, 1u, len, f) == len;
    fclose(f);
    free(txt);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return ok;
}

static void scene_on_asset_event(
    void* ptr, const char* kind, const char* name, uint64_t version, const void* payload, size_t payload_size) {
    StudioSceneState* st = ptr;
    if (!st || !kind)
        return;
    if (strcmp(kind, "mesh") == 0)
        st->hot_mesh_ver = version;
    else if (strcmp(kind, "texture") == 0)
        st->hot_tex_ver = version;
    else if (strcmp(kind, "sprite") == 0)
        st->hot_sprite_ver = version;
    else if (strcmp(kind, "sfx") == 0)
        st->hot_sfx_ver = version;
    else if (strcmp(kind, "daw") == 0)
        st->hot_daw_ver = version;
    else if (strcmp(kind, "circuit") == 0)
        st->hot_circuit_ver = version;

    snprintf(st->hot_last_event,
             sizeof(st->hot_last_event),
             "Hot-reload %s (%s) v%llu",
             kind,
             name ? name : "-",
             (unsigned long long)version);

    /* Capture packed 0x54585042 texture thumbnail if broadcast by Texture pane */
    if (strcmp(kind, "texture") == 0 && payload && payload_size >= 12u) {
        uint32_t magic = 0u, w = 0u, h = 0u;
        memcpy(&magic, (const uint8_t*)payload + 0u, 4u);
        memcpy(&w, (const uint8_t*)payload + 4u, 4u);
        memcpy(&h, (const uint8_t*)payload + 8u, 4u);
        size_t need = 12u + (size_t)w * (size_t)h * 4u;
        if (magic == 0x54585042u && w > 0u && h > 0u && w <= 512u && h <= 512u && payload_size >= need) {
            uint8_t* copy = malloc((size_t)w * (size_t)h * 4u);
            if (copy) {
                memcpy(copy, (const uint8_t*)payload + 12u, (size_t)w * (size_t)h * 4u);
                free(st->tex_preview_rgba);
                st->tex_preview_rgba  = copy;
                st->tex_preview_w     = w;
                st->tex_preview_h     = h;
                st->tex_preview_dirty = true;
            }
        }
    }
}

static void
scene_project_pt(const StudioSceneState* st, KmRect vr, float wx, float wy, float wz, float* out_sx, float* out_sy) {
    float cy = cosf(st->cam_yaw), sy = sinf(st->cam_yaw);
    float cp = cosf(st->cam_pitch), sp = sinf(st->cam_pitch);
    float x1 = wx * cy - wz * sy;
    float z1 = wx * sy + wz * cy;
    float y2 = wy * cp - z1 * sp;
    *out_sx  = vr.x + vr.w * 0.5f + x1 * st->cam_zoom;
    *out_sy  = vr.y + vr.h * 0.55f - y2 * st->cam_zoom;
}

static void scene_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    StudioSceneState* st = ptr;
    if (!st || !surf)
        return;
    if (st->playing)
        studio_scene_step_sim(st, dt);

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 25));

    float left_w = vp.w * 0.34f;
    if (left_w < 195.0f)
        left_w = vp.w * 0.42f;
    KmRect side_r = {vp.x + 6.0f, vp.y + 6.0f, left_w - 8.0f, vp.h - 12.0f};
    KmRect view_r = {vp.x + left_w + 2.0f, vp.y + 6.0f, vp.w - left_w - 8.0f, vp.h - 12.0f};

    km_ui_begin_panel(&surf->ui, "Scene & REPL", side_r);
    km_ui_row(&surf->ui, 22.0f, 3);
    if (km_ui_button(&surf->ui, "sc_play", st->playing ? "Pause" : "Play")) {
        st->playing = !st->playing;
        if (st->playing && !st->phys_world)
            studio_scene_rebuild_physics(st);
    }
    if (km_ui_button(&surf->ui, "sc_step", "Step")) {
        if (!st->phys_world)
            studio_scene_rebuild_physics(st);
        studio_scene_step_sim(st, 1.0f / 60.0f);
    }
    if (km_ui_button(&surf->ui, "sc_rst", "Reset")) {
        st->playing    = false;
        st->step_count = 0u;
        st->sim_time   = 0.0f;
        scene_seed_defaults(st);
        studio_scene_rebuild_physics(st);
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "sc_addb", "+Box")) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Box%u", (unsigned)st->next_id);
        studio_scene_add_entity(st, nm, "box", 0.0f, 2.5f, 0.0f, 0.8f, 0.8f, 0.8f, 110, 200, 255, 255, true, "");
    }
    if (km_ui_button(&surf->ui, "sc_adds", "+Sphere")) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Orb%u", (unsigned)st->next_id);
        studio_scene_add_entity(st, nm, "sphere", 0.4f, 2.8f, 0.0f, 0.8f, 0.8f, 0.8f, 255, 190, 90, 255, true, "");
    }

    km_ui_row(&surf->ui, 20.0f, 1);
    km_ui_text_input(&surf->ui, "sc_repl", st->eval_expr, sizeof(st->eval_expr));
    km_ui_row(&surf->ui, 20.0f, 1);
    if (km_ui_button(&surf->ui, "sc_eval", "Eval Scheme (C-c e)")) {
        char o[512] = {0}, e[256] = {0};
        studio_scene_eval_scheme(st, st->eval_expr, o, sizeof(o), e, sizeof(e));
    }

    km_ui_row(&surf->ui, 20.0f, 1);
    float scr_h = side_r.h - 210.0f;
    if (scr_h < 60.0f)
        scr_h = 60.0f;
    km_ui_begin_scroll(&surf->ui, "sc_list", scr_h, &st->scroll_y);
    km_ui_row(&surf->ui, 20.0f, 1);
    for (size_t i = 0; i < st->entity_count; ++i) {
        const StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;
        char lbl[96];
        snprintf(lbl, sizeof(lbl), "%s%s [%s]", ((int32_t)i == st->selected_idx) ? "> " : "", e->name, e->kind);
        char bid[24];
        snprintf(bid, sizeof(bid), "ent%zu", i);
        if (km_ui_button(&surf->ui, bid, lbl))
            st->selected_idx = (int32_t)i;
    }
    km_ui_end_scroll(&surf->ui);

    char stat_buf[160];
    snprintf(stat_buf,
             sizeof(stat_buf),
             "M:%llu T:%llu S:%llu A:%llu",
             (unsigned long long)st->hot_mesh_ver,
             (unsigned long long)st->hot_tex_ver,
             (unsigned long long)st->hot_sprite_ver,
             (unsigned long long)st->hot_sfx_ver);
    km_ui_label(&surf->ui, stat_buf);
    if (st->eval_output[0])
        km_ui_label(&surf->ui, st->eval_output);
    km_ui_end_panel(&surf->ui);

    /* Right 3D / 2.5D Viewport */
    km_draw_rect(&surf->dl, view_r, km_color_rgb(20, 24, 34));
    km_draw_rect_lines(&surf->dl, view_r, 1.0f, km_color_rgb(66, 76, 98));

    float mx = (float)surf->input.mouse_x, my = (float)surf->input.mouse_y;
    if (km_rect_contains(view_r, mx, my) && surf->input.mouse_down[KM_MOUSE_LEFT]) {
        if (st->orbit_drag) {
            st->cam_yaw += (mx - st->last_mx) * 0.01f;
            st->cam_pitch += (my - st->last_my) * 0.01f;
        }
        st->orbit_drag = true;
        st->last_mx    = mx;
        st->last_my    = my;
    } else {
        st->orbit_drag = false;
    }

    km_draw_push_clip(&surf->dl, view_r);
    /* Grid lines */
    for (int g = -4; g <= 4; ++g) {
        float x0, y0, x1, y1;
        scene_project_pt(st, view_r, (float)g, -2.0f, -4.0f, &x0, &y0);
        scene_project_pt(st, view_r, (float)g, -2.0f, 4.0f, &x1, &y1);
        km_draw_line(&surf->dl, x0, y0, x1, y1, 1.0f, km_color_rgb(42, 49, 64));
        scene_project_pt(st, view_r, -4.0f, -2.0f, (float)g, &x0, &y0);
        scene_project_pt(st, view_r, 4.0f, -2.0f, (float)g, &x1, &y1);
        km_draw_line(&surf->dl, x0, y0, x1, y1, 1.0f, km_color_rgb(42, 49, 64));
    }

    /* Projected Entities */
    for (size_t i = 0; i < st->entity_count; ++i) {
        const StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;
        float px = 0.0f, py = 0.0f;
        scene_project_pt(st, view_r, e->x, e->y, e->z, &px, &py);
        float w = e->sx * st->cam_zoom * 0.7f;
        float h = e->sy * st->cam_zoom * 0.7f;
        if (w < 8.0f)
            w = 8.0f;
        if (h < 8.0f)
            h = 8.0f;
        KmColor col = km_color_rgba(e->r, e->g, e->b, e->a);
        if (strcmp(e->kind, "sphere") == 0) {
            float rad = w * 0.5f;
            km_draw_circle(&surf->dl, px, py, rad, col);
            km_draw_circle_lines(&surf->dl, px, py, rad, 1.5f, km_color_rgb(245, 250, 255));
        } else {
            KmRect er = {px - w * 0.5f, py - h * 0.5f, w, h};
            km_draw_rect(&surf->dl, er, col);
            km_draw_rect_lines(&surf->dl,
                               er,
                               ((int32_t)i == st->selected_idx) ? 2.0f : 1.0f,
                               ((int32_t)i == st->selected_idx) ? km_color_rgb(255, 225, 95)
                                                                : km_color_rgb(220, 232, 248));
        }
        km_draw_text(&surf->dl, e->name, px - w * 0.45f, py - h * 0.5f - 12.0f, 1.1f, km_color_rgb(215, 225, 240));
    }

    /* Optional hot-reloaded Texture swatch inside scene HUD */
    if (st->tex_preview_dirty && st->tex_preview_rgba && st->tex_preview_w > 0u && st->tex_preview_h > 0u) {
        st->tex_preview_id = km_pane_surface_stage_texture_rgba8(
            surf, &st->tex_preview_id, st->tex_preview_w, st->tex_preview_h, KM_FILTER_LINEAR, st->tex_preview_rgba);
        st->tex_preview_dirty = false;
    }
    if (st->tex_preview_id != 0u && view_r.w > 120.0f && view_r.h > 100.0f) {
        KmRect sw = {view_r.x + view_r.w - 64.0f, view_r.y + 8.0f, 56.0f, 56.0f};
        km_draw_texture_rect(&surf->dl, st->tex_preview_id, sw, km_color_rgb(255, 255, 255));
        km_draw_rect_lines(&surf->dl, sw, 1.0f, km_color_rgb(130, 175, 230));
    }

    char hud[192];
    snprintf(hud,
             sizeof(hud),
             "%s | t=%.2fs | %s",
             st->playing ? "PLAY" : "EDIT",
             (double)st->sim_time,
             st->hot_last_event);
    km_draw_text(&surf->dl, hud, view_r.x + 10.0f, view_r.y + view_r.h - 18.0f, 1.1f, km_color_rgb(175, 200, 235));
    km_draw_pop_clip(&surf->dl);
    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "%s (%zu entities)",
             st->playing ? "Playing" : "Paused",
             st->entity_count);
}

static const KmAppKernelVTable STUDIO_SCENE_VTABLE = {
    .name             = "scene",
    .display_name     = "Scene",
    .extension        = ".scene.dron",
    .thread_policy    = KM_KERNEL_THREAD_MAIN_ONLY,
    .create           = scene_create,
    .destroy          = scene_destroy,
    .open_file        = scene_open_file,
    .save_file        = scene_save_file,
    .serialize_dron   = scene_serialize,
    .deserialize_dron = scene_deserialize,
    .tick_and_draw    = scene_tick_and_draw,
    .on_asset_event   = scene_on_asset_event,
    .register_mcp     = nullptr,
    .register_scheme  = nullptr,
};

const KmAppKernelVTable* studio_scene_kernel_vtable(void) {
    return &STUDIO_SCENE_VTABLE;
}
