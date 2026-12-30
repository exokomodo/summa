#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_bundle.h>
#include <komodo/km_draw.h>
#include <unistd.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <komodo/km_types.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
#include <summa/spirv/spirv.h>
#include <summa/test/test.h>

static void test_rng_determinism(void) {
    KmRng a = km_rng_seed(42);
    KmRng b = km_rng_seed(42);
    KmRng c = km_rng_seed(99);
    for (int i = 0; i < 16; ++i) {
        SUMMA_TEST_ASSERT_EQ(km_rng_u32(&a), km_rng_u32(&b));
    }
    SUMMA_TEST_ASSERT(km_rng_u32(&a) != km_rng_u32(&c));
}

static void test_draw_raster_clip_and_text(void) {
    KmFramebuffer fb = {0};
    SUMMA_TEST_ASSERT(km_fb_init(&fb, 64, 64));

    KmDrawList dl = {0};
    km_draw_init(&dl);
    km_clear(&dl, km_color_rgb(10, 20, 30));
    km_draw_push_clip(&dl, (KmRect){10.0f, 10.0f, 20.0f, 20.0f});
    km_draw_rect(&dl, (KmRect){0.0f, 0.0f, 64.0f, 64.0f}, km_color_rgb(200, 50, 60));
    km_draw_pop_clip(&dl);
    km_draw_circle(&dl, 48.0f, 48.0f, 6.0f, km_color_rgb(40, 220, 120));
    km_draw_line(&dl, 2.0f, 58.0f, 20.0f, 58.0f, 2.0f, km_color_rgb(255, 255, 0));
    km_draw_text(&dl, "A", 4.0f, 4.0f, 1.0f, km_color_rgb(255, 255, 255));

    km_raster_draw_list(&fb, &dl);

    KmColor out_clip = km_fb_get_pixel(&fb, 5, 5);
    SUMMA_TEST_ASSERT_EQ(10u, out_clip.r);
    KmColor in_clip = km_fb_get_pixel(&fb, 15, 15);
    SUMMA_TEST_ASSERT_EQ(200u, in_clip.r);
    KmColor circ = km_fb_get_pixel(&fb, 48, 48);
    SUMMA_TEST_ASSERT_EQ(220u, circ.g);

    km_draw_free(&dl);
    km_fb_free(&fb);
}

static void test_png_encode_structure(void) {
    KmFramebuffer fb = {0};
    SUMMA_TEST_ASSERT(km_fb_init(&fb, 12, 8));
    KmDrawList dl = {0};
    km_draw_init(&dl);
    km_clear(&dl, km_color_rgb(12, 34, 56));
    km_draw_rect(&dl, (KmRect){2.0f, 2.0f, 4.0f, 4.0f}, km_color_rgb(250, 100, 10));
    km_raster_draw_list(&fb, &dl);

    uint8_t* png = nullptr;
    size_t   len = 0;
    SUMMA_TEST_ASSERT(km_png_encode(fb.width, fb.height, fb.pixels, &png, &len));
    SUMMA_TEST_ASSERT(len > 50u);
    static const uint8_t SIG[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    SUMMA_TEST_ASSERT(memcmp(png, SIG, 8u) == 0);
    SUMMA_TEST_ASSERT(memcmp(png + 12u, "IHDR", 4u) == 0);
    SUMMA_TEST_ASSERT_EQ(12u, png[19]);
    SUMMA_TEST_ASSERT_EQ(8u, png[23]);
    SUMMA_TEST_ASSERT_EQ(6u, png[25]); /* RGBA */
    SUMMA_TEST_ASSERT(memcmp(png + len - 8u, "IEND", 4u) == 0);

    free(png);
    km_draw_free(&dl);
    km_fb_free(&fb);

    /* Larger 64x64 solid + rect framebuffer compresses well with zlib IDAT */
    KmFramebuffer fb2 = {0};
    SUMMA_TEST_ASSERT(km_fb_init(&fb2, 64, 64));
    KmDrawList dl2 = {0};
    km_draw_init(&dl2);
    km_clear(&dl2, km_color_rgb(12, 34, 56));
    km_draw_rect(&dl2, (KmRect){8.0f, 8.0f, 24.0f, 24.0f}, km_color_rgb(250, 100, 10));
    km_raster_draw_list(&fb2, &dl2);
    uint8_t* png2 = nullptr;
    size_t   len2 = 0u;
    SUMMA_TEST_ASSERT(km_png_encode(fb2.width, fb2.height, fb2.pixels, &png2, &len2));
    SUMMA_TEST_ASSERT(len2 > 50u && len2 < 2048u);

    KmFramebuffer dec_fb = {0};
    SUMMA_TEST_ASSERT(km_png_decode(png2, len2, &dec_fb));
    SUMMA_TEST_ASSERT_EQ(fb2.width, dec_fb.width);
    SUMMA_TEST_ASSERT_EQ(fb2.height, dec_fb.height);
    SUMMA_TEST_ASSERT(memcmp(dec_fb.pixels, fb2.pixels, (size_t)fb2.width * (size_t)fb2.height * 4u) == 0);
    km_fb_free(&dec_fb);

    char tmp_path[128];
    snprintf(tmp_path, sizeof(tmp_path), "/tmp/summa_km_png_%ld.png", (long)getpid());
    SUMMA_TEST_ASSERT(km_png_write_file(&fb2, tmp_path));
    KmFramebuffer file_fb = {0};
    SUMMA_TEST_ASSERT(km_png_read_file(tmp_path, &file_fb));
    (void)unlink(tmp_path);
    SUMMA_TEST_ASSERT_EQ(fb2.width, file_fb.width);
    SUMMA_TEST_ASSERT_EQ(fb2.height, file_fb.height);
    SUMMA_TEST_ASSERT(memcmp(file_fb.pixels, fb2.pixels, (size_t)fb2.width * (size_t)fb2.height * 4u) == 0);
    km_fb_free(&file_fb);

    free(png2);
    km_draw_free(&dl2);
    km_fb_free(&fb2);
}

static void sim_update(KmEngine* eng, float dt, void* ud) {
    (void)dt;
    int* counter = ud;
    (*counter)++;
    km_engine_set_state(eng, "ticks", summa_dron_make_int(*counter));
}

static void sim_draw(KmEngine* eng, float dt, void* ud) {
    (void)dt;
    (void)ud;
    km_clear(&eng->draw, km_color_rgb(20, 24, 32));
    km_draw_rect(&eng->draw, (KmRect){10.0f, 10.0f, 20.0f, 20.0f}, km_color_rgb(92, 184, 255));
}

static void test_engine_step_and_dron_snapshot(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 64, 64, 777));
    int counter           = 0;
    eng.on_update         = sim_update;
    eng.on_draw           = sim_draw;
    eng.callback_userdata = &counter;

    SUMMA_TEST_ASSERT(km_engine_step(&eng, 0.25f, false));
    SUMMA_TEST_ASSERT(km_engine_step(&eng, 0.25f, true));
    SUMMA_TEST_ASSERT_EQ(2u, eng.frame);
    SUMMA_TEST_ASSERT_EQ(2, counter);

    size_t dlen = 0;
    char*  snap = km_engine_snapshot_dron(&eng, false, &dlen);
    SUMMA_TEST_ASSERT(snap != nullptr);
    SummaDronResult parsed = summa_dron_parse_cstr(snap);
    SUMMA_TEST_ASSERT(parsed.ok);
    const SummaDron* frame_val = summa_dron_map_get_keyword(&parsed.value, "frame");
    SUMMA_TEST_ASSERT(frame_val != nullptr);
    SUMMA_TEST_ASSERT_EQ(2, frame_val->as.integer);
    const SummaDron* state_val = summa_dron_map_get_keyword(&parsed.value, "state");
    SUMMA_TEST_ASSERT(state_val != nullptr);
    const SummaDron* ticks_val = summa_dron_map_get_keyword(state_val, "ticks");
    SUMMA_TEST_ASSERT(ticks_val != nullptr);
    SUMMA_TEST_ASSERT_EQ(2, ticks_val->as.integer);

    summa_dron_free(&parsed.value);
    free(snap);
    km_engine_free(&eng);
}

