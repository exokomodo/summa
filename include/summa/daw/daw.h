#ifndef SUMMA_DAW_H
#define SUMMA_DAW_H

/*
 * summa/daw/daw.h — zero-dependency C23 multi-track DAW, sequencer, piano roll,
 * mixer/FX rack, .song.dron, SMF .mid codec, stem bounce, and dynamic music kernel.
 * Single-file STB-style C23 library. Requires summa/sfx.h and summa/dron.h.
 * Define SUMMA_DAW_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/dron/dron.h>
#include <summa/sfx/sfx.h>

/* ── Constants & Types ───────────────────────────────────────────────────── */

enum {
    SUMMA_DAW_MAX_TRACKS    = 16,
    SUMMA_DAW_MAX_PATTERNS  = 16,
    SUMMA_DAW_MAX_STEPS     = 32,
    SUMMA_DAW_MAX_NOTES     = 256,
    SUMMA_DAW_MAX_CLIPS     = 128,
    SUMMA_DAW_MAX_AUTO_PTS  = 128,
    SUMMA_DAW_MAX_DRUM_PADS = 16,
    SUMMA_DAW_MAX_VOICES    = 32,
    SUMMA_DAW_MAX_SECTIONS  = 8,
};

typedef enum {
    SUMMA_DAW_TRACK_SYNTH = 0,
    SUMMA_DAW_TRACK_DRUM_RACK,
    SUMMA_DAW_TRACK_AUDIO,
} SummaDawTrackKind;

typedef enum {
    SUMMA_DAW_AUTO_VOLUME = 0,
    SUMMA_DAW_AUTO_PAN,
    SUMMA_DAW_AUTO_CUTOFF,
    SUMMA_DAW_AUTO_SEND,
    SUMMA_DAW_AUTO_TEMPO,
} SummaDawAutoTarget;

typedef struct {
    bool    active;
    uint8_t velocity;
    float   probability;
    int8_t  pan;
    float   fine_pitch_semi;
} SummaDawStep;

typedef struct {
    uint32_t start_tick;
    uint32_t duration_tick;
    uint8_t  midi_note;
    uint8_t  velocity;
    int8_t   pan;
    int8_t   pitch_bend;
    uint8_t  track_idx;
} SummaDawNote;

typedef struct {
    char         name[48];
    uint32_t     length_ticks;
    uint32_t     step_count;
    float        swing;
    SummaDawStep steps[SUMMA_DAW_MAX_TRACKS][SUMMA_DAW_MAX_STEPS];
    SummaDawNote notes[SUMMA_DAW_MAX_NOTES];
    uint32_t     note_count;
} SummaDawPattern;

typedef struct {
    uint32_t track_idx;
    uint32_t pattern_idx;
    uint32_t start_tick;
    uint32_t duration_tick;
    uint32_t trim_start_tick;
    float    fade_in_sec;
    float    fade_out_sec;
    bool     ghost_linked;
} SummaDawClip;

typedef struct {
    uint32_t           track_idx;
    SummaDawAutoTarget target;
    uint32_t           tick;
    float              value;
} SummaDawAutoPoint;

typedef struct {
    float volume;
    float pan;
    bool  mute;
    bool  solo;
    bool  arm;
    float eq_low_db;
    float eq_mid_db;
    float eq_high_db;
    float comp_thresh;
    float comp_ratio;
    float chorus_mix;
    float delay_mix;
    float delay_ms;
    float delay_fb;
    float reverb_mix;
    float send_bus;
    float peak_l;
    float peak_r;
    float rms_l;
    float rms_r;
} SummaDawMixerChannel;

typedef struct {
    char          name[24];
    SummaSfxPatch patch;
    uint8_t       choke_group;
    float         gain;
    float         pan;
    float*        sample_mono;
    uint32_t      sample_frames;
} SummaDawDrumPad;

typedef struct {
    char                 name[48];
    SummaDawTrackKind    kind;
    SummaSfxPatch        synth_patch;
    SummaDawMixerChannel mixer;
    SummaDawDrumPad      drum_pads[SUMMA_DAW_MAX_DRUM_PADS];
    float*               audio_pcm;
    uint32_t             audio_frames;
    uint8_t              midi_channel;
} SummaDawTrack;

typedef struct {
    char     name[32];
    uint32_t start_tick;
    uint32_t end_tick;
    bool     loop;
} SummaDawSection;

typedef struct {
    char     title[64];
    float    bpm;
    uint32_t ppqn;
    uint8_t  time_num;
    uint8_t  time_den;
    uint32_t sample_rate;

    bool     playing;
    bool     loop;
    bool     metronome;
    bool     count_in;
    uint32_t loop_start_tick;
    uint32_t loop_end_tick;
    double   playhead_tick;
    uint32_t active_pattern;
    uint32_t active_track;

    SummaDawTrack     tracks[SUMMA_DAW_MAX_TRACKS];
    uint32_t          track_count;
    SummaDawPattern   patterns[SUMMA_DAW_MAX_PATTERNS];
    uint32_t          pattern_count;
    SummaDawClip      clips[SUMMA_DAW_MAX_CLIPS];
    uint32_t          clip_count;
    SummaDawAutoPoint auto_pts[SUMMA_DAW_MAX_AUTO_PTS];
    uint32_t          auto_count;
    SummaDawSection   sections[SUMMA_DAW_MAX_SECTIONS];
    uint32_t          section_count;
    int32_t           queued_section;

    float master_volume;
    float master_peak_l;
    float master_peak_r;
} SummaDawSong;

typedef struct SummaDawEngine SummaDawEngine;

/* ── API ─────────────────────────────────────────────────────────────────── */

void summa_daw_song_init(SummaDawSong* song, uint32_t sample_rate);
void summa_daw_song_free(SummaDawSong* song);
void summa_daw_song_load_default_kit(SummaDawTrack* track);

int  summa_daw_add_track(SummaDawSong* song, const char* name, SummaDawTrackKind kind);
int  summa_daw_add_pattern(SummaDawSong* song, const char* name, uint32_t step_count);
bool summa_daw_set_step(
    SummaDawSong* song, uint32_t pat_idx, uint32_t track_idx, uint32_t step_idx, bool active, uint8_t vel);
bool summa_daw_add_note(SummaDawSong* song, uint32_t pat_idx, SummaDawNote note);
void summa_daw_quantize_pattern(SummaDawSong* song, uint32_t pat_idx, uint32_t grid_ticks);
int  summa_daw_place_clip(
    SummaDawSong* song, uint32_t track_idx, uint32_t pat_idx, uint32_t start_tick, uint32_t duration_tick);
bool summa_daw_split_clip(SummaDawSong* song, uint32_t clip_idx, uint32_t split_tick);
bool summa_daw_add_automation(
    SummaDawSong* song, uint32_t track_idx, SummaDawAutoTarget target, uint32_t tick, float value);
int  summa_daw_add_section(SummaDawSong* song, const char* name, uint32_t start_tick, uint32_t end_tick, bool loop);
bool summa_daw_trigger_section(SummaDawSong* song, int32_t section_idx, bool immediate);

SummaDawEngine* summa_daw_engine_create(uint32_t sample_rate);
void            summa_daw_engine_destroy(SummaDawEngine* rt);
void            summa_daw_engine_reset(SummaDawEngine* rt);
void summa_daw_render_block(SummaDawEngine* rt, SummaDawSong* song, float* out_interleaved_stereo, uint32_t frames);

/* track_filter = -1 bounces full master stereo mix; >= 0 isolates that single stem */
float*
summa_daw_bounce_alloc(const SummaDawSong* song, uint32_t max_frames, int32_t track_filter, uint32_t* out_frames);

bool summa_daw_song_to_dron_text(const SummaDawSong* song, bool pretty, char** out_text, size_t* out_len);
bool summa_daw_song_from_dron_text(const char* text, SummaDawSong* out_song, char* err_buf, size_t err_cap);
bool summa_daw_export_midi(const SummaDawSong* song, uint8_t** out_bytes, size_t* out_len);
bool summa_daw_import_midi(const uint8_t* bytes, size_t len, SummaDawSong* out_song, char* err_buf, size_t err_cap);
void summa_daw_free(void* ptr);

#endif /* SUMMA_DAW_H */

/* ── Implementation ──────────────────────────────────────────────────────── */
#ifdef SUMMA_DAW_IMPLEMENTATION
#ifndef SUMMA_DAW_IMPLEMENTATION_ONCE
#define SUMMA_DAW_IMPLEMENTATION_ONCE

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr double SUMMA_DAW_TAU = 6.28318530717958647692;

