#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <simplogic/simplogic_canvas.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
#include <summa/test/test.h>
#include <unistd.h>

typedef struct {
    const char* preset;
    const char* mano_asm_path;
} ManoTestConfig;

typedef struct {
    KmEngine                eng;
    KmCartridge*            cart;
    SimplogicCanvasContext* canvas;
    ManoTestConfig          cfg;
    bool                    ok;
} ManoTestHarness;

typedef ManoTestHarness* ManoTestHarnessPtr;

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
    size_t n = fread(buf, 1, (size_t)sz, f);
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
    const ManoTestConfig* cfg = userdata;
    *out                      = km_host_string_dup(cfg && cfg->preset ? cfg->preset : "mano-computer");
    return true;
}

static bool host_default_mano_asm_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const ManoTestConfig* cfg = userdata;
    *out                      = km_host_string_dup(cfg && cfg->mano_asm_path ? cfg->mano_asm_path : "");
    return true;
}

static ManoTestHarness* harness_make(uint32_t w, uint32_t h, const char* preset, const char* mano_asm_path) {
    ManoTestHarness* hns = calloc(1, sizeof(*hns));
    if (!hns)
        return nullptr;
    if (!km_engine_init(&hns->eng, w, h, 7)) {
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
    hns->cfg.preset        = preset ? preset : "mano-computer";
    hns->cfg.mano_asm_path = mano_asm_path ? mano_asm_path : "";
    register_libs(hns->cart);
    km_cartridge_define_native(hns->cart, "simplogic/read-file", host_read_file, nullptr);
    km_cartridge_define_native(hns->cart, "simplogic/default-preset", host_default_preset, &hns->cfg);
    km_cartridge_define_native(hns->cart, "simplogic/default-mano-asm-path", host_default_mano_asm_path, &hns->cfg);
    hns->ok = true;
    return hns;
}

static void harness_free(ManoTestHarness* hns) {
    if (!hns)
        return;
    km_cartridge_destroy(hns->cart);
    simplogic_canvas_destroy(hns->canvas);
    km_engine_free(&hns->eng);
    free(hns);
}

#define SCOPED_HARNESS(var, w, h, preset, asm_path) \
    SUMMA_TEST_SCOPED_VALUE(ManoTestHarnessPtr, var, harness_make((w), (h), (preset), (asm_path)), harness_free)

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

static void test_ram_12bit_addressing_and_8bit_compat(void) {
    SCOPED_HARNESS(h, 128, 128, "mano-computer", "") {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(
            km_cartridge_load_cstr(h->cart, "(import (scheme base) (simplogic kernel))", err, sizeof(err)));

        /* 1. 8-bit default -> upgrade to 12-bit (4096x16, 29 pins A0..A7,DI0..DI15,WE,A8..A11) -> live read/write */
        eval_expect(h->cart,
                    "(let* ((c (make-circuit))\n"
                    "       (ram (circuit-add-node! c 'RAM 200 40 \"M12\"))\n"
                    "       (addrs (let loop ((i 0) (acc '()))\n"
                    "                (if (= i 12) (reverse acc)\n"
                    "                    (loop (+ i 1) (cons (circuit-add-node! c 'INPUT 0 (* i 20)) acc)))))\n"
                    "       (dins (let loop ((i 0) (acc '()))\n"
                    "               (if (= i 16) (reverse acc)\n"
                    "                   (loop (+ i 1) (cons (circuit-add-node! c 'INPUT 60 (* i 20)) acc)))))\n"
                    "       (we (circuit-add-node! c 'INPUT 120 0)))\n"
                    "  (define (set-bus! nodes val)\n"
                    "    (let loop ((xs nodes) (v val))\n"
                    "      (when (pair? xs)\n"
                    "        (circuit-set-input! c (car xs) (= (modulo v 2) 1))\n"
                    "        (loop (cdr xs) (quotient v 2)))))\n"
                    "  (define (ram-out-u16 circ nid)\n"
                    "    (let loop ((i 0) (acc 0) (bit 1))\n"
                    "      (if (= i 16) acc\n"
                    "          (loop (+ i 1) (if (circuit-node-output circ nid i) (+ acc bit) acc) (* bit 2)))))\n"
                    "  (let ((init-8b (and (= (circuit-mem-addr-bits c ram) 8)\n"
                    "                      (= (circuit-mem-size c ram) 256)\n"
                    "                      (= (vector-length (circuit-node-inputs c ram)) 25)\n"
                    "                      (= (length (node-kind-input-names 'RAM)) 25))))\n"
                    "    (circuit-mem-write-word! c ram #x42 #xCAFE)\n"
                    "    (let ((bad-bits (circuit-mem-set-addr-bits! c ram 10))\n"
                    "          (ok-12 (circuit-mem-set-addr-bits! c ram 12)))\n"
                    "      ;; Wire A0..A7 -> pins 0..7, A8..A11 -> pins 25..28, DI0..DI15 -> 8..23, WE -> 24\n"
                    "      (let loop ((i 0) (xs addrs))\n"
                    "        (when (pair? xs)\n"
                    "          (circuit-add-wire! c (car xs) 0 ram (if (< i 8) i (+ 25 (- i 8))))\n"
                    "          (loop (+ i 1) (cdr xs))))\n"
                    "      (let loop ((i 0) (xs dins))\n"
                    "        (when (pair? xs)\n"
                    "          (circuit-add-wire! c (car xs) 0 ram (+ i 8))\n"
                    "          (loop (+ i 1) (cdr xs))))\n"
                    "      (circuit-add-wire! c we 0 ram 24)\n"
                    "      ;; Synchronous write to high 12-bit address 0xABC and 0xFFF\n"
                    "      (set-bus! addrs #xABC)\n"
                    "      (set-bus! dins #x1357)\n"
                    "      (circuit-set-input! c we #t)\n"
                    "      (circuit-tick! c)\n"
                    "      (set-bus! addrs #xFFF)\n"
                    "      (set-bus! dins #xBEEF)\n"
                    "      (circuit-tick! c)\n"
                    "      (circuit-set-input! c we #f)\n"
                    "      ;; Combinational read switching ONLY high address pins A8..A11 (no tick needed!)\n"
                    "      (set-bus! addrs #xABC)\n"
                    "      (let ((read-abc (ram-out-u16 c ram)))\n"
                    "        (set-bus! addrs #x042)\n"
                    "        (let ((read-042 (ram-out-u16 c ram)))\n"
                    "          (set-bus! addrs #xFFF)\n"
                    "          (let* ((read-fff (ram-out-u16 c ram))\n"
                    "                 (dump-bv (circuit-mem-dump-bytes c ram 'little))\n"
                    "                 (sexp-c (string->circuit (circuit->string c)))\n"
                    "                 (dron-str (circuit->dron-string c \"ram12\"))\n"
                    "                 (dron-c (dron-string->circuit dron-str)))\n"
                    "            ;; Shrink back to 8-bit drops high-pin wires cleanly\n"
                    "            (circuit-push-undo! c)\n"
                    "            (circuit-mem-set-addr-bits! c ram 8)\n"
                    "            (let ((shrunk-ok (and (= (circuit-mem-addr-bits c ram) 8)\n"
                    "                                  (= (circuit-mem-size c ram) 256)\n"
                    "                                  (= (vector-length (circuit-node-inputs c ram)) 25)\n"
                    "                                  (= (circuit-mem-read-word c ram #x42) #xCAFE))))\n"
                    "              (circuit-undo! c)\n"
                    "              (and init-8b\n"
                    "                   (not bad-bits)\n"
                    "                   (= ok-12 12)\n"
                    "                   (= read-abc #x1357)\n"
                    "                   (= read-042 #xCAFE)\n"
                    "                   (= read-fff #xBEEF)\n"
                    "                   (= (bytevector-length dump-bv) 8192)\n"
                    "                   sexp-c\n"
                    "                   (= (circuit-mem-addr-bits sexp-c ram) 12)\n"
                    "                   (= (circuit-mem-read-word sexp-c ram #xABC) #x1357)\n"
                    "                   (= (circuit-mem-read-word sexp-c ram #xFFF) #xBEEF)\n"
                    "                   dron-c\n"
                    "                   (= (circuit-mem-addr-bits dron-c ram) 12)\n"
                    "                   (= (circuit-mem-read-word dron-c ram #xABC) #x1357)\n"
                    "                   (= (circuit-mem-read-word dron-c ram #xFFF) #xBEEF)\n"
                    "                   shrunk-ok\n"
                    "                   (= (circuit-mem-addr-bits c ram) 12)\n"
                    "                   (= (circuit-mem-read-word c ram #xFFF) #xBEEF)\n"
                    "                   (not (circuit-oscillating? c))))))))))",
                    "#t");

        /* 2. Validate 12-bit RAM DRON output in C via summa_dron_parse_cstr */
        char dron_out[4096] = {};
        SUMMA_TEST_ASSERT(km_cartridge_eval(h->cart,
                                            "(let* ((c (make-circuit))\n"
                                            "       (r (circuit-add-node! c 'RAM 40 40 \"M12\")))\n"
                                            "  (circuit-mem-set-addr-bits! c r 12)\n"
                                            "  (circuit-mem-write-word! c r #x100 #x4321)\n"
                                            "  (circuit->dron-string c \"m12\"))",
                                            dron_out,
                                            sizeof(dron_out),
                                            err,
                                            sizeof(err)));
        /* Unquote Scheme string output by parsing via km_cartridge_eval or inspecting raw DRON via Scheme */
        SUMMA_TEST_ASSERT(strstr(dron_out, ":addr-bits 12") != nullptr);
    }
}

static void test_mano_two_pass_assembler_and_disassembler(void) {
    SCOPED_HARNESS(h, 128, 128, "mano-computer", "") {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic mano))", err, sizeof(err)));

        /* 1. All 25 instructions (7 MRI direct + 7 indirect + 12 RRI + 6 IOI) + pseudo-ops + comments + labels */
        eval_expect(
            h->cart,
            "(let* ((src (string-append\n"
            "              \"/ Complete Mano ISA encoding verification\\n\"\n"
            "              \"        ORG 100\\n\"\n"
            "              \"START,  AND DAT\\n\"\n"
            "              \"        ADD DAT\\n\"\n"
            "              \"        LDA DAT\\n\"\n"
            "              \"        STA DAT\\n\"\n"
            "              \"        BUN DAT\\n\"\n"
            "              \"        BSA DAT\\n\"\n"
            "              \"        ISZ DAT\\n\"\n"
            "              \"        AND DAT I       / Indirect AND\\n\"\n"
            "              \"        ADD DAT I\\n\"\n"
            "              \"        LDA DAT I\\n\"\n"
            "              \"        STA DAT I\\n\"\n"
            "              \"        BUN DAT I\\n\"\n"
            "              \"        BSA DAT I\\n\"\n"
            "              \"        ISZ DAT I\\n\"\n"
            "              \"        CLA\\n\"\n"
            "              \"        CLE\\n\"\n"
            "              \"        CMA\\n\"\n"
            "              \"        CME\\n\"\n"
            "              \"        CIR\\n\"\n"
            "              \"        CIL\\n\"\n"
            "              \"        INC\\n\"\n"
            "              \"        SPA\\n\"\n"
            "              \"        SNA\\n\"\n"
            "              \"        SZA\\n\"\n"
            "              \"        SZE\\n\"\n"
            "              \"        HLT\\n\"\n"
            "              \"        INP\\n\"\n"
            "              \"        OUT\\n\"\n"
            "              \"        SKI\\n\"\n"
            "              \"        SKO\\n\"\n"
            "              \"        ION\\n\"\n"
            "              \"        IOF\\n\"\n"
            "              \"DAT,\\n\"\n"
            "              \"        DEC -23         / 0xFFE9\\n\"\n"
            "              \"        HEX 1A2B\\n\"\n"
            "              \"        END\\n\"\n"
            "              \"        BAD_IGNORED_AFTER_END\\n\"))\n"
            "       (res (mano-assemble src))\n"
            "       (mem (mano-asm-memory-vector res))\n"
            "       (sym (mano-asm-symtab res))\n"
            "       (lst (mano-asm-listing res))\n"
            "       (sym-txt (mano-asm-format-symtab res))\n"
            "       (lst-hex (mano-asm-format-listing res 'hex))\n"
            "       (lst-oct (mano-asm-format-listing res 'oct))\n"
            "       (lst-bin (mano-asm-format-listing res 'bin)))\n"
            "  (and (mano-asm-ok? res)\n"
            "       (= (mano-asm-start-addr res) #x100)\n"
            "       (equal? sym '((\"START\" . #x100) (\"DAT\" . #x120)))\n"
            "       ;; Direct MRI (DAT = 0x120)\n"
            "       (= (vector-ref mem #x100) #x0120)\n"
            "       (= (vector-ref mem #x101) #x1120)\n"
            "       (= (vector-ref mem #x102) #x2120)\n"
            "       (= (vector-ref mem #x103) #x3120)\n"
            "       (= (vector-ref mem #x104) #x4120)\n"
            "       (= (vector-ref mem #x105) #x5120)\n"
            "       (= (vector-ref mem #x106) #x6120)\n"
            "       ;; Indirect MRI\n"
            "       (= (vector-ref mem #x107) #x8120)\n"
            "       (= (vector-ref mem #x108) #x9120)\n"
            "       (= (vector-ref mem #x109) #xA120)\n"
            "       (= (vector-ref mem #x10A) #xB120)\n"
            "       (= (vector-ref mem #x10B) #xC120)\n"
            "       (= (vector-ref mem #x10C) #xD120)\n"
            "       (= (vector-ref mem #x10D) #xE120)\n"
            "       ;; 12 RRI\n"
            "       (= (vector-ref mem #x10E) #x7800)\n"
            "       (= (vector-ref mem #x10F) #x7400)\n"
            "       (= (vector-ref mem #x110) #x7200)\n"
            "       (= (vector-ref mem #x111) #x7100)\n"
            "       (= (vector-ref mem #x112) #x7080)\n"
            "       (= (vector-ref mem #x113) #x7040)\n"
            "       (= (vector-ref mem #x114) #x7020)\n"
            "       (= (vector-ref mem #x115) #x7010)\n"
            "       (= (vector-ref mem #x116) #x7008)\n"
            "       (= (vector-ref mem #x117) #x7004)\n"
            "       (= (vector-ref mem #x118) #x7002)\n"
            "       (= (vector-ref mem #x119) #x7001)\n"
            "       ;; 6 IOI\n"
            "       (= (vector-ref mem #x11A) #xF800)\n"
            "       (= (vector-ref mem #x11B) #xF400)\n"
            "       (= (vector-ref mem #x11C) #xF200)\n"
            "       (= (vector-ref mem #x11D) #xF100)\n"
            "       (= (vector-ref mem #x11E) #xF080)\n"
            "       (= (vector-ref mem #x11F) #xF040)\n"
            "       ;; DEC / HEX data\n"
            "       (= (vector-ref mem #x120) #xFFE9)\n"
            "       (= (vector-ref mem #x121) #x1A2B)\n"
            "       ;; Listing & Disassembly in HEX / OCT / BIN\n"
            "       (> (length lst) 30)\n"
            "       (> (string-length sym-txt) 10)\n"
            "       (> (string-length lst-hex) 100)\n"
            "       (> (string-length lst-oct) 100)\n"
            "       (> (string-length lst-bin) 100)\n"
            "       (string=? (mano-disassemble-word #xA120 sym) \"LDA DAT I\")\n"
            "       (string=? (mano-disassemble-word #xA120) \"LDA 120 I\")\n"
            "       (string=? (mano-disassemble-word #x7001) \"HLT\")\n"
            "       (string=? (mano-disassemble-word #xF800) \"INP\")\n"
            "       (string=? (mano-disassemble-line #x109 #xA120 'hex sym) \"109: A120  LDA DAT I\")\n"
            "       (string=? (mano-disassemble-line #x109 #xA120 'oct sym) \"109: 120440  LDA DAT I\")\n"
            "       (string=? (mano-disassemble-line #x109 #xA120 'bin sym) \"109: 1010000100100000  LDA DAT I\")))",
            "#t");

        /* 2. Assembler error reporting */
        eval_expect(h->cart,
                    "(and (not (mano-asm-ok? (mano-assemble \"LDA MISSING\\nEND\\n\")))\n"
                    "     (not (mano-asm-ok? (mano-assemble \"L1, CLA\\nL1, HLT\\nEND\\n\")))\n"
                    "     (not (mano-asm-ok? (mano-assemble \"ORG 1000\\nHLT\\nEND\\n\")))\n"
                    "     (not (mano-asm-ok? (mano-assemble \"BOGUS 10\\nEND\\n\")))\n"
                    "     (not (mano-asm-ok? (mano-assemble \"CLA 10\\nEND\\n\")))\n"
                    "     (not (mano-asm-ok? (mano-assemble \"LDA 10 X\\nEND\\n\")))\n"
                    "     (not (mano-asm-ok? (mano-assemble \"DEC XYZ\\nEND\\n\"))))",
                    "#t");
    }
}