static void test_replay_dron_determinism(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 64, 64, 515));
    eng.on_update = sim_update;
    eng.on_draw   = sim_draw;

    KmReplayLog rec = {0};
    km_replay_init(&rec, eng.seed);
    int counter           = 0;
    eng.callback_userdata = &counter;

    for (int f = 0; f < 4; ++f) {
        if (f == 1)
            km_engine_inject_mouse(&eng, 20.0f, 30.0f, KM_MOUSE_LEFT, true);
        if (f == 2)
            km_engine_inject_key(&eng, 'a', true);
        km_replay_record_frame(&rec, &eng.input);
        SUMMA_TEST_ASSERT(km_engine_step(&eng, 1.0f / 60.0f, f == 3));
    }
    uint64_t    expected_sum = km_fb_checksum(&eng.fb);
    const char* path         = "komodo_replay_test.dron";
    SUMMA_TEST_ASSERT(km_replay_save_dron(&rec, path));
    km_replay_free(&rec);
    km_engine_free(&eng);

    KmReplayLog loaded = {0};
    SUMMA_TEST_ASSERT(km_replay_load_dron(&loaded, path));
    remove(path);
    SUMMA_TEST_ASSERT_EQ(4u, loaded.count);
    SUMMA_TEST_ASSERT_EQ(515u, loaded.seed);

    KmEngine eng2 = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng2, 64, 64, loaded.seed));
    eng2.on_update         = sim_update;
    eng2.on_draw           = sim_draw;
    int counter2           = 0;
    eng2.callback_userdata = &counter2;
    for (size_t f = 0; f < loaded.count; ++f) {
        km_replay_apply_frame(&loaded, f, &eng2);
        SUMMA_TEST_ASSERT(km_engine_step(&eng2, 1.0f / 60.0f, f + 1u == loaded.count));
    }
    SUMMA_TEST_ASSERT_EQ(expected_sum, km_fb_checksum(&eng2.fb));
    SUMMA_TEST_ASSERT(eng2.input.keys_down['a'] == false || loaded.frames[3].keys_down['a']);

    km_replay_free(&loaded);
    km_engine_free(&eng2);
}

static void test_draw_triangle_winding_alpha_and_clip(void) {
    KmFramebuffer fb = {0};
    SUMMA_TEST_ASSERT(km_fb_init(&fb, 64, 64));

    KmDrawList dl = {0};
    km_draw_init(&dl);
    km_clear(&dl, km_color_rgb(10, 20, 30));

    /* CW triangle in screen coords */
    km_draw_triangle(&dl, 4.0f, 4.0f, 24.0f, 4.0f, 4.0f, 24.0f, km_color_rgb(200, 40, 50));
    /* CCW triangle in screen coords */
    km_draw_triangle(&dl, 30.0f, 4.0f, 30.0f, 24.0f, 50.0f, 4.0f, km_color_rgb(40, 210, 80));
    /* Semi-transparent triangle blended over background */
    km_draw_triangle(&dl, 4.0f, 32.0f, 24.0f, 32.0f, 4.0f, 52.0f, km_color_rgba(255, 255, 255, 128));
    /* Clipped triangle */
    km_draw_push_clip(&dl, (KmRect){34.0f, 34.0f, 16.0f, 16.0f});
    km_draw_triangle(&dl, 28.0f, 28.0f, 60.0f, 28.0f, 28.0f, 60.0f, km_color_rgb(60, 140, 250));
    km_draw_pop_clip(&dl);
    /* Degenerate collinear triangle should be ignored cleanly */
    km_draw_triangle(&dl, 0.0f, 0.0f, 10.0f, 10.0f, 20.0f, 20.0f, km_color_rgb(255, 0, 255));

    km_raster_draw_list(&fb, &dl);

    KmColor cw_in = km_fb_get_pixel(&fb, 8, 8);
    SUMMA_TEST_ASSERT_EQ(200u, cw_in.r);
    SUMMA_TEST_ASSERT_EQ(40u, cw_in.g);
    KmColor cw_out = km_fb_get_pixel(&fb, 20, 20);
    SUMMA_TEST_ASSERT_EQ(10u, cw_out.r);

    KmColor ccw_in = km_fb_get_pixel(&fb, 34, 8);
    SUMMA_TEST_ASSERT_EQ(210u, ccw_in.g);
    KmColor ccw_out = km_fb_get_pixel(&fb, 46, 20);
    SUMMA_TEST_ASSERT_EQ(10u, ccw_out.r);

    KmColor blend_in = km_fb_get_pixel(&fb, 8, 36);
    SUMMA_TEST_ASSERT(blend_in.r > 120u && blend_in.r < 150u);
    SUMMA_TEST_ASSERT(blend_in.b > 130u && blend_in.b < 160u);

    KmColor clip_in  = km_fb_get_pixel(&fb, 36, 36);
    KmColor clip_out = km_fb_get_pixel(&fb, 30, 30);
    SUMMA_TEST_ASSERT_EQ(250u, clip_in.b);
    SUMMA_TEST_ASSERT_EQ(10u, clip_out.r);

    km_draw_free(&dl);
    km_fb_free(&fb);
}

