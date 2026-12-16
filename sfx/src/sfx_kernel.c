#define SUMMA_SFX_IMPLEMENTATION
#include <komodo/km_audio.h>
#include <math.h>
#include <sfx/sfx_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct SfxKernelState {
    SummaSfxPatch slots[2];
    int           active_slot; /* 0 = A, 1 = B */
    uint64_t      seed;
    float         mutate_amount;
    uint32_t      sample_rate;
    float*        preview_pcm;
    uint32_t      preview_frames;
    float         fft_bands[32];
    bool          trigger_play;
    bool          slider_dirty_pending;
    bool          dirty;
    uint64_t      asset_version;
    float         scroll_y;
    char          file_path[512];
};

static void sfx_recompute_preview(SfxKernelState* st) {
    if (!st)
        return;
    free(st->preview_pcm);
    st->preview_pcm        = nullptr;
    st->preview_frames     = 0u;
    const SummaSfxPatch* p = &st->slots[st->active_slot];
    st->preview_pcm        = summa_sfx_synthesize_alloc(p, st->sample_rate, &st->preview_frames);
    summa_sfx_compute_fft_bands(st->preview_pcm, st->preview_frames, st->fft_bands, 32u);
}

static void* sfx_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    SfxKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->seed          = 1337ULL;
    st->mutate_amount = 0.25f;
    st->sample_rate   = 48000u;
    st->slots[0]      = summa_sfx_patch_preset(SUMMA_SFX_PRESET_PICKUP, st->seed);
    st->slots[1]      = summa_sfx_patch_preset(SUMMA_SFX_PRESET_LASER, st->seed + 1ULL);
    snprintf(st->file_path, sizeof(st->file_path), "untitled.sfx.dron");
    sfx_recompute_preview(st);
    st->dirty = true;
    return st;
}

static void sfx_destroy(void* ptr) {
    SfxKernelState* st = ptr;
    if (!st)
        return;
    free(st->preview_pcm);
    free(st);
}

void sfx_kernel_audition(SfxKernelState* st, KmPaneSurface* surf) {
    if (!st || !surf || !st->preview_pcm || st->preview_frames == 0u)
        return;
    km_pane_surface_stage_audio_play(surf, st->preview_pcm, st->preview_frames, 1u, st->sample_rate, 0.8f, 0.0f);
}

void sfx_kernel_apply_preset(SfxKernelState* st, SummaSfxPresetKind kind, uint64_t seed) {
    if (!st)
        return;
    st->seed                   = seed ? seed : (st->seed + 17ULL);
    st->slots[st->active_slot] = summa_sfx_patch_preset(kind, st->seed);
    st->dirty                  = true;
    sfx_recompute_preview(st);
}

void sfx_kernel_mutate(SfxKernelState* st, float amount, uint64_t seed) {
    if (!st)
        return;
    st->seed                   = seed ? seed : (st->seed + 31ULL);
    st->slots[st->active_slot] = summa_sfx_patch_mutate(&st->slots[st->active_slot], amount, st->seed);
    st->dirty                  = true;
    sfx_recompute_preview(st);
}

const SummaSfxPatch* sfx_kernel_active_patch(const SfxKernelState* st) {
    return st ? &st->slots[st->active_slot] : nullptr;
}

bool sfx_kernel_export_wav(const SfxKernelState* st, const char* path) {
    if (!st || !path || !*path || !st->preview_pcm || st->preview_frames == 0u)
        return false;
    float* stereo = malloc((size_t)st->preview_frames * 2u * sizeof(float));
    if (!stereo)
        return false;
    for (uint32_t i = 0; i < st->preview_frames; ++i) {
        stereo[i * 2u]      = st->preview_pcm[i];
        stereo[i * 2u + 1u] = st->preview_pcm[i];
    }
    bool ok = km_audio_write_wav_file(path, stereo, st->preview_frames, st->sample_rate);
    free(stereo);
    return ok;
}

static bool sfx_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const SfxKernelState* st = ptr;
    return st && summa_sfx_patch_to_dron_text(&st->slots[st->active_slot], true, out_text, out_len);
}

