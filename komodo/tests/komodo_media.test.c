#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_audio.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <komodo/km_texture.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <summa/image/image.h>
#include <summa/test/test.h>

static void test_texture_atlas_sprite_and_png_roundtrip(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 160, 120, 1));

    KmTextureId tid = km_texture_create_rgba(&eng.textures, 4, 4, nullptr, KM_FILTER_NEAREST);
    SUMMA_TEST_ASSERT(tid != 0);
    const KmTexture* tex = km_texture_get(&eng.textures, tid);
    SUMMA_TEST_ASSERT(tex != nullptr);
    SUMMA_TEST_ASSERT_EQ(4u, tex->width);
    SUMMA_TEST_ASSERT_EQ(4u, tex->height);

    SUMMA_TEST_ASSERT(km_texture_set_pixel(&eng.textures, tid, 0, 0, km_color_rgb(0, 255, 0)));
    uint8_t quad[2 * 2 * 4];
    for (size_t i = 0; i < 4; ++i) {
        quad[i * 4 + 0] = 0;
        quad[i * 4 + 1] = 80;
        quad[i * 4 + 2] = 255;
        quad[i * 4 + 3] = 255;
    }
    SUMMA_TEST_ASSERT(km_texture_update_rgba(&eng.textures, tid, 2, 2, 2, 2, quad));

    KmTextureId lin_id = km_texture_create_rgba(&eng.textures, 2, 2, quad, KM_FILTER_LINEAR);
    SUMMA_TEST_ASSERT(lin_id != 0);

    km_engine_begin_step(&eng, 1.0f / 60.0f);
    km_clear(&eng.draw, km_color_rgb(10, 12, 18));

    KmRect tile = km_atlas_tile(2.0f, 2.0f, 1, 1);
    km_draw_sprite(&eng.draw,
                   tid,
                   tile,
                   (KmRect){10.0f, 10.0f, 40.0f, 40.0f},
                   0.0f,
                   true,
                   true,
                   km_color_rgba(255, 255, 255, 255));

    /* Draw clipped tinted linear sprite outside-clip pixel check */
    km_draw_push_clip(&eng.draw, (KmRect){80.0f, 20.0f, 24.0f, 24.0f});
    km_draw_sprite(&eng.draw,
                   lin_id,
                   (KmRect){0.0f, 0.0f, 2.0f, 2.0f},
                   (KmRect){70.0f, 10.0f, 48.0f, 48.0f},
                   0.35f,
                   false,
                   false,
                   km_color_rgba(255, 180, 180, 255));
    km_draw_pop_clip(&eng.draw);

    km_engine_end_step(&eng, true);

    KmColor blue_px = km_fb_get_pixel(&eng.fb, 30, 30);
    SUMMA_TEST_ASSERT(blue_px.b > 200);
    SUMMA_TEST_ASSERT(blue_px.r < 30);

    KmColor outside_clip = km_fb_get_pixel(&eng.fb, 74, 14);
    SUMMA_TEST_ASSERT_EQ(10, outside_clip.r);
    SUMMA_TEST_ASSERT_EQ(12, outside_clip.g);
    SUMMA_TEST_ASSERT_EQ(18, outside_clip.b);

    /* Encode framebuffer to PNG and reload through summa/image */
    uint8_t* png_bytes = nullptr;
    size_t   png_len   = 0;
    SUMMA_TEST_ASSERT(km_png_encode(eng.fb.width, eng.fb.height, eng.fb.pixels, &png_bytes, &png_len));
    KmTextureId reloaded = km_texture_load_memory(&eng.textures, png_bytes, png_len, KM_FILTER_NEAREST);
    free(png_bytes);
    SUMMA_TEST_ASSERT(reloaded != 0);
    const KmTexture* rt = km_texture_get(&eng.textures, reloaded);
    SUMMA_TEST_ASSERT(rt != nullptr);
    SUMMA_TEST_ASSERT_EQ(160u, rt->width);
    SUMMA_TEST_ASSERT_EQ(120u, rt->height);
    size_t idx = (30u * 160u + 30u) * 4u;
    SUMMA_TEST_ASSERT_EQ(blue_px.b, rt->pixels[idx + 2u]);

    /* Also reload non-PNG formats (QOI and BMP) through km_texture_load_memory */
    SummaImageEncodeResult qoi_enc =
        summa_image_encode(SUMMA_IMAGE_FORMAT_QOI, eng.fb.pixels, eng.fb.width, eng.fb.height, 4u);
    SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, qoi_enc.error);
    KmTextureId qoi_id = km_texture_load_memory(&eng.textures, qoi_enc.data, qoi_enc.len, KM_FILTER_NEAREST);
    summa_image_encode_result_free(&qoi_enc);
    SUMMA_TEST_ASSERT(qoi_id != 0);
    const KmTexture* qt = km_texture_get(&eng.textures, qoi_id);
    SUMMA_TEST_ASSERT(qt != nullptr && qt->width == 160u && qt->height == 120u);
    SUMMA_TEST_ASSERT_EQ(blue_px.b, qt->pixels[idx + 2u]);

    SummaImageEncodeResult bmp_enc =
        summa_image_encode(SUMMA_IMAGE_FORMAT_BMP, eng.fb.pixels, eng.fb.width, eng.fb.height, 4u);
    SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, bmp_enc.error);
    KmTextureId bmp_id = km_texture_load_memory(&eng.textures, bmp_enc.data, bmp_enc.len, KM_FILTER_NEAREST);
    summa_image_encode_result_free(&bmp_enc);
    SUMMA_TEST_ASSERT(bmp_id != 0);
    const KmTexture* bt = km_texture_get(&eng.textures, bmp_id);
    SUMMA_TEST_ASSERT(bt != nullptr && bt->width == 160u && bt->height == 120u);
    SUMMA_TEST_ASSERT_EQ(blue_px.b, bt->pixels[idx + 2u]);

    km_texture_destroy(&eng.textures, tid);
    km_texture_destroy(&eng.textures, lin_id);
    km_texture_destroy(&eng.textures, reloaded);
    km_texture_destroy(&eng.textures, qoi_id);
    km_texture_destroy(&eng.textures, bmp_id);
    SUMMA_TEST_ASSERT(km_texture_get(&eng.textures, tid) == nullptr);

    km_engine_free(&eng);
}

