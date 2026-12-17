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
    const char* save_path;
    const char* part_path;
    const char* ic_path;
} IcTestConfig;

typedef struct {
    KmEngine                eng;
    KmCartridge*            cart;
    SimplogicCanvasContext* canvas;
    IcTestConfig            cfg;
    bool                    ok;
} IcTestHarness;

typedef IcTestHarness* IcTestHarnessPtr;

static void free_dron_val(SummaDron v) {
    summa_dron_free(&v);
}

typedef char* OwnedCStr;

static void free_cstr(OwnedCStr p) {
    free(p);
}

#define SCOPED_DRON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDron, var, init, free_dron_val)
#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(OwnedCStr, var, init, free_cstr)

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

static bool host_write_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/write-file expects (path content)");
        return false;
    }
    FILE* f = fopen(argv[0].as.string, "wb");
    if (!f) {
        *out = km_host_bool(false);
        return true;
    }
    size_t len     = strlen(argv[1].as.string);
    size_t written = fwrite(argv[1].as.string, 1u, len, f);
    int    rc      = fclose(f);
    *out           = km_host_bool(written == len && rc == 0);
    return true;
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
    if (n != (size_t)sz) {
        free(buf);
        *out = km_host_bool(false);
        return true;
    }
    buf[n] = '\0';
    *out   = km_host_string_take(buf);
    return true;
}

static bool host_format_dron(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 1 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/format-dron expects (dron-text)");
        return false;
    }
    SummaDronResult parsed = summa_dron_parse_cstr(argv[0].as.string);
    if (!parsed.ok) {
        *out = km_host_bool(false);
        return true;
    }
    SummaDronBytesResult fmt = summa_dron_format_text(&parsed.value, true);
    summa_dron_free(&parsed.value);
    if (!fmt.ok || !fmt.buffer.data) {
        summa_dron_buffer_free(&fmt.buffer);
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_string_dup((const char*)fmt.buffer.data);
    summa_dron_buffer_free(&fmt.buffer);
    return true;
}

static bool host_default_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const IcTestConfig* cfg = userdata;
    *out                    = km_host_string_dup(cfg && cfg->preset ? cfg->preset : "half-adder");
    return true;
}

static bool host_default_save_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const IcTestConfig* cfg = userdata;
    *out                    = km_host_string_dup(cfg && cfg->save_path ? cfg->save_path : "sheet.dron");
    return true;
}

static bool host_default_part_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const IcTestConfig* cfg = userdata;
    *out                    = km_host_string_dup(cfg && cfg->part_path ? cfg->part_path : "part.dron");
    return true;
}

static bool host_default_ic_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const IcTestConfig* cfg = userdata;
    *out                    = km_host_string_dup(cfg && cfg->ic_path ? cfg->ic_path : "part.dron");
    return true;
}

static IcTestHarness*
ic_harness_make(uint32_t w, uint32_t h, const char* preset, const char* save_path, const char* ic_path) {
    IcTestHarness* hns = calloc(1u, sizeof(*hns));
    if (!hns)
        return nullptr;
    if (!km_engine_init(&hns->eng, w, h, 77u)) {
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
    hns->cfg.preset    = preset ? preset : "half-adder";
    hns->cfg.save_path = save_path ? save_path : "sheet.dron";
    hns->cfg.part_path = ic_path ? ic_path : "part.dron";
    hns->cfg.ic_path   = ic_path ? ic_path : "part.dron";
    register_libs(hns->cart);
    km_cartridge_define_native(hns->cart, "simplogic/write-file", host_write_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/read-file", host_read_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/format-dron", host_format_dron, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/default-preset", host_default_preset, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-save-path", host_default_save_path, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-part-path", host_default_part_path, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-ic-path", host_default_ic_path, &hns->cfg);
    hns->ok = true;
    return hns;
}

static void ic_harness_free(IcTestHarness* hns) {
    if (!hns)
        return;
    km_cartridge_destroy(hns->cart);
    simplogic_canvas_destroy(hns->canvas);
    km_engine_free(&hns->eng);
    free(hns);
}

#define SCOPED_IC_HARNESS(var, w, h, preset, save_p, ic_p) \
    SUMMA_TEST_SCOPED_VALUE(                               \
        IcTestHarnessPtr, var, ic_harness_make((w), (h), (preset), (save_p), (ic_p)), ic_harness_free)

static char* read_entire_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return nullptr;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(buf);
        return nullptr;
    }
    buf[n] = '\0';
    return buf;
}

static bool write_entire_file(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    if (!f)
        return false;
    size_t len = strlen(text);
    size_t n   = fwrite(text, 1u, len, f);
    int    rc  = fclose(f);
    return n == len && rc == 0;
}

static void make_tmp_path(char* out, size_t cap, const char* tag) {
    const char* dir = getenv("TEST_TMPDIR");
    if (!dir || !*dir)
        dir = "/tmp";
    snprintf(out, cap, "%.300s/simplogic_ic_%s_%ld.dron", dir, tag, (long)getpid());
}

static void eval_expect(KmCartridge* cart, const char* expr, const char* expected) {
    char out[2048] = {};
    char err[512]  = {};
    bool ok        = km_cartridge_eval(cart, expr, out, sizeof(out), err, sizeof(err));
    if (!ok) {
        fprintf(stderr, "eval error: %s\nexpr: %s\n", err, expr);
    }
    SUMMA_TEST_ASSERT(ok);
    SUMMA_TEST_ASSERT_EQ_STR(expected, out);
}

/* ── Test 1: Package DRON sheet & Nested 2x Half-Adder -> Full-Adder IC ──── */

