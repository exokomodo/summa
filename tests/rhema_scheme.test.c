#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_HASH_MAP_IMPLEMENTATION
#define SUMMA_RHEMA_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_RHEMA_SCHEME_IMPLEMENTATION

#include <summa/rhema/rhema_scheme.h>
#include <summa/rhema/rhema_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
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
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res));
    }
}

static void assert_scm_error(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        SUMMA_TEST_ASSERT(err.had);
    }
}

void test_rhema_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_rhema_scheme_register(env));

        assert_scm_true(env,
                        "(equal? (rhema-query '((edge a b) (edge b c) (edge b c))"
                        "                     '(((path ?x ?y) (edge ?x ?y))"
                        "                       ((path ?x ?z) (path ?x ?y) (edge ?y ?z)))"
                        "                     '(path a ?t))"
                        "        '((path a b) (path a c)))");
        assert_scm_true(env,
                        "(equal? (rhema-query '((node a) (node b) (edge a b))"
                        "                     '(((sink ?x) (node ?x) (not (edge ?x ?_))))"
                        "                     '(sink ?x))"
                        "        '((sink b)))");
        assert_scm_true(env,
                        "(equal? (rhema-query '((v 3) (v 1.5) (v \"s\\n\") (v #t) (v |a b|)) '() '(v ?x))"
                        "        '((v #t) (v 1.5) (v 3) (v \"s\\n\") (v |a b|)))");
        assert_scm_true(env, "(null? (rhema-query '() '() '(edge ?x ?y)))");

        assert_scm_error(env, "(rhema-query '() '())");
        assert_scm_error(env, "(rhema-query 1 '() '(p))");
        assert_scm_error(env, "(rhema-query '((p a) . b) '() '(p ?x))");
        assert_scm_error(env, "(rhema-query '((p . a)) '() '(p ?x))");
        assert_scm_error(env, "(rhema-query '((p ?x)) '() '(p ?x))");
        assert_scm_error(env, "(rhema-query '((p #(1))) '() '(p ?x))");
        assert_scm_error(env, "(rhema-query '() '(((p ?x))) '(p ?x))");
        assert_scm_error(env, "(rhema-query '() '() 'p)");
        assert_scm_error(env, "(let ((l (list '(p a)))) (set-cdr! l l) (rhema-query l '() '(p ?x)))");
        assert_scm_error(env, "(let ((l (list 'p 'a))) (set-cdr! (cdr l) l) (rhema-query (list l) '() '(p ?x)))");
        assert_scm_error(env, "(let ((l (list 'p 'a))) (set-car! (cdr l) l) (rhema-query (list l) '() '(p ?x)))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("rhema_scheme", argc, argv);
    SUMMA_TEST_RUN(test_rhema_scheme_bindings);
    return summa_test_end();
}
