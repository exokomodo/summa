#include <komodo/km_audio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t km_rd_le16(const uint8_t* p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t km_rd_le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void km_wr_le16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static void km_wr_le32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static float km_clamp_f32(float v, float lo, float hi) {
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

void km_audio_init(KmAudioMixer* mx, uint32_t sample_rate) {
    if (!mx)
        return;
    memset(mx, 0, sizeof(*mx));
    mx->sample_rate   = sample_rate ? sample_rate : (uint32_t)KM_AUDIO_SAMPLE_RATE;
    mx->master_volume = 1.0f;
    mx->next_voice_id = 1u;
}

void km_audio_free(KmAudioMixer* mx) {
    if (!mx)
        return;
    for (uint32_t i = 0; i < KM_AUDIO_MAX_SOUNDS; ++i) {
        if (mx->sounds[i].in_use)
            free(mx->sounds[i].samples);
    }
    memset(mx, 0, sizeof(*mx));
}

KmSoundId km_audio_create_pcm(
    KmAudioMixer* mx, const float* samples, uint32_t frame_count, uint32_t channels, uint32_t sample_rate) {
    if (!mx || !samples || frame_count == 0u || (channels != 1u && channels != 2u))
        return 0u;
    uint32_t sr = sample_rate ? sample_rate : mx->sample_rate;
    for (uint32_t i = 0; i < KM_AUDIO_MAX_SOUNDS; ++i) {
        if (!mx->sounds[i].in_use) {
            size_t total = (size_t)frame_count * (size_t)channels;
            float* copy  = malloc(total * sizeof(float));
            if (!copy)
                return 0u;
            memcpy(copy, samples, total * sizeof(float));
            mx->sounds[i] = (KmSound){
                .samples     = copy,
                .frame_count = frame_count,
                .channels    = channels,
                .sample_rate = sr,
                .in_use      = true,
            };
            return i + 1u;
        }
    }
    return 0u;
}

KmSoundId km_audio_load_wav_memory(KmAudioMixer* mx, const uint8_t* data, size_t len) {
    if (!mx || !data || len < 44u)
        return 0u;
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0)
        return 0u;

    bool           found_fmt    = false;
    uint16_t       audio_fmt    = 0u;
    uint16_t       channels     = 0u;
    uint32_t       sample_rate  = 0u;
    uint16_t       bits_per_smp = 0u;
    const uint8_t* pcm_data     = nullptr;
    uint32_t       pcm_bytes    = 0u;

    size_t pos = 12u;
    while (pos + 8u <= len) {
        const uint8_t* tag      = data + pos;
        uint32_t       chunk_sz = km_rd_le32(data + pos + 4u);
        pos += 8u;
        if (chunk_sz > len - pos)
            break;
        if (memcmp(tag, "fmt ", 4) == 0 && chunk_sz >= 16u) {
            audio_fmt    = km_rd_le16(data + pos + 0u);
            channels     = km_rd_le16(data + pos + 2u);
            sample_rate  = km_rd_le32(data + pos + 4u);
            bits_per_smp = km_rd_le16(data + pos + 14u);
            found_fmt    = true;
        } else if (memcmp(tag, "data", 4) == 0) {
            pcm_data  = data + pos;
            pcm_bytes = chunk_sz;
        }
        pos += (size_t)chunk_sz + ((size_t)chunk_sz & 1u);
    }

    if (!found_fmt || !pcm_data || pcm_bytes == 0u || (channels != 1u && channels != 2u) || sample_rate == 0u)
        return 0u;

    uint32_t bytes_per_sample = (uint32_t)(bits_per_smp / 8u);
    if (bytes_per_sample == 0u)
        return 0u;
    uint32_t frame_bytes = bytes_per_sample * (uint32_t)channels;
    uint32_t frames      = pcm_bytes / frame_bytes;
    if (frames == 0u)
        return 0u;

    bool valid =
        (audio_fmt == 1u && (bits_per_smp == 8u || bits_per_smp == 16u)) || (audio_fmt == 3u && bits_per_smp == 32u);
    if (!valid)
        return 0u;

    size_t n_smp = (size_t)frames * (size_t)channels;
    float* buf   = malloc(n_smp * sizeof(float));
    if (!buf)
        return 0u;

    if (audio_fmt == 1u && bits_per_smp == 8u) {
        for (size_t i = 0; i < n_smp; ++i) {
            buf[i] = ((float)pcm_data[i] - 128.0f) / 128.0f;
        }
    } else if (audio_fmt == 1u && bits_per_smp == 16u) {
        for (size_t i = 0; i < n_smp; ++i) {
            int16_t s = (int16_t)km_rd_le16(pcm_data + i * 2u);
            buf[i]    = (float)s / 32768.0f;
        }
    } else {
        for (size_t i = 0; i < n_smp; ++i) {
            uint32_t bits = km_rd_le32(pcm_data + i * 4u);
            float    v    = 0.0f;
            memcpy(&v, &bits, sizeof(v));
            buf[i] = km_clamp_f32(v, -1.0f, 1.0f);
        }
    }

    KmSoundId id = km_audio_create_pcm(mx, buf, frames, channels, sample_rate);
    free(buf);
    return id;
}