enum {
    SUMMA_DAW_DELAY_RING_FRAMES  = 24000,
    SUMMA_DAW_CHORUS_RING_FRAMES = 4096,
    SUMMA_DAW_REVERB_COMB_LEN    = 2048,
};

typedef struct {
    bool          active;
    uint32_t      track_idx;
    uint32_t      drum_pad;
    uint8_t       choke_group;
    uint8_t       midi_note;
    float         freq;
    float         vel;
    float         pan;
    SummaSfxPatch patch;
    double        phase;
    double        fm_phase;
    float         prev_fm;
    uint32_t      rng;
    uint32_t      lfsr;
    float         pink[3];
    double        age_sec;
    double        dur_sec;
    float         svf_lp;
    float         svf_bp;
    const float*  sample;
    uint32_t      sample_frames;
    uint32_t      sample_pos;
} SummaDawVoice;

typedef struct {
    float    eq_low_s;
    float    eq_high_s;
    float    comp_env;
    float*   delay_l;
    float*   delay_r;
    uint32_t delay_pos;
    float*   chorus;
    uint32_t chorus_pos;
    double   chorus_lfo;
    float*   reverb_comb[4];
    uint32_t reverb_pos[4];
} SummaDawTrackFx;

struct SummaDawEngine {
    uint32_t        sample_rate;
    SummaDawVoice   voices[SUMMA_DAW_MAX_VOICES];
    SummaDawTrackFx fx[SUMMA_DAW_MAX_TRACKS];
    uint32_t        last_step_fired;
    double          last_tick_fired;
    uint32_t        last_beat_metronome;
    double          metro_env;
    double          metro_phase;
    uint64_t        prob_rng;
};