static void test_ttf_font_atlas_measure_and_draw(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 200, 80, 2));

    KmFontId fid = km_font_load_ttf_file(&eng.fonts, &eng.textures, "komodo/tests/data/test_mono.ttf", 20.0f);
    SUMMA_TEST_ASSERT(fid != 0);
    const KmFont* font = km_font_get(&eng.fonts, fid);
    SUMMA_TEST_ASSERT(font != nullptr);
    SUMMA_TEST_ASSERT(font->atlas_tex != 0);

    KmVec2 measured = km_font_measure_text(&eng.fonts, fid, "HELLO 42");
    SUMMA_TEST_ASSERT(measured.x > 10.0f);
    SUMMA_TEST_ASSERT(measured.y > 8.0f);

    km_engine_begin_step(&eng, 1.0f / 60.0f);
    km_clear(&eng.draw, km_color_rgb(10, 12, 18));
    km_draw_text_font(&eng.draw, fid, "HELLO 42", 12.0f, 20.0f, km_color_rgb(245, 245, 250));
    km_engine_end_step(&eng, true);

    size_t lit = 0;
    for (uint32_t y = 10; y < 70; ++y) {
        for (uint32_t x = 8; x < 180; ++x) {
            KmColor c = km_fb_get_pixel(&eng.fb, x, y);
            if (c.r > 150 && c.g > 150 && c.b > 150) {
                lit++;
            }
        }
    }
    SUMMA_TEST_ASSERT(lit > 10u);

    km_font_destroy(&eng.fonts, &eng.textures, fid);
    SUMMA_TEST_ASSERT(km_font_get(&eng.fonts, fid) == nullptr);
    km_engine_free(&eng);
}