static void test_hidpi_scissor_scaling(void) {
    KmIntRect sc = {0};

    /* 1x identity */
    SUMMA_TEST_ASSERT(km_scale_scissor_rect((KmRect){10.0f, 20.0f, 30.0f, 40.0f}, 1.0f, 1.0f, 800u, 600u, &sc));
    SUMMA_TEST_ASSERT_EQ(10, sc.x);
    SUMMA_TEST_ASSERT_EQ(20, sc.y);
    SUMMA_TEST_ASSERT_EQ(30, sc.w);
    SUMMA_TEST_ASSERT_EQ(40, sc.h);

    /* 2x Retina integer clip */
    SUMMA_TEST_ASSERT(km_scale_scissor_rect((KmRect){10.0f, 20.0f, 30.0f, 40.0f}, 2.0f, 2.0f, 1600u, 1200u, &sc));
    SUMMA_TEST_ASSERT_EQ(20, sc.x);
    SUMMA_TEST_ASSERT_EQ(40, sc.y);
    SUMMA_TEST_ASSERT_EQ(60, sc.w);
    SUMMA_TEST_ASSERT_EQ(80, sc.h);

    /* 2x Retina half-pixel logical clip */
    SUMMA_TEST_ASSERT(km_scale_scissor_rect((KmRect){10.5f, 20.25f, 30.5f, 40.5f}, 2.0f, 2.0f, 1600u, 1200u, &sc));
    SUMMA_TEST_ASSERT_EQ(21, sc.x);
    SUMMA_TEST_ASSERT_EQ(40, sc.y);
    SUMMA_TEST_ASSERT_EQ(61, sc.w);
    SUMMA_TEST_ASSERT_EQ(82, sc.h);

    /* 1.5x fractional scaling */
    SUMMA_TEST_ASSERT(km_scale_scissor_rect((KmRect){1.0f, 1.0f, 5.0f, 5.0f}, 1.5f, 1.5f, 1200u, 900u, &sc));
    SUMMA_TEST_ASSERT_EQ(1, sc.x);
    SUMMA_TEST_ASSERT_EQ(1, sc.y);
    SUMMA_TEST_ASSERT_EQ(8, sc.w);
    SUMMA_TEST_ASSERT_EQ(8, sc.h);

    /* Negative origin clamping */
    SUMMA_TEST_ASSERT(km_scale_scissor_rect((KmRect){-5.0f, -2.5f, 20.0f, 10.0f}, 2.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT_EQ(0, sc.x);
    SUMMA_TEST_ASSERT_EQ(0, sc.y);
    SUMMA_TEST_ASSERT_EQ(30, sc.w);
    SUMMA_TEST_ASSERT_EQ(15, sc.h);

    /* Past-bounds clamping */
    SUMMA_TEST_ASSERT(km_scale_scissor_rect((KmRect){90.0f, 80.0f, 50.0f, 50.0f}, 2.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT_EQ(180, sc.x);
    SUMMA_TEST_ASSERT_EQ(160, sc.y);
    SUMMA_TEST_ASSERT_EQ(20, sc.w);
    SUMMA_TEST_ASSERT_EQ(40, sc.h);

    /* Completely outside / degenerate / invalid inputs return false */
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){200.0f, 10.0f, 20.0f, 20.0f}, 2.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){-50.0f, 10.0f, 20.0f, 20.0f}, 2.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){10.0f, 10.0f, 0.0f, 10.0f}, 2.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){10.0f, 10.0f, 10.0f, 0.0f}, 2.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){10.0f, 10.0f, 10.0f, 10.0f}, 2.0f, 2.0f, 0u, 200u, &sc));
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){10.0f, 10.0f, 10.0f, 10.0f}, 0.0f, 2.0f, 200u, 200u, &sc));
    SUMMA_TEST_ASSERT(!km_scale_scissor_rect((KmRect){10.0f, 10.0f, 10.0f, 10.0f}, 2.0f, 2.0f, 200u, 200u, nullptr));
}

static void test_font_store_hidpi_pixel_scale_rebake(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 200, 100, 11));
    SUMMA_TEST_ASSERT(fabsf(eng.pixel_scale - 1.0f) < 1e-6f);
    SUMMA_TEST_ASSERT(fabsf(eng.fonts.pixel_scale - 1.0f) < 1e-6f);

    KmFontId fid = km_font_load_ttf_file(&eng.fonts, &eng.textures, "komodo/tests/data/test_mono.ttf", 16.0f);
    SUMMA_TEST_ASSERT(fid != 0u);
    const KmFont* f = km_font_get(&eng.fonts, fid);
    SUMMA_TEST_ASSERT(f != nullptr);
    SUMMA_TEST_ASSERT(fabsf(f->raster_scale - 1.0f) < 1e-6f);
    SUMMA_TEST_ASSERT(f->ttf_bytes != nullptr);
    SUMMA_TEST_ASSERT(f->ttf_len > 0u);

    const KmTexture* tex1 = km_texture_get(&eng.textures, f->atlas_tex);
    SUMMA_TEST_ASSERT(tex1 != nullptr);
    SUMMA_TEST_ASSERT_EQ(KM_FILTER_NEAREST, tex1->filter);

    KmVec2 m1   = km_font_measure_text(&eng.fonts, fid, "HELLO");
    float  asc1 = f->ascent;
    float  lh1  = f->line_height;
    float  gw1  = f->glyphs['H' - 32].x1 - f->glyphs['H' - 32].x0;
    float  gh1  = f->glyphs['H' - 32].y1 - f->glyphs['H' - 32].y0;
    SUMMA_TEST_ASSERT(gw1 > 0.0f && gh1 > 0.0f);

    SUMMA_TEST_ASSERT(km_font_store_set_pixel_scale(&eng.fonts, &eng.textures, 2.0f));
    SUMMA_TEST_ASSERT(fabsf(f->raster_scale - 2.0f) < 1e-6f);
    SUMMA_TEST_ASSERT(fabsf(eng.fonts.pixel_scale - 2.0f) < 1e-6f);

    KmVec2 m2 = km_font_measure_text(&eng.fonts, fid, "HELLO");
    SUMMA_TEST_ASSERT(fabsf(m2.x - m1.x) < 0.5f);
    SUMMA_TEST_ASSERT(fabsf(m2.y - m1.y) < 0.5f);
    SUMMA_TEST_ASSERT(fabsf(f->ascent - asc1) < 0.5f);
    SUMMA_TEST_ASSERT(fabsf(f->line_height - lh1) < 0.5f);

    const KmTexture* tex2 = km_texture_get(&eng.textures, f->atlas_tex);
    SUMMA_TEST_ASSERT(tex2 != nullptr);
    SUMMA_TEST_ASSERT_EQ(KM_FILTER_NEAREST, tex2->filter);

    float gw2 = f->glyphs['H' - 32].x1 - f->glyphs['H' - 32].x0;
    float gh2 = f->glyphs['H' - 32].y1 - f->glyphs['H' - 32].y0;
    SUMMA_TEST_ASSERT(gw2 >= gw1 * 1.75f && gw2 <= gw1 * 2.25f);
    SUMMA_TEST_ASSERT(gh2 >= gh1 * 1.75f && gh2 <= gh1 * 2.25f);

    KmTextureId tid2 = f->atlas_tex;
    SUMMA_TEST_ASSERT(km_font_store_set_pixel_scale(&eng.fonts, &eng.textures, 2.0f));
    SUMMA_TEST_ASSERT_EQ(tid2, f->atlas_tex);

    KmFontId fid2 = km_font_load_ttf_file(&eng.fonts, &eng.textures, "komodo/tests/data/test_mono.ttf", 20.0f);
    SUMMA_TEST_ASSERT(fid2 != 0u && fid2 != fid);
    const KmFont* f2 = km_font_get(&eng.fonts, fid2);
    SUMMA_TEST_ASSERT(f2 != nullptr);
    SUMMA_TEST_ASSERT(fabsf(f2->raster_scale - 2.0f) < 1e-6f);

    SUMMA_TEST_ASSERT(km_font_store_set_pixel_scale(&eng.fonts, &eng.textures, 1.0f));
    SUMMA_TEST_ASSERT(fabsf(f->raster_scale - 1.0f) < 1e-6f);
    SUMMA_TEST_ASSERT(fabsf(f2->raster_scale - 1.0f) < 1e-6f);

    km_font_destroy(&eng.fonts, &eng.textures, fid);
    SUMMA_TEST_ASSERT(km_font_get(&eng.fonts, fid) == nullptr);
    /* Leave fid2 live so km_engine_free -> km_font_store_free leak-free cleanup is exercised too. */
    km_engine_free(&eng);
}