static void test_ic_package_from_dron_sheet_and_nested_full_adder(void) {
    SUMMA_TEST_ASSERT(fabs(simplogic_canvas_ic_height(2, 2) - 80.0) < 1e-6);
    SUMMA_TEST_ASSERT(fabs(simplogic_canvas_ic_height(3, 2) - 100.0) < 1e-6);
    SUMMA_TEST_ASSERT(fabs(simplogic_canvas_ic_height(0, 0) - 60.0) < 1e-6);

    SCOPED_IC_HARNESS(h, 640, 480, "half-adder", nullptr, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart,
                                   "(import (scheme base) (simplogic kernel) (simplogic routing) (simplogic ic))",
                                   err,
                                   sizeof(err)));

        eval_expect(
            h->cart,
            "(let* ((ha-sheet (preset-half-adder))\n"
            "       (ha-dron (circuit->dron-string ha-sheet \"HALF-ADDER\"))\n"
            "       (ha-def (package-dron-as-ic ha-dron))\n"
            "       (fa-sheet (make-circuit))\n"
            "       (fa-a (circuit-add-node! fa-sheet 'INPUT 40.0 40.0 \"A\"))\n"
            "       (fa-b (circuit-add-node! fa-sheet 'INPUT 40.0 120.0 \"B\"))\n"
            "       (fa-cin (circuit-add-node! fa-sheet 'INPUT 40.0 220.0 \"CIN\"))\n"
            "       (ha1 (circuit-add-ic-node! fa-sheet ha-def 200.0 40.0 \"HA1\"))\n"
            "       (ha2 (circuit-add-ic-node! fa-sheet ha-def 440.0 40.0 \"HA2\"))\n"
            "       (og (circuit-add-node! fa-sheet 'OR 680.0 140.0 \"OR\"))\n"
            "       (fa-sum (circuit-add-node! fa-sheet 'OUTPUT 860.0 60.0 \"SUM\"))\n"
            "       (fa-cout (circuit-add-node! fa-sheet 'OUTPUT 860.0 160.0 \"COUT\")))\n"
            "  (define (w! c s fp d tp)\n"
            "    (let* ((sn (circuit-find-node c s))\n"
            "           (dn (circuit-find-node c d))\n"
            "           (sx (if (eq? (node-kind sn) 'IC) (+ (node-x sn) (ic-node-width)) (+ (node-x sn) 80.0)))\n"
            "           (sy (if (eq? (node-kind sn) 'IC) (+ (node-y sn) (cdr (ic-out-pin-local fp)))\n"
            "                   (+ (node-y sn) (if (eq? (node-kind sn) 'OR) 40.0 20.0))))\n"
            "           (dx (node-x dn))\n"
            "           (dy (if (eq? (node-kind dn) 'IC) (+ (node-y dn) (cdr (ic-in-pin-local tp)))\n"
            "                   (+ (node-y dn) (if (eq? (node-kind dn) 'OR) (if (= tp 0) 20.0 60.0) 20.0)))))\n"
            "      (circuit-add-wire! c s fp d tp (wire-auto-route sx sy dx dy 20.0))))\n"
            "  (w! fa-sheet fa-a 0 ha1 0)\n"
            "  (w! fa-sheet fa-b 0 ha1 1)\n"
            "  (w! fa-sheet ha1 0 ha2 0)\n"
            "  (w! fa-sheet fa-cin 0 ha2 1)\n"
            "  (w! fa-sheet ha1 1 og 0)\n"
            "  (w! fa-sheet ha2 1 og 1)\n"
            "  (w! fa-sheet ha2 0 fa-sum 0)\n"
            "  (w! fa-sheet og 0 fa-cout 0)\n"
            "  (let* ((fa-def (package-circuit-as-ic fa-sheet \"FULL-ADDER\"))\n"
            "         (top (make-circuit))\n"
            "         (ta (circuit-add-node! top 'INPUT 40.0 40.0 \"A\"))\n"
            "         (tb (circuit-add-node! top 'INPUT 40.0 120.0 \"B\"))\n"
            "         (tc (circuit-add-node! top 'INPUT 40.0 200.0 \"CIN\"))\n"
            "         (fa (circuit-add-ic-node! top fa-def 220.0 40.0 \"FA1\"))\n"
            "         (tsum (circuit-add-node! top 'OUTPUT 480.0 60.0 \"SUM\"))\n"
            "         (tcout (circuit-add-node! top 'OUTPUT 480.0 140.0 \"COUT\")))\n"
            "    (w! top ta 0 fa 0)\n"
            "    (w! top tb 0 fa 1)\n"
            "    (w! top tc 0 fa 2)\n"
            "    (w! top fa 0 tsum 0)\n"
            "    (w! top fa 1 tcout 0)\n"
            "    (define (check-row a b cin exp-s exp-c)\n"
            "      (circuit-set-input! top ta a)\n"
            "      (circuit-set-input! top tb b)\n"
            "      (circuit-set-input! top tc cin)\n"
            "      (circuit-settle! top 16)\n"
            "      (and (boolean=? (circuit-node-output top tsum) exp-s)\n"
            "           (boolean=? (circuit-node-output top tcout) exp-c)\n"
            "           (boolean=? (circuit-node-output top fa 0) exp-s)\n"
            "           (boolean=? (circuit-node-output top fa 1) exp-c)))\n"
            "    (let* ((fa-live (circuit-ic-node-live-circuit top fa))\n"
            "           (ha1-live (circuit-ic-node-live-circuit fa-live ha1))\n"
            "           (ha2-live (circuit-ic-node-live-circuit fa-live ha2)))\n"
            "      (and (ic-def? ha-def)\n"
            "           (equal? (ic-def-input-names ha-def) '(\"A\" \"B\"))\n"
            "           (equal? (ic-def-output-names ha-def) '(\"SUM\" \"CARRY\"))\n"
            "           (ic-def? fa-def)\n"
            "           (equal? (ic-def-input-names fa-def) '(\"A\" \"B\" \"CIN\"))\n"
            "           (equal? (ic-def-output-names fa-def) '(\"SUM\" \"COUT\"))\n"
            "           (equal? (ic-node-dims 3 2) '(160.0 . 100.0))\n"
            "           (circuit-all-wires-orthogonal? top)\n"
            "           (circuit-all-wires-orthogonal? fa-live)\n"
            "           (circuit-all-wires-orthogonal? ha1-live)\n"
            "           (circuit-all-wires-orthogonal? ha2-live)\n"
            "           (check-row #f #f #f #f #f)\n"
            "           (check-row #f #f #t #t #f)\n"
            "           (check-row #f #t #f #t #f)\n"
            "           (check-row #f #t #t #f #t)\n"
            "           (check-row #t #f #f #t #f)\n"
            "           (check-row #t #f #t #f #t)\n"
            "           (check-row #t #t #f #f #t)\n"
            "           (check-row #t #t #t #t #t)))))",
            "#t");
    }
}

