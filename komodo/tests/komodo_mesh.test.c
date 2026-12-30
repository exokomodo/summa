#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_mesh.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/spirv/spirv.h>
#include <summa/test/test.h>

enum {
    VIEW = 64,
};

typedef struct {
    KmEngine     engine;
    KmCartridge* cart;
} Rig;

typedef Rig* RigRef; /* SUMMA_TEST_SCOPED_VALUE needs a type without a '*' */

static Rig* rig_make(Rig* rig) {
    SUMMA_TEST_ASSERT(km_engine_init(&rig->engine, VIEW, VIEW, 1));
    rig->cart = km_cartridge_create(&rig->engine);
    SUMMA_TEST_ASSERT(rig->cart != nullptr);
    return rig;
}

static void rig_free(Rig* rig) {
    km_cartridge_destroy(rig->cart);
    km_engine_free(&rig->engine);
}

#define SCOPED_RIG(var) SUMMA_TEST_SCOPED_VALUE(RigRef, var, rig_make(&(Rig){0}), rig_free)

/* A 2 x 2 white square facing +Z, and lights that show every color as it is. */
static const char* const PRELUDE =
    "(define (square) (km/create-mesh '(-1 -1 0  1 -1 0  1 1 0  -1 1 0) '(0 0 1  0 0 1  0 0 1  0 0 1)\n"
    "                                 '(255 255 255  255 255 255  255 255 255  255 255 255) '(0 1 2  0 2 3)))\n"
    "(define quad (square))\n"
    "(define (view!) (km/clear 0 0 0) (km/sun! 0 0 1 0 0 0) (km/ambient! 255 255 255)\n"
    "                (km/camera! 0 0 0  0 0 -1  1.0))\n";

/* Runs one frame whose km-draw has `body`, after PRELUDE and `defs`. */
static void render(Rig* rig, const char* defs, const char* body) {
    char src[4096];
    snprintf(src, sizeof(src), "%s%s\n(define (km-draw) %s)\n", PRELUDE, defs, body);
    char err[256] = {0};
    bool ok       = km_cartridge_load_cstr(rig->cart, src, err, sizeof(err)) &&
                    km_cartridge_step(rig->cart, 1.0f / 60.0f, true, err, sizeof(err));
    SUMMA_TEST_ASSERT_MSG(ok, err);
}

static KmColor pixel(const Rig* rig, uint32_t x, uint32_t y) {
    return km_fb_get_pixel(&rig->engine.fb, x, y);
}

static bool color_is(KmColor c, int r, int g, int b) {
    return abs((int)c.r - r) <= 1 && abs((int)c.g - g) <= 1 && abs((int)c.b - b) <= 1;
}

#define CENTER VIEW / 2, VIEW / 2

static void test_nearer_hides_farther_in_any_order(void) {
    static const char* const ORDERS[] = {
        "(view!) (km/draw-mesh quad '(0 0 -3) 255 0 0) (km/draw-mesh far '(0 0 -5) 0 255 0)",
        "(view!) (km/draw-mesh far '(0 0 -5) 0 255 0) (km/draw-mesh quad '(0 0 -3) 255 0 0)",
        "(view!) (km/draw-meshes quad '((0 0 -5 0 255 0 255) #(0 0 -3 255 0 0 255)))",
    };
    for (size_t i = 0; i < 3; ++i) {
        SCOPED_RIG(rig) {
            render(rig, "(define far (square))", ORDERS[i]);
            SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 255, 0, 0));
            SUMMA_TEST_ASSERT(color_is(pixel(rig, 1, 1), 0, 0, 0));
        }
    }
}

static void test_crossing_surfaces_split_at_the_crossing(void) {
    /* Two squares turned opposite ways about Y cross at x = 0: each is nearer on one side. */
    SCOPED_RIG(rig) {
        render(rig,
               "",
               "(view!) (km/draw-mesh quad '(0 0 -3 0.7 0 0) 255 0 0)"
               "(km/draw-mesh quad '(0 0 -3 -0.7 0 0) 0 255 0)");
        /* Positive yaw turns +X away from the viewer, so the first is nearer on the left. */
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 26, 32), 255, 0, 0));
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 38, 32), 0, 255, 0));
    }
}

