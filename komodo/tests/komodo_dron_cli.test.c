#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_dron_cli.h>
#include <komodo/km_dron_cli.h> /* verify include guard */
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <unistd.h>

static const char* const LEVEL = "^Level {\n"
                                 "  :name \"Ashmoor\"\n"
                                 "  :entities (@hero/1 @hero/2)\n"
                                 "  :at (1.5 -2)\n"
                                 "  :tiles #x\"000102\"\n"
                                 "}\n";

static char s_paths[8][1024];
static char s_out[4096];
static char s_err[4096];

/* A path in the test's own directory; up to eight at a time. */
static char* in_tmp(const char* name) {
    static size_t next = 0;
    const char*   dir  = getenv("TEST_TMPDIR");
    char*         path = s_paths[next++ % 8u];
    snprintf(path, sizeof(s_paths[0]), "%s/%s", dir ? dir : "/tmp", name);
    return path;
}

static size_t slurp_stream(FILE* f, char* buf, size_t cap) {
    rewind(f);
    const size_t len = fread(buf, 1u, cap - 1u, f);
    buf[len]         = '\0';
    fclose(f);
    return len;
}

static size_t slurp(const char* path, char* buf, size_t cap) {
    FILE* f = fopen(path, "rb");
    buf[0]  = '\0';
    return f ? slurp_stream(f, buf, cap) : 0u;
}

static void spit(const char* path, const char* data, size_t len) {
    FILE* f = fopen(path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    SUMMA_TEST_ASSERT(fwrite(data, 1u, len, f) == len);
    SUMMA_TEST_ASSERT(fclose(f) == 0);
}

/* Runs `komodo dron a b`, leaving what it printed in s_out and s_err. */
static int run(char* a, char* b) {
    char*     argv[] = {a, b};
    FILE*     out    = tmpfile();
    FILE*     err    = tmpfile();
    const int code   = km_dron_cli(!a ? 0 : !b ? 1 : 2, argv, out, err);
    slurp_stream(out, s_out, sizeof(s_out));
    slurp_stream(err, s_err, sizeof(s_err));
    return code;
}

static bool fails_with(char* a, char* b, const char* what, const char* hint) {
    const int  code = run(a, b);
    const bool ok   = code != 0 && s_out[0] == '\0' && strstr(s_err, what) && strstr(s_err, hint);
    if (!ok)
        printf("    wanted: %s ... %s\n    got:    %d %s\n", what, hint, code, s_err);
    return ok;
}

static void test_dron_cli_usage(void) {
    char help[]  = "--help";
    char h[]     = "-h";
    char bogus[] = "--bogus";
    SUMMA_TEST_ASSERT(run(help, nullptr) == 0);
    SUMMA_TEST_ASSERT(strstr(s_out, "komodo dron <in> [out]"));
    SUMMA_TEST_ASSERT(s_err[0] == '\0');
    SUMMA_TEST_ASSERT(run(h, nullptr) == 0);
    SUMMA_TEST_ASSERT(fails_with(nullptr, nullptr, "komodo dron <in> [out]", ".dronb"));
    SUMMA_TEST_ASSERT(fails_with(bogus, nullptr, "--bogus", "komodo dron <in> [out]"));
}

static void test_dron_cli_converts_both_ways(void) {
    char*  text   = in_tmp("level.dron");
    char*  binary = in_tmp("level.dronb");
    char*  back   = in_tmp("back.dron");
    char   buf[1024];
    size_t len = 0;
    spit(text, LEVEL, strlen(LEVEL));

    SUMMA_TEST_ASSERT(run(text, binary) == 0);
    len = slurp(binary, buf, sizeof(buf));
    SUMMA_TEST_ASSERT(len > 5u && memcmp(buf, "DRON\x01", 5u) == 0);

    SUMMA_TEST_ASSERT(run(binary, back) == 0);
    SUMMA_TEST_ASSERT(slurp(back, buf, sizeof(buf)) == strlen(LEVEL));
    SUMMA_TEST_ASSERT_EQ_STR(LEVEL, buf);

    /* Without an output file, the text goes to stdout. */
    SUMMA_TEST_ASSERT(run(binary, nullptr) == 0);
    SUMMA_TEST_ASSERT_EQ_STR(LEVEL, s_out);
    SUMMA_TEST_ASSERT(s_err[0] == '\0');
}

static void test_dron_cli_errors_say_where_and_what_to_do(void) {
    char* bad              = in_tmp("bad.dron");
    char* cut              = in_tmp("cut.dronb");
    char* new              = in_tmp("new.dronb");
    char*      out         = in_tmp("out.dronb");
    const char cut_bytes[] = {'D', 'R', 'O', 'N', 1, 6};
    const char new_bytes[] = {'D', 'R', 'O', 'N', 2, 0, 0, 0, 0, 0, 0, 0};
    spit(bad, "{:hp 1\n :mp }", 13u);
    spit(cut, cut_bytes, sizeof(cut_bytes));
    spit(new, new_bytes, sizeof(new_bytes));

    SUMMA_TEST_ASSERT(fails_with(bad, out, "bad.dron:2:6: ", "Fix the text"));
    SUMMA_TEST_ASSERT(access(out, F_OK) != 0);
    SUMMA_TEST_ASSERT(fails_with(cut, nullptr, "cut.dronb: ", "damaged"));
    SUMMA_TEST_ASSERT(fails_with(new, nullptr, "new.dronb: unsupported DRON binary version", "newer"));
    SUMMA_TEST_ASSERT(fails_with(in_tmp("none.dron"), nullptr, "none.dron: No such file", "Check the path"));

    spit(bad, "{:hp 1}", 7u);
    SUMMA_TEST_ASSERT(fails_with(bad, in_tmp("no-dir/out.dronb"), "no-dir/out.dronb: No such file", "folder"));
}

static void test_cartridges_can_import_summa_dron(void) {
    KmEngine eng;
    char     err[256] = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 64, 64, 1));
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(cart,
                                             "(import (summa dron))\n"
                                             "(km/set-state! \"hp\" (dron-ref (dron-parse \"{:hp 12}\") ':hp))\n",
                                             err,
                                             sizeof(err)));
    char* snap = km_engine_snapshot_dron(&eng, false, nullptr);
    SUMMA_TEST_ASSERT(snap && strstr(snap, "12"));
    free(snap);
    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_dron_cli", argc, argv);
    SUMMA_TEST_RUN(test_dron_cli_usage);
    SUMMA_TEST_RUN(test_dron_cli_converts_both_ways);
    SUMMA_TEST_RUN(test_dron_cli_errors_say_where_and_what_to_do);
    SUMMA_TEST_RUN(test_cartridges_can_import_summa_dron);
    return summa_test_end();
}