/* ── Test 2: Independent Per-Instance Stateful DFF IC Simulation + Waveform ─ */

static void test_ic_independent_per_instance_stateful_dff_simulation(void) {
    /* Verify C kernel DFF primitive rising-edge capture as well */
    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 128, 128, 1u));
    SimplogicKernelState* kst = simplogic_kernel_vtable()->create(&eng, nullptr);
    SUMMA_TEST_ASSERT(kst != nullptr);
    if (kst) {
        int32_t d_in   = simplogic_kernel_add_gate(kst, "INPUT", 20.0f, 20.0f);
        int32_t clk_in = simplogic_kernel_add_gate(kst, "INPUT", 20.0f, 60.0f);
        int32_t dff    = simplogic_kernel_add_gate(kst, "DFF", 120.0f, 20.0f);
        SUMMA_TEST_ASSERT(simplogic_kernel_connect(kst, d_in, dff, 0u));
        SUMMA_TEST_ASSERT(simplogic_kernel_connect(kst, clk_in, dff, 1u));
        SUMMA_TEST_ASSERT(!simplogic_kernel_gate_output(kst, dff));
        simplogic_kernel_set_input(kst, d_in, true);
        simplogic_kernel_set_input(kst, clk_in, true); /* rising edge latches true */
        SUMMA_TEST_ASSERT(simplogic_kernel_gate_output(kst, dff));
        simplogic_kernel_set_input(kst, d_in, false); /* CLK stays high -> no new rising edge */
        SUMMA_TEST_ASSERT(simplogic_kernel_gate_output(kst, dff));
        simplogic_kernel_set_input(kst, clk_in, false);
        SUMMA_TEST_ASSERT(simplogic_kernel_gate_output(kst, dff));
        simplogic_kernel_set_input(kst, clk_in, true); /* rising edge latches false */
        SUMMA_TEST_ASSERT(!simplogic_kernel_gate_output(kst, dff));
        simplogic_kernel_vtable()->destroy(kst);
    }
    km_engine_free(&eng);

    /* Verify two independent stateful DFF-based IC instances + waveform probing */
    SCOPED_IC_HARNESS(h, 640, 480, "half-adder", nullptr, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic ic))", err, sizeof(err)));

        eval_expect(
            h->cart,
            "(let* ((tff-def (make-ic-toggle-ff))\n"
            "       (reg-def (make-ic-dff-reg))\n"
            "       (c (make-circuit))\n"
            "       ;; Two independent T-FF IC instances\n"
            "       (clk1 (circuit-add-node! c 'INPUT 40.0 40.0 \"CLK1\"))\n"
            "       (clk2 (circuit-add-node! c 'INPUT 40.0 160.0 \"CLK2\"))\n"
            "       (t1 (circuit-add-ic-node! c tff-def 200.0 20.0 \"TFF1\"))\n"
            "       (t2 (circuit-add-ic-node! c tff-def 200.0 140.0 \"TFF2\"))\n"
            "       ;; Two independent DFF-REG IC instances\n"
            "       (d1 (circuit-add-node! c 'INPUT 40.0 280.0 \"D1\"))\n"
            "       (d2 (circuit-add-node! c 'INPUT 40.0 380.0 \"D2\"))\n"
            "       (r1 (circuit-add-ic-node! c reg-def 200.0 260.0 \"REG1\"))\n"
            "       (r2 (circuit-add-ic-node! c reg-def 200.0 360.0 \"REG2\"))\n"
            "       (wf (make-waveform 64))\n"
            "       (p-t1 (waveform-add-signal! wf \"T1.Q\" t1 0))\n"
            "       (p-t2 (waveform-add-signal! wf \"T2.Q\" t2 0))\n"
            "       (p-bus (waveform-add-bus! wf \"STATE\" (list (cons t1 0) (cons t2 0) (cons r1 0) (cons r2 0)))))\n"
            "  (circuit-add-wire! c clk1 0 t1 0)\n"
            "  (circuit-add-wire! c clk2 0 t2 0)\n"
            "  (circuit-add-wire! c d1 0 r1 0)\n"
            "  (circuit-add-wire! c clk1 0 r1 1)\n"
            "  (circuit-add-wire! c d2 0 r2 0)\n"
            "  (circuit-add-wire! c clk2 0 r2 1)\n"
            "  (waveform-record-tick! wf c)\n"
            "  ;; Initial state: all Q=#f, Q~=#t\n"
            "  (let ((init-ok (and (not (circuit-node-output c t1 0))\n"
            "                      (circuit-node-output c t1 1)\n"
            "                      (not (circuit-node-output c t2 0))\n"
            "                      (not (circuit-node-output c r1 0))\n"
            "                      (not (circuit-node-output c r2 0)))))\n"
            "    ;; Pulse CLK1 only with D1=#t, D2=#t -> T1 & R1 change, T2 & R2 stay #f!\n"
            "    (circuit-set-input! c d1 #t)\n"
            "    (circuit-set-input! c d2 #t)\n"
            "    (circuit-set-input! c clk1 #t)\n"
            "    (circuit-tick! c)\n"
            "    (waveform-record-tick! wf c)\n"
            "    (let ((s1-ok (and (circuit-node-output c t1 0)\n"
            "                      (not (circuit-node-output c t2 0))\n"
            "                      (circuit-node-output c r1 0)\n"
            "                      (not (circuit-node-output c r2 0)))))\n"
            "      ;; Drop CLK1, raise CLK2 -> T2 & R2 update while T1 & R1 hold!\n"
            "      (circuit-set-input! c clk1 #f)\n"
            "      (circuit-set-input! c clk2 #t)\n"
            "      (circuit-tick! c)\n"
            "      (waveform-record-tick! wf c)\n"
            "      (let ((s2-ok (and (circuit-node-output c t1 0)\n"
            "                        (circuit-node-output c t2 0)\n"
            "                        (circuit-node-output c r1 0)\n"
            "                        (circuit-node-output c r2 0))))\n"
            "        ;; Second rising edge on CLK1 with D1=#f -> T1 toggles back to #f, R1 latches #f, T2/R2 stay "
            "#t!\n"
            "        (circuit-set-input! c d1 #f)\n"
            "        (circuit-set-input! c clk1 #t)\n"
            "        (circuit-tick! c)\n"
            "        (waveform-record-tick! wf c)\n"
            "        (let ((s3-ok (and (not (circuit-node-output c t1 0))\n"
            "                          (circuit-node-output c t2 0)\n"
            "                          (not (circuit-node-output c r1 0))\n"
            "                          (circuit-node-output c r2 0))))\n"
            "          (and init-ok s1-ok s2-ok s3-ok\n"
            "               (= (waveform-sample-at-tick wf p-t1 0) 0)\n"
            "               (= (waveform-sample-at-tick wf p-t1 1) 1)\n"
            "               (= (waveform-sample-at-tick wf p-t2 1) 0)\n"
            "               (= (waveform-sample-at-tick wf p-t2 2) 1)\n"
            "               (= (waveform-sample-at-tick wf p-t1 3) 0)\n"
            "               (= (waveform-sample-at-tick wf p-bus 0) 0)\n"
            "               (= (waveform-sample-at-tick wf p-bus 1) 5)\n"
            "               (= (waveform-sample-at-tick wf p-bus 2) 15)\n"
            "               (= (waveform-sample-at-tick wf p-bus 3) 10)))))))",
            "#t");
    }
}