KmSoundId km_audio_load_wav_file(KmAudioMixer* mx, const char* path) {
    if (!mx || !path)
        return 0u;
    FILE* f = fopen(path, "rb");
    if (!f)
        return 0u;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0u;
    }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return 0u;
    }
    uint8_t* bytes = malloc((size_t)sz);
    if (!bytes) {
        fclose(f);
        return 0u;
    }
    size_t n = fread(bytes, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(bytes);
        return 0u;
    }
    KmSoundId id = km_audio_load_wav_memory(mx, bytes, n);
    free(bytes);
    return id;
}

bool km_audio_write_wav_file(const char*  path,
                             const float* interleaved_stereo,
                             uint32_t     frame_count,
                             uint32_t     sample_rate) {
    if (!path || !interleaved_stereo || frame_count == 0u)
        return false;
    uint32_t sr         = sample_rate ? sample_rate : (uint32_t)KM_AUDIO_SAMPLE_RATE;
    uint32_t data_bytes = frame_count * 2u * 2u;
    uint32_t riff_size  = 36u + data_bytes;

    uint8_t hdr[44] = {0};
    memcpy(hdr + 0, "RIFF", 4);
    km_wr_le32(hdr + 4, riff_size);
    memcpy(hdr + 8, "WAVEfmt ", 8);
    km_wr_le32(hdr + 16, 16u);
    km_wr_le16(hdr + 20, 1u); /* PCM */
    km_wr_le16(hdr + 22, 2u); /* stereo */
    km_wr_le32(hdr + 24, sr);
    km_wr_le32(hdr + 28, sr * 4u);
    km_wr_le16(hdr + 32, 4u);
    km_wr_le16(hdr + 34, 16u);
    memcpy(hdr + 36, "data", 4);
    km_wr_le32(hdr + 40, data_bytes);

    FILE* f = fopen(path, "wb");
    if (!f)
        return false;
    if (fwrite(hdr, 1u, sizeof(hdr), f) != sizeof(hdr)) {
        fclose(f);
        return false;
    }
    int16_t* pcm = malloc((size_t)frame_count * 2u * sizeof(int16_t));
    if (!pcm) {
        fclose(f);
        return false;
    }
    for (size_t i = 0; i < (size_t)frame_count * 2u; ++i) {
        float s = km_clamp_f32(interleaved_stereo[i], -1.0f, 1.0f);
        pcm[i]  = (int16_t)(s * 32767.0f);
    }
    size_t w  = fwrite(pcm, sizeof(int16_t), (size_t)frame_count * 2u, f);
    int    rc = fclose(f);
    free(pcm);
    return w == (size_t)frame_count * 2u && rc == 0;
}

void km_audio_destroy_sound(KmAudioMixer* mx, KmSoundId id) {
    if (!mx || id == 0u || id > KM_AUDIO_MAX_SOUNDS)
        return;
    KmSound* s = &mx->sounds[id - 1u];
    if (!s->in_use)
        return;
    for (uint32_t i = 0; i < KM_AUDIO_MAX_VOICES; ++i) {
        if (mx->voices[i].active && mx->voices[i].sound_id == id)
            mx->voices[i].active = false;
    }
    free(s->samples);
    memset(s, 0, sizeof(*s));
}

