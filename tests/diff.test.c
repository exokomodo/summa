#define SUMMA_DIFF_IMPLEMENTATION
#include <summa/diff/diff.h>
#include <summa/diff/diff.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <string.h>

static void destroy_diff_script(SummaDiffScript sc) {
    summa_diff_script_free(&sc);
}

static void destroy_diff_buf(SummaDiffBuffer buf) {
    summa_diff_buffer_free(&buf);
}

static void destroy_diff_patch(SummaDiffPatch patch) {
    summa_diff_patch_free(&patch);
}

static void destroy_diff_merge(SummaDiffMergeResult res) {
    summa_diff_merge_result_free(&res);
}

#define SCOPED_DIFF_SCRIPT(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaDiffScript, var, (SummaDiffScript){0}, destroy_diff_script)
#define SCOPED_DIFF_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaDiffBuffer, var, (SummaDiffBuffer){0}, destroy_diff_buf)
#define SCOPED_DIFF_PATCH(var) SUMMA_TEST_SCOPED_VALUE(SummaDiffPatch, var, (SummaDiffPatch){0}, destroy_diff_patch)
#define SCOPED_DIFF_MERGE(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaDiffMergeResult, var, (SummaDiffMergeResult){0}, destroy_diff_merge)

static void verify_script_reconstructs(const char* old_s, const char* new_s, SummaDiffAlgo algo) {
    SCOPED_DIFF_SCRIPT(sc)
    SCOPED_DIFF_BUF(recon_old)
    SCOPED_DIFF_BUF(recon_new) {
        SummaDiffOptions opts = summa_diff_options_default();
        opts.algo             = algo;
        SUMMA_TEST_ASSERT(summa_diff_lines(old_s, strlen(old_s), new_s, strlen(new_s), &opts, &sc) == SUMMA_DIFF_OK);

        SUMMA_TEST_ASSERT(summa_diff__buf_append(&recon_old, "", 0u));
        SUMMA_TEST_ASSERT(summa_diff__buf_append(&recon_new, "", 0u));
        for (size_t i = 0u; i < sc.count; ++i) {
            const SummaDiffEdit* ed = &sc.edits[i];
            if (ed->op != SUMMA_DIFF_INSERT) {
                SUMMA_TEST_ASSERT(summa_diff__buf_append(&recon_old, ed->text, ed->len));
                if (ed->has_newline) {
                    SUMMA_TEST_ASSERT(summa_diff__buf_append_char(&recon_old, '\n'));
                }
            }
            if (ed->op != SUMMA_DIFF_DELETE) {
                SUMMA_TEST_ASSERT(summa_diff__buf_append(&recon_new, ed->text, ed->len));
                if (ed->has_newline) {
                    SUMMA_TEST_ASSERT(summa_diff__buf_append_char(&recon_new, '\n'));
                }
            }
        }
        SUMMA_TEST_ASSERT_EQ_STR(old_s, recon_old.data);
        SUMMA_TEST_ASSERT_EQ_STR(new_s, recon_new.data);
    }
}

