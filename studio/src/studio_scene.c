#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_scene.h>
#include <summa/dron/dron.h>
#include "studio_scene_internal.h"

static const char* const STUDIO_STARTER_APP_SCM =
    "; Summa Studio - Live Komodo Application & Game Cartridge (800x600)\n"
    "; Stage transforms sync cleanly into the @scene:entity bindings below.\n"
    "\n"
    "; @scene:entity Floor box\n"
    "(define floor-x 400.0)\n"
    "(define floor-y 560.0)\n"
    "(define floor-w 760.0)\n"
    "(define floor-h 40.0)\n"
    "\n"
    "; @scene:entity PlatformA box\n"
    "(define platform-a-x 240.0)\n"
    "(define platform-a-y 420.0)\n"
    "(define platform-a-w 200.0)\n"
    "(define platform-a-h 24.0)\n"
    "\n"
    "; @scene:entity PlatformB box\n"
    "(define platform-b-x 560.0)\n"
    "(define platform-b-y 320.0)\n"
    "(define platform-b-w 200.0)\n"
    "(define platform-b-h 24.0)\n"
    "\n"
    "; @scene:entity Player sprite\n"
    "(define player-x 140.0)\n"
    "(define player-y 480.0)\n"
    "(define player-w 40.0)\n"
    "(define player-h 44.0)\n"
    "\n"
    "; @scene:entity Coin sphere\n"
    "(define coin-x 560.0)\n"
    "(define coin-y 268.0)\n"
    "(define coin-r 14.0)\n"
    "\n"
    "(define studio-tick 0)\n"
    "(define px player-x)\n"
    "(define py player-y)\n"
    "(define vx 0.0)\n"
    "(define vy 0.0)\n"
    "(define grounded #f)\n"
    "(define score 0)\n"
    "(define active-coin-x coin-x)\n"
    "(define active-coin-y coin-y)\n"
    "\n"
    "(define (km-init)\n"
    "  (km/seed 1)\n"
    "  (set! studio-tick 0)\n"
    "  (set! px player-x)\n"
    "  (set! py player-y)\n"
    "  (set! vx 0.0)\n"
    "  (set! vy 0.0)\n"
    "  (set! grounded #f)\n"
    "  (set! active-coin-x coin-x)\n"
    "  (set! active-coin-y coin-y)\n"
    "  (set! score 0))\n"
    "\n"
    "(define (draw-box cx cy w h r g b a)\n"
    "  (km/rect (- cx (* 0.5 w)) (- cy (* 0.5 h)) w h r g b a))\n"
    "\n"
    "(define (land-on cx cy pw ph)\n"
    "  (let ((top (- cy (* 0.5 ph)))\n"
    "        (half (* 0.5 pw))\n"
    "        (hw (* 0.5 player-w))\n"
    "        (hh (* 0.5 player-h)))\n"
    "    (when (and (> vy 0.0)\n"
    "               (> (+ px (- hw 2.0)) (- cx half))\n"
    "               (< (- px (- hw 2.0)) (+ cx half))\n"
    "               (>= (+ py hh) top)\n"
    "               (<= (- (+ py hh) (* vy 0.03)) (+ top 18.0)))\n"
    "      (set! py (- top hh))\n"
    "      (set! vy 0.0)\n"
    "      (set! grounded #t))))\n"
    "\n"
    "(define (km-update dt)\n"
    "  (set! studio-tick (+ studio-tick 1))\n"
    "  (let ((left (or (km/key-down? 97) (km/key-down? 128)))\n"
    "        (right (or (km/key-down? 100) (km/key-down? 129)))\n"
    "        (jump (or (km/key-pressed? 32) (km/key-pressed? 119) (km/key-pressed? 130))))\n"
    "    (set! vx (cond (left -240.0) (right 240.0) (else (* vx 0.8))))\n"
    "    (when (and jump grounded) (set! vy -520.0) (set! grounded #f))\n"
    "    (set! vy (+ vy (* 1150.0 dt)))\n"
    "    (let ((pad (+ (* 0.5 player-w) 4.0)))\n"
    "      (set! px (max pad (min (- 800.0 pad) (+ px (* vx dt))))))\n"
    "    (set! py (min 590.0 (+ py (* vy dt))))\n"
    "    (set! grounded #f)\n"
    "    (land-on floor-x floor-y floor-w floor-h)\n"
    "    (land-on platform-a-x platform-a-y platform-a-w platform-a-h)\n"
    "    (land-on platform-b-x platform-b-y platform-b-w platform-b-h)\n"
    "    (let ((dx (- px active-coin-x))\n"
    "          (dy (- py active-coin-y))\n"
    "          (hit (+ (* 0.5 player-w) coin-r 6.0)))\n"
    "      (when (< (+ (* dx dx) (* dy dy)) (* hit hit))\n"
    "        (set! score (+ score 1))\n"
    "        (set! active-coin-x (if (> active-coin-x 400.0) 240.0 coin-x))\n"
    "        (set! active-coin-y (if (= active-coin-x 240.0) 368.0 coin-y))))))\n"
    "\n"
    "(define (km-draw)\n"
    "  (km/clear 18 22 32 255)\n"
    "  (draw-box floor-x floor-y floor-w floor-h 66 76 96 255)\n"
    "  (draw-box platform-a-x platform-a-y platform-a-w platform-a-h 82 128 190 255)\n"
    "  (draw-box platform-b-x platform-b-y platform-b-w platform-b-h 82 128 190 255)\n"
    "  (km/circle active-coin-x (+ active-coin-y (* 5.0 (sin (* (km/time) 4.0)))) coin-r 255 210 80 255)\n"
    "  (draw-box px py player-w player-h 96 225 155 255)\n"
    "  (km/rect-lines (- px (* 0.5 player-w)) (- py (* 0.5 player-h)) player-w player-h 2.0 230 255 240 255)\n"
    "  (km/text \"WASD/Arrows: Move | Space/W: Jump\" 24.0 20.0 1.4 205 220 245 255)\n"
    "  (km/text (string-append \"Score: \" (number->string score)) 640.0 20.0 1.8 255 215 95 255))\n";

const char* studio_scene_starter_script(void) {
    return STUDIO_STARTER_APP_SCM;
}

