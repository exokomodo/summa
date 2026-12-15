#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <komodo/km_raster.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <unistd.h>

static uint64_t run_seeded_script(uint64_t seed) {
    static const char* SRC = "(define px 40.0)\n"
                             "(define py 40.0)\n"
                             "(define (km-init) (km/set-state! \"mode\" \"seeded\"))\n"
                             "(define (km-update dt)\n"
                             "  (set! px (+ px (km/rand-range -3.0 3.0)))\n"
                             "  (set! py (+ py (km/rand-range -3.0 3.0)))\n"
                             "  (km/set-state! \"px\" px))\n"
                             "(define (km-draw)\n"
                             "  (km/clear 12 16 24 255)\n"
                             "  (km/circle px py 10.0 92 184 255 255)\n"
                             "  (km/text \"KM\" 4.0 4.0 1.0 255 255 255 255))\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 96, 96, seed));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, SRC, err, sizeof(err)));
    for (int i = 0; i < 8; ++i) {
        SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, i == 7, err, sizeof(err)));
    }
    uint64_t csum = km_fb_checksum(&eng.fb);
    km_cartridge_destroy(cart);
    km_engine_free(&eng);
    return csum;
}

static void test_deterministic_seeded_replay(void) {
    uint64_t a = run_seeded_script(1337);
    uint64_t b = run_seeded_script(1337);
    uint64_t c = run_seeded_script(42);
    SUMMA_TEST_ASSERT_EQ(a, b);
    SUMMA_TEST_ASSERT(a != c);
}