static void test_mano_classic_addition_loop(void) {
    SCOPED_HARNESS(h, 128, 128, "mano-computer", "") {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic mano))", err, sizeof(err)));

        /* Classic Mano addition loop at ORG 100: sum 1+2+...+10 = 55 (0x0037) */
        eval_expect(h->cart,
                    "(let* ((c (preset-mano-computer))\n"
                    "       (ram (mano-find-ram c))\n"
                    "       (src (string-append\n"
                    "              \"/ Classic Mano addition loop: sum 1..10 = 55\\n\"\n"
                    "              \"        ORG 100\\n\"\n"
                    "              \"        CLA             / AC <- 0\\n\"\n"
                    "              \"        STA SUM         / SUM <- 0\\n\"\n"
                    "              \"LOOP,   LDA SUM         / AC <- SUM\\n\"\n"
                    "              \"        ADD NUM         / AC <- SUM + NUM\\n\"\n"
                    "              \"        STA SUM         / SUM <- AC\\n\"\n"
                    "              \"        ISZ NUM         / NUM <- NUM + 1\\n\"\n"
                    "              \"        ISZ CNT         / CNT <- CNT + 1, skip if 0\\n\"\n"
                    "              \"        BUN LOOP        / Repeat\\n\"\n"
                    "              \"        HLT             / Halt with AC = SUM = 55\\n\"\n"
                    "              \"CNT,    DEC -10         / 10 iterations\\n\"\n"
                    "              \"NUM,    DEC 1           / Start at 1\\n\"\n"
                    "              \"SUM,    DEC 0           / Accumulator result\\n\"\n"
                    "              \"        END\\n\"))\n"
                    "       (res (mano-load-program! c src))\n"
                    "       (sum-addr (cdr (assoc \"SUM\" (mano-asm-symtab res))))\n"
                    "       (cnt-addr (cdr (assoc \"CNT\" (mano-asm-symtab res))))\n"
                    "       (halted? (mano-run-until-halt! c 2000)))\n"
                    "  (and (mano-asm-ok? res)\n"
                    "       (circuit-all-wires-orthogonal? c)\n"
                    "       (not (circuit-oscillating? c))\n"
                    "       halted?\n"
                    "       (= (mano-read-reg c \"AC\" 16) 55)\n"
                    "       (= (circuit-mem-read-word c ram sum-addr) 55)\n"
                    "       (= (circuit-mem-read-word c ram cnt-addr) 0)\n"
                    "       (not (mano-read-flag c \"E\"))))",
                    "#t");
    }
}