static void test_depth_from_centimeters_to_the_horizon(void) {
    /* In one frame: 1 mm apart at 5 cm, and 10 cm apart at 20 km. */
    SCOPED_RIG(rig) {
        render(rig,
               "",
               "(view!)"
               "(km/draw-mesh quad '(-0.01 0 -0.05 0 0 0 0.01 0.01 1) 255 0 0)"
               "(km/draw-mesh quad '(-0.01 0 -0.051 0 0 0 0.01 0.01 1) 0 255 0)"
               "(km/draw-mesh quad '(10000 0 -20000 0 0 0 9999 9999 1) 0 0 255)"
               "(km/draw-mesh quad '(10000 0 -20000.1 0 0 0 9999 9999 1) 255 255 0)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 24, 32), 255, 0, 0));
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 48, 32), 0, 0, 255));
    }
}

static void test_far_from_the_origin_looks_the_same(void) {
    static const char* const BODY    = "(view!) (km/camera! (+ ox 0.25) 0 oz  0 0 -1  1.0)"
                                       "(km/draw-mesh quad (list ox 0.1 (- oz 3) 0.3 0.2 0.1) 200 120 40)";
    uint64_t                 sums[2] = {0, 1};
    for (int i = 0; i < 2; ++i) {
        SCOPED_RIG(rig) {
            render(rig, i == 0 ? "(define ox 0) (define oz 0)" : "(define ox 4e7) (define oz -9e7)", BODY);
            SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 200, 120, 40));
            sums[i] = km_fb_checksum(&rig->engine.fb);
        }
    }
    SUMMA_TEST_ASSERT_EQ(sums[0], sums[1]);
}

static void test_sun_ambient_and_haze(void) {
    SCOPED_RIG(rig) {
        /* Facing the sun: 51 ambient + 102 sun. */
        render(rig, "", "(view!) (km/sun! 0 0 1 102 102 102) (km/ambient! 51 51 51) (km/draw-mesh quad '(0 0 -3))");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 153, 153, 153));
        /* Turned right around, only ambient is left. */
        render(rig,
               "",
               "(view!) (km/sun! 0 0 1 102 102 102) (km/ambient! 51 51 51)"
               "(km/draw-mesh quad '(0 0 -3 3.14159265 0 0))");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 51, 51, 51));
        /* Mirroring does not turn normals inside out, and uneven scale does not dim them. */
        render(rig,
               "",
               "(view!) (km/sun! 0 0 1 102 102 102) (km/ambient! 51 51 51)"
               "(km/draw-mesh quad '(0 0 -3 0 0 0 -1 2 0.1))");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 153, 153, 153));
        /* Half way through the haze, then past its end. */
        render(rig, "", "(view!) (km/haze! 2 4 0 0 255) (km/draw-mesh quad '(0 0 -3))");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 128, 128, 255));
        render(rig, "", "(view!) (km/haze! 1 2 0 0 255) (km/draw-mesh quad '(0 0 -3))");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 0, 0, 255));
        /* Lights go back to their defaults every frame. */
        render(rig, "", "(km/clear 0 0 0) (km/camera! 0 0 0 0 0 -1 1.0) (km/draw-mesh quad '(0 0 -3))");
        SUMMA_TEST_ASSERT(pixel(rig, CENTER).r == pixel(rig, CENTER).b);
        SUMMA_TEST_ASSERT(pixel(rig, CENTER).r > 100u && pixel(rig, CENTER).r < 200u);
    }
}