static void test_paint_cartridge_and_shader_ffi(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 480, 320, 42));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_file(cart, "komodo/cartridges/paint/main.scm", err, sizeof(err)));

    /* Paint one dab on the canvas and step */
    km_engine_inject_mouse(&eng, 320.0f, 160.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));

    const SummaDron* strokes = km_engine_get_state(&eng, "strokes");
    SUMMA_TEST_ASSERT(strokes != nullptr);
    SUMMA_TEST_ASSERT(strokes->as.integer > 36);

    const SummaDron* spv_w = km_engine_get_state(&eng, "shader-words");
    SUMMA_TEST_ASSERT(spv_w != nullptr);
    SUMMA_TEST_ASSERT(spv_w->as.integer > 20);

    /* Validate km/set-shader! compiles both SPIR-V and MSL */
    char out[4096] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart,
        "(km/set-shader! "
        "\"(shader :vertex (uniforms (0 :mat4 mvp)) (inputs (0 :vec2 pos) (1 :vec4 color)) (outputs (0 :vec4 "
        "v-color)) "
        "(body (set! gl-position (* mvp (vec4 pos 0.0 1.0))) (set! v-color color)))\" "
        "\"(shader :fragment (inputs (0 :vec4 v-color)) (outputs (0 :vec4 frag-color)) (body (set! frag-color "
        "v-color)))\")",
        out,
        sizeof(out),
        err,
        sizeof(err)));
    SUMMA_TEST_ASSERT(strcmp(out, "#t") == 0);
    SUMMA_TEST_ASSERT(km_cartridge_has_custom_shader(cart, nullptr, nullptr));

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_mcp_jsonrpc_roundtrip(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 160, 120, 7));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    KmMcpServer srv = {0};
    km_mcp_init(&srv, &eng, cart);

    char out[16384] = {0};
    SUMMA_TEST_ASSERT(km_mcp_handle_line(
        &srv, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "\"name\":\"komodo\"") != nullptr);

    SUMMA_TEST_ASSERT(
        !km_mcp_handle_line(&srv, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", out, sizeof(out)));
    SUMMA_TEST_ASSERT(srv.initialized);

    SUMMA_TEST_ASSERT(
        km_mcp_handle_line(&srv, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "komodo_load_cartridge") != nullptr);
    SUMMA_TEST_ASSERT(strstr(out, "komodo_capture_png") != nullptr);

    SUMMA_TEST_ASSERT(km_mcp_handle_line(
        &srv,
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"komodo_load_cartridge\","
        "\"arguments\":{\"seed\":11,\"source\":\"(define score 10) (define (km-update dt) (set! score (+ score 1)) "
        "(km/set-state! \\\"score\\\" score)) (define (km-draw) (km/clear 8 10 16 255) (km/circle 40.0 40.0 8.0 255 0 "
        "0 255))\"}}}",
        out,
        sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "cartridge loaded") != nullptr);

    SUMMA_TEST_ASSERT(km_mcp_handle_line(
        &srv,
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"komodo_step\","
        "\"arguments\":{\"frames\":3}}}",
        out,
        sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "frame=3") != nullptr);

    SUMMA_TEST_ASSERT(km_mcp_handle_line(
        &srv,
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"komodo_eval\","
        "\"arguments\":{\"expr\":\"(+ score 29)\"}}}",
        out,
        sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "42") != nullptr);

    SUMMA_TEST_ASSERT(km_mcp_handle_line(
        &srv,
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"komodo_inspect\"}}",
        out,
        sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, ":score 13") != nullptr);

    const char* png_path = "komodo_mcp_test.png";
    char        req[1024];
    snprintf(req,
             sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"komodo_capture_png\","
             "\"arguments\":{\"path\":\"%s\"}}}",
             png_path);
    SUMMA_TEST_ASSERT(km_mcp_handle_line(&srv, req, out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "captured 160x120 PNG") != nullptr);
    FILE* check_png = fopen(png_path, "rb");
    SUMMA_TEST_ASSERT(check_png != nullptr);
    if (check_png)
        fclose(check_png);
    remove(png_path);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_paint_continuous_brush_and_line_tool(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 480, 320, 99));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    char out[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_file(cart, "komodo/cartridges/paint/main.scm", err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(begin (set! strokes '()) (set! mirror-mode #f) (set! show-grid #f))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));

    /* Continuous brush stroke across (240,160) -> (360,160): midpoint (300,160) must be painted! */
    km_engine_inject_mouse(&eng, 240.0f, 160.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));
    km_engine_inject_mouse(&eng, 360.0f, 160.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));
    KmColor brush_mid = km_fb_get_pixel(&eng.fb, 300, 160);
    SUMMA_TEST_ASSERT(brush_mid.r > 200);
    km_engine_inject_mouse(&eng, 360.0f, 160.0f, KM_MOUSE_LEFT, false);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));

    /* Switch to Line tool + green color, click-drag (240,100) -> (380,220), release -> midpoint painted! */
    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart,
        "(begin (set! strokes '()) (set! tool 'line) (set! brush-r 6) (set! brush-g 214) (set! brush-b 160))",
        out,
        sizeof(out),
        err,
        sizeof(err)));
    km_engine_inject_mouse(&eng, 240.0f, 100.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));
    km_engine_inject_mouse(&eng, 380.0f, 220.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));
    km_engine_inject_mouse(&eng, 380.0f, 220.0f, KM_MOUSE_LEFT, false);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));

    const SummaDron* line_strokes = km_engine_get_state(&eng, "strokes");
    SUMMA_TEST_ASSERT(line_strokes != nullptr);
    SUMMA_TEST_ASSERT_EQ(1, line_strokes->as.integer);
    KmColor line_mid = km_fb_get_pixel(&eng.fb, 310, 160);
    SUMMA_TEST_ASSERT(line_mid.g > 150);
    SUMMA_TEST_ASSERT(line_mid.r < 60);

    /* Rect tool commits top edge at (300,80) */
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(begin (set! strokes '()) (set! tool 'rect))", out, sizeof(out), err, sizeof(err)));
    km_engine_inject_mouse(&eng, 240.0f, 80.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));
    km_engine_inject_mouse(&eng, 360.0f, 200.0f, KM_MOUSE_LEFT, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));
    km_engine_inject_mouse(&eng, 360.0f, 200.0f, KM_MOUSE_LEFT, false);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));
    KmColor rect_edge = km_fb_get_pixel(&eng.fb, 300, 80);
    SUMMA_TEST_ASSERT(rect_edge.g > 150);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_scheme_media_ffi(void) {
    static const char* SRC = "(define tex 0)\n"
                             "(define font 0)\n"
                             "(define voice 0)\n"
                             "(define (km-init)\n"
                             "  (set! tex (km/create-texture 8 8 'nearest))\n"
                             "  (km/texture-set-pixel! tex 2 2 10 250 120 255)\n"
                             "  (set! font (km/load-font \"komodo/tests/data/test_mono.ttf\" 18.0))\n"
                             "  (set! voice (km/play-tone 'sine 440.0 0.25 0.5 0.0))\n"
                             "  (km/set-state! \"tex-w\" (km/texture-width tex))\n"
                             "  (km/set-state! \"tex-h\" (km/texture-height tex))\n"
                             "  (km/set-state! \"font-id\" font)\n"
                             "  (km/set-state! \"voice-id\" voice)\n"
                             "  (km/set-state! \"voices\" (km/audio-voices)))\n"
                             "(define (km-draw)\n"
                             "  (km/clear 10 12 18 255)\n"
                             "  (km/sprite tex 2.0 2.0 1.0 1.0 20.0 20.0 40.0 40.0 0.0 #f #f)\n"
                             "  (km/text-font font \"HI\" 20.0 80.0 255 255 255 255))\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 200, 140, 5));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, SRC, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));

    SUMMA_TEST_ASSERT_EQ(8, km_engine_get_state(&eng, "tex-w")->as.integer);
    SUMMA_TEST_ASSERT_EQ(8, km_engine_get_state(&eng, "tex-h")->as.integer);
    SUMMA_TEST_ASSERT(km_engine_get_state(&eng, "font-id")->as.integer > 0);
    SUMMA_TEST_ASSERT(km_engine_get_state(&eng, "voice-id")->as.integer > 0);
    SUMMA_TEST_ASSERT(km_engine_get_state(&eng, "voices")->as.integer >= 1);

    KmColor sp = km_fb_get_pixel(&eng.fb, 40, 40);
    SUMMA_TEST_ASSERT(sp.g > 200);
    SUMMA_TEST_ASSERT(sp.r < 30);

    char out[128] = {0};
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(km/measure-text-font font \"ABC\")", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(out[0] == '(');

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static bool test_native_add_mul(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT) {
        snprintf(err_buf, err_cap, "expected two ints");
        return false;
    }
    *out = km_host_int(argv[0].as.integer + argv[1].as.integer * 10);
    return true;
}

static bool test_native_make_list(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    (void)userdata;
    *out = km_host_list_new(3);
    km_host_list_push(out, km_host_string_dup("alpha"));
    km_host_list_push(out, km_host_bool(true));
    km_host_list_push(out, km_host_int(42));
    return true;
}

static bool test_alloc_host_call(
    const char* cmd, const char* arg, char** out_owned, char* err_buf, size_t err_cap, void* userdata) {
    (void)arg;
    (void)err_buf;
    (void)err_cap;
    (void)userdata;
    if (strcmp(cmd, "big") == 0) {
        size_t n = 9000u;
        char*  s = malloc(n + 1u);
        if (!s)
            return false;
        memset(s, 'z', n);
        s[n]       = '\0';
        *out_owned = s;
        return true;
    }
    return false;
}

static void test_typed_host_natives_and_large_host_call(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 160, 120, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    SUMMA_TEST_ASSERT(km_cartridge_define_native(cart, "test/add-mul", test_native_add_mul, nullptr));
    SUMMA_TEST_ASSERT(km_cartridge_define_native(cart, "test/make-list", test_native_make_list, nullptr));
    km_cartridge_set_host_dispatch_alloc(cart, test_alloc_host_call, nullptr);

    char out[256] = {0};
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(test/add-mul 2 4)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strcmp(out, "42") == 0);

    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart,
        "(list (length (test/make-list)) (list-ref (test/make-list) 2) (list-ref (test/make-list) 1))",
        out,
        sizeof(out),
        err,
        sizeof(err)));
    SUMMA_TEST_ASSERT(strcmp(out, "(3 42 #t)") == 0);

    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(string-length (km/host-call \"big\"))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strcmp(out, "9000") == 0);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static bool test_lib_host_add(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    int64_t bias = userdata ? *(const int64_t*)userdata : 0;
    if (argc != 2 || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT) {
        snprintf(err_buf, err_cap, "host-add expects two ints");
        return false;
    }
    *out = km_host_int(argv[0].as.integer + argv[1].as.integer + bias);
    return true;
}

static void test_canvas_input_and_clip_draw_bindings(void) {
    static const char* SRC = "(define cap-dx 0.0)\n"
                             "(define cap-dy 0.0)\n"
                             "(define cap-scroll 0.0)\n"
                             "(define cap-mods 0)\n"
                             "(define cap-mrel #f)\n"
                             "(define cap-krel #f)\n"
                             "(define (km-update dt)\n"
                             "  (set! cap-dx (km/mouse-dx))\n"
                             "  (set! cap-dy (km/mouse-dy))\n"
                             "  (set! cap-scroll (km/scroll-y))\n"
                             "  (set! cap-mods (km/mods))\n"
                             "  (set! cap-mrel (km/mouse-released? 0))\n"
                             "  (set! cap-krel (km/key-released? 65)))\n"
                             "(define (km-draw)\n"
                             "  (km/clear 10 10 10 255)\n"
                             "  (km/push-clip 20.0 20.0 40.0 40.0)\n"
                             "  (km/rect 0.0 0.0 120.0 120.0 200 40 40 255)\n"
                             "  (km/pop-clip)\n"
                             "  (km/circle-lines 90.0 90.0 16.0 2.0 40 220 80 255))\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 128, 128, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    char out[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, SRC, err, sizeof(err)));

    /* Frame 1: press mouse & key at (10, 20) */
    km_engine_inject_mouse(&eng, 10.0f, 20.0f, KM_MOUSE_LEFT, true);
    km_engine_inject_key(&eng, 65, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));

    /* Frame 2: move to (25, 35), release mouse & key, set scroll & mods before step */
    km_engine_inject_mouse(&eng, 25.0f, 35.0f, KM_MOUSE_LEFT, false);
    km_engine_inject_key(&eng, 65, false);
    eng.input.scroll_y = 2.5f;
    eng.input.mods     = KM_MOD_SHIFT | KM_MOD_CTRL;
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));

    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart, "(list cap-dx cap-dy cap-scroll cap-mods cap-mrel cap-krel)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("(15.0 15.0 2.5 3 #t #t)", out);

    KmColor inside_clip  = km_fb_get_pixel(&eng.fb, 30, 30);
    KmColor outside_clip = km_fb_get_pixel(&eng.fb, 10, 10);
    KmColor ring_center  = km_fb_get_pixel(&eng.fb, 90, 90);
    KmColor ring_edge    = km_fb_get_pixel(&eng.fb, 106, 90);
    SUMMA_TEST_ASSERT(inside_clip.r > 180);
    SUMMA_TEST_ASSERT(outside_clip.r < 30);
    SUMMA_TEST_ASSERT(ring_center.g < 40);
    SUMMA_TEST_ASSERT(ring_edge.g > 180);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_library_paths_and_host_libraries(void) {
    char tmp_root[128] = {0};
    snprintf(tmp_root, sizeof(tmp_root), "/tmp/komodo_lib_test_%ld", (long)getpid());
    char sub_dir[256]  = {0};
    char sld_path[320] = {0};
    snprintf(sub_dir, sizeof(sub_dir), "%s/test", tmp_root);
    snprintf(sld_path, sizeof(sld_path), "%s/sldlib.sld", sub_dir);
    remove(sld_path);
    rmdir(sub_dir);
    rmdir(tmp_root);
    SUMMA_TEST_ASSERT(mkdir(tmp_root, 0755) == 0);
    SUMMA_TEST_ASSERT(mkdir(sub_dir, 0755) == 0);

    FILE* f = fopen(sld_path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        fputs("(define-library (test sldlib)\n"
              "  (export sld-mul)\n"
              "  (import (scheme base))\n"
              "  (begin\n"
              "    (define (sld-mul a b) (* a b))))\n",
              f);
        fclose(f);
    }

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 64, 64, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    SUMMA_TEST_ASSERT(km_cartridge_add_library_path(cart, tmp_root));

    int64_t                 bias      = 2;
    const char*             parts[2]  = {"test", "hostlib"};
    const KmHostNativeEntry entries[] = {
        {"host-add", test_lib_host_add, &bias},
    };
    SUMMA_TEST_ASSERT(km_cartridge_register_library(cart, parts, 2u, entries, 1u));

    char out[256] = {0};
    char err[256] = {0};
    SUMMA_TEST_ASSERT(
        km_cartridge_load_cstr(cart, "(import (scheme base) (test sldlib) (test hostlib))", err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(list (sld-mul 6 7) (host-add 10 30))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strcmp(out, "(42 42)") == 0);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);

    remove(sld_path);
    rmdir(sub_dir);
    rmdir(tmp_root);
}

static void test_triangle_scheme_binding_and_clip(void) {
    static const char* SRC = "(define (km-draw)\n"
                             "  (km/clear 10 15 20 255)\n"
                             "  (km/triangle 10.0 10.0 50.0 10.0 10.0 50.0 220 60 80)\n"
                             "  (km/push-clip 70.0 70.0 24.0 24.0)\n"
                             "  (km/triangle 60.0 60.0 120.0 60.0 60.0 120.0 50 180 240 255)\n"
                             "  (km/pop-clip))\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 128, 128, 3));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    char out[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, SRC, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));

    KmColor tri_in = km_fb_get_pixel(&eng.fb, 18, 18);
    SUMMA_TEST_ASSERT_EQ(220u, tri_in.r);
    SUMMA_TEST_ASSERT_EQ(60u, tri_in.g);
    SUMMA_TEST_ASSERT_EQ(80u, tri_in.b);

    KmColor tri_out = km_fb_get_pixel(&eng.fb, 45, 45);
    SUMMA_TEST_ASSERT_EQ(10u, tri_out.r);
    SUMMA_TEST_ASSERT_EQ(15u, tri_out.g);

    KmColor clip_in = km_fb_get_pixel(&eng.fb, 76, 76);
    SUMMA_TEST_ASSERT_EQ(50u, clip_in.r);
    SUMMA_TEST_ASSERT_EQ(180u, clip_in.g);
    SUMMA_TEST_ASSERT_EQ(240u, clip_in.b);

    KmColor clip_out = km_fb_get_pixel(&eng.fb, 65, 65);
    SUMMA_TEST_ASSERT_EQ(10u, clip_out.r);
    SUMMA_TEST_ASSERT_EQ(15u, clip_out.g);

    SUMMA_TEST_ASSERT(!km_cartridge_eval(cart, "(km/triangle 0 0 1 1)", out, sizeof(out), err, sizeof(err)));

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_scheme", argc, argv);
    SUMMA_TEST_RUN(test_deterministic_seeded_replay);
    SUMMA_TEST_RUN(test_paint_cartridge_and_shader_ffi);
    SUMMA_TEST_RUN(test_paint_continuous_brush_and_line_tool);
    SUMMA_TEST_RUN(test_scheme_media_ffi);
    SUMMA_TEST_RUN(test_mcp_jsonrpc_roundtrip);
    SUMMA_TEST_RUN(test_typed_host_natives_and_large_host_call);
    SUMMA_TEST_RUN(test_canvas_input_and_clip_draw_bindings);
    SUMMA_TEST_RUN(test_library_paths_and_host_libraries);
    SUMMA_TEST_RUN(test_triangle_scheme_binding_and_clip);
    return summa_test_end();
}
