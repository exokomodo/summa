#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SFX_IMPLEMENTATION
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <summa/sfx/sfx.h>

int main(void) {
    SummaSfxPatch patch  = summa_sfx_patch_preset(SUMMA_SFX_PRESET_POWERUP, 2025ULL);
    uint32_t      frames = 0u;
    float*        pcm    = summa_sfx_synthesize_alloc(&patch, 48000u, &frames);
    float         peak   = 0.0f;
    for (uint32_t i = 0; i < frames; ++i) {
        if (fabsf(pcm[i]) > peak)
            peak = fabsf(pcm[i]);
    }
    char*  dron = nullptr;
    size_t dlen = 0u;
    summa_sfx_patch_to_dron_text(&patch, true, &dron, &dlen);
    printf("Synthesized %u frames (peak=%.3f)\n%s\n", frames, peak, dron ? dron : "");
    summa_sfx_free(dron);
    free(pcm);
    return 0;
}