static void test_see_through_draws_after_solid(void) {
    /* Given nearest first, which only works when they are sorted. */
    static const char* const BODY =
        "(view!) (km/draw-mesh quad '(0 0 -2) 255 0 0 128) (km/draw-mesh quad '(0 0 -3) 0 255 0 128)"
        "(km/draw-mesh quad '(0 0 -4) 0 0 255)";
    SCOPED_RIG(rig) {
        render(rig, "", BODY);
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 128, 64, 63));
        /* Where triangles meet along the diagonal, no pixel is blended twice. */
        for (uint32_t i = 24; i < 40; ++i)
            SUMMA_TEST_ASSERT(color_is(pixel(rig, i, VIEW - 1 - i), 128, 64, 63));
        /* A solid surface in front hides them. */
        render(rig, "", "(view!) (km/draw-mesh quad '(0 0 -3) 255 0 0 128) (km/draw-mesh quad '(0 0 -2) 0 0 255)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 0, 0, 255));
        /* Alpha in the vertex colors does the same as alpha in the tint. */
        render(rig,
               "(define glass (km/create-mesh '(-1 -1 0 1 -1 0 0 2 0) '(0 0 1 0 0 1 0 0 1)"
               " '(255 0 0 128 255 0 0 128 255 0 0 128) '(0 1 2)))",
               "(view!) (km/draw-mesh glass '(0 0 -2)) (km/draw-mesh quad '(0 0 -4) 0 0 255)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 128, 0, 127));
    }
}

static void test_2d_draws_on_top(void) {
    SCOPED_RIG(rig) {
        render(rig,
               "",
               "(km/rect 30 30 4 4 255 255 0) (view!) (km/push-clip 0 0 4 4) (km/draw-mesh quad '(0 0 -3) 255 0 0)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 255, 255, 0));
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 26, 32), 255, 0, 0));
    }
}

static void test_textures_repeat(void) {
    SCOPED_RIG(rig) {
        render(rig,
               "(define tex (km/create-texture 2 1))\n"
               "(km/texture-set-pixel! tex 0 0 255 0 0) (km/texture-set-pixel! tex 1 0 0 0 255)\n"
               "(define sign (km/create-mesh #(-1 -1 0 1 -1 0 1 1 0 -1 1 0) #(0 0 1 0 0 1 0 0 1 0 0 1)\n"
               " #(255 255 255 255 255 255 255 255 255 255 255 255) #(0 1 2 0 2 3) #(-1 1 1 1 1 0 -1 0) tex))",
               "(view!) (km/draw-mesh sign '(0 0 -2))");
        /* Two repeats across: red, blue, red, blue. */
        const uint32_t xs[] = {10, 25, 38, 52};
        for (int i = 0; i < 4; ++i)
            SUMMA_TEST_ASSERT(color_is(pixel(rig, xs[i], 32), i % 2 == 0 ? 255 : 0, 0, i % 2 == 0 ? 0 : 255));
    }
}

static void test_near_plane_cuts_triangles(void) {
    /* Ground from behind the camera to far ahead. */
    SCOPED_RIG(rig) {
        render(rig, "", "(view!) (km/draw-mesh quad '(0 -1 0 0 -1.5707963 0 100000 100000 1) 0 200 0)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 32, VIEW - 1), 0, 200, 0));
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 1, 34), 0, 200, 0));
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 32, 29), 0, 0, 0));
        /* All of it behind. */
        render(rig, "", "(view!) (km/draw-mesh quad '(0 0 3) 0 200 0)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 0, 0, 0));
    }
}

