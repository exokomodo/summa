#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SFX_IMPLEMENTATION
#define SUMMA_DAW_IMPLEMENTATION
#define SUMMA_TEST_IMPLEMENTATION
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <summa/daw/daw.h>
#include <summa/test/test.h>

typedef char* DawStrPtr;
static void   free_daw_str(DawStrPtr p) {
    summa_daw_free(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(DawStrPtr, var, init, free_daw_str)

typedef float* DawF32Ptr;
static void    free_daw_f32(DawF32Ptr p) {
    free(p);
}
#define SCOPED_PCM(var, init) SUMMA_TEST_SCOPED_VALUE(DawF32Ptr, var, init, free_daw_f32)

typedef uint8_t* DawU8Ptr;
static void      free_daw_u8(DawU8Ptr p) {
    free(p);
}
#define SCOPED_U8(var, init) SUMMA_TEST_SCOPED_VALUE(DawU8Ptr, var, init, free_daw_u8)

typedef SummaDawSong* DawSongPtr;
static void           free_daw_song_val(DawSongPtr s) {
    summa_daw_song_free(s);
}
#define SCOPED_SONG(var, sr)               \
    SummaDawSong var##_box = {0};          \
    summa_daw_song_init(&var##_box, (sr)); \
    SUMMA_TEST_SCOPED_VALUE(DawSongPtr, var, &var##_box, free_daw_song_val)

static void test_daw_render_stems_choke_and_dynamic_sections(void) {
    SCOPED_SONG(song, 48000u) {
        song->bpm       = 128.0f;
        song->metronome = true;
        SUMMA_TEST_ASSERT(summa_daw_set_step(song, 0u, 2u, 0u, true, 120u));
        SUMMA_TEST_ASSERT(summa_daw_set_step(song, 0u, 2u, 2u, true, 100u));
        SUMMA_TEST_ASSERT(summa_daw_set_step(song, 0u, 2u, 3u, true, 100u)); /* choke OpenHH/ClosedHH */
        SUMMA_TEST_ASSERT(summa_daw_add_note(
            song,
            0u,
            (SummaDawNote){
                .start_tick = 0u, .duration_tick = 48u, .midi_note = 60u, .velocity = 110u, .track_idx = 0u}));
        SUMMA_TEST_ASSERT(summa_daw_add_note(
            song,
            0u,
            (SummaDawNote){
                .start_tick = 48u, .duration_tick = 48u, .midi_note = 67u, .velocity = 105u, .track_idx = 0u}));
        SUMMA_TEST_ASSERT(summa_daw_add_note(
            song,
            0u,
            (SummaDawNote){
                .start_tick = 0u, .duration_tick = 96u, .midi_note = 36u, .velocity = 120u, .track_idx = 1u}));

        int c0 = summa_daw_place_clip(song, 0u, 0u, 0u, 384u);
        SUMMA_TEST_ASSERT(c0 >= 0);
        SUMMA_TEST_ASSERT(summa_daw_split_clip(song, (uint32_t)c0, 192u));
        SUMMA_TEST_ASSERT_EQ(2u, song->clip_count);

        int s0 = summa_daw_add_section(song, "Calm", 0u, 384u, true);
        int s1 = summa_daw_add_section(song, "Combat", 384u, 768u, true);
        SUMMA_TEST_ASSERT(s0 == 0 && s1 == 1);
        SUMMA_TEST_ASSERT(summa_daw_trigger_section(song, s1, false));
        SUMMA_TEST_ASSERT_EQ(s1, song->queued_section);

        uint32_t master_frames = 0u, stem_frames = 0u;
        SCOPED_PCM(master, summa_daw_bounce_alloc(song, 24000u, -1, &master_frames))
        SCOPED_PCM(stem0, summa_daw_bounce_alloc(song, 24000u, 0, &stem_frames)) {
            SUMMA_TEST_ASSERT(master != nullptr && stem0 != nullptr);
            SUMMA_TEST_ASSERT_EQ(24000u, master_frames);
            float m_peak = 0.0f, s_peak = 0.0f;
            for (uint32_t i = 0; i < master_frames * 2u; ++i) {
                SUMMA_TEST_ASSERT(isfinite(master[i]));
                if (fabsf(master[i]) > m_peak)
                    m_peak = fabsf(master[i]);
                if (fabsf(stem0[i]) > s_peak)
                    s_peak = fabsf(stem0[i]);
            }
            SUMMA_TEST_ASSERT(m_peak > 0.05f);
            SUMMA_TEST_ASSERT(s_peak > 0.02f);
        }
    }
}

static void test_daw_dron_and_midi_roundtrip(void) {
    SCOPED_SONG(song, 48000u) {
        song->bpm = 140.0f;
        snprintf(song->title, sizeof(song->title), "Boss Battle");
        SUMMA_TEST_ASSERT(summa_daw_set_step(song, 0u, 2u, 0u, true, 115u));
        SUMMA_TEST_ASSERT(summa_daw_add_note(
            song,
            0u,
            (SummaDawNote){
                .start_tick = 11u, .duration_tick = 48u, .midi_note = 64u, .velocity = 110u, .track_idx = 0u}));
        summa_daw_quantize_pattern(song, 0u, 24u);
        SUMMA_TEST_ASSERT_EQ(0u, song->patterns[0].notes[0].start_tick);

        char*  txt = nullptr;
        size_t len = 0u;
        SUMMA_TEST_ASSERT(summa_daw_song_to_dron_text(song, true, &txt, &len));
        SCOPED_STR(dron_txt, txt) {
            SUMMA_TEST_ASSERT(strstr(dron_txt, "DawSong") != nullptr);
            SCOPED_SONG(parsed, 48000u) {
                char err[128] = {0};
                SUMMA_TEST_ASSERT(summa_daw_song_from_dron_text(dron_txt, parsed, err, sizeof(err)));
                SUMMA_TEST_ASSERT(fabsf(parsed->bpm - 140.0f) < 0.01f);
                SUMMA_TEST_ASSERT_EQ(1u, parsed->patterns[0].note_count);
                SUMMA_TEST_ASSERT_EQ(64u, parsed->patterns[0].notes[0].midi_note);
            }
        }

        uint8_t* mid_bytes = nullptr;
        size_t   mid_len   = 0u;
        SUMMA_TEST_ASSERT(summa_daw_export_midi(song, &mid_bytes, &mid_len));
        SCOPED_U8(mid_owned, mid_bytes) {
            SUMMA_TEST_ASSERT(mid_owned != nullptr && mid_len > 20u);
            SUMMA_TEST_ASSERT(memcmp(mid_owned, "MThd", 4u) == 0);
            SCOPED_SONG(mid_song, 48000u) {
                char err[128] = {0};
                SUMMA_TEST_ASSERT(summa_daw_import_midi(mid_owned, mid_len, mid_song, err, sizeof(err)));
                SUMMA_TEST_ASSERT(fabsf(mid_song->bpm - 140.0f) < 1.0f);
                SUMMA_TEST_ASSERT_EQ(1u, mid_song->patterns[0].note_count);
                SUMMA_TEST_ASSERT_EQ(64u, mid_song->patterns[0].notes[0].midi_note);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("daw", argc, argv);
    SUMMA_TEST_RUN(test_daw_render_stems_choke_and_dynamic_sections);
    SUMMA_TEST_RUN(test_daw_dron_and_midi_roundtrip);
    return summa_test_end();
}
