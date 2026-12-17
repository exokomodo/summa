#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <math.h>
#include <simplogic/simplogic_canvas.h>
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
    const char* rom_path;
    const char* mano_asm_path;
} SimplogicTestConfig;

typedef struct {
    KmEngine                eng;
    KmCartridge*            cart;
    SimplogicCanvasContext* canvas;
    SimplogicTestConfig     cfg;
    bool                    ok;
} SimplogicTestHarness;

typedef SimplogicTestHarness* SimplogicTestHarnessPtr;

static void free_dron_val(SummaDron v) {
    summa_dron_free(&v);
}

static void free_dron_buf(SummaDronBuffer b) {
    summa_dron_buffer_free(&b);
}

#define SCOPED_DRON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDron, var, init, free_dron_val)
#define SCOPED_DRON_BUF(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDronBuffer, var, init, free_dron_buf)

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

static bool test_read_binary_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 1 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/read-binary-file expects (path)");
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
    if (sz == 0) {
        fclose(f);
        *out = km_host_list_new(0);
        return true;
    }
    uint8_t* buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        snprintf(err_buf, err_cap, "simplogic/read-binary-file out of memory");
        return false;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    KmHostValue lv = km_host_list_new(n);
    for (size_t i = 0; i < n; ++i) {
        if (!km_host_list_push(&lv, km_host_int((int64_t)buf[i]))) {
            free(buf);
            km_host_value_free(&lv);
            snprintf(err_buf, err_cap, "simplogic/read-binary-file out of memory");
            return false;
        }
    }
    free(buf);
    *out = lv;
    return true;
}

static bool test_write_binary_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_LIST) {
        snprintf(err_buf, err_cap, "simplogic/write-binary-file expects (path byte-list)");
        return false;
    }
    const char* path  = argv[0].as.string;
    size_t      count = argv[1].as.list.count;
    uint8_t*    buf   = nullptr;
    if (count > 0) {
        buf = malloc(count);
        if (!buf) {
            snprintf(err_buf, err_cap, "simplogic/write-binary-file out of memory");
            return false;
        }
        for (size_t i = 0; i < count; ++i) {
            if (argv[1].as.list.items[i].kind != KM_HOST_INT) {
                free(buf);
                snprintf(err_buf, err_cap, "simplogic/write-binary-file expects integer bytes");
                return false;
            }
            buf[i] = (uint8_t)(argv[1].as.list.items[i].as.integer & 0xFF);
        }
    }
    FILE* f = fopen(path, "wb");
    if (!f) {
        free(buf);
        *out = km_host_bool(false);
        return true;
    }
    size_t written = count > 0 ? fwrite(buf, 1, count, f) : 0;
    int    rc      = fclose(f);
    free(buf);
    *out = km_host_bool(written == count && rc == 0);
    return true;
}

static bool test_format_dron(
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

static bool test_write_dron_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/write-dron-file expects (path dron-text)");
        return false;
    }
    SummaDronResult parsed = summa_dron_parse_cstr(argv[1].as.string);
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
    FILE* f = fopen(argv[0].as.string, "wb");
    if (!f) {
        summa_dron_buffer_free(&fmt.buffer);
        *out = km_host_bool(false);
        return true;
    }
    size_t written = fwrite(fmt.buffer.data, 1, fmt.buffer.len, f);
    bool   nl_ok   = fwrite("\n", 1, 1, f) == 1;
    int    rc      = fclose(f);
    bool   ok      = (written == fmt.buffer.len && nl_ok && rc == 0);
    summa_dron_buffer_free(&fmt.buffer);
    *out = km_host_bool(ok);
    return true;
}

static bool test_default_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicTestConfig* cfg = userdata;
    *out                           = km_host_string_dup(cfg && cfg->preset ? cfg->preset : "half-adder");
    return true;
}

static bool test_default_save_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicTestConfig* cfg = userdata;
    *out                           = km_host_string_dup(cfg && cfg->save_path ? cfg->save_path : "sheet.dron");
    return true;
}

static bool test_default_part_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicTestConfig* cfg = userdata;
    *out                           = km_host_string_dup(cfg && cfg->part_path ? cfg->part_path : "part.dron");
    return true;
}

static bool test_default_rom_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicTestConfig* cfg = userdata;
    *out                           = km_host_string_dup(cfg && cfg->rom_path ? cfg->rom_path : "program.bin");
    return true;
}

static bool test_default_mano_asm_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicTestConfig* cfg = userdata;
    *out                           = km_host_string_dup(cfg && cfg->mano_asm_path ? cfg->mano_asm_path : "");
    return true;
}

static SimplogicTestHarness* harness_make_full(
    uint32_t w, uint32_t h, const char* preset, const char* save_path, const char* part_path, const char* rom_path) {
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
    hns->canvas = simplogic_canvas_create(&hns->eng);
    if (!hns->canvas || !simplogic_canvas_register(hns->cart, hns->canvas)) {
        km_cartridge_destroy(hns->cart);
        simplogic_canvas_destroy(hns->canvas);
        km_engine_free(&hns->eng);
        free(hns);
        return nullptr;
    }
    hns->cfg.preset        = preset ? preset : "half-adder";
    hns->cfg.save_path     = save_path ? save_path : "sheet.dron";
    hns->cfg.part_path     = part_path ? part_path : "part.dron";
    hns->cfg.rom_path      = rom_path ? rom_path : "program.bin";
    hns->cfg.mano_asm_path = "";
    test_register_libs(hns->cart);
    km_cartridge_define_native(hns->cart, "simplogic/write-file", test_write_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/read-file", test_read_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/read-binary-file", test_read_binary_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/write-binary-file", test_write_binary_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/format-dron", test_format_dron, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/write-dron-file", test_write_dron_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/default-preset", test_default_preset, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-save-path", test_default_save_path, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-part-path", test_default_part_path, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-rom-path", test_default_rom_path, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-mano-asm-path", test_default_mano_asm_path, &hns->cfg);
    hns->ok = true;
    return hns;
}

static SimplogicTestHarness*
harness_make_ex(uint32_t w, uint32_t h, const char* preset, const char* save_path, const char* rom_path) {
    return harness_make_full(w, h, preset, save_path, "part.dron", rom_path);
}

static SimplogicTestHarness* harness_make(uint32_t w, uint32_t h, const char* save_path) {
    return harness_make_full(w, h, "half-adder", save_path, "part.dron", "program.bin");
}

static void harness_free(SimplogicTestHarness* hns) {
    if (!hns)
        return;
    km_cartridge_destroy(hns->cart);
    simplogic_canvas_destroy(hns->canvas);
    km_engine_free(&hns->eng);
    free(hns);
}

#define SCOPED_HARNESS(var, w, h, save_path) \
    SUMMA_TEST_SCOPED_VALUE(SimplogicTestHarnessPtr, var, harness_make((w), (h), (save_path)), harness_free)

#define SCOPED_HARNESS_EX(var, w, h, preset, save_path, rom_path) \
    SUMMA_TEST_SCOPED_VALUE(                                      \
        SimplogicTestHarnessPtr, var, harness_make_ex((w), (h), (preset), (save_path), (rom_path)), harness_free)

#define SCOPED_HARNESS_FULL(var, w, h, preset, save_path, part_path, rom_path)                           \
    SUMMA_TEST_SCOPED_VALUE(SimplogicTestHarnessPtr,                                                     \
                            var,                                                                         \
                            harness_make_full((w), (h), (preset), (save_path), (part_path), (rom_path)), \
                            harness_free)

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