static void test_camera_straight_down_and_custom_up(void) {
    SCOPED_RIG(rig) {
        render(rig, "", "(view!) (km/camera! 0 3 0 0 -1 0 1.0) (km/draw-mesh quad '(0 0 0 0 -1.5707963 0) 9 90 200)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 9, 90, 200));
        /* With +X up, something along +X is at the top. */
        render(rig, "", "(view!) (km/camera! 0 0 0 0 0 -1 1.0 1 0 0) (km/draw-mesh quad '(1.2 0 -3) 9 90 200)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 32, 10), 9, 90, 200));
        SUMMA_TEST_ASSERT(color_is(pixel(rig, 32, 54), 0, 0, 0));
    }
}

static void test_replace_and_free(void) {
    char out[64]  = {0};
    char err[256] = {0};
    SCOPED_RIG(rig) {
        render(rig,
               "",
               "(view!) (km/mesh-set! quad '(5 5 0 6 5 0 5 6 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2))"
               "(km/draw-mesh quad '(0 0 -3))");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 0, 0, 0));
        /* An empty mesh, and one freed after it was drawn, draw nothing. */
        render(rig,
               "(define other (square)) (km/mesh-set! other '() '() '() '())",
               "(view!) (km/draw-mesh other '(0 0 -3)) (km/draw-mesh quad '(0 0 -3)) (km/free-mesh! quad)");
        SUMMA_TEST_ASSERT(color_is(pixel(rig, CENTER), 0, 0, 0));
        /* The freed handle stays bad after its slot is used again. */
        SUMMA_TEST_ASSERT(km_cartridge_eval(rig->cart, "(define again (square))", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT(!km_cartridge_eval(rig->cart, "(km/free-mesh! quad)", out, sizeof(out), err, sizeof(err)));
        SUMMA_TEST_ASSERT(km_cartridge_eval(rig->cart, "(km/free-mesh! again)", out, sizeof(out), err, sizeof(err)));
    }
}

static void test_bad_values_raise_errors(void) {
    static const char* const BAD[] = {
        "(km/draw-mesh 0 '(0 0 0))",
        "(km/draw-mesh 999999 '(0 0 0))",
        "(km/draw-mesh -1 '(0 0 0))",
        "(km/draw-mesh 'quad '(0 0 0))",
        "(km/draw-mesh quad '(0 0))",
        "(km/draw-mesh quad '(0 0 +inf.0))",
        "(km/draw-mesh quad '(0 0 0 +nan.0 0 0))",
        "(km/draw-mesh quad '(0 0 0 0 0 0 1e300 1 1))",
        "(km/draw-mesh quad '(0 0 0) 1 2)",
        "(km/draw-mesh quad '(0 0 0) 1 2 +nan.0)",
        "(km/draw-meshes quad '((0 0 0) (0 0)))",
        "(km/draw-meshes quad '((0 0 0) (0 0 +nan.0)))",
        "(km/draw-meshes quad 5)",
        "(km/free-mesh! 12345678901234)",
        "(km/mesh-set! 77 '() '() '() '())",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 3))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 -1))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 1.5))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1))",
        "(km/create-mesh '(0 0 0 1 0 0 0 +nan.0 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1e300 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1) '(0 1 2))",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2) '(0 0) 0)",
        "(km/create-mesh '(0 0 0 1 0 0 0 1 0) '(0 0 1 0 0 1 0 0 1) '(1 1 1 1 1 1 1 1 1) '(0 1 2) '(0 0 0 0 0 0) 9)",
        "(km/create-mesh '(0 0 0 . 1) '() '() '())",
        "(km/create-mesh (let ((c (list 1 2 3))) (set-cdr! (cddr c) c) c) '() '() '())",
        "(km/create-mesh \"abc\" '() '() '())",
        "(km/camera! 0 0 0 0 0 0 1.0)",
        "(km/camera! 0 0 0 0 0 -1 60)",
        "(km/camera! 0 0 0 0 0 -1 0)",
        "(km/camera! +nan.0 0 0 0 0 -1 1)",
        "(km/camera! 0 0 0 0 0 -1 1 0 0 0)",
        "(km/sun! 0 0 0)",
        "(km/sun! 0 +inf.0 0)",
        "(km/ambient! 1 2)",
        "(km/haze! 5 5 0 0 0)",
        "(km/haze! 0 +inf.0 0 0 0)",
    };
    SCOPED_RIG(rig) {
        render(rig, "", "(view!)");
        char out[64];
        char err[256];
        /* km/draw-mesh is valid here, so each error comes from the bad value. */
        const char* good = "(km/draw-mesh quad '(0 0 -3))";
        SUMMA_TEST_ASSERT(km_cartridge_eval(rig->cart, good, out, sizeof(out), err, sizeof(err)));
        for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
            err[0] = '\0';
            SUMMA_TEST_ASSERT_MSG(!km_cartridge_eval(rig->cart, BAD[i], out, sizeof(out), err, sizeof(err)), BAD[i]);
            SUMMA_TEST_ASSERT_MSG(strstr(err, "km/") != nullptr, err);
        }
        /* A rejected batch draws none of its copies. */
        SUMMA_TEST_ASSERT_EQ(1u, rig->engine.draw.scene.draw_count);
        /* Without a camera in the same frame there is nothing to draw relative to. */
        km_engine_begin_step(&rig->engine, 0.0f);
        SUMMA_TEST_ASSERT(!km_cartridge_eval(rig->cart, good, out, sizeof(out), err, sizeof(err)));
        /* Values that are finite but overflow on the way to the screen must not crash either. */
        render(rig,
               "",
               "(view!) (km/draw-mesh quad '(0 0 -3 0 0 0 3e38 3e38 3e38)) (km/draw-mesh quad '(1e300 0 -3))"
               "(km/draw-mesh quad '(3e38 3e38 -0.02 0 0 0 3e38 1 1))");
    }
}