static void test_mano_classic_subroutine_bsa(void) {
    SCOPED_HARNESS(h, 128, 128, "mano-computer", "") {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic mano))", err, sizeof(err)));

        /* Classic Mano subroutine via BSA + indirect return BUN SUB I (Mano Ch. 6 SH4 shift-left-4) */
        eval_expect(h->cart,
                    "(let* ((c (preset-mano-computer))\n"
                    "       (ram (mano-find-ram c))\n"
                    "       (src (string-append\n"
                    "              \"/ Classic Mano Subroutine via BSA (Shift-Left-4 twice)\\n\"\n"
                    "              \"        ORG 100\\n\"\n"
                    "              \"        LDA X           / AC <- 0x0013\\n\"\n"
                    "              \"        BSA SH4         / Call SH4 -> AC = 0x0130\\n\"\n"
                    "              \"        STA R1          / R1 <- 0x0130\\n\"\n"
                    "              \"        BSA SH4         / Call SH4 again -> AC = 0x1300\\n\"\n"
                    "              \"        STA R2          / R2 <- 0x1300\\n\"\n"
                    "              \"        HLT\\n\"\n"
                    "              \"X,      HEX 0013\\n\"\n"
                    "              \"R1,     HEX 0000\\n\"\n"
                    "              \"R2,     HEX 0000\\n\"\n"
                    "              \"SH4,    HEX 0000        / Return address saved here by BSA\\n\"\n"
                    "              \"        CLE\\n\"\n"
                    "              \"        CIL\\n\"\n"
                    "              \"        CLE\\n\"\n"
                    "              \"        CIL\\n\"\n"
                    "              \"        CLE\\n\"\n"
                    "              \"        CIL\\n\"\n"
                    "              \"        CLE\\n\"\n"
                    "              \"        CIL\\n\"\n"
                    "              \"        BUN SH4 I       / Indirect return to caller\\n\"\n"
                    "              \"        END\\n\"))\n"
                    "       (res (mano-load-program! c src))\n"
                    "       (r1-addr (cdr (assoc \"R1\" (mano-asm-symtab res))))\n"
                    "       (r2-addr (cdr (assoc \"R2\" (mano-asm-symtab res))))\n"
                    "       (sh4-addr (cdr (assoc \"SH4\" (mano-asm-symtab res))))\n"
                    "       (halted? (mano-run-until-halt! c 2000)))\n"
                    "  (and (mano-asm-ok? res)\n"
                    "       halted?\n"
                    "       (not (circuit-oscillating? c))\n"
                    "       (= (circuit-mem-read-word c ram r1-addr) #x0130)\n"
                    "       (= (circuit-mem-read-word c ram r2-addr) #x1300)\n"
                    "       (= (mano-read-reg c \"AC\" 16) #x1300)\n"
                    "       ;; Last call at 0x103 saved return address 0x104 at SH4\n"
                    "       (= (circuit-mem-read-word c ram sh4-addr) #x104)))",
                    "#t");
    }
}

