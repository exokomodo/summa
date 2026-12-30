#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_DRON_SCHEME_IMPLEMENTATION

#include <summa/dron/dron_scheme.h>
#include <summa/dron/dron_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static ScopedScmEnv            make_env(void) {
    ScopedScmEnv env = summa_scheme_environment_make_global();
    SUMMA_TEST_ASSERT(summa_dron_scheme_register(env));
    return env;
}
static void destroy_scoped_env(ScopedScmEnv e) {
    summa_scheme_environment_release(e);
    summa_scheme_collect_cycles();
}
#define SCOPED_SCM_ENV(var) SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, make_env(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        const bool       yes = !err.had && res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res);
        if (!yes) {
            printf("  not true: %s (%s)\n", expr, err.had && err.message ? err.message : "no error");
        }
        SUMMA_TEST_ASSERT(yes);
    }
}

/* The expression must fail with a message that contains `needle`. */
static void assert_scm_error(SummaSchemeEnvironment env, const char* expr, const char* needle) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        const bool       hit = err.had && err.message && strstr(err.message, needle);
        if (!hit) {
            printf("  %s\n    wanted: %s\n    got:    %s\n", expr, needle, err.had ? err.message : "no error");
        }
        SUMMA_TEST_ASSERT(hit);
    }
}

/* Defines `name` in env as the path of a file in the test's temporary directory. */
static void define_path(SummaSchemeEnvironment env, const char* name, const char* file) {
    const char* dir = getenv("TEST_TMPDIR");
    char        expr[1024];
    snprintf(expr, sizeof(expr), "(begin (define %s \"%.500s/%.100s\") #t)", name, dir ? dir : "/tmp", file);
    assert_scm_true(env, expr);
}

void test_dron_scheme_value_forms(void) {
    /* DRON text, its Scheme form, and that text again. */
    static const char* const FORMS[][2] = {
        {"nil", "nil"},
        {"#t", "#t"},
        {"#f", "#f"},
        {"-42", "-42"},
        {"9223372036854775807", "9223372036854775807"},
        {"-9223372036854775808", "-9223372036854775808"},
        {"1.0", "1.0"},
        {"0.10000000000000001", "0.1"},
        {"\\\"hi \\\\\\\"there\\\\\\\"\\\\n\\\\0end\\\"", "\"hi \\\"there\\\"\\n\\x0;end\""},
        {"\\\"\\\"", "\"\""},
        {"#x\\\"00ff10\\\"", "#u8(0 255 16)"},
        {"#x\\\"\\\"", "#u8()"},
        {"player", "player"},
        {"->", "->"},
        {"-", "-"},
        {":hp", ":hp"},
        {"@hero/1", "@hero/1"},
        {"()", "()"},
        {"(1 (2 nil) x)", "(1 (2 nil) x)"},
        {"{}", "#()"},
        {"{:b 1 :a (2 3) \\\"k\\\" nil}", "#((:b . 1) (:a 2 3) (\"k\" . nil))"},
        {"{{:k 1} {}}", "#((#((:k . 1)) . #()))"},
        {"^Entity {:id @hero}", "#(^Entity #((:id . @hero)))"},
        {"^A ^B nil", "#(^A #(^B nil))"},
        {"^Row (1 2)", "#(^Row (1 2))"},
    };
    SCOPED_SCM_ENV(env) {
        for (size_t i = 0u; i < sizeof(FORMS) / sizeof(FORMS[0]); ++i) {
            char expr[1024];
            snprintf(expr,
                     sizeof(expr),
                     "(let ((v (dron-parse \"%s\")))"
                     "  (and (equal? v '%s)"
                     "       (string=? (dron-format v) \"%s\")"
                     "       (equal? (dron-parse (dron-format v #t)) v)"
                     "       (equal? (dron-decode (dron-encode v)) v)))",
                     FORMS[i][0],
                     FORMS[i][1],
                     FORMS[i][0]);
            assert_scm_true(env, expr);
        }
        assert_scm_true(env, "(string=? (dron-format '#((:a . 1) (:b . 2)) #t) \"{\\n  :a 1\\n  :b 2\\n}\")");
        assert_scm_true(env, "(string=? (dron-format '(1 2) #f) \"(1 2)\")");
        assert_scm_true(env, "(eqv? (dron-parse \"-0.0\") -0.0)");
    }
}

