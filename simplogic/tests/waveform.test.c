#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#elif defined(__linux__)
#define _DEFAULT_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <math.h>
#include <simplogic/simplogic_canvas.h>
#include <simplogic/simplogic_kernel.h>
#include <simplogic/simplogic_waveform.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
#include <summa/test/test.h>
#include <unistd.h>

typedef struct {
    const char* preset;
    const char* mano_asm_path;
    bool        waveform_open;
} WaveTestConfig;

typedef struct {
    KmEngine                eng;
    KmCartridge*            cart;
    SimplogicCanvasContext* canvas;
    WaveTestConfig          cfg;
    bool                    ok;
} WaveTestHarness;

typedef WaveTestHarness*   WaveTestHarnessPtr;
typedef SimplogicWaveform* SimplogicWaveformPtr;

typedef struct {
    KmEngine              eng;
    KmCartridge*          cart;
    SimplogicKernelState* kernel;
    bool                  ok;
} KernelWaveHarness;

typedef KernelWaveHarness* KernelWaveHarnessPtr;

static bool file_exists(const char* path) {
    if (!path || !*path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    fclose(f);
    return true;
}

static void register_libs(KmCartridge* cart) {
    km_cartridge_add_library_path(cart, "simplogic/lib");
    km_cartridge_add_library_path(cart, "lib");
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0; i < 2; ++i) {
        if (!env_dirs[i] || !*env_dirs[i])
            continue;
        char buf[512] = {};
        snprintf(buf, sizeof(buf), "%.400s/_main/simplogic/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
        snprintf(buf, sizeof(buf), "%.400s/simplogic/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
    }
}

static bool resolve_cartridge(char* out, size_t out_cap) {
    const char* direct[] = {
        "simplogic/cartridges/simplogic/main.scm",
        "cartridges/simplogic/main.scm",
    };
    for (size_t i = 0; i < sizeof(direct) / sizeof(direct[0]); ++i) {
        if (file_exists(direct[i])) {
            snprintf(out, out_cap, "%.500s", direct[i]);
            return true;
        }
    }
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0; i < 2; ++i) {
        if (!env_dirs[i] || !*env_dirs[i])
            continue;
        snprintf(out, out_cap, "%.400s/_main/simplogic/cartridges/simplogic/main.scm", env_dirs[i]);
        if (file_exists(out))
            return true;
    }
    return false;
}

static bool
host_read_file(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 1 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/read-file expects (path)");
        return false;
    }
    FILE* f = fopen(argv[0].as.string, "rb");
    if (!f) {
        *out = km_host_bool(false);
        return true;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        *out = km_host_bool(false);
        return true;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        *out = km_host_bool(false);
        return true;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        snprintf(err_buf, err_cap, "simplogic/read-file OOM");
        return false;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    *out   = km_host_string_take(buf);
    return true;
}

static bool host_default_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const WaveTestConfig* cfg = userdata;
    *out                      = km_host_string_dup(cfg && cfg->preset ? cfg->preset : "half-adder");
    return true;
}

static bool host_default_mano_asm_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const WaveTestConfig* cfg = userdata;
    *out                      = km_host_string_dup(cfg && cfg->mano_asm_path ? cfg->mano_asm_path : "");
    return true;
}

static bool host_default_waveform_open(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const WaveTestConfig* cfg = userdata;
    *out                      = km_host_bool(cfg && cfg->waveform_open);
    return true;
}