void test_diff_myers_basic_and_edge_cases(void) {
    static const char* PAIRS[][2] = {
        {"", ""},
        {"", "a\n"},
        {"a\n", ""},
        {"a\n", "a\n"},
        {"a\n", "b\n"},
        {"a\nb\n", "b\na\n"},
        {"a\nb\nc\n", "a\nc\n"},
        {"a\nc\n", "a\nb\nc\n"},
        {"a\nb\nc\n", "x\nb\ny\n"},
        {"a\nb\nc\nd\ne\nf\n", "a\nX\nc\nd\nY\nf\n"},
        {"no-nl", "no-nl"},
        {"no-nl", "no-nl\n"},
        {"no-nl\n", "no-nl"},
        {"one\ntwo", "one\ntwo\nthree"},
        {"x\nx\nx\n", "x\ny\nx\n"},
        {"a\nb\nc\nb\na\n", "b\na\nc\na\nb\n"},
        {"1\n2\n3\n4\n5\n", "5\n4\n3\n2\n1\n"},
        {"alpha\nbeta\ngamma\n", "delta\nalpha\nepsilon\ngamma\nzeta\n"},
        {"a\nb\n", "a\nb\nc\nd\n"},
        {"a\nb\nc\nd\n", "c\nd\n"},
        {"\n\n\n", "\n"},
        {"\n", "\n\n\n"},
        {"p\nq\nr\ns\n", "q\nr\nt\ns\nu\n"},
        {"foo\nbar\nbaz\nqux\n", "foo\nbaz\nbar\nqux\n"},
        {"A\nB\nC\nA\nB\nB\nA\n", "C\nB\nA\nB\nA\nC\n"},
        {"line1\nline2\nline3\n", "line1\nline2a\nline2b\nline3\n"},
        {"m\nn\no\n", "p\nq\nr\ns\nt\n"},
        {"header\n}\nbody\n}\nfooter\n", "header\n}\nnew_body\n}\nbody\n}\nfooter\n"},
    };
    for (size_t i = 0u; i < sizeof(PAIRS) / sizeof(PAIRS[0]); ++i) {
        verify_script_reconstructs(PAIRS[i][0], PAIRS[i][1], SUMMA_DIFF_ALGO_MYERS);
        verify_script_reconstructs(PAIRS[i][0], PAIRS[i][1], SUMMA_DIFF_ALGO_PATIENCE);
    }
}

void test_diff_patience_and_options(void) {
    static const char OLD_SRC[] = "fn a() {\n"
                                  "  work_a();\n"
                                  "}\n"
                                  "fn b() {\n"
                                  "  work_b();\n"
                                  "}\n";
    static const char NEW_SRC[] = "fn b() {\n"
                                  "  work_b();\n"
                                  "}\n"
                                  "fn c() {\n"
                                  "  work_c();\n"
                                  "}\n"
                                  "fn a() {\n"
                                  "  work_a();\n"
                                  "}\n";
    verify_script_reconstructs(OLD_SRC, NEW_SRC, SUMMA_DIFF_ALGO_PATIENCE);

    SCOPED_DIFF_SCRIPT(sc_crlf)
    SCOPED_DIFF_SCRIPT(sc_ws)
    SCOPED_DIFF_SCRIPT(sc_strict) {
        static const char A[] = "hello  \r\nworld\r\n";
        static const char B[] = "hello\nworld\n";

        SummaDiffOptions opts = summa_diff_options_default();
        SUMMA_TEST_ASSERT(summa_diff_lines(A, strlen(A), B, strlen(B), &opts, &sc_strict) == SUMMA_DIFF_OK);
        SummaDiffStats st_strict = summa_diff_stats(&sc_strict, 3u);
        SUMMA_TEST_ASSERT(st_strict.deleted_lines == 2u && st_strict.inserted_lines == 2u);

        opts.ignore_crlf        = true;
        opts.ignore_trailing_ws = true;
        SUMMA_TEST_ASSERT(summa_diff_lines(A, strlen(A), B, strlen(B), &opts, &sc_ws) == SUMMA_DIFF_OK);
        SummaDiffStats st_ws = summa_diff_stats(&sc_ws, 3u);
        SUMMA_TEST_ASSERT_EQ_INT(2, (int)st_ws.equal_lines);
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)st_ws.deleted_lines);
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)st_ws.inserted_lines);
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)st_ws.hunk_count);

        opts.ignore_trailing_ws = false;
        SUMMA_TEST_ASSERT(summa_diff_lines(A, strlen(A), B, strlen(B), &opts, &sc_crlf) == SUMMA_DIFF_OK);
        SummaDiffStats st_crlf = summa_diff_stats(&sc_crlf, 3u);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)st_crlf.equal_lines);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)st_crlf.deleted_lines);
    }
}

