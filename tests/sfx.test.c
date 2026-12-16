#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SFX_IMPLEMENTATION
#define SUMMA_TEST_IMPLEMENTATION
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <summa/sfx/sfx.h>
#include <summa/test/test.h>

typedef char* SfxStrPtr;
static void   free_sfx_str(SfxStrPtr p) {
    summa_sfx_free(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(SfxStrPtr, var, init, free_sfx_str)

typedef float* SfxF32Ptr;
static void    free_sfx_f32(SfxF32Ptr p) {
    free(p);
}
#define SCOPED_PCM(var, init) SUMMA_TEST_SCOPED_VALUE(SfxF32Ptr, var, init, free_sfx_f32)

static void test_sfx_presets_determinism_and_fft(void) {
    for (int k = 0; k <= (int)SUMMA_SFX_PRESET_DRONE; ++k) {
        SummaSfxPatch p1 = summa_sfx_patch_preset((SummaSfxPresetKind)k, 42ULL);
        SummaSfxPatch p2 = summa_sfx_patch_preset((SummaSfxPresetKind)k, 42ULL);
        SUMMA_TEST_ASSERT(memcmp(&p1, &p2, sizeof(p1)) == 0);

        uint32_t n1 = 0u, n2 = 0u;
        SCOPED_PCM(pcm1, summa_sfx_synthesize_alloc(&p1, 48000u, &n1))
        SCOPED_PCM(pcm2, summa_sfx_synthesize_alloc(&p2, 48000u, &n2)) {
            SUMMA_TEST_ASSERT(pcm1 != nullptr && pcm2 != nullptr);
            SUMMA_TEST_ASSERT_EQ(n1, n2);
            SUMMA_TEST_ASSERT(n1 > 100u);
            float peak = 0.0f;
            for (uint32_t i = 0; i < n1; ++i) {
                SUMMA_TEST_ASSERT(isfinite(pcm1[i]));
                SUMMA_TEST_ASSERT(pcm1[i] == pcm2[i]);
                if (fabsf(pcm1[i]) > peak)
                    peak = fabsf(pcm1[i]);
            }
            SUMMA_TEST_ASSERT(peak > 0.02f);

            float bands[16] = {0};
            summa_sfx_compute_fft_bands(pcm1, n1, bands, 16u);
            float sum = 0.0f;
            for (size_t b = 0; b < 16u; ++b)
                sum += bands[b];
            SUMMA_TEST_ASSERT(sum > 0.05f);
        }
    }
}

static void test_sfx_mutate_and_dron_roundtrip(void) {
    SummaSfxPatch laser = summa_sfx_patch_preset(SUMMA_SFX_PRESET_LASER, 99ULL);
    SummaSfxPatch mut   = summa_sfx_patch_mutate(&laser, 0.35f, 1001ULL);
    SUMMA_TEST_ASSERT(mut.base_freq != laser.base_freq || mut.freq_ramp != laser.freq_ramp);

    char*  txt = nullptr;
    size_t len = 0u;
    SUMMA_TEST_ASSERT(summa_sfx_patch_to_dron_text(&mut, true, &txt, &len));
    SCOPED_STR(owned_txt, txt) {
        SUMMA_TEST_ASSERT(owned_txt != nullptr && len > 20u);
        SUMMA_TEST_ASSERT(strstr(owned_txt, "SfxPatch") != nullptr);

        SummaSfxPatch parsed   = {0};
        char          err[128] = {0};
        SUMMA_TEST_ASSERT(summa_sfx_patch_from_dron_text(owned_txt, &parsed, err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(mut.wave, parsed.wave);
        SUMMA_TEST_ASSERT_EQ(mut.filter_mode, parsed.filter_mode);
        SUMMA_TEST_ASSERT(fabsf(mut.base_freq - parsed.base_freq) < 0.01f);
        SUMMA_TEST_ASSERT(fabsf(mut.delay_ms - parsed.delay_ms) < 0.01f);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("sfx", argc, argv);
    SUMMA_TEST_RUN(test_sfx_presets_determinism_and_fft);
    SUMMA_TEST_RUN(test_sfx_mutate_and_dron_roundtrip);
    return summa_test_end();
}
