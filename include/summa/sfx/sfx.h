#ifndef SUMMA_SFX_H
#define SUMMA_SFX_H

/*
 * summa/sfx/sfx.h — zero-dependency C23 discrete sound effect synthesizer.
 * Single-file STB-style C23 library. No external dependencies beyond C23 + summa/dron.
 * Define SUMMA_SFX_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/dron/dron.h>

/* ── Types ───────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_SFX_WAVE_SQUARE = 0,
    SUMMA_SFX_WAVE_SAW,
    SUMMA_SFX_WAVE_SINE,
    SUMMA_SFX_WAVE_TRIANGLE,
    SUMMA_SFX_WAVE_WHITE_NOISE,
    SUMMA_SFX_WAVE_PINK_NOISE,
    SUMMA_SFX_WAVE_LFSR,
    SUMMA_SFX_WAVE_FM_2OP,
} SummaSfxWave;

typedef enum {
    SUMMA_SFX_FILTER_OFF = 0,
    SUMMA_SFX_FILTER_LP,
    SUMMA_SFX_FILTER_HP,
    SUMMA_SFX_FILTER_BP,
} SummaSfxFilterMode;

typedef enum {
    SUMMA_SFX_PRESET_PICKUP = 0,
    SUMMA_SFX_PRESET_LASER,
    SUMMA_SFX_PRESET_EXPLOSION,
    SUMMA_SFX_PRESET_POWERUP,
    SUMMA_SFX_PRESET_HIT,
    SUMMA_SFX_PRESET_JUMP,
    SUMMA_SFX_PRESET_BLIP,
    SUMMA_SFX_PRESET_DRONE,
} SummaSfxPresetKind;

typedef struct {
    SummaSfxWave wave;
    float        base_freq;
    float        min_freq;
    float        freq_ramp;
    float        freq_dramp;
    float        duty;
    float        duty_ramp;
    float        fm_ratio;
    float        fm_depth;
    float        fm_feedback;

    float env_attack;
    float env_sustain;
    float env_punch;
    float env_decay;

    float arp_mod;
    float arp_speed;
    float vib_depth;
    float vib_speed;
    float lfo_depth;
    float lfo_freq;
    int   lfo_target; /* 0=freq, 1=filter, 2=duty */
    float repeat_speed;
    float phaser_offset;
    float phaser_sweep;

    SummaSfxFilterMode filter_mode;
    float              filter_cutoff;
    float              filter_sweep;
    float              filter_resonance;

    int   bit_depth;         /* 1..16 (16 = bypass) */
    int   sample_rate_crush; /* 1..32 (1 = bypass) */
    float drive;             /* 0..4 soft/hard saturation */
    float delay_ms;          /* 0..250 slapback */
    float delay_feedback;    /* 0..0.85 */
    float delay_mix;         /* 0..0.7 */
    float volume;
} SummaSfxPatch;

/* ── API ─────────────────────────────────────────────────────────────────── */

SummaSfxPatch summa_sfx_patch_default(void);
SummaSfxPatch summa_sfx_patch_preset(SummaSfxPresetKind kind, uint64_t seed);
SummaSfxPatch summa_sfx_patch_mutate(const SummaSfxPatch* src, float amount, uint64_t seed);

const char* summa_sfx_wave_name(SummaSfxWave wave);
bool        summa_sfx_wave_from_name(const char* name, SummaSfxWave* out);
const char* summa_sfx_filter_name(SummaSfxFilterMode mode);
bool        summa_sfx_filter_from_name(const char* name, SummaSfxFilterMode* out);
const char* summa_sfx_preset_name(SummaSfxPresetKind kind);
bool        summa_sfx_preset_from_name(const char* name, SummaSfxPresetKind* out);

uint32_t summa_sfx_estimate_frames(const SummaSfxPatch* patch, uint32_t sample_rate);
uint32_t
summa_sfx_synthesize_f32(const SummaSfxPatch* patch, uint32_t sample_rate, float* out_mono, uint32_t max_frames);
float* summa_sfx_synthesize_alloc(const SummaSfxPatch* patch, uint32_t sample_rate, uint32_t* out_frames);
float  summa_sfx_eval_osc(SummaSfxWave wave,
                          double       phase,
                          float        duty,
                          double*      fm_phase,
                          float        fm_ratio,
                          float        fm_depth,
                          float        fm_fb,
                          float*       prev_fm,
                          uint32_t*    lfsr_state,
                          uint32_t*    rng_state,
                          float*       pink_b);

void summa_sfx_compute_fft_bands(const float* samples, size_t sample_count, float* out_bands, size_t band_count);

bool summa_sfx_patch_to_dron_text(const SummaSfxPatch* patch, bool pretty, char** out_text, size_t* out_len);
bool summa_sfx_patch_from_dron_text(const char* text, SummaSfxPatch* out_patch, char* err_buf, size_t err_cap);
void summa_sfx_free(void* ptr);

#endif /* SUMMA_SFX_H */

/* ── Implementation ──────────────────────────────────────────────────────── */
#ifdef SUMMA_SFX_IMPLEMENTATION
#ifndef SUMMA_SFX_IMPLEMENTATION_ONCE
#define SUMMA_SFX_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr double SUMMA_SFX_TAU = 6.28318530717958647692;

static uint32_t summa_sfx__rng_next(uint64_t* state) {
    uint64_t x = *state ? *state : 0x9e3779b97f4a7c15ULL;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return (uint32_t)((x * 0x2545F4914F6CDD1DULL) >> 32);
}

