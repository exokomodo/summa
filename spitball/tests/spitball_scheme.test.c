#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <spitball/spitball_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    KmEngine               eng;
    KmCartridge*           cart;
    SpitballSchemeContext* phys;
    const char*            mode;
    const char*            preset;
    bool                   ok;
} SandboxTestEnv;

typedef SandboxTestEnv* SandboxTestEnvPtr;

static bool test_file_exists(const char* path) {
    if (!path || !*path) {
        return false;
    }
    FILE* f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    fclose(f);
    return true;
}

static void test_register_libs(KmCartridge* cart) {
    km_cartridge_add_library_path(cart, "spitball/lib");
    km_cartridge_add_library_path(cart, "lib");
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0u; i < 2u; ++i) {
        if (!env_dirs[i] || !*env_dirs[i]) {
            continue;
        }
        char buf[512] = {};
        snprintf(buf, sizeof(buf), "%.400s/_main/spitball/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
        snprintf(buf, sizeof(buf), "%.400s/spitball/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
    }
}

static bool test_resolve_cartridge(char* out, size_t out_cap) {
    const char* direct[] = {
        "spitball/cartridges/sandbox/main.scm",
        "cartridges/sandbox/main.scm",
    };
    for (size_t i = 0u; i < sizeof(direct) / sizeof(direct[0]); ++i) {
        if (test_file_exists(direct[i])) {
            snprintf(out, out_cap, "%.500s", direct[i]);
            return true;
        }
    }
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0u; i < 2u; ++i) {
        if (!env_dirs[i] || !*env_dirs[i]) {
            continue;
        }
        snprintf(out, out_cap, "%.400s/_main/spitball/cartridges/sandbox/main.scm", env_dirs[i]);
        if (test_file_exists(out)) {
            return true;
        }
        snprintf(out, out_cap, "%.400s/spitball/cartridges/sandbox/main.scm", env_dirs[i]);
        if (test_file_exists(out)) {
            return true;
        }
    }
    return false;
}

static bool test_host_initial_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SandboxTestEnv* env = userdata;
    *out                      = km_host_string_dup(env && env->mode ? env->mode : "3d");
    return true;
}

static bool test_host_initial_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SandboxTestEnv* env = userdata;
    *out                      = km_host_string_dup(env && env->preset ? env->preset : "");
    return true;
}

static void sandbox_test_env_destroy(SandboxTestEnv* env) {
    if (!env) {
        return;
    }
    if (env->cart) {
        km_cartridge_destroy(env->cart);
    }
    if (env->phys) {
        spitball_scheme_context_destroy(env->phys);
    }
    km_engine_free(&env->eng);
    free(env);
}

static SandboxTestEnv* sandbox_test_env_create(uint32_t w, uint32_t h, const char* mode, const char* preset) {
    SandboxTestEnv* env = calloc(1u, sizeof(*env));
    if (!env) {
        return nullptr;
    }
    env->mode   = mode;
    env->preset = preset;
    if (!km_engine_init(&env->eng, w, h, 42u)) {
        sandbox_test_env_destroy(env);
        return nullptr;
    }
    env->cart = km_cartridge_create(&env->eng);
    env->phys = spitball_scheme_context_create();
    if (!env->cart || !env->phys) {
        sandbox_test_env_destroy(env);
        return nullptr;
    }
    test_register_libs(env->cart);
    if (!spitball_scheme_register(env->cart, env->phys)) {
        sandbox_test_env_destroy(env);
        return nullptr;
    }
    km_cartridge_define_native(env->cart, "sandbox/initial-mode", test_host_initial_mode, env);
    km_cartridge_define_native(env->cart, "sandbox/initial-preset", test_host_initial_preset, env);
    env->ok = true;
    return env;
}

#define SCOPED_SANDBOX(var, w, h, mode, preset) \
    SUMMA_TEST_SCOPED_VALUE(                    \
        SandboxTestEnvPtr, var, sandbox_test_env_create((w), (h), (mode), (preset)), sandbox_test_env_destroy)

static void assert_eval_str(KmCartridge* cart, const char* expr, const char* expected) {
    char out[512] = {};
    char err[512] = {};
    bool ok       = km_cartridge_eval(cart, expr, out, sizeof(out), err, sizeof(err));
    SUMMA_TEST_ASSERT_MSG(ok, err[0] ? err : expr);
    SUMMA_TEST_ASSERT_EQ_STR(expected, out);
}

static void assert_eval_true(KmCartridge* cart, const char* expr) {
    assert_eval_str(cart, expr, "#t");
}

static void assert_load_cstr(KmCartridge* cart, const char* src) {
    char err[512] = {};
    bool ok       = km_cartridge_load_cstr(cart, src, err, sizeof(err));
    SUMMA_TEST_ASSERT_MSG(ok, err[0] ? err : "load_cstr failed");
}

