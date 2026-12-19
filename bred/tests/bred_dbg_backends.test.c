#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg_backends.h>
#include <bred/bred_dbg_backends.h> /* verify include guard */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

static BredMiRecord parse_mi_rec(const char* line) {
    BredMiRecord r = {0};
    (void)bred_mi_parse_line(line, &r);
    return r;
}

static void free_mi_rec(BredMiRecord r) {
    bred_mi_record_free(&r);
}
#define SCOPED_MI(var, line) SUMMA_TEST_SCOPED_VALUE(BredMiRecord, var, parse_mi_rec(line), free_mi_rec)

typedef char* BredOwnedStr;
static void   free_str(BredOwnedStr s) {
    free(s);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(BredOwnedStr, var, init, free_str)

static void test_gdb_mi_parser_transcript(void) {
    const char* stop_line = "*stopped,reason=\"breakpoint-hit\",bkptno=\"1\",frame={addr=\"0x00401020\",func=\"main\","
                            "fullname=\"/src/app.c\",line=\"14\"},thread-id=\"1\"";
    SCOPED_MI(rec, stop_line) {
        SUMMA_TEST_ASSERT_EQ('*', rec.type);
        SUMMA_TEST_ASSERT_EQ_STR("stopped", rec.rec_class);
        SUMMA_TEST_ASSERT_EQ_STR("breakpoint-hit", bred_mi_get_str(rec.results, "reason"));
        SUMMA_TEST_ASSERT_EQ_STR("1", bred_mi_get_str(rec.results, "thread-id"));
        const BredMiValue* fr = bred_mi_get(rec.results, "frame");
        SUMMA_TEST_ASSERT(fr != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("main", bred_mi_get_str(fr, "func"));
        SUMMA_TEST_ASSERT_EQ_STR("/src/app.c", bred_mi_get_str(fr, "fullname"));
        SUMMA_TEST_ASSERT_EQ_STR("14", bred_mi_get_str(fr, "line"));
    }

    const char* res_line =
        "42^done,stack=[frame={level=\"0\",func=\"foo\",line=\"9\"},frame={level=\"1\",func=\"main\",line=\"21\"}]";
    SCOPED_MI(rec, res_line) {
        SUMMA_TEST_ASSERT_EQ('^', rec.type);
        SUMMA_TEST_ASSERT(rec.has_token);
        SUMMA_TEST_ASSERT_EQ(42u, rec.token);
        SUMMA_TEST_ASSERT_EQ_STR("done", rec.rec_class);
        const BredMiValue* st = bred_mi_get(rec.results, "stack");
        SUMMA_TEST_ASSERT(st != nullptr && st->kind == BRED_MI_VAL_LIST);
        SUMMA_TEST_ASSERT_EQ(2u, st->pair_count);
        SUMMA_TEST_ASSERT_EQ_STR("foo", bred_mi_get_str(st->pairs[0].val, "func"));
    }

    const char* stream_line = "~\"hello \\\"gdb\\\"\\n\"";
    SCOPED_MI(rec, stream_line) {
        SUMMA_TEST_ASSERT_EQ('~', rec.type);
        SUMMA_TEST_ASSERT(rec.stream_text != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("hello \"gdb\"\n", rec.stream_text);
    }
}

static void test_dap_framing_and_stop_reasons(void) {
    char        buf[256];
    const char* body =
        "{\"type\":\"event\",\"event\":\"stopped\",\"body\":{\"reason\":\"breakpoint\",\"threadId\":1}}";
    snprintf(buf, sizeof(buf), "Content-Length: %zu\r\n\r\n%s", strlen(body), body);
    size_t blen = strlen(buf);
    char*  json = nullptr;
    size_t jlen = 0;
    SUMMA_TEST_ASSERT(bred_dap_extract_frame(buf, &blen, &json, &jlen));
    SCOPED_STR(owned, json) {
        SUMMA_TEST_ASSERT_EQ(strlen(body), jlen);
        SUMMA_TEST_ASSERT_EQ_STR(body, owned);
        SUMMA_TEST_ASSERT_EQ(0u, blen);
    }

    /* Partial frame waits cleanly */
    snprintf(buf, sizeof(buf), "Content-Length: 50\r\n\r\n{\"short\":true}");
    blen = strlen(buf);
    SUMMA_TEST_ASSERT(!bred_dap_extract_frame(buf, &blen, &json, &jlen));
    SUMMA_TEST_ASSERT(json == nullptr);

    BredDbgStopReason sr = BRED_DBG_STOP_NONE;
    SUMMA_TEST_ASSERT(bred_dap_parse_stop_reason("breakpoint", &sr));
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, sr);
    SUMMA_TEST_ASSERT(bred_dap_parse_stop_reason("step", &sr));
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_STEP, sr);
}

static void test_lldb_cli_parsers(void) {
    const char*    threads_txt = "* thread #1, queue = 'com.apple.main-thread', stop reason = breakpoint 1.1\n"
                                 "  thread #2, name = 'worker', stop reason = signal SIGSTOP\n";
    BredDbgThread* th          = nullptr;
    size_t         tc          = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_threads(threads_txt, &th, &tc));
    SUMMA_TEST_ASSERT_EQ(2u, tc);
    SUMMA_TEST_ASSERT_EQ(1, th[0].id);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, th[0].stop_reason);
    SUMMA_TEST_ASSERT_EQ_STR("worker", th[1].name);
    free(th);

    const char*   bt_txt = "  * frame #0: 0x0000000100003f20 demo`step(x=3) at /tmp/demo.c:18:5\n"
                           "    frame #1: 0x0000000100003fa0 demo`main at /tmp/demo.c:30:9\n";
    BredDbgFrame* fr     = nullptr;
    size_t        fc     = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_frames(bt_txt, &fr, &fc));
    SUMMA_TEST_ASSERT_EQ(2u, fc);
    SUMMA_TEST_ASSERT_EQ_STR("step", fr[0].func);
    SUMMA_TEST_ASSERT_EQ_STR("/tmp/demo.c", fr[0].raw_file);
    SUMMA_TEST_ASSERT_EQ(18u, fr[0].line);
    SUMMA_TEST_ASSERT_EQ(5u, fr[0].col);
    SUMMA_TEST_ASSERT_EQ_STR("main", fr[1].func);
    free(fr);

    const char* vars_txt = "(int) count = 42\n"
                           "(double) speed = 3.5\n"
                           "(const char *) name = \"bred\"\n";
    BredDbgVar* vs       = nullptr;
    size_t      vc       = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_vars(vars_txt, &vs, &vc));
    SUMMA_TEST_ASSERT_EQ(3u, vc);
    SUMMA_TEST_ASSERT_EQ_STR("count", vs[0].name);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_INT, vs[0].val_kind);
    SUMMA_TEST_ASSERT_EQ(42, vs[0].scalar.i64);
    SUMMA_TEST_ASSERT_EQ_STR("speed", vs[1].name);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_FLOAT, vs[1].val_kind);
    bred_dbg_vars_free(vs, vc);

    const char*      regs_txt = "  x0 = 0x000000000000002a\n  sp = 0x000000016fdfe800\n";
    BredDbgRegister* rs       = nullptr;
    size_t           rc       = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_registers(regs_txt, &rs, &rc));
    SUMMA_TEST_ASSERT_EQ(2u, rc);
    SUMMA_TEST_ASSERT_EQ_STR("x0", rs[0].name);
    free(rs);

    const char* mem_txt = "0x100004000: 41 42 43 44 de ad be ef\n";
    uint8_t*    bytes   = nullptr;
    size_t      blen    = 0;
    uint64_t    base    = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_memory(mem_txt, &bytes, &blen, &base));
    SUMMA_TEST_ASSERT_EQ(0x100004000ULL, base);
    SUMMA_TEST_ASSERT_EQ(8u, blen);
    SUMMA_TEST_ASSERT_EQ(0x41u, bytes[0]);
    SUMMA_TEST_ASSERT_EQ(0xefu, bytes[7]);
    free(bytes);
}

static void test_backend_auto_select(void) {
    char               exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind k                  = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, exe, sizeof(exe));
#if defined(__APPLE__)
    SUMMA_TEST_ASSERT(k == BRED_DBG_BACKEND_DAP || k == BRED_DBG_BACKEND_LLDB_CLI);
    SUMMA_TEST_ASSERT(exe[0] != '\0');
#else
    (void)k;
#endif
}

int main(int argc, char** argv) {
    summa_test_begin("bred_dbg_backends", argc, argv);
    SUMMA_TEST_RUN(test_gdb_mi_parser_transcript);
    SUMMA_TEST_RUN(test_dap_framing_and_stop_reasons);
    SUMMA_TEST_RUN(test_lldb_cli_parsers);
    SUMMA_TEST_RUN(test_backend_auto_select);
    return summa_test_end();
}