static float summa_daw__clampf(float v, float lo, float hi) {
    if (!isfinite(v))
        return lo;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static float summa_daw__midi_to_hz(uint8_t note) {
    return 440.0f * powf(2.0f, ((float)note - 69.0f) / 12.0f);
}

void summa_daw_song_load_default_kit(SummaDawTrack* track) {
    if (!track)
        return;
    static const char* const NAMES[SUMMA_DAW_MAX_DRUM_PADS] = {
        "Kick",
        "Snare",
        "ClosedHH",
        "OpenHH",
        "Clap",
        "TomLo",
        "TomMid",
        "TomHi",
        "Rim",
        "Cowbell",
        "Crash",
        "Ride",
        "Perc1",
        "Perc2",
        "FX1",
        "FX2",
    };
    for (uint32_t i = 0; i < SUMMA_DAW_MAX_DRUM_PADS; ++i) {
        SummaDawDrumPad* pad = &track->drum_pads[i];
        snprintf(pad->name, sizeof(pad->name), "%.23s", NAMES[i]);
        pad->gain        = 0.85f;
        pad->pan         = 0.0f;
        pad->choke_group = (i == 2u || i == 3u) ? 1u : 0u; /* ClosedHH chokes OpenHH */
        pad->patch       = summa_sfx_patch_default();
        if (i == 0u) { /* Kick */
            pad->patch.wave        = SUMMA_SFX_WAVE_SINE;
            pad->patch.base_freq   = 155.0f;
            pad->patch.freq_ramp   = -580.0f;
            pad->patch.min_freq    = 42.0f;
            pad->patch.env_attack  = 0.002f;
            pad->patch.env_sustain = 0.04f;
            pad->patch.env_decay   = 0.16f;
            pad->patch.env_punch   = 0.7f;
        } else if (i == 1u || i == 4u) { /* Snare / Clap */
            pad->patch.wave          = SUMMA_SFX_WAVE_WHITE_NOISE;
            pad->patch.base_freq     = 220.0f;
            pad->patch.env_attack    = 0.001f;
            pad->patch.env_sustain   = 0.02f;
            pad->patch.env_decay     = (i == 1u) ? 0.14f : 0.19f;
            pad->patch.filter_mode   = SUMMA_SFX_FILTER_BP;
            pad->patch.filter_cutoff = 2400.0f;
        } else if (i == 2u || i == 3u) { /* Hats */
            pad->patch.wave          = SUMMA_SFX_WAVE_LFSR;
            pad->patch.base_freq     = 900.0f;
            pad->patch.env_attack    = 0.001f;
            pad->patch.env_sustain   = 0.01f;
            pad->patch.env_decay     = (i == 2u) ? 0.045f : 0.28f;
            pad->patch.filter_mode   = SUMMA_SFX_FILTER_HP;
            pad->patch.filter_cutoff = 6500.0f;
        } else {
            pad->patch           = summa_sfx_patch_preset(SUMMA_SFX_PRESET_BLIP, (uint64_t)i + 100ULL);
            pad->patch.env_decay = 0.12f;
        }
    }
}

static void summa_daw__init_mixer(SummaDawMixerChannel* m) {
    memset(m, 0, sizeof(*m));
    m->volume      = 0.8f;
    m->pan         = 0.0f;
    m->comp_thresh = 0.85f;
    m->comp_ratio  = 2.0f;
    m->delay_ms    = 180.0f;
    m->delay_fb    = 0.28f;
}

void summa_daw_song_init(SummaDawSong* song, uint32_t sample_rate) {
    if (!song)
        return;
    memset(song, 0, sizeof(*song));
    snprintf(song->title, sizeof(song->title), "Untitled Song");
    song->bpm             = 120.0f;
    song->ppqn            = 96u;
    song->time_num        = 4u;
    song->time_den        = 4u;
    song->sample_rate     = sample_rate ? sample_rate : 48000u;
    song->loop            = true;
    song->loop_start_tick = 0u;
    song->loop_end_tick   = 96u * 4u * 4u; /* 4 bars */
    song->queued_section  = -1;
    song->master_volume   = 0.85f;

    summa_daw_add_track(song, "Lead Synth", SUMMA_DAW_TRACK_SYNTH);
    summa_daw_add_track(song, "Bass", SUMMA_DAW_TRACK_SYNTH);
    song->tracks[1].synth_patch.wave          = SUMMA_SFX_WAVE_SAW;
    song->tracks[1].synth_patch.filter_mode   = SUMMA_SFX_FILTER_LP;
    song->tracks[1].synth_patch.filter_cutoff = 900.0f;
    summa_daw_add_track(song, "Drums", SUMMA_DAW_TRACK_DRUM_RACK);
    summa_daw_add_pattern(song, "Pattern 1", 16u);
}

void summa_daw_song_free(SummaDawSong* song) {
    if (!song)
        return;
    for (uint32_t t = 0; t < song->track_count; ++t) {
        free(song->tracks[t].audio_pcm);
        song->tracks[t].audio_pcm = nullptr;
        for (uint32_t p = 0; p < SUMMA_DAW_MAX_DRUM_PADS; ++p) {
            free(song->tracks[t].drum_pads[p].sample_mono);
            song->tracks[t].drum_pads[p].sample_mono = nullptr;
        }
    }
    memset(song, 0, sizeof(*song));
}

int summa_daw_add_track(SummaDawSong* song, const char* name, SummaDawTrackKind kind) {
    if (!song || song->track_count >= SUMMA_DAW_MAX_TRACKS)
        return -1;
    int            idx = (int)song->track_count++;
    SummaDawTrack* t   = &song->tracks[idx];
    memset(t, 0, sizeof(*t));
    snprintf(t->name, sizeof(t->name), "%.47s", name ? name : "Track");
    t->kind         = kind;
    t->synth_patch  = summa_sfx_patch_default();
    t->midi_channel = (uint8_t)(kind == SUMMA_DAW_TRACK_DRUM_RACK ? 9u : (uint32_t)idx % 16u);
    summa_daw__init_mixer(&t->mixer);
    if (kind == SUMMA_DAW_TRACK_DRUM_RACK)
        summa_daw_song_load_default_kit(t);
    return idx;
}

int summa_daw_add_pattern(SummaDawSong* song, const char* name, uint32_t step_count) {
    if (!song || song->pattern_count >= SUMMA_DAW_MAX_PATTERNS)
        return -1;
    if (step_count == 0u || step_count > SUMMA_DAW_MAX_STEPS)
        step_count = 16u;
    int              idx = (int)song->pattern_count++;
    SummaDawPattern* pat = &song->patterns[idx];
    memset(pat, 0, sizeof(*pat));
    snprintf(pat->name, sizeof(pat->name), "%.47s", name ? name : "Pattern");
    pat->step_count   = step_count;
    pat->length_ticks = step_count * (song->ppqn ? song->ppqn / 4u : 24u);
    return idx;
}

bool summa_daw_set_step(
    SummaDawSong* song, uint32_t pat_idx, uint32_t track_idx, uint32_t step_idx, bool active, uint8_t vel) {
    if (!song || pat_idx >= song->pattern_count || track_idx >= song->track_count || step_idx >= SUMMA_DAW_MAX_STEPS)
        return false;
    SummaDawStep* st = &song->patterns[pat_idx].steps[track_idx][step_idx];
    st->active       = active;
    st->velocity     = vel ? vel : 100u;
    if (st->probability <= 0.0f)
        st->probability = 1.0f;
    return true;
}

bool summa_daw_add_note(SummaDawSong* song, uint32_t pat_idx, SummaDawNote note) {
    if (!song || pat_idx >= song->pattern_count)
        return false;
    SummaDawPattern* p = &song->patterns[pat_idx];
    if (p->note_count >= SUMMA_DAW_MAX_NOTES)
        return false;
    if (note.duration_tick == 0u)
        note.duration_tick = 24u;
    if (note.velocity == 0u)
        note.velocity = 100u;
    p->notes[p->note_count++] = note;
    return true;
}

void summa_daw_quantize_pattern(SummaDawSong* song, uint32_t pat_idx, uint32_t grid_ticks) {
    if (!song || pat_idx >= song->pattern_count || grid_ticks == 0u)
        return;
    SummaDawPattern* p = &song->patterns[pat_idx];
    for (uint32_t i = 0; i < p->note_count; ++i) {
        uint32_t q             = ((p->notes[i].start_tick + grid_ticks / 2u) / grid_ticks) * grid_ticks;
        p->notes[i].start_tick = q;
    }
}

int summa_daw_place_clip(
    SummaDawSong* song, uint32_t track_idx, uint32_t pat_idx, uint32_t start_tick, uint32_t duration_tick) {
    if (!song || track_idx >= song->track_count || pat_idx >= song->pattern_count ||
        song->clip_count >= SUMMA_DAW_MAX_CLIPS)
        return -1;
    int           idx = (int)song->clip_count++;
    SummaDawClip* c   = &song->clips[idx];
    memset(c, 0, sizeof(*c));
    c->track_idx     = track_idx;
    c->pattern_idx   = pat_idx;
    c->start_tick    = start_tick;
    c->duration_tick = duration_tick ? duration_tick : song->patterns[pat_idx].length_ticks;
    c->ghost_linked  = true;
    return idx;
}

bool summa_daw_split_clip(SummaDawSong* song, uint32_t clip_idx, uint32_t split_tick) {
    if (!song || clip_idx >= song->clip_count || song->clip_count >= SUMMA_DAW_MAX_CLIPS)
        return false;
    SummaDawClip* orig = &song->clips[clip_idx];
    if (split_tick <= orig->start_tick || split_tick >= orig->start_tick + orig->duration_tick)
        return false;
    uint32_t     left_len  = split_tick - orig->start_tick;
    uint32_t     right_len = orig->duration_tick - left_len;
    SummaDawClip right     = *orig;
    orig->duration_tick    = left_len;
    right.start_tick       = split_tick;
    right.duration_tick    = right_len;
    right.trim_start_tick += left_len;
    song->clips[song->clip_count++] = right;
    return true;
}

bool summa_daw_add_automation(
    SummaDawSong* song, uint32_t track_idx, SummaDawAutoTarget target, uint32_t tick, float value) {
    if (!song || song->auto_count >= SUMMA_DAW_MAX_AUTO_PTS)
        return false;
    song->auto_pts[song->auto_count++] = (SummaDawAutoPoint){
        .track_idx = track_idx,
        .target    = target,
        .tick      = tick,
        .value     = value,
    };
    return true;
}

int summa_daw_add_section(SummaDawSong* song, const char* name, uint32_t start_tick, uint32_t end_tick, bool loop) {
    if (!song || song->section_count >= SUMMA_DAW_MAX_SECTIONS || end_tick <= start_tick)
        return -1;
    int              idx = (int)song->section_count++;
    SummaDawSection* s   = &song->sections[idx];
    snprintf(s->name, sizeof(s->name), "%.31s", name ? name : "Section");
    s->start_tick = start_tick;
    s->end_tick   = end_tick;
    s->loop       = loop;
    return idx;
}

bool summa_daw_trigger_section(SummaDawSong* song, int32_t section_idx, bool immediate) {
    if (!song || section_idx < 0 || (uint32_t)section_idx >= song->section_count)
        return false;
    if (immediate) {
        const SummaDawSection* s = &song->sections[section_idx];
        song->playhead_tick      = (double)s->start_tick;
        song->loop_start_tick    = s->start_tick;
        song->loop_end_tick      = s->end_tick;
        song->loop               = s->loop;
        song->queued_section     = -1;
    } else {
        song->queued_section = section_idx;
    }
    return true;
}

SummaDawEngine* summa_daw_engine_create(uint32_t sample_rate) {
    SummaDawEngine* rt = calloc(1u, sizeof(*rt));
    if (!rt)
        return nullptr;
    rt->sample_rate     = sample_rate ? sample_rate : 48000u;
    rt->last_tick_fired = -1.0;
    rt->last_step_fired = UINT32_MAX;
    rt->prob_rng        = 0x736f6e67646177ULL;
    for (uint32_t t = 0; t < SUMMA_DAW_MAX_TRACKS; ++t) {
        rt->fx[t].delay_l = calloc(SUMMA_DAW_DELAY_RING_FRAMES, sizeof(float));
        rt->fx[t].delay_r = calloc(SUMMA_DAW_DELAY_RING_FRAMES, sizeof(float));
        rt->fx[t].chorus  = calloc(SUMMA_DAW_CHORUS_RING_FRAMES, sizeof(float));
        for (int c = 0; c < 4; ++c)
            rt->fx[t].reverb_comb[c] = calloc(SUMMA_DAW_REVERB_COMB_LEN, sizeof(float));
    }
    return rt;
}

void summa_daw_engine_destroy(SummaDawEngine* rt) {
    if (!rt)
        return;
    for (uint32_t t = 0; t < SUMMA_DAW_MAX_TRACKS; ++t) {
        free(rt->fx[t].delay_l);
        free(rt->fx[t].delay_r);
        free(rt->fx[t].chorus);
        for (int c = 0; c < 4; ++c)
            free(rt->fx[t].reverb_comb[c]);
    }
    free(rt);
}

void summa_daw_engine_reset(SummaDawEngine* rt) {
    if (!rt)
        return;
    memset(rt->voices, 0, sizeof(rt->voices));
    rt->last_tick_fired     = -1.0;
    rt->last_step_fired     = UINT32_MAX;
    rt->last_beat_metronome = UINT32_MAX;
    rt->metro_env           = 0.0;
}

static void summa_daw__spawn_voice(SummaDawEngine*      rt,
                                   uint32_t             track_idx,
                                   const SummaSfxPatch* patch,
                                   uint8_t              midi_note,
                                   float                vel,
                                   float                pan,
                                   double               dur_sec,
                                   uint32_t             drum_pad,
                                   uint8_t              choke_group,
                                   const float*         sample,
                                   uint32_t             sample_frames) {
    if (choke_group > 0u) {
        for (uint32_t v = 0; v < SUMMA_DAW_MAX_VOICES; ++v) {
            if (rt->voices[v].active && rt->voices[v].track_idx == track_idx &&
                rt->voices[v].choke_group == choke_group) {
                rt->voices[v].active = false;
            }
        }
    }
    SummaDawVoice* slot = &rt->voices[0];
    double         best = -1.0;
    for (uint32_t v = 0; v < SUMMA_DAW_MAX_VOICES; ++v) {
        if (!rt->voices[v].active) {
            slot = &rt->voices[v];
            break;
        }
        if (rt->voices[v].age_sec > best) {
            best = rt->voices[v].age_sec;
            slot = &rt->voices[v];
        }
    }
    memset(slot, 0, sizeof(*slot));
    slot->active        = true;
    slot->track_idx     = track_idx;
    slot->drum_pad      = drum_pad;
    slot->choke_group   = choke_group;
    slot->midi_note     = midi_note;
    slot->patch         = patch ? *patch : summa_sfx_patch_default();
    slot->freq          = (drum_pad != UINT32_MAX) ? slot->patch.base_freq : summa_daw__midi_to_hz(midi_note);
    slot->vel           = vel;
    slot->pan           = pan;
    slot->dur_sec       = dur_sec > 0.03 ? dur_sec : 0.15;
    slot->rng           = 0x13572468u ^ (uint32_t)(midi_note + 1u);
    slot->lfsr          = 0x7FFFu;
    slot->sample        = sample;
    slot->sample_frames = sample_frames;
}

static float summa_daw__eval_auto(
    const SummaDawSong* song, uint32_t track_idx, SummaDawAutoTarget target, double tick, float fallback) {
    float  best_val = fallback;
    double best_dt  = 1e18;
    bool   found    = false;
    for (uint32_t i = 0; i < song->auto_count; ++i) {
        const SummaDawAutoPoint* a = &song->auto_pts[i];
        if (a->track_idx != track_idx || a->target != target)
            continue;
        if ((double)a->tick <= tick && (tick - (double)a->tick) < best_dt) {
            best_dt  = tick - (double)a->tick;
            best_val = a->value;
            found    = true;
        }
    }
    return found ? best_val : fallback;
}

void summa_daw_render_block(SummaDawEngine* rt, SummaDawSong* song, float* out_interleaved_stereo, uint32_t frames) {
    if (!out_interleaved_stereo || frames == 0u)
        return;
    memset(out_interleaved_stereo, 0, (size_t)frames * 2u * sizeof(float));
    if (!rt || !song || !song->playing)
        return;

    uint32_t sr         = song->sample_rate ? song->sample_rate : rt->sample_rate;
    double   dt         = 1.0 / (double)sr;
    uint32_t ppqn       = song->ppqn ? song->ppqn : 96u;
    uint32_t step_ticks = ppqn / 4u;
    if (step_ticks == 0u)
        step_ticks = 24u;

    bool any_solo = false;
    for (uint32_t t = 0; t < song->track_count; ++t) {
        if (song->tracks[t].mixer.solo)
            any_solo = true;
    }

    float tr_acc_sq_l[SUMMA_DAW_MAX_TRACKS] = {0};
    float tr_acc_sq_r[SUMMA_DAW_MAX_TRACKS] = {0};
    float tr_peak_l[SUMMA_DAW_MAX_TRACKS]   = {0};
    float tr_peak_r[SUMMA_DAW_MAX_TRACKS]   = {0};
    float m_pk_l = 0.0f, m_pk_r = 0.0f;

    for (uint32_t s = 0; s < frames; ++s) {
        float  eff_bpm       = summa_daw__eval_auto(song, 0u, SUMMA_DAW_AUTO_TEMPO, song->playhead_tick, song->bpm);
        double ticks_per_smp = ((double)eff_bpm * (double)ppqn) / (60.0 * (double)sr);
        double prev_tick     = rt->last_tick_fired;
        double cur_tick      = song->playhead_tick;

        /* Dynamic section quantized transition at bar boundary */
        if (song->queued_section >= 0 && (uint32_t)song->queued_section < song->section_count) {
            uint32_t bar_ticks = ppqn * (uint32_t)(song->time_num ? song->time_num : 4u);
            if (prev_tick >= 0.0 && ((uint32_t)cur_tick / bar_ticks) != ((uint32_t)prev_tick / bar_ticks)) {
                const SummaDawSection* sec = &song->sections[song->queued_section];
                cur_tick                   = (double)sec->start_tick;
                song->playhead_tick        = cur_tick;
                song->loop_start_tick      = sec->start_tick;
                song->loop_end_tick        = sec->end_tick;
                song->loop                 = sec->loop;
                song->queued_section       = -1;
                prev_tick                  = cur_tick - 0.001;
            }
        }

        /* Step & piano-roll event triggers */
        if (song->clip_count == 0u && song->active_pattern < song->pattern_count) {
            const SummaDawPattern* pat      = &song->patterns[song->active_pattern];
            uint32_t               sc       = pat->step_count ? pat->step_count : 16u;
            uint32_t               cur_step = ((uint32_t)cur_tick / step_ticks) % sc;
            if (cur_step != rt->last_step_fired) {
                rt->last_step_fired = cur_step;
                for (uint32_t t = 0; t < song->track_count; ++t) {
                    const SummaDawStep* st = &pat->steps[t][cur_step];
                    if (!st->active)
                        continue;
                    if (st->probability < 0.999f) {
                        uint64_t x = rt->prob_rng ? rt->prob_rng : 1ULL;
                        x ^= x >> 12;
                        x ^= x << 25;
                        x ^= x >> 27;
                        rt->prob_rng = x;
                        float r      = (float)((x >> 40) & 0xffffu) / 65535.0f;
                        if (r > st->probability)
                            continue;
                    }
                    const SummaDawTrack* tr  = &song->tracks[t];
                    float                vel = (float)st->velocity / 127.0f;
                    float                pan = (float)st->pan / 100.0f;
                    if (tr->kind == SUMMA_DAW_TRACK_DRUM_RACK) {
                        uint32_t               pidx = cur_step % 4u;
                        const SummaDawDrumPad* pad  = &tr->drum_pads[pidx];
                        summa_daw__spawn_voice(rt,
                                               t,
                                               &pad->patch,
                                               (uint8_t)(36u + pidx),
                                               vel * pad->gain,
                                               pan + pad->pan,
                                               0.35,
                                               pidx,
                                               pad->choke_group,
                                               pad->sample_mono,
                                               pad->sample_frames);
                    } else {
                        summa_daw__spawn_voice(rt,
                                               t,
                                               &tr->synth_patch,
                                               (uint8_t)(60u + (cur_step % 8u)),
                                               vel,
                                               pan,
                                               0.25,
                                               UINT32_MAX,
                                               0u,
                                               nullptr,
                                               0u);
                    }
                }
            }
            for (uint32_t n = 0; n < pat->note_count; ++n) {
                const SummaDawNote* nt = &pat->notes[n];
                double              pl = (double)(pat->length_ticks ? pat->length_ticks : (sc * step_ticks));
                double              wt = fmod(cur_tick, pl);
                double              pw = prev_tick >= 0.0 ? fmod(prev_tick, pl) : -1.0;
                if ((pw < 0.0 || wt < pw || (pw < (double)nt->start_tick && wt >= (double)nt->start_tick)) &&
                    wt >= (double)nt->start_tick && wt < (double)nt->start_tick + 1.5) {
                    uint32_t             ti    = nt->track_idx < song->track_count ? nt->track_idx : 0u;
                    const SummaDawTrack* tr    = &song->tracks[ti];
                    double               dur_s = ((double)nt->duration_tick / (double)ppqn) * (60.0 / (double)eff_bpm);
                    if (tr->kind == SUMMA_DAW_TRACK_DRUM_RACK) {
                        uint32_t pidx =
                            (nt->midi_note >= 36u ? (nt->midi_note - 36u) : nt->midi_note) % SUMMA_DAW_MAX_DRUM_PADS;
                        const SummaDawDrumPad* pad = &tr->drum_pads[pidx];
                        summa_daw__spawn_voice(rt,
                                               ti,
                                               &pad->patch,
                                               nt->midi_note,
                                               ((float)nt->velocity / 127.0f) * pad->gain,
                                               (float)nt->pan / 100.0f,
                                               dur_s,
                                               pidx,
                                               pad->choke_group,
                                               pad->sample_mono,
                                               pad->sample_frames);
                    } else {
                        summa_daw__spawn_voice(rt,
                                               ti,
                                               &tr->synth_patch,
                                               nt->midi_note,
                                               (float)nt->velocity / 127.0f,
                                               (float)nt->pan / 100.0f,
                                               dur_s,
                                               UINT32_MAX,
                                               0u,
                                               nullptr,
                                               0u);
                    }
                }
            }
        } else {
            for (uint32_t c = 0; c < song->clip_count; ++c) {
                const SummaDawClip* cl = &song->clips[c];
                if (cl->pattern_idx >= song->pattern_count || cl->track_idx >= song->track_count)
                    continue;
                if (cur_tick < (double)cl->start_tick || cur_tick >= (double)(cl->start_tick + cl->duration_tick))
                    continue;
                const SummaDawPattern* pat = &song->patterns[cl->pattern_idx];
                double                 lt  = (cur_tick - (double)cl->start_tick) + (double)cl->trim_start_tick;
                double                 plt = (prev_tick >= (double)cl->start_tick)
                                                 ? (prev_tick - (double)cl->start_tick) + (double)cl->trim_start_tick
                                                 : -1.0;
                uint32_t               sc  = pat->step_count ? pat->step_count : 16u;
                uint32_t               cur_step = ((uint32_t)lt / step_ticks) % sc;
                uint32_t               old_step = (plt >= 0.0) ? (((uint32_t)plt / step_ticks) % sc) : UINT32_MAX;
                if (cur_step != old_step) {
                    const SummaDawStep* st = &pat->steps[cl->track_idx][cur_step];
                    if (st->active) {
                        const SummaDawTrack* tr = &song->tracks[cl->track_idx];
                        if (tr->kind == SUMMA_DAW_TRACK_DRUM_RACK) {
                            uint32_t               pidx = cur_step % 4u;
                            const SummaDawDrumPad* pad  = &tr->drum_pads[pidx];
                            summa_daw__spawn_voice(rt,
                                                   cl->track_idx,
                                                   &pad->patch,
                                                   (uint8_t)(36u + pidx),
                                                   ((float)st->velocity / 127.0f) * pad->gain,
                                                   0.0f,
                                                   0.3,
                                                   pidx,
                                                   pad->choke_group,
                                                   pad->sample_mono,
                                                   pad->sample_frames);
                        } else {
                            summa_daw__spawn_voice(rt,
                                                   cl->track_idx,
                                                   &tr->synth_patch,
                                                   60u,
                                                   (float)st->velocity / 127.0f,
                                                   0.0f,
                                                   0.25,
                                                   UINT32_MAX,
                                                   0u,
                                                   nullptr,
                                                   0u);
                        }
                    }
                }
                for (uint32_t n = 0; n < pat->note_count; ++n) {
                    const SummaDawNote* nt = &pat->notes[n];
                    if ((plt < (double)nt->start_tick && lt >= (double)nt->start_tick)) {
                        const SummaDawTrack* tr = &song->tracks[cl->track_idx];
                        double dur_s = ((double)nt->duration_tick / (double)ppqn) * (60.0 / (double)eff_bpm);
                        summa_daw__spawn_voice(rt,
                                               cl->track_idx,
                                               &tr->synth_patch,
                                               nt->midi_note,
                                               (float)nt->velocity / 127.0f,
                                               (float)nt->pan / 100.0f,
                                               dur_s,
                                               UINT32_MAX,
                                               0u,
                                               nullptr,
                                               0u);
                    }
                }
            }
        }

        /* Render active voices into per-track mono sum */
        float track_sum[SUMMA_DAW_MAX_TRACKS] = {0};
        for (uint32_t v = 0; v < SUMMA_DAW_MAX_VOICES; ++v) {
            SummaDawVoice* vc = &rt->voices[v];
            if (!vc->active || vc->track_idx >= song->track_count)
                continue;
            float sig = 0.0f;
            if (vc->sample && vc->sample_frames > 0u) {
                if (vc->sample_pos < vc->sample_frames)
                    sig = vc->sample[vc->sample_pos++];
                else
                    vc->active = false;
            } else {
                float atk = vc->patch.env_attack > 0.001f ? vc->patch.env_attack : 0.001f;
                float dec = vc->patch.env_decay > 0.01f ? vc->patch.env_decay : 0.08f;
                float env = 1.0f;
                if (vc->age_sec < (double)atk) {
                    env = (float)(vc->age_sec / (double)atk);
                } else if (vc->age_sec > vc->dur_sec) {
                    double rel = (vc->age_sec - vc->dur_sec) / (double)dec;
                    env        = rel < 1.0 ? (float)(1.0 - rel) : 0.0f;
                    if (rel >= 1.0)
                        vc->active = false;
                }
                double fhz = (double)vc->freq;
                if (vc->drum_pad != UINT32_MAX) {
                    fhz += (double)vc->patch.freq_ramp * vc->age_sec;
                    if (fhz < (double)vc->patch.min_freq)
                        fhz = (double)vc->patch.min_freq;
                }
                vc->phase += fhz * dt;
                vc->fm_phase += fhz * dt;
                sig = summa_sfx_eval_osc(vc->patch.wave,
                                         vc->phase,
                                         vc->patch.duty,
                                         &vc->fm_phase,
                                         vc->patch.fm_ratio,
                                         vc->patch.fm_depth,
                                         vc->patch.fm_feedback,
                                         &vc->prev_fm,
                                         &vc->lfsr,
                                         &vc->rng,
                                         vc->pink);
                if (vc->patch.filter_mode != SUMMA_SFX_FILTER_OFF) {
                    float cut = summa_daw__eval_auto(
                        song, vc->track_idx, SUMMA_DAW_AUTO_CUTOFF, cur_tick, vc->patch.filter_cutoff);
                    float fc = summa_daw__clampf(cut, 50.0f, (float)sr * 0.42f);
                    float f  = 2.0f * sinf((float)(SUMMA_DAW_TAU * 0.5 * (double)fc / (double)sr));
                    float q  = 1.0f - summa_daw__clampf(vc->patch.filter_resonance, 0.05f, 0.9f);
                    float hp = sig - vc->svf_lp - q * vc->svf_bp;
                    vc->svf_bp += f * hp;
                    vc->svf_lp += f * vc->svf_bp;
                    if (vc->patch.filter_mode == SUMMA_SFX_FILTER_LP)
                        sig = vc->svf_lp;
                    else if (vc->patch.filter_mode == SUMMA_SFX_FILTER_HP)
                        sig = hp;
                    else if (vc->patch.filter_mode == SUMMA_SFX_FILTER_BP)
                        sig = vc->svf_bp;
                }
                sig *= env * vc->vel * vc->patch.volume;
            }
            track_sum[vc->track_idx] += sig;
            vc->age_sec += dt;
        }

        /* Track mixer + FX insert rack (EQ + Compressor + Chorus + Delay + Reverb) */
        float master_l = 0.0f;
        float master_r = 0.0f;
        for (uint32_t t = 0; t < song->track_count; ++t) {
            const SummaDawMixerChannel* mx = &song->tracks[t].mixer;
            SummaDawTrackFx*            fx = &rt->fx[t];
            float                       in = track_sum[t];

            /* Simple 2-band shelving EQ tilt */
            fx->eq_low_s  = fx->eq_low_s * 0.96f + in * 0.04f;
            float eq_high = in - fx->eq_low_s;
            float g_lo    = powf(10.0f, mx->eq_low_db / 20.0f);
            float g_hi    = powf(10.0f, mx->eq_high_db / 20.0f);
            float sig     = fx->eq_low_s * g_lo + eq_high * g_hi;

            /* Compressor */
            float abs_s  = fabsf(sig);
            fx->comp_env = fx->comp_env * 0.995f + abs_s * 0.005f;
            if (fx->comp_env > mx->comp_thresh && mx->comp_ratio > 1.0f) {
                float over = fx->comp_env - mx->comp_thresh;
                float gain = (mx->comp_thresh + over / mx->comp_ratio) / (fx->comp_env + 1e-5f);
                sig *= gain;
            }

            /* Chorus */
            if (mx->chorus_mix > 0.005f && fx->chorus) {
                fx->chorus_lfo += 1.8 * dt;
                float    mod_s = 140.0f + sinf((float)(fx->chorus_lfo * SUMMA_DAW_TAU)) * 60.0f;
                uint32_t rp =
                    (fx->chorus_pos + SUMMA_DAW_CHORUS_RING_FRAMES - (uint32_t)mod_s) % SUMMA_DAW_CHORUS_RING_FRAMES;
                fx->chorus[fx->chorus_pos] = sig;
                float wet                  = fx->chorus[rp];
                fx->chorus_pos             = (fx->chorus_pos + 1u) % SUMMA_DAW_CHORUS_RING_FRAMES;
                sig                        = sig * (1.0f - mx->chorus_mix * 0.4f) + wet * mx->chorus_mix;
            }

            float vol = summa_daw__eval_auto(song, t, SUMMA_DAW_AUTO_VOLUME, cur_tick, mx->volume);
            float pan =
                summa_daw__clampf(summa_daw__eval_auto(song, t, SUMMA_DAW_AUTO_PAN, cur_tick, mx->pan), -1.0f, 1.0f);
            float gl   = cosf((pan + 1.0f) * 0.25f * 3.14159265f) * vol;
            float gr   = sinf((pan + 1.0f) * 0.25f * 3.14159265f) * vol;
            float sl   = sig * gl;
            float sr_s = sig * gr;

            /* Ping-pong stereo delay */
            if (mx->delay_mix > 0.005f && fx->delay_l && fx->delay_r) {
                uint32_t dlen = (uint32_t)(summa_daw__clampf(mx->delay_ms, 10.0f, 450.0f) * 0.001f * (float)sr);
                if (dlen >= SUMMA_DAW_DELAY_RING_FRAMES)
                    dlen = SUMMA_DAW_DELAY_RING_FRAMES - 1u;
                uint32_t rp = (fx->delay_pos + SUMMA_DAW_DELAY_RING_FRAMES - dlen) % SUMMA_DAW_DELAY_RING_FRAMES;
                float    dl = fx->delay_l[rp];
                float    dr = fx->delay_r[rp];
                float    fb = summa_daw__clampf(mx->delay_fb, 0.0f, 0.85f);
                fx->delay_l[fx->delay_pos] = sl + dr * fb;
                fx->delay_r[fx->delay_pos] = sr_s + dl * fb;
                fx->delay_pos              = (fx->delay_pos + 1u) % SUMMA_DAW_DELAY_RING_FRAMES;
                sl += dl * mx->delay_mix;
                sr_s += dr * mx->delay_mix;
            }

            /* Schroeder 4-comb reverb */
            if (mx->reverb_mix > 0.005f) {
                static const uint32_t COMB_LENS[4] = {1116u, 1188u, 1277u, 1356u};
                float                 rsum         = 0.0f;
                for (int c = 0; c < 4; ++c) {
                    if (!fx->reverb_comb[c])
                        continue;
                    uint32_t len            = COMB_LENS[c];
                    uint32_t pos            = fx->reverb_pos[c];
                    float    y              = fx->reverb_comb[c][pos];
                    fx->reverb_comb[c][pos] = (sl + sr_s) * 0.25f + y * 0.72f;
                    fx->reverb_pos[c]       = (pos + 1u) % len;
                    rsum += y;
                }
                sl += rsum * 0.25f * mx->reverb_mix;
                sr_s += rsum * 0.25f * mx->reverb_mix;
            }

            bool audible = (!mx->mute) && (!any_solo || mx->solo);
            if (!audible) {
                sl   = 0.0f;
                sr_s = 0.0f;
            }
            if (fabsf(sl) > tr_peak_l[t])
                tr_peak_l[t] = fabsf(sl);
            if (fabsf(sr_s) > tr_peak_r[t])
                tr_peak_r[t] = fabsf(sr_s);
            tr_acc_sq_l[t] += sl * sl;
            tr_acc_sq_r[t] += sr_s * sr_s;

            master_l += sl;
            master_r += sr_s;
        }

        /* Metronome click */
        if (song->metronome) {
            uint32_t beat = (uint32_t)cur_tick / ppqn;
            if (beat != rt->last_beat_metronome) {
                rt->last_beat_metronome = beat;
                rt->metro_env           = 1.0;
                rt->metro_phase         = 0.0;
            }
            if (rt->metro_env > 0.001) {
                double mhz =
                    ((rt->last_beat_metronome % (song->time_num ? song->time_num : 4u)) == 0u) ? 1400.0 : 950.0;
                rt->metro_phase += mhz * dt;
                float mc = sinf((float)(rt->metro_phase * SUMMA_DAW_TAU)) * (float)rt->metro_env * 0.25f;
                master_l += mc;
                master_r += mc;
                rt->metro_env *= 0.996;
            }
        }

        /* Master soft-limiter */
        master_l = tanhf(master_l * song->master_volume);
        master_r = tanhf(master_r * song->master_volume);
        if (fabsf(master_l) > m_pk_l)
            m_pk_l = fabsf(master_l);
        if (fabsf(master_r) > m_pk_r)
            m_pk_r = fabsf(master_r);
        out_interleaved_stereo[s * 2u]      = master_l;
        out_interleaved_stereo[s * 2u + 1u] = master_r;

        rt->last_tick_fired = cur_tick;
        song->playhead_tick += ticks_per_smp;
        if (song->loop && song->loop_end_tick > song->loop_start_tick &&
            song->playhead_tick >= (double)song->loop_end_tick) {
            song->playhead_tick = (double)song->loop_start_tick;
            rt->last_step_fired = UINT32_MAX;
        }
    }

    for (uint32_t t = 0; t < song->track_count; ++t) {
        song->tracks[t].mixer.peak_l = tr_peak_l[t];
        song->tracks[t].mixer.peak_r = tr_peak_r[t];
        song->tracks[t].mixer.rms_l  = sqrtf(tr_acc_sq_l[t] / (float)frames);
        song->tracks[t].mixer.rms_r  = sqrtf(tr_acc_sq_r[t] / (float)frames);
    }
    song->master_peak_l = m_pk_l;
    song->master_peak_r = m_pk_r;
}

float*
summa_daw_bounce_alloc(const SummaDawSong* song_in, uint32_t max_frames, int32_t track_filter, uint32_t* out_frames) {
    if (!song_in || max_frames == 0u)
        return nullptr;
    SummaDawSong copy = *song_in;
    for (uint32_t t = 0; t < copy.track_count; ++t) {
        if (track_filter >= 0) {
            copy.tracks[t].mixer.solo = ((int32_t)t == track_filter);
            copy.tracks[t].mixer.mute = ((int32_t)t != track_filter);
        }
    }
    copy.playing       = true;
    copy.playhead_tick = 0.0;
    float* pcm         = calloc((size_t)max_frames * 2u, sizeof(float));
    if (!pcm)
        return nullptr;

    SummaDawEngine* rt = summa_daw_engine_create(copy.sample_rate);
    if (!rt) {
        free(pcm);
        return nullptr;
    }
    uint32_t pos = 0u;
    while (pos < max_frames) {
        uint32_t chunk = (max_frames - pos > 512u) ? 512u : (max_frames - pos);
        summa_daw_render_block(rt, &copy, pcm + (size_t)pos * 2u, chunk);
        pos += chunk;
    }
    summa_daw_engine_destroy(rt);
    if (out_frames)
        *out_frames = max_frames;
    return pcm;
}

bool summa_daw_song_to_dron_text(const SummaDawSong* song, bool pretty, char** out_text, size_t* out_len) {
    if (!song || !out_text)
        return false;
    SummaDron m = summa_dron_make_map();
    summa_dron_map_set(&m, summa_dron_make_keyword("title"), summa_dron_make_string(song->title));
    summa_dron_map_set(&m, summa_dron_make_keyword("bpm"), summa_dron_make_float(song->bpm));
    summa_dron_map_set(&m, summa_dron_make_keyword("ppqn"), summa_dron_make_int(song->ppqn));
    summa_dron_map_set(&m, summa_dron_make_keyword("time-num"), summa_dron_make_int(song->time_num));
    summa_dron_map_set(&m, summa_dron_make_keyword("time-den"), summa_dron_make_int(song->time_den));
    summa_dron_map_set(&m, summa_dron_make_keyword("master-volume"), summa_dron_make_float(song->master_volume));

    SummaDron tracks = summa_dron_make_list();
    for (uint32_t t = 0; t < song->track_count; ++t) {
        const SummaDawTrack* tr = &song->tracks[t];
        SummaDron            tm = summa_dron_make_map();
        summa_dron_map_set(&tm, summa_dron_make_keyword("name"), summa_dron_make_string(tr->name));
        summa_dron_map_set(&tm, summa_dron_make_keyword("kind"), summa_dron_make_int((int64_t)tr->kind));
        summa_dron_map_set(&tm, summa_dron_make_keyword("volume"), summa_dron_make_float(tr->mixer.volume));
        summa_dron_map_set(&tm, summa_dron_make_keyword("pan"), summa_dron_make_float(tr->mixer.pan));
        summa_dron_map_set(&tm, summa_dron_make_keyword("mute"), summa_dron_make_bool(tr->mixer.mute));
        summa_dron_map_set(&tm, summa_dron_make_keyword("delay-mix"), summa_dron_make_float(tr->mixer.delay_mix));
        summa_dron_map_set(&tm, summa_dron_make_keyword("reverb-mix"), summa_dron_make_float(tr->mixer.reverb_mix));
        summa_dron_list_push(&tracks, tm);
    }
    summa_dron_map_set(&m, summa_dron_make_keyword("tracks"), tracks);

    SummaDron pats = summa_dron_make_list();
    for (uint32_t p = 0; p < song->pattern_count; ++p) {
        const SummaDawPattern* pt = &song->patterns[p];
        SummaDron              pm = summa_dron_make_map();
        summa_dron_map_set(&pm, summa_dron_make_keyword("name"), summa_dron_make_string(pt->name));
        summa_dron_map_set(&pm, summa_dron_make_keyword("steps"), summa_dron_make_int(pt->step_count));
        summa_dron_map_set(&pm, summa_dron_make_keyword("swing"), summa_dron_make_float(pt->swing));
        SummaDron notes = summa_dron_make_list();
        for (uint32_t n = 0; n < pt->note_count; ++n) {
            SummaDron nm = summa_dron_make_map();
            summa_dron_map_set(&nm, summa_dron_make_keyword("track"), summa_dron_make_int(pt->notes[n].track_idx));
            summa_dron_map_set(&nm, summa_dron_make_keyword("start"), summa_dron_make_int(pt->notes[n].start_tick));
            summa_dron_map_set(&nm, summa_dron_make_keyword("dur"), summa_dron_make_int(pt->notes[n].duration_tick));
            summa_dron_map_set(&nm, summa_dron_make_keyword("note"), summa_dron_make_int(pt->notes[n].midi_note));
            summa_dron_map_set(&nm, summa_dron_make_keyword("vel"), summa_dron_make_int(pt->notes[n].velocity));
            summa_dron_list_push(&notes, nm);
        }
        summa_dron_map_set(&pm, summa_dron_make_keyword("notes"), notes);

        SummaDron step_list = summa_dron_make_list();
        for (uint32_t t = 0; t < song->track_count; ++t) {
            for (uint32_t st = 0; st < pt->step_count; ++st) {
                if (!pt->steps[t][st].active)
                    continue;
                SummaDron sm = summa_dron_make_map();
                summa_dron_map_set(&sm, summa_dron_make_keyword("track"), summa_dron_make_int(t));
                summa_dron_map_set(&sm, summa_dron_make_keyword("step"), summa_dron_make_int(st));
                summa_dron_map_set(
                    &sm, summa_dron_make_keyword("vel"), summa_dron_make_int(pt->steps[t][st].velocity));
                summa_dron_list_push(&step_list, sm);
            }
        }
        summa_dron_map_set(&pm, summa_dron_make_keyword("active-steps"), step_list);
        summa_dron_list_push(&pats, pm);
    }
    summa_dron_map_set(&m, summa_dron_make_keyword("patterns"), pats);

    SummaDron            tagged = summa_dron_make_tagged("DawSong", m);
    SummaDronBytesResult res    = summa_dron_format_text(&tagged, pretty);
    summa_dron_free(&tagged);
    if (!res.ok || !res.buffer.data) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    *out_text = (char*)res.buffer.data;
    if (out_len)
        *out_len = res.buffer.len;
    return true;
}

static int64_t summa_daw__dron_i(const SummaDron* m, const char* kw, int64_t def) {
    const SummaDron* v = summa_dron_map_get_keyword(m, kw);
    if (!v)
        return def;
    if (v->type == SummaDronInt)
        return v->as.integer;
    if (v->type == SummaDronFloat)
        return (int64_t)v->as.floating;
    return def;
}

static double summa_daw__dron_f(const SummaDron* m, const char* kw, double def) {
    const SummaDron* v = summa_dron_map_get_keyword(m, kw);
    if (!v)
        return def;
    if (v->type == SummaDronFloat)
        return v->as.floating;
    if (v->type == SummaDronInt)
        return (double)v->as.integer;
    return def;
}

bool summa_daw_song_from_dron_text(const char* text, SummaDawSong* out_song, char* err_buf, size_t err_cap) {
    if (!text || !out_song)
        return false;
    SummaDronResult parsed = summa_dron_parse_cstr(text);
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "%.120s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "expected DawSong map");
        summa_dron_free(&parsed.value);
        return false;
    }

    summa_daw_song_init(out_song, 48000u);
    out_song->track_count   = 0u;
    out_song->pattern_count = 0u;

    const SummaDron* tv = summa_dron_map_get_keyword(m, "title");
    if (tv && tv->type == SummaDronString && tv->as.slice.data)
        snprintf(out_song->title, sizeof(out_song->title), "%.63s", tv->as.slice.data);
    out_song->bpm           = (float)summa_daw__dron_f(m, "bpm", 120.0);
    out_song->ppqn          = (uint32_t)summa_daw__dron_i(m, "ppqn", 96);
    out_song->master_volume = (float)summa_daw__dron_f(m, "master-volume", 0.85);

    const SummaDron* tracks = summa_dron_map_get_keyword(m, "tracks");
    if (tracks && tracks->type == SummaDronList) {
        for (size_t i = 0; i < tracks->as.list.len && out_song->track_count < SUMMA_DAW_MAX_TRACKS; ++i) {
            const SummaDron* tm = &tracks->as.list.items[i];
            if (tm->type != SummaDronMap)
                continue;
            const SummaDron* nm = summa_dron_map_get_keyword(tm, "name");
            const char* tname = (nm && nm->type == SummaDronString && nm->as.slice.data) ? nm->as.slice.data : "Track";
            int         kind  = (int)summa_daw__dron_i(tm, "kind", 0);
            int         ti    = summa_daw_add_track(out_song, tname, (SummaDawTrackKind)kind);
            if (ti >= 0) {
                out_song->tracks[ti].mixer.volume     = (float)summa_daw__dron_f(tm, "volume", 0.8);
                out_song->tracks[ti].mixer.pan        = (float)summa_daw__dron_f(tm, "pan", 0.0);
                out_song->tracks[ti].mixer.delay_mix  = (float)summa_daw__dron_f(tm, "delay-mix", 0.0);
                out_song->tracks[ti].mixer.reverb_mix = (float)summa_daw__dron_f(tm, "reverb-mix", 0.0);
                const SummaDron* mv                   = summa_dron_map_get_keyword(tm, "mute");
                if (mv && mv->type == SummaDronBool)
                    out_song->tracks[ti].mixer.mute = mv->as.boolean;
            }
        }
    }
    if (out_song->track_count == 0u)
        summa_daw_add_track(out_song, "Synth", SUMMA_DAW_TRACK_SYNTH);

    const SummaDron* pats = summa_dron_map_get_keyword(m, "patterns");
    if (pats && pats->type == SummaDronList) {
        for (size_t p = 0; p < pats->as.list.len && out_song->pattern_count < SUMMA_DAW_MAX_PATTERNS; ++p) {
            const SummaDron* pm = &pats->as.list.items[p];
            if (pm->type != SummaDronMap)
                continue;
            const SummaDron* nm = summa_dron_map_get_keyword(pm, "name");
            const char* pname   = (nm && nm->type == SummaDronString && nm->as.slice.data) ? nm->as.slice.data : "Pat";
            int         pi      = summa_daw_add_pattern(out_song, pname, (uint32_t)summa_daw__dron_i(pm, "steps", 16));
            if (pi < 0)
                continue;
            const SummaDron* nl = summa_dron_map_get_keyword(pm, "notes");
            if (nl && nl->type == SummaDronList) {
                for (size_t k = 0; k < nl->as.list.len; ++k) {
                    const SummaDron* nt = &nl->as.list.items[k];
                    if (nt->type != SummaDronMap)
                        continue;
                    summa_daw_add_note(out_song,
                                       (uint32_t)pi,
                                       (SummaDawNote){
                                           .track_idx     = (uint8_t)summa_daw__dron_i(nt, "track", 0),
                                           .start_tick    = (uint32_t)summa_daw__dron_i(nt, "start", 0),
                                           .duration_tick = (uint32_t)summa_daw__dron_i(nt, "dur", 24),
                                           .midi_note     = (uint8_t)summa_daw__dron_i(nt, "note", 60),
                                           .velocity      = (uint8_t)summa_daw__dron_i(nt, "vel", 100),
                                       });
                }
            }
            const SummaDron* sl = summa_dron_map_get_keyword(pm, "active-steps");
            if (sl && sl->type == SummaDronList) {
                for (size_t k = 0; k < sl->as.list.len; ++k) {
                    const SummaDron* st = &sl->as.list.items[k];
                    if (st->type != SummaDronMap)
                        continue;
                    summa_daw_set_step(out_song,
                                       (uint32_t)pi,
                                       (uint32_t)summa_daw__dron_i(st, "track", 0),
                                       (uint32_t)summa_daw__dron_i(st, "step", 0),
                                       true,
                                       (uint8_t)summa_daw__dron_i(st, "vel", 100));
                }
            }
        }
    }
    if (out_song->pattern_count == 0u)
        summa_daw_add_pattern(out_song, "Pattern 1", 16u);

    summa_dron_free(&parsed.value);
    return true;
}

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaDawBuf;