static void test_spitball_3d_world_bodies_shapes_and_lifecycle(void) {
    SCOPED_SANDBOX(env, 160u, 120u, "3d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC =
            "(import (scheme base) (summa spitball))\n"
            "(define w (spitball-world-create '(0.0 -9.81 0.0) 2 10 #t))\n"
            "(define g0 (spitball-world-gravity w))\n"
            "(spitball-world-set-gravity! w 0.0 -10.0 0.0)\n"
            "(define g1 (spitball-world-gravity w))\n"
            "(define floor (spitball-create-plane w '(0.0 1.0 0.0) 0.0 0.6 0.2))\n"
            "(define sph (spitball-create-sphere w '(0.0 2.0 0.0) 0.5 'dynamic 1.0 0.5 0.3))\n"
            "(define box (spitball-create-box w '(3.0 1.0 0.0) '(0.5 0.5 0.5) 'dynamic 1.0 0.5 0.2))\n"
            "(define cap (spitball-create-capsule w '(-3.0 1.5 0.0) 0.3 0.5 'dynamic))\n"
            "(define hull (spitball-create-convex-hull w '(6.0 1.5 0.0)\n"
            "  '((0.0 0.5 0.0) (0.5 0.0 0.0) (0.0 0.0 0.5) (-0.5 0.0 0.0) (0.0 0.0 -0.5) (0.0 -0.5 0.0))))\n";
        assert_load_cstr(env->cart, SRC);
        SUMMA_TEST_ASSERT_EQ((size_t)1u, spitball_scheme_active_3d_worlds(env->phys));

        assert_eval_true(env->cart, "(and (= (length g0) 3) (< (cadr g0) -9.0) (< (cadr g1) -9.9))");
        assert_eval_str(env->cart, "(spitball-world-body-count w)", "5");
        assert_eval_str(env->cart, "(length (spitball-world-bodies w))", "5");
        assert_eval_true(env->cart, "(and (spitball-body-valid? w sph) (spitball-body-valid? w floor))");

        assert_eval_str(env->cart, "(spitball-body-type w floor)", "static");
        assert_eval_str(env->cart, "(spitball-body-type w sph)", "dynamic");

        assert_eval_str(env->cart, "(car (spitball-body-shape-info w sph))", "sphere");
        assert_eval_str(env->cart, "(car (spitball-body-shape-info w box))", "box");
        assert_eval_str(env->cart, "(car (spitball-body-shape-info w cap))", "capsule");
        assert_eval_str(env->cart, "(car (spitball-body-shape-info w floor))", "plane");
        assert_eval_str(env->cart, "(car (spitball-body-shape-info w hull))", "convex-hull");
        assert_eval_true(env->cart, "(> (length (list-ref (spitball-body-shape-info w hull) 2)) 0)");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (spitball-body-set-position! w box 3.0 1.25 0.0) "
                         "  (spitball-body-set-orientation! w box '(0.0 0.0 0.0 1.0)) "
                         "  (spitball-body-set-velocity! w sph '(0.5 -2.0 0.0)) "
                         "  (spitball-body-set-angular-velocity! w sph 0.0 1.0 0.0) "
                         "  (spitball-body-set-material! w sph 0.4 0.6) "
                         "  (spitball-body-set-damping! w sph 0.02 0.03) "
                         "  (spitball-body-set-axis-locks! w box 0 0) "
                         "  (spitball-body-set-filter! w sph 1 #xFFFFFFFF) "
                         "  (spitball-body-set-sensor! w hull #f) "
                         "  (spitball-body-wake! w sph) "
                         "  (spitball-apply-force! w sph 0.0 1.0 0.0) "
                         "  (spitball-apply-force-at-point! w box '(0.0 1.0 0.0) '(3.0 1.25 0.0)) "
                         "  (spitball-apply-torque! w box 0.0 0.5 0.0) "
                         "  (spitball-apply-impulse! w sph 0.0 -1.0 0.0) "
                         "  (spitball-apply-impulse-at-point! w cap '(0.0 0.5 0.0) '(-3.0 1.5 0.0)) "
                         "  (and (= (length (spitball-body-transform w box)) 2) "
                         "       (= (length (spitball-body-render-matrix w box)) 16) "
                         "       (= (length (spitball-body-aabb w box)) 2) "
                         "       (> (spitball-body-mass w sph) 0.0) "
                         "       (= (length (spitball-body-orientation w box)) 4) "
                         "       (= (length (spitball-body-velocity w sph)) 3) "
                         "       (= (length (spitball-body-angular-velocity w sph)) 3) "
                         "       (not (spitball-body-sleeping? w sph))))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define saw-contact #f) "
                         "  (let loop ((i 0)) "
                         "    (when (< i 45) "
                         "      (spitball-world-step w 0.016667) "
                         "      (when (> (length (spitball-contact-events w)) 0) "
                         "        (set! saw-contact #t)) "
                         "      (loop (+ i 1)))) "
                         "  saw-contact)");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define d1 (spitball-destroy-body w hull)) "
                         "  (define d2 (spitball-destroy-body w hull)) "
                         "  (and d1 (not d2) "
                         "       (not (spitball-body-valid? w hull)) "
                         "       (not (spitball-body-type w hull)) "
                         "       (not (spitball-body-shape-info w hull)) "
                         "       (not (spitball-body-position w hull)) "
                         "       (= (spitball-body-mass w hull) 0.0) "
                         "       (= (spitball-world-body-count w) 4)))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define wd1 (spitball-world-destroy w)) "
                         "  (define wd2 (spitball-world-destroy w)) "
                         "  (and wd1 (not wd2) "
                         "       (= (spitball-world-body-count w) 0) "
                         "       (null? (spitball-world-bodies w)) "
                         "       (not (spitball-body-valid? w sph))))");
        SUMMA_TEST_ASSERT_EQ((size_t)0u, spitball_scheme_active_3d_worlds(env->phys));
    }
}