static void test_audio_mixer_synth_panning_and_wav_roundtrip(void) {
    KmAudioMixer mx = {0};
    km_audio_init(&mx, KM_AUDIO_SAMPLE_RATE);

    /* Hard-left panned sine wave */
    KmVoiceId v_left = km_audio_play_tone(&mx, KM_WAVE_SINE, 440.0f, 0.25, 0.8f, -1.0f);
    SUMMA_TEST_ASSERT(v_left != 0);
    SUMMA_TEST_ASSERT_EQ(1u, km_audio_active_voice_count(&mx));

    float  mix[512 * 2] = {0};
    double l_energy = 0.0, r_energy = 0.0;
    km_audio_mix_f32(&mx, mix, 512);
    for (size_t i = 0; i < 512; ++i) {
        l_energy += (double)mix[i * 2 + 0] * (double)mix[i * 2 + 0];
        r_energy += (double)mix[i * 2 + 1] * (double)mix[i * 2 + 1];
        SUMMA_TEST_ASSERT(mix[i * 2 + 0] >= -1.0f && mix[i * 2 + 0] <= 1.0f);
        SUMMA_TEST_ASSERT(mix[i * 2 + 1] >= -1.0f && mix[i * 2 + 1] <= 1.0f);
    }
    SUMMA_TEST_ASSERT(l_energy > 1.0);
    SUMMA_TEST_ASSERT(r_energy < 1e-4);

    /* Master volume 0 yields silence */
    km_audio_set_master_volume(&mx, 0.0f);
    km_audio_mix_f32(&mx, mix, 256);
    for (size_t i = 0; i < 256 * 2; ++i) {
        SUMMA_TEST_ASSERT(fabsf(mix[i]) < 1e-6f);
    }
    km_audio_set_master_volume(&mx, 1.0f);
    km_audio_stop_all(&mx);
    SUMMA_TEST_ASSERT_EQ(0u, km_audio_active_voice_count(&mx));

    /* All synth waveforms stay bounded and active */
    const KmWaveKind waves[] = {KM_WAVE_SQUARE, KM_WAVE_TRIANGLE, KM_WAVE_SAW, KM_WAVE_NOISE};
    for (size_t w = 0; w < sizeof(waves) / sizeof(waves[0]); ++w) {
        KmVoiceId v = km_audio_play_tone(&mx, waves[w], 330.0f, 0.1, 0.4f, 1.0f);
        SUMMA_TEST_ASSERT(v != 0);
        km_audio_mix_f32(&mx, mix, 128);
        double r_sum = 0.0;
        for (size_t i = 0; i < 128; ++i) {
            r_sum += fabs((double)mix[i * 2 + 1]);
            SUMMA_TEST_ASSERT(mix[i * 2 + 1] >= -1.0f && mix[i * 2 + 1] <= 1.0f);
        }
        SUMMA_TEST_ASSERT(r_sum > 0.1);
        km_audio_stop_voice(&mx, v);
    }
    SUMMA_TEST_ASSERT_EQ(0u, km_audio_active_voice_count(&mx));

    /* PCM buffer + WAV write & read roundtrip */
    float pcm[256 * 2];
    for (size_t i = 0; i < 256; ++i) {
        float s        = 0.5f * sinf((float)i * 0.1f);
        pcm[i * 2 + 0] = s;
        pcm[i * 2 + 1] = -s;
    }
    const char* wav_path = "komodo_media_test.wav";
    SUMMA_TEST_ASSERT(km_audio_write_wav_file(wav_path, pcm, 256, KM_AUDIO_SAMPLE_RATE));

    KmSoundId loaded = km_audio_load_wav_file(&mx, wav_path);
    remove(wav_path);
    SUMMA_TEST_ASSERT(loaded != 0);

    KmVoiceId vloop = km_audio_play_sound(&mx, loaded, 0.9f, 0.0f, 1.0f, true);
    SUMMA_TEST_ASSERT(vloop != 0);
    km_audio_mix_f32(&mx, mix, 512); /* wraps around 256-frame buffer cleanly */
    SUMMA_TEST_ASSERT_EQ(1u, km_audio_active_voice_count(&mx));
    km_audio_stop_voice(&mx, vloop);
    SUMMA_TEST_ASSERT_EQ(0u, km_audio_active_voice_count(&mx));

    km_audio_destroy_sound(&mx, loaded);
    km_audio_free(&mx);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_media", argc, argv);
    SUMMA_TEST_RUN(test_texture_atlas_sprite_and_png_roundtrip);
    SUMMA_TEST_RUN(test_ttf_font_atlas_measure_and_draw);
    SUMMA_TEST_RUN(test_audio_mixer_synth_panning_and_wav_roundtrip);
    return summa_test_end();
}
