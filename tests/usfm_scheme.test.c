#define SUMMA_USFM_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_USFM_SCHEME_IMPLEMENTATION

#include <summa/usfm/usfm_scheme.h>
#include <summa/usfm/usfm_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_usfm_scheme_close_all();
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        if (err.had) {
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
        }
        SUMMA_TEST_ASSERT_MSG(!err.had && res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res), expr);
    }
}

static void assert_scm_error(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        SUMMA_TEST_ASSERT_MSG(err.had, expr);
    }
}

#define GEN_USFM                                                                        \
    "\\\\id GEN Test\\n\\\\h Genesis\\n\\\\c 1\\n\\\\s1 The Creation\\n\\\\p\\n"        \
    "\\\\v 1 In the beginning\\\\f + \\\\fr 1:1 \\\\ft Or, first\\\\f* God created.\\n" \
    "\\\\v 2 \\\\wj Let there be light.\\\\wj*\\n\\\\c 2\\n\\\\p\\n\\\\v 1 Thus the heavens were finished.\\n"

static void define_bible(SummaSchemeEnvironment env) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env,
                                                      "(begin (define b (usfm-bible-make))"
                                                      "       (define code (usfm-bible-add-book! b \"" GEN_USFM "\"))"
                                                      "       (usfm-bible-sort! b))",
                                                      &res);
        SUMMA_TEST_ASSERT(!err.had);
    }
}

void test_usfm_scheme_books_and_refs(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_usfm_scheme_register(env));
        define_bible(env);
        assert_scm_true(env, "(equal? code \"GEN\")");
        assert_scm_true(env, "(equal? (usfm-bible-books b) '((\"GEN\" 1 2)))");
        assert_scm_true(env, "(not (usfm-bible-add-book! b \"no markers here\"))");
        assert_scm_true(env, "(equal? (usfm-book-name \"JHN\") \"John\")");
        assert_scm_true(env, "(and (equal? (usfm-book-code \"Psalm\") \"PSA\") (not (usfm-book-code \"Nope\")))");
        assert_scm_true(env, "(equal? (usfm-parse-ref \"John 3:16-18\") '(\"JHN\" 3 16 18))");
        assert_scm_true(env, "(equal? (usfm-parse-ref \"Gen 2\") '(\"GEN\" 2 1 1))");
        assert_scm_true(env, "(not (usfm-parse-ref \"Nowhere 1:1\"))");
        assert_scm_true(env, "(equal? (usfm-map-anchor b \"GEN\" 1 2 #f) '(\"GEN\" 1 2))");
        assert_scm_true(env, "(not (usfm-map-anchor b \"JHN\" 3 16 #f))");
        assert_scm_true(env, "(and (not (usfm-bible-lxx? b)) (usfm-bible-set-lxx! b #t) (usfm-bible-lxx? b))");
        assert_scm_error(env, "(usfm-bible-books 9999)");
        assert_scm_error(env, "(usfm-parse-ref 3)");
    }
}

void test_usfm_scheme_chapter_text_and_search(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_usfm_scheme_register(env));
        define_bible(env);
        assert_scm_true(env,
                        "(let* ((ch (usfm-chapter b \"GEN\" 1)) (blocks (car ch)) (notes (cadr ch)))"
                        "  (and (equal? (car (car (list-ref (assq 'section blocks) 2))) \"The Creation\")"
                        "       (= 1 (length notes))"
                        "       (equal? (list-ref (car notes) 3) \"Or, first\")"
                        "       (let ((spans (list-ref (list-ref blocks 2) 2)))"
                        "         (and (memv 1 (map (lambda (s) (list-ref s 5)) spans))"
                        "              (memq 'wj (apply append (map (lambda (s) (list-ref s 4)) spans)))"
                        "              #t))))");
        assert_scm_true(env, "(not (usfm-chapter b \"GEN\" 9))");
        assert_scm_true(env, "(equal? (usfm-verse-text b \"GEN\" 1 2) \"Let there be light.\")");
        assert_scm_true(env, "(not (usfm-verse-text b \"GEN\" 1 40))");
        assert_scm_true(env,
                        "(let ((hits (usfm-search b \"heavens\")))"
                        "  (and (= 1 (length hits)) (equal? (list (car (car hits)) (cadr (car hits)) (caddr (car "
                        "hits))) '(\"GEN\" 2 1))))");
        assert_scm_true(env, "(null? (usfm-search b \"zebra\"))");
        assert_scm_true(env, "(and (usfm-bible-free! b) (not (usfm-bible-free! b)))");
    }
}

void test_usfm_scheme_vpl(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_usfm_scheme_register(env));
        assert_scm_true(
            env,
            "(let ((v (usfm-bible-from-vpl (string->utf8 \"Ge 1:1 VPL beginning.\\nPsa 23:1 Shepherd.\\n\"))))"
            "  (and v (equal? (map car (usfm-bible-books v)) '(\"GEN\" \"PSA\"))"
            "       (equal? (usfm-verse-text v \"PSA\" 23 1) \"Shepherd.\")))");
        assert_scm_true(env, "(not (usfm-bible-from-vpl \"\"))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("usfm_scheme", argc, argv);
    SUMMA_TEST_RUN(test_usfm_scheme_books_and_refs);
    SUMMA_TEST_RUN(test_usfm_scheme_chapter_text_and_search);
    SUMMA_TEST_RUN(test_usfm_scheme_vpl);
    return summa_test_end();
}