static void test_spitball_3d_joints_and_spatial_queries(void) {
    SCOPED_SANDBOX(env, 160u, 120u, "3d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC =
            "(import (scheme base) (summa spitball))\n"
            "(define w (spitball-world-create '(0.0 -9.81 0.0)))\n"
            "(define anc (spitball-create-sphere w '(0.0 6.0 0.0) 0.2 'static))\n"
            "(define b1 (spitball-create-box w '(1.5 6.0 0.0) '(0.4 0.4 0.4) 'dynamic))\n"
            "(define b2 (spitball-create-box w '(3.0 6.0 0.0) '(0.4 0.4 0.4) 'dynamic))\n"
            "(define b3 (spitball-create-box w '(4.5 6.0 0.0) '(0.4 0.4 0.4) 'dynamic))\n"
            "(define b4 (spitball-create-box w '(6.0 6.0 0.0) '(0.4 0.4 0.4) 'dynamic))\n"
            "(define b5 (spitball-create-box w '(7.5 6.0 0.0) '(0.4 0.4 0.4) 'dynamic))\n"
            "(define j-pt (spitball-create-point-joint w anc b1 '(0.0 0.0 0.0) '(-1.5 0.0 0.0)))\n"
            "(define j-dist (spitball-create-distance-joint w b1 b2 '(0.0 0.0 0.0) '(0.0 0.0 0.0)))\n"
            "(define j-spr (spitball-create-spring-joint w b2 b3 '(0.0 0.0 0.0) '(0.0 0.0 0.0) -1.0 60.0 2.0))\n"
            "(define j-hng (spitball-create-hinge-joint w anc b4 '(0.0 0.0 0.0) '(-6.0 0.0 0.0) '(0.0 0.0 1.0)))\n"
            "(define j-sld (spitball-create-slider-joint w anc b5 '(0.0 0.0 0.0) '(-7.5 0.0 0.0) '(1.0 0.0 0.0)))\n";
        assert_load_cstr(env->cart, SRC);

        assert_eval_str(env->cart, "(spitball-world-joint-count w)", "5");
        assert_eval_str(env->cart, "(length (spitball-world-joints w))", "5");
        assert_eval_str(env->cart, "(car (spitball-joint-anchors w j-pt))", "point");
        assert_eval_str(env->cart, "(car (spitball-joint-anchors w j-dist))", "distance");
        assert_eval_str(env->cart, "(car (spitball-joint-anchors w j-spr))", "spring");
        assert_eval_str(env->cart, "(car (spitball-joint-anchors w j-hng))", "hinge");
        assert_eval_str(env->cart, "(car (spitball-joint-anchors w j-sld))", "slider");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (let loop ((i 0)) "
                         "    (when (< i 15) (spitball-world-step w 0.016667) (loop (+ i 1)))) "
                         "  (define hit (spitball-raycast-closest w '(1.5 9.0 0.0) '(0.0 -1.0 0.0) 10.0)) "
                         "  (define hits (spitball-raycast-all w '(-1.0 6.0 0.0) '(1.0 0.0 0.0) 12.0)) "
                         "  (define shit (spitball-sphere-cast w '(0.0 9.0 0.0) 0.3 '(0.0 -1.0 0.0) 10.0)) "
                         "  (define ab-hits (spitball-query-aabb w '((-1.0 4.0 -1.0) (4.0 8.0 1.0)))) "
                         "  (define pt-hits (spitball-overlap-point w '(0.0 6.0 0.0))) "
                         "  (and hit (> (length hits) 0) shit (> (length ab-hits) 0) (= (car pt-hits) anc)))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define dj (spitball-destroy-joint w j-spr)) "
                         "  (and dj (not (spitball-joint-anchors w j-spr)) (= (spitball-world-joint-count w) 4)))");
        assert_eval_true(env->cart, "(spitball-world-destroy w)");
        SUMMA_TEST_ASSERT_EQ((size_t)0u, spitball_scheme_active_3d_worlds(env->phys));
    }
}

