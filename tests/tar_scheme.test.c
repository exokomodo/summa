#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_TAR_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_TAR_SCHEME_IMPLEMENTATION

#include <summa/tar/tar_scheme.h>
#include <summa/tar/tar_scheme.h> /* verify include & _ONCE guards */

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

void test_tar_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_tar_scheme_register(env));

        assert_scm_true(env,
                        "(and (tar-path-safe? \"src/main.c\") "
                        "     (not (tar-path-safe? \"/etc/passwd\")) "
                        "     (not (tar-path-safe? \"../escape\")) "
                        "     (not (tar-path-safe? \"a\\\\b\")))");

        assert_scm_true(env,
                        "(let* ((long-name (make-string 280 #\\a)) "
                        "       (entries (list "
                        "                 (list (cons 'name \"app/\") (cons 'type 'dir) (cons 'mode 493)) "
                        "                 (list (cons 'name \"app/hello.txt\") "
                        "                       (cons 'data \"hello scheme tar\") "
                        "                       (cons 'mtime 1700000100) "
                        "                       (cons 'uname \"dev\") "
                        "                       (cons 'gname \"eng\")) "
                        "                 (list (cons 'name \"app/bin.dat\") "
                        "                       (cons 'data #u8(1 2 3 4))) "
                        "                 (list (cons 'name \"app/latest\") "
                        "                       (cons 'type 'symlink) "
                        "                       (cons 'linkname \"hello.txt\")) "
                        "                 (list (cons 'name long-name) "
                        "                       (cons 'data \"pax\")))) "
                        "       (tar-bv (tar-encode entries)) "
                        "       (dec (tar-decode tar-bv)) "
                        "       (e0 (list-ref dec 0)) "
                        "       (e1 (list-ref dec 1)) "
                        "       (e2 (list-ref dec 2)) "
                        "       (e3 (list-ref dec 3)) "
                        "       (e4 (list-ref dec 4))) "
                        "  (and (bytevector? tar-bv) "
                        "       (= (length dec) 5) "
                        "       (string=? (cdr (assq 'name e0)) \"app/\") "
                        "       (eq? (cdr (assq 'type e0)) 'dir) "
                        "       (= (cdr (assq 'mode e0)) 493) "
                        "       (string=? (utf8->string (cdr (assq 'data e1))) \"hello scheme tar\") "
                        "       (= (cdr (assq 'mtime e1)) 1700000100) "
                        "       (string=? (cdr (assq 'uname e1)) \"dev\") "
                        "       (string=? (cdr (assq 'gname e1)) \"eng\") "
                        "       (equal? (cdr (assq 'data e2)) #u8(1 2 3 4)) "
                        "       (eq? (cdr (assq 'type e3)) 'symlink) "
                        "       (string=? (cdr (assq 'linkname e3)) \"hello.txt\") "
                        "       (string=? (cdr (assq 'name e4)) long-name) "
                        "       (string=? (utf8->string (cdr (assq 'data e4))) \"pax\")))");

        assert_scm_true(env,
                        "(let* ((entries (list (list (cons 'name \"k/msg.txt\") "
                        "                            (cons 'data \"compress me compress me compress me\")))) "
                        "       (tgz (tar-gz-encode entries '((force-pax . #t) (gzip-level . 6)))) "
                        "       (dec (tar-gz-decode tgz)) "
                        "       (e0 (car dec))) "
                        "  (and (bytevector? tgz) "
                        "       (= (bytevector-u8-ref tgz 0) #x1f) "
                        "       (= (bytevector-u8-ref tgz 1) #x8b) "
                        "       (= (length dec) 1) "
                        "       (string=? (cdr (assq 'name e0)) \"k/msg.txt\") "
                        "       (string=? (utf8->string (cdr (assq 'data e0))) "
                        "                 \"compress me compress me compress me\")))");

        /* Unsafe path rejection and opt-out */
        assert_scm_error(env, "(tar-decode (tar-encode '(((name . \"../evil\") (data . \"x\")))))");
        assert_scm_true(env,
                        "(= (length (tar-decode "
                        "            (tar-encode '(((name . \"../evil\") (data . \"x\")))) "
                        "            '((reject-unsafe-paths . #f)))) 1)");

        /* Corrupt archives & bad args */
        assert_scm_error(env, "(tar-decode #u8(1 2 3))");
        assert_scm_error(env, "(tar-gz-decode #u8(1 2 3))");
        assert_scm_error(env, "(tar-encode '(((type . symlink) (name . \"no-target\"))))");
        assert_scm_error(env, "(tar-path-safe? 42)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("tar_scheme", argc, argv);
    SUMMA_TEST_RUN(test_tar_scheme_bindings);
    return summa_test_end();
}
