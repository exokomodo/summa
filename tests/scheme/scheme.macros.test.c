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

static void test_macro_hygiene_swap_free_refs_and_zero_intern_growth(void) {
    /* Hygienic swap avoids capturing caller variables named `tmp` or shadowed `set!`/`let`. */
    assert_macro_prints("(define-syntax swap! "
                        "  (syntax-rules () "
                        "    ((swap! a b) (let ((tmp a)) (set! a b) (set! b tmp))))) "
                        "(let ((tmp 1) (z 2)) "
                        "  (let ((let 'shadow) (set! 'shadow)) "
                        "    (swap! tmp z)) "
                        "  (list tmp z))",
                        "(2 1)");
    assert_macro_prints("(define-syntax swap2! "
                        "  (syntax-rules () "
                        "    ((swap2! a b) (let ((t a)) (set! a b) (set! b t))))) "
                        "(let ((let 'bad) (t 100) (u 200)) "
                        "  (swap2! t u) "
                        "  (list t u))",
                        "(200 100)");

    /* Free references in a macro resolve in its definition environment even when shadowed at use site. */
    assert_macro_prints("(let ((base 100)) "
                        "  (define (helper n) (+ n base)) "
                        "  (define-syntax add-base "
                        "    (syntax-rules () ((add-base x) (if #t (helper x) 0)))) "
                        "  (let ((if (lambda (a b c) 'wrong-if)) "
                        "        (helper (lambda (n) -999)) "
                        "        (base -1)) "
                        "    (add-base 7)))",
                        "107");

    /* Repeated macro expansions create zero interned symbols (issue #22). */
    SUMMA_TEST_SCOPED_VALUE(
        SummaSchemeEnvironment, env, summa_scheme_environment_make_global(), summa_scheme_environment_free) {
        SummaSchemeValue       res      = {};
        const SummaSchemeError init_err = summa_scheme_eval_cstr(env,
                                                                 "(define-syntax bump "
                                                                 "  (syntax-rules () "
                                                                 "    ((bump v) (let ((tmp 1)) (+ tmp v))))) "
                                                                 "(bump 0)",
                                                                 &res);
        SUMMA_TEST_ASSERT(!init_err.had);
        summa_scheme_value_free(&res);

        const size_t syms_before = summa_scheme_symbol_interned_count();
        for (int i = 0; i < 500; i++) {
            const SummaSchemeError err = summa_scheme_eval_cstr(env, "(let ((tmp 41)) (bump tmp))", &res);
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, res.type);
            SUMMA_TEST_ASSERT_EQ(42, res.value.integer.value);
            summa_scheme_value_free(&res);
        }
        SUMMA_TEST_ASSERT_EQ(syms_before, summa_scheme_symbol_interned_count());
    }
}

static void test_macro_free_identifier_literals_and_ellipsis_modes(void) {
    /* Literals match via free-identifier=?: shadowed `else`/`=>` must NOT match. */
    assert_macro_prints(
        "(define-syntax my-cond2 "
        "  (syntax-rules (else =>) "
        "    ((my-cond2 (else e1 e2 ...)) (begin e1 e2 ...)) "
        "    ((my-cond2 (test => proc) rest ...) (let ((t test)) (if t (proc t) (my-cond2 rest ...)))) "
        "    ((my-cond2 (test e1 ...)) (if test (begin e1 ...) #f)) "
        "    ((my-cond2 (test e1 ...) rest ...) (if test (begin e1 ...) (my-cond2 rest ...))))) "
        "(define-syntax gen-else "
        "  (syntax-rules () ((gen-else v) (my-cond2 (#f 'no) (else v))))) "
        "(list "
        "  (let ((else #f)) (my-cond2 (else 'bad) (#t 'good))) "
        "  (let ((=> #f)) (my-cond2 (#t => 42))) "
        "  (let ((else #f)) (gen-else 'hygienic-else)))",
        "(good 42 hygienic-else)");

    /* Custom ellipsis `:::` and disabled ellipsis when `...` or `_` appears in literals. */
    assert_macro_prints("(define-syntax my-list+1 "
                        "  (syntax-rules ::: () "
                        "    ((my-list+1 x :::) (list (+ x 1) :::)))) "
                        "(my-list+1 10 20 30)",
                        "(11 21 31)");
    assert_macro_prints("(define-syntax lit-ellipsis "
                        "  (syntax-rules (...) "
                        "    ((lit-ellipsis ...) 'got-dots) "
                        "    ((lit-ellipsis x) 'other))) "
                        "(list (lit-ellipsis ...) (lit-ellipsis 1))",
                        "(got-dots other)");
    assert_macro_prints("(define-syntax lit-under "
                        "  (syntax-rules (_) "
                        "    ((lit-under _) 'literal-underscore))) "
                        "(lit-under _)",
                        "literal-underscore");
    assert_macro_fails("(define-syntax lit-under2 (syntax-rules (_) ((lit-under2 _) 'ok))) (lit-under2 5)",
                       "no matching syntax-rules clause");

    /* Macro-defining macros with `(... ...)` escape + non-capture of outer binder vs caller arg. */
    assert_macro_prints("(define-syntax outer-wrap "
                        "  (syntax-rules () "
                        "    ((outer-wrap e) "
                        "     (let-syntax ((inner (syntax-rules () ((inner) (let ((x 1)) e))))) "
                        "       (inner))))) "
                        "(let ((x 2)) (outer-wrap x))",
                        "2");

    assert_macro_prints("(let ((factor 10)) "
                        "  (define-syntax def-scaled "
                        "    (syntax-rules () "
                        "      ((def-scaled name) "
                        "       (define-syntax name "
                        "         (syntax-rules () "
                        "           ((name arg (... ...)) (list (* arg factor) (... ...)))))))) "
                        "  (def-scaled scale-all) "
                        "  (let ((factor -999)) (scale-all 1 2 3)))",
                        "(10 20 30)");
}