static void test_spitflat_2d_world_bodies_shapes_and_lifecycle(void) {
    SCOPED_SANDBOX(env, 160u, 120u, "2d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC =
            "(import (scheme base) (summa spitflat))\n"
            "(define w (spitflat-world-create '(0.0 -9.81) 2 8 #t))\n"
            "(define g0 (spitflat-world-gravity w))\n"
            "(spitflat-world-set-gravity! w 0.0 -10.0)\n"
            "(define g1 (spitflat-world-gravity w))\n"
            "(define flr (spitflat-create-box w '(0.0 -0.5) 10.0 0.5 'static 0.0))\n"
            "(define cir (spitflat-create-circle w '(0.0 1.4) 0.5 'dynamic 1.0 0.4 0.3))\n"
            "(define box (spitflat-create-box w '(3.0 1.5) 0.5 0.5 'dynamic 0.1))\n"
            "(define cap (spitflat-create-capsule w '(-3.0 1.5) '(-0.4 0.0) '(0.4 0.0) 0.25 'dynamic))\n"
            "(define seg (spitflat-create-segment w '(-8.0 2.0) '(-6.0 1.0)))\n"
            "(define poly (spitflat-create-polygon w '(6.0 1.5) '((0.0 0.6) (-0.5 -0.3) (0.5 -0.3)) 'dynamic))\n";
        assert_load_cstr(env->cart, SRC);
        SUMMA_TEST_ASSERT_EQ((size_t)1u, spitball_scheme_active_2d_worlds(env->phys));

        assert_eval_true(env->cart, "(and (= (length g0) 2) (< (cadr g0) -9.0) (< (cadr g1) -9.9))");
        assert_eval_str(env->cart, "(spitflat-world-body-count w)", "6");
        assert_eval_str(env->cart, "(length (spitflat-world-bodies w))", "6");
        assert_eval_true(env->cart, "(and (spitflat-body-valid? w cir) (spitflat-body-valid? w seg))");
        assert_eval_str(env->cart, "(spitflat-body-type w flr)", "static");
        assert_eval_str(env->cart, "(spitflat-body-type w cir)", "dynamic");

        assert_eval_str(env->cart, "(car (spitflat-body-shape-info w cir))", "circle");
        assert_eval_str(env->cart, "(car (spitflat-body-shape-info w box))", "box");
        assert_eval_str(env->cart, "(car (spitflat-body-shape-info w cap))", "capsule");
        assert_eval_str(env->cart, "(car (spitflat-body-shape-info w seg))", "segment");
        assert_eval_str(env->cart, "(car (spitflat-body-shape-info w poly))", "polygon");
        assert_eval_str(env->cart, "(length (spitflat-body-world-vertices w box))", "4");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (spitflat-body-set-position! w box 3.0 1.6) "
                         "  (spitflat-body-set-angle! w box 0.25) "
                         "  (spitflat-body-set-velocity! w cir 0.0 -1.0) "
                         "  (spitflat-body-set-angular-velocity! w cir 0.5) "
                         "  (spitflat-body-set-material! w cir 0.5 0.4) "
                         "  (spitflat-body-set-damping! w cir 0.01 0.02) "
                         "  (spitflat-body-set-fixed-rotation! w box #f) "
                         "  (spitflat-body-set-filter! w cir 1 #xFFFFFFFF) "
                         "  (spitflat-body-set-sensor! w poly #f) "
                         "  (spitflat-body-wake! w cir) "
                         "  (spitflat-apply-force! w cir 0.0 1.0) "
                         "  (spitflat-apply-force-at-point! w box '(0.0 1.0) '(3.0 1.6)) "
                         "  (spitflat-apply-torque! w box 0.5) "
                         "  (spitflat-apply-impulse! w cir 0.0 -1.5) "
                         "  (spitflat-apply-impulse-at-point! w cap '(0.0 0.5) '(-3.0 1.5)) "
                         "  (and (> (spitflat-body-angle w box) 0.2) "
                         "       (= (length (spitflat-body-position w box)) 2) "
                         "       (= (length (spitflat-body-velocity w cir)) 2) "
                         "       (> (spitflat-body-angular-velocity w cir) 0.0) "
                         "       (= (length (spitflat-body-aabb w box)) 2) "
                         "       (not (spitflat-body-sleeping? w cir))))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define saw2d #f) "
                         "  (let loop ((i 0)) "
                         "    (when (< i 45) "
                         "      (spitflat-world-step w 0.016667) "
                         "      (when (> (length (spitflat-contact-events w)) 0) "
                         "        (set! saw2d #t)) "
                         "      (loop (+ i 1)))) "
                         "  saw2d)");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define d1 (spitflat-destroy-body w poly)) "
                         "  (define d2 (spitflat-destroy-body w poly)) "
                         "  (and d1 (not d2) "
                         "       (not (spitflat-body-valid? w poly)) "
                         "       (not (spitflat-body-type w poly)) "
                         "       (not (spitflat-body-shape-info w poly)) "
                         "       (not (spitflat-body-position w poly)) "
                         "       (= (spitflat-world-body-count w) 5)))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define wd1 (spitflat-world-destroy w)) "
                         "  (define wd2 (spitflat-world-destroy w)) "
                         "  (and wd1 (not wd2) "
                         "       (= (spitflat-world-body-count w) 0) "
                         "       (null? (spitflat-world-bodies w)) "
                         "       (not (spitflat-body-valid? w cir))))");
        SUMMA_TEST_ASSERT_EQ((size_t)0u, spitball_scheme_active_2d_worlds(env->phys));
    }
}

