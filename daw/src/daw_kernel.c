#define SUMMA_DAW_IMPLEMENTATION
#include <daw/daw_kernel.h>
#include <komodo/km_audio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct DawKernelState {
    SummaDawSong    song;
    SummaDawEngine* rt;
    KmAudioRing     ring;
    int             active_tab; /* 0=Rack, 1=PianoRoll, 2=Playlist, 3=Mixer */
    uint8_t         selected_pitch;
    float           scroll_y;
    bool            dirty;
    uint64_t        asset_version;
    char            file_path[512];
};

static void* daw_create(KmEngine* host, KmJobSystem* jobs) {
    (void)jobs;
    (void)host;
    DawKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    summa_daw_song_init(&st->song, KM_AUDIO_SAMPLE_RATE);
    summa_daw_set_step(&st->song, 0u, 2u, 0u, true, 120u);
    summa_daw_set_step(&st->song, 0u, 2u, 4u, true, 110u);
    summa_daw_set_step(&st->song, 0u, 2u, 8u, true, 120u);
    summa_daw_set_step(&st->song, 0u, 2u, 12u, true, 110u);
    summa_daw_add_note(
        &st->song,
        0u,
        (SummaDawNote){.start_tick = 0u, .duration_tick = 48u, .midi_note = 60u, .velocity = 110u, .track_idx = 0u});
    st->rt             = summa_daw_engine_create(st->song.sample_rate);
    st->selected_pitch = 60u;
    km_audio_ring_init(&st->ring, 4096u, 2u);
    snprintf(st->file_path, sizeof(st->file_path), "untitled.song.dron");
    return st;
}

static void daw_destroy(void* ptr) {
    DawKernelState* st = ptr;
    if (!st)
        return;
    km_audio_ring_free(&st->ring);
    summa_daw_engine_destroy(st->rt);
    summa_daw_song_free(&st->song);
    free(st);
}

SummaDawSong* daw_kernel_song(DawKernelState* st) {
    return st ? &st->song : nullptr;
}

bool daw_kernel_bounce_wav(const DawKernelState* st, const char* path, int32_t track_filter) {
    if (!st || !path || !*path)
        return false;
    uint32_t total  = st->song.sample_rate * 2u;
    uint32_t actual = 0u;
    float*   pcm    = summa_daw_bounce_alloc(&st->song, total, track_filter, &actual);
    if (!pcm)
        return false;
    bool ok = km_audio_write_wav_file(path, pcm, actual, st->song.sample_rate);
    free(pcm);
    return ok;
}

static bool daw_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const DawKernelState* st = ptr;
    return st && summa_daw_song_to_dron_text(&st->song, true, out_text, out_len);
}

static bool daw_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    DawKernelState* st = ptr;
    if (!st)
        return false;
    SummaDawSong next = {0};
    if (!summa_daw_song_from_dron_text(text, &next, err_buf, err_cap))
        return false;
    summa_daw_song_free(&st->song);
    st->song = next;
    if (st->rt)
        summa_daw_engine_reset(st->rt);
    st->dirty = true;
    return true;
}