void test_dron_scheme_rejects_values_without_a_form(void) {
    static const char* const CASES[][2] = {
        {"#\\a", "character"},
        {"car", "procedure"},
        {"(lambda (x) x)", "procedure"},
        {"(current-output-port)", "no DRON form"},
        {"'(1 2 . 3)", "improper list"},
        {"(expt 2 70)", "64 bits"},
        {"1/3", "fraction"},
        {"+nan.0", "infinite or not a number"},
        {"-inf.0", "infinite or not a number"},
        {"(string->symbol \"a b\")", "'a b'"},
        {"(string->symbol \"\")", "''"},
        {"(string->symbol \":\")", "':'"},
        {"(string->symbol \"::a\")", "'::a'"},
        {"(string->symbol \"1+\")", "'1+'"},
        {"(string->symbol \"a;b\")", "'a;b'"},
        {"'^Tag", "'^Tag'"},
        {"(vector 1 2 3)", "neither a map"},
        {"(vector '(:a . 1) 2)", "neither a map"},
        {"(vector '^A 1 2)", "neither a map"},
        {"(vector '^A)", "neither a map"},
        {"(vector '(:a . 1) '(:b . 2) '(:a . 3))", "duplicate map key :a"},
        {"(vector (cons ':a car))", "procedure"},
        {"(let ((x (list 1 2 3))) (set-cdr! (cddr x) x) x)", "circular"},
        {"(let ((x (list 1))) (set-car! x x) x)", "too deep"},
        {"(let ((v (vector '^A 0))) (vector-set! v 1 v) v)", "too deep"},
        {"(let loop ((i 0) (x 1)) (if (= i 200) x (loop (+ i 1) (list x))))", "too deep"},
    };
    SCOPED_SCM_ENV(env) {
        for (size_t i = 0u; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
            char expr[512];
            snprintf(expr, sizeof(expr), "(dron-format %s)", CASES[i][0]);
            assert_scm_error(env, expr, CASES[i][1]);
            snprintf(expr, sizeof(expr), "(dron-encode (list %s))", CASES[i][0]);
            assert_scm_error(env, expr, CASES[i][1]);
        }
    }
}

void test_dron_scheme_rejects_bad_input(void) {
    SCOPED_SCM_ENV(env) {
        assert_scm_error(env, "(dron-parse \"\")", "dron-parse - 1:1: unexpected end of input");
        assert_scm_error(env, "(dron-parse \"{:a 1\\n :b}\")", "2:4: odd number of forms in map");
        assert_scm_error(env, "(dron-parse \"1 2\")", "1:3: unexpected trailing input");
        assert_scm_error(env, "(dron-parse 5)", "expects (string)");
        assert_scm_error(env, "(dron-parse)", "expects (string)");
        assert_scm_error(env, "(dron-format)", "expects (value [pretty?])");
        assert_scm_error(env, "(dron-decode \"DRON\")", "expects (bytevector)");
        assert_scm_error(env, "(dron-decode #u8(1 2 3))", "header truncated (byte 3)");
        assert_scm_error(env, "(dron-decode (bytevector-copy (dron-encode '(1 2)) 0 14))", "(byte ");

        /* A binary file can hold names that text cannot. They have no Scheme form that would write back the same. */
        assert_scm_error(env, "(dron-decode #u8(68 82 79 78 1 0 0 0 1 0 0 0 3 97 32 98 7 0))", "'a b'");
        assert_scm_error(env, "(dron-decode #u8(68 82 79 78 1 0 0 0 1 0 0 0 2 58 97 7 0))", "':a'");
        assert_scm_error(env, "(dron-decode #u8(68 82 79 78 1 0 0 0 1 0 0 0 3 97 0 98 8 0))", "name");
        assert_scm_error(env, "(dron-decode #u8(68 82 79 78 1 0 0 0 1 0 0 0 0 12 0 0))", "name");
    }
}