static void test_spitflat_2d_joints_and_spatial_queries(void) {
    SCOPED_SANDBOX(env, 160u, 120u, "2d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC =
            "(import (scheme base) (summa spitflat))\n"
            "(define w (spitflat-world-create '(0.0 -9.81)))\n"
            "(define anc (spitflat-create-circle w '(0.0 5.0) 0.2 'static))\n"
            "(define b1 (spitflat-create-box w '(1.2 5.0) 0.4 0.2 'dynamic))\n"
            "(define b2 (spitflat-create-box w '(2.4 5.0) 0.4 0.2 'dynamic))\n"
            "(define b3 (spitflat-create-box w '(3.6 5.0) 0.4 0.2 'dynamic))\n"
            "(define b4 (spitflat-create-box w '(4.8 5.0) 0.4 0.2 'dynamic))\n"
            "(define b5 (spitflat-create-circle w '(0.0 1.0) 0.4 'dynamic))\n"
            "(define j-rev (spitflat-create-revolute-joint w anc b1 '(0.6 5.0)))\n"
            "(define j-dst (spitflat-create-distance-joint w b1 b2 '(1.2 5.0) '(2.4 5.0)))\n"
            "(define j-spr (spitflat-create-spring-joint w b2 b3 '(2.4 5.0) '(3.6 5.0) 5.0 0.5))\n"
            "(define j-wld (spitflat-create-weld-joint w b3 b4 '(4.2 5.0)))\n"
            "(define j-mse (spitflat-create-mouse-joint w b5 '(0.0 1.0) 2000.0 6.0 0.7))\n";
        assert_load_cstr(env->cart, SRC);

        assert_eval_str(env->cart, "(spitflat-world-joint-count w)", "5");
        assert_eval_str(env->cart, "(length (spitflat-world-joints w))", "5");
        assert_eval_str(env->cart, "(car (spitflat-joint-anchors w j-rev))", "revolute");
        assert_eval_str(env->cart, "(car (spitflat-joint-anchors w j-dst))", "distance");
        assert_eval_str(env->cart, "(car (spitflat-joint-anchors w j-spr))", "spring");
        assert_eval_str(env->cart, "(car (spitflat-joint-anchors w j-wld))", "weld");
        assert_eval_str(env->cart, "(car (spitflat-joint-anchors w j-mse))", "mouse");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (spitflat-joint-set-target! w j-mse '(1.5 2.0)) "
                         "  (let loop ((i 0)) "
                         "    (when (< i 20) (spitflat-world-step w 0.016667) (loop (+ i 1)))) "
                         "  (define hit (spitflat-raycast-closest w '(0.0 8.0) '(0.0 -1.0) 10.0)) "
                         "  (define hits (spitflat-raycast-all w '(-1.0 5.0) '(1.0 0.0) 10.0)) "
                         "  (define qab (spitflat-query-aabb w '((-1.0 0.0) (5.5 6.0)))) "
                         "  (define qpt (spitflat-query-point w '(0.0 5.0))) "
                         "  (and (> (car (spitflat-body-position w b5)) 0.2) "
                         "       hit (> (length hits) 0) (> (length qab) 0) (= (car qpt) anc)))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define dj (spitflat-destroy-joint w j-spr)) "
                         "  (and dj (not (spitflat-joint-anchors w j-spr)) (= (spitflat-world-joint-count w) 4)))");
        assert_eval_true(env->cart, "(spitflat-world-destroy w)");
        SUMMA_TEST_ASSERT_EQ((size_t)0u, spitball_scheme_active_2d_worlds(env->phys));
    }
}

static void test_spitball_3d_ccd_and_joint_polish_scheme(void) {
    SCOPED_SANDBOX(env, 160u, 120u, "3d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC =
            "(import (scheme base) (summa spitball))\n"
            "(define w (spitball-world-create '(0.0 0.0 0.0) 1 10 #f))\n"
            "(define wall (spitball-create-box w '(0.0 0.0 0.0) '(0.05 4.0 4.0) 'static 0.0 0.2 0.2))\n"
            "(define bullet (spitball-create-sphere w '(-2.0 0.0 0.0) 0.2 'dynamic 1.0 0.2 0.2))\n"
            "(spitball-body-set-bullet! w bullet #t)\n"
            "(spitball-body-set-velocity! w bullet '(240.0 0.0 0.0))\n";
        assert_load_cstr(env->cart, SRC);

        assert_eval_true(env->cart, "(spitball-body-bullet? w bullet)");
        assert_eval_true(env->cart,
                         "(begin "
                         "  (let loop ((i 0)) "
                         "    (when (< i 5) (spitball-world-step w 0.016667) (loop (+ i 1)))) "
                         "  (< (car (spitball-body-position w bullet)) 0.0))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define anc (spitball-create-sphere w '(0.0 8.0 0.0) 0.2 'static)) "
                         "  (define arm (spitball-create-box w '(0.0 7.0 0.0) '(0.2 0.5 0.2) 'dynamic 1.0)) "
                         "  (define jh (spitball-create-hinge-joint w anc arm '(0.0 0.0 0.0) '(0.0 1.0 0.0) '(0.0 0.0 "
                         "1.0))) "
                         "  (spitball-joint-set-limits! w jh #t -0.4 0.4) "
                         "  (spitball-joint-set-motor! w jh #t 6.0 40.0) "
                         "  (spitball-joint-set-motor-damping! w jh 2.0) "
                         "  (define sbox (spitball-create-box w '(5.0 8.0 0.0) '(0.3 0.3 0.3) 'dynamic 1.0)) "
                         "  (define js (spitball-create-slider-joint w anc sbox '(5.0 0.0 0.0) '(0.0 0.0 0.0) '(1.0 "
                         "0.0 0.0))) "
                         "  (spitball-joint-set-limits! w js #t -0.5 0.5) "
                         "  (spitball-joint-set-motor! w js #t 5.0 50.0) "
                         "  (spitball-joint-set-motor-damping! w js 1.5) "
                         "  (let loop ((i 0)) "
                         "    (when (< i 40) (spitball-world-step w 0.016667) (loop (+ i 1)))) "
                         "  (define ang (spitball-joint-hinge-angle w jh)) "
                         "  (define spos (spitball-joint-slider-position w js)) "
                         "  (define rj (spitball-joint-reaction-impulse w jh)) "
                         "  (and (spitball-joint-valid? w jh) "
                         "       (spitball-joint-valid? w js) "
                         "       (> ang 0.1) (<= ang 0.65) "
                         "       (> spos 0.2) (<= spos 0.65) "
                         "       (> rj 0.0)))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define ba (spitball-create-sphere w '(10.0 8.0 0.0) 0.2 'static)) "
                         "  (define bb (spitball-create-sphere w '(10.0 6.5 0.0) 0.3 'dynamic 2.0)) "
                         "  (define jb (spitball-create-distance-joint w ba bb '(0.0 0.0 0.0) '(0.0 0.0 0.0) 1.5)) "
                         "  (spitball-joint-set-break-impulse! w jb 1.0) "
                         "  (spitball-apply-impulse! w bb '(0.0 -50.0 0.0)) "
                         "  (spitball-world-step w 0.016667) "
                         "  (not (spitball-joint-valid? w jb)))");

        assert_eval_true(env->cart, "(spitball-world-destroy w)");
        SUMMA_TEST_ASSERT_EQ((size_t)0u, spitball_scheme_active_3d_worlds(env->phys));
    }
}