static void test_macro_vectors_dotted_tails_and_validation(void) {
    /* Vector patterns & templates, tail elements after ellipsis, dotted tails, and `... ...` flattening. */
    assert_macro_prints("(define-syntax vec-rot "
                        "  (syntax-rules () "
                        "    ((vec-rot #(first rest ... last)) #(last rest ... first)))) "
                        "(vec-rot #(1 2 3 4))",
                        "#(4 2 3 1)");
    assert_macro_prints("(define-syntax dot-swap "
                        "  (syntax-rules () "
                        "    ((dot-swap (a b . c)) (list (quote a) (quote b) (quote c))) "
                        "    ((dot-swap (a . b)) (cons 'b 'a)))) "
                        "(list (dot-swap (x y . z)) (dot-swap (p . q)))",
                        "((x y z) (q . p))");
    assert_macro_prints("(define-syntax flat2 "
                        "  (syntax-rules () "
                        "    ((flat2 ((x ...) ...)) (list x ... ...)))) "
                        "(flat2 ((1 2) () (3 4 5)))",
                        "(1 2 3 4 5)");

    /* Duplicate pattern variables in the same rule pattern must be rejected cleanly. */
    assert_macro_fails("(define-syntax bad (syntax-rules () ((bad x x) x)))", "duplicate pattern variable");
}

static void test_macro_let_syntax_letrec_syntax_internal_and_quote(void) {
    /* let-syntax, letrec-syntax (recursive mutual expansion + GC reclamation), internal define-syntax. */
    assert_macro_prints("(let ((f (lambda (x) (+ x 1)))) "
                        "  (let-syntax ((f (syntax-rules () ((f x) x))) "
                        "               (g (syntax-rules () ((g x) (f x))))) "
                        "    (list (f 10) (g 10))))",
                        "(10 11)");

    const size_t before = summa_scheme_environment_live_count();
    assert_macro_prints("(letrec-syntax "
                        "    ((my-even? (syntax-rules () ((my-even? 0) #t) ((my-even? (s x)) (my-odd? x)))) "
                        "     (my-odd?  (syntax-rules () ((my-odd? 0) #f) ((my-odd? (s x)) (my-even? x))))) "
                        "  (list (my-even? (s (s (s (s 0))))) (my-odd? (s (s 0)))))",
                        "(#t #f)");
    summa_scheme_collect_cycles();
    SUMMA_TEST_ASSERT_EQ(before, summa_scheme_environment_live_count());

    assert_macro_prints("(let () "
                        "  (define-syntax double-it (syntax-rules () ((double-it e) (+ e e)))) "
                        "  (define v 21) "
                        "  (double-it v))",
                        "42");

    /* Quoted datums / quasiquote / case generated inside macro templates produce true symbols! */
    assert_macro_prints("(define-syntax mk-sym-tests "
                        "  (syntax-rules () "
                        "    ((mk-sym-tests k) "
                        "     (let ((foo 99)) "
                        "       (list (symbol? 'foo) (eq? 'foo 'foo) (equal? `(foo ,k) '(foo 5)) "
                        "             (case k ((alpha) 'no) ((beta) 'yes) (else 'other))))))) "
                        "(mk-sym-tests 'beta)",
                        "(#t #t #f yes)");
    assert_macro_prints("(define-syntax mk-qq "
                        "  (syntax-rules () "
                        "    ((mk-qq v) (let ((tag 1)) `(tag ,v . tail))))) "
                        "(list (equal? (mk-qq 5) '(tag 5 . tail)) (symbol? (car (mk-qq 5))))",
                        "(#t #t)");

    /* syntax-error raises error objects catchable by guard and fails cleanly when uncaught. */
    assert_macro_fails("(define-syntax only-int "
                       "  (syntax-rules () ((only-int x) (syntax-error \"invalid syntax\" x)))) "
                       "(only-int foo)",
                       "invalid syntax");
    assert_macro_prints("(guard (e ((error-object? e) "
                        "           (list (error-object-message e) (error-object-irritants e)))) "
                        "  (let-syntax ((boom (syntax-rules () ((boom a) (syntax-error \"bad form\" a 42))))) "
                        "    (boom hello)))",
                        "(\"bad form\" (hello 42))");
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.macros", argc, argv);
    SUMMA_TEST_RUN(test_macro_basic_and_underscore_wildcard);
    SUMMA_TEST_RUN(test_macro_literals_and_recursive_cond);
    SUMMA_TEST_RUN(test_macro_ellipsis_and_zero_repeats);
    SUMMA_TEST_RUN(test_macro_hygiene_alpha_renames_binders);
    SUMMA_TEST_RUN(test_macro_tail_call_constant_environments_and_depth_limit);
    SUMMA_TEST_RUN(test_macro_hygiene_swap_free_refs_and_zero_intern_growth);
    SUMMA_TEST_RUN(test_macro_free_identifier_literals_and_ellipsis_modes);
    SUMMA_TEST_RUN(test_macro_vectors_dotted_tails_and_validation);
    SUMMA_TEST_RUN(test_macro_let_syntax_letrec_syntax_internal_and_quote);
    return summa_test_end();
}
