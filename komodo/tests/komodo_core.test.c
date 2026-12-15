#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_draw.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <komodo/km_types.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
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

int main(int argc, char** argv) {
    summa_test_begin("komodo_core", argc, argv);
    SUMMA_TEST_RUN(test_rng_determinism);
    SUMMA_TEST_RUN(test_draw_raster_clip_and_text);
    SUMMA_TEST_RUN(test_png_encode_structure);
    SUMMA_TEST_RUN(test_engine_step_and_dron_snapshot);
    SUMMA_TEST_RUN(test_replay_dron_determinism);
    SUMMA_TEST_RUN(test_draw_triangle_winding_alpha_and_clip);
    return summa_test_end();
}