static uint8_t* test_read_file_bytes(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    uint8_t* bytes = malloc((size_t)sz);
    if (!bytes) {
        fclose(f);
        return nullptr;
    }
    size_t n = fread(bytes, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(bytes);
        return nullptr;
    }
    *out_len = n;
    return bytes;
}

static void verify_mono_fit_for_bytes(const uint8_t* bytes, size_t len) {
    static const float SCALES[] = {1.0f, 2.0f};
    const float        dpr      = 2.0f;
    for (size_t i = 0; i < sizeof(SCALES) / sizeof(SCALES[0]); ++i) {
        float    scale      = SCALES[i];
        uint8_t* rgba       = nullptr;
        uint32_t aw         = 0u;
        uint32_t ah         = 0u;
        float    asc        = 0.0f;
        KmGlyph  glyphs[96] = {0};
        float    phys_h     = 10.25f * scale * dpr;
        SUMMA_TEST_ASSERT(km_ttf_bake_ascii_rgba(bytes, len, phys_h, &rgba, &aw, &ah, &asc, nullptr, nullptr, glyphs));
        float adv_m  = glyphs['M' - 32].xadvance / dpr;
        float cap_h0 = -(glyphs['H' - 32].yoff / dpr);
        float shrink = 1.0f;
        if (adv_m > 5.95f * scale) {
            float s_w = (5.85f * scale) / adv_m;
            if (s_w < shrink)
                shrink = s_w;
        }
        if (cap_h0 > 6.95f * scale) {
            float s_h = (6.65f * scale) / cap_h0;
            if (s_h < shrink)
                shrink = s_h;
        }
        if (shrink < 1.0f) {
            phys_h *= shrink;
            free(rgba);
            rgba = nullptr;
            SUMMA_TEST_ASSERT(
                km_ttf_bake_ascii_rgba(bytes, len, phys_h, &rgba, &aw, &ah, &asc, nullptr, nullptr, glyphs));
            adv_m = glyphs['M' - 32].xadvance / dpr;
        }
        float cap_h = -(glyphs['H' - 32].yoff / dpr);
        SUMMA_TEST_ASSERT(adv_m > 0.0f && adv_m <= 6.0f * scale);
        SUMMA_TEST_ASSERT(cap_h > 0.0f && cap_h <= 7.0f * scale);
        free(rgba);
    }
}

static void test_default_mono_ttf_cell_fit(void) {
    size_t   test_len   = 0u;
    uint8_t* test_bytes = test_read_file_bytes("komodo/tests/data/test_mono.ttf", &test_len);
    SUMMA_TEST_ASSERT(test_bytes != nullptr && test_len > 12u);
    verify_mono_fit_for_bytes(test_bytes, test_len);
    free(test_bytes);

    size_t   sys_len   = 0u;
    uint8_t* sys_bytes = test_read_file_bytes("/System/Library/Fonts/SFNSMono.ttf", &sys_len);
    if (sys_bytes) {
        verify_mono_fit_for_bytes(sys_bytes, sys_len);
        free(sys_bytes);
    }
}

