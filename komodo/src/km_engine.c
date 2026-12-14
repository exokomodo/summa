#define SUMMA_DRON_IMPLEMENTATION
#include <komodo/km_engine.h>
#include <stdlib.h>
#include <string.h>

bool km_engine_init(KmEngine* eng, uint32_t width, uint32_t height, uint64_t seed) {
    if (!eng || width == 0 || height == 0)
        return false;
    memset(eng, 0, sizeof(*eng));
    eng->width  = width;
    eng->height = height;
    eng->seed   = seed;
    eng->dt     = 1.0f / 60.0f;
    eng->rng    = km_rng_seed(seed);
    km_draw_init(&eng->draw);
    km_ui_init(&eng->ui);
    if (!km_fb_init(&eng->fb, width, height)) {
        km_draw_free(&eng->draw);
        return false;
    }
    eng->world_state = summa_dron_make_map();
    return true;
}

void km_engine_free(KmEngine* eng) {
    if (!eng)
        return;
    km_draw_free(&eng->draw);
    km_fb_free(&eng->fb);
    summa_dron_free(&eng->world_state);
    memset(eng, 0, sizeof(*eng));
}

void km_engine_reset_seed(KmEngine* eng, uint64_t seed) {
    if (!eng)
        return;
    eng->seed    = seed;
    eng->frame   = 0;
    eng->elapsed = 0.0;
    eng->rng     = km_rng_seed(seed);
}

void km_engine_resize(KmEngine* eng, uint32_t width, uint32_t height) {
    if (!eng || width == 0 || height == 0)
        return;
    eng->width  = width;
    eng->height = height;
    km_fb_resize(&eng->fb, width, height);
}

void km_engine_begin_step(KmEngine* eng, float dt) {
    if (!eng)
        return;
    eng->dt = dt;
    if (!eng->paused) {
        eng->frame++;
        eng->elapsed += (double)dt;
    }
    km_draw_reset(&eng->draw);
    km_ui_begin(&eng->ui, &eng->draw, &eng->input);
}

void km_engine_end_step(KmEngine* eng, bool rasterize) {
    if (!eng)
        return;
    km_ui_end(&eng->ui);
    if (rasterize) {
        km_raster_draw_list(&eng->fb, &eng->draw);
    }
    km_input_begin_frame(&eng->input);
}

bool km_engine_step(KmEngine* eng, float dt, bool rasterize) {
    if (!eng || eng->quit_requested)
        return false;
    km_engine_begin_step(eng, dt);
    if (!eng->paused && eng->on_update) {
        eng->on_update(eng, dt, eng->callback_userdata);
    }
    if (eng->on_draw) {
        eng->on_draw(eng, dt, eng->callback_userdata);
    }
    km_engine_end_step(eng, rasterize);
    return !eng->quit_requested;
}

void km_engine_inject_mouse(KmEngine* eng, float x, float y, int button, bool down) {
    if (!eng)
        return;
    eng->input.mouse_dx += x - eng->input.mouse_x;
    eng->input.mouse_dy += y - eng->input.mouse_y;
    eng->input.mouse_x = x;
    eng->input.mouse_y = y;
    if (button >= 0 && button < KM_MOUSE_BUTTON_COUNT) {
        bool was = eng->input.mouse_down[button];
        if (down && !was)
            eng->input.mouse_pressed[button] = true;
        if (!down && was)
            eng->input.mouse_released[button] = true;
        eng->input.mouse_down[button] = down;
    }
}

void km_engine_inject_key(KmEngine* eng, int key, bool down) {
    if (!eng || key < 0 || key >= KM_KEY_COUNT)
        return;
    bool was = eng->input.keys_down[key];
    if (down && !was)
        eng->input.keys_pressed[key] = true;
    if (!down && was)
        eng->input.keys_released[key] = true;
    eng->input.keys_down[key] = down;
}

void km_engine_inject_text(KmEngine* eng, const char* text) {
    if (!eng || !text)
        return;
    km_input_push_text(&eng->input, text);
}

bool km_engine_set_state(KmEngine* eng, const char* key, SummaDron val) {
    if (!eng || !key) {
        summa_dron_free(&val);
        return false;
    }
    if (eng->world_state.type != SummaDronMap) {
        summa_dron_free(&eng->world_state);
        eng->world_state = summa_dron_make_map();
    }
    return summa_dron_map_set(&eng->world_state, summa_dron_make_keyword(key), val);
}

const SummaDron* km_engine_get_state(const KmEngine* eng, const char* key) {
    if (!eng || !key || eng->world_state.type != SummaDronMap)
        return nullptr;
    return summa_dron_map_get_keyword(&eng->world_state, key);
}

char* km_engine_snapshot_dron(const KmEngine* eng, bool pretty, size_t* out_len) {
    if (!eng)
        return nullptr;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("frame"), summa_dron_make_int((int64_t)eng->frame));
    summa_dron_map_set(&root, summa_dron_make_keyword("seed"), summa_dron_make_int((int64_t)eng->seed));
    summa_dron_map_set(&root, summa_dron_make_keyword("elapsed"), summa_dron_make_float(eng->elapsed));
    summa_dron_map_set(&root, summa_dron_make_keyword("width"), summa_dron_make_int((int64_t)eng->width));
    summa_dron_map_set(&root, summa_dron_make_keyword("height"), summa_dron_make_int((int64_t)eng->height));
    summa_dron_map_set(&root, summa_dron_make_keyword("paused"), summa_dron_make_bool(eng->paused));
    summa_dron_map_set(&root, summa_dron_make_keyword("draw-cmds"), summa_dron_make_int((int64_t)eng->draw.count));
    summa_dron_map_set(&root, summa_dron_make_keyword("state"), summa_dron_clone(&eng->world_state));

    SummaDronBytesResult fmt = summa_dron_format_text(&root, pretty);
    summa_dron_free(&root);
    if (!fmt.ok) {
        summa_dron_buffer_free(&fmt.buffer);
        return nullptr;
    }
    char* text = malloc(fmt.buffer.len + 1u);
    if (!text) {
        summa_dron_buffer_free(&fmt.buffer);
        return nullptr;
    }
    memcpy(text, fmt.buffer.data, fmt.buffer.len);
    text[fmt.buffer.len] = '\0';
    if (out_len)
        *out_len = fmt.buffer.len;
    summa_dron_buffer_free(&fmt.buffer);
    return text;
}

bool km_engine_snapshot_png(KmEngine* eng, const char* path) {
    if (!eng || !path)
        return false;
    km_raster_draw_list(&eng->fb, &eng->draw);
    return km_png_write_file(&eng->fb, path);
}
