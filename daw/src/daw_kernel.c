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
    int             piano_octave;
    bool            song_mode;
    float           scroll_y;
    bool            dirty;
    uint64_t        asset_version;
    char            file_path[512];
};

static void daw_toggle_play(DawKernelState* st) {
    if (!st)
        return;
    st->song.playing = !st->song.playing;
    if (!st->song.playing && st->rt) {
        summa_daw_engine_reset(st->rt);
        km_audio_ring_clear(&st->ring);
    }
}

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
    st->piano_octave   = 4;
    st->dirty          = true;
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

    if (surf->pane_focused && surf->ui.focus_id == 0u && surf->input.keys_pressed[' '])
        daw_toggle_play(st);

    /* Lock-free audio block generation directly into KmAudioRing */
    surf->audio_stream = &st->ring;
    if (st->song.playing && st->rt) {
        uint32_t saved_clips = st->song.clip_count;
        if (!st->song_mode && st->song.clip_count > 0u)
            st->song.clip_count = 0u;
        uint32_t avail = km_audio_ring_available_write(&st->ring);
        while (avail >= 512u) {
            float block[512 * 2];
            summa_daw_render_block(st->rt, &st->song, block, 512u);
            if (km_audio_ring_write(&st->ring, block, 512u) == 0u)
                break;
            avail -= 512u;
        }
        st->song.clip_count = saved_clips;
    }

    KmRect vp = surf->viewport;
    if (vp.w < 20.0f || vp.h < 20.0f)
        return;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 27));
    KmRect panel_r = {vp.x + 6.0f, vp.y + 6.0f, vp.w - 12.0f, vp.h - 12.0f};
    km_ui_begin_panel(&surf->ui, "DAW - Studio Sequencer & Mixer", panel_r);

    bool compact = (vp.w < 580.0f);
    if (compact) {
        km_ui_row(&surf->ui, 24.0f, 4);
        if (km_ui_button(&surf->ui, "daw_play", st->song.playing ? "Stop [SPC]" : "Play [SPC]"))
            daw_toggle_play(st);
        if (km_ui_button(&surf->ui, "daw_rew", "Rewind")) {
            st->song.playhead_tick = 0.0;
            if (st->rt)
                summa_daw_engine_reset(st->rt);
        }
        if (km_ui_button(&surf->ui, "daw_mode", st->song_mode ? "Mode:Song" : "Mode:Pat"))
            st->song_mode = !st->song_mode;
        km_ui_checkbox(&surf->ui, "daw_loop", "Loop", &st->song.loop);

        km_ui_row(&surf->ui, 22.0f, 3);
        km_ui_checkbox(&surf->ui, "daw_metro", "Metro", &st->song.metronome);
        km_ui_slider(&surf->ui, "daw_bpm", "BPM", &st->song.bpm, 40.0f, 240.0f);
        km_ui_slider(&surf->ui, "daw_mvol", "Master", &st->song.master_volume, 0.0f, 1.2f);
    } else {
        km_ui_row(&surf->ui, 24.0f, 5);
        if (km_ui_button(&surf->ui, "daw_play", st->song.playing ? "Stop [SPC]" : "Play [SPC]"))
            daw_toggle_play(st);
        if (km_ui_button(&surf->ui, "daw_rew", "Rewind")) {
            st->song.playhead_tick = 0.0;
            if (st->rt)
                summa_daw_engine_reset(st->rt);
        }
        if (km_ui_button(&surf->ui, "daw_mode", st->song_mode ? "Mode:Song" : "Mode:Pat"))
            st->song_mode = !st->song_mode;
        km_ui_checkbox(&surf->ui, "daw_loop", "Loop", &st->song.loop);
        km_ui_checkbox(&surf->ui, "daw_metro", "Metro", &st->song.metronome);

        km_ui_row(&surf->ui, 22.0f, 2);
        km_ui_slider(&surf->ui, "daw_bpm", "BPM", &st->song.bpm, 40.0f, 240.0f);
        km_ui_slider(&surf->ui, "daw_mvol", "Master", &st->song.master_volume, 0.0f, 1.2f);
    }

    static const char* const TABS[4] = {"Rack", "Piano Roll", "Playlist", "Mixer"};
    km_ui_row(&surf->ui, 24.0f, 1);
    km_ui_tabs(&surf->ui, "daw_tabs", TABS, 4u, &st->active_tab);

    uint32_t pi       = st->song.active_pattern < st->song.pattern_count ? st->song.active_pattern : 0u;
    float    top_used = 114.0f;

    if (st->active_tab == 0 && st->song.pattern_count > 0u) {
        SummaDawPattern* pat = &st->song.patterns[pi];
        km_ui_row(&surf->ui, 22.0f, 2);
        if (km_ui_slider(&surf->ui, "pat_swing", "Swing", &pat->swing, 0.0f, 0.75f))
            st->dirty = true;
        char pinfo[40];
        snprintf(pinfo, sizeof(pinfo), "%.18s (%u steps)", pat->name, pat->step_count ? pat->step_count : 16u);
        km_ui_label(&surf->ui, pinfo);
        top_used = 144.0f;
    } else if (st->active_tab == 1 && st->song.pattern_count > 0u) {
        SummaDawPattern* pat = &st->song.patterns[pi];
        km_ui_row(&surf->ui, 22.0f, 6);
        if (km_ui_button(&surf->ui, "pr_quant", "Quant")) {
            summa_daw_quantize_pattern(&st->song, pi, 24u);
            st->dirty = true;
        }
        if (km_ui_button(&surf->ui, "pr_add_chord", "+Triad")) {
            uint32_t t0   = (pat->note_count * 24u) % 384u;
            uint8_t  base = (uint8_t)((st->piano_octave + 1) * 12);
            summa_daw_add_note(
                &st->song, pi, (SummaDawNote){t0, 48u, base, 100u, 0, 0, (uint8_t)st->song.active_track});
            summa_daw_add_note(
                &st->song,
                pi,
                (SummaDawNote){t0, 48u, (uint8_t)(base + 4u), 100u, 0, 0, (uint8_t)st->song.active_track});
            summa_daw_add_note(
                &st->song,
                pi,
                (SummaDawNote){t0, 48u, (uint8_t)(base + 7u), 100u, 0, 0, (uint8_t)st->song.active_track});
            st->dirty = true;
        }
        if (km_ui_button(&surf->ui, "pr_clr", "Clear")) {
            pat->note_count = 0u;
            st->dirty       = true;
        }
        if (km_ui_button(&surf->ui, "pr_oct_d", "Oct-")) {
            if (st->piano_octave > 2)
                st->piano_octave--;
        }
        if (km_ui_button(&surf->ui, "pr_oct_u", "Oct+")) {
            if (st->piano_octave < 6)
                st->piano_octave++;
        }
        char     tlbl[24];
        uint32_t at = st->song.active_track < st->song.track_count ? st->song.active_track : 0u;
        snprintf(tlbl, sizeof(tlbl), "T:%.4s", st->song.track_count ? st->song.tracks[at].name : "-");
        if (km_ui_button(&surf->ui, "pr_trk", tlbl) && st->song.track_count > 0u)
            st->song.active_track = (st->song.active_track + 1u) % st->song.track_count;
        top_used = 144.0f;
    } else if (st->active_tab == 2) {
        km_ui_row(&surf->ui, 22.0f, 4);
        if (km_ui_button(&surf->ui, "pl_stamp", "+Stamp")) {
            uint32_t at = st->song.active_track < st->song.track_count ? st->song.active_track : 0u;
            summa_daw_place_clip(&st->song, at, pi, st->song.clip_count * 384u, 384u);
            st->dirty = true;
        }
        if (km_ui_button(&surf->ui, "pl_clr", "Clear")) {
            st->song.clip_count = 0u;
            st->dirty           = true;
        }
        if (km_ui_button(&surf->ui, "pl_mode", st->song_mode ? "Song Play" : "Pat Play"))
            st->song_mode = !st->song_mode;
        char cinfo[32];
        snprintf(cinfo, sizeof(cinfo), "Clips:%u", st->song.clip_count);
        km_ui_label(&surf->ui, cinfo);
        top_used = 144.0f;
    } else {
        float mix_h = panel_r.h - 196.0f;
        if (mix_h < 80.0f)
            mix_h = 80.0f;
        km_ui_row(&surf->ui, 22.0f, 1);
        km_ui_begin_scroll(&surf->ui, "daw_mix", mix_h, &st->scroll_y);
        for (uint32_t t = 0; t < st->song.track_count && t < 6u; ++t) {
            SummaDawTrack* tr = &st->song.tracks[t];
            char           vid[24], pid[24], mid[24], sid[24], revid[24];
            snprintf(vid, sizeof(vid), "mvol_%u", t);
            snprintf(pid, sizeof(pid), "mpan_%u", t);
            snprintf(mid, sizeof(mid), "mmut_%u", t);
            snprintf(sid, sizeof(sid), "msol_%u", t);
            snprintf(revid, sizeof(revid), "mrev_%u", t);
            km_ui_row(&surf->ui, 22.0f, compact ? 3 : 5);
            char mname[24];
            if (vp.w < 680.0f)
                snprintf(mname, sizeof(mname), "%.4s", tr->name);
            else
                snprintf(mname, sizeof(mname), "%.16s", tr->name);
            if (km_ui_slider(&surf->ui, vid, mname, &tr->mixer.volume, 0.0f, 1.5f))
                st->dirty = true;
            if (km_ui_slider(&surf->ui, pid, "Pan", &tr->mixer.pan, -1.0f, 1.0f))
                st->dirty = true;
            if (km_ui_slider(&surf->ui, revid, "Reverb", &tr->mixer.reverb_mix, 0.0f, 0.8f))
                st->dirty = true;
            if (km_ui_checkbox(&surf->ui, mid, "Mute", &tr->mixer.mute))
                st->dirty = true;
            if (km_ui_checkbox(&surf->ui, sid, "Solo", &tr->mixer.solo))
                st->dirty = true;
        }
        km_ui_end_scroll(&surf->ui);
    }

    km_ui_end_panel(&surf->ui);

    float mx = (float)surf->input.mouse_x;
    float my = (float)surf->input.mouse_y;

    /* Interactive custom grids for Rack / Piano Roll / Playlist + Live Peak/RMS Meters for Mixer */
    if (st->active_tab == 0 && st->song.pattern_count > 0u) {
        KmRect grid_r = {panel_r.x + 8.0f, panel_r.y + top_used, panel_r.w - 16.0f, panel_r.h - top_used - 8.0f};
        if (grid_r.w > 40.0f && grid_r.h > 40.0f) {
            km_draw_rect(&surf->dl, grid_r, km_color_rgb(13, 16, 22));
            km_draw_rect_lines(&surf->dl, grid_r, 1.0f, km_color_rgb(50, 60, 80));
            km_draw_push_clip(&surf->dl, grid_r);

            SummaDawPattern* pat      = &st->song.patterns[pi];
            uint32_t         n_tracks = st->song.track_count > 6u ? 6u : st->song.track_count;
            uint32_t         steps    = pat->step_count ? pat->step_count : 16u;
            if (steps > 16u)
                steps = 16u;
            uint32_t step_ticks = st->song.ppqn / 4u;
            if (step_ticks == 0u)
                step_ticks = 24u;
            int32_t cur_step =
                st->song.playing ? (int32_t)(((uint32_t)st->song.playhead_tick / step_ticks) % steps) : -1;

            float row_h = (grid_r.h - 16.0f) / (float)(n_tracks ? n_tracks : 1u);
            if (row_h > 48.0f)
                row_h = 48.0f;
            if (row_h < 24.0f)
                row_h = 24.0f;
            float hdr_w  = compact ? 84.0f : 106.0f;
            float pads_w = grid_r.w - hdr_w - 16.0f;
            float step_w = pads_w / (float)steps;

            for (uint32_t t = 0; t < n_tracks; ++t) {
                SummaDawTrack* tr  = &st->song.tracks[t];
                float          ry  = grid_r.y + 8.0f + (float)t * row_h;
                bool           atr = (t == st->song.active_track);
                KmRect         trr = {grid_r.x + 6.0f, ry + 2.0f, hdr_w - 28.0f, row_h - 6.0f};
                KmRect         mr  = {trr.x + trr.w + 3.0f, ry + 2.0f, 20.0f, row_h - 6.0f};
                km_draw_rect(&surf->dl, trr, atr ? km_color_rgb(42, 64, 98) : km_color_rgb(26, 31, 42));
                km_draw_push_clip(&surf->dl, trr);
                km_draw_text(&surf->dl,
                             tr->name,
                             trr.x + 4.0f,
                             trr.y + (trr.h - 14.0f) * 0.5f,
                             1.0f,
                             km_color_rgb(225, 234, 248));
                km_draw_pop_clip(&surf->dl);
                km_draw_rect(&surf->dl, mr, tr->mixer.mute ? km_color_rgb(140, 48, 52) : km_color_rgb(36, 46, 62));
                km_draw_text(
                    &surf->dl, "M", mr.x + 6.0f, mr.y + (mr.h - 14.0f) * 0.5f, 1.0f, km_color_rgb(230, 238, 248));

                if (surf->input.mouse_pressed[0]) {
                    if (mx >= trr.x && mx < trr.x + trr.w && my >= trr.y && my < trr.y + trr.h)
                        st->song.active_track = t;
                    else if (mx >= mr.x && mx < mr.x + mr.w && my >= mr.y && my < mr.y + mr.h) {
                        tr->mixer.mute = !tr->mixer.mute;
                        st->dirty      = true;
                    }
                }

                for (uint32_t s = 0; s < steps; ++s) {
                    bool   on  = pat->steps[t][s].active;
                    bool   ph  = ((int32_t)s == cur_step);
                    bool   alt = ((s / 4u) & 1u) != 0u;
                    KmRect pad = {
                        grid_r.x + hdr_w + 6.0f + (float)s * step_w + 1.0f, ry + 2.0f, step_w - 2.5f, row_h - 6.0f};
                    KmColor bg = on ? (alt ? km_color_rgb(230, 154, 62) : km_color_rgb(72, 186, 238))
                                    : (alt ? km_color_rgb(34, 40, 54) : km_color_rgb(24, 29, 40));
                    km_draw_rect(&surf->dl, pad, bg);
                    km_draw_rect_lines(
                        &surf->dl, pad, ph ? 2.0f : 1.0f, ph ? km_color_rgb(130, 245, 165) : km_color_rgb(58, 68, 88));
                    if (surf->input.mouse_pressed[0] && mx >= pad.x && mx < pad.x + pad.w && my >= pad.y &&
                        my < pad.y + pad.h) {
                        summa_daw_set_step(&st->song, pi, t, s, !on, 110u);
                        st->dirty = true;
                    }
                }
            }
            km_draw_pop_clip(&surf->dl);
        }
    } else if (st->active_tab == 1 && st->song.pattern_count > 0u) {
        KmRect grid_r = {panel_r.x + 8.0f, panel_r.y + top_used, panel_r.w - 16.0f, panel_r.h - top_used - 8.0f};
        if (grid_r.w > 60.0f && grid_r.h > 60.0f) {
            km_draw_rect(&surf->dl, grid_r, km_color_rgb(13, 16, 22));
            km_draw_rect_lines(&surf->dl, grid_r, 1.0f, km_color_rgb(50, 60, 80));
            km_draw_push_clip(&surf->dl, grid_r);

            SummaDawPattern* pat        = &st->song.patterns[pi];
            uint32_t         step_ticks = st->song.ppqn / 4u;
            if (step_ticks == 0u)
                step_ticks = 24u;
            float key_w  = 40.0f;
            float note_w = (grid_r.w - key_w - 8.0f) / 16.0f;
            float row_h  = (grid_r.h - 8.0f) / 12.0f;
            int   base   = (st->piano_octave + 1) * 12;

            static const char* const NN[12]  = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            static const bool        BLK[12] = {
                false, true, false, true, false, false, true, false, true, false, true, false};

            for (int r = 0; r < 12; ++r) {
                int    semi = 11 - r;
                int    midi = base + semi;
                float  ry   = grid_r.y + 4.0f + (float)r * row_h;
                KmRect kr   = {grid_r.x + 4.0f, ry, key_w - 2.0f, row_h - 1.0f};
                km_draw_rect(&surf->dl, kr, BLK[semi] ? km_color_rgb(30, 34, 44) : km_color_rgb(66, 74, 90));
                char klbl[8];
                snprintf(klbl, sizeof(klbl), "%s%d", NN[semi], st->piano_octave);
                if (row_h >= 12.0f)
                    km_draw_text(&surf->dl,
                                 klbl,
                                 kr.x + 4.0f,
                                 kr.y + (row_h - 12.0f) * 0.5f,
                                 1.0f,
                                 km_color_rgb(230, 236, 248));

                KmRect lr = {grid_r.x + key_w + 4.0f, ry, grid_r.w - key_w - 8.0f, row_h - 1.0f};
                km_draw_rect(&surf->dl, lr, BLK[semi] ? km_color_rgb(17, 20, 28) : km_color_rgb(22, 26, 36));
                for (int s = 0; s < 16; ++s) {
                    if ((s % 4) == 0) {
                        float gx = lr.x + (float)s * note_w;
                        km_draw_line(&surf->dl, gx, lr.y, gx, lr.y + lr.h, 1.0f, km_color_rgb(48, 56, 74));
                    }
                }
                (void)midi;
            }

            /* Render active track notes */
            uint32_t at = st->song.active_track < st->song.track_count ? st->song.active_track : 0u;
            for (uint32_t n = 0u; n < pat->note_count; ++n) {
                const SummaDawNote* nt = &pat->notes[n];
                if (nt->track_idx != at)
                    continue;
                int semi = (int)nt->midi_note - base;
                if (semi < 0 || semi > 11)
                    continue;
                int   r   = 11 - semi;
                float x0  = grid_r.x + key_w + 4.0f + ((float)nt->start_tick / (float)step_ticks) * note_w;
                float nw2 = ((float)nt->duration_tick / (float)step_ticks) * note_w;
                if (nw2 < 4.0f)
                    nw2 = 4.0f;
                KmRect nr = {x0 + 1.0f, grid_r.y + 4.0f + (float)r * row_h + 1.5f, nw2 - 2.0f, row_h - 3.0f};
                km_draw_rect(&surf->dl, nr, km_color_rgb(76, 198, 245));
                km_draw_rect_lines(&surf->dl, nr, 1.0f, km_color_rgb(180, 236, 255));
            }

            /* Playhead */
            if (st->song.playing) {
                double bar_t = (double)(16u * step_ticks);
                float  px    = grid_r.x + key_w + 4.0f +
                               (float)(fmod(st->song.playhead_tick, bar_t) / bar_t) * (grid_r.w - key_w - 8.0f);
                km_draw_line(
                    &surf->dl, px, grid_r.y + 4.0f, px, grid_r.y + grid_r.h - 4.0f, 1.5f, km_color_rgb(130, 245, 165));
            }

            /* Click to add/remove notes */
            bool lclk = surf->input.mouse_pressed[0];
            bool rclk = surf->input.mouse_pressed[2];
            if ((lclk || rclk) && mx >= grid_r.x + key_w + 4.0f && mx < grid_r.x + grid_r.w - 4.0f &&
                my >= grid_r.y + 4.0f && my < grid_r.y + grid_r.h - 4.0f) {
                int step = (int)((mx - (grid_r.x + key_w + 4.0f)) / note_w);
                int r    = (int)((my - (grid_r.y + 4.0f)) / row_h);
                if (step >= 0 && step < 16 && r >= 0 && r < 12) {
                    uint8_t  midi  = (uint8_t)(base + (11 - r));
                    uint32_t tick  = (uint32_t)step * step_ticks;
                    int32_t  found = -1;
                    for (uint32_t n = 0u; n < pat->note_count; ++n) {
                        const SummaDawNote* nt = &pat->notes[n];
                        if (nt->track_idx == at && nt->midi_note == midi && tick >= nt->start_tick &&
                            tick < nt->start_tick + nt->duration_tick) {
                            found = (int32_t)n;
                            break;
                        }
                    }
                    if (found >= 0) {
                        pat->notes[found] = pat->notes[--pat->note_count];
                        st->dirty         = true;
                    } else if (lclk) {
                        summa_daw_add_note(&st->song,
                                           pi,
                                           (SummaDawNote){.start_tick    = tick,
                                                          .duration_tick = step_ticks,
                                                          .midi_note     = midi,
                                                          .velocity      = 110u,
                                                          .track_idx     = (uint8_t)at});
                        st->dirty = true;
                    }
                }
            }
            km_draw_pop_clip(&surf->dl);
        }
    } else if (st->active_tab == 2) {
        KmRect grid_r = {panel_r.x + 8.0f, panel_r.y + top_used, panel_r.w - 16.0f, panel_r.h - top_used - 8.0f};
        if (grid_r.w > 60.0f && grid_r.h > 60.0f) {
            km_draw_rect(&surf->dl, grid_r, km_color_rgb(13, 16, 22));
            km_draw_rect_lines(&surf->dl, grid_r, 1.0f, km_color_rgb(50, 60, 80));
            km_draw_push_clip(&surf->dl, grid_r);

            uint32_t n_tracks = st->song.track_count > 6u ? 6u : st->song.track_count;
            float    hdr_w    = 74.0f;
            float    bar_w    = (grid_r.w - hdr_w - 10.0f) / 8.0f;
            float    row_h    = (grid_r.h - 12.0f) / (float)(n_tracks ? n_tracks : 1u);
            if (row_h > 48.0f)
                row_h = 48.0f;
            uint32_t bar_ticks = st->song.ppqn * 4u;
            if (bar_ticks == 0u)
                bar_ticks = 384u;

            for (uint32_t t = 0; t < n_tracks; ++t) {
                float  ry  = grid_r.y + 6.0f + (float)t * row_h;
                KmRect trr = {grid_r.x + 4.0f, ry + 2.0f, hdr_w - 6.0f, row_h - 4.0f};
                km_draw_rect(&surf->dl, trr, km_color_rgb(26, 31, 42));
                km_draw_push_clip(&surf->dl, trr);
                km_draw_text(&surf->dl,
                             st->song.tracks[t].name,
                             trr.x + 4.0f,
                             trr.y + (trr.h - 14.0f) * 0.5f,
                             1.0f,
                             km_color_rgb(220, 230, 245));
                km_draw_pop_clip(&surf->dl);
                for (int b = 0; b < 8; ++b) {
                    KmRect cell = {grid_r.x + hdr_w + 4.0f + (float)b * bar_w, ry + 2.0f, bar_w - 2.0f, row_h - 4.0f};
                    km_draw_rect(&surf->dl, cell, (b & 1) ? km_color_rgb(24, 28, 38) : km_color_rgb(20, 24, 33));
                    km_draw_rect_lines(&surf->dl, cell, 1.0f, km_color_rgb(44, 52, 70));
                }
            }

            for (uint32_t c = 0u; c < st->song.clip_count; ++c) {
                const SummaDawClip* cl = &st->song.clips[c];
                if (cl->track_idx >= n_tracks)
                    continue;
                float  x0 = grid_r.x + hdr_w + 4.0f + ((float)cl->start_tick / (float)bar_ticks) * bar_w;
                float  cw = ((float)cl->duration_tick / (float)bar_ticks) * bar_w;
                float  ry = grid_r.y + 6.0f + (float)cl->track_idx * row_h;
                KmRect cr = {x0 + 1.0f, ry + 3.0f, cw - 3.0f, row_h - 6.0f};
                km_draw_rect(&surf->dl, cr, km_color_rgb(58, 128, 186));
                km_draw_rect_lines(&surf->dl, cr, 1.0f, km_color_rgb(138, 214, 255));
                char plbl[12];
                snprintf(plbl, sizeof(plbl), "P%u", cl->pattern_idx + 1u);
                km_draw_text(
                    &surf->dl, plbl, cr.x + 5.0f, cr.y + (cr.h - 14.0f) * 0.5f, 1.0f, km_color_rgb(242, 248, 255));
            }

            if (st->song.playing) {
                double tot_t = (double)(8u * bar_ticks);
                float  px =
                    grid_r.x + hdr_w + 4.0f + (float)(fmod(st->song.playhead_tick, tot_t) / tot_t) * (bar_w * 8.0f);
                km_draw_line(
                    &surf->dl, px, grid_r.y + 6.0f, px, grid_r.y + grid_r.h - 6.0f, 1.5f, km_color_rgb(130, 245, 165));
            }

            bool lclk = surf->input.mouse_pressed[0];
            bool rclk = surf->input.mouse_pressed[2];
            if ((lclk || rclk) && mx >= grid_r.x + hdr_w + 4.0f && my >= grid_r.y + 6.0f) {
                uint32_t t   = (uint32_t)((my - (grid_r.y + 6.0f)) / row_h);
                int      bar = (int)((mx - (grid_r.x + hdr_w + 4.0f)) / bar_w);
                if (t < n_tracks && bar >= 0 && bar < 8) {
                    uint32_t tk    = (uint32_t)bar * bar_ticks;
                    int32_t  found = -1;
                    for (uint32_t c = 0u; c < st->song.clip_count; ++c) {
                        const SummaDawClip* cl = &st->song.clips[c];
                        if (cl->track_idx == t && tk >= cl->start_tick && tk < cl->start_tick + cl->duration_tick) {
                            found = (int32_t)c;
                            break;
                        }
                    }
                    if (found >= 0) {
                        st->song.clips[found] = st->song.clips[--st->song.clip_count];
                        st->dirty             = true;
                    } else if (lclk) {
                        summa_daw_place_clip(&st->song, t, pi, tk, bar_ticks);
                        st->dirty = true;
                    }
                }
            }
            km_draw_pop_clip(&surf->dl);
        }
    } else if (st->active_tab == 3) {
        KmRect mtr_r = {panel_r.x + 8.0f, panel_r.y + panel_r.h - 68.0f, panel_r.w - 16.0f, 60.0f};
        if (mtr_r.w > 60.0f && mtr_r.h > 30.0f) {
            km_draw_rect(&surf->dl, mtr_r, km_color_rgb(13, 16, 22));
            km_draw_rect_lines(&surf->dl, mtr_r, 1.0f, km_color_rgb(50, 60, 80));
            km_draw_push_clip(&surf->dl, mtr_r);
            uint32_t n_m = (st->song.track_count > 3u ? 3u : st->song.track_count) + 1u;
            float    cw  = (mtr_r.w - 12.0f) / (float)n_m;
            for (uint32_t m = 0; m < n_m; ++m) {
                float       lvl = 0.0f;
                const char* nm  = "Master";
                if (m < st->song.track_count) {
                    nm  = st->song.tracks[m].name;
                    lvl = fmaxf(st->song.tracks[m].mixer.peak_l, st->song.tracks[m].mixer.peak_r);
                } else {
                    lvl = fmaxf(st->song.master_peak_l, st->song.master_peak_r);
                }
                if (lvl > 1.0f)
                    lvl = 1.0f;
                KmRect box = {mtr_r.x + 6.0f + (float)m * cw + 2.0f, mtr_r.y + 6.0f, cw - 6.0f, mtr_r.h - 12.0f};
                km_draw_text(&surf->dl, nm, box.x + 2.0f, box.y + 2.0f, 1.0f, km_color_rgb(185, 200, 225));
                KmRect bg = {box.x + 2.0f, box.y + 22.0f, box.w - 4.0f, 14.0f};
                km_draw_rect(&surf->dl, bg, km_color_rgb(24, 28, 38));
                KmColor lc = lvl > 0.85f ? km_color_rgb(235, 82, 82)
                                         : (lvl > 0.6f ? km_color_rgb(240, 195, 76) : km_color_rgb(84, 216, 136));
                if (lvl > 0.005f)
                    km_draw_rect(&surf->dl, (KmRect){bg.x, bg.y, bg.w * lvl, bg.h}, lc);
            }
            km_draw_pop_clip(&surf->dl);
        }
    }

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
             "DAW %.0f BPM | %s | %s | tick=%.0f",
             st->song.bpm,
             st->song_mode ? "Song" : "Pat",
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