static char* read_entire_test_file(const char* path) {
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
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

static void test_cartridge_headless_interaction_and_png(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(test_resolve_cartridge(cart_path, sizeof(cart_path)));

    char sheet_path[128] = {};
    char part_path[128]  = {};
    char png_path[128]   = {};
    snprintf(sheet_path, sizeof(sheet_path), "/tmp/simplogic_sheet_%ld.dron", (long)getpid());
    snprintf(part_path, sizeof(part_path), "/tmp/simplogic_part_%ld.dron", (long)getpid());
    snprintf(png_path, sizeof(png_path), "/tmp/simplogic_test_%ld.png", (long)getpid());
    remove(sheet_path);
    remove(part_path);
    remove(png_path);

    SCOPED_HARNESS_FULL(h, 1000, 700, "half-adder", sheet_path, part_path, nullptr) {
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

            /* 6. Save Sheet / Load Sheet DRON roundtrip + C summa/dron validation */
            eval_expect(
                h->cart,
                "(begin (save-circuit!) (circuit-clear! circuit) (load-circuit!) (length (circuit-nodes circuit)))",
                "6");
            char* saved_dron = read_entire_test_file(sheet_path);
            SUMMA_TEST_ASSERT(saved_dron != nullptr);
            if (saved_dron) {
                SummaDronResult r = summa_dron_parse_cstr(saved_dron);
                SUMMA_TEST_ASSERT(r.ok);
                SCOPED_DRON(parsed, r.value) {
                    SUMMA_TEST_ASSERT(parsed.type == SummaDronTagged);
                    SUMMA_TEST_ASSERT_EQ_STR("simplogic/sheet", parsed.as.tagged.tag);
                }
                free(saved_dron);
            }
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_engine_get_state(&h->eng, "all-wires-orthogonal")->as.boolean);

            /* 7. Save Part (highlighted subset) + Add Part (additive merge with auto-select) */
            eval_expect(h->cart,
                        "(begin (set! sel-nodes (map node-id (circuit-nodes circuit)))\n"
                        "       (save-part!))",
                        "#t");
            char* saved_part = read_entire_test_file(part_path);
            SUMMA_TEST_ASSERT(saved_part != nullptr);
            if (saved_part) {
                SummaDronResult r = summa_dron_parse_cstr(saved_part);
                SUMMA_TEST_ASSERT(r.ok);
                SCOPED_DRON(parsed_part, r.value) {
                    SUMMA_TEST_ASSERT(parsed_part.type == SummaDronTagged);
                    SUMMA_TEST_ASSERT_EQ_STR("simplogic/sheet", parsed_part.as.tagged.tag);
                }
                free(saved_part);
            }
            eval_expect(h->cart,
                        "(let ((ids (add-part!)))\n"
                        "  (and (list? ids)\n"
                        "       (= (length ids) 6)\n"
                        "       (equal? sel-nodes ids)\n"
                        "       (= (length (circuit-nodes circuit)) 12)\n"
                        "       (= (length (circuit-wires circuit)) 12)))",
                        "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            SUMMA_TEST_ASSERT_EQ(12, km_engine_get_state(&h->eng, "nodes")->as.integer);
            SUMMA_TEST_ASSERT_EQ(12, km_engine_get_state(&h->eng, "wires")->as.integer);
            SUMMA_TEST_ASSERT(km_engine_get_state(&h->eng, "all-wires-orthogonal")->as.boolean);
            eval_expect(h->cart, "(begin (circuit-undo! circuit) (length (circuit-nodes circuit)))", "6");

            /* 8. Palette drag/drop of RAM and ROM (RO) cards */
            km_engine_inject_mouse(&h->eng, 52.0f, 256.0f, KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, 500.0f, 360.0f, KM_MOUSE_LEFT, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, 130.0f, 256.0f, KM_MOUSE_LEFT, true);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            km_engine_inject_mouse(&h->eng, 620.0f, 360.0f, KM_MOUSE_LEFT, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            eval_expect(h->cart,
                        "(let* ((ns (circuit-nodes circuit))\n"
                        "       (n-ram (list-ref ns 6))\n"
                        "       (n-rom (list-ref ns 7)))\n"
                        "  (and (eq? (node-kind n-ram) 'RAM)\n"
                        "       (not (circuit-mem-read-only? circuit (node-id n-ram)))\n"
                        "       (eq? (node-kind n-rom) 'RAM)\n"
                        "       (circuit-mem-read-only? circuit (node-id n-rom))))",
                        "#t");

            /* 9. Rasterized PNG verification */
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

    remove(sheet_path);
    remove(part_path);
    remove(png_path);
}

static void test_ram_gate_read_write_lock_binary_and_radix(void) {
    char bin_path[128]      = {};
    char bin_dump_path[128] = {};
    snprintf(bin_path, sizeof(bin_path), "/tmp/simplogic_ram_%ld.bin", (long)getpid());
    snprintf(bin_dump_path, sizeof(bin_dump_path), "/tmp/simplogic_ram_dump_%ld.bin", (long)getpid());
    remove(bin_path);
    remove(bin_dump_path);
    FILE* bf = fopen(bin_path, "wb");
    SUMMA_TEST_ASSERT(bf != nullptr);
    if (bf) {
        const uint8_t prog[] = {0x05, 0x20, 0x0A, 0x00, 0xF0, 0x80};
        SUMMA_TEST_ASSERT(fwrite(prog, 1, sizeof(prog), bf) == sizeof(prog));
        fclose(bf);
    }

    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        /* 1. Unified 'RAM metadata, radix formatting, read-only lock, .bin bytevector load/dump, and ROM aliases */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (ram (circuit-add-node! c 'RAM 100 100)))\n"
                    "  (and (memq 'RAM (all-node-kinds))\n"
                    "       (not (memq 'ROM (all-node-kinds)))\n"
                    "       (= (length (node-kind-input-names 'RAM)) 25)\n"
                    "       (= (length (node-kind-output-names 'RAM)) 16)\n"
                    "       (= (node-kind-default-delay 'RAM) 0)\n"
                    "       (= (circuit-mem-size c ram) 256)\n"
                    "       (= (circuit-rom-size c ram) 256)\n"
                    "       (not (circuit-mem-read-only? c ram))\n"
                    "       (eq? (circuit-mem-radix c ram) 'bin)\n"
                    "       (string=? (circuit-mem-format-word #x2005 'bin) \"0010000000000101\")\n"
                    "       (string=? (circuit-mem-format-word #x2005 'oct) \"020005\")\n"
                    "       (string=? (circuit-mem-format-word #x2005 'hex) \"2005\")\n"
                    "       (string=? (circuit-mem-format-word 0 'bin) \"0000000000000000\")\n"
                    "       (string=? (circuit-mem-format-word #xFFFF 'oct) \"177777\")\n"
                    "       (string=? (circuit-mem-format-word #xFFFF 'hex) \"FFFF\")\n"
                    "       (eq? (circuit-mem-set-radix! c ram 'oct) 'oct)\n"
                    "       (eq? (circuit-mem-radix c ram) 'oct)\n"
                    "       (not (circuit-mem-set-radix! c ram 'dec))\n"
                    "       (eq? (circuit-mem-radix c ram) 'oct)\n"
                    "       (= (circuit-mem-load-words! c ram (list #xA55A #x1234 #xFFFF -1 65537.9)) 5)\n"
                    "       (= (circuit-mem-read-word c ram 0) #xA55A)\n"
                    "       (= (circuit-rom-read-word c ram 1) #x1234)\n"
                    "       (circuit-mem-write-word! c ram 7 #xBEEF)\n"
                    "       (= (circuit-mem-read-word c ram 7) #xBEEF)\n"
                    "       (circuit-mem-set-read-only! c ram #t)\n"
                    "       (circuit-mem-read-only? c ram)\n"
                    "       (not (circuit-mem-write-word! c ram 7 #x1111))\n"
                    "       (= (circuit-mem-read-word c ram 7) #xBEEF)\n"
                    "       (circuit-mem-set-read-only! c ram #f)\n"
                    "       (= (circuit-mem-load-bytes! c ram #u8(#x05 #x20 #x0A #x00 #xFF)) 3)\n"
                    "       (= (circuit-mem-read-word c ram 0) #x2005)\n"
                    "       (= (circuit-mem-read-word c ram 1) #x000A)\n"
                    "       (= (circuit-mem-read-word c ram 2) #x00FF)\n"
                    "       (let ((dump-le (circuit-mem-dump-bytes c ram 'little))\n"
                    "             (dump-be (circuit-mem-dump-bytes c ram 'big)))\n"
                    "         (and (bytevector? dump-le)\n"
                    "              (= (bytevector-length dump-le) 512)\n"
                    "              (= (bytevector-u8-ref dump-le 0) #x05)\n"
                    "              (= (bytevector-u8-ref dump-le 1) #x20)\n"
                    "              (= (bytevector-u8-ref dump-le 2) #x0A)\n"
                    "              (= (bytevector-u8-ref dump-le 3) #x00)\n"
                    "              (= (bytevector-u8-ref dump-le 4) #xFF)\n"
                    "              (= (bytevector-u8-ref dump-le 5) #x00)\n"
                    "              (= (bytevector-u8-ref dump-be 0) #x20)\n"
                    "              (= (bytevector-u8-ref dump-be 1) #x05)))\n"
                    "       (= (circuit-rom-load-binary-string!\n"
                    "            c ram\n"
                    "            \"# Program header\\n0x2005, 000A\\n0b1000_0000_1111_0000\\n0000000000000001\\n\")\n"
                    "          4)\n"
                    "       (= (circuit-mem-read-word c ram 0) #x2005)\n"
                    "       (= (circuit-mem-read-word c ram 2) #x80F0)))",
                    "#t");

        /* 2. Synchronous WE=0 read vs WE=1 write, read-only tick rejection, self-programming loop, and undo */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (addrs (let loop ((i 0) (acc '()))\n"
                    "                (if (= i 8) (reverse acc)\n"
                    "                    (loop (+ i 1) (cons (circuit-add-node! c 'INPUT 0 (* i 20)) acc)))))\n"
                    "       (dins (let loop ((i 0) (acc '()))\n"
                    "               (if (= i 16) (reverse acc)\n"
                    "                   (loop (+ i 1) (cons (circuit-add-node! c 'INPUT 40 (* i 20)) acc)))))\n"
                    "       (we (circuit-add-node! c 'INPUT 80 0))\n"
                    "       (ram (circuit-add-node! c 'RAM 160 0)))\n"
                    "  (define (set-bus! nodes val)\n"
                    "    (let loop ((xs nodes) (v val))\n"
                    "      (when (pair? xs)\n"
                    "        (circuit-set-input! c (car xs) (= (modulo v 2) 1))\n"
                    "        (loop (cdr xs) (quotient v 2)))))\n"
                    "  (define (ram-out-u16 circ nid)\n"
                    "    (let loop ((i 0) (acc 0) (bit 1))\n"
                    "      (if (= i 16) acc\n"
                    "          (loop (+ i 1) (if (circuit-node-output circ nid i) (+ acc bit) acc) (* bit 2)))))\n"
                    "  (let loop ((i 0) (xs addrs))\n"
                    "    (when (pair? xs) (circuit-add-wire! c (car xs) 0 ram i) (loop (+ i 1) (cdr xs))))\n"
                    "  (let loop ((i 0) (xs dins))\n"
                    "    (when (pair? xs) (circuit-add-wire! c (car xs) 0 ram (+ i 8)) (loop (+ i 1) (cdr xs))))\n"
                    "  (circuit-add-wire! c we 0 ram 24)\n"
                    "  (set-bus! addrs 42)\n"
                    "  (set-bus! dins #xDEAD)\n"
                    "  ;; WE=0: tick must NOT write\n"
                    "  (circuit-set-input! c we #f)\n"
                    "  (circuit-tick! c)\n"
                    "  (let ((ro-miss (= (ram-out-u16 c ram) 0)))\n"
                    "    ;; WE=1: synchronous write on tick updates mem[42] -> DO\n"
                    "    (circuit-set-input! c we #t)\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((w-hit (and (= (circuit-mem-read-word c ram 42) #xDEAD)\n"
                    "                      (= (ram-out-u16 c ram) #xDEAD))))\n"
                    "      ;; Locked read-only: WE=1 tick is ignored!\n"
                    "      (circuit-mem-set-read-only! c ram #t)\n"
                    "      (set-bus! dins #x1234)\n"
                    "      (circuit-tick! c)\n"
                    "      (let ((locked-ok (and (= (circuit-mem-read-word c ram 42) #xDEAD)\n"
                    "                            (= (ram-out-u16 c ram) #xDEAD))))\n"
                    "        ;; Unlock & verify tick delay=2, Undo/Redo, and S-expr legacy ROM upgrade\n"
                    "        (circuit-mem-set-read-only! c ram #f)\n"
                    "        (circuit-mem-set-radix! c ram 'hex)\n"
                    "        (circuit-push-undo! c)\n"
                    "        (circuit-tick! c)\n"
                    "        (let ((unlocked-w (= (ram-out-u16 c ram) #x1234)))\n"
                    "          (circuit-undo! c)\n"
                    "          (let ((undone (= (ram-out-u16 c ram) #xDEAD)))\n"
                    "            (circuit-redo! c)\n"
                    "            (let* ((redone (= (ram-out-u16 c ram) #x1234))\n"
                    "                   (leg '(simplogic-circuit (version 1) (tick 0) (next-id 3)\n"
                    "                           (nodes (node (id 1) (kind ROM) (x 0.0) (y 0.0) (label \"R\")\n"
                    "                                        (delay 0) (clock-period 4) (state (16961 51966))))\n"
                    "                           (wires)))\n"
                    "                   (cl (sexp->circuit leg)))\n"
                    "              (and ro-miss w-hit locked-ok unlocked-w undone redone\n"
                    "                   cl\n"
                    "                   (eq? (circuit-node-kind cl 1) 'RAM)\n"
                    "                   (circuit-mem-read-only? cl 1)\n"
                    "                   (= (circuit-mem-read-word cl 1 1) #xCAFE)))))))))",
                    "#t");

        /* 3. Self-programming RAM feedback loop (DO0..DO15 -> NOT -> DI0..DI15, WE=1) */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (we (circuit-add-node! c 'INPUT 0 0))\n"
                    "       (ram (circuit-add-node! c 'RAM 100 0)))\n"
                    "  (circuit-add-wire! c we 0 ram 24)\n"
                    "  (let loop ((i 0))\n"
                    "    (when (< i 16)\n"
                    "      (let ((inv (circuit-add-node! c 'NOT 320 (* i 40))))\n"
                    "        (circuit-set-node-delay! c inv 0)\n"
                    "        (circuit-add-wire! c ram i inv 0)\n"
                    "        (circuit-add-wire! c inv 0 ram (+ i 8)))\n"
                    "      (loop (+ i 1))))\n"
                    "  (circuit-set-input! c we #t)\n"
                    "  (let ((init-osc (circuit-oscillating? c)))\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((t1 (circuit-mem-read-word c ram 0)))\n"
                    "      (circuit-tick! c)\n"
                    "      (let ((t2 (circuit-mem-read-word c ram 0)))\n"
                    "        (and (not init-osc)\n"
                    "             (not (circuit-oscillating? c))\n"
                    "             (= t1 #xFFFF)\n"
                    "             (= t2 0))))))",
                    "#t");

        /* 4. Host .bin write & read roundtrip */
        char expr[2048] = {};
        snprintf(expr,
                 sizeof(expr),
                 "(let* ((c (make-circuit))\n"
                 "       (ram (circuit-add-node! c 'RAM 0 0))\n"
                 "       (bs (simplogic/read-binary-file \"%s\")))\n"
                 "  (and (not (simplogic/read-binary-file \"/tmp/simplogic_missing_ram_file.bin\"))\n"
                 "       (equal? bs '(5 32 10 0 240 128))\n"
                 "       (= (circuit-mem-load-bytes! c ram bs) 3)\n"
                 "       (= (circuit-mem-read-word c ram 0) #x2005)\n"
                 "       (= (circuit-mem-read-word c ram 1) #x000A)\n"
                 "       (= (circuit-mem-read-word c ram 2) #x80F0)\n"
                 "       (simplogic/write-binary-file \"%s\" (circuit-mem-dump-bytes c ram 'little))\n"
                 "       (let ((bs2 (simplogic/read-binary-file \"%s\")))\n"
                 "         (and (= (length bs2) 512)\n"
                 "              (= (list-ref bs2 0) #x05)\n"
                 "              (= (list-ref bs2 1) #x20)\n"
                 "              (= (list-ref bs2 4) #xF0)\n"
                 "              (= (list-ref bs2 5) #x80)))))",
                 bin_path,
                 bin_dump_path,
                 bin_dump_path);
        eval_expect(h->cart, expr, "#t");
    }

    remove(bin_path);
    remove(bin_dump_path);
}

static void test_dron_sheet_roundtrip_and_c_validation(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic routing))", err, sizeof(err)));

        /* Build a sheet with INPUT, DELAY, RAM (words, read-only, oct radix), and delayed orthogonal wire */
        eval_expect(
            h->cart,
            "(begin\n"
            "  (define test-c (make-circuit))\n"
            "  (define raw-dron \"\")\n"
            "  (let* ((a (circuit-add-node! test-c 'INPUT 40.0 60.0 \"ADDR0\"))\n"
            "         (dly (circuit-add-node! test-c 'DELAY 160.0 60.0 \"DLY\"))\n"
            "         (ram (circuit-add-node! test-c 'RAM 300.0 40.0 \"MEM0\"))\n"
            "         (out (circuit-add-node! test-c 'OUTPUT 540.0 80.0 \"OUT0\"))\n"
            "         (w1 (circuit-add-wire! test-c a 0 dly 0 (wire-auto-route 120.0 80.0 160.0 80.0 20.0)))\n"
            "         (w2 (circuit-add-wire! test-c dly 0 ram 0 (wire-auto-route 240.0 80.0 300.0 80.0 20.0)))\n"
            "         (w3 (circuit-add-wire! test-c ram 0 out 0 (wire-auto-route 480.0 80.0 540.0 100.0 20.0))))\n"
            "    (circuit-set-wire-delay! test-c w2 3)\n"
            "    (circuit-mem-load-words! test-c ram '(#x2005 #x000A #xBEEF))\n"
            "    (circuit-mem-set-read-only! test-c ram #t)\n"
            "    (circuit-mem-set-radix! test-c ram 'oct)\n"
            "    (circuit-set-input! test-c a #t)\n"
            "    (circuit-tick-n! test-c 3)\n"
            "    (set! raw-dron (circuit->dron-string test-c \"test-sheet\"))\n"
            "    (let* ((fmt-dron (simplogic/format-dron raw-dron))\n"
            "           (c2 (dron-string->circuit fmt-dron))\n"
            "           (c3 (string->circuit raw-dron)))\n"
            "      (and (string? fmt-dron)\n"
            "           c2 c3\n"
            "           (not (dron-string->circuit \"#invalid[dron\"))\n"
            "           (not (dron-string->circuit \"^other/tag { :a 1 }\"))\n"
            "           (= (circuit-tick-count c2) 3)\n"
            "           (eq? (circuit-node-kind c2 ram) 'RAM)\n"
            "           (circuit-mem-read-only? c2 ram)\n"
            "           (eq? (circuit-mem-radix c2 ram) 'oct)\n"
            "           (= (circuit-mem-read-word c2 ram 0) #x2005)\n"
            "           (= (circuit-mem-read-word c2 ram 2) #xBEEF)\n"
            "           (= (circuit-wire-delay c2 w2) 3)\n"
            "           (wire-strictly-orthogonal? (circuit-wire-points c2 w3))\n"
            "           (boolean=? (circuit-node-output c2 out) (circuit-node-output test-c out))\n"
            "           (= (circuit-mem-read-word c3 ram 1) #x000A)))))",
            "#t");

        /* Validate raw-dron directly in C with summa_dron_parse_cstr & summa_dron_format_text */
        char tmp_dron[128] = {};
        snprintf(tmp_dron, sizeof(tmp_dron), "/tmp/simplogic_validate_%ld.dron", (long)getpid());
        remove(tmp_dron);
        char wexpr[256] = {};
        snprintf(wexpr, sizeof(wexpr), "(simplogic/write-dron-file \"%s\" raw-dron)", tmp_dron);
        eval_expect(h->cart, wexpr, "#t");

        char* file_dron = read_entire_test_file(tmp_dron);
        SUMMA_TEST_ASSERT(file_dron != nullptr);
        if (file_dron) {
            SummaDronResult r = summa_dron_parse_cstr(file_dron);
            SUMMA_TEST_ASSERT(r.ok);
            SCOPED_DRON(root, r.value) {
                SUMMA_TEST_ASSERT(root.type == SummaDronTagged);
                SUMMA_TEST_ASSERT_EQ_STR("simplogic/sheet", root.as.tagged.tag);
                const SummaDron* m = root.as.tagged.inner;
                SUMMA_TEST_ASSERT(m != nullptr && m->type == SummaDronMap);
                const SummaDron* name_v = summa_dron_map_get_keyword(m, "name");
                SUMMA_TEST_ASSERT(name_v != nullptr && name_v->type == SummaDronString);
                SUMMA_TEST_ASSERT_EQ_STR("test-sheet", name_v->as.slice.data);
                const SummaDron* nodes_v = summa_dron_map_get_keyword(m, "nodes");
                SUMMA_TEST_ASSERT(nodes_v != nullptr && nodes_v->type == SummaDronList && nodes_v->as.list.len == 4u);
                const SummaDron* ram_node = &nodes_v->as.list.items[2];
                const SummaDron* ro_v     = summa_dron_map_get_keyword(ram_node, "read-only");
                const SummaDron* rad_v    = summa_dron_map_get_keyword(ram_node, "radix");
                const SummaDron* mem_v    = summa_dron_map_get_keyword(ram_node, "mem");
                SUMMA_TEST_ASSERT(ro_v != nullptr && ro_v->type == SummaDronBool && ro_v->as.boolean);
                SUMMA_TEST_ASSERT(rad_v != nullptr && rad_v->type == SummaDronKeyword);
                SUMMA_TEST_ASSERT_EQ_STR("oct", rad_v->as.slice.data);
                SUMMA_TEST_ASSERT(mem_v != nullptr && mem_v->type == SummaDronBytes && mem_v->as.slice.len == 6u);
                SUMMA_TEST_ASSERT_EQ((uint8_t)0x05, (uint8_t)mem_v->as.slice.data[0]);
                SUMMA_TEST_ASSERT_EQ((uint8_t)0x20, (uint8_t)mem_v->as.slice.data[1]);
                SUMMA_TEST_ASSERT_EQ((uint8_t)0x0A, (uint8_t)mem_v->as.slice.data[2]);
                SUMMA_TEST_ASSERT_EQ((uint8_t)0x00, (uint8_t)mem_v->as.slice.data[3]);
                SUMMA_TEST_ASSERT_EQ((uint8_t)0xEF, (uint8_t)mem_v->as.slice.data[4]);
                SUMMA_TEST_ASSERT_EQ((uint8_t)0xBE, (uint8_t)mem_v->as.slice.data[5]);

                SummaDronBytesResult fmt_res = summa_dron_format_text(&root, false);
                SUMMA_TEST_ASSERT(fmt_res.ok);
                SCOPED_DRON_BUF(fmt_buf, fmt_res.buffer) {
                    SUMMA_TEST_ASSERT(fmt_buf.len > 0u);
                }
            }
            free(file_dron);
        }
        remove(tmp_dron);
    }
}

static void test_subset_extract_and_additive_part_merge(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic routing))", err, sizeof(err)));

        /* 1. Extract subset excludes external dangling wires, normalizes coordinates, and deep-copies RAM */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (ext-in (circuit-add-node! c 'INPUT 40.0 100.0 \"EXT-IN\"))\n"
                    "       (a (circuit-add-node! c 'INPUT 240.0 200.0 \"A\"))\n"
                    "       (g (circuit-add-node! c 'AND 400.0 200.0 \"G\"))\n"
                    "       (ram (circuit-add-node! c 'RAM 240.0 300.0 \"M\"))\n"
                    "       (ext-out (circuit-add-node! c 'OUTPUT 580.0 200.0 \"EXT-OUT\")))\n"
                    "  (circuit-add-wire! c ext-in 0 g 0 (wire-auto-route 120.0 120.0 400.0 220.0 20.0))\n"
                    "  (circuit-add-wire! c a 0 g 1 (wire-auto-route 320.0 220.0 400.0 260.0 20.0))\n"
                    "  (circuit-add-wire! c g 0 ext-out 0 (wire-auto-route 480.0 240.0 580.0 220.0 20.0))\n"
                    "  (circuit-mem-load-words! c ram '(#xCAFE))\n"
                    "  (let ((sub (circuit-extract-subset c (list a g ram) \"sub\"))\n"
                    "        (empty-sub (circuit-extract-subset c '()))\n"
                    "        (bad-sub (circuit-extract-subset c '(9999))))\n"
                    "    (circuit-mem-write-word! sub ram 0 #x1111)\n"
                    "    (and (not empty-sub)\n"
                    "         (not bad-sub)\n"
                    "         (= (length (circuit-nodes sub)) 3)\n"
                    "         (= (length (circuit-wires sub)) 1)\n"
                    "         (= (circuit-node-x sub a) 40.0)\n"
                    "         (= (circuit-node-y sub a) 40.0)\n"
                    "         (= (circuit-node-x sub g) 200.0)\n"
                    "         (wire-strictly-orthogonal? (wire-points (car (circuit-wires sub))))\n"
                    "         (= (circuit-mem-read-word c ram 0) #xCAFE)\n"
                    "         (= (circuit-mem-read-word sub ram 0) #x1111))))",
                    "#t");

        /* 2. Additive merge of a DRON-roundtripped half-adder part with zero ID collisions and undo */
        eval_expect(h->cart,
                    "(let* ((target (preset-half-adder))\n"
                    "       (routed (begin\n"
                    "                 (for-each (lambda (w)\n"
                    "                             (let* ((sn (circuit-find-node target (wire-from-node w)))\n"
                    "                                    (dn (circuit-find-node target (wire-to-node w))))\n"
                    "                               (circuit-set-wire-points! target (wire-id w)\n"
                    "                                 (wire-auto-route (+ (node-x sn) 80.0) (+ (node-y sn) 20.0)\n"
                    "                                                  (node-x dn) (+ (node-y dn) 20.0) 20.0))))\n"
                    "                           (circuit-wires target))\n"
                    "                 #t))\n"
                    "       (all-ids (map node-id (circuit-nodes target)))\n"
                    "       (sub (circuit-extract-subset target all-ids \"ha-part\"))\n"
                    "       (part-dron (simplogic/format-dron (circuit->dron-string sub \"ha-part\")))\n"
                    "       (part (dron-string->circuit part-dron))\n"
                    "       (new-ids (circuit-merge-into! target part 0.0 280.0)))\n"
                    "  (define (unique-ids? xs)\n"
                    "    (let loop ((cur xs))\n"
                    "      (cond ((null? cur) #t)\n"
                    "            ((memv (car cur) (cdr cur)) #f)\n"
                    "            (else (loop (cdr cur))))))\n"
                    "  (let ((nids (map node-id (circuit-nodes target)))\n"
                    "        (wids (map wire-id (circuit-wires target)))\n"
                    "        (orig-a (list-ref (circuit-nodes target) 0))\n"
                    "        (orig-sum (list-ref (circuit-nodes target) 4))\n"
                    "        (p2-a (circuit-find-node target (list-ref new-ids 0)))\n"
                    "        (p2-b (circuit-find-node target (list-ref new-ids 1)))\n"
                    "        (p2-sum (circuit-find-node target (list-ref new-ids 4)))\n"
                    "        (p2-cry (circuit-find-node target (list-ref new-ids 5))))\n"
                    "    (circuit-set-input! target (node-id p2-b) #t)\n"
                    "    (circuit-settle! target 16)\n"
                    "    (let ((merged-ok (and routed\n"
                    "                          (= (length (circuit-nodes target)) 12)\n"
                    "                          (= (length (circuit-wires target)) 12)\n"
                    "                          (unique-ids? nids)\n"
                    "                          (unique-ids? wids)\n"
                    "                          (let loop ((ws (circuit-wires target)))\n"
                    "                            (or (null? ws)\n"
                    "                                (and (wire-strictly-orthogonal? (wire-points (car ws)))\n"
                    "                                     (loop (cdr ws)))))\n"
                    "                          ;; Copy 1: A=1, B=0 -> SUM=1; Copy 2: A=1, B=1 -> SUM=0, CARRY=1\n"
                    "                          (circuit-node-output target (node-id orig-sum))\n"
                    "                          (not (circuit-node-output target (node-id p2-sum)))\n"
                    "                          (circuit-node-output target (node-id p2-cry)))))\n"
                    "      (circuit-undo! target)\n"
                    "      (and merged-ok\n"
                    "           (= (length (circuit-nodes target)) 6)\n"
                    "           (= (length (circuit-wires target)) 6)\n"
                    "           (circuit-node-state target (node-id orig-a))))))",
                    "#t");
    }
}

static void test_16bit_computer_preset(void) {
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic routing))", err, sizeof(err)));

        /* 1. Step through full demo program, HALT freeze, RESET recovery, and orthogonal wire check */
        eval_expect(
            h->cart,
            "(let* ((c (preset-16bit-computer)))\n"
            "  (define (find-lbl lbl)\n"
            "    (let loop ((ns (circuit-nodes c)))\n"
            "      (cond ((null? ns) (error \"missing label\" lbl))\n"
            "            ((string=? (node-label (car ns)) lbl) (car ns))\n"
            "            (else (loop (cdr ns))))))\n"
            "  (define (out? lbl)\n"
            "    (circuit-node-output c (node-id (find-lbl lbl))))\n"
            "  (define (read-bits prefix cnt)\n"
            "    (let loop ((i 0) (acc 0) (bit 1))\n"
            "      (if (= i cnt) acc\n"
            "          (loop (+ i 1)\n"
            "                (if (out? (string-append prefix (number->string i))) (+ acc bit) acc)\n"
            "                (* bit 2)))))\n"
            "  (define (all-ortho?)\n"
            "    (let loop ((ws (circuit-wires c)))\n"
            "      (cond ((null? ws) #t)\n"
            "            ((wire-strictly-orthogonal? (wire-points (car ws))) (loop (cdr ws)))\n"
            "            (else #f))))\n"
            "  (let ((rst (node-id (find-lbl \"RESET\")))\n"
            "        (rom-id (node-id (find-lbl \"PROG-ROM\")))\n"
            "        (ortho (all-ortho?))\n"
            "        (init-ok (and (not (circuit-oscillating? c))\n"
            "                      (= (read-bits \"PC\" 4) 0)\n"
            "                      (= (read-bits \"OUT\" 16) 0)\n"
            "                      (out? \"ZERO\")\n"
            "                      (not (out? \"SIGN\"))\n"
            "                      (not (out? \"COUT\"))\n"
            "                      (not (out? \"HALT\"))\n"
            "                      (out? \"OP:ADD\")\n"
            "                      (not (out? \"OP:AND\"))\n"
            "                      (not (out? \"OP:OR\"))\n"
            "                      (not (out? \"OP:XOR\")))))\n"
            "    (circuit-tick-n! c 2)\n"
            "    (let ((s1 (and (= (read-bits \"PC\" 4) 1) (= (read-bits \"OUT\" 16) #x0005) (out? \"OP:ADD\"))))\n"
            "      (circuit-tick-n! c 2)\n"
            "      (let ((s2 (and (= (read-bits \"PC\" 4) 2) (= (read-bits \"OUT\" 16) #x000F) (out? \"OP:OR\"))))\n"
            "        (circuit-tick-n! c 2)\n"
            "        (let ((s3 (and (= (read-bits \"PC\" 4) 3) (= (read-bits \"OUT\" 16) #x00FF) (out? "
            "\"OP:ADD\"))))\n"
            "          (circuit-tick-n! c 2)\n"
            "          (let ((s4 (and (= (read-bits \"PC\" 4) 4) (= (read-bits \"OUT\" 16) #x0100) (out? "
            "\"OP:XOR\"))))\n"
            "            (circuit-tick-n! c 2)\n"
            "            (let ((s5 (and (= (read-bits \"PC\" 4) 5) (= (read-bits \"OUT\" 16) #x0055) (out? "
            "\"OP:AND\"))))\n"
            "              (circuit-tick-n! c 2)\n"
            "              (let ((s6 (and (= (read-bits \"PC\" 4) 6) (= (read-bits \"OUT\" 16) #x0005) (out? "
            "\"OP:ADD\"))))\n"
            "                (circuit-tick-n! c 2)\n"
            "                (let ((s7 (and (= (read-bits \"PC\" 4) 7)\n"
            "                               (= (read-bits \"OUT\" 16) #x1004)\n"
            "                               (out? \"HALT\")\n"
            "                               (not (out? \"ZERO\"))\n"
            "                               (not (out? \"SIGN\")))))\n"
            "                  (circuit-tick-n! c 6)\n"
            "                  (let ((halted-ok (and (= (read-bits \"PC\" 4) 7)\n"
            "                                        (= (read-bits \"OUT\" 16) #x1004)\n"
            "                                        (out? \"HALT\"))))\n"
            "                    (circuit-set-input! c rst #t)\n"
            "                    (circuit-tick-n! c 2)\n"
            "                    (let ((rst-ok (and (= (read-bits \"PC\" 4) 0)\n"
            "                                       (= (read-bits \"OUT\" 16) 0)\n"
            "                                       (out? \"ZERO\")\n"
            "                                       (not (out? \"SIGN\"))\n"
            "                                       (not (out? \"HALT\")))))\n"
            "                      (circuit-set-input! c rst #f)\n"
            "                      (circuit-tick-n! c 2)\n"
            "                      (and ortho init-ok s1 s2 s3 s4 s5 s6 s7 halted-ok rst-ok\n"
            "                           (eq? (circuit-node-kind c rom-id) 'RAM)\n"
            "                           (circuit-mem-read-only? c rom-id)\n"
            "                           (eq? (circuit-mem-radix c rom-id) 'hex)\n"
            "                           (= (read-bits \"PC\" 4) 1)\n"
            "                           (= (read-bits \"OUT\" 16) #x0005)\n"
            "                           (not (circuit-oscillating? c))))))))))))))",
            "#t");

        /* 2. 16-bit unsigned carry-out overflow (0xFFFF + 1 -> 0x0000) */
        eval_expect(h->cart,
                    "(let* ((c (preset-16bit-computer)))\n"
                    "  (define (find-lbl lbl)\n"
                    "    (let loop ((ns (circuit-nodes c)))\n"
                    "      (if (string=? (node-label (car ns)) lbl) (car ns) (loop (cdr ns)))))\n"
                    "  (define (out? lbl) (circuit-node-output c (node-id (find-lbl lbl))))\n"
                    "  (define (read-bits prefix cnt)\n"
                    "    (let loop ((i 0) (acc 0) (bit 1))\n"
                    "      (if (= i cnt) acc\n"
                    "          (loop (+ i 1) (if (out? (string-append prefix (number->string i))) (+ acc bit) acc) (* "
                    "bit 2)))))\n"
                    "  (let ((rom (node-id (find-lbl \"PROG-ROM\")))\n"
                    "        (prog (append (let loop ((k 0) (acc '()))\n"
                    "                        (if (= k 14) acc (loop (+ k 1) (cons #x0800 acc))))\n"
                    "                      '(#x0FFF #x0001))))\n"
                    "    (circuit-rom-load-words! c rom prog)\n"
                    "    (circuit-tick-n! c 32)\n"
                    "    (let ((mid-ok (and (= (read-bits \"PC\" 4) 0)\n"
                    "                       (= (read-bits \"OUT\" 16) #x8000)\n"
                    "                       (out? \"SIGN\")\n"
                    "                       (not (out? \"ZERO\")))))\n"
                    "      (circuit-tick-n! c 30)\n"
                    "      (let ((max-ok (and (= (read-bits \"PC\" 4) 15)\n"
                    "                         (= (read-bits \"OUT\" 16) #xFFFF)\n"
                    "                         (out? \"SIGN\")\n"
                    "                         (out? \"COUT\"))))\n"
                    "        (circuit-tick-n! c 2)\n"
                    "        (and mid-ok max-ok\n"
                    "             (= (read-bits \"PC\" 4) 0)\n"
                    "             (= (read-bits \"OUT\" 16) 0)\n"
                    "             (out? \"ZERO\")\n"
                    "             (not (out? \"SIGN\"))\n"
                    "             (not (out? \"COUT\"))\n"
                    "             (not (circuit-oscillating? c)))))))",
                    "#t");
    }

    /* 3. Headless cartridge stepping with --preset 16bit-computer */
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(test_resolve_cartridge(cart_path, sizeof(cart_path)));
    SCOPED_HARNESS_EX(hc, 1200, 760, "16bit-computer", nullptr, nullptr) {
        SUMMA_TEST_ASSERT(hc != nullptr && hc->ok);
        char err[256] = {};
        if (!km_cartridge_load_file(hc->cart, cart_path, err, sizeof(err))) {
            fprintf(stderr, "load cartridge failed: %s\n", err);
            SUMMA_TEST_ASSERT(false);
        } else {
            for (int f = 0; f < 16; ++f) {
                bool rasterize = (f == 15);
                SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 0.25f, rasterize, err, sizeof(err)));
            }
            const SummaDron* st_preset = km_engine_get_state(&hc->eng, "preset");
            const SummaDron* st_play   = km_engine_get_state(&hc->eng, "playing");
            const SummaDron* st_ortho  = km_engine_get_state(&hc->eng, "all-wires-orthogonal");
            const SummaDron* st_osc    = km_engine_get_state(&hc->eng, "oscillating");
            const SummaDron* st_ticks  = km_engine_get_state(&hc->eng, "ticks");
            const SummaDron* st_nodes  = km_engine_get_state(&hc->eng, "nodes");
            SUMMA_TEST_ASSERT(st_preset != nullptr && st_play != nullptr && st_ortho != nullptr && st_osc != nullptr &&
                              st_ticks != nullptr && st_nodes != nullptr);
            if (!st_preset || !st_play || !st_ortho || !st_osc || !st_ticks || !st_nodes) {
                continue;
            }
            SUMMA_TEST_ASSERT(st_preset->type == SummaDronString &&
                              st_preset->as.slice.len == strlen("16bit-computer") &&
                              memcmp(st_preset->as.slice.data, "16bit-computer", st_preset->as.slice.len) == 0);
            SUMMA_TEST_ASSERT(st_play->as.boolean);
            SUMMA_TEST_ASSERT(st_ortho->as.boolean);
            SUMMA_TEST_ASSERT(!st_osc->as.boolean);
            SUMMA_TEST_ASSERT(st_ticks->as.integer >= 14);
            SUMMA_TEST_ASSERT(st_nodes->as.integer > 200);

            KmColor c0   = km_fb_get_pixel(&hc->eng.fb, 185, 12);
            bool    diff = false;
            for (uint32_t y = 40; y < 720 && !diff; y += 12) {
                for (uint32_t x = 220; x < 940; x += 12) {
                    KmColor cp = km_fb_get_pixel(&hc->eng.fb, x, y);
                    if (cp.r != c0.r || cp.g != c0.g || cp.b != c0.b) {
                        diff = true;
                        break;
                    }
                }
            }
            SUMMA_TEST_ASSERT(diff);
        }
    }
}