static void free_spirv_result(SummaSpirvResult res) {
    summa_spirv_free(&res);
}

static void free_msl_result(SummaSpirvTextResult res) {
    summa_spirv_text_free(&res);
}

static void test_mesh_shaders_compile(void) {
    const char* const sources[] = {km_mesh_vert_shader_scm(), km_mesh_frag_shader_scm()};
    for (int i = 0; i < 2; ++i) {
        SUMMA_TEST_SCOPED_VALUE(SummaSpirvResult, spv, summa_spirv_compile(sources[i]), free_spirv_result) {
            SUMMA_TEST_ASSERT_MSG(spv.ok, spv.error.message);
        }
        SUMMA_TEST_SCOPED_VALUE(SummaSpirvTextResult, msl, summa_spirv_compile_msl(sources[i]), free_msl_result) {
            SUMMA_TEST_ASSERT_MSG(msl.ok, msl.error.message);
        }
    }
}

static uint64_t capture_example(void) {
    uint64_t sum = 0u;
    SCOPED_RIG(rig) {
        char err[256] = {0};
        km_engine_resize(&rig->engine, 160, 120);
        SUMMA_TEST_ASSERT_MSG(
            km_cartridge_load_file(rig->cart, "komodo/cartridges/scene3d/main.scm", err, sizeof(err)), err);
        for (int i = 0; i < 5; ++i)
            SUMMA_TEST_ASSERT_MSG(km_cartridge_step(rig->cart, 1.0f / 60.0f, i == 4, err, sizeof(err)), err);
        SUMMA_TEST_ASSERT(rig->engine.draw.scene.draw_count > 0u);
        SUMMA_TEST_ASSERT(rig->engine.draw.count > 1u);
        sum = km_fb_checksum(&rig->engine.fb);
    }
    return sum;
}

static void test_example_captures_are_identical(void) {
    SUMMA_TEST_ASSERT_EQ(capture_example(), capture_example());
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_mesh", argc, argv);
    SUMMA_TEST_RUN(test_nearer_hides_farther_in_any_order);
    SUMMA_TEST_RUN(test_crossing_surfaces_split_at_the_crossing);
    SUMMA_TEST_RUN(test_depth_from_centimeters_to_the_horizon);
    SUMMA_TEST_RUN(test_far_from_the_origin_looks_the_same);
    SUMMA_TEST_RUN(test_sun_ambient_and_haze);
    SUMMA_TEST_RUN(test_see_through_draws_after_solid);
    SUMMA_TEST_RUN(test_2d_draws_on_top);
    SUMMA_TEST_RUN(test_textures_repeat);
    SUMMA_TEST_RUN(test_near_plane_cuts_triangles);
    SUMMA_TEST_RUN(test_camera_straight_down_and_custom_up);
    SUMMA_TEST_RUN(test_replace_and_free);
    SUMMA_TEST_RUN(test_bad_values_raise_errors);
    SUMMA_TEST_RUN(test_mesh_shaders_compile);
    SUMMA_TEST_RUN(test_example_captures_are_identical);
    return summa_test_end();
}