static void scene_seed_defaults(StudioSceneState* st) {
    memset(st->entities, 0, sizeof(st->entities));
    st->entity_count = 0u;
    st->next_id      = 1u;
    st->selected_idx = 3; /* Select Player by default */
    studio_scene_add_entity(st, "Floor", "box", 400.0f, 560.0f, 0.0f, 760.0f, 40.0f, 1.0f, 66, 76, 96, 255, false, "");
    studio_scene_add_entity(
        st, "PlatformA", "box", 240.0f, 420.0f, 0.0f, 200.0f, 24.0f, 1.0f, 82, 128, 190, 255, false, "");
    studio_scene_add_entity(
        st, "PlatformB", "box", 560.0f, 320.0f, 0.0f, 200.0f, 24.0f, 1.0f, 82, 128, 190, 255, false, "");
    studio_scene_add_entity(
        st, "Player", "sprite", 140.0f, 480.0f, 0.0f, 40.0f, 44.0f, 1.0f, 96, 225, 155, 255, true, "sprite");
    studio_scene_add_entity(
        st, "Coin", "sphere", 560.0f, 268.0f, 0.0f, 28.0f, 28.0f, 1.0f, 255, 210, 80, 255, false, "material");
    studio_scene_record_sync_baseline(st);
}

static void* scene_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    StudioSceneState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->gravity_y    = 980.0f;
    st->playing      = false;
    st->selected_idx = 3;
    snprintf(st->file_path, sizeof(st->file_path), "scene.dron");
    snprintf(st->eval_expr, sizeof(st->eval_expr), "(+ studio-tick 40)");
    snprintf(st->hot_last_event, sizeof(st->hot_last_event), "Edit Stage -> Sync/Edit main.scm -> Hit Play");

    if (km_engine_init(&st->sim_eng, (uint32_t)STUDIO_STAGE_W, (uint32_t)STUDIO_STAGE_H, 1ULL)) {
        st->cart = km_cartridge_create(&st->sim_eng);
        if (st->cart) {
            char err[256] = {0};
            km_cartridge_load_cstr(st->cart, STUDIO_STARTER_APP_SCM, err, sizeof(err));
        }
    }

    scene_seed_defaults(st);
    return st;
}

static void scene_destroy(void* ptr) {
    StudioSceneState* st = ptr;
    if (!st)
        return;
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
    e->active    = true;
    e->id        = st->next_id++;
    e->parent_id = 0u;
    e->expanded  = true;
    snprintf(e->name, sizeof(e->name), "%.63s", (name && *name) ? name : "Entity");
    snprintf(e->kind, sizeof(e->kind), "%.23s", (kind && *kind) ? kind : "box");
    e->x            = x;
    e->y            = y;
    e->z            = z;
    e->sx           = sx > 4.0f ? sx : 40.0f;
    e->sy           = sy > 4.0f ? sy : 40.0f;
    e->sz           = sz > 0.1f ? sz : 1.0f;
    e->r            = r;
    e->g            = g;
    e->b            = b;
    e->a            = a;
    e->dynamic_body = dynamic_body;
    if (asset_ref && *asset_ref)
        snprintf(e->asset_ref, sizeof(e->asset_ref), "%.127s", asset_ref);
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
            if (sx > 2.0f)
                e->sx = sx;
            if (sy > 2.0f)
                e->sy = sy;
            if (sz > 0.1f)
                e->sz = sz;
            return true;
        }
    }
    return false;
}

int32_t studio_scene_find_index_by_id(const StudioSceneState* st, uint32_t id) {
    if (!st || id == 0u)
        return -1;
    for (size_t i = 0u; i < st->entity_count; ++i) {
        if (st->entities[i].active && st->entities[i].id == id)
            return (int32_t)i;
    }
    return -1;
}

bool studio_scene_is_ancestor(const StudioSceneState* st, uint32_t ancestor_id, uint32_t node_id) {
    if (!st || ancestor_id == 0u || node_id == 0u)
        return false;
    uint32_t cur = node_id;
    for (size_t depth = 0u; depth < STUDIO_SCENE_MAX_ENTITIES && cur != 0u; ++depth) {
        if (cur == ancestor_id)
            return true;
        int32_t idx = studio_scene_find_index_by_id(st, cur);
        if (idx < 0)
            break;
        cur = st->entities[idx].parent_id;
    }
    return false;
}

bool studio_scene_reparent_entity(StudioSceneState* st, uint32_t entity_id, uint32_t new_parent_id) {
    if (!st || entity_id == 0u || entity_id == new_parent_id)
        return false;
    int32_t idx = studio_scene_find_index_by_id(st, entity_id);
    if (idx < 0)
        return false;
    if (new_parent_id != 0u) {
        int32_t p_idx = studio_scene_find_index_by_id(st, new_parent_id);
        if (p_idx < 0)
            return false;
        if (studio_scene_is_ancestor(st, entity_id, new_parent_id))
            return false;
    }
    st->entities[idx].parent_id = new_parent_id;
    if (new_parent_id != 0u) {
        int32_t p_idx = studio_scene_find_index_by_id(st, new_parent_id);
        if (p_idx >= 0)
            st->entities[p_idx].expanded = true;
    }
    return true;
}

bool studio_scene_reorder_entity(StudioSceneState* st, size_t from_idx, size_t to_idx) {
    if (!st || from_idx >= st->entity_count || to_idx >= st->entity_count)
        return false;
    if (from_idx == to_idx)
        return true;

    uint32_t sel_id = 0u;
    if (st->selected_idx >= 0 && (size_t)st->selected_idx < st->entity_count)
        sel_id = st->entities[st->selected_idx].id;

    StudioSceneEntity tmp = st->entities[from_idx];
    if (from_idx < to_idx) {
        for (size_t i = from_idx; i < to_idx; ++i)
            st->entities[i] = st->entities[i + 1u];
    } else {
        for (size_t i = from_idx; i > to_idx; --i)
            st->entities[i] = st->entities[i - 1u];
    }
    st->entities[to_idx] = tmp;

    if (sel_id != 0u)
        st->selected_idx = studio_scene_find_index_by_id(st, sel_id);
    return true;
}