static bool daw_mcp_set_tab(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    DawKernelState* st  = ud;
    int64_t         tab = -1;
    const char*     nm  = km_mcp_arg_str(args, "tab");
    if (nm) {
        if (strcmp(nm, "rack") == 0)
            tab = 0;
        else if (strcmp(nm, "piano") == 0 || strcmp(nm, "piano_roll") == 0)
            tab = 1;
        else if (strcmp(nm, "playlist") == 0)
            tab = 2;
        else if (strcmp(nm, "mixer") == 0)
            tab = 3;
    }
    if (tab < 0)
        km_mcp_arg_i64(args, "tab", &tab);
    if (tab < 0 || tab > 3) {
        *is_err = true;
        snprintf(out, cap, "tab must be 0..3 or rack/piano/playlist/mixer");
        return true;
    }
    st->active_tab = (int)tab;
    *is_err        = false;
    snprintf(out, cap, "active_tab=%d", st->active_tab);
    return true;
}

void daw_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    (void)prefix;
    if (!srv || !state)
        return;
    km_mcp_register_tool(srv,
                         "daw/set_tab",
                         "Switch active DAW tab (0=rack, 1=piano, 2=playlist, 3=mixer)",
                         "{\"type\":\"object\",\"properties\":{\"tab\":{}}}",
                         daw_mcp_set_tab,
                         state);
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
