#ifndef KOMODO_KM_AUDIO_H
#define KOMODO_KM_AUDIO_H

/*
 * komodo/km_audio.h — deterministic software audio mixer, WAV loader, and synth.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    KM_AUDIO_SAMPLE_RATE = 44100,
    KM_AUDIO_MAX_SOUNDS  = 64,
    KM_AUDIO_MAX_VOICES  = 32,
};

typedef uint32_t KmSoundId; /* 0 = invalid / synth tone */
typedef uint32_t KmVoiceId;

typedef enum {
    KM_WAVE_SINE = 0,
    KM_WAVE_SQUARE,
    KM_WAVE_TRIANGLE,
    KM_WAVE_SAW,
    KM_WAVE_NOISE,
} KmWaveKind;

typedef struct {
    float*   samples; /* normalized [-1, 1], interleaved channels */
    uint32_t frame_count;
    uint32_t channels; /* 1 or 2 */
    uint32_t sample_rate;
    bool     in_use;
} KmSound;

typedef struct {
    KmVoiceId  id;
    KmSoundId  sound_id; /* 0 for procedural tone */
    KmWaveKind wave;
    float      freq_hz;
    double     phase;
    double     frame_pos;
    double     duration_sec;
    double     elapsed_sec;
    float      volume;
    float      pan; /* -1.0 (left) .. +1.0 (right) */
    float      pitch;
    bool       loop;
    uint32_t   noise_state;
    bool       active;
} KmVoice;

typedef struct {
    uint32_t sample_rate;
    float    master_volume;
    KmSound  sounds[KM_AUDIO_MAX_SOUNDS];
    KmVoice  voices[KM_AUDIO_MAX_VOICES];
    uint32_t next_voice_id;
} KmAudioMixer;

void km_audio_init(KmAudioMixer* mx, uint32_t sample_rate);
void km_audio_free(KmAudioMixer* mx);

KmSoundId km_audio_create_pcm(
    KmAudioMixer* mx, const float* samples, uint32_t frame_count, uint32_t channels, uint32_t sample_rate);
KmSoundId km_audio_load_wav_memory(KmAudioMixer* mx, const uint8_t* data, size_t len);
KmSoundId km_audio_load_wav_file(KmAudioMixer* mx, const char* path);
bool      km_audio_write_wav_file(const char*  path,
                                  const float* interleaved_stereo,
                                  uint32_t     frame_count,
                                  uint32_t     sample_rate);
void      km_audio_destroy_sound(KmAudioMixer* mx, KmSoundId id);

KmVoiceId km_audio_play_sound(KmAudioMixer* mx, KmSoundId sound, float volume, float pan, float pitch, bool loop);
KmVoiceId
km_audio_play_tone(KmAudioMixer* mx, KmWaveKind wave, float freq_hz, double duration_sec, float volume, float pan);
void     km_audio_stop_voice(KmAudioMixer* mx, KmVoiceId voice);
void     km_audio_stop_all(KmAudioMixer* mx);
void     km_audio_set_master_volume(KmAudioMixer* mx, float volume);
uint32_t km_audio_active_voice_count(const KmAudioMixer* mx);

void km_audio_mix_f32(KmAudioMixer* mx, float* out_interleaved_stereo, uint32_t frame_count);

#endif /* KOMODO_KM_AUDIO_H */