static void scene_translate_descendants(
    StudioSceneState* st, uint32_t parent_id, float dx, float dy, uint8_t* visited, size_t depth) {
    if (depth >= STUDIO_SCENE_MAX_ENTITIES)
        return;
    for (size_t i = 0u; i < st->entity_count; ++i) {
        if (visited[i] || !st->entities[i].active)
            continue;
        if (st->entities[i].parent_id == parent_id) {
            visited[i] = 1u;
            st->entities[i].x += dx;
            st->entities[i].y += dy;
            scene_translate_descendants(st, st->entities[i].id, dx, dy, visited, depth + 1u);
        }
    }
}

void studio_scene_translate_subtree(StudioSceneState* st, size_t root_idx, float dx, float dy) {
    if (!st || root_idx >= st->entity_count || !st->entities[root_idx].active)
        return;
    uint8_t visited[STUDIO_SCENE_MAX_ENTITIES] = {0};
    visited[root_idx]                          = 1u;
    st->entities[root_idx].x += dx;
    st->entities[root_idx].y += dy;
    scene_translate_descendants(st, st->entities[root_idx].id, dx, dy, visited, 1u);
}

bool studio_scene_screen_to_stage(const StudioSceneState* st, float sx, float sy, float* out_x, float* out_y) {
    if (!st || st->last_stage_rect.w <= 1.0f || st->last_stage_rect.h <= 1.0f)
        return false;
    if (!km_rect_contains(st->last_stage_rect, sx, sy))
        return false;
    float x_scale = st->last_stage_rect.w / (float)STUDIO_STAGE_W;
    float y_scale = st->last_stage_rect.h / (float)STUDIO_STAGE_H;
    if (out_x)
        *out_x = (sx - st->last_stage_rect.x) / x_scale;
    if (out_y)
        *out_y = (sy - st->last_stage_rect.y) / y_scale;
    return true;
}