static bool daw_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    DawKernelState* st = ptr;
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
    if (sz <= 0 || sz > 16L * 1024L * 1024L) {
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
    bool ok = daw_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool daw_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    DawKernelState* st     = ptr;
    const char*     target = (path && *path) ? path : st->file_path;
    char*           txt    = nullptr;
    size_t          len    = 0u;
    if (!daw_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        summa_daw_free(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    summa_daw_free(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void daw_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)dt;
    (void)cancel;
    DawKernelState* st = ptr;
    if (!st || !surf)
        return;

    if (surf->input.keys_pressed[' '])
        st->song.playing = !st->song.playing;

    /* Lock-free audio block generation directly into KmAudioRing */
    surf->audio_stream = &st->ring;
    if (st->song.playing && st->rt) {
        uint32_t avail = km_audio_ring_available_write(&st->ring);
        while (avail >= 512u) {
            float block[512 * 2];
            summa_daw_render_block(st->rt, &st->song, block, 512u);
            if (km_audio_ring_write(&st->ring, block, 512u) == 0u)
                break;
            avail -= 512u;
        }
    }

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 27));
    km_ui_begin_panel(
        &surf->ui, "DAW — Studio Sequencer & Mixer", (KmRect){vp.x + 6.0f, vp.y + 6.0f, vp.w - 12.0f, vp.h - 12.0f});

    /* Transport Bar */
    km_ui_row(&surf->ui, 24.0f, 5);
    if (km_ui_button(&surf->ui, "daw_play", st->song.playing ? "Stop [SPC]" : "Play [SPC]")) {
        st->song.playing = !st->song.playing;
        if (!st->song.playing && st->rt) {
            summa_daw_engine_reset(st->rt);
            km_audio_ring_clear(&st->ring);
        }
    }
    km_ui_checkbox(&surf->ui, "daw_loop", "Loop", &st->song.loop);
    km_ui_checkbox(&surf->ui, "daw_metro", "Metro", &st->song.metronome);
    km_ui_slider(&surf->ui, "daw_bpm", "BPM", &st->song.bpm, 40.0f, 240.0f);
    km_ui_slider(&surf->ui, "daw_mvol", "Master", &st->song.master_volume, 0.0f, 1.2f);

    static const char* const TABS[4] = {"Channel Rack", "Piano Roll", "Playlist", "Mixer"};
    km_ui_row(&surf->ui, 24.0f, 1);
    km_ui_tabs(&surf->ui, "daw_tabs", TABS, 4u, &st->active_tab);

    km_ui_row(&surf->ui, 22.0f, 1);
    float body_h = vp.h - 140.0f;
    if (body_h < 90.0f)
        body_h = 90.0f;
    km_ui_begin_scroll(&surf->ui, "daw_body", body_h, &st->scroll_y);

    uint32_t pi = st->song.active_pattern < st->song.pattern_count ? st->song.active_pattern : 0u;
    if (st->active_tab == 0 && st->song.pattern_count > 0u) {
        SummaDawPattern* pat = &st->song.patterns[pi];
        km_ui_row(&surf->ui, 22.0f, 1);
        km_ui_slider(&surf->ui, "pat_swing", "Swing", &pat->swing, 0.0f, 0.75f);
        for (uint32_t t = 0; t < st->song.track_count && t < 6u; ++t) {
            km_ui_row(&surf->ui, 20.0f, 8);
            for (uint32_t step = 0; step < 8u; ++step) {
                char bid[24], lbl[8];
                snprintf(bid, sizeof(bid), "st_%u_%u", t, step);
                bool on = pat->steps[t][step].active;
                snprintf(lbl, sizeof(lbl), on ? "[X]" : "[ ]");
                if (km_ui_button(&surf->ui, bid, lbl)) {
                    summa_daw_set_step(&st->song, pi, t, step, !on, 110u);
                    st->dirty = true;
                }
            }
        }
    } else if (st->active_tab == 1 && st->song.pattern_count > 0u) {
        SummaDawPattern* pat = &st->song.patterns[pi];
        km_ui_row(&surf->ui, 22.0f, 3);
        if (km_ui_button(&surf->ui, "pr_quant", "Quantize 1/16")) {
            summa_daw_quantize_pattern(&st->song, pi, 24u);
            st->dirty = true;
        }
        if (km_ui_button(&surf->ui, "pr_add_chord", "Add C-Major Triad")) {
            uint32_t t0 = pat->note_count * 24u;
            summa_daw_add_note(&st->song, pi, (SummaDawNote){t0, 48u, 60u, 100u, 0, 0, 0u});
            summa_daw_add_note(&st->song, pi, (SummaDawNote){t0, 48u, 64u, 100u, 0, 0, 0u});
            summa_daw_add_note(&st->song, pi, (SummaDawNote){t0, 48u, 67u, 100u, 0, 0, 0u});
            st->dirty = true;
        }
        char info[48];
        snprintf(info, sizeof(info), "Notes: %u", pat->note_count);
        km_ui_label(&surf->ui, info);
    } else if (st->active_tab == 2) {
        km_ui_row(&surf->ui, 22.0f, 2);
        if (km_ui_button(&surf->ui, "pl_stamp", "Stamp Pattern Clip")) {
            summa_daw_place_clip(&st->song, 0u, pi, st->song.clip_count * 384u, 384u);
            st->dirty = true;
        }
        char info[48];
        snprintf(info, sizeof(info), "Clips: %u", st->song.clip_count);
        km_ui_label(&surf->ui, info);
    } else {
        for (uint32_t t = 0; t < st->song.track_count && t < 6u; ++t) {
            SummaDawTrack* tr = &st->song.tracks[t];
            char           vid[24], mid[24], revid[24];
            snprintf(vid, sizeof(vid), "mvol_%u", t);
            snprintf(mid, sizeof(mid), "mmut_%u", t);
            snprintf(revid, sizeof(revid), "mrev_%u", t);
            km_ui_row(&surf->ui, 22.0f, 3);
            km_ui_slider(&surf->ui, vid, tr->name, &tr->mixer.volume, 0.0f, 1.5f);
            km_ui_checkbox(&surf->ui, mid, "Mute", &tr->mixer.mute);
            km_ui_slider(&surf->ui, revid, "Reverb", &tr->mixer.reverb_mix, 0.0f, 0.8f);
        }
    }

    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    if (st->dirty) {
        st->dirty = false;
        st->asset_version++;
        char*  dron = nullptr;
        size_t dlen = 0u;
        if (summa_daw_song_to_dron_text(&st->song, false, &dron, &dlen)) {
            km_pane_surface_stage_asset_publish(
                surf, "song", st->file_path, st->asset_version, dron, dlen + 1u, summa_daw_free);
        }
    }

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "DAW %.0f BPM | %s | tick=%.0f",
             st->song.bpm,
             st->song.playing ? "PLAY" : "STOP",
             st->song.playhead_tick);
}

