#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_dron.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <komodo/km_raster.h>
#include <math.h>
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

    /* Validate Paint's paper studio UI theme and km/set-shader! SPIR-V + MSL */
    char out[4096] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(let ((t (km/ui-get-theme))) "
                                        "(and (equal? (cdr (assq 'accent t)) '(200 90 50 255)) "
                                        "(equal? (cdr (assq 'header-bg t)) '(224 214 195 255)) "
                                        "(equal? (cdr (assq 'panel-bg t)) '(244 240 232 248))))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);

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

static void test_scheme_ui_theming_and_ellipsis(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 240, 180, 11));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char out[4096] = {0};
    char err[256]  = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, "(define (km-draw) (km/clear 10 10 10 255))", err, sizeof(err)));

    /* List presets */
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-theme-presets)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("(\"midnight\" \"paper\" \"blueprint\" \"amber\" \"forest\" \"high-contrast\")", out);

    /* Preset selection (valid + invalid) */
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(km/ui-theme-preset! \"blueprint\")", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-theme-preset! \"nope\")", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#f", out);
    /* Still blueprint */
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(equal? (cdr (assq 'accent (km/ui-get-theme))) '(102 217 255 255))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);

    /* Partial/full alist: (key . val), (key val), string/symbol keys, preset applied BEFORE earlier overrides,
       and (r g b) / (r g b a) / #RRGGBB / #RRGGBBAA color parsing */
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(km/ui-set-theme! '((accent . \"#ff3366\") "
                                        "(\"header-text\" \"#11223380\") "
                                        "(panel-bg (12 34 56)) "
                                        "(slider-fill 90 100 110 120) "
                                        "(widget-border . (1 2 3)) "
                                        "(header-height 30.0) "
                                        "(border-width . 2.0) "
                                        "(widget-padding-x 8.0) "
                                        "(font-scale . 1.5) "
                                        "(padding 12.0) "
                                        "(spacing 4.0) "
                                        "(ellipsis . #t) "
                                        "(preset . \"paper\")))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);

    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(let ((t (km/ui-get-theme))) "
                                        "(and (= (length t) 23) "
                                        "(equal? (cdr (assq 'accent t)) '(255 51 102 255)) "
                                        "(equal? (cdr (assq 'header-text t)) '(17 34 51 128)) "
                                        "(equal? (cdr (assq 'panel-bg t)) '(12 34 56 255)) "
                                        "(equal? (cdr (assq 'slider-fill t)) '(90 100 110 120)) "
                                        "(equal? (cdr (assq 'widget-border t)) '(1 2 3 255)) "
                                        "(equal? (cdr (assq 'input-bg t)) '(252 250 245 255)) "
                                        "(= (cdr (assq 'header-height t)) 30.0) "
                                        "(= (cdr (assq 'widget-padding-x t)) 8.0) "
                                        "(eq? (cdr (assq 'ellipsis t)) #t)))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);

    /* Theme push/pop stack: 0-arg, preset name, and alist */
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-pop-theme!)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#f", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-push-theme!)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-push-theme! \"amber\")", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart, "(km/ui-push-theme! '((ellipsis #f) (accent \"#112233\")))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart, "(equal? (cdr (assq 'accent (km/ui-get-theme))) '(17 34 51 255))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    /* With ellipsis disabled, km/ui-fit-text hard-truncates without "..." */
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(km/ui-fit-text \"ABCDEFGHIJKL\" 60.0)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strstr(out, "...") == nullptr);

    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-pop-theme!)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(equal? (cdr (assq 'accent (km/ui-get-theme))) '(255 179 56 255))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-pop-theme!)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-pop-theme!)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(equal? (cdr (assq 'accent (km/ui-get-theme))) '(255 51 102 255))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "(km/ui-pop-theme!)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#f", out);

    /* Measure and fit text with ellipsis enabled */
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(let* ((m (km/ui-measure-text \"Hello\")) "
                                        "(fit (km/ui-fit-text \"VERY_LONG_SCHEME_LABEL\" 60.0)) "
                                        "(fm (km/ui-measure-text fit))) "
                                        "(and (> (car m) 0.0) (> (cadr m) 0.0) (<= (car fm) 60.0) "
                                        "(> (string-length fit) 3)))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart, "(km/ui-fit-text \"VERY_LONG_SCHEME_LABEL\" 60.0)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strstr(out, "...\"") != nullptr);

    /* Invalid inputs fail cleanly and leave current theme untouched */
    SUMMA_TEST_ASSERT(
        !km_cartridge_eval(cart, "(km/ui-set-theme! '((unknown-key . 1)))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        !km_cartridge_eval(cart, "(km/ui-set-theme! '((accent . \"#123\")))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        !km_cartridge_eval(cart, "(km/ui-set-theme! '((accent . (1 2))))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        !km_cartridge_eval(cart, "(km/ui-set-theme! '((ellipsis . 42)))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        !km_cartridge_eval(cart, "(km/ui-set-theme! '((preset . \"bad\")))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(!km_cartridge_eval(cart, "(km/ui-set-theme! 123)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        !km_cartridge_eval(cart, "(km/ui-push-theme! '((accent . \"#bad\")))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(km/ui-push-theme! \"bad-preset\")", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#f", out);
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(equal? (cdr (assq 'accent (km/ui-get-theme))) '(255 51 102 255))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_ui_ttf_font_id_measurement_and_ellipsis(void) {
    static const char* SRC = "(define fid 0)\n"
                             "(define sld-val 25.0)\n"
                             "(define (km-init)\n"
                             /* test_mono.ttf has 600/1000 em advance (6.3px at 10.5px height). */
                             "  (set! fid (km/load-font \"komodo/tests/data/test_mono.ttf\" 10.5))\n"
                             "  (km/ui-set-theme! (list (cons 'preset \"forest\") "
                             "(cons 'font-id fid) (cons 'widget-padding-x 6.0)))\n"
                             "  (km/set-state! \"font-id\" fid))\n"
                             "(define (km-draw)\n"
                             "  (km/clear 14 18 16 255)\n"
                             "  (when (km/ui-begin-panel \"TTF PANEL TITLE OVERFLOW\" 8.0 8.0 100.0 140.0)\n"
                             "    (km/ui-row 24.0 1)\n"
                             "    (km/ui-button \"b\" \"VERY_LONG_TTF_BUTTON\")\n"
                             "    (set! sld-val (km/ui-slider \"s\" \"LONG_TTF_SLIDER\" sld-val 0.0 100.0))\n"
                             "    (km/ui-end-panel)))\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 200, 180, 13));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    char out[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, SRC, err, sizeof(err)));
    const SummaDron* fid_d = km_engine_get_state(&eng, "font-id");
    SUMMA_TEST_ASSERT(fid_d != nullptr && fid_d->as.integer > 0);
    KmFontId fid = (KmFontId)fid_d->as.integer;

    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(let ((a (km/ui-measure-text \"HELLO\")) "
                                        "(b (km/measure-text-font fid \"HELLO\"))) "
                                        "(and (< (abs (- (car a) (car b))) 0.01) "
                                        "(< (abs (- (cadr a) (cadr b))) 0.01)))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);

    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(let* ((fit (km/ui-fit-text \"ABCDEFGHIJKLMNOP\" 64.0)) "
                                        "(m (km/ui-measure-text fit))) "
                                        "(<= (car m) 64.0))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(km/ui-fit-text \"ABCDEFGHIJKLMNOP\" 64.0)", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strstr(out, "...\"") != nullptr);

    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_fb_checksum(&eng.fb) != 0ULL);

    const KmDrawCmd* texts[4] = {nullptr};
    size_t           tcnt     = 0u;
    for (size_t i = 0u; i < eng.draw.count && tcnt < 4u; ++i) {
        if (eng.draw.cmds[i].kind == KM_CMD_TEXT) {
            texts[tcnt++] = &eng.draw.cmds[i];
        }
    }
    SUMMA_TEST_ASSERT_EQ(3u, tcnt);
    for (size_t i = 0u; i < 3u; ++i) {
        SUMMA_TEST_ASSERT_EQ(fid, texts[i]->as.text.font);
    }
    const char* btn_txt = km_draw_cmd_text_ptr(&eng.draw, texts[1]);
    const char* sld_txt = km_draw_cmd_text_ptr(&eng.draw, texts[2]);
    SUMMA_TEST_ASSERT(strlen(btn_txt) >= 3u && strcmp(btn_txt + strlen(btn_txt) - 3u, "...") == 0);
    SUMMA_TEST_ASSERT(strstr(sld_txt, "...") != nullptr);
    SUMMA_TEST_ASSERT(strlen(sld_txt) >= 6u && strcmp(sld_txt + strlen(sld_txt) - 6u, ": 25.0") == 0);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_scheme_instanced_and_new_ui_ffi(void) {
    static const char* SRC = "(define tab-idx 0)\n"
                             "(define scr-y 0.0)\n"
                             "(define txt \"abc\")\n"
                             "(define (km-draw)\n"
                             "  (km/clear 10 12 16 255)\n"
                             "  (km/draw-rects-instanced '((4.0 4.0 20.0 20.0 220 80 60 255)))\n"
                             "  (when (km/ui-begin-panel \"F\" 10.0 30.0 180.0 160.0)\n"
                             "    (km/ui-row 24.0 1)\n"
                             "    (set! tab-idx (km/ui-tabs \"t\" '(\"One\" \"Two\") tab-idx))\n"
                             "    (set! txt (km/ui-text-input \"i\" txt))\n"
                             "    (set! scr-y (km/ui-begin-scroll \"s\" 60.0 scr-y))\n"
                             "    (km/ui-label \"row1\")\n"
                             "    (km/ui-label \"row2\")\n"
                             "    (km/ui-label \"row3\")\n"
                             "    (set! scr-y (km/ui-end-scroll))\n"
                             "    (km/ui-end-panel)))\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 240, 220, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);

    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, SRC, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));
    KmColor inst_px = km_fb_get_pixel(&eng.fb, 10, 10);
    SUMMA_TEST_ASSERT_EQ(220u, inst_px.r);

    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static bool host_keep(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    (void)err;
    (void)err_cap;
    KmHostValue* kept = ud;
    if (argc == 2u) {
        km_host_value_free(kept);
        *kept = km_host_value_clone(&argv[1]);
    }
    *out = km_host_value_clone(kept);
    return argc > 0 && argv[0].kind == KM_HOST_STRING;
}

static void test_native_args_by_reference(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 16, 16, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);
    KmHostValue kept     = {0};
    char        out[64]  = {0};
    char        err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_define_native(cart, "keep", host_keep, &kept));
    SUMMA_TEST_ASSERT(km_cartridge_keep_native_args(cart, "keep", 1u));
    SUMMA_TEST_ASSERT(!km_cartridge_keep_native_args(cart, "missing", 1u));
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(begin (define v (vector 'a \"b\")) (keep 'x v) (vector-set! v 0 'c)"
                                        " (list (eq? v (keep 'x)) (eq? 'sym (keep 'x 'sym))))",
                                        out,
                                        sizeof(out),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("(#t #t)", out);
    SUMMA_TEST_ASSERT_EQ(KM_HOST_VALUE, kept.kind);
    km_host_value_free(&kept);
    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_cartridge_exit_stops_run_and_sets_code(void) {
    static const char* const WHERES[] = {"top", "init", "update", "draw"};
    static const struct {
        const char* call;
        int         code;
    } CALLS[] = {
        {"(exit)", 0},
        {"(exit #t)", 0},
        {"(exit #f)", 1},
        {"(exit 3)", 3},
        {"(emergency-exit 4)", 4},
    };
    /* The hooks each record themselves in `log`, newest first, before the hook named by `where` exits. */
    static const char* const EXPECTED_LOG[] = {"()", "(init)", "(update init)", "(draw update init)"};
    for (size_t w = 0; w < sizeof(WHERES) / sizeof(WHERES[0]); ++w) {
        for (size_t c = 0; c < sizeof(CALLS) / sizeof(CALLS[0]); ++c) {
            const char* where = WHERES[w];
            char        src[1024];
            snprintf(src,
                     sizeof(src),
                     "(import (scheme base) (scheme process-context))\n"
                     "(define log '())\n"
                     "(define (note! s) (set! log (cons s log)))\n"
                     "(define (km-init) (note! 'init) %s)\n"
                     "(define (km-update dt) (note! 'update) %s)\n"
                     "(define (km-draw) (note! 'draw) %s)\n"
                     "%s\n"
                     "(define after-exit #t)\n",
                     strcmp(where, "init") == 0 ? CALLS[c].call : "",
                     strcmp(where, "update") == 0 ? CALLS[c].call : "",
                     strcmp(where, "draw") == 0 ? CALLS[c].call : "",
                     strcmp(where, "top") == 0 ? CALLS[c].call : "");
            KmEngine eng = {0};
            SUMMA_TEST_ASSERT(km_engine_init(&eng, 32, 32, 1));
            KmCartridge* cart = km_cartridge_create(&eng);
            SUMMA_TEST_ASSERT(cart != nullptr);
            char err[256] = {0};
            int  code     = -1;
            SUMMA_TEST_ASSERT(!km_cartridge_exit_requested(cart, &code));
            SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, src, err, sizeof(err)));
            for (int f = 0; f < 3; ++f) {
                SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err)));
            }
            SUMMA_TEST_ASSERT(km_cartridge_exit_requested(cart, &code));
            SUMMA_TEST_ASSERT_EQ(CALLS[c].code, code);
            char out[128] = {0};
            SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "log", out, sizeof(out), err, sizeof(err)));
            SUMMA_TEST_ASSERT_EQ_STR(EXPECTED_LOG[w], out);
            /* A top-level exit stops loading, so nothing after it is defined. */
            SUMMA_TEST_ASSERT_EQ(strcmp(where, "top") != 0,
                                 km_cartridge_eval(cart, "after-exit", out, sizeof(out), err, sizeof(err)));
            km_cartridge_destroy(cart);
            km_engine_free(&eng);
        }
    }
}

static void
run_dron_command(int argc, const char* const* argv, int want_code, const char* want_out, const char* want_err) {
    FILE* out = tmpfile();
    FILE* err = tmpfile();
    SUMMA_TEST_ASSERT(out && err);
    if (out && err) {
        SUMMA_TEST_ASSERT_EQ(want_code, km_dron_command(argc, argv, out, err));
        char text[2048] = {0};
        rewind(out);
        SUMMA_TEST_ASSERT(fread(text, 1, sizeof(text) - 1, out) < sizeof(text));
        if (want_out)
            SUMMA_TEST_ASSERT_EQ_STR(want_out, text);
        memset(text, 0, sizeof(text));
        rewind(err);
        SUMMA_TEST_ASSERT(fread(text, 1, sizeof(text) - 1, err) < sizeof(text));
        SUMMA_TEST_ASSERT(strstr(text, want_err) != nullptr);
    }
    if (out)
        fclose(out);
    if (err)
        fclose(err);
}

static void test_dron_library_and_command(void) {
    const char* dir = getenv("TEST_TMPDIR") ? getenv("TEST_TMPDIR") : "/tmp";
    char        text_path[512];
    char        bin_path[512];
    char        bad_path[512];
    char        src[2048];
    snprintf(text_path, sizeof(text_path), "%s/km_level.dron", dir);
    snprintf(bin_path, sizeof(bin_path), "%s/km_level.dronb", dir);
    snprintf(bad_path, sizeof(bad_path), "%s/km_bad.dron", dir);

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 32, 32, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);
    snprintf(src,
             sizeof(src),
             "(import (summa dron))\n"
             "(dron-write-file \"%s\" (dron-map (cons (dron-keyword 'hp) 7)))\n"
             "(define hp (dron-map-ref (dron-read-file \"%s\") (dron-keyword 'hp)))\n",
             bin_path,
             bin_path);
    char err[256] = {0};
    char out[128] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart, src, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "hp", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("7", out);
    km_cartridge_destroy(cart);
    km_engine_free(&eng);

    run_dron_command(1, (const char* const[]){bin_path}, 0, "{:hp 7}\n", "");
    run_dron_command(2, (const char* const[]){bin_path, text_path}, 0, "", "");
    run_dron_command(1, (const char* const[]){text_path}, 0, "{:hp 7}\n", "");
    run_dron_command(2, (const char* const[]){text_path, bin_path}, 0, "", "");
    run_dron_command(2, (const char* const[]){text_path, "out.json"}, 1, "", ".dronb");
    run_dron_command(1, (const char* const[]){"absent.dron"}, 1, "", "absent.dron: cannot open");
    run_dron_command(1, (const char* const[]){"--help"}, 0, nullptr, "");
    run_dron_command(0, nullptr, 1, "", "Usage: komodo dron");

    FILE* bad = fopen(bad_path, "wb");
    SUMMA_TEST_ASSERT(bad != nullptr);
    if (bad) {
        fputs("{:a 1\n :b )}\n", bad);
        fclose(bad);
    }
    run_dron_command(1, (const char* const[]){bad_path}, 1, "", "km_bad.dron: line 2, column 5: unexpected closing");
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
    SUMMA_TEST_RUN(test_scheme_ui_theming_and_ellipsis);
    SUMMA_TEST_RUN(test_ui_ttf_font_id_measurement_and_ellipsis);
    SUMMA_TEST_RUN(test_scheme_instanced_and_new_ui_ffi);
    SUMMA_TEST_RUN(test_native_args_by_reference);
    SUMMA_TEST_RUN(test_cartridge_exit_stops_run_and_sets_code);
    SUMMA_TEST_RUN(test_dron_library_and_command);
    return summa_test_end();
}
