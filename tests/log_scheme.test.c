#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_LOG_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_LOG_SCHEME_IMPLEMENTATION

#include <summa/log/log_scheme.h>
#include <summa/log/log_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_log_scheme_shutdown_all();
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

typedef char* ScopedTempPath;
static char*  alloc_temp_log(const char* tag) {
    char* p = malloc(256u);
    if (p) {
        snprintf(p, 256u, "/tmp/summa_log_scm_%ld_%s.log", (long)getpid(), tag);
        unlink(p);
    }
    return p;
}
static void destroy_temp_log(ScopedTempPath p) {
    if (p) {
        unlink(p);
        char bkp[300];
        snprintf(bkp, sizeof(bkp), "%s.1", p);
        unlink(bkp);
        free(p);
    }
}
#define SCOPED_TEMP_LOG(var, tag) SUMMA_TEST_SCOPED_VALUE(ScopedTempPath, var, alloc_temp_log(tag), destroy_temp_log)

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        if (err.had)
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res));
    }
}

void test_log_scheme_bindings(void) {
    SCOPED_TEMP_LOG(path, "scm")
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_log_scheme_register(env));

        char expr[2048];
        snprintf(expr,
                 sizeof(expr),
                 "(let* ((l (make-logger (list (cons 'name \"app\") "
                 "                             (cons 'level 'info) "
                 "                             (cons 'format 'json) "
                 "                             (cons 'ring-capacity 8) "
                 "                             (cons 'file \"%s\")))) "
                 "       (c (logger-child l \"worker\" '((wid . 4))))) "
                 "  (log-debug! l \"skipped\") "
                 "  (log-info! l \"boot\" '((port . 8080) (tls? . #t))) "
                 "  (log-warn! c \"retry\" '((attempt . 2))) "
                 "  (logger-set-level! l 'trace) "
                 "  (log-trace! l \"detail\") "
                 "  (logger-flush! l) "
                 "  (let* ((lines (logger-ring-lines c)) "
                 "         (st (logger-stats l)) "
                 "         (lvl (logger-level l))) "
                 "    (logger-close! c) "
                 "    (logger-close! l) "
                 "    (and (eq? lvl 'trace) "
                 "         (= (length lines) 3) "
                 "         (= (cdr (assq 'emitted st)) 3) "
                 "         (= (cdr (assq 'dropped st)) 1) "
                 "         (= (cdr (assq 'sink-errors st)) 0))))",
                 path);
        assert_scm_true(env, expr);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("log_scheme", argc, argv);
    SUMMA_TEST_RUN(test_log_scheme_bindings);
    return summa_test_end();
}