static KmVoice* km_audio_alloc_voice(KmAudioMixer* mx) {
    for (uint32_t i = 0; i < KM_AUDIO_MAX_VOICES; ++i) {
        if (!mx->voices[i].active)
            return &mx->voices[i];
    }
    return nullptr;
}

KmVoiceId km_audio_play_sound(KmAudioMixer* mx, KmSoundId sound, float volume, float pan, float pitch, bool loop) {
    if (!mx || sound == 0u || sound > KM_AUDIO_MAX_SOUNDS || !mx->sounds[sound - 1u].in_use)
        return 0u;
    KmVoice* v = km_audio_alloc_voice(mx);
    if (!v)
        return 0u;
    uint32_t vid = mx->next_voice_id++;
    if (mx->next_voice_id == 0u)
        mx->next_voice_id = 1u;
    *v = (KmVoice){
        .id       = vid,
        .sound_id = sound,
        .volume   = volume < 0.0f ? 0.0f : volume,
        .pan      = km_clamp_f32(pan, -1.0f, 1.0f),
        .pitch    = pitch > 0.05f ? pitch : 0.05f,
        .loop     = loop,
        .active   = true,
    };
    return vid;
}

KmVoiceId
km_audio_play_tone(KmAudioMixer* mx, KmWaveKind wave, float freq_hz, double duration_sec, float volume, float pan) {
    if (!mx || freq_hz <= 0.0f || duration_sec <= 0.0)
        return 0u;
    KmVoice* v = km_audio_alloc_voice(mx);
    if (!v)
        return 0u;
    uint32_t vid = mx->next_voice_id++;
    if (mx->next_voice_id == 0u)
        mx->next_voice_id = 1u;
    *v = (KmVoice){
        .id           = vid,
        .sound_id     = 0u,
        .wave         = wave,
        .freq_hz      = freq_hz,
        .duration_sec = duration_sec,
        .volume       = volume < 0.0f ? 0.0f : volume,
        .pan          = km_clamp_f32(pan, -1.0f, 1.0f),
        .pitch        = 1.0f,
        .noise_state  = 0x9e3779b9u ^ vid,
        .active       = true,
    };
    return vid;
}

void km_audio_stop_voice(KmAudioMixer* mx, KmVoiceId voice) {
    if (!mx || voice == 0u)
        return;
    for (uint32_t i = 0; i < KM_AUDIO_MAX_VOICES; ++i) {
        if (mx->voices[i].active && mx->voices[i].id == voice) {
            mx->voices[i].active = false;
            return;
        }
    }
}

void km_audio_stop_all(KmAudioMixer* mx) {
    if (!mx)
        return;
    for (uint32_t i = 0; i < KM_AUDIO_MAX_VOICES; ++i) {
        mx->voices[i].active = false;
    }
}

void km_audio_set_master_volume(KmAudioMixer* mx, float volume) {
    if (!mx)
        return;
    mx->master_volume = volume < 0.0f ? 0.0f : volume;
}

uint32_t km_audio_active_voice_count(const KmAudioMixer* mx) {
    if (!mx)
        return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0; i < KM_AUDIO_MAX_VOICES; ++i) {
        if (mx->voices[i].active)
            n++;
    }
    return n;
}

static float km_eval_wave(KmVoice* v) {
    double p = v->phase - floor(v->phase);
    switch (v->wave) {
    case KM_WAVE_SINE:
        return sinf((float)(p * 6.283185307179586));
    case KM_WAVE_SQUARE:
        return p < 0.5 ? 1.0f : -1.0f;
    case KM_WAVE_TRIANGLE: {
        double t = 4.0 * p;
        if (p < 0.25)
            return (float)t;
        if (p < 0.75)
            return (float)(2.0 - t);
        return (float)(t - 4.0);
    }
    case KM_WAVE_SAW:
        return (float)(2.0 * p - 1.0);
    case KM_WAVE_NOISE: {
        uint32_t x = v->noise_state ? v->noise_state : 1u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        v->noise_state = x;
        return ((float)(x & 0xffffu) / 32767.5f) - 1.0f;
    }
    }
    return 0.0f;
}