int32_t studio_scene_hit_test_stage(const StudioSceneState* st, float stg_x, float stg_y) {
    if (!st)
        return -1;
    for (int32_t i = (int32_t)st->entity_count - 1; i >= 0; --i) {
        const StudioSceneEntity* e = &st->entities[i];
        if (!e->active)
            continue;
        if (fabsf(stg_x - e->x) <= e->sx * 0.5f && fabsf(stg_y - e->y) <= e->sy * 0.5f)
            return i;
    }
    return -1;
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

char* studio_scene_generate_script(const StudioSceneState* st, const char* app_name) {
    size_t cap = 65536u;
    char*  buf = malloc(cap);
    if (!buf)
        return nullptr;

    size_t                   player_idx = SIZE_MAX;
    size_t                   coin_idx   = SIZE_MAX;
    const StudioSceneEntity* player     = nullptr;
    const StudioSceneEntity* coin       = nullptr;
    if (st) {
        for (size_t i = 0; i < st->entity_count; ++i) {
            const StudioSceneEntity* e = &st->entities[i];
            if (!e->active)
                continue;
            if (!player && (strcmp(e->kind, "sprite") == 0 || strcmp(e->name, "Player") == 0)) {
                player     = e;
                player_idx = i;
            } else if (!coin && (strcmp(e->kind, "sphere") == 0 || strcmp(e->name, "Coin") == 0)) {
                coin     = e;
                coin_idx = i;
            }
        }
    }

    size_t used = 0u;
    used += (size_t)snprintf(buf + used,
                             cap - used,
                             "; Summa Studio - Live Platformer Cartridge (%.64s)\n"
                             "; Stage transforms sync cleanly into the @scene:entity bindings below.\n\n",
                             (app_name && *app_name) ? app_name : "SummaApp");

    char slugs[STUDIO_SCENE_MAX_ENTITIES][48];
    memset(slugs, 0, sizeof(slugs));
    if (st) {
        for (size_t i = 0; i < st->entity_count && used + 256u < cap; ++i) {
            const StudioSceneEntity* e = &st->entities[i];
            if (!e->active)
                continue;
            studio_scene_entity_slug(st, i, slugs[i], sizeof(slugs[i]));
            char sx_s[32], sy_s[32], sw_s[32], sh_s[32], sr_s[32];
            studio_scene_fmt_num(e->x, sx_s, sizeof(sx_s));
            studio_scene_fmt_num(e->y, sy_s, sizeof(sy_s));
            studio_scene_fmt_num(e->sx, sw_s, sizeof(sw_s));
            studio_scene_fmt_num(e->sy, sh_s, sizeof(sh_s));
            studio_scene_fmt_num(e->sx * 0.5f, sr_s, sizeof(sr_s));

            if (strcmp(e->kind, "sphere") == 0) {
                used += (size_t)snprintf(buf + used,
                                         cap - used,
                                         "; @scene:entity %s %s\n"
                                         "(define %s-x %s)\n"
                                         "(define %s-y %s)\n"
                                         "(define %s-r %s)\n\n",
                                         e->name,
                                         e->kind,
                                         slugs[i],
                                         sx_s,
                                         slugs[i],
                                         sy_s,
                                         slugs[i],
                                         sr_s);
            } else {
                used += (size_t)snprintf(buf + used,
                                         cap - used,
                                         "; @scene:entity %s %s\n"
                                         "(define %s-x %s)\n"
                                         "(define %s-y %s)\n"
                                         "(define %s-w %s)\n"
                                         "(define %s-h %s)\n\n",
                                         e->name,
                                         e->kind,
                                         slugs[i],
                                         sx_s,
                                         slugs[i],
                                         sy_s,
                                         slugs[i],
                                         sw_s,
                                         slugs[i],
                                         sh_s);
            }
        }
    }

    char px_expr[64] = "140.0";
    char py_expr[64] = "480.0";
    char pw_expr[64] = "40.0";
    char ph_expr[64] = "44.0";
    if (player && player_idx < STUDIO_SCENE_MAX_ENTITIES) {
        snprintf(px_expr, sizeof(px_expr), "%s-x", slugs[player_idx]);
        snprintf(py_expr, sizeof(py_expr), "%s-y", slugs[player_idx]);
        snprintf(pw_expr, sizeof(pw_expr), "%s-w", slugs[player_idx]);
        snprintf(ph_expr, sizeof(ph_expr), "%s-h", slugs[player_idx]);
    }
    uint8_t pr = player ? player->r : 96u;
    uint8_t pg = player ? player->g : 225u;
    uint8_t pb = player ? player->b : 155u;

    char cx_expr[64] = "560.0";
    char cy_expr[64] = "268.0";
    char cr_expr[64] = "14.0";
    if (coin && coin_idx < STUDIO_SCENE_MAX_ENTITIES) {
        snprintf(cx_expr, sizeof(cx_expr), "%s-x", slugs[coin_idx]);
        snprintf(cy_expr, sizeof(cy_expr), "%s-y", slugs[coin_idx]);
        snprintf(cr_expr, sizeof(cr_expr), "%s-r", slugs[coin_idx]);
    }
    uint8_t cr = coin ? coin->r : 255u;
    uint8_t cg = coin ? coin->g : 210u;
    uint8_t cb = coin ? coin->b : 80u;

    char grav_s[32];
    studio_scene_fmt_num((st && st->gravity_y > 100.0f) ? st->gravity_y : 1150.0f, grav_s, sizeof(grav_s));

    used += (size_t)snprintf(buf + used,
                             cap - used,
                             "(define studio-tick 0)\n"
                             "(define px %s)\n"
                             "(define py %s)\n"
                             "(define vx 0.0)\n"
                             "(define vy 0.0)\n"
                             "(define grounded #f)\n"
                             "(define score 0)\n"
                             "(define active-coin-x %s)\n"
                             "(define active-coin-y %s)\n"
                             "\n"
                             "(define (km-init)\n"
                             "  (km/seed 1)\n"
                             "  (set! studio-tick 0)\n"
                             "  (set! px %s)\n"
                             "  (set! py %s)\n"
                             "  (set! vx 0.0)\n"
                             "  (set! vy 0.0)\n"
                             "  (set! grounded #f)\n"
                             "  (set! active-coin-x %s)\n"
                             "  (set! active-coin-y %s)\n"
                             "  (set! score 0))\n"
                             "\n"
                             "(define (draw-box cx cy w h r g b a)\n"
                             "  (km/rect (- cx (* 0.5 w)) (- cy (* 0.5 h)) w h r g b a))\n"
                             "\n"
                             "(define (land-on cx cy pw ph)\n"
                             "  (let ((top (- cy (* 0.5 ph)))\n"
                             "        (half (* 0.5 pw))\n"
                             "        (hw (* 0.5 %s))\n"
                             "        (hh (* 0.5 %s)))\n"
                             "    (when (and (> vy 0.0)\n"
                             "               (> (+ px (- hw 2.0)) (- cx half))\n"
                             "               (< (- px (- hw 2.0)) (+ cx half))\n"
                             "               (>= (+ py hh) top)\n"
                             "               (<= (- (+ py hh) (* vy 0.03)) (+ top 18.0)))\n"
                             "      (set! py (- top hh))\n"
                             "      (set! vy 0.0)\n"
                             "      (set! grounded #t))))\n"
                             "\n"
                             "(define (km-update dt)\n"
                             "  (set! studio-tick (+ studio-tick 1))\n"
                             "  (let ((left (or (km/key-down? 97) (km/key-down? 128)))\n"
                             "        (right (or (km/key-down? 100) (km/key-down? 129)))\n"
                             "        (jump (or (km/key-pressed? 32) (km/key-pressed? 119) (km/key-pressed? 130))))\n"
                             "    (set! vx (cond (left -240.0) (right 240.0) (else (* vx 0.8))))\n"
                             "    (when (and jump grounded) (set! vy -520.0) (set! grounded #f))\n"
                             "    (set! vy (+ vy (* %s dt)))\n"
                             "    (let ((pad (+ (* 0.5 %s) 4.0)))\n"
                             "      (set! px (max pad (min (- 800.0 pad) (+ px (* vx dt))))))\n"
                             "    (set! py (min 590.0 (+ py (* vy dt))))\n"
                             "    (set! grounded #f)\n",
                             px_expr,
                             py_expr,
                             cx_expr,
                             cy_expr,
                             px_expr,
                             py_expr,
                             cx_expr,
                             cy_expr,
                             pw_expr,
                             ph_expr,
                             grav_s,
                             pw_expr);

    if (st) {
        for (size_t i = 0; i < st->entity_count && used + 192u < cap; ++i) {
            const StudioSceneEntity* e = &st->entities[i];
            if (!e->active || e == player || e == coin)
                continue;
            if (strcmp(e->kind, "sphere") != 0) {
                used += (size_t)snprintf(buf + used,
                                         cap - used,
                                         "    (land-on %s-x %s-y %s-w %s-h)\n",
                                         slugs[i],
                                         slugs[i],
                                         slugs[i],
                                         slugs[i]);
            }
        }
    }

    used += (size_t)snprintf(buf + used,
                             cap - used,
                             "    (let ((dx (- px active-coin-x))\n"
                             "          (dy (- py active-coin-y))\n"
                             "          (hit (+ (* 0.5 %s) %s 6.0)))\n"
                             "      (when (< (+ (* dx dx) (* dy dy)) (* hit hit))\n"
                             "        (set! score (+ score 1))\n"
                             "        (set! active-coin-x (if (> active-coin-x 400.0) 240.0 %s))\n"
                             "        (set! active-coin-y (if (= active-coin-x 240.0) 368.0 %s))))))\n"
                             "\n"
                             "(define (km-draw)\n"
                             "  (km/clear 18 22 32 255)\n",
                             pw_expr,
                             cr_expr,
                             cx_expr,
                             cy_expr);

    if (st) {
        for (size_t i = 0; i < st->entity_count && used + 256u < cap; ++i) {
            const StudioSceneEntity* e = &st->entities[i];
            if (!e->active || e == player || e == coin)
                continue;
            if (strcmp(e->kind, "sphere") == 0) {
                used += (size_t)snprintf(buf + used,
                                         cap - used,
                                         "  (km/circle %s-x %s-y %s-r %u %u %u %u)\n",
                                         slugs[i],
                                         slugs[i],
                                         slugs[i],
                                         (unsigned)e->r,
                                         (unsigned)e->g,
                                         (unsigned)e->b,
                                         (unsigned)e->a);
            } else {
                used += (size_t)snprintf(buf + used,
                                         cap - used,
                                         "  (draw-box %s-x %s-y %s-w %s-h %u %u %u %u)\n",
                                         slugs[i],
                                         slugs[i],
                                         slugs[i],
                                         slugs[i],
                                         (unsigned)e->r,
                                         (unsigned)e->g,
                                         (unsigned)e->b,
                                         (unsigned)e->a);
            }
        }
    }

    used += (size_t)snprintf(
        buf + used,
        cap - used,
        "  (km/circle active-coin-x (+ active-coin-y (* 5.0 (sin (* (km/time) 4.0)))) %s %u %u %u 255)\n"
        "  (draw-box px py %s %s %u %u %u 255)\n"
        "  (km/rect-lines (- px (* 0.5 %s)) (- py (* 0.5 %s)) %s %s 2.0 230 255 240 255)\n"
        "  (km/text \"WASD/Arrows: Move | Space/W: Jump\" 24.0 20.0 1.4 205 220 245 255)\n"
        "  (km/text (string-append \"Score: \" (number->string score)) 640.0 20.0 1.8 255 215 95 255))\n",
        cr_expr,
        (unsigned)cr,
        (unsigned)cg,
        (unsigned)cb,
        pw_expr,
        ph_expr,
        (unsigned)pr,
        (unsigned)pg,
        (unsigned)pb,
        pw_expr,
        ph_expr,
        pw_expr,
        ph_expr);
    (void)used;
    return buf;
}

bool studio_scene_start_play(StudioSceneState* st, const char* scm_src_or_null) {
    if (!st)
        return false;
    if (!st->has_play_frame) {
        memcpy(st->edit_snapshot, st->entities, sizeof(st->entities));
        st->edit_snapshot_count = st->entity_count;
        st->has_edit_snapshot   = true;
    }

    st->step_count     = 0u;
    st->sim_time       = 0.0f;
    st->runtime_err[0] = '\0';
    st->has_play_frame = true;

    if (st->cart) {
        km_cartridge_destroy(st->cart);
        st->cart = nullptr;
    }
    st->cart = km_cartridge_create(&st->sim_eng);
    if (!st->cart) {
        snprintf(st->runtime_err, sizeof(st->runtime_err), "failed creating Komodo cartridge");
        st->playing = false;
        return false;
    }

    char*       generated = nullptr;
    const char* src       = scm_src_or_null;
    if (!src || !*src) {
        generated = studio_scene_generate_script(st, "SummaApp");
        src       = generated ? generated : STUDIO_STARTER_APP_SCM;
    }

    bool ok = km_cartridge_load_cstr(st->cart, src, st->runtime_err, sizeof(st->runtime_err));
    free(generated);
    st->playing = ok;
    return ok;
}

void studio_scene_stop_play(StudioSceneState* st) {
    if (!st)
        return;
    st->playing        = false;
    st->has_play_frame = false;
    st->runtime_err[0] = '\0';
    if (st->has_edit_snapshot) {
        memcpy(st->entities, st->edit_snapshot, sizeof(st->entities));
        st->entity_count      = st->edit_snapshot_count;
        st->has_edit_snapshot = false;
        if (st->selected_idx >= (int32_t)st->entity_count)
            st->selected_idx = (int32_t)st->entity_count - 1;
    }
}

void studio_scene_step_sim(StudioSceneState* st, float dt, bool rasterize) {
    if (!st)
        return;
    float clamped = (dt > 0.001f && dt < 0.05f) ? dt : (1.0f / 60.0f);
    st->sim_time += clamped;
    st->step_count++;

    if (st->cart && !st->runtime_err[0]) {
        if (!km_cartridge_step(st->cart, clamped, rasterize, st->runtime_err, sizeof(st->runtime_err))) {
            st->playing = false;
        }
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
        summa_dron_map_set(&em, summa_dron_make_keyword("parent-id"), summa_dron_make_int((int64_t)e->parent_id));
        summa_dron_map_set(&em, summa_dron_make_keyword("expanded"), summa_dron_make_bool(e->expanded));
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

    st->gravity_y = dron_float_or(m, "gravity-y", 980.0f);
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
            bool    dyn   = (dv && dv->type == SummaDronBool) ? dv->as.boolean : false;
            int32_t added = studio_scene_add_entity(st,
                                                    nm,
                                                    kd,
                                                    dron_float_or(em, "x", 400.0f),
                                                    dron_float_or(em, "y", 300.0f),
                                                    dron_float_or(em, "z", 0.0f),
                                                    dron_float_or(em, "sx", 48.0f),
                                                    dron_float_or(em, "sy", 48.0f),
                                                    dron_float_or(em, "sz", 1.0f),
                                                    (uint8_t)dron_int_or(em, "r", 120),
                                                    (uint8_t)dron_int_or(em, "g", 180),
                                                    (uint8_t)dron_int_or(em, "b", 240),
                                                    (uint8_t)dron_int_or(em, "a", 255),
                                                    dyn,
                                                    as);
            if (added >= 0) {
                int64_t eid = dron_int_or(em, "id", 0);
                int64_t pid = dron_int_or(em, "parent-id", 0);
                if (eid > 0) {
                    st->entities[added].id = (uint32_t)eid;
                    if (st->next_id <= (uint32_t)eid)
                        st->next_id = (uint32_t)eid + 1u;
                }
                st->entities[added].parent_id = (pid > 0) ? (uint32_t)pid : 0u;
                const SummaDron* exv          = summa_dron_map_get_keyword(em, "expanded");
                st->entities[added].expanded  = (exv && exv->type == SummaDronBool) ? exv->as.boolean : true;
            }
        }
    }
    if (st->entity_count == 0u)
        scene_seed_defaults(st);
    studio_scene_record_sync_baseline(st);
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
    else if (strcmp(kind, "daw") == 0 || strcmp(kind, "song") == 0)
        st->hot_daw_ver = version;

    snprintf(st->hot_last_event,
             sizeof(st->hot_last_event),
             "Hot-reload %s (%s) v%llu",
             kind,
             name ? name : "-",
             (unsigned long long)version);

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

static KmRect scene_fit_stage_rect(KmRect view_r) {
    float pad = 12.0f;
    float aw  = view_r.w - pad * 2.0f;
    float ah  = view_r.h - pad * 2.0f - 22.0f;
    if (aw < 64.0f)
        aw = 64.0f;
    if (ah < 48.0f)
        ah = 48.0f;
    float target_ratio = (float)STUDIO_STAGE_W / (float)STUDIO_STAGE_H;
    float w            = aw;
    float h            = w / target_ratio;
    if (h > ah) {
        h = ah;
        w = h * target_ratio;
    }
    return (KmRect){
        view_r.x + (view_r.w - w) * 0.5f,
        view_r.y + pad + (ah - h) * 0.5f,
        w,
        h,
    };
}

static void
scene_draw_label_text(const KmPaneSurface* surf, const char* text, float x, float y, float scale, KmColor col) {
    if (!surf || !text || !*text)
        return;
    KmDrawList* dl = (KmDrawList*)&surf->dl;
    if (surf->ui.theme.font_id != 0u)
        km_draw_text_font(dl, surf->ui.theme.font_id, text, x, y, col);
    else
        km_draw_text(dl, text, x, y, scale, col);
}

void studio_scene_delete_selected(StudioSceneState* st) {
    if (!st || st->selected_idx < 0 || (size_t)st->selected_idx >= st->entity_count)
        return;
    size_t   idx     = (size_t)st->selected_idx;
    uint32_t del_id  = st->entities[idx].id;
    uint32_t del_par = st->entities[idx].parent_id;
    for (size_t i = 0u; i < st->entity_count; ++i) {
        if (i != idx && st->entities[i].active && st->entities[i].parent_id == del_id)
            st->entities[i].parent_id = del_par;
    }
    for (size_t i = idx; i + 1u < st->entity_count; ++i)
        st->entities[i] = st->entities[i + 1u];
    if (st->entity_count > 0u) {
        st->entity_count--;
        memset(&st->entities[st->entity_count], 0, sizeof(StudioSceneEntity));
    }
    if (st->entity_count == 0u)
        st->selected_idx = -1;
    else if (st->selected_idx >= (int32_t)st->entity_count)
        st->selected_idx = (int32_t)st->entity_count - 1;
}

void studio_scene_duplicate_selected(StudioSceneState* st) {
    if (!st || st->selected_idx < 0 || (size_t)st->selected_idx >= st->entity_count ||
        st->entity_count >= STUDIO_SCENE_MAX_ENTITIES)
        return;
    StudioSceneEntity src = st->entities[st->selected_idx];
    char              nm[64];
    snprintf(nm, sizeof(nm), "%.48s_%u", src.name, (unsigned)st->next_id);
    float nx = src.x + 28.0f;
    float ny = src.y - 24.0f;
    if (nx > (float)STUDIO_STAGE_W - 20.0f)
        nx = src.x - 28.0f;
    if (ny < 20.0f)
        ny = src.y + 24.0f;
    int32_t new_idx = studio_scene_add_entity(st,
                                              nm,
                                              src.kind,
                                              nx,
                                              ny,
                                              src.z,
                                              src.sx,
                                              src.sy,
                                              src.sz,
                                              src.r,
                                              src.g,
                                              src.b,
                                              src.a,
                                              src.dynamic_body,
                                              src.asset_ref);
    if (new_idx >= 0) {
        st->entities[new_idx].parent_id = src.parent_id;
        st->selected_idx                = new_idx;
    }
}

static void scene_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    StudioSceneState* st = ptr;
    if (!st || !surf)
        return;

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 25));

    float  bar_h  = 32.0f;
    KmRect bar_r  = {vp.x + 4.0f, vp.y + 4.0f, vp.w - 8.0f, bar_h};
    KmRect view_r = {vp.x + 4.0f, vp.y + bar_h + 6.0f, vp.w - 8.0f, vp.h - bar_h - 10.0f};
    if (view_r.h < 64.0f)
        view_r.h = 64.0f;
    KmRect stage_r      = scene_fit_stage_rect(view_r);
    st->last_stage_rect = stage_r;

    bool live_mode = st->playing || st->has_play_frame;

    /* ── Compact Top Stage Toolbar Strip (Inspector & Hierarchy live in Hierarchy panel) ── */
    km_draw_rect(&surf->dl, bar_r, km_color_rgb(24, 28, 37));
    km_draw_rect_lines(&surf->dl, bar_r, 1.0f, km_color_rgb(50, 58, 76));

    float saved_pad        = surf->ui.theme.padding;
    float saved_sp         = surf->ui.theme.spacing;
    surf->ui.theme.padding = 4.0f;
    surf->ui.theme.spacing = 4.0f;
    surf->ui.panel_rect    = bar_r;
    surf->ui.in_panel      = false;
    surf->ui.cursor_x      = bar_r.x + 4.0f;
    surf->ui.cursor_y      = bar_r.y + 4.0f;
    surf->ui.row_height    = 24.0f;
    surf->ui.row_cols      = 8;
    surf->ui.row_col_idx   = 0;

    if (km_ui_button(&surf->ui, "sc_play", st->playing ? "Stop" : (st->has_play_frame ? "Resume" : "Play"))) {
        st->play_toggle_requested = true;
    }
    if (km_ui_button(&surf->ui, "sc_step", "Step")) {
        st->step_once_requested = true;
    }
    if (live_mode) {
        if (km_ui_button(&surf->ui, "sc_stop_edit", "Edit")) {
            studio_scene_stop_play(st);
        }
    } else {
        if (km_ui_button(&surf->ui, "sc_snap", st->snap_grid ? "Snap:20" : "Snap:Off")) {
            st->snap_grid = !st->snap_grid;
        }
    }
    if (km_ui_button(&surf->ui, "sc_sync", "-> Bred")) {
        st->sync_to_bred_requested = true;
    }
    if (km_ui_button_disabled(&surf->ui, "sc_addb", "+Box", live_mode)) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Box%u", (unsigned)st->next_id);
        st->selected_idx = studio_scene_add_entity(
            st, nm, "box", 400.0f, 200.0f, 0.0f, 72.0f, 44.0f, 1.0f, 110, 200, 255, 255, true, "");
    }
    if (km_ui_button_disabled(&surf->ui, "sc_adds", "+Circle", live_mode)) {
        char nm[32];
        snprintf(nm, sizeof(nm), "Orb%u", (unsigned)st->next_id);
        st->selected_idx = studio_scene_add_entity(
            st, nm, "sphere", 400.0f, 200.0f, 0.0f, 36.0f, 36.0f, 1.0f, 255, 190, 90, 255, true, "");
    }
    if (km_ui_button(&surf->ui, "sc_insp", "Hierarchy")) {
        st->open_inspector_requested = true;
    }
    const char* mode_lbl =
        st->runtime_err[0] ? "ERROR" : (st->playing ? "PLAYING" : (st->has_play_frame ? "PAUSED" : "EDIT STAGE"));
    km_ui_label(&surf->ui, mode_lbl);

    surf->ui.in_panel      = false;
    surf->ui.theme.padding = saved_pad;
    surf->ui.theme.spacing = saved_sp;

    /* ── Full Center Stage Viewport: Live Cartridge Playback OR Interactive 800x600 2D Stage Editor ── */
    km_draw_rect(&surf->dl, view_r, km_color_rgb(18, 21, 29));
    KmColor border_col =
        st->runtime_err[0]
            ? km_color_rgb(230, 82, 88)
            : (st->playing ? km_color_rgb(76, 208, 128)
                           : (st->has_play_frame ? km_color_rgb(235, 190, 90) : km_color_rgb(66, 76, 98)));
    km_draw_rect_lines(&surf->dl, view_r, 1.5f, border_col);

    km_draw_push_clip(&surf->dl, view_r);

    if (live_mode) {
        /* Only forward keyboard if REPL does not hold focus, and mouse only inside stage_r */
        if (surf->ui.focus_id == 0u) {
            st->sim_eng.input = surf->input;
        } else {
            memset(&st->sim_eng.input, 0, sizeof(st->sim_eng.input));
            st->sim_eng.input.mouse_x = surf->input.mouse_x;
            st->sim_eng.input.mouse_y = surf->input.mouse_y;
        }
        if (!km_rect_contains(stage_r, surf->input.mouse_x, surf->input.mouse_y)) {
            memset(st->sim_eng.input.mouse_down, 0, sizeof(st->sim_eng.input.mouse_down));
            memset(st->sim_eng.input.mouse_pressed, 0, sizeof(st->sim_eng.input.mouse_pressed));
            memset(st->sim_eng.input.mouse_released, 0, sizeof(st->sim_eng.input.mouse_released));
            st->sim_eng.input.scroll_y = 0.0f;
        }
        if (stage_r.w > 1.0f && stage_r.h > 1.0f) {
            st->sim_eng.input.mouse_x = (surf->input.mouse_x - stage_r.x) * ((float)STUDIO_STAGE_W / stage_r.w);
            st->sim_eng.input.mouse_y = (surf->input.mouse_y - stage_r.y) * ((float)STUDIO_STAGE_H / stage_r.h);
        }
        if (st->playing && !st->runtime_err[0]) {
            studio_scene_step_sim(st, dt, true);
        }

        if (st->sim_eng.fb.pixels) {
            st->play_fb_tex = km_pane_surface_stage_texture_rgba8(surf,
                                                                  &st->play_fb_tex,
                                                                  st->sim_eng.width,
                                                                  st->sim_eng.height,
                                                                  KM_FILTER_LINEAR,
                                                                  st->sim_eng.fb.pixels);
        }
        if (st->play_fb_tex != 0u) {
            km_draw_texture_rect(&surf->dl, st->play_fb_tex, stage_r, km_color_rgb(255, 255, 255));
        } else {
            km_draw_rect(&surf->dl, stage_r, km_color_rgb(18, 22, 32));
        }
        km_draw_rect_lines(&surf->dl, stage_r, 1.5f, border_col);
        if (st->runtime_err[0]) {
            KmRect eb = {stage_r.x + 8.0f, stage_r.y + 8.0f, stage_r.w - 16.0f, 54.0f};
            km_draw_rect(&surf->dl, eb, km_color_rgba(110, 24, 30, 238));
            km_draw_rect_lines(&surf->dl, eb, 1.5f, km_color_rgb(245, 108, 114));
            scene_draw_label_text(
                surf, "SCHEME ERROR (paused):", eb.x + 8.0f, eb.y + 6.0f, 1.1f, km_color_rgb(255, 200, 200));
            scene_draw_label_text(surf, st->runtime_err, eb.x + 8.0f, eb.y + 26.0f, 1.0f, km_color_rgb(255, 238, 238));
        }
        char hud[192];
        snprintf(hud,
                 sizeof(hud),
                 "%s main.scm | t=%.2fs (%llu frames)",
                 st->runtime_err[0] ? "ERROR" : (st->playing ? "LIVE PLAY" : "PAUSED"),
                 (double)st->sim_time,
                 (unsigned long long)st->step_count);
        scene_draw_label_text(surf,
                              hud,
                              view_r.x + 10.0f,
                              view_r.y + view_r.h - 20.0f,
                              1.05f,
                              st->runtime_err[0]
                                  ? km_color_rgb(255, 165, 170)
                                  : (st->playing ? km_color_rgb(132, 235, 170) : km_color_rgb(240, 205, 120)));
    } else {
        /* 800x600 Stage backdrop & 40px Grid */
        km_draw_rect(&surf->dl, stage_r, km_color_rgb(18, 22, 32));
        km_draw_rect_lines(&surf->dl, stage_r, 1.0f, km_color_rgb(80, 94, 122));

        float sx_scale = stage_r.w / (float)STUDIO_STAGE_W;
        float sy_scale = stage_r.h / (float)STUDIO_STAGE_H;

        for (int gx = 40; gx < STUDIO_STAGE_W; gx += 40) {
            float x = stage_r.x + (float)gx * sx_scale;
            km_draw_line(&surf->dl, x, stage_r.y, x, stage_r.y + stage_r.h, 1.0f, km_color_rgb(28, 34, 46));
        }
        for (int gy = 40; gy < STUDIO_STAGE_H; gy += 40) {
            float y = stage_r.y + (float)gy * sy_scale;
            km_draw_line(&surf->dl, stage_r.x, y, stage_r.x + stage_r.w, y, 1.0f, km_color_rgb(28, 34, 46));
        }

        /* Mouse select + drag entity directly in 800x600 stage space */
        float mx     = surf->input.mouse_x;
        float my     = surf->input.mouse_y;
        float stg_mx = (stage_r.w > 1.0f) ? (mx - stage_r.x) / sx_scale : 0.0f;
        float stg_my = (stage_r.h > 1.0f) ? (my - stage_r.y) / sy_scale : 0.0f;

        if (surf->input.mouse_pressed[KM_MOUSE_LEFT] && km_rect_contains(stage_r, mx, my)) {
            int32_t hit = -1;
            for (int32_t i = (int32_t)st->entity_count - 1; i >= 0; --i) {
                const StudioSceneEntity* e = &st->entities[i];
                if (!e->active)
                    continue;
                if (fabsf(stg_mx - e->x) <= e->sx * 0.5f && fabsf(stg_my - e->y) <= e->sy * 0.5f) {
                    hit = i;
                    break;
                }
            }
            st->selected_idx = hit;
            if (hit >= 0) {
                st->drag_entity = true;
                st->drag_off_x  = stg_mx - st->entities[hit].x;
                st->drag_off_y  = stg_my - st->entities[hit].y;
            }
        }
        if (st->drag_entity) {
            if (!surf->input.mouse_down[KM_MOUSE_LEFT] || st->selected_idx < 0 ||
                (size_t)st->selected_idx >= st->entity_count) {
                st->drag_entity = false;
            } else {
                StudioSceneEntity* e  = &st->entities[st->selected_idx];
                float              nx = stg_mx - st->drag_off_x;
                float              ny = stg_my - st->drag_off_y;
                if (st->snap_grid) {
                    nx = floorf(nx / 20.0f + 0.5f) * 20.0f;
                    ny = floorf(ny / 20.0f + 0.5f) * 20.0f;
                }
                if (nx < 0.0f)
                    nx = 0.0f;
                if (nx > (float)STUDIO_STAGE_W)
                    nx = (float)STUDIO_STAGE_W;
                if (ny < 0.0f)
                    ny = 0.0f;
                if (ny > (float)STUDIO_STAGE_H)
                    ny = (float)STUDIO_STAGE_H;
                studio_scene_translate_subtree(st, (size_t)st->selected_idx, nx - e->x, ny - e->y);
            }
        }

        /* Draw stage entities */
        for (size_t i = 0; i < st->entity_count; ++i) {
            const StudioSceneEntity* e = &st->entities[i];
            if (!e->active)
                continue;
            float   cx  = stage_r.x + e->x * sx_scale;
            float   cy  = stage_r.y + e->y * sy_scale;
            float   w   = e->sx * sx_scale;
            float   h   = e->sy * sy_scale;
            KmColor col = km_color_rgba(e->r, e->g, e->b, e->a);
            bool    sel = ((int32_t)i == st->selected_idx);

            if (strcmp(e->kind, "sphere") == 0) {
                float rad = (w < h ? w : h) * 0.5f;
                km_draw_circle(&surf->dl, cx, cy, rad, col);
                km_draw_circle_lines(&surf->dl,
                                     cx,
                                     cy,
                                     rad,
                                     sel ? 2.0f : 1.0f,
                                     sel ? km_color_rgb(255, 228, 95) : km_color_rgb(220, 232, 248));
            } else {
                KmRect er = {cx - w * 0.5f, cy - h * 0.5f, w, h};
                km_draw_rect(&surf->dl, er, col);
                km_draw_rect_lines(
                    &surf->dl, er, sel ? 2.0f : 1.0f, sel ? km_color_rgb(255, 228, 95) : km_color_rgb(220, 232, 248));
            }
            float lx = cx - w * 0.45f;
            float ly = (strcmp(e->name, "PlatformB") == 0 || (h >= 24.0f && w >= 120.0f)) ? (cy + h * 0.5f + 2.0f)
                                                                                          : (cy - h * 0.5f - 15.0f);
            if (lx < stage_r.x + 3.0f)
                lx = stage_r.x + 3.0f;
            if (lx > stage_r.x + stage_r.w - 64.0f)
                lx = stage_r.x + stage_r.w - 64.0f;
            if (ly < stage_r.y + 3.0f)
                ly = stage_r.y + 3.0f;
            if (ly > stage_r.y + stage_r.h - 16.0f)
                ly = cy - h * 0.5f - 15.0f;
            scene_draw_label_text(surf, e->name, lx, ly, 1.05f, km_color_rgb(218, 228, 244));
        }

        /* Hot-reloaded texture preview thumbnail */
        if (st->tex_preview_dirty && st->tex_preview_rgba && st->tex_preview_w > 0u && st->tex_preview_h > 0u) {
            st->tex_preview_id    = km_pane_surface_stage_texture_rgba8(surf,
                                                                        &st->tex_preview_id,
                                                                        st->tex_preview_w,
                                                                        st->tex_preview_h,
                                                                        KM_FILTER_LINEAR,
                                                                        st->tex_preview_rgba);
            st->tex_preview_dirty = false;
        }
        if (st->tex_preview_id != 0u && stage_r.w > 120.0f && stage_r.h > 100.0f) {
            KmRect sw = {stage_r.x + stage_r.w - 64.0f, stage_r.y + 8.0f, 52.0f, 52.0f};
            km_draw_texture_rect(&surf->dl, st->tex_preview_id, sw, km_color_rgb(255, 255, 255));
            km_draw_rect_lines(&surf->dl, sw, 1.0f, km_color_rgb(130, 175, 230));
            scene_draw_label_text(surf, "MatTex", sw.x + 4.0f, sw.y + sw.h + 2.0f, 0.9f, km_color_rgb(156, 188, 226));
        }

        const char* foot = (view_r.w < 380.0f) ? "EDIT (800x600) | Drag | F5 Play"
                                               : "EDIT STAGE (800x600) | Drag entities | Play runs main.scm";
        scene_draw_label_text(
            surf, foot, view_r.x + 10.0f, view_r.y + view_r.h - 20.0f, 1.05f, km_color_rgb(175, 200, 235));
    }

    km_draw_pop_clip(&surf->dl);
    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "%s (%zu entities)",
             st->playing ? "Playing" : (st->has_play_frame ? "Paused" : "Edit Stage"),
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