static void test_instanced_draw_parity_and_clip_append(void) {
    /* Verify instanced vertex shader compiles cleanly to both SPIR-V and MSL */
    const char*      vsrc = km_draw_instanced_vert_shader_scm();
    SummaSpirvResult spv  = summa_spirv_compile(vsrc);
    SUMMA_TEST_ASSERT(spv.ok);
    SUMMA_TEST_ASSERT(summa_spirv_validate(spv.words, spv.word_count, nullptr));
    summa_spirv_free(&spv);
    SummaSpirvTextResult msl = summa_spirv_compile_msl(vsrc);
    SUMMA_TEST_ASSERT(msl.ok);
    SUMMA_TEST_ASSERT(msl.len > 0u);
    summa_spirv_text_free(&msl);

    /* Software rasterizer parity between standard rect/sprite and KM_CMD_INSTANCES */
    KmTextureStore ts = {0};
    km_texture_store_init(&ts);
    static const uint8_t PX[16] = {
        255,
        0,
        0,
        255,
        0,
        255,
        0,
        255,
        0,
        0,
        255,
        255,
        255,
        255,
        0,
        255,
    };
    KmTextureId tid = km_texture_create_rgba(&ts, 2u, 2u, PX, KM_FILTER_NEAREST);
    SUMMA_TEST_ASSERT(tid != 0u);

    KmFramebuffer fb1 = {0};
    KmFramebuffer fb2 = {0};
    SUMMA_TEST_ASSERT(km_fb_init(&fb1, 80, 64));
    SUMMA_TEST_ASSERT(km_fb_init(&fb2, 80, 64));

    KmDrawList dl1 = {0};
    KmDrawList dl2 = {0};
    km_draw_init(&dl1);
    km_draw_init(&dl2);

    KmRect         rects[2] = {{4.0f, 4.0f, 20.0f, 16.0f}, {28.0f, 6.0f, 14.0f, 20.0f}};
    KmColor        rcols[2] = {km_color_rgb(200, 60, 40), km_color_rgb(40, 180, 220)};
    KmDrawInstance sp[2]    = {
        {.dst      = {8.0f, 30.0f, 16.0f, 16.0f},
         .src      = {0, 0, 2, 2},
         .color    = km_color_rgb(255, 255, 255),
         .rotation = 0.0f,
         .flags    = 0u},
        {.dst      = {36.0f, 30.0f, 16.0f, 16.0f},
         .src      = {0, 0, 2, 2},
         .color    = km_color_rgb(120, 255, 200),
         .rotation = 0.35f,
         .flags    = KM_INSTANCE_FLIP_X},
    };

    km_clear(&dl1, km_color_rgb(12, 16, 20));
    km_draw_rect(&dl1, rects[0], rcols[0]);
    km_draw_rect(&dl1, rects[1], rcols[1]);
    km_draw_sprite(&dl1, tid, sp[0].src, sp[0].dst, sp[0].rotation, false, false, sp[0].color);
    km_draw_sprite(&dl1, tid, sp[1].src, sp[1].dst, sp[1].rotation, true, false, sp[1].color);

    km_clear(&dl2, km_color_rgb(12, 16, 20));
    km_draw_rects_instanced(&dl2, rects, rcols, 2u);
    km_draw_sprites_instanced(&dl2, tid, sp, 2u);

    km_raster_draw_list_ex(&fb1, &dl1, &ts, nullptr);
    km_raster_draw_list_ex(&fb2, &dl2, &ts, nullptr);
    SUMMA_TEST_ASSERT_EQ(km_fb_checksum(&fb1), km_fb_checksum(&fb2));

    /* Clip-sandboxed km_draw_list_append prevents clear & pop-clip from escaping parent clip */
    KmDrawList parent = {0};
    KmDrawList child  = {0};
    km_draw_init(&parent);
    km_draw_init(&child);
    km_clear(&parent, km_color_rgb(10, 10, 10));
    km_draw_push_clip(&parent, (KmRect){30.0f, 10.0f, 20.0f, 20.0f});
    km_clear(&child, km_color_rgb(240, 240, 240));
    km_draw_push_clip(&child, (KmRect){0.0f, 0.0f, 80.0f, 64.0f});
    km_draw_pop_clip(&child);
    km_draw_pop_clip(&child); /* Extra pop must not escape parent clip */
    km_draw_rect(&child, (KmRect){0.0f, 0.0f, 80.0f, 64.0f}, km_color_rgb(90, 210, 120));
    SUMMA_TEST_ASSERT(km_draw_list_append(&parent, &child));
    km_draw_pop_clip(&parent);

    KmFramebuffer fb3 = {0};
    SUMMA_TEST_ASSERT(km_fb_init(&fb3, 80, 64));
    km_raster_draw_list(&fb3, &parent);
    KmColor outside = km_fb_get_pixel(&fb3, 5, 5);
    KmColor inside  = km_fb_get_pixel(&fb3, 35, 15);
    SUMMA_TEST_ASSERT_EQ(10u, outside.r);
    SUMMA_TEST_ASSERT_EQ(90u, inside.r);
    SUMMA_TEST_ASSERT_EQ(210u, inside.g);

    km_fb_free(&fb3);
    km_draw_free(&child);
    km_draw_free(&parent);
    km_draw_free(&dl2);
    km_draw_free(&dl1);
    km_fb_free(&fb2);
    km_fb_free(&fb1);
    km_texture_store_free(&ts);
}

static void test_zip_bundle_store_roundtrip(void) {
    char zip_path[128], out_dir[128], extracted_file[256];
    snprintf(zip_path, sizeof(zip_path), "/tmp/km_zip_test_%d.zip", (int)getpid());
    snprintf(out_dir, sizeof(out_dir), "/tmp/km_zip_ext_%d", (int)getpid());
    snprintf(extracted_file, sizeof(extracted_file), "%s/sub/project.dron", out_dir);

    const char*   dron_payload   = "^StudioProject {:name \"ZipDemo\" :version 1}";
    const uint8_t bin_payload[5] = {0x89u, 'P', 'N', 'G', 0x0Du};

    char big_dron[4096];
    memset(big_dron, 0, sizeof(big_dron));
    for (size_t off = 0u; off + 64u < sizeof(big_dron);) {
        int n = snprintf(big_dron + off, sizeof(big_dron) - off, "^Entity {:id %zu :kind :enemy}\n", off % 4u);
        if (n <= 0) {
            break;
        }
        off += (size_t)n;
    }

    KmZipWriter w = {0};
    SUMMA_TEST_ASSERT(km_zip_writer_open(&w, zip_path));
    SUMMA_TEST_ASSERT(km_zip_writer_add_memory(&w, "sub/project.dron", dron_payload, strlen(dron_payload)));
    SUMMA_TEST_ASSERT(km_zip_writer_add_memory(&w, "assets/icon.bin", bin_payload, sizeof(bin_payload)));
    SUMMA_TEST_ASSERT(km_zip_writer_add_memory(&w, "assets/scene.dron", big_dron, strlen(big_dron)));
    SUMMA_TEST_ASSERT(km_zip_writer_close(&w));

    KmZipEntryInfo* entries = nullptr;
    size_t          count   = 0u;
    SUMMA_TEST_ASSERT(km_zip_list_entries(zip_path, &entries, &count));
    SUMMA_TEST_ASSERT_EQ(3u, count);
    SUMMA_TEST_ASSERT_EQ_STR("sub/project.dron", entries[0].name);
    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_METHOD_DEFLATE, entries[2].method);
    SUMMA_TEST_ASSERT(entries[2].compressed_size < entries[2].size / 2u);
    free(entries);

    uint8_t* read_dron = nullptr;
    size_t   read_sz   = 0u;
    SUMMA_TEST_ASSERT(km_zip_read_entry(zip_path, "sub/project.dron", &read_dron, &read_sz));
    SUMMA_TEST_ASSERT_EQ_STR(dron_payload, (const char*)read_dron);
    free(read_dron);

    uint8_t* read_scene = nullptr;
    size_t   scene_sz   = 0u;
    SUMMA_TEST_ASSERT(km_zip_read_entry(zip_path, "assets/scene.dron", &read_scene, &scene_sz));
    SUMMA_TEST_ASSERT_EQ_STR(big_dron, (const char*)read_scene);
    free(read_scene);

    SUMMA_TEST_ASSERT(km_zip_extract_to_dir(zip_path, out_dir));
    FILE* f = fopen(extracted_file, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        char   buf[128] = {0};
        size_t n        = fread(buf, 1u, sizeof(buf) - 1u, f);
        buf[n]          = '\0';
        fclose(f);
        SUMMA_TEST_ASSERT_EQ_STR(dron_payload, buf);
    }

    char sub_dir[256], assets_dir[256], icon_file[256], scene_file[256];
    snprintf(sub_dir, sizeof(sub_dir), "%s/sub", out_dir);
    snprintf(assets_dir, sizeof(assets_dir), "%s/assets", out_dir);
    snprintf(icon_file, sizeof(icon_file), "%s/assets/icon.bin", out_dir);
    snprintf(scene_file, sizeof(scene_file), "%s/assets/scene.dron", out_dir);
    remove(extracted_file);
    remove(icon_file);
    remove(scene_file);
    rmdir(sub_dir);
    rmdir(assets_dir);
    rmdir(out_dir);
    remove(zip_path);
}

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} TestByteBuf;