static void test_spitflat_2d_ccd_and_joint_polish_scheme(void) {
    SCOPED_SANDBOX(env, 160u, 120u, "2d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC = "(import (scheme base) (summa spitflat))\n"
                                 "(define w (spitflat-world-create '(0.0 0.0) 1 8 #f))\n"
                                 "(define wall (spitflat-create-segment w '(0.0 -4.0) '(0.0 4.0) 0.2 0.2))\n"
                                 "(define bullet (spitflat-create-circle w '(-2.0 0.0) 0.2 'dynamic 1.0 0.2 0.2))\n"
                                 "(spitflat-body-set-bullet! w bullet #t)\n"
                                 "(spitflat-body-set-velocity! w bullet '(240.0 0.0))\n";
        assert_load_cstr(env->cart, SRC);

        assert_eval_true(env->cart, "(spitflat-body-bullet? w bullet)");
        assert_eval_true(env->cart,
                         "(begin "
                         "  (let loop ((i 0)) "
                         "    (when (< i 5) (spitflat-world-step w 0.016667) (loop (+ i 1)))) "
                         "  (< (car (spitflat-body-position w bullet)) 0.0))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define anc (spitflat-create-circle w '(0.0 8.0) 0.2 'static)) "
                         "  (define arm (spitflat-create-box w '(0.0 7.0) 0.2 0.5 'dynamic 0.0 1.0)) "
                         "  (define jr (spitflat-create-revolute-joint w anc arm '(0.0 8.0))) "
                         "  (spitflat-joint-set-limits! w jr #t -0.4 0.4) "
                         "  (spitflat-joint-set-motor! w jr #t 6.0 40.0) "
                         "  (spitflat-joint-set-motor-damping! w jr 2.0) "
                         "  (define pbox (spitflat-create-box w '(5.0 8.0) 0.3 0.3 'dynamic 0.0 1.0)) "
                         "  (define jp (spitflat-create-prismatic-joint w anc pbox '(5.0 8.0) '(1.0 0.0))) "
                         "  (spitflat-joint-set-limits! w jp #t -0.5 0.5) "
                         "  (spitflat-joint-set-motor! w jp #t 5.0 50.0) "
                         "  (spitflat-joint-set-motor-damping! w jp 1.5) "
                         "  (let loop ((i 0)) "
                         "    (when (< i 40) (spitflat-world-step w 0.016667) (loop (+ i 1)))) "
                         "  (define ang (spitflat-joint-revolute-angle w jr)) "
                         "  (define tr (spitflat-joint-prismatic-translation w jp)) "
                         "  (define rj (spitflat-joint-reaction-impulse w jr)) "
                         "  (and (spitflat-joint-valid? w jr) "
                         "       (spitflat-joint-valid? w jp) "
                         "       (eq? (car (spitflat-joint-anchors w jp)) 'prismatic) "
                         "       (> ang 0.1) (<= ang 0.65) "
                         "       (> tr 0.2) (<= tr 0.65) "
                         "       (> rj 0.0)))");

        assert_eval_true(env->cart,
                         "(begin "
                         "  (define ba (spitflat-create-circle w '(10.0 8.0) 0.2 'static)) "
                         "  (define bb (spitflat-create-circle w '(10.0 6.5) 0.3 'dynamic 2.0)) "
                         "  (define jb (spitflat-create-distance-joint w ba bb '(10.0 8.0) '(10.0 6.5))) "
                         "  (spitflat-joint-set-break-impulse! w jb 1.0) "
                         "  (spitflat-apply-impulse! w bb '(0.0 -50.0)) "
                         "  (spitflat-world-step w 0.016667) "
                         "  (not (spitflat-joint-valid? w jb)))");

        assert_eval_true(env->cart, "(spitflat-world-destroy w)");
        SUMMA_TEST_ASSERT_EQ((size_t)0u, spitball_scheme_active_2d_worlds(env->phys));
    }
}