void test_diff_unified_and_patch_roundtrip(void) {
    static const char OLD_TXT[] = "l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\n";
    static const char NEW_TXT[] = "l1\nl2_mod\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\n";

    SCOPED_DIFF_BUF(uni)
    SCOPED_DIFF_BUF(fwd)
    SCOPED_DIFF_BUF(rev)
    SCOPED_DIFF_BUF(shifted)
    SCOPED_DIFF_BUF(no_nl_uni)
    SCOPED_DIFF_BUF(no_nl_fwd)
    SCOPED_DIFF_BUF(no_nl_rev)
    SCOPED_DIFF_BUF(ident) {
        SummaDiffOptions opts = summa_diff_options_default();
        opts.context_lines    = 1u;

        SUMMA_TEST_ASSERT(
            summa_diff_unified(OLD_TXT, strlen(OLD_TXT), OLD_TXT, strlen(OLD_TXT), "a/f", "b/f", &opts, &ident) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)ident.len);

        SUMMA_TEST_ASSERT(
            summa_diff_unified(OLD_TXT, strlen(OLD_TXT), NEW_TXT, strlen(NEW_TXT), "a/f", "b/f", &opts, &uni) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT(strstr(uni.data, "--- a/f\n+++ b/f\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(uni.data, "@@ -1,3 +1,3 @@\n") != nullptr);

        SUMMA_TEST_ASSERT(summa_diff_apply_unified(OLD_TXT, strlen(OLD_TXT), uni.data, uni.len, false, &fwd) ==
                          SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT_EQ_STR(NEW_TXT, fwd.data);

        SUMMA_TEST_ASSERT(summa_diff_apply_unified(NEW_TXT, strlen(NEW_TXT), uni.data, uni.len, true, &rev) ==
                          SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT_EQ_STR(OLD_TXT, rev.data);

        /* Shifted lines (2 extra header lines prepended) still apply cleanly */
        static const char SHIFTED_OLD[] = "pre1\npre2\nl1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\n";
        static const char SHIFTED_NEW[] = "pre1\npre2\nl1\nl2_mod\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nl11\n";
        SUMMA_TEST_ASSERT(summa_diff_apply_unified(
                              SHIFTED_OLD, strlen(SHIFTED_OLD), uni.data, uni.len, false, &shifted) == SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT_EQ_STR(SHIFTED_NEW, shifted.data);

        /* Missing trailing newline */
        static const char NN_OLD[] = "alpha\nbeta";
        static const char NN_NEW[] = "alpha\ngamma";
        SUMMA_TEST_ASSERT(
            summa_diff_unified(NN_OLD, strlen(NN_OLD), NN_NEW, strlen(NN_NEW), "a/n", "b/n", nullptr, &no_nl_uni) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT(strstr(no_nl_uni.data, "\\ No newline at end of file\n") != nullptr);
        SUMMA_TEST_ASSERT(
            summa_diff_apply_unified(NN_OLD, strlen(NN_OLD), no_nl_uni.data, no_nl_uni.len, false, &no_nl_fwd) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT_EQ_STR(NN_NEW, no_nl_fwd.data);
        SUMMA_TEST_ASSERT(
            summa_diff_apply_unified(NN_NEW, strlen(NN_NEW), no_nl_uni.data, no_nl_uni.len, true, &no_nl_rev) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT_EQ_STR(NN_OLD, no_nl_rev.data);
    }
}

void test_diff_patch_errors(void) {
    SCOPED_DIFF_PATCH(p)
    SCOPED_DIFF_BUF(out) {
        static const char BAD_HDR[] = "--- a\n+++ b\n@@ bad header @@\n";
        SUMMA_TEST_ASSERT(summa_diff_parse_patch(BAD_HDR, strlen(BAD_HDR), &p) == SUMMA_DIFF_ERR_PARSE);

        static const char BAD_CNT[] = "--- a\n+++ b\n@@ -1,3 +1,2 @@\n same\n-old\n";
        SUMMA_TEST_ASSERT(summa_diff_parse_patch(BAD_CNT, strlen(BAD_CNT), &p) == SUMMA_DIFF_ERR_PARSE);

        static const char MISMATCH[] = "--- a\n+++ b\n@@ -1,1 +1,1 @@\n-expected\n+new\n";
        SUMMA_TEST_ASSERT(summa_diff_apply_unified("actual\n", 7u, MISMATCH, strlen(MISMATCH), false, &out) ==
                          SUMMA_DIFF_ERR_REJECT);
    }
}

void test_diff_merge3_clean_convergent_and_conflict(void) {
    static const char BASE[] = "line1\nline2\nline3\nline4\nline5\n";

    SCOPED_DIFF_MERGE(m_clean)
    SCOPED_DIFF_MERGE(m_conv)
    SCOPED_DIFF_MERGE(m_conf)
    SCOPED_DIFF_MERGE(m_diff3) {
        /* Disjoint changes merge cleanly */
        static const char OURS_CLEAN[]   = "LINE1\nline2\nline3\nline4\nline5\n";
        static const char THEIRS_CLEAN[] = "line1\nline2\nline3\nline4\nLINE5\n";
        SUMMA_TEST_ASSERT(summa_diff_merge3(BASE,
                                            strlen(BASE),
                                            OURS_CLEAN,
                                            strlen(OURS_CLEAN),
                                            THEIRS_CLEAN,
                                            strlen(THEIRS_CLEAN),
                                            nullptr,
                                            &m_clean) == SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT(!m_clean.has_conflicts);
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)m_clean.conflict_count);
        SUMMA_TEST_ASSERT_EQ_STR("LINE1\nline2\nline3\nline4\nLINE5\n", m_clean.output.data);

        /* Identical concurrent edit merges cleanly */
        static const char BOTH_SAME[] = "line1\nSAME\nline3\nline4\nline5\n";
        SUMMA_TEST_ASSERT(
            summa_diff_merge3(
                BASE, strlen(BASE), BOTH_SAME, strlen(BOTH_SAME), BOTH_SAME, strlen(BOTH_SAME), nullptr, &m_conv) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT(!m_conv.has_conflicts);
        SUMMA_TEST_ASSERT_EQ_STR(BOTH_SAME, m_conv.output.data);

        /* Divergent overlapping edit produces standard markers */
        static const char OURS_C[]   = "line1\nOURS\nline3\nline4\nline5\n";
        static const char THEIRS_C[] = "line1\nTHEIRS\nline3\nline4\nline5\n";
        SUMMA_TEST_ASSERT(
            summa_diff_merge3(
                BASE, strlen(BASE), OURS_C, strlen(OURS_C), THEIRS_C, strlen(THEIRS_C), nullptr, &m_conf) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT(m_conf.has_conflicts);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)m_conf.conflict_count);
        SUMMA_TEST_ASSERT_EQ_STR("line1\n<<<<<<< ours\nOURS\n=======\nTHEIRS\n>>>>>>> theirs\nline3\nline4\nline5\n",
                                 m_conf.output.data);

        /* diff3 style includes base ancestor section */
        SummaDiffMergeOptions d3 = summa_diff_merge_options_default();
        d3.diff3_style           = true;
        d3.ours_label            = "HEAD";
        d3.base_label            = "ancestor";
        d3.theirs_label          = "branch";
        SUMMA_TEST_ASSERT(
            summa_diff_merge3(BASE, strlen(BASE), OURS_C, strlen(OURS_C), THEIRS_C, strlen(THEIRS_C), &d3, &m_diff3) ==
            SUMMA_DIFF_OK);
        SUMMA_TEST_ASSERT(m_diff3.has_conflicts);
        SUMMA_TEST_ASSERT_EQ_STR("line1\n<<<<<<< HEAD\nOURS\n||||||| ancestor\nline2\n=======\nTHEIRS\n>>>>>>> "
                                 "branch\nline3\nline4\nline5\n",
                                 m_diff3.output.data);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("diff", argc, argv);
    SUMMA_TEST_RUN(test_diff_myers_basic_and_edge_cases);
    SUMMA_TEST_RUN(test_diff_patience_and_options);
    SUMMA_TEST_RUN(test_diff_unified_and_patch_roundtrip);
    SUMMA_TEST_RUN(test_diff_patch_errors);
    SUMMA_TEST_RUN(test_diff_merge3_clean_convergent_and_conflict);
    return summa_test_end();
}