static void tbb_push(TestByteBuf* b, uint8_t v) {
    if (b->len == b->cap) {
        size_t   nc = b->cap ? b->cap * 2u : 128u;
        uint8_t* p  = realloc(b->data, nc);
        SUMMA_TEST_ASSERT(p != nullptr);
        b->data = p;
        b->cap  = nc;
    }
    b->data[b->len++] = v;
}
static void tbb_u16(TestByteBuf* b, uint16_t v) {
    tbb_push(b, (uint8_t)(v >> 8u));
    tbb_push(b, (uint8_t)v);
}
static void tbb_i16(TestByteBuf* b, int16_t v) {
    tbb_u16(b, (uint16_t)v);
}
static void tbb_u32(TestByteBuf* b, uint32_t v) {
    tbb_u16(b, (uint16_t)(v >> 16u));
    tbb_u16(b, (uint16_t)v);
}
static void tbb_zeros(TestByteBuf* b, size_t n) {
    for (size_t i = 0u; i < n; ++i)
        tbb_push(b, 0u);
}
static void tbb_append(TestByteBuf* b, const uint8_t* src, size_t n) {
    for (size_t i = 0u; i < n; ++i)
        tbb_push(b, src[i]);
}
static void tbb_cff_int(TestByteBuf* b, int32_t v) {
    if (v >= -107 && v <= 107) {
        tbb_push(b, (uint8_t)(v + 139));
    } else {
        tbb_push(b, 28u);
        tbb_i16(b, (int16_t)v);
    }
}
static void tbb_cff_index(TestByteBuf* out, const TestByteBuf* items, size_t count) {
    tbb_u16(out, (uint16_t)count);
    if (count == 0u)
        return;
    tbb_push(out, 4u);
    uint32_t off = 1u;
    tbb_u32(out, off);
    for (size_t i = 0u; i < count; ++i) {
        off += (uint32_t)items[i].len;
        tbb_u32(out, off);
    }
    for (size_t i = 0u; i < count; ++i)
        tbb_append(out, items[i].data, items[i].len);
}
static uint32_t tbb_tag(char a, char b, char c, char d) {
    return ((uint32_t)(uint8_t)a << 24u) | ((uint32_t)(uint8_t)b << 16u) | ((uint32_t)(uint8_t)c << 8u) |
           (uint32_t)(uint8_t)d;
}