void km_audio_mix_f32(KmAudioMixer* mx, float* out_interleaved_stereo, uint32_t frame_count) {
    if (!mx || !out_interleaved_stereo || frame_count == 0u)
        return;
    memset(out_interleaved_stereo, 0, (size_t)frame_count * 2u * sizeof(float));

    const double inv_sr = 1.0 / (double)(mx->sample_rate ? mx->sample_rate : (uint32_t)KM_AUDIO_SAMPLE_RATE);

    for (uint32_t vi = 0; vi < KM_AUDIO_MAX_VOICES; ++vi) {
        KmVoice* v = &mx->voices[vi];
        if (!v->active)
            continue;

        float pan    = km_clamp_f32(v->pan, -1.0f, 1.0f);
        float gain_l = v->volume * (pan <= 0.0f ? 1.0f : 1.0f - pan);
        float gain_r = v->volume * (pan >= 0.0f ? 1.0f : 1.0f + pan);

        if (v->sound_id != 0u) {
            if (v->sound_id > KM_AUDIO_MAX_SOUNDS || !mx->sounds[v->sound_id - 1u].in_use) {
                v->active = false;
                continue;
            }
            const KmSound* s    = &mx->sounds[v->sound_id - 1u];
            double         step = (double)v->pitch * ((double)s->sample_rate * inv_sr);

            for (uint32_t f = 0; f < frame_count; ++f) {
                if (v->frame_pos >= (double)s->frame_count) {
                    if (v->loop) {
                        v->frame_pos = fmod(v->frame_pos, (double)s->frame_count);
                    } else {
                        v->active = false;
                        break;
                    }
                }
                uint32_t i0 = (uint32_t)v->frame_pos;
                uint32_t i1 = i0 + 1u;
                if (i1 >= s->frame_count)
                    i1 = v->loop ? 0u : (s->frame_count - 1u);
                float frac = (float)(v->frame_pos - (double)i0);

                float sl = 0.0f;
                float sr = 0.0f;
                if (s->channels == 1u) {
                    float m = s->samples[i0] + (s->samples[i1] - s->samples[i0]) * frac;
                    sl      = m;
                    sr      = m;
                } else {
                    sl = s->samples[i0 * 2u] + (s->samples[i1 * 2u] - s->samples[i0 * 2u]) * frac;
                    sr = s->samples[i0 * 2u + 1u] + (s->samples[i1 * 2u + 1u] - s->samples[i0 * 2u + 1u]) * frac;
                }
                out_interleaved_stereo[f * 2u + 0u] += sl * gain_l;
                out_interleaved_stereo[f * 2u + 1u] += sr * gain_r;
                v->frame_pos += step;
            }
        } else {
            double pstep  = (double)v->freq_hz * inv_sr;
            double fade_s = v->duration_sec < 0.006 ? v->duration_sec * 0.5 : 0.003;
            for (uint32_t f = 0; f < frame_count; ++f) {
                if (v->elapsed_sec >= v->duration_sec) {
                    v->active = false;
                    break;
                }
                float env = 1.0f;
                if (fade_s > 0.0) {
                    if (v->elapsed_sec < fade_s)
                        env = (float)(v->elapsed_sec / fade_s);
                    double rem = v->duration_sec - v->elapsed_sec;
                    if (rem < fade_s) {
                        float r = (float)(rem / fade_s);
                        if (r < env)
                            env = r;
                    }
                }
                float smp = km_eval_wave(v) * env;
                out_interleaved_stereo[f * 2u + 0u] += smp * gain_l;
                out_interleaved_stereo[f * 2u + 1u] += smp * gain_r;
                v->phase += pstep;
                v->elapsed_sec += inv_sr;
            }
        }
    }

    float master = mx->master_volume;
    for (size_t i = 0; i < (size_t)frame_count * 2u; ++i) {
        out_interleaved_stereo[i] = km_clamp_f32(out_interleaved_stereo[i] * master, -1.0f, 1.0f);
    }
}