static void test_context_cleanup_unfreed_worlds(void) {
    SCOPED_SANDBOX(env, 128u, 96u, "3d", "") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        static const char* SRC = "(import (scheme base) (summa spitball) (summa spitflat))\n"
                                 "(define w3 (spitball-world-create))\n"
                                 "(define w2 (spitflat-world-create))\n"
                                 "(spitball-create-box w3 '(0.0 1.0 0.0) '(0.5 0.5 0.5))\n"
                                 "(spitflat-create-circle w2 '(0.0 1.0) 0.5)\n";
        assert_load_cstr(env->cart, SRC);
        SUMMA_TEST_ASSERT_EQ((size_t)1u, spitball_scheme_active_3d_worlds(env->phys));
        SUMMA_TEST_ASSERT_EQ((size_t)1u, spitball_scheme_active_2d_worlds(env->phys));
    }
}

static bool has_non_bg_pixels(const KmFramebuffer* fb, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    uint32_t non_bg = 0u;
    for (uint32_t y = y0; y < y1 && y < fb->height; ++y) {
        for (uint32_t x = x0; x < x1 && x < fb->width; ++x) {
            KmColor c = km_fb_get_pixel(fb, x, y);
            if (c.r > 35 || c.g > 35 || c.b > 48) {
                non_bg++;
            }
        }
    }
    return non_bg > 100u;
}

static void verify_png_file(const char* path) {
    FILE* f = fopen(path, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        unsigned char sig[8] = {};
        size_t        n      = fread(sig, 1u, sizeof(sig), f);
        fclose(f);
        SUMMA_TEST_ASSERT_EQ((size_t)8u, n);
        SUMMA_TEST_ASSERT(sig[0] == 0x89 && sig[1] == 0x50 && sig[2] == 0x4E && sig[3] == 0x47);
    }
}

static void test_sandbox_headless_3d_presets_input_and_png(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(test_resolve_cartridge(cart_path, sizeof(cart_path)));

    char tmp_dir[128]  = {};
    char png_path[256] = {};
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/spitball_test_%ld_3d", (long)getpid());
    snprintf(png_path, sizeof(png_path), "%s/frame.png", tmp_dir);
    remove(png_path);
    rmdir(tmp_dir);
    SUMMA_TEST_ASSERT(mkdir(tmp_dir, 0755) == 0);

    SCOPED_SANDBOX(env, 640u, 480u, "3d", "box-pyramid") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        char err[512] = {};
        SUMMA_TEST_ASSERT_MSG(km_cartridge_load_file(env->cart, cart_path, err, sizeof(err)), err);

        for (int i = 0; i < 10; ++i) {
            SUMMA_TEST_ASSERT_MSG(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)), err);
        }
        const SummaDron* m = km_engine_get_state(&env->eng, "mode");
        SUMMA_TEST_ASSERT(m != nullptr && m->type == SummaDronString && m->as.slice.data != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("3d", m->as.slice.data);

        int64_t bodies_before = km_engine_get_state(&env->eng, "bodies")->as.integer;
        SUMMA_TEST_ASSERT(bodies_before >= 18);

        /* Left-drag launch in viewport */
        km_engine_inject_mouse(&env->eng, 430.0f, 240.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 460.0f, 260.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 460.0f, 260.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));

        int64_t bodies_after = km_engine_get_state(&env->eng, "bodies")->as.integer;
        SUMMA_TEST_ASSERT(bodies_after == bodies_before + 1);

        /* Test spawn-box, grab, and blast tools in 3D */
        assert_eval_true(env->cart, "(begin (set! tool 'spawn-box) #t)");
        km_engine_inject_mouse(&env->eng, 430.0f, 240.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 430.0f, 240.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        SUMMA_TEST_ASSERT(km_engine_get_state(&env->eng, "bodies")->as.integer == bodies_after + 1);

        assert_eval_true(env->cart, "(begin (set! tool 'grab) #t)");
        km_engine_inject_mouse(&env->eng, 430.0f, 250.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 450.0f, 220.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 450.0f, 220.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_str(env->cart, "grab-joint", "0");

        assert_eval_true(env->cart, "(begin (set! tool 'blast) #t)");
        km_engine_inject_mouse(&env->eng, 430.0f, 250.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 430.0f, 250.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));

        /* Right-drag orbit camera */
        km_engine_inject_mouse(&env->eng, 420.0f, 240.0f, KM_MOUSE_RIGHT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 450.0f, 230.0f, KM_MOUSE_RIGHT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));

        /* Cycle other 3D presets and enable overlays + raycast tool for final raster */
        assert_eval_true(env->cart, "(begin (load-preset3! \"pendulum\") #t)");
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_true(env->cart, "(begin (load-preset3! \"domino\") #t)");
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_true(env->cart, "(begin (load-preset3! \"zero-g\") #t)");
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_true(env->cart, "(begin (load-preset3! \"ccd-wall\") #t)");
        for (int i = 0; i < 4; ++i) {
            SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        }
        assert_eval_true(env->cart,
                         "(begin (load-preset3! \"box-pyramid\") (set! dbg-aabbs #t) (set! dbg-contacts #t) "
                         "(set! tool 'raycast) #t)");
        for (int i = 0; i < 5; ++i) {
            SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, i == 4, err, sizeof(err)));
        }

        SUMMA_TEST_ASSERT(km_png_write_file(&env->eng.fb, png_path));
        verify_png_file(png_path);
        SUMMA_TEST_ASSERT(has_non_bg_pixels(&env->eng.fb, 240u, 20u, 620u, 460u));
    }

    remove(png_path);
    rmdir(tmp_dir);
}