static uint8_t* build_synth_nerd_otf(size_t* out_len) {
    /*
     * GID 0: empty
     * GID 1 (U+E0B0): filled rectangle covering full 600x1000 cell
     * GID 2 (U+F07B): solid center bar 150..450 x 150..850
     * GID 3 (U+F024B): hollow square 0..600 x 0..600 with hole 150..450 x 150..450
     */
    TestByteBuf cs[4] = {0};
    tbb_push(&cs[0], 14u);

    tbb_cff_int(&cs[1], 0);
    tbb_cff_int(&cs[1], -200);
    tbb_push(&cs[1], 21u);
    tbb_cff_int(&cs[1], 1000);
    tbb_cff_int(&cs[1], 600);
    tbb_cff_int(&cs[1], -1000);
    tbb_push(&cs[1], 7u);
    tbb_push(&cs[1], 14u);

    tbb_cff_int(&cs[2], 100);
    tbb_cff_int(&cs[2], 100);
    tbb_push(&cs[2], 21u);
    tbb_cff_int(&cs[2], 600);
    tbb_cff_int(&cs[2], 400);
    tbb_cff_int(&cs[2], -600);
    tbb_push(&cs[2], 7u);
    tbb_push(&cs[2], 14u);

    tbb_cff_int(&cs[3], 0);
    tbb_cff_int(&cs[3], 0);
    tbb_push(&cs[3], 21u);
    tbb_cff_int(&cs[3], 600);
    tbb_cff_int(&cs[3], 600);
    tbb_cff_int(&cs[3], -600);
    tbb_push(&cs[3], 7u);
    tbb_cff_int(&cs[3], -450);
    tbb_cff_int(&cs[3], 150);
    tbb_push(&cs[3], 21u);
    tbb_cff_int(&cs[3], 300);
    tbb_cff_int(&cs[3], 300);
    tbb_cff_int(&cs[3], -300);
    tbb_push(&cs[3], 6u);
    tbb_push(&cs[3], 14u);

    TestByteBuf cs_idx = {0}, name_idx = {0}, fname = {0}, str_idx = {0}, gsubr_idx = {0}, td = {0}, td_idx = {0};
    tbb_cff_index(&cs_idx, cs, 4u);
    tbb_append(&fname, (const uint8_t*)"MiniNF", 6u);
    tbb_cff_index(&name_idx, &fname, 1u);
    tbb_cff_index(&str_idx, nullptr, 0u);
    tbb_cff_index(&gsubr_idx, nullptr, 0u);
    uint32_t td_idx_len = 2u + 1u + 2u * 4u + 6u;
    uint32_t cs_off     = 4u + (uint32_t)name_idx.len + td_idx_len + (uint32_t)str_idx.len + (uint32_t)gsubr_idx.len;
    tbb_push(&td, 29u);
    tbb_u32(&td, cs_off);
    tbb_push(&td, 17u);
    tbb_cff_index(&td_idx, &td, 1u);

    TestByteBuf cff = {0};
    tbb_push(&cff, 1u);
    tbb_push(&cff, 0u);
    tbb_push(&cff, 4u);
    tbb_push(&cff, 4u);
    tbb_append(&cff, name_idx.data, name_idx.len);
    tbb_append(&cff, td_idx.data, td_idx.len);
    tbb_append(&cff, str_idx.data, str_idx.len);
    tbb_append(&cff, gsubr_idx.data, gsubr_idx.len);
    tbb_append(&cff, cs_idx.data, cs_idx.len);

    TestByteBuf head = {0}, hhea = {0}, maxp = {0}, hmtx = {0}, cmap = {0};
    tbb_u32(&head, 0x00010000u);
    tbb_u32(&head, 0x00010000u);
    tbb_zeros(&head, 4u);
    tbb_u32(&head, 0x5F0F3CF5u);
    tbb_u16(&head, 0u);
    tbb_u16(&head, 1000u);
    tbb_zeros(&head, 30u);
    tbb_i16(&head, 0);
    tbb_i16(&head, 0);

    tbb_u32(&hhea, 0x00010000u);
    tbb_i16(&hhea, 800);
    tbb_i16(&hhea, -200);
    tbb_i16(&hhea, 0);
    tbb_zeros(&hhea, 24u);
    tbb_u16(&hhea, 4u);

    tbb_u32(&maxp, 0x00005000u);
    tbb_u16(&maxp, 4u);

    for (int i = 0; i < 4; ++i) {
        tbb_u16(&hmtx, 600u);
        tbb_i16(&hmtx, 0);
    }

    tbb_u16(&cmap, 0u);
    tbb_u16(&cmap, 1u);
    tbb_u16(&cmap, 3u);
    tbb_u16(&cmap, 10u);
    tbb_u32(&cmap, 12u);
    tbb_u16(&cmap, 12u);
    tbb_u16(&cmap, 0u);
    tbb_u32(&cmap, 16u + 3u * 12u);
    tbb_u32(&cmap, 0u);
    tbb_u32(&cmap, 3u);
    tbb_u32(&cmap, 0xE0B0u);
    tbb_u32(&cmap, 0xE0B0u);
    tbb_u32(&cmap, 1u);
    tbb_u32(&cmap, 0xF07Bu);
    tbb_u32(&cmap, 0xF07Bu);
    tbb_u32(&cmap, 2u);
    tbb_u32(&cmap, 0xF024Bu);
    tbb_u32(&cmap, 0xF024Bu);
    tbb_u32(&cmap, 3u);

    struct {
        uint32_t    tag;
        TestByteBuf buf;
    } tabs[6] = {
        {tbb_tag('C', 'F', 'F', ' '), cff},
        {tbb_tag('c', 'm', 'a', 'p'), cmap},
        {tbb_tag('h', 'e', 'a', 'd'), head},
        {tbb_tag('h', 'h', 'e', 'a'), hhea},
        {tbb_tag('h', 'm', 't', 'x'), hmtx},
        {tbb_tag('m', 'a', 'x', 'p'), maxp},
    };
    TestByteBuf sfnt = {0};
    tbb_u32(&sfnt, tbb_tag('O', 'T', 'T', 'O'));
    tbb_u16(&sfnt, 6u);
    tbb_u16(&sfnt, 16u);
    tbb_u16(&sfnt, 0u);
    tbb_u16(&sfnt, 0u);
    size_t dir = sfnt.len;
    tbb_zeros(&sfnt, 6u * 16u);
    for (size_t i = 0u; i < 6u; ++i) {
        while ((sfnt.len & 3u) != 0u)
            tbb_push(&sfnt, 0u);
        uint32_t off = (uint32_t)sfnt.len;
        uint32_t len = (uint32_t)tabs[i].buf.len;
        tbb_append(&sfnt, tabs[i].buf.data, len);
        size_t   rec         = dir + i * 16u;
        uint32_t tag         = tabs[i].tag;
        sfnt.data[rec + 0u]  = (uint8_t)(tag >> 24u);
        sfnt.data[rec + 1u]  = (uint8_t)(tag >> 16u);
        sfnt.data[rec + 2u]  = (uint8_t)(tag >> 8u);
        sfnt.data[rec + 3u]  = (uint8_t)tag;
        sfnt.data[rec + 8u]  = (uint8_t)(off >> 24u);
        sfnt.data[rec + 9u]  = (uint8_t)(off >> 16u);
        sfnt.data[rec + 10u] = (uint8_t)(off >> 8u);
        sfnt.data[rec + 11u] = (uint8_t)off;
        sfnt.data[rec + 12u] = (uint8_t)(len >> 24u);
        sfnt.data[rec + 13u] = (uint8_t)(len >> 16u);
        sfnt.data[rec + 14u] = (uint8_t)(len >> 8u);
        sfnt.data[rec + 15u] = (uint8_t)len;
    }
    while ((sfnt.len & 3u) != 0u)
        tbb_push(&sfnt, 0u);
    for (size_t i = 0u; i < 6u; ++i)
        free(tabs[i].buf.data);
    for (size_t i = 0u; i < 4u; ++i)
        free(cs[i].data);
    free(cs_idx.data);
    free(name_idx.data);
    free(fname.data);
    free(str_idx.data);
    free(gsubr_idx.data);
    free(td.data);
    free(td_idx.data);
    *out_len = sfnt.len;
    return sfnt.data;
}