/* ── Test 3: In-Place Selection Packaging + Wire Reconnection + Undo/Redo ── */

static void test_ic_in_place_selection_packaging_and_undo_redo(void) {
    SCOPED_IC_HARNESS(h, 640, 480, "half-adder", nullptr, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic routing))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let* ((c (preset-half-adder))\n"
                    "       (ns (circuit-nodes c))\n"
                    "       (a (node-id (list-ref ns 0)))\n"
                    "       (b (node-id (list-ref ns 1)))\n"
                    "       (xg (node-id (list-ref ns 2)))\n"
                    "       (ag (node-id (list-ref ns 3)))\n"
                    "       (sum (node-id (list-ref ns 4)))\n"
                    "       (cry (node-id (list-ref ns 5))))\n"
                    "  ;; Make all wires orthogonal before packaging\n"
                    "  (for-each (lambda (w)\n"
                    "              (let* ((sn (circuit-find-node c (wire-from-node w)))\n"
                    "                     (dn (circuit-find-node c (wire-to-node w)))\n"
                    "                     (pts (wire-auto-route (+ (node-x sn) 80.0) (+ (node-y sn) 20.0)\n"
                    "                                           (node-x dn) (+ (node-y dn) 20.0) 20.0)))\n"
                    "                (circuit-set-wire-points! c (wire-id w) pts)))\n"
                    "            (circuit-wires c))\n"
                    "  (define (check-ha-tt)\n"
                    "    (let ((check (lambda (va vb es ec)\n"
                    "                   (circuit-set-input! c a va)\n"
                    "                   (circuit-set-input! c b vb)\n"
                    "                   (circuit-settle! c 16)\n"
                    "                   (and (boolean=? (circuit-node-output c sum) es)\n"
                    "                        (boolean=? (circuit-node-output c cry) ec)))))\n"
                    "      (and (check #f #f #f #f)\n"
                    "           (check #f #t #t #f)\n"
                    "           (check #t #f #t #f)\n"
                    "           (check #t #t #f #t))))\n"
                    "  ;; Package ONLY {SUM-XOR, CARRY-AND} in-place -> single IC with 2 grouped inputs & 2 outputs\n"
                    "  (let ((ic-id (circuit-package-selection-in-place! c (list xg ag) \"HA-PKG\")))\n"
                    "    (let ((pkg-ok (and ic-id\n"
                    "                       (= (circuit-node-count c) 5)\n"
                    "                       (= (circuit-wire-count c) 4)\n"
                    "                       (eq? (circuit-node-kind c ic-id) 'IC)\n"
                    "                       (equal? (circuit-ic-node-def-name c ic-id) \"HA-PKG\")\n"
                    "                       (equal? (circuit-ic-node-input-names c ic-id) '(\"A\" \"B\"))\n"
                    "                       (equal? (circuit-ic-node-output-names c ic-id) '(\"SUM\" \"CARRY\"))\n"
                    "                       (circuit-all-wires-orthogonal? c)\n"
                    "                       (check-ha-tt))))\n"
                    "      ;; Undo restores original 6 nodes & 6 wires & truth table\n"
                    "      (let* ((undo-rc (circuit-undo! c))\n"
                    "             (undo-ok (and undo-rc\n"
                    "                           (= (circuit-node-count c) 6)\n"
                    "                           (= (circuit-wire-count c) 6)\n"
                    "                           (not (circuit-find-node c ic-id))\n"
                    "                           (circuit-find-node c xg)\n"
                    "                           (circuit-find-node c ag)\n"
                    "                           (check-ha-tt)))\n"
                    "             ;; Redo re-applies packaged IC & reconnected orthogonal wires\n"
                    "             (redo-rc (circuit-redo! c))\n"
                    "             (redo-ok (and redo-rc\n"
                    "                           (= (circuit-node-count c) 5)\n"
                    "                           (= (circuit-wire-count c) 4)\n"
                    "                           (eq? (circuit-node-kind c ic-id) 'IC)\n"
                    "                           (circuit-all-wires-orthogonal? c)\n"
                    "                           (check-ha-tt))))\n"
                    "        (and pkg-ok undo-ok redo-ok)))))",
                    "#t");
    }
}