static void test_mano_classic_indirect_pointer_loop_isz(void) {
    SCOPED_HARNESS(h, 128, 128, "mano-computer", "") {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic mano))", err, sizeof(err)));

        /* Classic Mano indirect pointer loop via ADD PTR I + ISZ PTR + ISZ CNT across 12-bit RAM (> 0x200) */
        eval_expect(h->cart,
                    "(let* ((c (preset-mano-computer))\n"
                    "       (ram (mano-find-ram c))\n"
                    "       (src (string-append\n"
                    "              \"/ Classic Mano Indirect Pointer Array Sum (Mano Ch. 6)\\n\"\n"
                    "              \"        ORG 100\\n\"\n"
                    "              \"        LDA ADS         / Initialize PTR <- 0x200\\n\"\n"
                    "              \"        STA PTR\\n\"\n"
                    "              \"        LDA NBR         / Initialize CNT <- -5\\n\"\n"
                    "              \"        STA CNT\\n\"\n"
                    "              \"        CLA             / AC <- 0\\n\"\n"
                    "              \"LOP,    ADD PTR I       / Indirect add M[M[PTR]]\\n\"\n"
                    "              \"        ISZ PTR         / Advance pointer\\n\"\n"
                    "              \"        ISZ CNT         / Increment negative counter, skip if 0\\n\"\n"
                    "              \"        BUN LOP         / Loop\\n\"\n"
                    "              \"        STA SUM         / Store total (10+20+30+40+50 = 150)\\n\"\n"
                    "              \"        HLT\\n\"\n"
                    "              \"ADS,    HEX 0200        / Base address of array\\n\"\n"
                    "              \"PTR,    HEX 0000\\n\"\n"
                    "              \"NBR,    DEC -5\\n\"\n"
                    "              \"CNT,    DEC 0\\n\"\n"
                    "              \"SUM,    DEC 0\\n\"\n"
                    "              \"        ORG 200         / High 12-bit data page\\n\"\n"
                    "              \"        DEC 10\\n\"\n"
                    "              \"        DEC 20\\n\"\n"
                    "              \"        DEC 30\\n\"\n"
                    "              \"        DEC 40\\n\"\n"
                    "              \"        DEC 50\\n\"\n"
                    "              \"        END\\n\"))\n"
                    "       (res (mano-load-program! c src))\n"
                    "       (sum-addr (cdr (assoc \"SUM\" (mano-asm-symtab res))))\n"
                    "       (ptr-addr (cdr (assoc \"PTR\" (mano-asm-symtab res))))\n"
                    "       (cnt-addr (cdr (assoc \"CNT\" (mano-asm-symtab res))))\n"
                    "       (halted? (mano-run-until-halt! c 2000)))\n"
                    "  (and (mano-asm-ok? res)\n"
                    "       halted?\n"
                    "       (not (circuit-oscillating? c))\n"
                    "       (= (mano-read-reg c \"AC\" 16) 150)\n"
                    "       (= (circuit-mem-read-word c ram sum-addr) 150)\n"
                    "       (= (circuit-mem-read-word c ram ptr-addr) #x205)\n"
                    "       (= (circuit-mem-read-word c ram cnt-addr) 0)))",
                    "#t");
    }
}

