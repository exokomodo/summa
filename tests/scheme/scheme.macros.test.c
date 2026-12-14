#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

static void assert_macro_prints(const char* source, const char* expected) {
    SUMMA_TEST_SCOPED_VALUE(
        SummaSchemeEnvironment, env, summa_scheme_environment_make_global(), summa_scheme_environment_free) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, source, &result);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_SCOPED_FILE(f) {
            const SummaSchemeError p_err = summa_scheme_print(result, f.file);
            SUMMA_TEST_ASSERT(!p_err.had);
            SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
        }
        summa_scheme_value_free(&result);
    }
}

static void assert_macro_fails(const char* source, const char* needle) {
    SUMMA_TEST_SCOPED_VALUE(
        SummaSchemeEnvironment, env, summa_scheme_environment_make_global(), summa_scheme_environment_free) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, source, &result);
        SUMMA_TEST_ASSERT(err.had);
        if (needle) {
            SUMMA_TEST_ASSERT(strstr(err.message, needle) != nullptr);
        }
        summa_scheme_value_free(&result);
    }
}

static void test_macro_basic_and_underscore_wildcard(void) {
    assert_macro_prints("(define-syntax my-when "
                        "  (syntax-rules () "
                        "    ((my-when test e1 e2 ...) (if test (begin e1 e2 ...) #f)))) "
                        "(define x 1) "
                        "(my-when #t (set! x (+ x 1)) (set! x (* x 5))) "
                        "x",
                        "10");

    assert_macro_prints("(define-syntax my-unless "
                        "  (syntax-rules () "
                        "    ((my-unless test e ...) (if (not test) (begin e ...) #f)))) "
                        "(my-unless #t 99)",
                        "#f");

    assert_macro_prints("(define-syntax second-only "
                        "  (syntax-rules () "
                        "    ((second-only _ b _) b))) "
                        "(second-only 1 (+ 20 22) 3)",
                        "42");
}

static void test_macro_literals_and_recursive_cond(void) {
    assert_macro_prints("(define-syntax my-cond "
                        "  (syntax-rules (else) "
                        "    ((my-cond (else e1 e2 ...)) (begin e1 e2 ...)) "
                        "    ((my-cond (test e1 e2 ...)) (if test (begin e1 e2 ...) #f)) "
                        "    ((my-cond (test e1 e2 ...) c1 c2 ...) "
                        "     (if test (begin e1 e2 ...) (my-cond c1 c2 ...))))) "
                        "(define n 2) "
                        "(my-cond ((= n 1) 'one) ((= n 2) 'two) (else 'other))",
                        "two");
}

static void test_macro_ellipsis_and_zero_repeats(void) {
    assert_macro_prints("(define-syntax my-let "
                        "  (syntax-rules () "
                        "    ((my-let ((var val) ...) body ...) "
                        "     ((lambda (var ...) body ...) val ...)))) "
                        "(list (my-let () 7) (my-let ((x 3) (y 4)) (+ x y)))",
                        "(7 7)");

    /* Scalar pattern variable d broadcast across repeated ellipsis elements */
    assert_macro_prints("(define-syntax add-all "
                        "  (syntax-rules () "
                        "    ((add-all d x ...) (list (+ d x) ...)))) "
                        "(add-all 10 1 2 3)",
                        "(11 12 13)");
}

static void test_macro_hygiene_alpha_renames_binders(void) {
    /* Caller uses a variable literally named `tmp` as the swap target */
    assert_macro_prints("(define-syntax swap! "
                        "  (syntax-rules () "
                        "    ((swap! a b) (let ((tmp a)) (set! a b) (set! b tmp))))) "
                        "(let ((tmp 10) (z 25)) "
                        "  (swap! tmp z) "
                        "  (list tmp z))",
                        "(25 10)");

    /* Macro-introduced `t` must not shadow caller's `t` inside second argument */
    assert_macro_prints("(define-syntax my-or "
                        "  (syntax-rules () "
                        "    ((my-or) #f) "
                        "    ((my-or e) e) "
                        "    ((my-or e1 e2 ...) "
                        "     (let ((t e1)) (if t t (my-or e2 ...)))))) "
                        "(let ((t 99)) (list (my-or #f t) (my-or 5 t)))",
                        "(99 5)");

    /* Quote inside template stays verbatim */
    assert_macro_prints("(define-syntax qlet "
                        "  (syntax-rules () "
                        "    ((qlet x) (let ((k 1)) (list k 'k x))))) "
                        "(let ((k 7)) (qlet k))",
                        "(1 k 7)");
}

static void test_macro_tail_call_constant_environments_and_depth_limit(void) {
    const size_t before = summa_scheme_environment_live_count();

    SUMMA_TEST_SCOPED_VALUE(
        SummaSchemeEnvironment, env, summa_scheme_environment_make_global(), summa_scheme_environment_free) {
        SummaSchemeValue       res = {};
        const SummaSchemeError err =
            summa_scheme_eval_cstr(env,
                                   "(define-syntax tail-step "
                                   "  (syntax-rules () ((tail-step fn next acc) (fn next acc)))) "
                                   "(define (spin n acc) "
                                   "  (if (= n 0) acc (tail-step spin (- n 1) (+ acc 1)))) "
                                   "(spin 20000 0)",
                                   &res);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, res.type);
        SUMMA_TEST_ASSERT_EQ(20000, res.value.integer.value);
        summa_scheme_value_free(&res);
    }
    summa_scheme_collect_cycles();
    SUMMA_TEST_ASSERT_EQ(before, summa_scheme_environment_live_count());

    assert_macro_fails("(define-syntax loop-mac (syntax-rules () ((loop-mac x) (loop-mac x)))) (loop-mac 1)",
                       "macro expansion depth limit");
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.macros", argc, argv);
    SUMMA_TEST_RUN(test_macro_basic_and_underscore_wildcard);
    SUMMA_TEST_RUN(test_macro_literals_and_recursive_cond);
    SUMMA_TEST_RUN(test_macro_ellipsis_and_zero_repeats);
    SUMMA_TEST_RUN(test_macro_hygiene_alpha_renames_binders);
    SUMMA_TEST_RUN(test_macro_tail_call_constant_environments_and_depth_limit);
    return summa_test_end();
}