static bool sfx_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    SfxKernelState* st = ptr;
    if (!st)
        return false;
    SummaSfxPatch p = {0};
    if (!summa_sfx_patch_from_dron_text(text, &p, err_buf, err_cap))
        return false;
    st->slots[st->active_slot] = p;
    st->dirty                  = true;
    sfx_recompute_preview(st);
    return true;
}

static bool sfx_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    SfxKernelState* st = ptr;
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
    if (sz <= 0 || sz > 4L * 1024L * 1024L) {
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
    bool ok = sfx_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool sfx_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    SfxKernelState* st     = ptr;
    const char*     target = (path && *path) ? path : st->file_path;
    char*           txt    = nullptr;
    size_t          len    = 0u;
    if (!sfx_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        summa_sfx_free(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    summa_sfx_free(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void sfx_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    SfxKernelState* st = ptr;
    if (!st || !surf)
        return;

    if (surf->pane_focused && surf->ui.focus_id == 0u && surf->input.keys_pressed[' '])
        st->trigger_play = true;

    KmRect vp = surf->viewport;
    if (vp.w < 20.0f || vp.h < 20.0f)
        return;
    km_draw_rect(&surf->dl, vp, km_color_rgb(18, 22, 30));

    float left_w = vp.w * 0.44f;
    if (left_w < 224.0f)
        left_w = vp.w * 0.52f;
    if (left_w > 360.0f)
        left_w = 360.0f;
    if (left_w > vp.w * 0.6f)
        left_w = vp.w * 0.6f;
    KmRect ctrl_r = {vp.x + 8.0f, vp.y + 8.0f, left_w - 12.0f, vp.h - 16.0f};
    KmRect viz_r  = {vp.x + left_w + 4.0f, vp.y + 8.0f, vp.w - left_w - 12.0f, vp.h - 16.0f};
    if (ctrl_r.w < 40.0f || viz_r.w < 40.0f)
        return;

    char title[96];
    snprintf(title, sizeof(title), "SFX Synth [Slot %s]", st->active_slot == 0 ? "A" : "B");
    km_ui_begin_panel(&surf->ui, title, ctrl_r);

    km_ui_row(&surf->ui, 24.0f, 2);
    if (km_ui_button(&surf->ui, "play_sfx", "Play [SPC]"))
        st->trigger_play = true;
    if (km_ui_button(&surf->ui, "mut_sfx", "Mutate")) {
        sfx_kernel_mutate(st, st->mutate_amount, st->seed + 77ULL);
        st->trigger_play = true;
    }

    SummaSfxPatch* p       = &st->slots[st->active_slot];
    bool           changed = false;
    float          scr_h   = ctrl_r.h - 68.0f;
    if (scr_h < 80.0f)
        scr_h = 80.0f;
    km_ui_row(&surf->ui, 22.0f, 1);
    km_ui_begin_scroll(&surf->ui, "sfx_params", scr_h, &st->scroll_y);

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "slot_ab", st->active_slot == 0 ? "Slot -> B" : "Slot -> A")) {
        st->active_slot = 1 - st->active_slot;
        st->dirty       = true;
    }
    if (km_ui_button(&surf->ui, "copy_ab", "Copy A->B")) {
        st->slots[1] = st->slots[0];
        st->dirty    = true;
    }

    static const char* const WAVE_SHORT[8] = {"Sqr", "Saw", "Sin", "Tri", "WNs", "PNs", "LFSR", "FM2"};
    char                     wlbl[32], flbl[32];
    int                      wi = (int)p->wave;
    if (wi < 0 || wi >= 8)
        wi = 0;
    snprintf(wlbl, sizeof(wlbl), "Wv: %s", WAVE_SHORT[wi]);
    snprintf(flbl, sizeof(flbl), "Flt: %s", summa_sfx_filter_name(p->filter_mode));
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "sfx_wave", wlbl)) {
        p->wave          = (SummaSfxWave)((wi + 1) % 8);
        changed          = true;
        st->trigger_play = true;
    }
    if (km_ui_button(&surf->ui, "sfx_flt", flbl)) {
        p->filter_mode   = (SummaSfxFilterMode)(((int)p->filter_mode + 1) % 4);
        changed          = true;
        st->trigger_play = true;
    }

    static const char* const PRESET_LBLS[8] = {"Pickup", "Laser", "Boom", "Power", "Hit", "Jump", "Blip", "Drone"};
    int                      pcols          = (ctrl_r.w >= 320.0f) ? 4 : 2;
    for (int i = 0; i < 8; ++i) {
        if ((i % pcols) == 0)
            km_ui_row(&surf->ui, 22.0f, (size_t)pcols);
        if (km_ui_button(&surf->ui, PRESET_LBLS[i], PRESET_LBLS[i])) {
            sfx_kernel_apply_preset(st, (SummaSfxPresetKind)i, st->seed + 13ULL + (uint64_t)i);
            st->trigger_play = true;
        }
    }

    km_ui_row(&surf->ui, 22.0f, 1);
    changed |= km_ui_slider(&surf->ui, "p_freq", "Base Freq (Hz)", &p->base_freq, 40.0f, 2200.0f);
    changed |= km_ui_slider(&surf->ui, "p_ramp", "Freq Slide", &p->freq_ramp, -2500.0f, 2500.0f);
    changed |= km_ui_slider(&surf->ui, "p_duty", "Duty Cycle", &p->duty, 0.05f, 0.95f);
    changed |= km_ui_slider(&surf->ui, "p_atk", "Attack (s)", &p->env_attack, 0.001f, 0.25f);
    changed |= km_ui_slider(&surf->ui, "p_sus", "Sustain (s)", &p->env_sustain, 0.0f, 1.0f);
    changed |= km_ui_slider(&surf->ui, "p_dec", "Decay (s)", &p->env_decay, 0.02f, 1.5f);
    changed |= km_ui_slider(&surf->ui, "p_cut", "Cutoff (Hz)", &p->filter_cutoff, 120.0f, 14000.0f);
    changed |= km_ui_slider(&surf->ui, "p_res", "Resonance", &p->filter_resonance, 0.05f, 0.9f);
    changed |= km_ui_slider(&surf->ui, "p_drv", "Drive", &p->drive, 0.0f, 3.0f);
    changed |= km_ui_slider(&surf->ui, "p_dly", "Delay (ms)", &p->delay_ms, 0.0f, 220.0f);
    changed |= km_ui_slider(&surf->ui, "p_dmix", "Delay Mix", &p->delay_mix, 0.0f, 0.65f);
    changed |= km_ui_slider(&surf->ui, "p_vol", "Volume", &p->volume, 0.0f, 1.0f);
    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    if (changed) {
        st->dirty                = true;
        st->slider_dirty_pending = true;
    }
    if (st->slider_dirty_pending && !surf->input.mouse_down[0]) {
        st->trigger_play         = true;
        st->slider_dirty_pending = false;
    }
    if (st->dirty) {
        sfx_recompute_preview(st);
        st->dirty = false;
        st->asset_version++;
        char*  dron = nullptr;
        size_t dlen = 0u;
        if (summa_sfx_patch_to_dron_text(p, false, &dron, &dlen)) {
            km_pane_surface_stage_asset_publish(
                surf, "sfx", st->file_path, st->asset_version, dron, dlen + 1u, summa_sfx_free);
        }
    }
    if (st->trigger_play) {
        sfx_kernel_audition(st, surf);
        st->trigger_play = false;
    }

    /* Oscilloscope + ADSR Curve + Peak-Window FFT panel */
    km_draw_rect(&surf->dl, viz_r, km_color_rgb(13, 17, 24));
    km_draw_rect_lines(&surf->dl, viz_r, 1.0f, km_color_rgb(60, 74, 98));
    KmRect wave_r = {viz_r.x + 10.0f, viz_r.y + 10.0f, viz_r.w - 20.0f, viz_r.h * 0.48f};
    KmRect fft_r  = {viz_r.x + 10.0f, viz_r.y + viz_r.h * 0.56f, viz_r.w - 20.0f, viz_r.h * 0.39f};
    km_draw_rect(&surf->dl, wave_r, km_color_rgb(20, 25, 34));
    km_draw_rect_lines(&surf->dl, wave_r, 1.0f, km_color_rgb(44, 54, 72));
    km_draw_rect(&surf->dl, fft_r, km_color_rgb(20, 25, 34));
    km_draw_rect_lines(&surf->dl, fft_r, 1.0f, km_color_rgb(44, 54, 72));

    km_draw_push_clip(&surf->dl, wave_r);
    km_draw_text(&surf->dl, "Waveform & ADSR", wave_r.x + 6.0f, wave_r.y + 4.0f, 1.0f, km_color_rgb(172, 190, 220));
    KmRect wplot = {wave_r.x + 4.0f, wave_r.y + 20.0f, wave_r.w - 8.0f, wave_r.h - 24.0f};
    if (st->preview_pcm && st->preview_frames > 1u && wplot.w > 8.0f && wplot.h > 8.0f) {
        float mid_y = wplot.y + wplot.h * 0.5f;
        float amp_h = wplot.h * 0.46f;
        km_draw_line(&surf->dl, wplot.x, mid_y, wplot.x + wplot.w, mid_y, 1.0f, km_color_rgb(48, 58, 76));
        int cols = (int)wplot.w;
        if (cols > 320)
            cols = 320;
        if (cols < 16)
            cols = 16;
        for (int c = 0; c < cols; ++c) {
            uint32_t s0 = (uint32_t)((uint64_t)c * st->preview_frames / (uint32_t)cols);
            uint32_t s1 = (uint32_t)((uint64_t)(c + 1) * st->preview_frames / (uint32_t)cols);
            if (s1 <= s0)
                s1 = s0 + 1u;
            if (s1 > st->preview_frames)
                s1 = st->preview_frames;
            float mn = st->preview_pcm[s0], mxv = st->preview_pcm[s0];
            for (uint32_t s = s0; s < s1; ++s) {
                float v = st->preview_pcm[s];
                if (v < mn)
                    mn = v;
                if (v > mxv)
                    mxv = v;
            }
            float x  = wplot.x + ((float)c + 0.5f) * (wplot.w / (float)cols);
            float y0 = mid_y - mxv * amp_h;
            float y1 = mid_y - mn * amp_h;
            if (y1 - y0 < 1.5f) {
                y0 -= 0.75f;
                y1 += 0.75f;
            }
            km_draw_line(&surf->dl, x, y0, x, y1, 1.5f, km_color_rgb(92, 224, 180));
        }
        /* ADSR envelope overlay curve */
        float tot_t = p->env_attack + p->env_sustain + p->env_decay;
        if (tot_t > 1e-4f) {
            float   xa   = wplot.x + (p->env_attack / tot_t) * wplot.w;
            float   xs   = wplot.x + ((p->env_attack + p->env_sustain) / tot_t) * wplot.w;
            float   xe   = wplot.x + wplot.w;
            float   ybt  = wplot.y + wplot.h - 2.0f;
            float   ytp  = wplot.y + 4.0f;
            KmColor acol = km_color_rgba(255, 186, 86, 210);
            km_draw_line(&surf->dl, wplot.x, ybt, xa, ytp, 1.5f, acol);
            km_draw_line(&surf->dl, xa, ytp, xs, ytp, 1.5f, acol);
            km_draw_line(&surf->dl, xs, ytp, xe, ybt, 1.5f, acol);
        }
    }
    km_draw_pop_clip(&surf->dl);

    km_draw_push_clip(&surf->dl, fft_r);
    km_draw_text(&surf->dl, "Spectrum (Peak FFT)", fft_r.x + 6.0f, fft_r.y + 4.0f, 1.0f, km_color_rgb(172, 190, 220));
    KmRect fplot = {fft_r.x + 4.0f, fft_r.y + 20.0f, fft_r.w - 8.0f, fft_r.h - 24.0f};
    if (fplot.w > 16.0f && fplot.h > 8.0f) {
        float stride = fplot.w / 32.0f;
        float bw     = stride > 3.0f ? stride - 1.5f : stride * 0.75f;
        if (bw < 1.0f)
            bw = 1.0f;
        for (int b = 0; b < 32; ++b) {
            float h = st->fft_bands[b] * (fplot.h - 2.0f);
            if (h < 1.5f && st->fft_bands[b] > 0.01f)
                h = 1.5f;
            KmRect bar = {fplot.x + (float)b * stride, fplot.y + fplot.h - h, bw, h};
            km_draw_rect(&surf->dl, bar, km_color_rgb(96, 176, 255));
        }
    }
    km_draw_pop_clip(&surf->dl);

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "SFX %s Flt:%s | %.0fHz | %u frames",
             summa_sfx_wave_name(p->wave),
             summa_sfx_filter_name(p->filter_mode),
             p->base_freq,
             st->preview_frames);
}