static void test_sandbox_headless_2d_presets_input_and_png(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(test_resolve_cartridge(cart_path, sizeof(cart_path)));

    char tmp_dir[128]  = {};
    char png_path[256] = {};
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/spitball_test_%ld_2d", (long)getpid());
    snprintf(png_path, sizeof(png_path), "%s/frame.png", tmp_dir);
    remove(png_path);
    rmdir(tmp_dir);
    SUMMA_TEST_ASSERT(mkdir(tmp_dir, 0755) == 0);

    SCOPED_SANDBOX(env, 640u, 480u, "2d", "box-tower") {
        SUMMA_TEST_ASSERT(env != nullptr && env->ok);
        char err[512] = {};
        SUMMA_TEST_ASSERT_MSG(km_cartridge_load_file(env->cart, cart_path, err, sizeof(err)), err);

        for (int i = 0; i < 12; ++i) {
            SUMMA_TEST_ASSERT_MSG(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)), err);
        }
        const SummaDron* m = km_engine_get_state(&env->eng, "mode");
        SUMMA_TEST_ASSERT(m != nullptr && m->type == SummaDronString && m->as.slice.data != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("2d", m->as.slice.data);

        int64_t bodies_before = km_engine_get_state(&env->eng, "bodies")->as.integer;
        SUMMA_TEST_ASSERT(bodies_before >= 18);

        /* Slingshot launch in 2D viewport */
        km_engine_inject_mouse(&env->eng, 340.0f, 220.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 310.0f, 250.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 310.0f, 250.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));

        int64_t bodies_after = km_engine_get_state(&env->eng, "bodies")->as.integer;
        SUMMA_TEST_ASSERT(bodies_after == bodies_before + 1);

        /* Test spawn-capsule, grab, and blast tools in 2D */
        assert_eval_true(env->cart, "(begin (set! tool 'spawn-capsule) #t)");
        km_engine_inject_mouse(&env->eng, 360.0f, 180.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 360.0f, 180.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        SUMMA_TEST_ASSERT(km_engine_get_state(&env->eng, "bodies")->as.integer == bodies_after + 1);

        assert_eval_true(env->cart, "(begin (set! tool 'grab) #t)");
        km_engine_inject_mouse(&env->eng, 432.0f, 360.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 460.0f, 320.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 460.0f, 320.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_str(env->cart, "grab-joint", "0");

        assert_eval_true(env->cart, "(begin (set! tool 'blast) #t)");
        km_engine_inject_mouse(&env->eng, 432.0f, 360.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&env->eng, 432.0f, 360.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));

        assert_eval_true(env->cart, "(begin (load-preset2! \"chain\") #t)");
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_true(env->cart, "(begin (load-preset2! \"funnel\") #t)");
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_true(env->cart, "(begin (load-preset2! \"bridge\") #t)");
        SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        assert_eval_true(env->cart, "(begin (load-preset2! \"ccd-wall\") #t)");
        for (int i = 0; i < 4; ++i) {
            SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        }
        assert_eval_true(env->cart,
                         "(begin (load-preset2! \"box-tower\") (set! dbg-aabbs #t) (set! dbg-contacts #t) "
                         "(set! tool 'raycast) #t)");
        for (int i = 0; i < 6; ++i) {
            SUMMA_TEST_ASSERT(km_cartridge_step(env->cart, 1.0f / 60.0f, i == 5, err, sizeof(err)));
        }

        SUMMA_TEST_ASSERT(km_png_write_file(&env->eng.fb, png_path));
        verify_png_file(png_path);
        SUMMA_TEST_ASSERT(has_non_bg_pixels(&env->eng.fb, 240u, 20u, 620u, 460u));
    }

    remove(png_path);
    rmdir(tmp_dir);
}

int main(int argc, char** argv) {
    summa_test_begin("spitball_scheme", argc, argv);
    SUMMA_TEST_RUN(test_spitball_3d_world_bodies_shapes_and_lifecycle);
    SUMMA_TEST_RUN(test_spitball_3d_joints_and_spatial_queries);
    SUMMA_TEST_RUN(test_spitflat_2d_world_bodies_shapes_and_lifecycle);
    SUMMA_TEST_RUN(test_spitflat_2d_joints_and_spatial_queries);
    SUMMA_TEST_RUN(test_spitball_3d_ccd_and_joint_polish_scheme);
    SUMMA_TEST_RUN(test_spitflat_2d_ccd_and_joint_polish_scheme);
    SUMMA_TEST_RUN(test_context_cleanup_unfreed_worlds);
    SUMMA_TEST_RUN(test_sandbox_headless_3d_presets_input_and_png);
    SUMMA_TEST_RUN(test_sandbox_headless_2d_presets_input_and_png);
    return summa_test_end();
}