/* ── Test 4: Cyclic IC Inclusion Rejection ───────────────────────────────── */

static void test_ic_cyclic_inclusion_rejection(void) {
    SCOPED_IC_HARNESS(h, 640, 480, "half-adder", nullptr, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic ic))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let* ((ha (make-ic-half-adder))\n"
                    "       ;; Direct self-inclusion: circuit containing HALF-ADDER packaged as \"HALF-ADDER\"\n"
                    "       (c-self (make-circuit))\n"
                    "       (s-a (circuit-add-node! c-self 'INPUT 40.0 40.0 \"A\"))\n"
                    "       (s-b (circuit-add-node! c-self 'INPUT 40.0 100.0 \"B\"))\n"
                    "       (s-ic (circuit-add-ic-node! c-self ha 200.0 40.0 \"HA\"))\n"
                    "       (s-o (circuit-add-node! c-self 'OUTPUT 440.0 40.0 \"S\"))\n"
                    "       (_ (circuit-add-wire! c-self s-a 0 s-ic 0))\n"
                    "       (_ (circuit-add-wire! c-self s-b 0 s-ic 1))\n"
                    "       (_ (circuit-add-wire! c-self s-ic 0 s-o 0))\n"
                    "       (direct-rej (not (package-circuit-as-ic c-self \"HALF-ADDER\")))\n"
                    "       ;; Indirect mutual cycle: A uses B, and B is redefined to use A\n"
                    "       (c-reg (make-circuit))\n"
                    "       (def-b-init (package-circuit-as-ic (preset-half-adder) \"MOD-B\"))\n"
                    "       (_ (circuit-register-ic-def! c-reg def-b-init))\n"
                    "       (c-a (make-circuit))\n"
                    "       (ca-in (circuit-add-node! c-a 'INPUT 40.0 40.0 \"X\"))\n"
                    "       (ca-b (circuit-add-ic-node! c-a def-b-init 200.0 40.0 \"B1\"))\n"
                    "       (ca-out (circuit-add-node! c-a 'OUTPUT 440.0 40.0 \"Y\"))\n"
                    "       (_ (circuit-add-wire! c-a ca-in 0 ca-b 0))\n"
                    "       (_ (circuit-add-wire! c-a ca-b 0 ca-out 0))\n"
                    "       (def-a (package-circuit-as-ic c-a \"MOD-A\"))\n"
                    "       (reg-a-ok (and (circuit-register-ic-def! c-reg def-a) #t))\n"
                    "       ;; Now craft MOD-B' referencing MOD-A -> mutual cycle MOD-A <-> MOD-B\n"
                    "       (c-b-bad (make-circuit))\n"
                    "       (cb-in (circuit-add-node! c-b-bad 'INPUT 40.0 40.0 \"X\"))\n"
                    "       (cb-a (circuit-add-ic-node! c-b-bad def-a 200.0 40.0 \"A1\"))\n"
                    "       (cb-out (circuit-add-node! c-b-bad 'OUTPUT 440.0 40.0 \"Y\"))\n"
                    "       (_ (circuit-add-wire! c-b-bad cb-in 0 cb-a 0))\n"
                    "       (_ (circuit-add-wire! c-b-bad cb-a 0 cb-out 0))\n"
                    "       (def-b-bad (make-ic-def \"MOD-B\" '(\"X\") '(\"Y\") c-b-bad (list cb-in) (list cb-out)))\n"
                    "       (indirect-rej (not (circuit-register-ic-def! c-reg def-b-bad)))\n"
                    "       ;; Crafted cyclic DRON sheet must also be rejected cleanly by dron-string->circuit\n"
                    "       (cyclic-dron\n"
                    "         (string-append\n"
                    "           \"^simplogic/sheet { :version 1 :name \\\"cyc\\\" :tick 0 :next-id 5 \"\n"
                    "           \":ic-defs ( { :name \\\"LOOP\\\" :in-names (\\\"A\\\") :out-names (\\\"Y\\\") \"\n"
                    "           \":in-node-ids (1) :out-node-ids (3) \"\n"
                    "           \":sheet ^simplogic/sheet { :version 1 :name \\\"LOOP\\\" :tick 0 :next-id 5 \"\n"
                    "           \":nodes ( { :id 1 :kind :INPUT :x 40.0 :y 40.0 :label \\\"A\\\" :delay 0 "
                    ":clock-period 4 :state #f :inputs () :outputs (#f) :pipeline () } \"\n"
                    "           \"{ :id 2 :kind :IC :x 200.0 :y 40.0 :label \\\"L1\\\" :delay 0 :clock-period 4 "
                    ":state #f :ic-name \\\"LOOP\\\" :in-names (\\\"A\\\") :out-names (\\\"Y\\\") :in-node-ids (1) "
                    ":out-node-ids (3) :inputs (#f) :outputs (#f) :pipeline () } \"\n"
                    "           \"{ :id 3 :kind :OUTPUT :x 420.0 :y 40.0 :label \\\"Y\\\" :delay 0 :clock-period 4 "
                    ":state #f :inputs (#f) :outputs () :pipeline () } ) \"\n"
                    "           \":wires () } } ) :nodes () :wires () }\"))\n"
                    "       (dron-cyc-rej (not (dron-string->circuit cyclic-dron))))\n"
                    "  (and direct-rej reg-a-ok indirect-rej dron-cyc-rej (not (circuit-has-ic-cycle? c-reg))))",
                    "#t");
    }
}