static void test_mano_register_ref_io_and_interrupt_cycle(void) {
    SCOPED_HARNESS(h, 128, 128, "mano-computer", "") {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
            h->cart, "(import (scheme base) (simplogic kernel) (simplogic mano))", err, sizeof(err)));

        /* 1. Exercise AND, ADD (with carry into E), CLA, CLE, CMA, CME, CIR, CIL, INC, SPA, SNA, SZA, SZE */
        eval_expect(h->cart,
                    "(let* ((c (preset-mano-computer))\n"
                    "       (ram (mano-find-ram c))\n"
                    "       (src (string-append\n"
                    "              \"        ORG 10\\n\"\n"
                    "              \"        CLA             / AC = 0\\n\"\n"
                    "              \"        SZA             / AC == 0 -> skip next\\n\"\n"
                    "              \"        HLT             / (skipped)\\n\"\n"
                    "              \"        CLE             / E = 0\\n\"\n"
                    "              \"        SZE             / E == 0 -> skip next\\n\"\n"
                    "              \"        HLT             / (skipped)\\n\"\n"
                    "              \"        INC             / AC = 1\\n\"\n"
                    "              \"        SPA             / AC >= 0 -> skip next\\n\"\n"
                    "              \"        HLT             / (skipped)\\n\"\n"
                    "              \"        CMA             / AC = 0xFFFE (negative)\\n\"\n"
                    "              \"        SNA             / AC < 0 -> skip next\\n\"\n"
                    "              \"        HLT             / (skipped)\\n\"\n"
                    "              \"        AND MASK        / AC = 0xFFFE & 0x00F0 = 0x00F0\\n\"\n"
                    "              \"        ADD BIG         / 0x00F0 + 0xFFF0 = 0x00E0, E = 1\\n\"\n"
                    "              \"        SZE             / E == 1 -> do NOT skip\\n\"\n"
                    "              \"        BUN EOK\\n\"\n"
                    "              \"        HLT             / (not reached)\\n\"\n"
                    "              \"EOK,    CME             / E <- 0\\n\"\n"
                    "              \"        CIR             / AC = 0x0070, E = 0\\n\"\n"
                    "              \"        CME             / E = 1\\n\"\n"
                    "              \"        CIL             / AC = 0x00E1, E = 0\\n\"\n"
                    "              \"        STA RES\\n\"\n"
                    "              \"        HLT\\n\"\n"
                    "              \"MASK,   HEX 00F0\\n\"\n"
                    "              \"BIG,    HEX FFF0\\n\"\n"
                    "              \"RES,    HEX 0000\\n\"\n"
                    "              \"        END\\n\"))\n"
                    "       (res (mano-load-program! c src))\n"
                    "       (res-addr (cdr (assoc \"RES\" (mano-asm-symtab res))))\n"
                    "       (halted? (mano-run-until-halt! c 2000)))\n"
                    "  (and (mano-asm-ok? res)\n"
                    "       halted?\n"
                    "       (= (mano-read-reg c \"AC\" 16) #x00E1)\n"
                    "       (= (circuit-mem-read-word c ram res-addr) #x00E1)\n"
                    "       (not (mano-read-flag c \"E\"))))",
                    "#t");

        /* 2. Exercise I/O (INP, OUT, SKI, SKO, ION, IOF) and Interrupt Cycle (R=1, TR<-PC, M[0]<-TR, PC<-1) */
        eval_expect(
            h->cart,
            "(let* ((c (preset-mano-computer))\n"
            "       (ram (mano-find-ram c))\n"
            "       (fgi-set (let loop ((ns (circuit-nodes c)))\n"
            "                  (if (string=? (node-label (car ns)) \"FGI-SET\") (node-id (car ns)) (loop (cdr "
            "ns)))))\n"
            "       (src (string-append\n"
            "              \"        ORG 0\\n\"\n"
            "              \"        HEX 0000        / M[0]: interrupt return PC\\n\"\n"
            "              \"        BUN ISR         / M[1]: interrupt vector\\n\"\n"
            "              \"        ORG 20\\n\"\n"
            "              \"MAIN,   LDA HI8         / AC = 0xAB00\\n\"\n"
            "              \"        SKI             / FGI=1 -> skip next\\n\"\n"
            "              \"        HLT             / (skipped)\\n\"\n"
            "              \"        INP             / AC(0-7) <- INPR (0x5A) => AC=0xAB5A, FGI<-0\\n\"\n"
            "              \"        SKO             / FGO=1 -> skip next\\n\"\n"
            "              \"        HLT             / (skipped)\\n\"\n"
            "              \"        OUT             / OUTR <- 0x5A, FGO<-0\\n\"\n"
            "              \"        STA SAVED\\n\"\n"
            "              \"        ION             / Enable interrupts (FGI=0, FGO=0 so none yet)\\n\"\n"
            "              \"        IOF             / Disable interrupts\\n\"\n"
            "              \"        ION             / Re-enable; trigger interrupt after FGO-SET\\n\"\n"
            "              \"        INC             / Executed before interrupt checked at T3\\n\"\n"
            "              \"        INC             / Interrupt returns here after ISR!\\n\"\n"
            "              \"        HLT\\n\"\n"
            "              \"ISR,    STA AFTER1      / Save AC inside ISR\\n\"\n"
            "              \"        LDA MARK\\n\"\n"
            "              \"        STA FLAG\\n\"\n"
            "              \"        LDA AFTER1\\n\"\n"
            "              \"        BUN 0 I         / Return from interrupt via M[0]\\n\"\n"
            "              \"HI8,    HEX AB00\\n\"\n"
            "              \"SAVED,  HEX 0000\\n\"\n"
            "              \"AFTER1, HEX 0000\\n\"\n"
            "              \"MARK,   HEX 0077\\n\"\n"
            "              \"FLAG,   HEX 0000\\n\"\n"
            "              \"        END\\n\"))\n"
            "       (res (mano-load-program! c src))\n"
            "       (main-addr (cdr (assoc \"MAIN\" (mano-asm-symtab res))))\n"
            "       (saved-addr (cdr (assoc \"SAVED\" (mano-asm-symtab res))))\n"
            "       (flag-addr (cdr (assoc \"FLAG\" (mano-asm-symtab res))))\n"
            "       (fgo-set (let loop ((ns (circuit-nodes c)))\n"
            "                  (if (string=? (node-label (car ns)) \"FGO-SET\") (node-id (car ns)) (loop (cdr "
            "ns))))))\n"
            "  ;; Set PC to MAIN (0x20), load INPR = 0x5A, latch FGI = 1 before starting\n"
            "  (mano-reset! c main-addr)\n"
            "  (mano-set-inpr! c #x5A)\n"
            "  (circuit-set-input! c fgi-set #t)\n"
            "  ;; Pulse FGI latch while RUN=0 so CPU does not advance yet\n"
            "  (let ((run-id (let loop ((ns (circuit-nodes c)))\n"
            "                  (if (string=? (node-label (car ns)) \"RUN\") (node-id (car ns)) (loop (cdr ns))))))\n"
            "    (circuit-set-input! c run-id #f)\n"
            "    (circuit-tick! c)\n"
            "    (circuit-set-input! c fgi-set #f)\n"
            "    (circuit-set-input! c run-id #t)\n"
            "    (circuit-reset-tick! c)\n"
            "    ;; Run until SAVED is written (OUT has cleared FGO), then assert FGO-SET to trigger interrupt\n"
            "    (let wait-out ((k 0))\n"
            "      (when (and (< k 300) (= (circuit-mem-read-word c ram saved-addr) 0))\n"
            "        (circuit-tick! c)\n"
            "        (wait-out (+ k 1))))\n"
            "    (circuit-set-input! c fgo-set #t)\n"
            "    (let ((halted? (mano-run-until-halt! c 1500)))\n"
            "      (circuit-set-input! c fgo-set #f)\n"
            "      (and halted?\n"
            "           (not (circuit-oscillating? c))\n"
            "           (= (circuit-mem-read-word c ram saved-addr) #xAB5A)\n"
            "           (= (mano-read-reg c \"OUTR\" 8) #x5A)\n"
            "           (= (circuit-mem-read-word c ram flag-addr) #x0077)\n"
            "           (= (mano-read-reg c \"AC\" 16) #xAB5C)\n"
            "           (not (mano-read-flag c \"IEN\"))\n"
            "           (not (mano-read-flag c \"R\"))\n"
            "           (not (mano-read-flag c \"FGI\"))\n"
            "           (> (circuit-mem-read-word c ram 0) main-addr)))))",
            "#t");
    }
}