static bool daw_scm_set_bpm(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    DawKernelState* st = ud;
    if (st && argc >= 1) {
        double b = (argv[0].kind == KM_HOST_FLOAT)
                       ? argv[0].as.floating
                       : (argv[0].kind == KM_HOST_INT ? (double)argv[0].as.integer : 120.0);
        if (b >= 30.0 && b <= 300.0)
            st->song.bpm = (float)b;
    }
    *out = km_host_float(st ? (double)st->song.bpm : 0.0);
    return true;
}

static bool daw_scm_add_note(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    DawKernelState* st = ud;
    if (!st || argc < 4 || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT || argv[2].kind != KM_HOST_INT ||
        argv[3].kind != KM_HOST_INT) {
        *out = km_host_bool(false);
        return true;
    }
    bool ok = summa_daw_add_note(&st->song,
                                 0u,
                                 (SummaDawNote){
                                     .track_idx     = (uint8_t)argv[0].as.integer,
                                     .midi_note     = (uint8_t)argv[1].as.integer,
                                     .start_tick    = (uint32_t)argv[2].as.integer,
                                     .duration_tick = (uint32_t)argv[3].as.integer,
                                     .velocity      = 110u,
                                 });
    *out    = km_host_bool(ok);
    return true;
}

bool daw_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    if (!cart)
        return false;
    static const char* const LIB[3]    = {"summa", "daw", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"daw-set-bpm!", daw_scm_set_bpm, state_or_null},
        {"daw-add-note!", daw_scm_add_note, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

static bool daw_mcp_set_transport(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    DawKernelState* st  = ud;
    double          bpm = st->song.bpm;
    bool            pl  = st->song.playing;
    if (km_mcp_arg_f64(args, "bpm", &bpm) && bpm >= 30.0 && bpm <= 300.0)
        st->song.bpm = (float)bpm;
    if (km_mcp_arg_bool(args, "playing", &pl))
        st->song.playing = pl;
    *is_err = false;
    snprintf(out, cap, "bpm=%.1f playing=%s", st->song.bpm, st->song.playing ? "true" : "false");
    return true;
}

static bool daw_mcp_add_note(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    DawKernelState* st  = ud;
    int64_t         trk = 0, note = 60, start = 0, dur = 48, vel = 110, pat = 0;
    km_mcp_arg_i64(args, "track", &trk);
    km_mcp_arg_i64(args, "note", &note);
    km_mcp_arg_i64(args, "start_tick", &start);
    km_mcp_arg_i64(args, "duration_tick", &dur);
    km_mcp_arg_i64(args, "velocity", &vel);
    km_mcp_arg_i64(args, "pattern", &pat);
    bool ok = summa_daw_add_note(&st->song,
                                 (uint32_t)pat,
                                 (SummaDawNote){
                                     .track_idx     = (uint8_t)trk,
                                     .midi_note     = (uint8_t)note,
                                     .start_tick    = (uint32_t)start,
                                     .duration_tick = (uint32_t)dur,
                                     .velocity      = (uint8_t)vel,
                                 });
    *is_err = !ok;
    snprintf(out, cap, "%s", ok ? "note added" : "failed to add note");
    return true;
}

static bool daw_mcp_set_step(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    DawKernelState* st  = ud;
    int64_t         pat = 0, trk = 2, step = 0, vel = 110;
    bool            active = true;
    km_mcp_arg_i64(args, "pattern", &pat);
    km_mcp_arg_i64(args, "track", &trk);
    km_mcp_arg_i64(args, "step", &step);
    km_mcp_arg_i64(args, "velocity", &vel);
    km_mcp_arg_bool(args, "active", &active);
    bool ok = summa_daw_set_step(&st->song, (uint32_t)pat, (uint32_t)trk, (uint32_t)step, active, (uint8_t)vel);
    *is_err = !ok;
    snprintf(out, cap, "%s", ok ? "step updated" : "invalid step coordinates");
    return true;
}

static bool daw_mcp_bounce_wav(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    DawKernelState* st   = ud;
    const char*     path = km_mcp_arg_str(args, "path");
    int64_t         trk  = -1;
    km_mcp_arg_i64(args, "track", &trk);
    if (!path || !daw_kernel_bounce_wav(st, path, (int32_t)trk)) {
        *is_err = true;
        snprintf(out, cap, "bounce failed");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "bounced WAV to %.255s", path);
    return true;
}

static bool daw_mcp_save_song(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    DawKernelState* st       = ud;
    const char*     path     = km_mcp_arg_str(args, "path");
    char            err[128] = {0};
    if (!daw_save_file(st, path, err, sizeof(err))) {
        *is_err = true;
        snprintf(out, cap, "%s", err[0] ? err : "failed");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "saved %.255s", st->file_path);
    return true;
}

static bool daw_mcp_get_state(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    DawKernelState* st  = ud;
    char*           txt = nullptr;
    size_t          len = 0u;
    if (!daw_serialize(st, &txt, &len)) {
        *is_err = true;
        snprintf(out, cap, "serialize failed");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "%s", txt);
    summa_daw_free(txt);
    return true;
}

void daw_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    (void)prefix;
    if (!srv || !state)
        return;
    km_mcp_register_tool(
        srv,
        "daw/set_transport",
        "Set DAW BPM and playing state",
        "{\"type\":\"object\",\"properties\":{\"bpm\":{\"type\":\"number\"},\"playing\":{\"type\":\"boolean\"}}}",
        daw_mcp_set_transport,
        state);
    km_mcp_register_tool(
        srv,
        "daw/add_note",
        "Insert a MIDI note into DAW piano roll",
        "{\"type\":\"object\",\"properties\":{\"track\":{\"type\":\"integer\"},\"note\":{\"type\":\"integer\"},"
        "\"start_tick\":{\"type\":\"integer\"},\"duration_tick\":{\"type\":\"integer\"}}}",
        daw_mcp_add_note,
        state);
    km_mcp_register_tool(
        srv,
        "daw/set_step",
        "Toggle channel rack step on a track",
        "{\"type\":\"object\",\"properties\":{\"pattern\":{\"type\":\"integer\"},\"track\":{\"type\":\"integer\"},"
        "\"step\":{\"type\":\"integer\"},\"active\":{\"type\":\"boolean\"}}}",
        daw_mcp_set_step,
        state);
    km_mcp_register_tool(
        srv,
        "daw/bounce_wav",
        "Bounce master mix or individual stem to WAV",
        "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"track\":{\"type\":\"integer\"}},"
        "\"required\":[\"path\"]}",
        daw_mcp_bounce_wav,
        state);
    km_mcp_register_tool(srv,
                         "daw/save_song",
                         "Save project as .song.dron",
                         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
                         daw_mcp_save_song,
                         state);
    km_mcp_register_tool(
        srv, "daw/get_state", "Serialize DAW project state as DRON", nullptr, daw_mcp_get_state, state);
}

static const KmAppKernelVTable DAW_VTABLE = {
    .name             = "daw",
    .display_name     = "DAW",
    .extension        = ".song.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = daw_create,
    .destroy          = daw_destroy,
    .open_file        = daw_open_file,
    .save_file        = daw_save_file,
    .serialize_dron   = daw_serialize,
    .deserialize_dron = daw_deserialize,
    .tick_and_draw    = daw_tick_and_draw,
    .register_mcp     = daw_kernel_register_mcp,
    .register_scheme  = daw_kernel_register_scheme,
};

const KmAppKernelVTable* daw_kernel_vtable(void) {
    return &DAW_VTABLE;
}