static void test_canvas_renderer_hit_test_and_topology_cache(void) {
    /* 1. Kernel version counters, O(1) lookups, connected wires, and cached orthogonality */
    SCOPED_HARNESS(h, 128, 128, nullptr) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic routing))", err, sizeof(err)));

        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (tv0 (circuit-topology-version c))\n"
                    "       (sv0 (circuit-state-version c))\n"
                    "       (a (circuit-add-node! c 'INPUT 40.0 40.0 \"A\"))\n"
                    "       (g (circuit-add-node! c 'NOT 200.0 40.0 \"N\"))\n"
                    "       (o (circuit-add-node! c 'OUTPUT 360.0 40.0 \"O\"))\n"
                    "       (w1 (circuit-add-wire! c a 0 g 0 '((120.0 . 60.0) (200.0 . 60.0))))\n"
                    "       (w2 (circuit-add-wire! c g 0 o 0 '((280.0 . 60.0) (360.0 . 60.0))))\n"
                    "       (tv1 (circuit-topology-version c))\n"
                    "       (sv1 (circuit-state-version c)))\n"
                    "  (circuit-set-node-delay! c g 0)\n"
                    "  (circuit-set-input! c a #t)\n"
                    "  (let ((tv-after-in (circuit-topology-version c))\n"
                    "        (sv-after-in (circuit-state-version c))\n"
                    "        (tv-base (circuit-topology-version c)))\n"
                    "    (circuit-tick! c)\n"
                    "    (let ((tv-after-tick (circuit-topology-version c))\n"
                    "          (sv-after-tick (circuit-state-version c))\n"
                    "          (o-val (circuit-node-output c o)))\n"
                    "      (circuit-push-undo! c)\n"
                    "      (circuit-move-node! c g 220.0 60.0)\n"
                    "      (let ((tv-after-move (circuit-topology-version c))\n"
                    "            (ortho-ok (circuit-all-wires-orthogonal? c)))\n"
                    "        (circuit-set-wire-points! c w1 '((120.0 . 60.0) (210.0 . 90.0)))\n"
                    "        (let ((ortho-bad (not (circuit-all-wires-orthogonal? c))))\n"
                    "          (circuit-undo! c)\n"
                    "          (let ((after-undo (and (circuit-all-wires-orthogonal? c)\n"
                    "                                 (= (circuit-node-x c g) 200.0))))\n"
                    "            (circuit-redo! c)\n"
                    "            (let ((after-redo (= (circuit-node-x c g) 220.0)))\n"
                    "              (and (= (circuit-state-version c) (circuit-version c))\n"
                    "                   (> tv1 tv0)\n"
                    "                   (> sv1 sv0)\n"
                    "                   (= (circuit-node-count c) 3)\n"
                    "                   (= (circuit-wire-count c) 2)\n"
                    "                   (eq? (circuit-find-node c g) (list-ref (circuit-nodes c) 1))\n"
                    "                   (eq? (circuit-find-wire c w2) (list-ref (circuit-wires c) 1))\n"
                    "                   (= (length (circuit-node-connected-wires c g)) 2)\n"
                    "                   (= tv-after-in tv-base)\n"
                    "                   (> sv-after-in sv1)\n"
                    "                   (= tv-after-tick tv-base)\n"
                    "                   (> sv-after-tick sv-after-in)\n"
                    "                   (not o-val)\n"
                    "                   (> tv-after-move tv-base)\n"
                    "                   ortho-ok ortho-bad after-undo after-redo))))))))",
                    "#t");
    }

    /* 2. Native hit-test (modes 0..4), hover cache updates, delayed pipelines, and multi-preset rendering */
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(test_resolve_cartridge(cart_path, sizeof(cart_path)));
    SCOPED_HARNESS_EX(hc, 1200, 760, "half-adder", nullptr, nullptr) {
        SUMMA_TEST_ASSERT(hc != nullptr && hc->ok);
        char err[256] = {};
        char out[512] = {};
        if (!km_cartridge_load_file(hc->cart, cart_path, err, sizeof(err))) {
            fprintf(stderr, "load cartridge failed: %s\n", err);
            SUMMA_TEST_ASSERT(false);
        } else {
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            SUMMA_TEST_ASSERT_EQ(319, (int64_t)hc->eng.draw.count);

            /* Verify C hit-test matches node, output pin, wire, handle, and combined mode 4 */
            SUMMA_TEST_ASSERT(km_cartridge_eval(hc->cart,
                                                "(let* ((n0 (car (circuit-nodes circuit)))\n"
                                                "       (w0 (car (circuit-wires circuit)))\n"
                                                "       (hs (wire-segment-handles (wire-points w0)))\n"
                                                "       (h0 (list-ref hs 1))\n"
                                                "       (nx (world->screen-x (+ (node-x n0) 40.0)))\n"
                                                "       (ny (world->screen-y (+ (node-y n0) 20.0)))\n"
                                                "       (px (world->screen-x (+ (node-x n0) 80.0)))\n"
                                                "       (py (world->screen-y (+ (node-y n0) 20.0)))\n"
                                                "       (hx (world->screen-x (list-ref h0 2)))\n"
                                                "       (hy (world->screen-y (list-ref h0 3))))\n"
                                                "  (list nx ny px py hx hy (node-id n0) (wire-id w0)))",
                                                out,
                                                sizeof(out),
                                                err,
                                                sizeof(err)));
            double nx = 0.0, ny = 0.0, px = 0.0, py = 0.0, hx = 0.0, hy = 0.0;
            long   n0_id = 0, w0_id = 0;
            SUMMA_TEST_ASSERT(
                sscanf(out, "(%lf %lf %lf %lf %lf %lf %ld %ld)", &nx, &ny, &px, &py, &hx, &hy, &n0_id, &w0_id) == 8);

            char check_expr[1024] = {};
            snprintf(check_expr,
                     sizeof(check_expr),
                     "(let* ((hn (hit-node-at %f %f))\n"
                     "       (hp (hit-pin-at %f %f))\n"
                     "       (hw (hit-wire-at %f %f))\n"
                     "       (hh (hit-wire-handle-at %f %f))\n"
                     "       (comb (simplogic/hit-test 4 %f %f (canvas-x) (canvas-y) cam-x cam-y cam-zoom -1)))\n"
                     "  (and hn (= (node-id hn) %ld)\n"
                     "       hp (= (list-ref hp 0) %ld) (eq? (list-ref hp 1) 'out) (= (list-ref hp 2) 0)\n"
                     "       hw (= (wire-id hw) %ld)\n"
                     "       hh (= (car hh) %ld)\n"
                     "       (list? comb) (= (length comb) 3)\n"
                     "       (= (list-ref comb 1) %ld)\n"
                     "       (= (list-ref (list-ref comb 2) 0) %ld)))",
                     nx,
                     ny,
                     px,
                     py,
                     hx,
                     hy,
                     hx,
                     hy,
                     hx,
                     hy,
                     n0_id,
                     n0_id,
                     w0_id,
                     w0_id,
                     w0_id,
                     w0_id);
            eval_expect(hc->cart, check_expr, "#t");

            /* Hover cache: move mouse onto wire handle -> updates hover-wire-id & hover-handle */
            km_engine_inject_mouse(&hc->eng, (float)hx, (float)hy, -1, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            eval_expect(hc->cart, "(and hover-wire-id hover-handle #t)", "#t");

            /* Idle frame at same cursor/camera/topology preserves hover via cache */
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            eval_expect(hc->cart, "(and hover-cache-valid? hover-wire-id hover-handle #t)", "#t");

            /* Move cursor to empty canvas -> hover clears */
            km_engine_inject_mouse(&hc->eng, 900.0f, 650.0f, -1, false);
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            eval_expect(hc->cart, "(and (not hover-wire-id) (not hover-handle) (not hover-pin))", "#t");

            /* Repeater oscillator with delayed node and delayed wire pipelines */
            eval_expect(hc->cart,
                        "(begin (load-preset-by-name! \"repeater-oscillator\")\n"
                        "       (let ((w0 (wire-id (car (circuit-wires circuit)))))\n"
                        "         (circuit-set-wire-delay! circuit w0 2))\n"
                        "       #t)",
                        "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 0.25f, true, err, sizeof(err)));
            SUMMA_TEST_ASSERT(hc->eng.draw.count > 100u);

            /* MUX4 and Decoder24 presets */
            eval_expect(hc->cart, "(begin (load-preset-by-name! \"mux4\") #t)", "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            eval_expect(hc->cart, "(begin (load-preset-by-name! \"decoder24\") #t)", "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));

            /* 16-bit computer parity (3714 cmds on tick 0, 4396 cmds at frame 60 / tick 4) + RAM BIN/OCT/HEX */
            eval_expect(hc->cart, "(begin (load-preset-by-name! \"16bit-computer\") #t)", "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            SUMMA_TEST_ASSERT_EQ(3714, (int64_t)hc->eng.draw.count);
            for (int f = 1; f < 60; ++f) {
                SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, false, err, sizeof(err)));
            }
            SUMMA_TEST_ASSERT_EQ(4396, (int64_t)hc->eng.draw.count);

            eval_expect(hc->cart,
                        "(begin (set! cam-zoom 1.0)\n"
                        "       (set! cam-x 700.0)\n"
                        "       (set! cam-y 0.0)\n"
                        "       (let loop ((ns (circuit-nodes circuit)))\n"
                        "         (when (pair? ns)\n"
                        "           (if (eq? (node-kind (car ns)) 'RAM)\n"
                        "               (circuit-mem-set-radix! circuit (node-id (car ns)) 'bin)\n"
                        "               (loop (cdr ns)))))\n"
                        "       #t)",
                        "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            eval_expect(hc->cart,
                        "(begin (let loop ((ns (circuit-nodes circuit)))\n"
                        "         (when (pair? ns)\n"
                        "           (if (eq? (node-kind (car ns)) 'RAM)\n"
                        "               (circuit-mem-set-radix! circuit (node-id (car ns)) 'oct)\n"
                        "               (loop (cdr ns)))))\n"
                        "       #t)",
                        "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));
            eval_expect(hc->cart,
                        "(begin (let loop ((ns (circuit-nodes circuit)))\n"
                        "         (when (pair? ns)\n"
                        "           (if (eq? (node-kind (car ns)) 'RAM)\n"
                        "               (circuit-mem-set-radix! circuit (node-id (car ns)) 'hex)\n"
                        "               (loop (cdr ns)))))\n"
                        "       #t)",
                        "#t");
            SUMMA_TEST_ASSERT(km_cartridge_step(hc->cart, 1.0f / 60.0f, true, err, sizeof(err)));
        }
    }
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
    SUMMA_TEST_RUN(test_ram_gate_read_write_lock_binary_and_radix);
    SUMMA_TEST_RUN(test_dron_sheet_roundtrip_and_c_validation);
    SUMMA_TEST_RUN(test_subset_extract_and_additive_part_merge);
    SUMMA_TEST_RUN(test_16bit_computer_preset);
    SUMMA_TEST_RUN(test_canvas_renderer_hit_test_and_topology_cache);
    return summa_test_end();
}