static bool
sfx_scm_synth_pcm(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    SfxKernelState*    st   = ud;
    SummaSfxPresetKind kind = SUMMA_SFX_PRESET_PICKUP;
    uint64_t           seed = 1ULL;
    if (argc >= 1 && argv[0].kind == KM_HOST_STRING && argv[0].as.string)
        summa_sfx_preset_from_name(argv[0].as.string, &kind);
    if (argc >= 2 && argv[1].kind == KM_HOST_INT)
        seed = (uint64_t)argv[1].as.integer;
    SummaSfxPatch p = (argc == 0 && st) ? st->slots[st->active_slot] : summa_sfx_patch_preset(kind, seed);
    if (st && argc >= 1) {
        st->slots[st->active_slot] = p;
        sfx_recompute_preview(st);
    }
    uint32_t frames = summa_sfx_estimate_frames(&p, 48000u);
    *out            = km_host_int((int64_t)frames);
    return true;
}

static bool sfx_scm_play(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SfxKernelState* st = ud;
    if (st)
        st->trigger_play = true;
    *out = km_host_bool(st != nullptr);
    return true;
}

bool sfx_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    if (!cart)
        return false;
    static const char* const LIB[3]    = {"summa", "sfx", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"sfx-synthesize-pcm", sfx_scm_synth_pcm, state_or_null},
        {"sfx-play!", sfx_scm_play, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

static bool sfx_mcp_generate_preset(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SfxKernelState* st   = ud;
    const char*     kind = km_mcp_arg_str(args, "kind");
    int64_t         seed = 1337;
    km_mcp_arg_i64(args, "seed", &seed);
    SummaSfxPresetKind pk = SUMMA_SFX_PRESET_PICKUP;
    if (kind && !summa_sfx_preset_from_name(kind, &pk)) {
        *is_err = true;
        snprintf(out, cap, "unknown preset kind: %.64s", kind);
        return true;
    }
    sfx_kernel_apply_preset(st, pk, (uint64_t)seed);
    *is_err = false;
    snprintf(
        out, cap, "preset=%s seed=%lld frames=%u", summa_sfx_preset_name(pk), (long long)seed, st->preview_frames);
    return true;
}

static bool sfx_mcp_mutate(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SfxKernelState* st     = ud;
    double          amount = 0.25;
    int64_t         seed   = (int64_t)st->seed + 7LL;
    km_mcp_arg_f64(args, "amount", &amount);
    km_mcp_arg_i64(args, "seed", &seed);
    sfx_kernel_mutate(st, (float)amount, (uint64_t)seed);
    *is_err = false;
    snprintf(out, cap, "mutated frames=%u freq=%.1f", st->preview_frames, st->slots[st->active_slot].base_freq);
    return true;
}

static bool sfx_mcp_set_param(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SfxKernelState* st  = ud;
    const char*     key = km_mcp_arg_str(args, "param");
    double          val = 0.0;
    if (!key || !km_mcp_arg_f64(args, "value", &val)) {
        *is_err = true;
        snprintf(out, cap, "requires 'param' and 'value'");
        return true;
    }
    SummaSfxPatch* p = &st->slots[st->active_slot];
    if (strcmp(key, "base_freq") == 0)
        p->base_freq = (float)val;
    else if (strcmp(key, "freq_ramp") == 0)
        p->freq_ramp = (float)val;
    else if (strcmp(key, "duty") == 0)
        p->duty = (float)val;
    else if (strcmp(key, "env_decay") == 0)
        p->env_decay = (float)val;
    else if (strcmp(key, "filter_cutoff") == 0)
        p->filter_cutoff = (float)val;
    else if (strcmp(key, "volume") == 0)
        p->volume = (float)val;
    else if (strcmp(key, "wave") == 0)
        p->wave = (SummaSfxWave)(int)val;
    st->dirty = true;
    sfx_recompute_preview(st);
    *is_err = false;
    snprintf(out, cap, "set %.48s=%.3f frames=%u", key, val, st->preview_frames);
    return true;
}

static bool sfx_mcp_get_patch(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    SfxKernelState* st  = ud;
    char*           txt = nullptr;
    size_t          len = 0u;
    if (!sfx_serialize(st, &txt, &len)) {
        *is_err = true;
        snprintf(out, cap, "failed to serialize patch");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "%s", txt);
    summa_sfx_free(txt);
    return true;
}

static bool sfx_mcp_export_wav(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SfxKernelState* st   = ud;
    const char*     path = km_mcp_arg_str(args, "path");
    if (!path || !sfx_kernel_export_wav(st, path)) {
        *is_err = true;
        snprintf(out, cap, "failed to export wav");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "exported %u frames to %.255s", st->preview_frames, path);
    return true;
}

static bool sfx_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SfxKernelState* st       = ud;
    const char*     path     = km_mcp_arg_str(args, "path");
    char            err[128] = {0};
    if (!sfx_save_file(st, path, err, sizeof(err))) {
        *is_err = true;
        snprintf(out, cap, "%s", err[0] ? err : "failed");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "saved %.255s", st->file_path);
    return true;
}