typedef KmEngine* CoreEngPtr;
static void       free_core_eng(CoreEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}
static CoreEngPtr make_core_eng(uint32_t w, uint32_t h) {
    CoreEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
typedef uint8_t* CoreBytesPtr;
#define SCOPED_CORE_ENG(var, w, h) SUMMA_TEST_SCOPED_VALUE(CoreEngPtr, var, make_core_eng((w), (h)), free_core_eng)
#define SCOPED_CORE_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(CoreBytesPtr, var, init, free)

static void test_font_dynamic_unicode_atlas_and_fallback_chain(void) {
    size_t otf_len = 0u;
    SCOPED_CORE_ENG(eng, 200u, 80u)
    SCOPED_CORE_BYTES(otf, build_synth_nerd_otf(&otf_len)) {
        KmFontId fid = km_font_load_ttf_file(&eng->fonts, &eng->textures, "komodo/tests/data/test_mono.ttf", 16.0f);
        SUMMA_TEST_ASSERT(fid != 0u);
        const KmFont* f = km_font_get(&eng->fonts, fid);
        SUMMA_TEST_ASSERT(f != nullptr);
        SUMMA_TEST_ASSERT(!km_font_has_glyph(f, 0xE0B0u));
        SUMMA_TEST_ASSERT(km_font_add_fallback_memory(&eng->fonts, fid, otf, otf_len));
        SUMMA_TEST_ASSERT(km_font_has_glyph(f, 0xE0B0u));
        SUMMA_TEST_ASSERT(km_font_has_glyph(f, 0xF07Bu));
        SUMMA_TEST_ASSERT(km_font_has_glyph(f, 0xF024Bu));
        SUMMA_TEST_ASSERT(!km_font_has_glyph(f, 0xE999u));

        /* Render 'A' + U+E0B0 + U+F07B + U+F024B and compare against '?' fallback */
        const char* icons = "A\xEE\x82\xB0\xEF\x81\xBB\xF3\xB0\x89\x8B";
        km_engine_begin_step(eng, 0.016f);
        km_clear(&eng->draw, km_color_rgb(0, 0, 0));
        km_draw_text_font(&eng->draw, fid, icons, 4.0f, 10.0f, km_color_rgb(255, 255, 255));
        km_engine_end_step(eng, true);

        float adv_m = f->glyphs['M' - 32].xadvance;
        bool  found = false;
        SUMMA_TEST_ASSERT(km_font_lookup_glyph(f, 0xE0B0u, &found) != nullptr && found);
        SUMMA_TEST_ASSERT(km_font_lookup_glyph(f, 0xF07Bu, &found) != nullptr && found);
        SUMMA_TEST_ASSERT(km_font_lookup_glyph(f, 0xF024Bu, &found) != nullptr && found);

        /* Ensure U+E0B0 cell has lit pixels distinct from empty black background */
        uint32_t lit_e0b0 = 0u;
        int      x0       = (int)(4.0f + f->glyphs['A' - 32].xadvance);
        for (int y = 10; y < 30; ++y) {
            for (int x = x0; x < x0 + (int)adv_m + 1; ++x) {
                if (km_fb_get_pixel(&eng->fb, (uint32_t)x, (uint32_t)y).r > 128u)
                    lit_e0b0++;
            }
        }
        SUMMA_TEST_ASSERT(lit_e0b0 > 20u);

        /* Verify HiDPI pixel scale rebake preserves fallback chain and re-caches Unicode glyphs */
        SUMMA_TEST_ASSERT(km_font_store_set_pixel_scale(&eng->fonts, &eng->textures, 2.0f));
        SUMMA_TEST_ASSERT_EQ(1u, f->fallback_count);
        SUMMA_TEST_ASSERT(km_font_has_glyph(f, 0xF024Bu));
        km_engine_begin_step(eng, 0.016f);
        km_clear(&eng->draw, km_color_rgb(0, 0, 0));
        km_draw_text_font(&eng->draw, fid, icons, 4.0f, 10.0f, km_color_rgb(255, 255, 255));
        km_engine_end_step(eng, true);
        SUMMA_TEST_ASSERT(km_font_lookup_glyph(f, 0xF024Bu, &found) != nullptr && found);

        /* Verify km_texture_resize_preserve_rgba keeps top-left pixel data intact */
        KmTextureId      tid      = f->atlas_tex;
        const KmTexture* t_before = km_texture_get(&eng->textures, tid);
        SUMMA_TEST_ASSERT(t_before != nullptr);
        uint32_t old_w = t_before->width;
        uint32_t old_h = t_before->height;
        uint8_t  sample_a =
            t_before
                ->pixels[(((size_t)f->glyphs['A' - 32].y0 + 2u) * old_w + (size_t)f->glyphs['A' - 32].x0 + 2u) * 4u +
                         3u];
        SUMMA_TEST_ASSERT(km_texture_resize_preserve_rgba(&eng->textures, tid, old_w * 2u, old_h * 2u));
        const KmTexture* t_after = km_texture_get(&eng->textures, tid);
        SUMMA_TEST_ASSERT_EQ(old_w * 2u, t_after->width);
        SUMMA_TEST_ASSERT_EQ(old_h * 2u, t_after->height);
        uint8_t sample_after = t_after->pixels[(((size_t)f->glyphs['A' - 32].y0 + 2u) * t_after->width +
                                                (size_t)f->glyphs['A' - 32].x0 + 2u) *
                                                   4u +
                                               3u];
        SUMMA_TEST_ASSERT_EQ(sample_a, sample_after);
    }
}

/* One of every 2D command, at coordinates a float holds exactly, so the pixels are the same on every platform. */
static void draw_2d_scene(KmDrawList* dl) {
    km_clear(dl, km_color_rgb(12, 16, 24));
    km_draw_rect(dl, (KmRect){4.0f, 4.0f, 20.0f, 12.0f}, km_color_rgb(200, 80, 40));
    km_draw_rect_lines(dl, (KmRect){28.0f, 4.0f, 20.0f, 12.0f}, 2.0f, km_color_rgba(80, 200, 40, 128));
    km_draw_push_clip(dl, (KmRect){0.0f, 16.0f, 40.0f, 40.0f});
    km_draw_circle(dl, 20.0f, 32.0f, 10.0f, km_color_rgba(40, 80, 200, 200));
    km_draw_circle_lines(dl, 40.0f, 32.0f, 8.0f, 2.0f, km_color_rgb(250, 250, 90));
    km_draw_pop_clip(dl);
    km_draw_line(dl, 4.0f, 60.0f, 60.0f, 60.0f, 2.0f, km_color_rgb(255, 255, 255));
    km_draw_triangle(dl, 44.0f, 20.0f, 60.0f, 20.0f, 52.0f, 52.0f, km_color_rgba(160, 40, 160, 180));
    km_draw_text(dl, "KM 2D", 4.0f, 48.0f, 1.0f, km_color_rgb(230, 230, 230));
}

static void test_2d_capture_is_unchanged(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 64, 64, 1));
    km_engine_begin_step(&eng, 1.0f / 60.0f);
    draw_2d_scene(&eng.draw);
    km_engine_end_step(&eng, true);
    /* Recorded before 3D meshes were added. */
    SUMMA_TEST_ASSERT_EQ(0x19c063813e83bbbfULL, km_fb_checksum(&eng.fb));
    km_engine_free(&eng);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_core", argc, argv);
    SUMMA_TEST_RUN(test_rng_determinism);
    SUMMA_TEST_RUN(test_draw_raster_clip_and_text);
    SUMMA_TEST_RUN(test_png_encode_structure);
    SUMMA_TEST_RUN(test_engine_step_and_dron_snapshot);
    SUMMA_TEST_RUN(test_replay_dron_determinism);
    SUMMA_TEST_RUN(test_draw_triangle_winding_alpha_and_clip);
    SUMMA_TEST_RUN(test_hidpi_scissor_scaling);
    SUMMA_TEST_RUN(test_font_store_hidpi_pixel_scale_rebake);
    SUMMA_TEST_RUN(test_default_mono_ttf_cell_fit);
    SUMMA_TEST_RUN(test_instanced_draw_parity_and_clip_append);
    SUMMA_TEST_RUN(test_zip_bundle_store_roundtrip);
    SUMMA_TEST_RUN(test_font_dynamic_unicode_atlas_and_fallback_chain);
    SUMMA_TEST_RUN(test_2d_capture_is_unchanged);
    return summa_test_end();
}
