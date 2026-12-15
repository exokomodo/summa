#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <unistd.h>

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
    bool         ok;
} SimplogicTestHarness;

typedef SimplogicTestHarness* SimplogicTestHarnessPtr;

static bool test_file_exists(const char* path) {
    if (!path || !*path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    fclose(f);
    return true;
}

static void test_register_libs(KmCartridge* cart) {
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

static bool test_resolve_cartridge(char* out, size_t out_cap) {
    const char* direct[] = {
        "simplogic/cartridges/simplogic/main.scm",
        "cartridges/simplogic/main.scm",
    };
    for (size_t i = 0; i < sizeof(direct) / sizeof(direct[0]); ++i) {
        if (test_file_exists(direct[i])) {
            snprintf(out, out_cap, "%.500s", direct[i]);
            return true;
        }
    }
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0; i < 2; ++i) {
        if (!env_dirs[i] || !*env_dirs[i])
            continue;
        snprintf(out, out_cap, "%.400s/_main/simplogic/cartridges/simplogic/main.scm", env_dirs[i]);
        if (test_file_exists(out))
            return true;
    }
    return false;
}

static bool test_write_file(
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
    size_t written = fwrite(argv[1].as.string, 1, len, f);
    int    rc      = fclose(f);
    *out           = km_host_bool(written == len && rc == 0);
    return true;
}

static bool
test_read_file(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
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
        snprintf(err_buf, err_cap, "simplogic/read-file out of memory");
        return false;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    *out   = km_host_string_take(buf);
    return true;
}

static bool test_default_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    (void)userdata;
    *out = km_host_string_dup("half-adder");
    return true;
}

static bool test_default_save_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const char* path = userdata ? (const char*)userdata : "circuit.logic";
    *out             = km_host_string_dup(path);
    return true;
}

static SimplogicTestHarness* harness_make(uint32_t w, uint32_t h, const char* save_path) {
    SimplogicTestHarness* hns = calloc(1, sizeof(*hns));
    if (!hns)
        return nullptr;
    if (!km_engine_init(&hns->eng, w, h, 42)) {
        free(hns);
        return nullptr;
    }
    hns->cart = km_cartridge_create(&hns->eng);
    if (!hns->cart) {
        km_engine_free(&hns->eng);
        free(hns);
        return nullptr;
    }
    test_register_libs(hns->cart);
    km_cartridge_define_native(hns->cart, "simplogic/write-file", test_write_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/read-file", test_read_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/default-preset", test_default_preset, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/default-save-path", test_default_save_path, (void*)save_path);
    hns->ok = true;
    return hns;
}

static void harness_free(SimplogicTestHarness* hns) {
    if (!hns)
        return;
    km_cartridge_destroy(hns->cart);
    km_engine_free(&hns->eng);
    free(hns);
}

#define SCOPED_HARNESS(var, w, h, save_path) \
    SUMMA_TEST_SCOPED_VALUE(SimplogicTestHarnessPtr, var, harness_make((w), (h), (save_path)), harness_free)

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

static void test_kernel_basic_gates_truth_tables(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let ()\n"
                    "  (define (eval-1 kind a)\n"
                    "    (let* ((c (make-circuit))\n"
                    "           (in (circuit-add-node! c 'INPUT 0 0))\n"
                    "           (g  (circuit-add-node! c kind 100 0))\n"
                    "           (o  (circuit-add-node! c 'OUTPUT 200 0)))\n"
                    "      (circuit-add-wire! c in 0 g 0)\n"
                    "      (circuit-add-wire! c g 0 o 0)\n"
                    "      (circuit-set-input! c in a)\n"
                    "      (circuit-tick! c)\n"
                    "      (circuit-node-output c o)))\n"
                    "  (define (eval-2 kind a b)\n"
                    "    (let* ((c (make-circuit))\n"
                    "           (i0 (circuit-add-node! c 'INPUT 0 0))\n"
                    "           (i1 (circuit-add-node! c 'INPUT 0 40))\n"
                    "           (g  (circuit-add-node! c kind 100 0))\n"
                    "           (o  (circuit-add-node! c 'OUTPUT 200 0)))\n"
                    "      (circuit-add-wire! c i0 0 g 0)\n"
                    "      (circuit-add-wire! c i1 0 g 1)\n"
                    "      (circuit-add-wire! c g 0 o 0)\n"
                    "      (circuit-set-input! c i0 a)\n"
                    "      (circuit-set-input! c i1 b)\n"
                    "      (circuit-tick! c)\n"
                    "      (circuit-node-output c o)))\n"
                    "  (define (row2 kind)\n"
                    "    (list (eval-2 kind #f #f)\n"
                    "          (eval-2 kind #f #t)\n"
                    "          (eval-2 kind #t #f)\n"
                    "          (eval-2 kind #t #t)))\n"
                    "  (and (equal? (list (eval-1 'NOT #f) (eval-1 'NOT #t)) '(#t #f))\n"
                    "       (equal? (list (eval-1 'BUFFER #f) (eval-1 'BUFFER #t)) '(#f #t))\n"
                    "       (equal? (row2 'AND)  '(#f #f #f #t))\n"
                    "       (equal? (row2 'OR)   '(#f #t #t #t))\n"
                    "       (equal? (row2 'NAND) '(#t #t #t #f))\n"
                    "       (equal? (row2 'NOR)  '(#t #f #f #f))\n"
                    "       (equal? (row2 'XOR)  '(#f #t #t #f))\n"
                    "       (equal? (row2 'XNOR) '(#t #f #f #t))))",
                    "#t");
    }
}