static float summa_sfx__randf(uint64_t* state, float lo, float hi) {
    float u = (float)(summa_sfx__rng_next(state) & 0x00ffffffu) / (float)0x01000000u;
    return lo + (hi - lo) * u;
}

static float summa_sfx__clampf(float v, float lo, float hi) {
    if (!isfinite(v))
        return lo;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static float summa_sfx__jitter(uint64_t* rng, float val, float span, float lo, float hi, float amount) {
    return summa_sfx__clampf(val + summa_sfx__randf(rng, -span * amount, span * amount), lo, hi);
}

static bool summa_sfx__strieq(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

const char* summa_sfx_wave_name(SummaSfxWave wave) {
    switch (wave) {
    case SUMMA_SFX_WAVE_SQUARE:
        return "square";
    case SUMMA_SFX_WAVE_SAW:
        return "saw";
    case SUMMA_SFX_WAVE_SINE:
        return "sine";
    case SUMMA_SFX_WAVE_TRIANGLE:
        return "triangle";
    case SUMMA_SFX_WAVE_WHITE_NOISE:
        return "white-noise";
    case SUMMA_SFX_WAVE_PINK_NOISE:
        return "pink-noise";
    case SUMMA_SFX_WAVE_LFSR:
        return "lfsr";
    case SUMMA_SFX_WAVE_FM_2OP:
        return "fm-2op";
    }
    return "square";
}

bool summa_sfx_wave_from_name(const char* name, SummaSfxWave* out) {
    if (!name || !out)
        return false;
    for (int i = 0; i <= (int)SUMMA_SFX_WAVE_FM_2OP; ++i) {
        if (summa_sfx__strieq(name, summa_sfx_wave_name((SummaSfxWave)i))) {
            *out = (SummaSfxWave)i;
            return true;
        }
    }
    return false;
}

const char* summa_sfx_filter_name(SummaSfxFilterMode mode) {
    switch (mode) {
    case SUMMA_SFX_FILTER_OFF:
        return "off";
    case SUMMA_SFX_FILTER_LP:
        return "lp";
    case SUMMA_SFX_FILTER_HP:
        return "hp";
    case SUMMA_SFX_FILTER_BP:
        return "bp";
    }
    return "off";
}

bool summa_sfx_filter_from_name(const char* name, SummaSfxFilterMode* out) {
    if (!name || !out)
        return false;
    for (int i = 0; i <= (int)SUMMA_SFX_FILTER_BP; ++i) {
        if (summa_sfx__strieq(name, summa_sfx_filter_name((SummaSfxFilterMode)i))) {
            *out = (SummaSfxFilterMode)i;
            return true;
        }
    }
    return false;
}

const char* summa_sfx_preset_name(SummaSfxPresetKind kind) {
    switch (kind) {
    case SUMMA_SFX_PRESET_PICKUP:
        return "pickup";
    case SUMMA_SFX_PRESET_LASER:
        return "laser";
    case SUMMA_SFX_PRESET_EXPLOSION:
        return "explosion";
    case SUMMA_SFX_PRESET_POWERUP:
        return "powerup";
    case SUMMA_SFX_PRESET_HIT:
        return "hit";
    case SUMMA_SFX_PRESET_JUMP:
        return "jump";
    case SUMMA_SFX_PRESET_BLIP:
        return "blip";
    case SUMMA_SFX_PRESET_DRONE:
        return "drone";
    }
    return "pickup";
}

bool summa_sfx_preset_from_name(const char* name, SummaSfxPresetKind* out) {
    if (!name || !out)
        return false;
    for (int i = 0; i <= (int)SUMMA_SFX_PRESET_DRONE; ++i) {
        if (summa_sfx__strieq(name, summa_sfx_preset_name((SummaSfxPresetKind)i))) {
            *out = (SummaSfxPresetKind)i;
            return true;
        }
    }
    return false;
}

SummaSfxPatch summa_sfx_patch_default(void) {
    return (SummaSfxPatch){
        .wave              = SUMMA_SFX_WAVE_SQUARE,
        .base_freq         = 440.0f,
        .min_freq          = 20.0f,
        .freq_ramp         = 0.0f,
        .freq_dramp        = 0.0f,
        .duty              = 0.5f,
        .duty_ramp         = 0.0f,
        .fm_ratio          = 2.0f,
        .fm_depth          = 0.0f,
        .fm_feedback       = 0.0f,
        .env_attack        = 0.005f,
        .env_sustain       = 0.08f,
        .env_punch         = 0.1f,
        .env_decay         = 0.18f,
        .arp_mod           = 1.0f,
        .arp_speed         = 0.0f,
        .vib_depth         = 0.0f,
        .vib_speed         = 6.0f,
        .lfo_depth         = 0.0f,
        .lfo_freq          = 5.0f,
        .lfo_target        = 0,
        .repeat_speed      = 0.0f,
        .phaser_offset     = 0.0f,
        .phaser_sweep      = 0.0f,
        .filter_mode       = SUMMA_SFX_FILTER_OFF,
        .filter_cutoff     = 12000.0f,
        .filter_sweep      = 0.0f,
        .filter_resonance  = 0.2f,
        .bit_depth         = 16,
        .sample_rate_crush = 1,
        .drive             = 0.0f,
        .delay_ms          = 0.0f,
        .delay_feedback    = 0.2f,
        .delay_mix         = 0.0f,
        .volume            = 0.65f,
    };
}

SummaSfxPatch summa_sfx_patch_preset(SummaSfxPresetKind kind, uint64_t seed) {
    uint64_t      rng = seed ? seed : 0x1337ULL;
    SummaSfxPatch p   = summa_sfx_patch_default();

    switch (kind) {
    case SUMMA_SFX_PRESET_PICKUP:
        p.wave        = (summa_sfx__rng_next(&rng) % 2u == 0u) ? SUMMA_SFX_WAVE_SQUARE : SUMMA_SFX_WAVE_SINE;
        p.base_freq   = summa_sfx__randf(&rng, 520.0f, 920.0f);
        p.env_attack  = 0.002f;
        p.env_sustain = summa_sfx__randf(&rng, 0.04f, 0.09f);
        p.env_punch   = summa_sfx__randf(&rng, 0.25f, 0.6f);
        p.env_decay   = summa_sfx__randf(&rng, 0.14f, 0.28f);
        p.arp_mod     = summa_sfx__randf(&rng, 1.33f, 1.67f);
        p.arp_speed   = summa_sfx__randf(&rng, 0.045f, 0.085f);
        break;
    case SUMMA_SFX_PRESET_LASER:
        p.wave          = (SummaSfxWave)(summa_sfx__rng_next(&rng) % 3u);
        p.base_freq     = summa_sfx__randf(&rng, 680.0f, 1300.0f);
        p.min_freq      = 110.0f;
        p.freq_ramp     = summa_sfx__randf(&rng, -1800.0f, -950.0f);
        p.freq_dramp    = -400.0f;
        p.duty          = summa_sfx__randf(&rng, 0.2f, 0.55f);
        p.duty_ramp     = -0.5f;
        p.env_attack    = 0.002f;
        p.env_sustain   = summa_sfx__randf(&rng, 0.04f, 0.1f);
        p.env_decay     = summa_sfx__randf(&rng, 0.1f, 0.2f);
        p.filter_mode   = SUMMA_SFX_FILTER_LP;
        p.filter_cutoff = 5200.0f;
        break;
    case SUMMA_SFX_PRESET_EXPLOSION:
        p.wave              = (summa_sfx__rng_next(&rng) % 2u) ? SUMMA_SFX_WAVE_LFSR : SUMMA_SFX_WAVE_PINK_NOISE;
        p.base_freq         = summa_sfx__randf(&rng, 95.0f, 190.0f);
        p.freq_ramp         = -120.0f;
        p.env_attack        = 0.004f;
        p.env_sustain       = summa_sfx__randf(&rng, 0.12f, 0.25f);
        p.env_punch         = 0.7f;
        p.env_decay         = summa_sfx__randf(&rng, 0.35f, 0.75f);
        p.filter_mode       = SUMMA_SFX_FILTER_LP;
        p.filter_cutoff     = summa_sfx__randf(&rng, 900.0f, 2200.0f);
        p.filter_sweep      = -1200.0f;
        p.filter_resonance  = 0.35f;
        p.bit_depth         = 8;
        p.sample_rate_crush = 2;
        p.drive             = 1.4f;
        p.delay_ms          = 65.0f;
        p.delay_feedback    = 0.3f;
        p.delay_mix         = 0.25f;
        break;
    case SUMMA_SFX_PRESET_POWERUP:
        p.wave         = SUMMA_SFX_WAVE_FM_2OP;
        p.base_freq    = summa_sfx__randf(&rng, 260.0f, 440.0f);
        p.freq_ramp    = summa_sfx__randf(&rng, 320.0f, 700.0f);
        p.fm_ratio     = 2.0f;
        p.fm_depth     = 1.4f;
        p.env_attack   = 0.01f;
        p.env_sustain  = 0.14f;
        p.env_decay    = 0.3f;
        p.repeat_speed = 9.0f;
        p.vib_depth    = 18.0f;
        p.vib_speed    = 12.0f;
        break;
    case SUMMA_SFX_PRESET_HIT:
        p.wave          = SUMMA_SFX_WAVE_WHITE_NOISE;
        p.base_freq     = summa_sfx__randf(&rng, 180.0f, 320.0f);
        p.freq_ramp     = -520.0f;
        p.env_attack    = 0.001f;
        p.env_sustain   = 0.03f;
        p.env_punch     = 0.8f;
        p.env_decay     = 0.12f;
        p.filter_mode   = SUMMA_SFX_FILTER_BP;
        p.filter_cutoff = 1400.0f;
        p.drive         = 1.1f;
        break;
    case SUMMA_SFX_PRESET_JUMP:
        p.wave        = SUMMA_SFX_WAVE_SQUARE;
        p.base_freq   = summa_sfx__randf(&rng, 240.0f, 380.0f);
        p.freq_ramp   = summa_sfx__randf(&rng, 450.0f, 750.0f);
        p.duty        = 0.38f;
        p.env_attack  = 0.003f;
        p.env_sustain = 0.07f;
        p.env_decay   = 0.14f;
        break;
    case SUMMA_SFX_PRESET_BLIP:
        p.wave        = SUMMA_SFX_WAVE_TRIANGLE;
        p.base_freq   = summa_sfx__randf(&rng, 600.0f, 1100.0f);
        p.env_attack  = 0.002f;
        p.env_sustain = 0.025f;
        p.env_decay   = 0.06f;
        break;
    case SUMMA_SFX_PRESET_DRONE:
        p.wave             = SUMMA_SFX_WAVE_FM_2OP;
        p.base_freq        = summa_sfx__randf(&rng, 65.0f, 130.0f);
        p.fm_ratio         = 1.5f;
        p.fm_depth         = 1.8f;
        p.fm_feedback      = 0.25f;
        p.env_attack       = 0.08f;
        p.env_sustain      = 0.55f;
        p.env_decay        = 0.35f;
        p.lfo_depth        = 0.45f;
        p.lfo_freq         = 2.5f;
        p.lfo_target       = 1;
        p.filter_mode      = SUMMA_SFX_FILTER_LP;
        p.filter_cutoff    = 1100.0f;
        p.filter_resonance = 0.45f;
        break;
    }
    return p;
}

SummaSfxPatch summa_sfx_patch_mutate(const SummaSfxPatch* src, float amount, uint64_t seed) {
    SummaSfxPatch p    = src ? *src : summa_sfx_patch_default();
    uint64_t      rng  = seed ? seed : 0x517cc1b727220a95ULL;
    float         a    = summa_sfx__clampf(amount, 0.0f, 1.0f);
    p.base_freq        = summa_sfx__jitter(&rng, p.base_freq, p.base_freq * 0.35f, 30.0f, 4000.0f, a);
    p.freq_ramp        = summa_sfx__jitter(&rng, p.freq_ramp, 350.0f, -4000.0f, 4000.0f, a);
    p.duty             = summa_sfx__jitter(&rng, p.duty, 0.25f, 0.05f, 0.95f, a);
    p.env_sustain      = summa_sfx__jitter(&rng, p.env_sustain, 0.1f, 0.01f, 1.5f, a);
    p.env_decay        = summa_sfx__jitter(&rng, p.env_decay, 0.12f, 0.02f, 2.0f, a);
    p.filter_cutoff    = summa_sfx__jitter(&rng, p.filter_cutoff, p.filter_cutoff * 0.4f, 120.0f, 16000.0f, a);
    p.filter_resonance = summa_sfx__jitter(&rng, p.filter_resonance, 0.25f, 0.05f, 0.95f, a);
    p.vib_depth        = summa_sfx__jitter(&rng, p.vib_depth, 12.0f, 0.0f, 120.0f, a);
    return p;
}

float summa_sfx_eval_osc(SummaSfxWave wave,
                         double       phase,
                         float        duty,
                         double*      fm_phase,
                         float        fm_ratio,
                         float        fm_depth,
                         float        fm_fb,
                         float*       prev_fm,
                         uint32_t*    lfsr_state,
                         uint32_t*    rng_state,
                         float*       pink_b) {
    double p = phase - floor(phase);
    switch (wave) {
    case SUMMA_SFX_WAVE_SQUARE:
        return p < summa_sfx__clampf(duty, 0.02f, 0.98f) ? 1.0f : -1.0f;
    case SUMMA_SFX_WAVE_SAW:
        return (float)(2.0 * p - 1.0);
    case SUMMA_SFX_WAVE_SINE:
        return sinf((float)(p * SUMMA_SFX_TAU));
    case SUMMA_SFX_WAVE_TRIANGLE: {
        double t = 4.0 * p;
        if (p < 0.25)
            return (float)t;
        if (p < 0.75)
            return (float)(2.0 - t);
        return (float)(t - 4.0);
    }
    case SUMMA_SFX_WAVE_WHITE_NOISE: {
        uint32_t x = rng_state && *rng_state ? *rng_state : 0x12345678u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        if (rng_state)
            *rng_state = x;
        return ((float)(x & 0xffffu) / 32767.5f) - 1.0f;
    }
    case SUMMA_SFX_WAVE_PINK_NOISE: {
        uint32_t x = rng_state && *rng_state ? *rng_state : 0x87654321u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        if (rng_state)
            *rng_state = x;
        float white = ((float)(x & 0xffffu) / 32767.5f) - 1.0f;
        if (!pink_b)
            return white;
        pink_b[0] = 0.99765f * pink_b[0] + white * 0.0990460f;
        pink_b[1] = 0.96300f * pink_b[1] + white * 0.2965164f;
        pink_b[2] = 0.57000f * pink_b[2] + white * 1.0526913f;
        return summa_sfx__clampf((pink_b[0] + pink_b[1] + pink_b[2] + white * 0.1848f) * 0.22f, -1.0f, 1.0f);
    }
    case SUMMA_SFX_WAVE_LFSR: {
        uint32_t reg = lfsr_state && *lfsr_state ? *lfsr_state : 0x7FFFu;
        uint32_t bit = ((reg >> 0) ^ (reg >> 1)) & 1u;
        reg          = (reg >> 1) | (bit << 14);
        if (lfsr_state)
            *lfsr_state = reg;
        return (reg & 1u) ? 0.85f : -0.85f;
    }
    case SUMMA_SFX_WAVE_FM_2OP: {
        double mp  = fm_phase ? (*fm_phase * (double)fm_ratio) : (phase * (double)fm_ratio);
        float  fb  = prev_fm ? (*prev_fm * fm_fb) : 0.0f;
        float  mod = sinf((float)(mp * SUMMA_SFX_TAU) + fb);
        if (prev_fm)
            *prev_fm = mod;
        return sinf((float)(p * SUMMA_SFX_TAU) + fm_depth * mod);
    }
    }
    return 0.0f;
}

uint32_t summa_sfx_estimate_frames(const SummaSfxPatch* patch, uint32_t sample_rate) {
    SummaSfxPatch p  = patch ? *patch : summa_sfx_patch_default();
    uint32_t      sr = sample_rate ? sample_rate : 48000u;
    float         a  = p.env_attack > 0.0f ? p.env_attack : 0.001f;
    float         s  = p.env_sustain > 0.0f ? p.env_sustain : 0.0f;
    float         d  = p.env_decay > 0.0f ? p.env_decay : 0.01f;
    float         t  = a + s + d + (p.delay_mix > 0.01f ? (p.delay_ms * 0.002f) : 0.0f);
    t                = summa_sfx__clampf(t, 0.02f, 6.0f);
    return (uint32_t)ceilf(t * (float)sr);
}

uint32_t
summa_sfx_synthesize_f32(const SummaSfxPatch* patch, uint32_t sample_rate, float* out_mono, uint32_t max_frames) {
    if (!out_mono || max_frames == 0u)
        return 0u;
    SummaSfxPatch p      = patch ? *patch : summa_sfx_patch_default();
    uint32_t      sr     = sample_rate ? sample_rate : 48000u;
    uint32_t      frames = summa_sfx_estimate_frames(&p, sr);
    if (frames > max_frames)
        frames = max_frames;

    double   dt         = 1.0 / (double)sr;
    double   phase      = 0.0;
    double   fm_phase   = 0.0;
    float    prev_fm    = 0.0f;
    uint32_t rng        = 0x243f6a88u;
    uint32_t lfsr       = 0x7FFFu;
    float    pink_b[3]  = {0.0f, 0.0f, 0.0f};
    double   freq       = (double)summa_sfx__clampf(p.base_freq, 15.0f, 16000.0f);
    double   freq_ramp  = (double)p.freq_ramp;
    float    duty       = p.duty;
    float    cutoff     = p.filter_cutoff;
    float    phaser_off = p.phaser_offset;
    bool     arp_done   = false;

    float svf_lp = 0.0f, svf_bp = 0.0f;

    float    phaser_ring[1024] = {0};
    uint32_t phaser_pos        = 0u;

    uint32_t delay_cap  = (uint32_t)(0.26f * (float)sr) + 8u;
    float*   delay_ring = (p.delay_ms > 1.0f && p.delay_mix > 0.005f) ? calloc(delay_cap, sizeof(float)) : nullptr;
    uint32_t delay_pos  = 0u;
    uint32_t delay_len  = (uint32_t)(summa_sfx__clampf(p.delay_ms, 1.0f, 250.0f) * 0.001f * (float)sr);
    if (delay_len >= delay_cap)
        delay_len = delay_cap - 1u;

    int    crush     = p.sample_rate_crush < 1 ? 1 : (p.sample_rate_crush > 32 ? 32 : p.sample_rate_crush);
    int    bits      = p.bit_depth < 1 ? 1 : (p.bit_depth > 16 ? 16 : p.bit_depth);
    float  held      = 0.0f;
    float  atk_s     = p.env_attack > 0.0005f ? p.env_attack : 0.0005f;
    float  sus_s     = p.env_sustain > 0.0f ? p.env_sustain : 0.0f;
    float  dec_s     = p.env_decay > 0.005f ? p.env_decay : 0.005f;
    float  active_s  = atk_s + sus_s + dec_s;
    double lfo_phase = 0.0, vib_phase = 0.0, rep_timer = 0.0;

    for (uint32_t i = 0; i < frames; ++i) {
        double t = (double)i * dt;

        if (p.repeat_speed > 0.0f) {
            rep_timer += dt;
            if (rep_timer >= 1.0 / (double)p.repeat_speed) {
                rep_timer = 0.0;
                freq      = (double)p.base_freq;
                freq_ramp = (double)p.freq_ramp;
                arp_done  = false;
            }
        }

        if (!arp_done && p.arp_speed > 0.0f && t >= (double)p.arp_speed) {
            arp_done = true;
            freq *= (double)(p.arp_mod > 0.05f ? p.arp_mod : 1.0f);
        }

        freq_ramp += (double)p.freq_dramp * dt;
        freq += freq_ramp * dt;
        if (freq < (double)p.min_freq)
            freq = (double)p.min_freq;
        if (freq > (double)sr * 0.45)
            freq = (double)sr * 0.45;

        lfo_phase += (double)p.lfo_freq * dt;
        vib_phase += (double)p.vib_speed * dt;
        float lfo = sinf((float)(lfo_phase * SUMMA_SFX_TAU)) * p.lfo_depth;
        float vib = sinf((float)(vib_phase * SUMMA_SFX_TAU)) * p.vib_depth;

        double eff_freq = freq + (double)vib + (p.lfo_target == 0 ? (double)(freq * 0.25 * lfo) : 0.0);
        if (eff_freq < 10.0)
            eff_freq = 10.0;

        duty += p.duty_ramp * (float)dt;
        float eff_duty = duty + (p.lfo_target == 2 ? lfo * 0.25f : 0.0f);

        float osc = 0.0f;
        if ((int)i % crush == 0) {
            double step_rate = eff_freq * (double)crush;
            phase += step_rate * dt;
            fm_phase += step_rate * dt;
            osc = summa_sfx_eval_osc(p.wave,
                                     phase,
                                     eff_duty,
                                     &fm_phase,
                                     p.fm_ratio,
                                     p.fm_depth,
                                     p.fm_feedback,
                                     &prev_fm,
                                     &lfsr,
                                     &rng,
                                     pink_b);
            if (bits < 16) {
                float levels = (float)(1u << (unsigned)(bits - 1));
                osc          = floorf(osc * levels + 0.5f) / levels;
            }
            held = osc;
        } else {
            osc = held;
        }

        /* Phaser offset delay */
        if (fabsf(p.phaser_offset) > 0.5f || fabsf(p.phaser_sweep) > 0.5f) {
            phaser_off += p.phaser_sweep * (float)dt;
            int pd                  = (int)fabsf(phaser_off) & 1023;
            phaser_ring[phaser_pos] = osc;
            float tap               = phaser_ring[(phaser_pos - (uint32_t)pd) & 1023u];
            phaser_pos              = (phaser_pos + 1u) & 1023u;
            osc                     = (osc + tap) * 0.6f;
        }

        /* Envelope (ASPD) */
        float env = 0.0f;
        float tf  = (float)t;
        if (tf < atk_s) {
            env = tf / atk_s;
        } else if (tf < atk_s + sus_s) {
            float su_t = (sus_s > 0.0f) ? (tf - atk_s) / sus_s : 1.0f;
            env        = 1.0f + (1.0f - su_t) * p.env_punch * 0.8f;
        } else if (tf < active_s) {
            env = 1.0f - (tf - atk_s - sus_s) / dec_s;
            if (env < 0.0f)
                env = 0.0f;
        }
        float sig = osc * env;

        /* State-variable resonant filter */
        if (p.filter_mode != SUMMA_SFX_FILTER_OFF) {
            cutoff += p.filter_sweep * (float)dt;
            float fc =
                summa_sfx__clampf(cutoff * (p.lfo_target == 1 ? (1.0f + lfo * 0.5f) : 1.0f), 40.0f, (float)sr * 0.42f);
            float f  = 2.0f * sinf((float)(SUMMA_SFX_TAU * 0.5 * (double)fc / (double)sr));
            float q  = 1.0f - summa_sfx__clampf(p.filter_resonance, 0.05f, 0.92f);
            float hp = sig - svf_lp - q * svf_bp;
            svf_bp += f * hp;
            svf_lp += f * svf_bp;
            if (p.filter_mode == SUMMA_SFX_FILTER_LP)
                sig = svf_lp;
            else if (p.filter_mode == SUMMA_SFX_FILTER_HP)
                sig = hp;
            else
                sig = svf_bp;
        }

        /* Soft saturation */
        if (p.drive > 0.01f) {
            sig = tanhf(sig * (1.0f + p.drive * 2.5f));
        }

        /* Slapback delay */
        if (delay_ring && delay_len > 0u) {
            uint32_t rp           = (delay_pos + delay_cap - delay_len) % delay_cap;
            float    d            = delay_ring[rp];
            delay_ring[delay_pos] = sig + d * summa_sfx__clampf(p.delay_feedback, 0.0f, 0.85f);
            delay_pos             = (delay_pos + 1u) % delay_cap;
            sig                   = sig * (1.0f - p.delay_mix * 0.4f) + d * p.delay_mix;
        }

        out_mono[i] = summa_sfx__clampf(sig * p.volume, -1.0f, 1.0f);
    }

    free(delay_ring);
    return frames;
}

float* summa_sfx_synthesize_alloc(const SummaSfxPatch* patch, uint32_t sample_rate, uint32_t* out_frames) {
    uint32_t n = summa_sfx_estimate_frames(patch, sample_rate);
    if (n == 0u)
        n = 1u;
    float* buf = calloc(n, sizeof(float));
    if (!buf)
        return nullptr;
    uint32_t actual = summa_sfx_synthesize_f32(patch, sample_rate, buf, n);
    if (out_frames)
        *out_frames = actual;
    return buf;
}

void summa_sfx_compute_fft_bands(const float* samples, size_t sample_count, float* out_bands, size_t band_count) {
    if (!out_bands || band_count == 0u)
        return;
    for (size_t b = 0; b < band_count; ++b)
        out_bands[b] = 0.0f;
    if (!samples || sample_count < 32u)
        return;

    size_t n = 512u;
    while (n > sample_count && n > 32u)
        n >>= 1u;

    /* Locate peak-energy window so decay/delayed tails and full bursts are measured accurately */
    size_t best_off = 0u;
    if (sample_count > n) {
        size_t max_off = sample_count - n;
        size_t hop     = n / 2u;
        if (hop < 1u)
            hop = 1u;
        if (max_off / hop > 64u)
            hop = max_off / 64u;
        float best_e = -1.0f;
        for (size_t off = 0u; off <= max_off; off += hop) {
            float e = 0.0f;
            for (size_t i = 0u; i < n; ++i) {
                float s = samples[off + i];
                e += s * s;
            }
            if (e > best_e) {
                best_e   = e;
                best_off = off;
            }
        }
    }

    float re[512] = {0};
    float im[512] = {0};
    for (size_t i = 0; i < n; ++i) {
        float w = 0.5f * (1.0f - cosf((float)(SUMMA_SFX_TAU * (double)i / (double)(n - 1u))));
        re[i]   = samples[best_off + i] * w;
    }

    /* Iterative bit-reversal + Cooley-Tukey radix-2 FFT */
    for (size_t i = 1u, j = 0u; i < n; ++i) {
        size_t bit = n >> 1u;
        for (; j & bit; bit >>= 1u)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float tr = re[i], ti = im[i];
            re[i] = re[j];
            im[i] = im[j];
            re[j] = tr;
            im[j] = ti;
        }
    }
    for (size_t len = 2u; len <= n; len <<= 1u) {
        double ang = -SUMMA_SFX_TAU / (double)len;
        float  wlr = cosf((float)ang);
        float  wli = sinf((float)ang);
        for (size_t i = 0; i < n; i += len) {
            float wr = 1.0f, wi = 0.0f;
            for (size_t j = 0; j < len / 2u; ++j) {
                float ur = re[i + j], ui = im[i + j];
                float vr             = re[i + j + len / 2u] * wr - im[i + j + len / 2u] * wi;
                float vi             = re[i + j + len / 2u] * wi + im[i + j + len / 2u] * wr;
                re[i + j]            = ur + vr;
                im[i + j]            = ui + vi;
                re[i + j + len / 2u] = ur - vr;
                im[i + j + len / 2u] = ui - vi;
                float nwr            = wr * wlr - wi * wli;
                wi                   = wr * wli + wi * wlr;
                wr                   = nwr;
            }
        }
    }

    size_t half = n / 2u;
    for (size_t b = 0; b < band_count; ++b) {
        double f0 = pow((double)half, (double)b / (double)band_count);
        double f1 = pow((double)half, (double)(b + 1u) / (double)band_count);
        size_t i0 = (size_t)f0;
        size_t i1 = (size_t)ceil(f1);
        if (i0 < 1u)
            i0 = 1u;
        if (i1 <= i0)
            i1 = i0 + 1u;
        if (i1 > half)
            i1 = half;
        float peak = 0.0f;
        for (size_t k = i0; k < i1; ++k) {
            float mag = sqrtf(re[k] * re[k] + im[k] * im[k]) / (float)(n * 0.25);
            if (mag > peak)
                peak = mag;
        }
        out_bands[b] = summa_sfx__clampf(log10f(1.0f + peak * 18.0f) / log10f(19.0f), 0.0f, 1.0f);
    }
}

static bool summa_sfx__dron_f(const SummaDron* m, const char* kw, float* out) {
    const SummaDron* v = summa_dron_map_get_keyword(m, kw);
    if (!v)
        return false;
    if (v->type == SummaDronFloat) {
        *out = (float)v->as.floating;
        return true;
    }
    if (v->type == SummaDronInt) {
        *out = (float)v->as.integer;
        return true;
    }
    return false;
}

static bool summa_sfx__dron_i(const SummaDron* m, const char* kw, int* out) {
    const SummaDron* v = summa_dron_map_get_keyword(m, kw);
    if (!v)
        return false;
    if (v->type == SummaDronInt) {
        *out = (int)v->as.integer;
        return true;
    }
    if (v->type == SummaDronFloat) {
        *out = (int)v->as.floating;
        return true;
    }
    return false;
}

bool summa_sfx_patch_to_dron_text(const SummaSfxPatch* patch, bool pretty, char** out_text, size_t* out_len) {
    if (!patch || !out_text)
        return false;
    SummaDron m = summa_dron_make_map();
    summa_dron_map_set(&m, summa_dron_make_keyword("wave"), summa_dron_make_string(summa_sfx_wave_name(patch->wave)));
    summa_dron_map_set(&m, summa_dron_make_keyword("base-freq"), summa_dron_make_float(patch->base_freq));
    summa_dron_map_set(&m, summa_dron_make_keyword("min-freq"), summa_dron_make_float(patch->min_freq));
    summa_dron_map_set(&m, summa_dron_make_keyword("freq-ramp"), summa_dron_make_float(patch->freq_ramp));
    summa_dron_map_set(&m, summa_dron_make_keyword("freq-dramp"), summa_dron_make_float(patch->freq_dramp));
    summa_dron_map_set(&m, summa_dron_make_keyword("duty"), summa_dron_make_float(patch->duty));
    summa_dron_map_set(&m, summa_dron_make_keyword("duty-ramp"), summa_dron_make_float(patch->duty_ramp));
    summa_dron_map_set(&m, summa_dron_make_keyword("fm-ratio"), summa_dron_make_float(patch->fm_ratio));
    summa_dron_map_set(&m, summa_dron_make_keyword("fm-depth"), summa_dron_make_float(patch->fm_depth));
    summa_dron_map_set(&m, summa_dron_make_keyword("fm-feedback"), summa_dron_make_float(patch->fm_feedback));
    summa_dron_map_set(&m, summa_dron_make_keyword("env-attack"), summa_dron_make_float(patch->env_attack));
    summa_dron_map_set(&m, summa_dron_make_keyword("env-sustain"), summa_dron_make_float(patch->env_sustain));
    summa_dron_map_set(&m, summa_dron_make_keyword("env-punch"), summa_dron_make_float(patch->env_punch));
    summa_dron_map_set(&m, summa_dron_make_keyword("env-decay"), summa_dron_make_float(patch->env_decay));
    summa_dron_map_set(&m, summa_dron_make_keyword("arp-mod"), summa_dron_make_float(patch->arp_mod));
    summa_dron_map_set(&m, summa_dron_make_keyword("arp-speed"), summa_dron_make_float(patch->arp_speed));
    summa_dron_map_set(&m, summa_dron_make_keyword("vib-depth"), summa_dron_make_float(patch->vib_depth));
    summa_dron_map_set(&m, summa_dron_make_keyword("vib-speed"), summa_dron_make_float(patch->vib_speed));
    summa_dron_map_set(&m, summa_dron_make_keyword("lfo-depth"), summa_dron_make_float(patch->lfo_depth));
    summa_dron_map_set(&m, summa_dron_make_keyword("lfo-freq"), summa_dron_make_float(patch->lfo_freq));
    summa_dron_map_set(&m, summa_dron_make_keyword("lfo-target"), summa_dron_make_int(patch->lfo_target));
    summa_dron_map_set(&m, summa_dron_make_keyword("repeat-speed"), summa_dron_make_float(patch->repeat_speed));
    summa_dron_map_set(&m, summa_dron_make_keyword("phaser-offset"), summa_dron_make_float(patch->phaser_offset));
    summa_dron_map_set(&m, summa_dron_make_keyword("phaser-sweep"), summa_dron_make_float(patch->phaser_sweep));
    summa_dron_map_set(
        &m, summa_dron_make_keyword("filter-mode"), summa_dron_make_string(summa_sfx_filter_name(patch->filter_mode)));
    summa_dron_map_set(&m, summa_dron_make_keyword("filter-cutoff"), summa_dron_make_float(patch->filter_cutoff));
    summa_dron_map_set(&m, summa_dron_make_keyword("filter-sweep"), summa_dron_make_float(patch->filter_sweep));
    summa_dron_map_set(
        &m, summa_dron_make_keyword("filter-resonance"), summa_dron_make_float(patch->filter_resonance));
    summa_dron_map_set(&m, summa_dron_make_keyword("bit-depth"), summa_dron_make_int(patch->bit_depth));
    summa_dron_map_set(
        &m, summa_dron_make_keyword("sample-rate-crush"), summa_dron_make_int(patch->sample_rate_crush));
    summa_dron_map_set(&m, summa_dron_make_keyword("drive"), summa_dron_make_float(patch->drive));
    summa_dron_map_set(&m, summa_dron_make_keyword("delay-ms"), summa_dron_make_float(patch->delay_ms));
    summa_dron_map_set(&m, summa_dron_make_keyword("delay-feedback"), summa_dron_make_float(patch->delay_feedback));
    summa_dron_map_set(&m, summa_dron_make_keyword("delay-mix"), summa_dron_make_float(patch->delay_mix));
    summa_dron_map_set(&m, summa_dron_make_keyword("volume"), summa_dron_make_float(patch->volume));

    SummaDron            tagged = summa_dron_make_tagged("SfxPatch", m);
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

bool summa_sfx_patch_from_dron_text(const char* text, SummaSfxPatch* out_patch, char* err_buf, size_t err_cap) {
    if (!text || !out_patch) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "invalid argument");
        return false;
    }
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
            snprintf(err_buf, err_cap, "expected SfxPatch map");
        summa_dron_free(&parsed.value);
        return false;
    }
    SummaSfxPatch    p  = summa_sfx_patch_default();
    const SummaDron* wv = summa_dron_map_get_keyword(m, "wave");
    if (wv && wv->type == SummaDronString && wv->as.slice.data) {
        summa_sfx_wave_from_name(wv->as.slice.data, &p.wave);
    }
    const SummaDron* fm = summa_dron_map_get_keyword(m, "filter-mode");
    if (fm && fm->type == SummaDronString && fm->as.slice.data) {
        summa_sfx_filter_from_name(fm->as.slice.data, &p.filter_mode);
    }
    summa_sfx__dron_f(m, "base-freq", &p.base_freq);
    summa_sfx__dron_f(m, "min-freq", &p.min_freq);
    summa_sfx__dron_f(m, "freq-ramp", &p.freq_ramp);
    summa_sfx__dron_f(m, "freq-dramp", &p.freq_dramp);
    summa_sfx__dron_f(m, "duty", &p.duty);
    summa_sfx__dron_f(m, "duty-ramp", &p.duty_ramp);
    summa_sfx__dron_f(m, "fm-ratio", &p.fm_ratio);
    summa_sfx__dron_f(m, "fm-depth", &p.fm_depth);
    summa_sfx__dron_f(m, "fm-feedback", &p.fm_feedback);
    summa_sfx__dron_f(m, "env-attack", &p.env_attack);
    summa_sfx__dron_f(m, "env-sustain", &p.env_sustain);
    summa_sfx__dron_f(m, "env-punch", &p.env_punch);
    summa_sfx__dron_f(m, "env-decay", &p.env_decay);
    summa_sfx__dron_f(m, "arp-mod", &p.arp_mod);
    summa_sfx__dron_f(m, "arp-speed", &p.arp_speed);
    summa_sfx__dron_f(m, "vib-depth", &p.vib_depth);
    summa_sfx__dron_f(m, "vib-speed", &p.vib_speed);
    summa_sfx__dron_f(m, "lfo-depth", &p.lfo_depth);
    summa_sfx__dron_f(m, "lfo-freq", &p.lfo_freq);
    summa_sfx__dron_i(m, "lfo-target", &p.lfo_target);
    summa_sfx__dron_f(m, "repeat-speed", &p.repeat_speed);
    summa_sfx__dron_f(m, "phaser-offset", &p.phaser_offset);
    summa_sfx__dron_f(m, "phaser-sweep", &p.phaser_sweep);
    summa_sfx__dron_f(m, "filter-cutoff", &p.filter_cutoff);
    summa_sfx__dron_f(m, "filter-sweep", &p.filter_sweep);
    summa_sfx__dron_f(m, "filter-resonance", &p.filter_resonance);
    summa_sfx__dron_i(m, "bit-depth", &p.bit_depth);
    summa_sfx__dron_i(m, "sample-rate-crush", &p.sample_rate_crush);
    summa_sfx__dron_f(m, "drive", &p.drive);
    summa_sfx__dron_f(m, "delay-ms", &p.delay_ms);
    summa_sfx__dron_f(m, "delay-feedback", &p.delay_feedback);
    summa_sfx__dron_f(m, "delay-mix", &p.delay_mix);
    summa_sfx__dron_f(m, "volume", &p.volume);

    *out_patch = p;
    summa_dron_free(&parsed.value);
    return true;
}

void summa_sfx_free(void* ptr) {
    free(ptr);
}

#endif /* SUMMA_SFX_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SFX_IMPLEMENTATION */