static void test_mano_cli_asm_loader_and_cartridge_render(void) {
    char cart_path[512] = {};
    SUMMA_TEST_ASSERT(resolve_cartridge(cart_path, sizeof(cart_path)));

    char asm_path[128] = {};
    snprintf(asm_path, sizeof(asm_path), "/tmp/simplogic_mano_prog_%ld.asm", (long)getpid());
    remove(asm_path);

    const char* prog = "/ Headless CLI --mano-asm loader program\n"
                       "        ORG 0\n"
                       "        LDA A\n"
                       "        ADD B\n"
                       "        STA C\n"
                       "        HLT\n"
                       "A,      DEC 19\n"
                       "B,      DEC 23\n"
                       "C,      DEC 0\n"
                       "        END\n";

    FILE* f = fopen(asm_path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        size_t len = strlen(prog);
        size_t nw  = fwrite(prog, 1, len, f);
        int    rc  = fclose(f);
        SUMMA_TEST_ASSERT(nw == len && rc == 0);
    }

    SCOPED_HARNESS(h, 1200, 760, "mano-computer", asm_path) {
        SUMMA_TEST_ASSERT(h != nullptr && h->ok);
        char err[256] = {};
        SUMMA_TEST_ASSERT(km_cartridge_load_file(h->cart, cart_path, err, sizeof(err)));

        /* Step headless frames and verify live assembly load, execution to HALT, and rasterization */
        for (int i = 0; i < 16; ++i) {
            bool rasterize = (i == 15);
            SUMMA_TEST_ASSERT(km_cartridge_step(h->cart, 0.25f, rasterize, err, sizeof(err)));
        }

        const SummaDron* st_preset = km_engine_get_state(&h->eng, "preset");
        const SummaDron* st_ortho  = km_engine_get_state(&h->eng, "all-wires-orthogonal");
        const SummaDron* st_osc    = km_engine_get_state(&h->eng, "oscillating");
        const SummaDron* st_nodes  = km_engine_get_state(&h->eng, "nodes");
        SUMMA_TEST_ASSERT(st_preset != nullptr && st_ortho != nullptr && st_osc != nullptr && st_nodes != nullptr);
        if (st_preset && st_ortho && st_osc && st_nodes) {
            SUMMA_TEST_ASSERT(st_preset->type == SummaDronString &&
                              st_preset->as.slice.len == strlen("mano-computer") &&
                              memcmp(st_preset->as.slice.data, "mano-computer", st_preset->as.slice.len) == 0);
            SUMMA_TEST_ASSERT(st_ortho->as.boolean);
            SUMMA_TEST_ASSERT(!st_osc->as.boolean);
            SUMMA_TEST_ASSERT(st_nodes->as.integer > 500);
        }

        /* Finish program to HALT and verify 19 + 23 = 42 in AC and M[C] + BIN/OCT/HEX live disasm */
        eval_expect(h->cart,
                    "(let* ((halted? (mano-run-until-halt! circuit 500))\n"
                    "       (ram (mano-find-ram circuit))\n"
                    "       (c-addr (cdr (assoc \"C\" mano-symtab)))\n"
                    "       (d-hex (mano-disassemble-range circuit ram 0 4 'hex mano-symtab))\n"
                    "       (d-oct (mano-disassemble-range circuit ram 0 4 'oct mano-symtab))\n"
                    "       (d-bin (mano-disassemble-range circuit ram 0 4 'bin mano-symtab)))\n"
                    "  (and halted?\n"
                    "       (= (mano-read-reg circuit \"AC\" 16) 42)\n"
                    "       (= (circuit-mem-read-word circuit ram c-addr) 42)\n"
                    "       (string=? (car d-hex) \"000: 2004  LDA A\")\n"
                    "       (string=? (car d-oct) \"000: 020004  LDA A\")\n"
                    "       (string=? (car d-bin) \"000: 0010000000000100  LDA A\")))",
                    "#t");

        /* Verify rasterized canvas contains drawn Mano computer geometry */
        KmColor c0   = km_fb_get_pixel(&h->eng.fb, 185, 12);
        bool    diff = false;
        for (uint32_t y = 40; y < 720 && !diff; y += 12) {
            for (uint32_t x = 220; x < 940; x += 12) {
                KmColor cp = km_fb_get_pixel(&h->eng.fb, x, y);
                if (cp.r != c0.r || cp.g != c0.g || cp.b != c0.b) {
                    diff = true;
                    break;
                }
            }
        }
        SUMMA_TEST_ASSERT(diff);
    }

    remove(asm_path);
}

int main(int argc, char** argv) {
    summa_test_begin("mano", argc, argv);
    SUMMA_TEST_RUN(test_ram_12bit_addressing_and_8bit_compat);
    SUMMA_TEST_RUN(test_mano_two_pass_assembler_and_disassembler);
    SUMMA_TEST_RUN(test_mano_classic_addition_loop);
    SUMMA_TEST_RUN(test_mano_classic_subroutine_bsa);
    SUMMA_TEST_RUN(test_mano_classic_indirect_pointer_loop_isz);
    SUMMA_TEST_RUN(test_mano_register_ref_io_and_interrupt_cycle);
    SUMMA_TEST_RUN(test_mano_cli_asm_loader_and_cartridge_render);
    return summa_test_end();
}