static void test_kernel_mux2_and_mux4(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (d0 (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (d1 (circuit-add-node! c 'INPUT 0 40))\n"
                    "       (sel (circuit-add-node! c 'INPUT 0 80))\n"
                    "       (mux (circuit-add-node! c 'MUX2 100 0))\n"
                    "       (out (circuit-add-node! c 'OUTPUT 200 0)))\n"
                    "  (circuit-add-wire! c d0 0 mux 0)\n"
                    "  (circuit-add-wire! c d1 0 mux 1)\n"
                    "  (circuit-add-wire! c sel 0 mux 2)\n"
                    "  (circuit-add-wire! c mux 0 out 0)\n"
                    "  (let loop ((a '(#f #t)) (ok #t))\n"
                    "    (if (null? a)\n"
                    "        ok\n"
                    "        (let loopb ((b '(#f #t)) (ok2 ok))\n"
                    "          (if (null? b)\n"
                    "              (loop (cdr a) ok2)\n"
                    "              (begin\n"
                    "                (circuit-set-input! c d0 (car a))\n"
                    "                (circuit-set-input! c d1 (car b))\n"
                    "                (circuit-set-input! c sel #f)\n"
                    "                (circuit-tick! c)\n"
                    "                (let ((r0 (boolean=? (circuit-node-output c out) (car a))))\n"
                    "                  (circuit-set-input! c sel #t)\n"
                    "                  (circuit-tick! c)\n"
                    "                  (let ((r1 (boolean=? (circuit-node-output c out) (car b))))\n"
                    "                    (loopb (cdr b) (and ok2 r0 r1))))))))))",
                    "#t");

        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (d0 (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (d1 (circuit-add-node! c 'INPUT 0 20))\n"
                    "       (d2 (circuit-add-node! c 'INPUT 0 40))\n"
                    "       (d3 (circuit-add-node! c 'INPUT 0 60))\n"
                    "       (s0 (circuit-add-node! c 'INPUT 0 80))\n"
                    "       (s1 (circuit-add-node! c 'INPUT 0 100))\n"
                    "       (mux (circuit-add-node! c 'MUX4 120 0))\n"
                    "       (out (circuit-add-node! c 'OUTPUT 240 0)))\n"
                    "  (circuit-add-wire! c d0 0 mux 0)\n"
                    "  (circuit-add-wire! c d1 0 mux 1)\n"
                    "  (circuit-add-wire! c d2 0 mux 2)\n"
                    "  (circuit-add-wire! c d3 0 mux 3)\n"
                    "  (circuit-add-wire! c s0 0 mux 4)\n"
                    "  (circuit-add-wire! c s1 0 mux 5)\n"
                    "  (circuit-add-wire! c mux 0 out 0)\n"
                    "  (let ((ds (list d0 d1 d2 d3)))\n"
                    "    (let loop ((idx 0) (ok #t))\n"
                    "      (if (= idx 4)\n"
                    "          ok\n"
                    "          (begin\n"
                    "            (for-each (lambda (i n) (circuit-set-input! c n (= i idx))) '(0 1 2 3) ds)\n"
                    "            (circuit-set-input! c s0 (= (modulo idx 2) 1))\n"
                    "            (circuit-set-input! c s1 (>= idx 2))\n"
                    "            (circuit-tick! c)\n"
                    "            (let ((y-high (circuit-node-output c out)))\n"
                    "              (circuit-set-input! c (list-ref ds idx) #f)\n"
                    "              (circuit-tick! c)\n"
                    "              (let ((y-low (not (circuit-node-output c out))))\n"
                    "                (loop (+ idx 1) (and ok y-high y-low)))))))))",
                    "#t");
    }
}

static void test_kernel_dec2_and_dec3(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (a0 (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (a1 (circuit-add-node! c 'INPUT 0 20))\n"
                    "       (en (circuit-add-node! c 'INPUT 0 40))\n"
                    "       (dec (circuit-add-node! c 'DEC2 100 0)))\n"
                    "  (circuit-add-wire! c a0 0 dec 0)\n"
                    "  (circuit-add-wire! c a1 0 dec 1)\n"
                    "  (circuit-add-wire! c en 0 dec 2)\n"
                    "  (circuit-set-input! c en #f)\n"
                    "  (circuit-set-input! c a0 #t)\n"
                    "  (circuit-tick! c)\n"
                    "  (let ((disabled-ok (equal? (circuit-node-outputs c dec) #(#f #f #f #f))))\n"
                    "    (circuit-set-input! c en #t)\n"
                    "    (let loop ((idx 0) (ok disabled-ok))\n"
                    "      (if (= idx 4)\n"
                    "          ok\n"
                    "          (begin\n"
                    "            (circuit-set-input! c a0 (= (modulo idx 2) 1))\n"
                    "            (circuit-set-input! c a1 (>= idx 2))\n"
                    "            (circuit-tick! c)\n"
                    "            (let* ((outs (circuit-node-outputs c dec))\n"
                    "                   (exp (vector (= idx 0) (= idx 1) (= idx 2) (= idx 3))))\n"
                    "              (loop (+ idx 1) (and ok (equal? outs exp)))))))))",
                    "#t");

        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (a0 (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (a1 (circuit-add-node! c 'INPUT 0 20))\n"
                    "       (a2 (circuit-add-node! c 'INPUT 0 40))\n"
                    "       (en (circuit-add-node! c 'INPUT 0 60))\n"
                    "       (dec (circuit-add-node! c 'DEC3 120 0)))\n"
                    "  (circuit-add-wire! c a0 0 dec 0)\n"
                    "  (circuit-add-wire! c a1 0 dec 1)\n"
                    "  (circuit-add-wire! c a2 0 dec 2)\n"
                    "  (circuit-add-wire! c en 0 dec 3)\n"
                    "  (circuit-set-input! c en #f)\n"
                    "  (circuit-set-input! c a2 #t)\n"
                    "  (circuit-tick! c)\n"
                    "  (let ((disabled-ok (equal? (circuit-node-outputs c dec) (make-vector 8 #f))))\n"
                    "    (circuit-set-input! c en #t)\n"
                    "    (let loop ((idx 0) (ok disabled-ok))\n"
                    "      (if (= idx 8)\n"
                    "          ok\n"
                    "          (begin\n"
                    "            (circuit-set-input! c a0 (= (modulo idx 2) 1))\n"
                    "            (circuit-set-input! c a1 (= (modulo (quotient idx 2) 2) 1))\n"
                    "            (circuit-set-input! c a2 (>= idx 4))\n"
                    "            (circuit-tick! c)\n"
                    "            (let ((outs (circuit-node-outputs c dec))\n"
                    "                  (exp (make-vector 8 #f)))\n"
                    "              (vector-set! exp idx #t)\n"
                    "              (loop (+ idx 1) (and ok (equal? outs exp)))))))))",
                    "#t");
    }
}

static void test_kernel_tick_delays_and_repeaters(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        /* 1. DELAY repeater with delay=4 shifts a 1-tick pulse across ticks 1..5 */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (in (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (dly (circuit-add-node! c 'DELAY 100 0))\n"
                    "       (out (circuit-add-node! c 'OUTPUT 200 0)))\n"
                    "  (circuit-set-node-delay! c dly 4)\n"
                    "  (circuit-add-wire! c in 0 dly 0)\n"
                    "  (circuit-add-wire! c dly 0 out 0)\n"
                    "  (circuit-set-input! c in #t)\n"
                    "  (let ((before (circuit-node-output c out)))\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((t1 (circuit-node-output c out)))\n"
                    "      (circuit-set-input! c in #f)\n"
                    "      (circuit-tick! c)\n"
                    "      (let ((t2 (circuit-node-output c out)))\n"
                    "        (circuit-tick! c)\n"
                    "        (let ((t3 (circuit-node-output c out)))\n"
                    "          (circuit-tick! c)\n"
                    "          (let ((t4 (circuit-node-output c out)))\n"
                    "            (circuit-tick! c)\n"
                    "            (let ((t5 (circuit-node-output c out)))\n"
                    "              (and (equal? (list before t1 t2 t3 t4 t5) '(#f #f #f #f #t #f))\n"
                    "                   (= (circuit-tick-count c) 5)))))))))",
                    "#t");

        /* 2. Delayed wire (delay=3) shifts a 1-tick pulse across ticks 1..4 */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (in (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (out (circuit-add-node! c 'OUTPUT 200 0))\n"
                    "       (w (circuit-add-wire! c in 0 out 0)))\n"
                    "  (circuit-set-wire-delay! c w 3)\n"
                    "  (circuit-set-input! c in #t)\n"
                    "  (circuit-tick! c)\n"
                    "  (let ((t1 (circuit-node-output c out)))\n"
                    "    (circuit-set-input! c in #f)\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((t2 (circuit-node-output c out)))\n"
                    "      (circuit-tick! c)\n"
                    "      (let ((t3 (circuit-node-output c out)))\n"
                    "        (circuit-tick! c)\n"
                    "        (let ((t4 (circuit-node-output c out)))\n"
                    "          (and (= (length (circuit-wire-pipeline c w)) 3)\n"
                    "               (equal? (list t1 t2 t3 t4) '(#f #f #t #f))))))))",
                    "#t");

        /* 3. Combined 1-tick gate + 3-tick wire = 4 ticks total */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (in (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (buf (circuit-add-node! c 'BUFFER 100 0))\n"
                    "       (out (circuit-add-node! c 'OUTPUT 200 0))\n"
                    "       (w1 (circuit-add-wire! c in 0 buf 0))\n"
                    "       (w2 (circuit-add-wire! c buf 0 out 0)))\n"
                    "  (circuit-set-wire-delay! c w2 3)\n"
                    "  (circuit-set-input! c in #t)\n"
                    "  (circuit-tick! c)\n"
                    "  (let ((t1 (circuit-node-output c out)))\n"
                    "    (circuit-set-input! c in #f)\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((t2 (circuit-node-output c out)))\n"
                    "      (circuit-tick! c)\n"
                    "      (let ((t3 (circuit-node-output c out)))\n"
                    "        (circuit-tick! c)\n"
                    "        (let ((t4 (circuit-node-output c out)))\n"
                    "          (circuit-tick! c)\n"
                    "          (let ((t5 (circuit-node-output c out)))\n"
                    "            (equal? (list t1 t2 t3 t4 t5) '(#f #f #f #t #f))))))))",
                    "#t");

        /* 4. CLOCK period=4 waveform over 8 ticks */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (clk (circuit-add-node! c 'CLOCK 0 0))\n"
                    "       (out (circuit-add-node! c 'OUTPUT 100 0)))\n"
                    "  (circuit-set-clock-period! c clk 4)\n"
                    "  (circuit-add-wire! c clk 0 out 0)\n"
                    "  (let loop ((i 0) (acc '()))\n"
                    "    (if (= i 8)\n"
                    "        (equal? (reverse acc) '(#f #t #t #f #f #t #t #f))\n"
                    "        (begin\n"
                    "          (circuit-tick! c)\n"
                    "          (loop (+ i 1) (cons (circuit-node-output c out) acc))))))",
                    "#t");
    }
}

static void test_kernel_oscillators_and_presets(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        /* 3-NOT delayed ring oscillator (delay=1) alternates cleanly without oscillation error */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (n1 (circuit-add-node! c 'NOT 0 0))\n"
                    "       (n2 (circuit-add-node! c 'NOT 100 0))\n"
                    "       (n3 (circuit-add-node! c 'NOT 200 0)))\n"
                    "  (circuit-add-wire! c n1 0 n2 0)\n"
                    "  (circuit-add-wire! c n2 0 n3 0)\n"
                    "  (circuit-add-wire! c n3 0 n1 0)\n"
                    "  (let ((init-osc (circuit-oscillating? c)))\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((t1 (circuit-node-output c n3)))\n"
                    "      (circuit-tick! c)\n"
                    "      (let ((t2 (circuit-node-output c n3)))\n"
                    "        (circuit-tick! c)\n"
                    "        (let ((t3 (circuit-node-output c n3)))\n"
                    "          (and (not init-osc)\n"
                    "               (not (circuit-oscillating? c))\n"
                    "               (equal? (list t1 t2 t3) '(#t #f #t))))))))",
                    "#t");

        /* Zero-delay combinational loop sets circuit-oscillating? */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (n1 (circuit-add-node! c 'NOT 0 0)))\n"
                    "  (circuit-set-node-delay! c n1 0)\n"
                    "  (circuit-add-wire! c n1 0 n1 0)\n"
                    "  (circuit-oscillating? c))",
                    "#t");

        /* Preset: Half Adder (A=#t, B=#f => SUM=#t, CARRY=#f; A=#t, B=#t => SUM=#f, CARRY=#t) */
        eval_expect(h->cart,
                    "(let* ((c (preset-half-adder))\n"
                    "       (ns (circuit-nodes c))\n"
                    "       (b (list-ref ns 1))\n"
                    "       (sum (list-ref ns 4))\n"
                    "       (cry (list-ref ns 5)))\n"
                    "  (let ((ok1 (and (circuit-node-output c (node-id sum))\n"
                    "                  (not (circuit-node-output c (node-id cry))))))\n"
                    "    (circuit-set-input! c (node-id b) #t)\n"
                    "    (circuit-settle! c 16)\n"
                    "    (and ok1\n"
                    "         (not (circuit-node-output c (node-id sum)))\n"
                    "         (circuit-node-output c (node-id cry)))))",
                    "#t");

        /* Preset: MUX4 & Decoder24 & SR Latch */
        eval_expect(h->cart,
                    "(let* ((cm (preset-mux4))\n"
                    "       (m-out (list-ref (circuit-nodes cm) 7))\n"
                    "       (cd (preset-decoder24))\n"
                    "       (d-y1 (list-ref (circuit-nodes cd) 5))\n"
                    "       (d-y2 (list-ref (circuit-nodes cd) 6))\n"
                    "       (cs (preset-sr-latch))\n"
                    "       (sr-s (list-ref (circuit-nodes cs) 1))\n"
                    "       (sr-q (list-ref (circuit-nodes cs) 4))\n"
                    "       (sr-qb (list-ref (circuit-nodes cs) 5)))\n"
                    "  (let ((mux-ok (circuit-node-output cm (node-id m-out)))\n"
                    "        (dec-ok (and (circuit-node-output cd (node-id d-y1))\n"
                    "                     (not (circuit-node-output cd (node-id d-y2)))))\n"
                    "        (sr-init (and (not (circuit-node-output cs (node-id sr-q)))\n"
                    "                      (circuit-node-output cs (node-id sr-qb)))))\n"
                    "    (circuit-set-input! cs (node-id sr-s) #t)\n"
                    "    (circuit-settle! cs 16)\n"
                    "    (circuit-set-input! cs (node-id sr-s) #f)\n"
                    "    (circuit-settle! cs 16)\n"
                    "    (and mux-ok dec-ok sr-init\n"
                    "         (circuit-node-output cs (node-id sr-q))\n"
                    "         (not (circuit-node-output cs (node-id sr-qb))))))",
                    "#t");

        /* Preset: Repeater Oscillator shifts pulse across TAP1 -> TAP2 -> OUT */
        eval_expect(h->cart,
                    "(let* ((c (preset-repeater-oscillator))\n"
                    "       (ns (circuit-nodes c))\n"
                    "       (tap1 (node-id (list-ref ns 4)))\n"
                    "       (tap2 (node-id (list-ref ns 5)))\n"
                    "       (out (node-id (list-ref ns 6))))\n"
                    "  (circuit-tick-n! c 1)\n"
                    "  (let ((s1 (and (circuit-node-output c tap1) (not (circuit-node-output c out)))))\n"
                    "    (circuit-tick-n! c 2)\n"
                    "    (let ((s3 (and (circuit-node-output c tap2) (not (circuit-node-output c out)))))\n"
                    "      (circuit-tick-n! c 4)\n"
                    "      (let ((s7 (circuit-node-output c out)))\n"
                    "        (and s1 s3 s7)))))",
                    "#t");
    }
}

static void test_kernel_undo_redo_and_sexp_roundtrip(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        eval_expect(
            h->cart,
            "(let* ((c (preset-half-adder))\n"
            "       (n0 (node-id (car (circuit-nodes c))))\n"
            "       (w0 (wire-id (car (circuit-wires c)))))\n"
            "  (circuit-set-wire-delay! c w0 3)\n"
            "  (circuit-set-wire-points! c w0 '((140.0 . 100.0) (180.0 . 100.0) (180.0 . 80.0) (240.0 . 80.0)))\n"
            "  (circuit-push-undo! c)\n"
            "  (circuit-set-input! c n0 #f)\n"
            "  (circuit-set-wire-delay! c w0 0)\n"
            "  (let ((after-edit (and (not (circuit-node-state c n0))\n"
            "                         (= (circuit-wire-delay c w0) 0))))\n"
            "    (circuit-undo! c)\n"
            "    (let ((after-undo (and (circuit-node-state c n0)\n"
            "                           (= (circuit-wire-delay c w0) 3))))\n"
            "      (circuit-redo! c)\n"
            "      (let ((after-redo (and (not (circuit-node-state c n0))\n"
            "                             (= (circuit-wire-delay c w0) 0))))\n"
            "        (circuit-undo! c)\n"
            "        (let* ((s (circuit->string c))\n"
            "               (c2 (string->circuit s))\n"
            "               (w2 (car (circuit-wires c2))))\n"
            "          (and after-edit after-undo after-redo\n"
            "               c2\n"
            "               (= (circuit-wire-delay c2 (wire-id w2)) 3)\n"
            "               (equal? (wire-points w2)\n"
            "                       '((140.0 . 100.0) (180.0 . 100.0) (180.0 . 80.0) (240.0 . 80.0)))\n"
            "               (circuit-node-state c2 n0)))))))",
            "#t");
    }
}

static void test_routing_strictly_orthogonal_and_handles(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        if (!km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic routing))", err, sizeof(err))) {
            fprintf(stderr, "load routing failed: %s\n", err);
            SUMMA_TEST_ASSERT(false);
        } else {

            eval_expect(h->cart,
                        "(and (not (wire-strictly-orthogonal? '((0.0 . 0.0) (40.0 . 40.0))))\n"
                        "     (not (wire-strictly-orthogonal? '((0.0 . 0.0))))\n"
                        "     (wire-strictly-orthogonal? '((0.0 . 0.0) (40.0 . 0.0) (40.0 . 60.0) (100.0 . 60.0))))",
                        "#t");

            eval_expect(h->cart,
                        "(let ((fwd (wire-auto-route 100.0 80.0 240.0 160.0 20.0))\n"
                        "      (back (wire-auto-route 240.0 80.0 100.0 80.0 20.0))\n"
                        "      (flat (wire-auto-route 100.0 80.0 240.0 80.0 20.0)))\n"
                        "  (and (wire-strictly-orthogonal? fwd)\n"
                        "       (wire-strictly-orthogonal? back)\n"
                        "       (wire-strictly-orthogonal? flat)\n"
                        "       (equal? (car back) '(240.0 . 80.0))\n"
                        "       (equal? (list-ref back (- (length back) 1)) '(100.0 . 80.0))\n"
                        "       (>= (length back) 4)))",
                        "#t");

            /* Horizontal handle moves ONLY Y; vertical handle moves ONLY X; endpoints & 90-deg invariant preserved */
            eval_expect(h->cart,
                        "(let* ((z (wire-auto-route 100.0 80.0 260.0 160.0 20.0))\n"
                        "       (hs (wire-segment-handles z))\n"
                        "       (h0 (list-ref hs 0))\n"
                        "       (h1 (list-ref hs 1))\n"
                        "       ;; Drag segment 0 (horizontal) vertically to Y=220\n"
                        "       (after-h (wire-drag-handle z (list-ref h0 0) 220.0 20.0))\n"
                        "       ;; Drag segment 1 (vertical) horizontally to X=200\n"
                        "       (after-v (wire-drag-handle z (list-ref h1 0) 200.0 20.0))\n"
                        "       ;; Move start & end pins after dragging\n"
                        "       (after-move (wire-update-endpoints after-h 120.0 100.0 300.0 180.0)))\n"
                        "  (and (eq? (list-ref h0 1) 'horizontal)\n"
                        "       (eq? (list-ref h1 1) 'vertical)\n"
                        "       (wire-strictly-orthogonal? after-h)\n"
                        "       (wire-strictly-orthogonal? after-v)\n"
                        "       (wire-strictly-orthogonal? after-move)\n"
                        "       ;; Start & end pin anchors stayed intact\n"
                        "       (equal? (car after-h) '(100.0 . 80.0))\n"
                        "       (equal? (car after-v) '(100.0 . 80.0))\n"
                        "       ;; Vertical handle shifted segment X to 200.0\n"
                        "       (= (car (list-ref after-v 1)) 200.0)\n"
                        "       (= (car (list-ref after-v 2)) 200.0)\n"
                        "       ;; Horizontal handle shifted segment Y to 220.0 without shifting X\n"
                        "       (= (cdr (list-ref after-h 1)) 220.0)\n"
                        "       (= (car (list-ref after-h 1)) 100.0)\n"
                        "       ;; Updated endpoints attached cleanly\n"
                        "       (equal? (car after-move) '(120.0 . 100.0))\n"
                        "       (equal? (list-ref after-move (- (length after-move) 1)) '(300.0 . 180.0))))",
                        "#t");
        }
    }
}

static void test_cartridge_headless_interaction_and_png(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(test_resolve_cartridge(cart_path, sizeof(cart_path)));

    char logic_path[128] = {};
    char png_path[128]   = {};
    snprintf(logic_path, sizeof(logic_path), "/tmp/simplogic_test_%ld.logic", (long)getpid());
    snprintf(png_path, sizeof(png_path), "/tmp/simplogic_test_%ld.png", (long)getpid());
    remove(logic_path);
    remove(png_path);

    SCOPED_HARNESS(h, 1000, 700, logic_path) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        char out[256] = {};
        if (!km_cartridge_load_file(h->cart, cart_path, err, sizeof(err))) {
            fprintf(stderr, "load cartridge failed: %s\n", err);
            SUMMA_TEST_ASSERT(false);
        } else {
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));

            const SummaDron* st_nodes = km_engine_get_state(&h->eng, "nodes");
            const SummaDron* st_wires = km_engine_get_state(&h->eng, "wires");
            const SummaDron* st_ortho = km_engine_get_state(&h->eng, "all-wires-orthogonal");
            SUMMA_TEST_ASSERT(st_nodes != nullptr && st_wires != nullptr && st_ortho != nullptr);
            if (!st_nodes || !st_wires || !st_ortho) {
                continue;
            }
            SUMMA_TEST_ASSERT_EQ(6, st_nodes->as.integer);
            SUMMA_TEST_ASSERT_EQ(6, st_wires->as.integer);
            SUMMA_TEST_ASSERT(st_ortho->as.boolean);

            /* 1. Drag-and-drop gate from palette card #0 (INPUT at x~52, y~49) onto canvas (500, 360) */
            km_engine_inject_mouse(&h->eng, 52.0f, 49.0f, KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, 500.0f, 360.0f, KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, 500.0f, 360.0f, KM_MOUSE_LEFT, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            SUMMA_TEST_ASSERT_EQ(7, km_engine_get_state(&h->eng, "nodes")->as.integer);

            /* 2. Undo removing the newly dropped node */
            eval_expect(h->cart, "(circuit-undo! circuit)", "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            SUMMA_TEST_ASSERT_EQ(6, km_engine_get_state(&h->eng, "nodes")->as.integer);

            /* 3. Click INPUT node A at its screen center to toggle A from #t -> #f (SUM turns #f) */
            SUMMA_TEST_ASSERT(km_cartridge_eval(h->cart,
                                                "(let ((n (car (circuit-nodes circuit))))\n"
                                                "  (list (+ (world->screen-x (node-x n)) (* 40.0 cam-zoom))\n"
                                                "        (+ (world->screen-y (node-y n)) (* 20.0 cam-zoom))))",
                                                out,
                                                sizeof(out),
                                                err,
                                                sizeof(err)));
            double ax = 0.0, ay = 0.0;
            SUMMA_TEST_ASSERT(sscanf(out, "(%lf %lf)", &ax, &ay) == 2);
            km_engine_inject_mouse(&h->eng, (float)ax, (float)ay, KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, (float)ax, (float)ay, KM_MOUSE_LEFT, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            eval_expect(h->cart, "(node-state (car (circuit-nodes circuit)))", "#f");

            /* 4. Drag a wire segment handle via mouse events and verify 90-degree invariant */
            SUMMA_TEST_ASSERT(km_cartridge_eval(h->cart,
                                                "(let* ((w (car (circuit-wires circuit)))\n"
                                                "       (hs (wire-segment-handles (wire-points w)))\n"
                                                "       (h0 (car hs)))\n"
                                                "  (list (world->screen-x (list-ref h0 2))\n"
                                                "        (world->screen-y (list-ref h0 3))))",
                                                out,
                                                sizeof(out),
                                                err,
                                                sizeof(err)));
            double hx = 0.0, hy = 0.0;
            SUMMA_TEST_ASSERT(sscanf(out, "(%lf %lf)", &hx, &hy) == 2);
            km_engine_inject_mouse(&h->eng, (float)hx, (float)hy, KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, (float)hx, (float)(hy + 40.0), KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, (float)hx, (float)(hy + 40.0), KM_MOUSE_LEFT, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_engine_get_state(&h->eng, "all-wires-orthogonal")->as.boolean);

            /* 5. Scroll wheel zoom inside canvas */
            double zoom_before = km_engine_get_state(&h->eng, "zoom")->as.floating;
            km_engine_inject_mouse(&h->eng, 500.0f, 350.0f, -1, false);
            h->eng.input.scroll_y = 2.0f;
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            double zoom_after = km_engine_get_state(&h->eng, "zoom")->as.floating;
            SUMMA_TEST_ASSERT(zoom_after > zoom_before);

            /* 6. Save/Load roundtrip preserving wire geometry */
            eval_expect(
                h->cart,
                "(begin (save-circuit!) (circuit-clear! circuit) (load-circuit!) (length (circuit-nodes circuit)))",
                "6");
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_engine_get_state(&h->eng, "all-wires-orthogonal")->as.boolean);

            /* 7. Rasterized PNG verification */
            SUMMA_TEST_ASSERT(km_png_write_file(&h->eng.fb, png_path));
            FILE* pf = fopen(png_path, "rb");
            SUMMA_TEST_ASSERT(pf != nullptr);
            if (pf) {
                unsigned char sig[8] = {};
                SUMMA_TEST_ASSERT(fread(sig, 1, 8, pf) == 8);
                SUMMA_TEST_ASSERT(sig[0] == 137 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G');
                fclose(pf);
            }
            /* Canvas center area contains both background and rendered circuit geometry (non-uniform pixels) */
            KmColor c0   = km_fb_get_pixel(&h->eng.fb, 185, 12);
            bool    diff = false;
            for (uint32_t y = 80; y < 620 && !diff; y += 10) {
                for (uint32_t x = 220; x < 740; x += 10) {
                    KmColor cp = km_fb_get_pixel(&h->eng.fb, x, y);
                    if (cp.r != c0.r || cp.g != c0.g || cp.b != c0.b) {
                        diff = true;
                        break;
                    }
                }
            }
            SUMMA_TEST_ASSERT(diff);
        }
    }

    remove(logic_path);
    remove(png_path);
}

int main(int argc, char** argv) {
    summa_test_begin("simplogic", argc, argv);
    SUMMA_TEST_RUN(test_kernel_basic_gates_truth_tables);
    SUMMA_TEST_RUN(test_kernel_mux2_and_mux4);
    SUMMA_TEST_RUN(test_kernel_dec2_and_dec3);
    SUMMA_TEST_RUN(test_kernel_tick_delays_and_repeaters);
    SUMMA_TEST_RUN(test_kernel_oscillators_and_presets);
    SUMMA_TEST_RUN(test_kernel_undo_redo_and_sexp_roundtrip);
    SUMMA_TEST_RUN(test_routing_strictly_orthogonal_and_handles);
    SUMMA_TEST_RUN(test_cartridge_headless_interaction_and_png);
    return summa_test_end();
}