void sfx_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    (void)prefix;
    if (!srv || !state)
        return;
    km_mcp_register_tool(
        srv,
        "sfx/generate_preset",
        "Generate deterministic SFX preset (pickup/laser/explosion/powerup/hit/jump/blip/drone)",
        "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"string\"},\"seed\":{\"type\":\"integer\"}}}",
        sfx_mcp_generate_preset,
        state);
    km_mcp_register_tool(
        srv,
        "sfx/mutate",
        "Mutate active SFX patch parameters",
        "{\"type\":\"object\",\"properties\":{\"amount\":{\"type\":\"number\"},\"seed\":{\"type\":\"integer\"}}}",
        sfx_mcp_mutate,
        state);
    km_mcp_register_tool(
        srv,
        "sfx/set_param",
        "Set numeric parameter on active SFX patch",
        "{\"type\":\"object\",\"properties\":{\"param\":{\"type\":\"string\"},\"value\":{\"type\":\"number\"}},"
        "\"required\":[\"param\",\"value\"]}",
        sfx_mcp_set_param,
        state);
    km_mcp_register_tool(
        srv, "sfx/get_patch", "Serialize active SFX patch as DRON", nullptr, sfx_mcp_get_patch, state);
    km_mcp_register_tool(
        srv,
        "sfx/export_wav",
        "Export active SFX sound to WAV file",
        "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}",
        sfx_mcp_export_wav,
        state);
    km_mcp_register_tool(srv,
                         "sfx/save_dron",
                         "Save active SFX patch as .sfx.dron",
                         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
                         sfx_mcp_save_dron,
                         state);
}

static const KmAppKernelVTable SFX_VTABLE = {
    .name             = "sfx",
    .display_name     = "SFX",
    .extension        = ".sfx.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = sfx_create,
    .destroy          = sfx_destroy,
    .open_file        = sfx_open_file,
    .save_file        = sfx_save_file,
    .serialize_dron   = sfx_serialize,
    .deserialize_dron = sfx_deserialize,
    .tick_and_draw    = sfx_tick_and_draw,
    .register_mcp     = sfx_kernel_register_mcp,
    .register_scheme  = sfx_kernel_register_scheme,
};

const KmAppKernelVTable* sfx_kernel_vtable(void) {
    return &SFX_VTABLE;
}