/* ── Test 5: DRON Round-Trip Persistence & Backward Compatibility ────────── */

static void test_ic_dron_roundtrip_persistence_and_backward_compat(void) {
    char tmp_path[512] = {};
    make_tmp_path(tmp_path, sizeof(tmp_path), "roundtrip");

    SCOPED_IC_HARNESS(h, 640, 480, "half-adder", tmp_path, tmp_path) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic ic))", err, sizeof(err)));

        char expr[4096] = {};
        snprintf(expr,
                 sizeof(expr),
                 "(let* ((fa-def (make-ic-full-adder))\n"
                 "       (reg-def (make-ic-dff-reg))\n"
                 "       (c (make-circuit))\n"
                 "       (a (circuit-add-node! c 'INPUT 40.0 40.0 \"A\"))\n"
                 "       (b (circuit-add-node! c 'INPUT 40.0 100.0 \"B\"))\n"
                 "       (cin (circuit-add-node! c 'INPUT 40.0 160.0 \"CIN\"))\n"
                 "       (fa (circuit-add-ic-node! c fa-def 220.0 40.0 \"FA1\"))\n"
                 "       (d1 (circuit-add-node! c 'INPUT 40.0 260.0 \"D1\"))\n"
                 "       (clk1 (circuit-add-node! c 'INPUT 40.0 320.0 \"CLK1\"))\n"
                 "       (r1 (circuit-add-ic-node! c reg-def 220.0 260.0 \"REG1\"))\n"
                 "       (r2 (circuit-add-ic-node! c reg-def 220.0 380.0 \"REG2\")))\n"
                 "  (circuit-add-wire! c a 0 fa 0)\n"
                 "  (circuit-add-wire! c b 0 fa 1)\n"
                 "  (circuit-add-wire! c cin 0 fa 2)\n"
                 "  (circuit-add-wire! c d1 0 r1 0)\n"
                 "  (circuit-add-wire! c clk1 0 r1 1)\n"
                 "  ;; Drive FA: 1+1+1 -> SUM=1, COUT=1; Latch REG1=1 while REG2 stays 0\n"
                 "  (circuit-set-input! c a #t)\n"
                 "  (circuit-set-input! c b #t)\n"
                 "  (circuit-set-input! c cin #t)\n"
                 "  (circuit-set-input! c d1 #t)\n"
                 "  (circuit-set-input! c clk1 #t)\n"
                 "  (circuit-tick! c)\n"
                 "  (let* ((dron-str (circuit->dron-string c \"ic-persist-test\"))\n"
                 "         (wrote? (simplogic/write-file \"%s\" dron-str))\n"
                 "         (c2 (dron-string->circuit dron-str))\n"
                 "         ;; Legacy DRON sheet without :ic-defs or :IC nodes\n"
                 "         (legacy-str (circuit->dron-string (preset-half-adder) \"legacy\"))\n"
                 "         (legacy-c (dron-string->circuit legacy-str)))\n"
                 "    (and wrote? c2 legacy-c\n"
                 "         (= (circuit-node-count c2) (circuit-node-count c))\n"
                 "         (= (circuit-wire-count c2) (circuit-wire-count c))\n"
                 "         (circuit-find-ic-def c2 \"FULL-ADDER\")\n"
                 "         (circuit-find-ic-def c2 \"HALF-ADDER\")\n"
                 "         (circuit-find-ic-def c2 \"DFF-REG\")\n"
                 "         ;; State persisted cleanly across DRON round-trip!\n"
                 "         (circuit-node-output c2 fa 0)\n"
                 "         (circuit-node-output c2 fa 1)\n"
                 "         (circuit-node-output c2 r1 0)\n"
                 "         (not (circuit-node-output c2 r2 0))\n"
                 "         ;; Post-load simulation continues working cleanly\n"
                 "         (begin (circuit-set-input! c2 b #f) (circuit-settle! c2 8)\n"
                 "                (and (not (circuit-node-output c2 fa 0))\n"
                 "                     (circuit-node-output c2 fa 1)))\n"
                 "         ;; Legacy sheet backward compatibility\n"
                 "         (= (circuit-node-count legacy-c) 6)\n"
                 "         (= (length (circuit-ic-defs legacy-c)) 0))))",
                 tmp_path);
        eval_expect(h->cart, expr, "#t");

        /* Validate emitted DRON file directly using C summa/dron parser */
        SCOPED_CSTR(dron_txt, read_entire_file(tmp_path)) {
            SUMMA_TEST_ASSERT(dron_txt != nullptr);
            if (dron_txt) {
                SummaDronResult r = summa_dron_parse_cstr(dron_txt);
                SUMMA_TEST_ASSERT(r.ok);
                SCOPED_DRON(parsed, r.value) {
                    SUMMA_TEST_ASSERT(parsed.type == SummaDronTagged);
                    SUMMA_TEST_ASSERT_EQ_STR("simplogic/sheet", parsed.as.tagged.tag);
                    const SummaDron* inner = parsed.as.tagged.inner;
                    SUMMA_TEST_ASSERT(inner != nullptr && inner->type == SummaDronMap);
                    const SummaDron* ic_defs = summa_dron_map_get_keyword(inner, "ic-defs");
                    SUMMA_TEST_ASSERT(ic_defs != nullptr && ic_defs->type == SummaDronList);
                    SUMMA_TEST_ASSERT(ic_defs->as.list.len >= 3u);
                }
            }
        }
    }
    unlink(tmp_path);
}