static WaveTestHarness*
wave_harness_make(uint32_t w, uint32_t h, const char* preset, const char* mano_asm_path, bool wave_open) {
    WaveTestHarness* hns = calloc(1u, sizeof(*hns));
    if (!hns)
        return nullptr;
    if (!km_engine_init(&hns->eng, w, h, 99u)) {
        free(hns);
        return nullptr;
    }
    hns->cart = km_cartridge_create(&hns->eng);
    if (!hns->cart) {
        km_engine_free(&hns->eng);
        free(hns);
        return nullptr;
    }
    hns->canvas = simplogic_canvas_create(&hns->eng);
    if (!hns->canvas || !simplogic_canvas_register(hns->cart, hns->canvas)) {
        km_cartridge_destroy(hns->cart);
        simplogic_canvas_destroy(hns->canvas);
        km_engine_free(&hns->eng);
        free(hns);
        return nullptr;
    }
    hns->cfg.preset        = preset ? preset : "half-adder";
    hns->cfg.mano_asm_path = mano_asm_path ? mano_asm_path : "";
    hns->cfg.waveform_open = wave_open;
    register_libs(hns->cart);
    km_cartridge_define_native(hns->cart, "simplogic/read-file", host_read_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/default-preset", host_default_preset, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-mano-asm-path", host_default_mano_asm_path, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-waveform-open", host_default_waveform_open, &hns->cfg);
    hns->ok = true;
    return hns;
}

static void wave_harness_free(WaveTestHarness* hns) {
    if (!hns)
        return;
    km_cartridge_destroy(hns->cart);
    simplogic_canvas_destroy(hns->canvas);
    km_engine_free(&hns->eng);
    free(hns);
}

static KernelWaveHarness* kernel_harness_make(void) {
    KernelWaveHarness* kh = calloc(1u, sizeof(*kh));
    if (!kh)
        return nullptr;
    if (!km_engine_init(&kh->eng, 128u, 128u, 1u)) {
        free(kh);
        return nullptr;
    }
    kh->cart = km_cartridge_create(&kh->eng);
    if (!kh->cart) {
        km_engine_free(&kh->eng);
        free(kh);
        return nullptr;
    }
    kh->kernel = simplogic_kernel_vtable()->create(&kh->eng, nullptr);
    if (!kh->kernel) {
        km_cartridge_destroy(kh->cart);
        km_engine_free(&kh->eng);
        free(kh);
        return nullptr;
    }
    char err[256] = {};
    if (!simplogic_kernel_vtable()->register_scheme(kh->cart, kh->kernel, err, sizeof(err))) {
        simplogic_kernel_vtable()->destroy(kh->kernel);
        km_cartridge_destroy(kh->cart);
        km_engine_free(&kh->eng);
        free(kh);
        return nullptr;
    }
    kh->ok = true;
    return kh;
}

static void kernel_harness_free(KernelWaveHarness* kh) {
    if (!kh)
        return;
    simplogic_kernel_vtable()->destroy(kh->kernel);
    km_cartridge_destroy(kh->cart);
    km_engine_free(&kh->eng);
    free(kh);
}

#define SCOPED_WAVEFORM(var, cap, max_p) \
    SUMMA_TEST_SCOPED_VALUE(             \
        SimplogicWaveformPtr, var, simplogic_waveform_create((cap), (max_p)), simplogic_waveform_destroy)

#define SCOPED_WAVE_HARNESS(var, w, h, preset, asm_path, wave_open) \
    SUMMA_TEST_SCOPED_VALUE(                                        \
        WaveTestHarnessPtr, var, wave_harness_make((w), (h), (preset), (asm_path), (wave_open)), wave_harness_free)

#define SCOPED_KERNEL_HARNESS(var) \
    SUMMA_TEST_SCOPED_VALUE(KernelWaveHarnessPtr, var, kernel_harness_make(), kernel_harness_free)

static void eval_expect(KmCartridge* cart, const char* expr, const char* expected) {
    char out[4096] = {};
    char err[256]  = {};
    bool ok        = km_cartridge_eval(cart, expr, out, sizeof(out), err, sizeof(err));
    if (!ok) {
        fprintf(stderr, "eval error: %s\nexpr: %s\n", err, expr);
    }
    SUMMA_TEST_ASSERT(ok);
    if (ok && expected) {
        SUMMA_TEST_ASSERT_EQ_STR(expected, out);
    }
}

static void test_waveform_ring_buffer_wrap_and_zero_steady_state_allocs(void) {
    SCOPED_WAVEFORM(wf, 16u, 8u) {
        SUMMA_TEST_ASSERT(wf != nullptr);
        SUMMA_TEST_ASSERT_EQ(16, (int64_t)simplogic_waveform_capacity(wf));
        SUMMA_TEST_ASSERT_EQ(8, (int64_t)simplogic_waveform_probe_capacity(wf));

        int32_t bus4_nodes[4]   = {10, 11, 12, 13};
        int32_t bus12_nodes[12] = {20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
        int32_t p_clk           = simplogic_waveform_add_signal_probe(wf, "CLK", SIMPLOGIC_PROBE_SRC_CUSTOM, 1, 0);
        int32_t p_b4            = simplogic_waveform_add_bus_probe(wf, "NIB", 4u, bus4_nodes, nullptr);
        int32_t p_b12           = simplogic_waveform_add_bus_probe(wf, "ADDR", 12u, bus12_nodes, nullptr);
        int32_t p_b16           = simplogic_waveform_add_bus_probe(wf, "DATA", 16u, nullptr, nullptr);
        SUMMA_TEST_ASSERT(p_clk > 0 && p_b4 > 0 && p_b12 > 0 && p_b16 > 0);
        SUMMA_TEST_ASSERT_EQ(4, (int64_t)simplogic_waveform_probe_count(wf));

        uint64_t allocs_before = simplogic_waveform_alloc_count(wf);

        /* Record 5000 ticks (>300 ring wrap-arounds) with ZERO heap allocations */
        for (uint64_t t = 0u; t < 2500u; ++t) {
            uint16_t vals[4] = {
                (uint16_t)(t & 1u),
                (uint16_t)(t & 0xFFu), /* intentionally >4 bits to verify masking */
                (uint16_t)((t * 3u) & 0xFFFFu),
                (uint16_t)((t * 17u) & 0xFFFFu),
            };
            SUMMA_TEST_ASSERT(simplogic_waveform_record_tick(wf, t, vals, 4u));
        }
        for (uint64_t t = 2500u; t < 5000u; ++t) {
            SUMMA_TEST_ASSERT(simplogic_waveform_begin_tick(wf, t));
            SUMMA_TEST_ASSERT(simplogic_waveform_stage_value(wf, 0u, (uint16_t)(t & 1u)));
            SUMMA_TEST_ASSERT(simplogic_waveform_stage_value(wf, 1u, (uint16_t)(t & 0xFFu)));
            SUMMA_TEST_ASSERT(simplogic_waveform_stage_value(wf, 2u, (uint16_t)((t * 3u) & 0xFFFFu)));
            SUMMA_TEST_ASSERT(simplogic_waveform_stage_value(wf, 3u, (uint16_t)((t * 17u) & 0xFFFFu)));
            SUMMA_TEST_ASSERT(simplogic_waveform_commit_tick(wf));
        }

        /* Steady-state tick recording performed ZERO allocations */
        SUMMA_TEST_ASSERT_EQ((int64_t)allocs_before, (int64_t)simplogic_waveform_alloc_count(wf));
        SUMMA_TEST_ASSERT_EQ(16, (int64_t)simplogic_waveform_sample_count(wf));
        SUMMA_TEST_ASSERT_EQ(5000, (int64_t)simplogic_waveform_total_recorded(wf));

        uint64_t first_t = 0u, last_t = 0u;
        SUMMA_TEST_ASSERT(simplogic_waveform_first_tick(wf, &first_t));
        SUMMA_TEST_ASSERT(simplogic_waveform_last_tick(wf, &last_t));
        SUMMA_TEST_ASSERT_EQ(4984, (int64_t)first_t);
        SUMMA_TEST_ASSERT_EQ(4999, (int64_t)last_t);

        /* Evicted ticks return false; retained ticks return exact masked values */
        uint16_t val = 0u;
        SUMMA_TEST_ASSERT(!simplogic_waveform_sample_at_tick(wf, 0u, 4983u, &val));
        for (uint64_t t = 4984u; t <= 4999u; ++t) {
            SUMMA_TEST_ASSERT(simplogic_waveform_sample_at_tick(wf, 0u, t, &val));
            SUMMA_TEST_ASSERT_EQ((int64_t)(t & 1u), (int64_t)val);
            SUMMA_TEST_ASSERT(simplogic_waveform_sample_at_tick(wf, 1u, t, &val));
            SUMMA_TEST_ASSERT_EQ((int64_t)(t & 0xFu), (int64_t)val);
            SUMMA_TEST_ASSERT(simplogic_waveform_sample_at_tick(wf, 2u, t, &val));
            SUMMA_TEST_ASSERT_EQ((int64_t)((t * 3u) & 0x0FFFu), (int64_t)val);
            SUMMA_TEST_ASSERT(simplogic_waveform_sample_at_tick(wf, 3u, t, &val));
            SUMMA_TEST_ASSERT_EQ((int64_t)((t * 17u) & 0xFFFFu), (int64_t)val);
        }

        /* Pause / resume & clear without allocations */
        simplogic_waveform_set_paused(wf, true);
        SUMMA_TEST_ASSERT(simplogic_waveform_is_paused(wf));
        uint16_t dummy[4] = {1, 2, 3, 4};
        SUMMA_TEST_ASSERT(!simplogic_waveform_record_tick(wf, 5000u, dummy, 4u));
        SUMMA_TEST_ASSERT_EQ(5000, (int64_t)simplogic_waveform_total_recorded(wf));

        simplogic_waveform_set_paused(wf, false);
        SUMMA_TEST_ASSERT(simplogic_waveform_record_tick(wf, 5000u, dummy, 4u));
        SUMMA_TEST_ASSERT(simplogic_waveform_sample_at_tick(wf, 3u, 5000u, &val));
        SUMMA_TEST_ASSERT_EQ(4, (int64_t)val);

        /* Remove middle probe and verify remaining rows shift cleanly with 0 allocs */
        SUMMA_TEST_ASSERT(simplogic_waveform_remove_probe(wf, p_b4));
        SUMMA_TEST_ASSERT_EQ(3, (int64_t)simplogic_waveform_probe_count(wf));
        SUMMA_TEST_ASSERT_EQ(1, (int64_t)simplogic_waveform_find_probe_by_name(wf, "ADDR"));
        SUMMA_TEST_ASSERT(simplogic_waveform_sample_at_tick(wf, 1u, 5000u, &val));
        SUMMA_TEST_ASSERT_EQ(3, (int64_t)val);

        simplogic_waveform_clear_samples(wf);
        SUMMA_TEST_ASSERT_EQ(0, (int64_t)simplogic_waveform_sample_count(wf));
        SUMMA_TEST_ASSERT_EQ(3, (int64_t)simplogic_waveform_probe_count(wf));
        SUMMA_TEST_ASSERT_EQ((int64_t)allocs_before, (int64_t)simplogic_waveform_alloc_count(wf));
    }
}

static void test_waveform_signal_bus_sampling_and_radix_decoding(void) {
    /* 1. Multi-width BIN / OCT / HEX formatting */
    char buf[32] = {};
    simplogic_waveform_format_value(1u, 1u, SIMPLOGIC_WAVE_RADIX_BIN, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("1", buf);
    simplogic_waveform_format_value(0xAu, 4u, SIMPLOGIC_WAVE_RADIX_BIN, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("1010", buf);
    simplogic_waveform_format_value(0xAu, 4u, SIMPLOGIC_WAVE_RADIX_OCT, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("12", buf);
    simplogic_waveform_format_value(0xAu, 4u, SIMPLOGIC_WAVE_RADIX_HEX, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("A", buf);
    simplogic_waveform_format_value(0x105u, 12u, SIMPLOGIC_WAVE_RADIX_BIN, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("000100000101", buf);
    simplogic_waveform_format_value(0x105u, 12u, SIMPLOGIC_WAVE_RADIX_OCT, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("0405", buf);
    simplogic_waveform_format_value(0x105u, 12u, SIMPLOGIC_WAVE_RADIX_HEX, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("105", buf);
    simplogic_waveform_format_value(0x002Au, 16u, SIMPLOGIC_WAVE_RADIX_BIN, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("0000000000101010", buf);
    simplogic_waveform_format_value(0x002Au, 16u, SIMPLOGIC_WAVE_RADIX_OCT, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("000052", buf);
    simplogic_waveform_format_value(0x002Au, 16u, SIMPLOGIC_WAVE_RADIX_HEX, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("002A", buf);

    /* 2. Native C kernel Scheme bindings in (summa simplogic kernel) */
    SCOPED_KERNEL_HARNESS(kh) {
        SUMMA_TEST_ASSERT(kh != nullptr && kh->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(kh->cart, "(import (scheme base) (summa simplogic kernel))", err, sizeof(err)));

        /* Kernel half-adder starts with A=1(0), B=1(1), XOR=0(2), AND=1(3), SUM=0(4), CARRY=1(5) */
        uint64_t allocs_before = simplogic_waveform_alloc_count(simplogic_kernel_waveform(kh->kernel));
        eval_expect(kh->cart,
                    "(let* ((p-car (simplogic-waveform-add-signal! \"CARRY\" 5))\n"
                    "       (p-bus (simplogic-waveform-add-bus! \"HA\" '(4 5))))\n"
                    "  (simplogic-waveform-clear!)\n"
                    "  (simplogic-waveform-set-radix! \"HEX\")\n"
                    "  (simplogic-waveform-record-tick! 2)\n"
                    "  (let* ((t1 (simplogic-waveform-sample-count))\n"
                    "         (cv-hex (simplogic-waveform-cursor-values 2 \"HEX\"))\n"
                    "         (cv-oct (simplogic-waveform-cursor-values 2 \"OCT\"))\n"
                    "         (cv-bin (simplogic-waveform-cursor-values 2 \"BIN\")))\n"
                    "    (simplogic-waveform-pause! #t)\n"
                    "    (simplogic-step!)\n"
                    "    (let ((paused-cnt (simplogic-waveform-sample-count)))\n"
                    "      (simplogic-waveform-pause! #f)\n"
                    "      (simplogic-step!)\n"
                    "      (let ((resumed-cnt (simplogic-waveform-sample-count)))\n"
                    "        (simplogic-waveform-remove-probe! p-car)\n"
                    "        (and (> p-car 0) (> p-bus 0)\n"
                    "             (= t1 1) (= paused-cnt 1) (= resumed-cnt 2)\n"
                    "             (string=? (simplogic-waveform-radix) \"HEX\")\n"
                    "             (= (simplogic-waveform-sample-at p-bus 2) 2)\n"
                    "             (string=? (list-ref (list-ref cv-hex 1) 4) \"2\")\n"
                    "             (string=? (list-ref (list-ref cv-oct 1) 4) \"2\")\n"
                    "             (string=? (list-ref (list-ref cv-bin 1) 4) \"10\")\n"
                    "             (= (simplogic-waveform-probe-count) 1))))))",
                    "#t");
        SUMMA_TEST_ASSERT_EQ((int64_t)allocs_before,
                             (int64_t)simplogic_waveform_alloc_count(simplogic_kernel_waveform(kh->kernel)));
    }

    /* 3. Pure R7RS (simplogic kernel) waveform recorder + DRON sheet backward compatibility */
    SCOPED_WAVE_HARNESS(h, 128u, 128u, "half-adder", "", false) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let* ((c (preset-half-adder))\n"
                    "       (ns (circuit-nodes c))\n"
                    "       (a (node-id (list-ref ns 0)))\n"
                    "       (b (node-id (list-ref ns 1)))\n"
                    "       (sum (node-id (list-ref ns 4)))\n"
                    "       (cry (node-id (list-ref ns 5)))\n"
                    "       (w0 (wire-id (car (circuit-wires c))))\n"
                    "       (wf (make-waveform 4))\n"
                    "       (pa (waveform-add-signal! wf \"A\" a))\n"
                    "       (pw (waveform-add-wire! wf \"W0\" w0))\n"
                    "       (pout (waveform-add-bus! wf \"OUT\" (list sum cry))))\n"
                    "  ;; Record 6 ticks into capacity-4 ring -> wraps around keeping ticks 2..5\n"
                    "  (waveform-record-tick! wf c 0)\n"
                    "  (circuit-set-input! c b #t)\n"
                    "  (circuit-settle! c 8)\n"
                    "  (waveform-record-tick! wf c 1)\n"
                    "  (circuit-set-input! c a #f)\n"
                    "  (circuit-settle! c 8)\n"
                    "  (waveform-record-tick! wf c 2)\n"
                    "  (circuit-set-input! c b #f)\n"
                    "  (circuit-settle! c 8)\n"
                    "  (waveform-record-tick! wf c 3)\n"
                    "  (circuit-set-input! c a #t)\n"
                    "  (circuit-set-input! c b #t)\n"
                    "  (circuit-settle! c 8)\n"
                    "  (waveform-record-tick! wf c 4)\n"
                    "  (waveform-record-tick! wf c 5)\n"
                    "  (let* ((cv-bin (waveform-cursor-values wf 4 'bin))\n"
                    "         (cv-oct (waveform-cursor-values wf 4 'oct))\n"
                    "         (cv-hex (waveform-cursor-values wf 4 'hex))\n"
                    "         (dron-str (circuit->dron-string c \"compat-ha\"))\n"
                    "         (c2 (dron-string->circuit dron-str)))\n"
                    "    (and (waveform? wf)\n"
                    "         (= (waveform-capacity wf) 4)\n"
                    "         (= (waveform-sample-count wf) 4)\n"
                    "         (= (waveform-first-tick wf) 2)\n"
                    "         (= (waveform-last-tick wf) 5)\n"
                    "         (not (waveform-sample-at-tick wf pa 0))\n"
                    "         (= (waveform-sample-at-tick wf pa 2) 0)\n"
                    "         (= (waveform-sample-at-tick wf pa 4) 1)\n"
                    "         (= (waveform-sample-at-tick wf pw 4) 1)\n"
                    "         (= (waveform-sample-at-tick wf pout 4) 2)\n"
                    "         (string=? (list-ref (list-ref cv-bin 2) 4) \"10\")\n"
                    "         (string=? (list-ref (list-ref cv-oct 2) 4) \"2\")\n"
                    "         (string=? (list-ref (list-ref cv-hex 2) 4) \"2\")\n"
                    "         c2\n"
                    "         (= (circuit-node-count c2) (circuit-node-count c))\n"
                    "         (= (circuit-wire-count c2) (circuit-wire-count c)))))",
                    "#t");
    }
}

static void test_waveform_mano_live_trace_capture(void) {
    SCOPED_WAVE_HARNESS(h, 128u, 128u, "mano-computer", "", false) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic mano))", err, sizeof(err)));

        /* Run Mano 19 + 23 = 42 with auto-registered default probes (CLK, PC, AR, AC, IR, DR, BUS, HALT) */
        eval_expect(h->cart,
                    "(let* ((c (preset-mano-computer))\n"
                    "       (src (string-append\n"
                    "              \"        ORG 0\\n\"\n"
                    "              \"        LDA A\\n\"\n"
                    "              \"        ADD B\\n\"\n"
                    "              \"        STA C\\n\"\n"
                    "              \"        HLT\\n\"\n"
                    "              \"A,      DEC 19\\n\"\n"
                    "              \"B,      DEC 23\\n\"\n"
                    "              \"C,      DEC 0\\n\"\n"
                    "              \"        END\\n\"))\n"
                    "       (res (mano-load-program! c src))\n"
                    "       (wf (make-waveform 1024))\n"
                    "       (nprobes (mano-register-default-probes! wf c))\n"
                    "       (halted? (mano-run-until-halt! c 500 wf))\n"
                    "       (scnt (waveform-sample-count wf))\n"
                    "       (last-t (waveform-last-tick wf)))\n"
                    "  (define (probe-saw-value? name target)\n"
                    "    (let loop ((i 0))\n"
                    "      (cond ((>= i scnt) #f)\n"
                    "            ((equal? (waveform-sample-at-index wf name i) target) #t)\n"
                    "            (else (loop (+ i 1))))))\n"
                    "  (define (probe-distinct-count name)\n"
                    "    (let loop ((i 0) (seen '()))\n"
                    "      (if (>= i scnt)\n"
                    "          (length seen)\n"
                    "          (let ((v (waveform-sample-at-index wf name i)))\n"
                    "            (loop (+ i 1) (if (memv v seen) seen (cons v seen)))))))\n"
                    "  (let* ((cv-hex (waveform-cursor-values wf last-t 'hex))\n"
                    "         (cv-oct (waveform-cursor-values wf last-t 'oct))\n"
                    "         (cv-bin (waveform-cursor-values wf last-t 'bin))\n"
                    "         (names (map waveform-probe-name (waveform-probes wf))))\n"
                    "    (and (mano-asm-ok? res)\n"
                    "         halted?\n"
                    "         (= nprobes 8)\n"
                    "         (equal? names '(\"CLK\" \"PC\" \"AR\" \"AC\" \"IR\" \"DR\" \"BUS\" \"HALT\"))\n"
                    "         (> scnt 20)\n"
                    "         ;; CLK oscillates, PC advances 0..4, IR fetches LDA/ADD/STA/HLT, AC reaches 19 then 42\n"
                    "         (= (probe-distinct-count \"CLK\") 2)\n"
                    "         (probe-saw-value? \"PC\" 0)\n"
                    "         (probe-saw-value? \"PC\" 1)\n"
                    "         (probe-saw-value? \"PC\" 2)\n"
                    "         (probe-saw-value? \"PC\" 3)\n"
                    "         (probe-saw-value? \"IR\" #x2004)\n"
                    "         (probe-saw-value? \"IR\" #x1005)\n"
                    "         (probe-saw-value? \"IR\" #x3006)\n"
                    "         (probe-saw-value? \"IR\" #x7001)\n"
                    "         (probe-saw-value? \"AC\" 19)\n"
                    "         (probe-saw-value? \"AC\" 42)\n"
                    "         (> (probe-distinct-count \"BUS\") 3)\n"
                    "         (= (waveform-sample-at-index wf \"HALT\" 0) 0)\n"
                    "         (= (waveform-sample-at-tick wf \"HALT\" last-t) 1)\n"
                    "         (= (waveform-sample-at-tick wf \"AC\" last-t) 42)\n"
                    "         ;; Cursor decoded strings for AC (index 3 in probe list)\n"
                    "         (string=? (list-ref (list-ref cv-hex 3) 4) \"002A\")\n"
                    "         (string=? (list-ref (list-ref cv-oct 3) 4) \"000052\")\n"
                    "         (string=? (list-ref (list-ref cv-bin 3) 4) \"0000000000101010\"))))",
                    "#t");
    }
}

static void test_waveform_zoom_pan_cursor_and_probe_interaction(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(resolve_cartridge(cart_path, sizeof(cart_path)));

    SCOPED_WAVE_HARNESS(h, 1200u, 760u, "repeater-oscillator", "", false) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_file(h->cart, cart_path, err, sizeof(err)));
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));

        /* Initially closed for non-Mano preset; press 'W' (119) to open docked waveform view */
        eval_expect(h->cart, "wave-panel-open?", "#f");
        km_engine_inject_key(&h->eng, 119, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_key(&h->eng, 119, false);
        eval_expect(h->cart, "wave-panel-open?", "#t");

        /* Add node probe, wire probe, and 3-bit bus probe interactively */
        eval_expect(h->cart,
                    "(let* ((ns (circuit-nodes circuit))\n"
                    "       (ws (circuit-wires circuit))\n"
                    "       (tap1 (node-id (list-ref ns 4)))\n"
                    "       (tap2 (node-id (list-ref ns 5)))\n"
                    "       (out  (node-id (list-ref ns 6)))\n"
                    "       (w0   (wire-id (car ws))))\n"
                    "  (waveform-toggle-node-probe! tap1)\n"
                    "  (waveform-toggle-wire-probe! w0)\n"
                    "  (waveform-probe-bus-nodes! \"TAPS\" (list tap1 tap2 out))\n"
                    "  (= (list-ref (simplogic/wave-stats) 0) 3))",
                    "#t");

        SimplogicWaveform* wf            = simplogic_canvas_waveform(h->canvas);
        uint64_t           allocs_before = simplogic_waveform_alloc_count(wf);

        /* Step simulation 24 ticks and verify zero steady-state allocations in C waveform recorder */
        for (int f = 0; f < 24; ++f) {
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 0.25f, false, err, sizeof(err)));
        }
        SUMMA_TEST_ASSERT_EQ((int64_t)allocs_before, (int64_t)simplogic_waveform_alloc_count(wf));
        SUMMA_TEST_ASSERT(simplogic_waveform_sample_count(wf) >= 20u);

        /* Interactive scroll-wheel horizontal zoom inside waveform plot */
        double zoom_before = 0.0;
        char   out[256]    = {};
        SUMMA_TEST_ASSERT(km_cartridge_eval(h->cart, "wave-px-per-tick", out, sizeof(out), err, sizeof(err)));
        zoom_before = strtod(out, nullptr);

        km_engine_inject_mouse(&h->eng, 560.0f, 640.0f, -1, false);
        h->eng.input.scroll_y = 2.0f;
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        h->eng.input.scroll_y = 0.0f;
        SUMMA_TEST_ASSERT(km_cartridge_eval(h->cart, "wave-px-per-tick", out, sizeof(out), err, sizeof(err)));
        double zoom_after = strtod(out, nullptr);
        SUMMA_TEST_ASSERT(zoom_after > zoom_before);

        /* Interactive pan via right-drag inside waveform plot */
        eval_expect(h->cart, "(begin (waveform-set-scroll! 5.0) (= wave-scroll-tick 5.0))", "#t");
        km_engine_inject_mouse(&h->eng, 620.0f, 640.0f, KM_MOUSE_RIGHT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, 540.0f, 640.0f, KM_MOUSE_RIGHT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, 540.0f, 640.0f, KM_MOUSE_RIGHT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        eval_expect(h->cart, "(> wave-scroll-tick 5.0)", "#t");

        /* Interactive cursor click inside waveform plot + live decoded cursor readout */
        eval_expect(h->cart, "(begin (waveform-set-scroll! 0.0) (waveform-set-zoom! 20.0) #t)", "#t");
        /* Plot starts at wave-x(182) + gutter(196) = 378; x = 378 + 5*20 = 478 => tick 5 */
        km_engine_inject_mouse(&h->eng, 478.0f, 620.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, 478.0f, 620.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        eval_expect(h->cart,
                    "(and (= wave-cursor-tick 5.0)\n"
                    "     (not wave-follow-latest?)\n"
                    "     (= (length (simplogic/wave-cursor-values 5 \"BIN\")) 3)\n"
                    "     (= (string-length (list-ref (list-ref (simplogic/wave-cursor-values 5 \"BIN\") 2) 4)) 3))",
                    "#t");

        /* Interactive radix switch (BIN / OCT / HEX), pause/resume, and probe removal via gutter [x] */
        eval_expect(h->cart,
                    "(begin (simplogic/wave-set-radix! \"BIN\")\n"
                    "       (let ((r1 (simplogic/wave-radix)))\n"
                    "         (simplogic/wave-set-radix! \"OCT\")\n"
                    "         (let ((r2 (simplogic/wave-radix)))\n"
                    "           (simplogic/wave-set-radix! \"HEX\")\n"
                    "           (let ((r3 (simplogic/wave-radix)))\n"
                    "             (and (string=? r1 \"BIN\")\n"
                    "                  (string=? r2 \"OCT\")\n"
                    "                  (string=? r3 \"HEX\"))))))",
                    "#t");

        /* Click gutter [x] button on first trace row (x=182+10=192, y=wave-y(528)+44+10=582) -> removes probe */
        km_engine_inject_mouse(&h->eng, 192.0f, 582.0f, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, 192.0f, 582.0f, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        eval_expect(h->cart, "(= (list-ref (simplogic/wave-stats) 0) 2)", "#t");
    }
}

static uint32_t
count_non_bg_pixels(const KmFramebuffer* fb, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, KmColor bg) {
    uint32_t hits = 0u;
    for (uint32_t y = y0; y < y1; y += 2u) {
        for (uint32_t x = x0; x < x1; x += 2u) {
            KmColor p = km_fb_get_pixel(fb, x, y);
            if (p.r != bg.r || p.g != bg.g || p.b != bg.b)
                hits++;
        }
    }
    return hits;
}

static void test_waveform_headless_cartridge_rendering(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(resolve_cartridge(cart_path, sizeof(cart_path)));

    SCOPED_WAVE_HARNESS(h, 1200u, 760u, "mano-computer", "", true) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_file(h->cart, cart_path, err, sizeof(err)));

        /* Mano preset auto-registers 8 default probes and opens docked bottom waveform panel */
        eval_expect(h->cart,
                    "(and wave-panel-open?\n"
                    "     (= (list-ref (simplogic/wave-stats) 0) 8))",
                    "#t");

        SimplogicWaveform* wf            = simplogic_canvas_waveform(h->canvas);
        uint64_t           allocs_before = simplogic_waveform_alloc_count(wf);

        /* Step 30 frames to populate real Mano execution traces across CLK/PC/AR/AC/IR/DR/BUS/HALT */
        for (int f = 0; f < 30; ++f) {
            bool rasterize = (f == 29);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 0.25f, rasterize, err, sizeof(err)));
        }
        SUMMA_TEST_ASSERT_EQ((int64_t)allocs_before, (int64_t)simplogic_waveform_alloc_count(wf));
        SUMMA_TEST_ASSERT(simplogic_waveform_sample_count(wf) >= 25u);

        size_t draw_cmds_open = h->eng.draw.count;
        /* Waveform panel occupies y=528..752, x=182..972 */
        KmColor  panel_bg = km_color_rgba(14, 18, 28, 255);
        uint32_t hex_pix  = count_non_bg_pixels(&h->eng.fb, 186u, 532u, 968u, 748u, panel_bg);
        SUMMA_TEST_ASSERT(hex_pix > 200u);

        /* Switch radix to BIN and OCT and rasterize cleanly */
        eval_expect(h->cart, "(begin (simplogic/wave-set-radix! \"OCT\") (simplogic/wave-radix))", "\"OCT\"");
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        uint32_t oct_pix = count_non_bg_pixels(&h->eng.fb, 186u, 532u, 968u, 748u, panel_bg);
        SUMMA_TEST_ASSERT(oct_pix > 200u);

        eval_expect(h->cart, "(begin (simplogic/wave-set-radix! \"BIN\") (simplogic/wave-radix))", "\"BIN\"");
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        uint32_t bin_pix = count_non_bg_pixels(&h->eng.fb, 186u, 532u, 968u, 748u, panel_bg);
        SUMMA_TEST_ASSERT(bin_pix > 200u);

        /* Collapse waveform panel and verify bottom region transitions cleanly back to canvas */
        KmColor wave_hdr_open = km_fb_get_pixel(&h->eng.fb, 186u, 534u);
        eval_expect(h->cart, "(begin (waveform-set-visible! #f) wave-panel-open?)", "#f");
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        KmColor wave_hdr_closed = km_fb_get_pixel(&h->eng.fb, 186u, 534u);
        SUMMA_TEST_ASSERT(wave_hdr_open.r != wave_hdr_closed.r || wave_hdr_open.g != wave_hdr_closed.g ||
                          wave_hdr_open.b != wave_hdr_closed.b);
        SUMMA_TEST_ASSERT(draw_cmds_open > 200u);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("waveform", argc, argv);
    SUMMA_TEST_RUN(test_waveform_ring_buffer_wrap_and_zero_steady_state_allocs);
    SUMMA_TEST_RUN(test_waveform_signal_bus_sampling_and_radix_decoding);
    SUMMA_TEST_RUN(test_waveform_mano_live_trace_capture);
    SUMMA_TEST_RUN(test_waveform_zoom_pan_cursor_and_probe_interaction);
    SUMMA_TEST_RUN(test_waveform_headless_cartridge_rendering);
    return summa_test_end();
}