void test_dron_scheme_files(void) {
    SCOPED_SCM_ENV(env) {
        define_path(env, "text", "world.dron");
        define_path(env, "text-tmp", "world.dron.tmp");
        define_path(env, "binary", "world.dronb");
        define_path(env, "misnamed", "binary.txt");
        define_path(env, "missing", "no-such-dir/world.dron");
        assert_scm_true(
            env,
            "(begin (define world '#(^World #((:name . \"Moor\") (:rows \"####\" \"#..#\") "
            "                                 (:raw . #u8(0 1 255)) (:hero . @hero/1) (:none . nil)))) #t)");
        assert_scm_true(env,
                        "(begin (dron-write-file text world 'pretty)"
                        "       (dron-write-file binary world 'binary)"
                        "       (dron-write-file misnamed world 'binary) #t)");
        assert_scm_true(env, "(equal? (dron-read-file text) world)");
        assert_scm_true(env, "(equal? (dron-read-file binary) world)");
        assert_scm_true(env, "(equal? (dron-read-file misnamed) world)");
        assert_scm_true(env, "(not (file-exists? text-tmp))");
        assert_scm_true(env,
                        "(begin (define (slurp path) (call-with-input-file path (lambda (p) "
                        "         (let loop ((c (read-char p)) (acc '())) "
                        "           (if (eof-object? c) (list->string (reverse acc)) "
                        "               (loop (read-char p) (cons c acc))))))) #t)");
        assert_scm_true(env, "(string=? (slurp text) (string-append (dron-format world #t) \"\\n\"))");

        /* A save that cannot work leaves the file that is there alone. */
        assert_scm_error(env, "(dron-write-file text (list 1 car) 'text)", "procedure");
        assert_scm_error(env, "(dron-write-file text world 'yaml)", "'binary, 'text, or 'pretty");
        assert_scm_true(env, "(equal? (dron-read-file text) world)");
        assert_scm_error(env, "(dron-write-file missing world 'text)", "no-such-dir/world.dron: ");

        assert_scm_true(env, "(begin (dron-write-file text '(1 2) 'text) (string=? (slurp text) \"(1 2)\\n\"))");
        assert_scm_true(env,
                        "(begin (call-with-output-file text (lambda (p) (write-string \"(1\\n  2]3)\\n\" p))) #t)");
        assert_scm_error(env, "(dron-read-file text)", "world.dron:2:3: invalid numeric literal");
        assert_scm_true(env,
                        "(let ((b (dron-encode world))) (call-with-port (open-binary-output-file binary) "
                        "  (lambda (p) (write-bytevector b p 0 40))) #t)");
        assert_scm_error(env, "(dron-read-file binary)", "world.dronb: ");
        assert_scm_error(env, "(dron-read-file missing)", "no-such-dir/world.dron: ");
        assert_scm_error(env, "(dron-read-file \"/\")", "/: ");
        assert_scm_error(env, "(dron-read-file)", "expects (path)");
    }
}

void test_dron_scheme_accessors(void) {
    SCOPED_SCM_ENV(env) {
        assert_scm_true(env, "(begin (define m (dron-parse \"{:hp 10 @a (1 2) \\\"s\\\" nil 3 four}\")) #t)");
        assert_scm_true(env, "(= (dron-ref m ':hp) 10)");
        assert_scm_true(env, "(equal? (dron-ref m '@a) '(1 2))");
        assert_scm_true(env, "(eq? (dron-ref m \"s\" 'other) 'nil)");
        assert_scm_true(env, "(eq? (dron-ref m 3) 'four)");
        assert_scm_true(env, "(eqv? (dron-ref m ':mp 5) 5)");
        assert_scm_true(env, "(eqv? (dron-ref #() ':mp #f) #f)");
        assert_scm_error(env, "(dron-ref m ':mp)", "no key :mp");
        assert_scm_error(env, "(dron-ref '(1) ':mp 5)", "expects (map key [default])");

        assert_scm_true(env, "(begin (define t (dron-parse \"^Entity {:id 1}\")) #t)");
        assert_scm_true(env, "(and (dron-map? m) (dron-map? #()) (not (dron-map? t)) (not (dron-map? '(1))))");
        assert_scm_true(env, "(and (dron-tag? t) (not (dron-tag? m)) (not (dron-tag? #())) (not (dron-tag? 'x)))");
        assert_scm_true(env, "(eq? (dron-tag-name t) 'Entity)");
        assert_scm_true(env, "(equal? (dron-tag-value t) '#((:id . 1)))");
        assert_scm_error(env, "(dron-tag-name m)", "expects (tagged)");
        assert_scm_error(env, "(dron-tag-value 1)", "expects (tagged)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("dron_scheme", argc, argv);
    SUMMA_TEST_RUN(test_dron_scheme_value_forms);
    SUMMA_TEST_RUN(test_dron_scheme_rejects_values_without_a_form);
    SUMMA_TEST_RUN(test_dron_scheme_rejects_bad_input);
    SUMMA_TEST_RUN(test_dron_scheme_files);
    SUMMA_TEST_RUN(test_dron_scheme_accessors);
    return summa_test_end();
}
