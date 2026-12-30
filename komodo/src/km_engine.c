#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fsync in dron.h */
#endif
#define SUMMA_DRON_IMPLEMENTATION
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool km_engine_init(KmEngine* eng, uint32_t width, uint32_t height, uint64_t seed) {
    if (!eng || width == 0 || height == 0)
        return false;
    memset(eng, 0, sizeof(*eng));
    eng->width       = width;
    eng->height      = height;
    eng->pixel_scale = 1.0f;
    eng->seed        = seed;
    eng->dt          = 1.0f / 60.0f;
    eng->rng         = km_rng_seed(seed);
    km_draw_init(&eng->draw);
    km_ui_init(&eng->ui);
    km_texture_store_init(&eng->textures);
    km_font_store_init(&eng->fonts);
    km_ui_bind_fonts(&eng->ui, &eng->fonts);
    km_audio_init(&eng->audio, KM_AUDIO_SAMPLE_RATE);
    if (!km_fb_init(&eng->fb, width, height)) {
        km_font_store_free(&eng->fonts);
        km_texture_store_free(&eng->textures);
        km_audio_free(&eng->audio);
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
    km_font_store_free(&eng->fonts);
    km_texture_store_free(&eng->textures);
    km_audio_free(&eng->audio);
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
    km_ui_set_pixel_scale(&eng->ui, eng->pixel_scale);
    km_ui_begin(&eng->ui, &eng->draw, &eng->input);
}

void km_engine_end_step(KmEngine* eng, bool rasterize) {
    if (!eng)
        return;
    km_ui_end(&eng->ui);
    km_font_prepare_draw_list(&eng->fonts, &eng->textures, &eng->draw);
    if (rasterize) {
        km_raster_draw_list_ex(&eng->fb, &eng->draw, &eng->textures, &eng->fonts);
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

void km_engine_set_audio_ring(KmEngine* eng, KmAudioRing* ring) {
    if (eng)
        eng->stream_ring = ring;
}

void km_engine_set_clipboard_hooks(KmEngine* eng, KmClipboardGetFn get_fn, KmClipboardSetFn set_fn, void* userdata) {
    if (!eng)
        return;
    eng->clipboard_get      = get_fn;
    eng->clipboard_set      = set_fn;
    eng->clipboard_userdata = userdata;
    km_ui_bind_clipboard(&eng->ui, get_fn, set_fn, userdata);
}

char* km_engine_clipboard_get(const KmEngine* eng) {
    if (!eng || !eng->clipboard_get)
        return nullptr;
    return eng->clipboard_get(eng->clipboard_userdata);
}

bool km_engine_clipboard_set(const KmEngine* eng, const char* text) {
    if (!eng || !eng->clipboard_set || !text)
        return false;
    return eng->clipboard_set(text, eng->clipboard_userdata);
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
    km_font_prepare_draw_list(&eng->fonts, &eng->textures, &eng->draw);
    km_raster_draw_list_ex(&eng->fb, &eng->draw, &eng->textures, &eng->fonts);
    return km_png_write_file(&eng->fb, path);
}

void km_replay_init(KmReplayLog* log, uint64_t seed) {
    if (!log)
        return;
    memset(log, 0, sizeof(*log));
    log->seed = seed;
}

void km_replay_free(KmReplayLog* log) {
    if (!log)
        return;
    free(log->frames);
    memset(log, 0, sizeof(*log));
}

bool km_replay_record_frame(KmReplayLog* log, const KmInputState* in) {
    if (!log || !in)
        return false;
    if (log->count == log->capacity) {
        size_t         next  = log->capacity ? log->capacity * 2u : 64u;
        KmReplayFrame* grown = realloc(log->frames, next * sizeof(KmReplayFrame));
        if (!grown)
            return false;
        log->frames   = grown;
        log->capacity = next;
    }
    KmReplayFrame f = {.mouse_x = in->mouse_x, .mouse_y = in->mouse_y, .text_len = in->text_len};
    memcpy(f.mouse_down, in->mouse_down, sizeof(f.mouse_down));
    memcpy(f.keys_down, in->keys_down, sizeof(f.keys_down));
    if (in->text_len > 0)
        memcpy(f.text, in->text_input, in->text_len);
    log->frames[log->count++] = f;
    return true;
}

void km_replay_apply_frame(const KmReplayLog* log, size_t idx, KmEngine* eng) {
    if (!log || !eng || idx >= log->count)
        return;
    const KmReplayFrame* f = &log->frames[idx];
    eng->input.mouse_dx += f->mouse_x - eng->input.mouse_x;
    eng->input.mouse_dy += f->mouse_y - eng->input.mouse_y;
    eng->input.mouse_x = f->mouse_x;
    eng->input.mouse_y = f->mouse_y;
    for (int b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
        bool was = eng->input.mouse_down[b];
        bool cur = f->mouse_down[b];
        if (cur && !was)
            eng->input.mouse_pressed[b] = true;
        if (!cur && was)
            eng->input.mouse_released[b] = true;
        eng->input.mouse_down[b] = cur;
    }
    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        bool was = eng->input.keys_down[k];
        bool cur = f->keys_down[k];
        if (cur && !was)
            eng->input.keys_pressed[k] = true;
        if (!cur && was)
            eng->input.keys_released[k] = true;
        eng->input.keys_down[k] = cur;
    }
    if (f->text_len > 0) {
        size_t copy = f->text_len < (KM_INPUT_TEXT_CAP - 1u) ? f->text_len : (KM_INPUT_TEXT_CAP - 1u);
        memcpy(eng->input.text_input, f->text, copy);
        eng->input.text_input[copy] = '\0';
        eng->input.text_len         = copy;
    }
}

bool km_replay_save_dron(const KmReplayLog* log, const char* path) {
    if (!log || !path)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("seed"), summa_dron_make_int((int64_t)log->seed));
    SummaDron frames = summa_dron_make_list();
    for (size_t i = 0; i < log->count; ++i) {
        const KmReplayFrame* fr = &log->frames[i];
        SummaDron            fm = summa_dron_make_map();
        summa_dron_map_set(&fm, summa_dron_make_keyword("mx"), summa_dron_make_float((double)fr->mouse_x));
        summa_dron_map_set(&fm, summa_dron_make_keyword("my"), summa_dron_make_float((double)fr->mouse_y));
        SummaDron mb = summa_dron_make_list();
        for (int b = 0; b < KM_MOUSE_BUTTON_COUNT; ++b) {
            if (fr->mouse_down[b])
                summa_dron_list_push(&mb, summa_dron_make_int(b));
        }
        summa_dron_map_set(&fm, summa_dron_make_keyword("mb"), mb);
        SummaDron ks = summa_dron_make_list();
        for (int k = 0; k < KM_KEY_COUNT; ++k) {
            if (fr->keys_down[k])
                summa_dron_list_push(&ks, summa_dron_make_int(k));
        }
        summa_dron_map_set(&fm, summa_dron_make_keyword("keys"), ks);
        summa_dron_map_set(&fm, summa_dron_make_keyword("text"), summa_dron_make_string_len(fr->text, fr->text_len));
        summa_dron_list_push(&frames, fm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("frames"), frames);

    SummaDronBytesResult res = summa_dron_format_text(&root, true);
    summa_dron_free(&root);
    if (!res.ok) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    FILE* f = fopen(path, "wb");
    if (!f) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    size_t w  = fwrite(res.buffer.data, 1, res.buffer.len, f);
    int    rc = fclose(f);
    bool   ok = (w == res.buffer.len && rc == 0);
    summa_dron_buffer_free(&res.buffer);
    return ok;
}

bool km_replay_load_dron(KmReplayLog* log, const char* path) {
    if (!log || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    char* text = malloc((size_t)sz + 1u);
    if (!text) {
        fclose(f);
        return false;
    }
    size_t n = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[n] = '\0';

    SummaDronResult parsed = summa_dron_parse_text(text, n);
    free(text);
    if (!parsed.ok || parsed.value.type != SummaDronMap) {
        summa_dron_free(&parsed.value);
        return false;
    }

    const SummaDron* seed_d = summa_dron_map_get_keyword(&parsed.value, "seed");
    km_replay_init(log, (seed_d && seed_d->type == SummaDronInt) ? (uint64_t)seed_d->as.integer : 1ULL);

    const SummaDron* frames_d = summa_dron_map_get_keyword(&parsed.value, "frames");
    if (frames_d && frames_d->type == SummaDronList) {
        for (size_t i = 0; i < frames_d->as.list.len; ++i) {
            const SummaDron* fm = &frames_d->as.list.items[i];
            if (fm->type != SummaDronMap)
                continue;
            KmInputState     tmp = {0};
            const SummaDron* mx  = summa_dron_map_get_keyword(fm, "mx");
            const SummaDron* my  = summa_dron_map_get_keyword(fm, "my");
            if (mx && mx->type == SummaDronFloat)
                tmp.mouse_x = (float)mx->as.floating;
            else if (mx && mx->type == SummaDronInt)
                tmp.mouse_x = (float)mx->as.integer;
            if (my && my->type == SummaDronFloat)
                tmp.mouse_y = (float)my->as.floating;
            else if (my && my->type == SummaDronInt)
                tmp.mouse_y = (float)my->as.integer;
            const SummaDron* mb = summa_dron_map_get_keyword(fm, "mb");
            if (mb && mb->type == SummaDronList) {
                for (size_t j = 0; j < mb->as.list.len; ++j) {
                    int64_t b = mb->as.list.items[j].as.integer;
                    if (b >= 0 && b < KM_MOUSE_BUTTON_COUNT)
                        tmp.mouse_down[b] = true;
                }
            }
            const SummaDron* ks = summa_dron_map_get_keyword(fm, "keys");
            if (ks && ks->type == SummaDronList) {
                for (size_t j = 0; j < ks->as.list.len; ++j) {
                    int64_t k = ks->as.list.items[j].as.integer;
                    if (k >= 0 && k < KM_KEY_COUNT)
                        tmp.keys_down[k] = true;
                }
            }
            const SummaDron* tx = summa_dron_map_get_keyword(fm, "text");
            if (tx && tx->type == SummaDronString && tx->as.slice.data && tx->as.slice.len > 0) {
                size_t copy =
                    tx->as.slice.len < (KM_INPUT_TEXT_CAP - 1u) ? tx->as.slice.len : (KM_INPUT_TEXT_CAP - 1u);
                memcpy(tmp.text_input, tx->as.slice.data, copy);
                tmp.text_input[copy] = '\0';
                tmp.text_len         = copy;
            }
            km_replay_record_frame(log, &tmp);
        }
    }
    summa_dron_free(&parsed.value);
    return true;
}
