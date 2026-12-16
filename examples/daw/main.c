#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SFX_IMPLEMENTATION
#define SUMMA_DAW_IMPLEMENTATION
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <summa/daw/daw.h>

int main(void) {
    SummaDawSong song = {0};
    summa_daw_song_init(&song, 48000u);
    song.bpm = 132.0f;
    summa_daw_set_step(&song, 0u, 2u, 0u, true, 120u);
    summa_daw_set_step(&song, 0u, 2u, 4u, true, 110u);
    summa_daw_set_step(&song, 0u, 2u, 8u, true, 120u);
    summa_daw_add_note(
        &song,
        0u,
        (SummaDawNote){.start_tick = 0u, .duration_tick = 48u, .midi_note = 60u, .velocity = 110u, .track_idx = 0u});

    uint32_t frames = 0u;
    float*   pcm    = summa_daw_bounce_alloc(&song, 12000u, -1, &frames);
    float    peak   = 0.0f;
    for (uint32_t i = 0; i < frames * 2u; ++i) {
        if (fabsf(pcm[i]) > peak)
            peak = fabsf(pcm[i]);
    }
    char*  dron = nullptr;
    size_t dlen = 0u;
    summa_daw_song_to_dron_text(&song, true, &dron, &dlen);
    printf("Bounced %u stereo frames (peak=%.3f)\n%.400s\n", frames, peak, dron ? dron : "");
    summa_daw_free(dron);
    free(pcm);
    summa_daw_song_free(&song);
    return 0;
}