/* ── Test 6: Click-to-Inspect Drill-Down & Headless Cartridge Rendering ──── */

static void test_ic_drill_down_live_state_and_headless_cartridge_rendering(void) {
    char cart_path[512] = {};
    char ic_path[512]   = {};
    SUMMA_TEST_ASSERT(resolve_cartridge(cart_path, sizeof(cart_path)));
    make_tmp_path(ic_path, sizeof(ic_path), "import_src");

    SCOPED_IC_HARNESS(h, 1200, 760, "full-adder-ic", nullptr, ic_path) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        char out[512] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_file(h->cart, cart_path, err, sizeof(err)));

        /* Render root sheet with FULL-ADDER IC instance */
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(1u, simplogic_canvas_ic_node_count(h->canvas));
        SUMMA_TEST_ASSERT(h->eng.draw.count > 200u);
        const SummaDron* st_depth0 = km_engine_get_state(&h->eng, "drill-depth");
        const SummaDron* st_ortho0 = km_engine_get_state(&h->eng, "all-wires-orthogonal");
        SUMMA_TEST_ASSERT(st_depth0 != nullptr && st_depth0->as.integer == 0);
        SUMMA_TEST_ASSERT(st_ortho0 != nullptr && st_ortho0->as.boolean);

        /* Verify non-empty framebuffer pixels */
        size_t fb_bytes = (size_t)h->eng.fb.width * (size_t)h->eng.fb.height * 4u;
        size_t non_bg   = 0u;
        for (size_t i = 0u; i + 3u < fb_bytes; i += 4u) {
            if (h->eng.fb.pixels[i] != 14u || h->eng.fb.pixels[i + 1u] != 17u || h->eng.fb.pixels[i + 2u] != 24u) {
                non_bg++;
            }
        }
        SUMMA_TEST_ASSERT(non_bg > 5000u);

        /* Verify live inspect snapshot on FA1 (preset has A=1, B=0, CIN=1 => SUM=0, COUT=1) */
        eval_expect(h->cart,
                    "(let* ((fa-n (let loop ((ns (circuit-nodes circuit)))\n"
                    "               (if (eq? (node-kind (car ns)) 'IC) (car ns) (loop (cdr ns)))))\n"
                    "       (snap (circuit-ic-node-inspect-snapshot circuit (node-id fa-n))))\n"
                    "  (and snap\n"
                    "       (equal? (cdr (assq 'def-name snap)) \"FULL-ADDER\")\n"
                    "       (equal? (cdr (assq 'inputs snap)) '(#t #f #t))\n"
                    "       (equal? (cdr (assq 'outputs snap)) '(#f #t))\n"
                    "       (= (length (cdr (assq 'live-nodes snap))) 8)))",
                    "#t");

        /* Double-click FA1 on canvas to drill down into FULL-ADDER live internal schematic */
        SUMMA_TEST_ASSERT(
            km_cartridge_eval(h->cart,
                              "(let* ((fa-n (let loop ((ns (circuit-nodes circuit)))\n"
                              "               (if (eq? (node-kind (car ns)) 'IC) (car ns) (loop (cdr ns)))))\n"
                              "       (d (node-dims-of fa-n)))\n"
                              "  (list (world->screen-x (+ (node-x fa-n) (* 0.5 (car d))))\n"
                              "        (world->screen-y (+ (node-y fa-n) (* 0.5 (cdr d))))))",
                              out,
                              sizeof(out),
                              err,
                              sizeof(err)));
        double fx = 0.0, fy = 0.0;
        SUMMA_TEST_ASSERT(sscanf(out, "(%lf %lf)", &fx, &fy) == 2);

        /* First click */
        km_engine_inject_mouse(&h->eng, (float)fx, (float)fy, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, (float)fx, (float)fy, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        /* Second click within 0.40s -> drills into FA1! */
        km_engine_inject_mouse(&h->eng, (float)fx, (float)fy, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, (float)fx, (float)fy, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));

        SUMMA_TEST_ASSERT_EQ(1, km_engine_get_state(&h->eng, "drill-depth")->as.integer);
        SUMMA_TEST_ASSERT_EQ_STR("Sheet > FA1 (FULL-ADDER)",
                                 km_engine_get_state(&h->eng, "drill-breadcrumb")->as.slice.data);
        /* Inside FULL-ADDER live view there are 2 nested HALF-ADDER IC instances! */
        SUMMA_TEST_ASSERT_EQ(2u, simplogic_canvas_ic_node_count(h->canvas));

        /* Drill a 2nd level deeper into HA2 and verify live internal signals update when root input B toggles */
        eval_expect(h->cart,
                    "(let* ((vc (active-view-circuit))\n"
                    "       (ha2 (let loop ((ns (circuit-nodes vc)))\n"
                    "              (if (string=? (node-label (car ns)) \"HA2\") (car ns) (loop (cdr ns)))))\n"
                    "       (ok-drill (drill-into-ic! (node-id ha2)))\n"
                    "       (ha2-vc (active-view-circuit))\n"
                    "       (sum-before (circuit-node-output ha2-vc\n"
                    "                     (node-id (let loop ((ns (circuit-nodes ha2-vc)))\n"
                    "                                (if (string=? (node-label (car ns)) \"SUM\") (car ns) (loop (cdr "
                    "ns)))))))\n"
                    "       ;; Toggle root input B from #f -> #t (now A=1, B=1, CIN=1 => HA2.SUM becomes #t!)\n"
                    "       (root-b (let loop ((ns (circuit-nodes circuit)))\n"
                    "                 (if (string=? (node-label (car ns)) \"B\") (car ns) (loop (cdr ns))))))\n"
                    "  (circuit-set-input! circuit (node-id root-b) #t)\n"
                    "  (let ((sum-after (circuit-node-output ha2-vc\n"
                    "                     (node-id (let loop ((ns (circuit-nodes ha2-vc)))\n"
                    "                                (if (string=? (node-label (car ns)) \"SUM\") (car ns) (loop (cdr "
                    "ns))))))))\n"
                    "    (and ok-drill (= (drill-depth) 2)\n"
                    "         (string=? (drill-breadcrumb) \"Sheet > FA1 (FULL-ADDER) > HA2 (HALF-ADDER)\")\n"
                    "         (not sum-before)\n"
                    "         sum-after)))",
                    "#t");
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(0u, simplogic_canvas_ic_node_count(h->canvas));

        /* Click "< Back" button on canvas overlay twice to return to root sheet */
        SUMMA_TEST_ASSERT(km_cartridge_eval(
            h->cart,
            "(let ((r (drill-back-btn-rect))) (list (+ (list-ref r 0) 10.0) (+ (list-ref r 1) 10.0)))",
            out,
            sizeof(out),
            err,
            sizeof(err)));
        double bx = 0.0, by = 0.0;
        SUMMA_TEST_ASSERT(sscanf(out, "(%lf %lf)", &bx, &by) == 2);

        km_engine_inject_mouse(&h->eng, (float)bx, (float)by, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, (float)bx, (float)by, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(1, km_engine_get_state(&h->eng, "drill-depth")->as.integer);

        km_engine_inject_mouse(&h->eng, (float)bx, (float)by, KM_MOUSE_LEFT, true);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
        km_engine_inject_mouse(&h->eng, (float)bx, (float)by, KM_MOUSE_LEFT, false);
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(0, km_engine_get_state(&h->eng, "drill-depth")->as.integer);
        SUMMA_TEST_ASSERT_EQ(1u, simplogic_canvas_ic_node_count(h->canvas));

        /* Test Import IC from DRON file + placing multiple independent instances from palette */
        const char* inv_dron = "^simplogic/sheet {\n"
                               "  :version 1\n"
                               "  :name \"INV-BOX\"\n"
                               "  :tick 0\n"
                               "  :next-id 5\n"
                               "  :nodes (\n"
                               "    { :id 1 :kind :INPUT :x 40.0 :y 60.0 :label \"X\" :delay 0 :clock-period 4 :state "
                               "#f :inputs () :outputs (#f) :pipeline () }\n"
                               "    { :id 2 :kind :NOT :x 200.0 :y 60.0 :label \"N1\" :delay 0 :clock-period 4 :state "
                               "#f :inputs (#f) :outputs (#t) :pipeline () }\n"
                               "    { :id 3 :kind :OUTPUT :x 360.0 :y 60.0 :label \"Y\" :delay 0 :clock-period 4 "
                               ":state #f :inputs (#t) :outputs () :pipeline () }\n"
                               "  )\n"
                               "  :wires (\n"
                               "    { :id 4 :from-node 1 :from-pin 0 :to-node 2 :to-pin 0 :delay 0 :signal #f "
                               ":pipeline () :points ((120.0 80.0) (200.0 80.0)) }\n"
                               "    { :id 5 :from-node 2 :from-pin 0 :to-node 3 :to-pin 0 :delay 0 :signal #t "
                               ":pipeline () :points ((280.0 80.0) (360.0 80.0)) }\n"
                               "  )\n"
                               "}\n";
        SUMMA_TEST_ASSERT(write_entire_file(ic_path, inv_dron));

        eval_expect(h->cart,
                    "(let* ((def (import-ic-from-dron-file!))\n"
                    "       (id1 (place-ic-from-palette! \"INV-BOX\" 240.0 260.0 \"INV1\"))\n"
                    "       (id2 (place-ic-from-palette! \"INV-BOX\" 440.0 260.0 \"INV2\")))\n"
                    "  (and (ic-def? def)\n"
                    "       (string=? (ic-def-name def) \"INV-BOX\")\n"
                    "       (equal? (ic-def-input-names def) '(\"X\"))\n"
                    "       (equal? (ic-def-output-names def) '(\"Y\"))\n"
                    "       id1 id2 (not (= id1 id2))\n"
                    "       (circuit-node-output circuit id1 0)\n"
                    "       (circuit-node-output circuit id2 0)))",
                    "#t");
        SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ(3u, simplogic_canvas_ic_node_count(h->canvas));
    }
    unlink(ic_path);
}

int main(int argc, char** argv) {
    summa_test_begin("ic", argc, argv);
    SUMMA_TEST_RUN(test_ic_package_from_dron_sheet_and_nested_full_adder);
    SUMMA_TEST_RUN(test_ic_independent_per_instance_stateful_dff_simulation);
    SUMMA_TEST_RUN(test_ic_in_place_selection_packaging_and_undo_redo);
    SUMMA_TEST_RUN(test_ic_cyclic_inclusion_rejection);
    SUMMA_TEST_RUN(test_ic_dron_roundtrip_persistence_and_backward_compat);
    SUMMA_TEST_RUN(test_ic_drill_down_live_state_and_headless_cartridge_rendering);
    return summa_test_end();
}