static bool summa_daw__push_bytes(SummaDawBuf* b, const void* src, size_t n) {
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2u : 512u;
        while (nc < b->len + n)
            nc *= 2u;
        uint8_t* grown = realloc(b->data, nc);
        if (!grown)
            return false;
        b->data = grown;
        b->cap  = nc;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

static bool summa_daw__push_u16be(SummaDawBuf* b, uint16_t v) {
    uint8_t x[2] = {(uint8_t)((v >> 8) & 0xffu), (uint8_t)(v & 0xffu)};
    return summa_daw__push_bytes(b, x, 2u);
}

static bool summa_daw__push_u32be(SummaDawBuf* b, uint32_t v) {
    uint8_t x[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    return summa_daw__push_bytes(b, x, 4u);
}

static bool summa_daw__push_vlq(SummaDawBuf* b, uint32_t val) {
    uint8_t tmp[5] = {0};
    int     n      = 0;
    tmp[n++]       = (uint8_t)(val & 0x7fu);
    while ((val >>= 7u) > 0u && n < 5)
        tmp[n++] = (uint8_t)((val & 0x7fu) | 0x80u);
    for (int i = n - 1; i >= 0; --i) {
        if (!summa_daw__push_bytes(b, &tmp[i], 1u))
            return false;
    }
    return true;
}

typedef struct {
    uint32_t tick;
    uint8_t  status;
    uint8_t  d1;
    uint8_t  d2;
} SummaDawMidiEv;

static int summa_daw__cmp_midi(const void* a, const void* b) {
    const SummaDawMidiEv* ea = a;
    const SummaDawMidiEv* eb = b;
    if (ea->tick < eb->tick)
        return -1;
    if (ea->tick > eb->tick)
        return 1;
    return (int)ea->status - (int)eb->status;
}

bool summa_daw_export_midi(const SummaDawSong* song, uint8_t** out_bytes, size_t* out_len) {
    if (!song || !out_bytes || song->pattern_count == 0u)
        return false;
    SummaDawBuf buf = {0};
    summa_daw__push_bytes(&buf, "MThd", 4u);
    summa_daw__push_u32be(&buf, 6u);
    summa_daw__push_u16be(&buf, 0u); /* single merged track Format 0 */
    summa_daw__push_u16be(&buf, 1u);
    summa_daw__push_u16be(&buf, (uint16_t)(song->ppqn ? song->ppqn : 96u));

    SummaDawBuf     trk  = {0};
    SummaDawMidiEv* evs  = calloc(SUMMA_DAW_MAX_NOTES * 2u, sizeof(SummaDawMidiEv));
    size_t          ecnt = 0u;
    if (!evs) {
        free(buf.data);
        return false;
    }
    uint32_t               pi  = song->active_pattern < song->pattern_count ? song->active_pattern : 0u;
    const SummaDawPattern* pat = &song->patterns[pi];
    for (uint32_t n = 0; n < pat->note_count && ecnt + 2u <= SUMMA_DAW_MAX_NOTES * 2u; ++n) {
        const SummaDawNote* nt = &pat->notes[n];
        uint8_t ch  = (nt->track_idx < song->track_count ? song->tracks[nt->track_idx].midi_channel : 0u) & 0x0fu;
        evs[ecnt++] = (SummaDawMidiEv){nt->start_tick, (uint8_t)(0x90u | ch), nt->midi_note, nt->velocity};
        evs[ecnt++] = (SummaDawMidiEv){nt->start_tick + nt->duration_tick, (uint8_t)(0x80u | ch), nt->midi_note, 0u};
    }
    qsort(evs, ecnt, sizeof(evs[0]), summa_daw__cmp_midi);

    /* Tempo meta event */
    uint32_t us_per_q = (uint32_t)(60000000.0 / (double)(song->bpm > 10.0f ? song->bpm : 120.0f));
    uint8_t  tempo[6] = {0xFF, 0x51, 0x03, (uint8_t)(us_per_q >> 16), (uint8_t)(us_per_q >> 8), (uint8_t)us_per_q};
    summa_daw__push_vlq(&trk, 0u);
    summa_daw__push_bytes(&trk, tempo, 6u);

    uint32_t last_t = 0u;
    for (size_t i = 0; i < ecnt; ++i) {
        uint32_t d   = evs[i].tick > last_t ? (evs[i].tick - last_t) : 0u;
        last_t       = evs[i].tick;
        uint8_t m[3] = {evs[i].status, evs[i].d1, evs[i].d2};
        summa_daw__push_vlq(&trk, d);
        summa_daw__push_bytes(&trk, m, 3u);
    }
    free(evs);

    uint8_t eot[3] = {0xFF, 0x2F, 0x00};
    summa_daw__push_vlq(&trk, 0u);
    summa_daw__push_bytes(&trk, eot, 3u);

    summa_daw__push_bytes(&buf, "MTrk", 4u);
    summa_daw__push_u32be(&buf, (uint32_t)trk.len);
    summa_daw__push_bytes(&buf, trk.data, trk.len);
    free(trk.data);

    *out_bytes = buf.data;
    if (out_len)
        *out_len = buf.len;
    return buf.data != nullptr;
}

static uint32_t summa_daw__read_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint16_t summa_daw__read_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

bool summa_daw_import_midi(const uint8_t* bytes, size_t len, SummaDawSong* out_song, char* err_buf, size_t err_cap) {
    if (!bytes || len < 14u || !out_song || memcmp(bytes, "MThd", 4u) != 0) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "invalid SMF header");
        return false;
    }
    uint32_t hdr_len = summa_daw__read_be32(bytes + 4u);
    uint16_t ntrks   = summa_daw__read_be16(bytes + 10u);
    uint16_t div     = summa_daw__read_be16(bytes + 12u);
    summa_daw_song_init(out_song, 48000u);
    out_song->ppqn = (div & 0x8000u) == 0u && div > 0u ? (uint32_t)div : 96u;

    size_t pos = 8u + hdr_len;
    for (uint16_t ti = 0u; ti < ntrks && pos + 8u <= len; ++ti) {
        if (memcmp(bytes + pos, "MTrk", 4u) != 0)
            break;
        uint32_t tlen = summa_daw__read_be32(bytes + pos + 4u);
        pos += 8u;
        size_t tend = pos + tlen;
        if (tend > len)
            tend = len;

        uint32_t tick              = 0u;
        uint8_t  running_status    = 0u;
        uint32_t active_start[128] = {0};
        uint8_t  active_vel[128]   = {0};
        bool     note_on[128]      = {false};

        while (pos < tend) {
            uint32_t delta = 0u;
            for (int v = 0; v < 4 && pos < tend; ++v) {
                uint8_t b = bytes[pos++];
                delta     = (delta << 7u) | (b & 0x7fu);
                if ((b & 0x80u) == 0u)
                    break;
            }
            tick += delta;
            if (pos >= tend)
                break;

            uint8_t st = bytes[pos];
            if (st & 0x80u) {
                pos++;
                if (st < 0xF0u)
                    running_status = st;
            } else {
                st = running_status;
            }

            if (st == 0xFFu) {
                if (pos + 2u > tend)
                    break;
                uint8_t  meta = bytes[pos++];
                uint32_t mlen = 0u;
                for (int v = 0; v < 4 && pos < tend; ++v) {
                    uint8_t b = bytes[pos++];
                    mlen      = (mlen << 7u) | (b & 0x7fu);
                    if ((b & 0x80u) == 0u)
                        break;
                }
                if (meta == 0x51u && mlen == 3u && pos + 3u <= tend) {
                    uint32_t usp = ((uint32_t)bytes[pos] << 16) | ((uint32_t)bytes[pos + 1] << 8) | bytes[pos + 2];
                    if (usp > 0u)
                        out_song->bpm = (float)(60000000.0 / (double)usp);
                }
                pos += mlen;
            } else if ((st & 0xF0u) == 0xC0u || (st & 0xF0u) == 0xD0u) {
                if (pos < tend)
                    pos++;
            } else if ((st & 0xF0u) >= 0x80u && (st & 0xF0u) <= 0xE0u) {
                if (pos + 2u > tend)
                    break;
                uint8_t d1 = bytes[pos++];
                uint8_t d2 = bytes[pos++];
                uint8_t tp = st & 0xF0u;
                if (tp == 0x90u && d2 > 0u) {
                    note_on[d1 & 0x7fu]      = true;
                    active_start[d1 & 0x7fu] = tick;
                    active_vel[d1 & 0x7fu]   = d2;
                } else if ((tp == 0x80u || (tp == 0x90u && d2 == 0u)) && note_on[d1 & 0x7fu]) {
                    note_on[d1 & 0x7fu] = false;
                    uint32_t dur        = tick > active_start[d1 & 0x7fu] ? (tick - active_start[d1 & 0x7fu]) : 12u;
                    summa_daw_add_note(out_song,
                                       0u,
                                       (SummaDawNote){
                                           .start_tick    = active_start[d1 & 0x7fu],
                                           .duration_tick = dur,
                                           .midi_note     = (uint8_t)(d1 & 0x7fu),
                                           .velocity      = active_vel[d1 & 0x7fu],
                                           .track_idx     = (uint8_t)((st & 0x0fu) == 9u ? 2u : 0u),
                                       });
                }
            } else {
                break;
            }
        }
        pos = tend;
    }
    return true;
}

void summa_daw_free(void* ptr) {
    free(ptr);
}

#endif /* SUMMA_DAW_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DAW_IMPLEMENTATION */
