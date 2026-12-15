#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/scheme/scheme.h>
#include <summa/scheme/scheme.h> /* verify include guard */
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

static SummaSchemeError eval_src(const SummaSchemeEnvironment env, const char* src, SummaSchemeValue* out) {
    return summa_scheme_eval_cstr(env, src, out);
}

static void assert_eval_bool(const SummaSchemeEnvironment env, const char* src, bool expected) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_ASSERT_EQ(SummaSchemeBooleanType, out.type);
        if (out.type == SummaSchemeBooleanType) {
            SUMMA_TEST_ASSERT_EQ(expected, out.value.boolean.value);
        }
    }
    summa_scheme_value_free(&out);
}

static void assert_eval_int(const SummaSchemeEnvironment env, const char* src, int64_t expected) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, out.type);
        if (out.type == SummaSchemeIntegerType) {
            SUMMA_TEST_ASSERT_EQ_INT(expected, out.value.integer.value);
        }
    }
    summa_scheme_value_free(&out);
}

static void assert_eval_str(const SummaSchemeEnvironment env, const char* src, const char* expected) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_ASSERT_EQ(SummaSchemeStringType, out.type);
        if (out.type == SummaSchemeStringType) {
            SUMMA_TEST_ASSERT_EQ_STR(expected, out.value.string.value->value);
        }
    }
    summa_scheme_value_free(&out);
}

static void make_tmp_path(char* buf, size_t size, const char* suffix) {
    const char* dir = getenv("TEST_TMPDIR");
    if (!dir || !*dir) {
        dir = "/tmp";
    }
    snprintf(buf, size, "%s/summa_r7rs_%s", dir, suffix);
}

static void write_text_file(const char* path, const char* content) {
    FILE* fp = fopen(path, "wb");
    SUMMA_TEST_ASSERT_NOT_NULL(fp);
    if (fp) {
        fwrite(content, 1u, strlen(content), fp);
        fclose(fp);
    }
}

void test_scheme_ports_and_memory_io(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env, "(eof-object? (eof-object))", true);
        assert_eval_bool(env, "(eq? (eof-object) (eof-object))", true);
        assert_eval_bool(env, "(eqv? (eof-object) (eof-object))", true);
        assert_eval_bool(env, "(eof-object? 0)", false);

        /* Textual input string port + UTF-8 peek/read + read-line + read-string */
        assert_eval_bool(env,
                         "(let ((p (open-input-string \"a\\x03bb;;😀b\")))"
                         "  (and (port? p) (input-port? p) (textual-port? p)"
                         "       (not (output-port? p)) (not (binary-port? p))"
                         "       (input-port-open? p) (char-ready? p)"
                         "       (char=? (peek-char p) #\\a)"
                         "       (char=? (read-char p) #\\a)"
                         "       (char=? (peek-char p) #\\λ)"
                         "       (char=? (read-char p) #\\λ)"
                         "       (char=? (read-char p) #\\;)"
                         "       (char=? (peek-char p) #\\x1f600)"
                         "       (char=? (read-char p) #\\x1f600)"
                         "       (char=? (read-char p) #\\b)"
                         "       (eof-object? (peek-char p))"
                         "       (eof-object? (read-char p))"
                         "       (begin (close-input-port p) (not (input-port-open? p)))))",
                         true);

        /* read-line handles LF, CRLF, CR, empty line, and EOF */
        assert_eval_bool(env,
                         "(let ((p (open-input-string \"l1\\nl2\\r\\nl3\\r\\nl4\")))"
                         "  (let* ((a (read-line p))"
                         "         (b (read-line p))"
                         "         (c (read-line p))"
                         "         (d (read-line p))"
                         "         (e (read-line p)))"
                         "    (and (equal? a \"l1\")"
                         "         (equal? b \"l2\")"
                         "         (equal? c \"l3\")"
                         "         (equal? d \"l4\")"
                         "         (eof-object? e))))",
                         true);

        assert_eval_bool(env,
                         "(let ((p (open-input-string \"abc😀\")))"
                         "  (and (equal? (read-string 0 p) \"\")"
                         "       (equal? (read-string 2 p) \"ab\")"
                         "       (equal? (read-string 5 p) \"c😀\")"
                         "       (equal? (read-string 0 p) \"\")"
                         "       (eof-object? (read-string 1 p))))",
                         true);

        /* String output port + write-char + write-string with UTF-8 indices + close retention */
        assert_eval_str(env,
                        "(let ((p (open-output-string)))"
                        "  (write-char #\\λ p)"
                        "  (write-string \"a😀z\" p 1 2)"
                        "  (write-char #\\! p)"
                        "  (flush-output-port p)"
                        "  (close-output-port p)"
                        "  (get-output-string p))",
                        "λ😀!");

        /* Bytevector ports + binary I/O */
        assert_eval_bool(env,
                         "(let ((pin (open-input-bytevector #u8(10 20 30 40 50)))"
                         "      (buf (make-bytevector 4 99)))"
                         "  (and (binary-port? pin) (input-port? pin) (not (textual-port? pin))"
                         "       (u8-ready? pin)"
                         "       (= (peek-u8 pin) 10)"
                         "       (= (read-u8 pin) 10)"
                         "       (equal? (read-bytevector 0 pin) #u8())"
                         "       (equal? (read-bytevector 2 pin) #u8(20 30))"
                         "       (= (read-bytevector! buf pin 1 4) 2)"
                         "       (equal? buf #u8(99 40 50 99))"
                         "       (eof-object? (peek-u8 pin))"
                         "       (eof-object? (read-u8 pin))"
                         "       (eof-object? (read-bytevector 1 pin))"
                         "       (eof-object? (read-bytevector! buf pin 0 1))))",
                         true);

        assert_eval_bool(env,
                         "(let ((pout (open-output-bytevector)))"
                         "  (write-u8 1 pout)"
                         "  (write-bytevector #u8(2 3 4 5) pout 1 3)"
                         "  (flush-output-port pout)"
                         "  (close-port pout)"
                         "  (and (not (output-port-open? pout))"
                         "       (equal? (get-output-bytevector pout) #u8(1 3 4))))",
                         true);

        /* call-with-port closes port and preserves multiple return values */
        assert_eval_bool(env,
                         "(let ((saved #f))"
                         "  (call-with-values"
                         "    (lambda ()"
                         "      (call-with-port (open-output-string)"
                         "        (lambda (p)"
                         "          (set! saved p)"
                         "          (write-string \"hi\" p)"
                         "          (values 1 (get-output-string p)))))"
                         "    (lambda (n s)"
                         "      (and (= n 1) (equal? s \"hi\") (not (output-port-open? saved))))))",
                         true);
    }
}

void test_scheme_write_and_read_libraries(void) {
    SCOPED_GLOBAL_ENV(env) {
        /* write/display/write-shared/write-simple/newline explicit port & parameterize & lexical shadow */
        assert_eval_str(env,
                        "(let ((p (open-output-string)))"
                        "  (parameterize ((current-output-port p))"
                        "    (let ((current-output-port 123))"
                        "      (display \"hi \")"
                        "      (write \"x\")"
                        "      (newline)))"
                        "  (get-output-string p))",
                        "hi \"x\"\n");

        /* Cycle round-trip with write-shared / read, plus #!fold-case persistence on port */
        assert_eval_bool(env,
                         "(let ((x (list 'a 'b)))"
                         "  (set-cdr! (cdr x) x)"
                         "  (let ((s (let ((out (open-output-string)))"
                         "             (write-shared x out)"
                         "             (get-output-string out))))"
                         "    (let ((r (read (open-input-string s))))"
                         "      (and (pair? r) (eq? (cddr r) r) (eq? (car r) 'a) (eq? (cadr r) 'b)))))",
                         true);

        assert_eval_bool(env,
                         "(let ((p (open-input-string \"Foo #!fold-case Bar Baz\")))"
                         "  (let* ((a (read p)) (b (read p)) (c (read p)) (d (read p)))"
                         "    (and (eq? a 'Foo) (eq? b 'bar) (eq? c 'baz) (eof-object? d))))",
                         true);

        /* read-error? raised on malformed input, file-error? is #f */
        assert_eval_bool(env,
                         "(guard (e (#t (and (error-object? e) (read-error? e) (not (file-error? e)))))"
                         "  (read (open-input-string \"(1 2\"))"
                         "  #f)",
                         true);
    }
}

void test_scheme_file_and_load_and_include(void) {
    char text_path[512];
    char bin_path[512];
    char inc_path[512];
    char missing_path[512];
    make_tmp_path(text_path, sizeof(text_path), "text.txt");
    make_tmp_path(bin_path, sizeof(bin_path), "bin.dat");
    make_tmp_path(inc_path, sizeof(inc_path), "inc.scm");
    make_tmp_path(missing_path, sizeof(missing_path), "does_not_exist_999.scm");
    remove(text_path);
    remove(bin_path);
    remove(inc_path);
    remove(missing_path);

    SCOPED_GLOBAL_ENV(env) {
        summa_scheme_environment_set(env,
                                     summa_scheme_binding_make(summa_scheme_symbol_intern("test-text-path"),
                                                               summa_make_scheme_string(text_path)));
        summa_scheme_environment_set(env,
                                     summa_scheme_binding_make(summa_scheme_symbol_intern("test-bin-path"),
                                                               summa_make_scheme_string(bin_path)));
        summa_scheme_environment_set(env,
                                     summa_scheme_binding_make(summa_scheme_symbol_intern("test-missing-path"),
                                                               summa_make_scheme_string(missing_path)));

        assert_eval_bool(env, "(file-exists? test-text-path)", false);

        /* call-with-output-file + call-with-input-file + peek-char/read ordering */
        assert_eval_bool(env,
                         "(begin"
                         "  (call-with-output-file test-text-path"
                         "    (lambda (p)"
                         "      (write '(1 2 3) p)"
                         "      (newline p)"
                         "      (write 'done p)))"
                         "  (and (file-exists? test-text-path)"
                         "       (call-with-input-file test-text-path"
                         "         (lambda (p)"
                         "           (and (char=? (peek-char p) #\\()"
                         "                (equal? (read p) '(1 2 3))"
                         "                (eq? (read p) 'done)"
                         "                (eof-object? (read p)))))))",
                         true);

        /* with-output-to-file + with-input-from-file */
        assert_eval_bool(env,
                         "(begin"
                         "  (with-output-to-file test-text-path"
                         "    (lambda () (display \"alpha\\nbeta\\n\")))"
                         "  (with-input-from-file test-text-path"
                         "    (lambda () (equal? (list (read-line) (read-line)) '(\"alpha\" \"beta\")))))",
                         true);

        /* open-binary-output-file / open-binary-input-file / delete-file */
        assert_eval_bool(env,
                         "(let ((out (open-binary-output-file test-bin-path)))"
                         "  (write-bytevector #u8(7 8 9) out)"
                         "  (close-output-port out)"
                         "  (let* ((in (open-binary-input-file test-bin-path))"
                         "         (bv (read-bytevector 10 in)))"
                         "    (close-input-port in)"
                         "    (delete-file test-bin-path)"
                         "    (and (equal? bv #u8(7 8 9)) (not (file-exists? test-bin-path)))))",
                         true);

        /* Missing file triggers file-error? */
        assert_eval_bool(env,
                         "(guard (e (#t (and (error-object? e) (file-error? e) (not (read-error? e)))))"
                         "  (open-input-file test-missing-path)"
                         "  #f)",
                         true);

        /* include + include-ci + load */
        write_text_file(inc_path, "(define IncludedSym 'MixedCase) (define inc-x 40)");
        {
            char prog[2048];
            snprintf(prog,
                     sizeof(prog),
                     "(and (= (let () (include \"%s\") (+ inc-x 2)) 42)"
                     "     (eq? (let () (include \"%s\") IncludedSym) 'MixedCase)"
                     "     (eq? (let () (include-ci \"%s\") includedsym) 'mixedcase))",
                     inc_path,
                     inc_path,
                     inc_path);
            assert_eval_bool(env, prog, true);
        }

        write_text_file(inc_path, "(define loaded-val 123) (+ loaded-val 1)");
        {
            char prog[1024];
            snprintf(prog, sizeof(prog), "(and (= (load \"%s\") 124) (= loaded-val 123))", inc_path);
            assert_eval_bool(env, prog, true);
        }

        {
            char prog[1024];
            snprintf(prog, sizeof(prog), "(guard (e (#t (file-error? e))) (load \"%s\") #f)", missing_path);
            assert_eval_bool(env, prog, true);
        }
    }

    remove(text_path);
    remove(bin_path);
    remove(inc_path);
}

void test_scheme_time_and_process_context(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(let ((s1 (current-second))"
                         "      (jps (jiffies-per-second))"
                         "      (j1 (current-jiffy))"
                         "      (j2 (current-jiffy)))"
                         "  (and (inexact? s1) (real? s1) (> s1 0)"
                         "       (exact-integer? jps) (> jps 0)"
                         "       (exact-integer? j1) (>= j2 j1)))",
                         true);

        const char* argv[] = {"prog-name", "--flag", "val"};
        const char* envp[] = {"FOO=bar", "EMPTY=", nullptr};
        summa_scheme_set_command_line(3, argv);
        summa_scheme_set_env_vars(envp);

        assert_eval_bool(env, "(equal? (command-line) '(\"prog-name\" \"--flag\" \"val\"))", true);
        assert_eval_bool(env,
                         "(and (equal? (get-environment-variable \"FOO\") \"bar\")"
                         "     (equal? (get-environment-variable \"EMPTY\") \"\")"
                         "     (not (get-environment-variable \"MISSING_XYZ\"))"
                         "     (equal? (get-environment-variables) '((\"FOO\" . \"bar\") (\"EMPTY\" . \"\"))))",
                         true);

        summa_scheme_set_command_line(0, nullptr);
        summa_scheme_set_env_vars(nullptr);
        assert_eval_bool(env, "(equal? (command-line) '(\"summa\"))", true);

        /* exit runs dynamic-wind after thunks and aborts later top-level forms */
        {
            SummaSchemeValue       out = summa_scheme_unspecified();
            const SummaSchemeError err = eval_src(env,
                                                  "(define exit-log '())"
                                                  "(dynamic-wind"
                                                  "  (lambda () (set! exit-log (cons 'before exit-log)))"
                                                  "  (lambda () (exit 7) (set! exit-log (cons 'never exit-log)))"
                                                  "  (lambda () (set! exit-log (cons 'after exit-log))))"
                                                  "(set! exit-log (cons 'also-never exit-log))",
                                                  &out);
            SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
            int code = -1;
            SUMMA_TEST_ASSERT(summa_scheme_did_exit(&code));
            SUMMA_TEST_ASSERT_EQ(7, code);
            SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, out.type);
            SUMMA_TEST_ASSERT_EQ_INT(7, out.value.integer.value);
            summa_scheme_value_free(&out);
            summa_scheme_clear_exit();
            assert_eval_bool(env, "(equal? exit-log '(after before))", true);
        }

        /* emergency-exit skips dynamic-wind after thunks */
        {
            SummaSchemeValue       out = summa_scheme_unspecified();
            const SummaSchemeError err = eval_src(env,
                                                  "(define em-log '())"
                                                  "(dynamic-wind"
                                                  "  (lambda () (set! em-log (cons 'before em-log)))"
                                                  "  (lambda () (emergency-exit #f))"
                                                  "  (lambda () (set! em-log (cons 'after em-log))))"
                                                  "(define unreachable 99)",
                                                  &out);
            SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
            int code = -1;
            SUMMA_TEST_ASSERT(summa_scheme_did_exit(&code));
            SUMMA_TEST_ASSERT_EQ(1, code);
            SUMMA_TEST_ASSERT_EQ(SummaSchemeBooleanType, out.type);
            SUMMA_TEST_ASSERT_EQ(false, out.value.boolean.value);
            summa_scheme_value_free(&out);
            summa_scheme_clear_exit();
            assert_eval_bool(env, "(equal? em-log '(before))", true);
        }
    }
}

void test_scheme_features_and_cond_expand(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(let ((fs (features)))"
                         "  (and (pair? (memq 'r7rs fs))"
                         "       (pair? (memq 'ieee-float fs))"
                         "       (pair? (memq 'full-unicode fs))"
                         "       (pair? (memq 'exact-complex fs))"
                         "       (pair? (memq 'ratios fs))"
                         "       (pair? (memq 'summa fs))))",
                         true);

        /* cond-expand expression + splicing internal define inside let body */
        assert_eval_int(env,
                        "(let ()"
                        "  (cond-expand"
                        "    ((and (library (scheme cxr)) (not (library (no such lib))))"
                        "     (define a 20)"
                        "     (define b 22))"
                        "    (else (define a 0) (define b 0)))"
                        "  (+ a b))",
                        42);

        assert_eval_int(env,
                        "(cond-expand"
                        "  ((or (library (no such)) summa) 11)"
                        "  (else 0))",
                        11);
    }
}

void test_scheme_define_library_import_and_eval(void) {
    char lib_decl_path[512];
    make_tmp_path(lib_decl_path, sizeof(lib_decl_path), "lib_decls.scm");
    remove(lib_decl_path);

    SCOPED_GLOBAL_ENV(env) {
        /* Custom library isolation + rename + hygienic macro capturing private helper */
        assert_eval_bool(env,
                         "(define-library (my math)"
                         "  (export add-secret (rename mul-two double))"
                         "  (import (scheme base))"
                         "  (cond-expand"
                         "    (r7rs (begin (define secret 40)"
                         "                 (define (mul-two x) (* 2 x))))"
                         "    (else (begin (define secret 0))))"
                         "  (begin"
                         "    (define-syntax add-secret"
                         "      (syntax-rules ()"
                         "        ((_ x) (+ x secret))))))"
                         "(let ((secret 999) (+ *))"
                         "  (import (my math))"
                         "  (and (= (add-secret 2) 42)"
                         "       (= (double 3) 6)"
                         "       (= (+ (add-secret 2) (double 3)) 252)))",
                         true);

        /* Library cannot see unimported globals in caller's root env */
        assert_eval_bool(env,
                         "(define outer-secret 7)"
                         "(define-library (my iso)"
                         "  (export get-outer)"
                         "  (import (scheme base))"
                         "  (begin (define (get-outer) outer-secret)))"
                         "(import (my iso))"
                         "(guard (e (#t (error-object? e))) (get-outer) #f)",
                         true);

        /* import modifiers: only, except, prefix, rename */
        assert_eval_bool(env,
                         "(let ()"
                         "  (import (prefix (only (rename (scheme base) (car first) (cdr rest)) first rest) p:))"
                         "  (and (= (p:first '(1 2)) 1) (equal? (p:rest '(1 2)) '(2))))",
                         true);

        assert_eval_bool(env,
                         "(let ((e (environment '(except (only (scheme base) + - *) *))))"
                         "  (and (= (eval '(+ 3 4) e) 7)"
                         "       (= (eval '(- 9 2) e) 7)"
                         "       (guard (err (#t (error-object? err))) (eval '* e) #f)))",
                         true);

        /* include-library-declarations inside define-library */
        write_text_file(lib_decl_path, "(export decl-val) (begin (define decl-val 77))");
        {
            char prog[1024];
            snprintf(prog,
                     sizeof(prog),
                     "(define-library (my decl-lib)"
                     "  (import (scheme base))"
                     "  (include-library-declarations \"%s\"))"
                     "(eval 'decl-val (environment '(my decl-lib)))",
                     lib_decl_path);
            assert_eval_int(env, prog, 77);
        }

        /* eval environments: immutable environment rejects top-level set!/define, allows local let set! */
        assert_eval_int(env, "(eval '(+ 20 22) (environment '(scheme base)))", 42);
        assert_eval_int(env, "(eval '(let ((x 1)) (set! x 5) x) (environment '(scheme base)))", 5);
        assert_eval_bool(env,
                         "(guard (e (#t (error-object? e)))"
                         "  (eval '(set! + -) (environment '(scheme base)))"
                         "  #f)",
                         true);
        assert_eval_bool(env,
                         "(guard (e (#t (error-object? e)))"
                         "  (eval '(define z 1) (environment '(scheme base)))"
                         "  #f)",
                         true);

        /* interaction-environment mutates caller's root env */
        assert_eval_int(env,
                        "(eval '(define inter-v 55) (interaction-environment))"
                        "inter-v",
                        55);

        /* scheme-report-environment & null-environment */
        assert_eval_int(env, "(eval '(cond ((= 1 2) 0) (else (caddr '(1 2 9)))) (scheme-report-environment 5))", 9);
        assert_eval_int(env, "(eval '((lambda (x) (if #t x 0)) 33) (null-environment 5))", 33);
        assert_eval_bool(env, "(guard (e (#t (error-object? e))) (null-environment 4) #f)", true);
    }

    remove(lib_decl_path);
}

void test_scheme_all_sixteen_standard_libraries(void) {
    SCOPED_GLOBAL_ENV(env) {
        /* 1. (scheme base) */
        assert_eval_int(env, "(eval '(+ 10 2) (environment '(scheme base)))", 12);
        /* 2. (scheme case-lambda) */
        assert_eval_int(
            env,
            "(eval '((case-lambda (() 1) ((x) (+ x 10))) 5) (environment '(scheme base) '(scheme case-lambda)))",
            15);
        /* 3. (scheme char) */
        assert_eval_bool(env,
                         "(eval '(and (char-ci=? #\\a #\\A) (string-ci=? \"Abc\" \"aBC\")) (environment '(scheme "
                         "base) '(scheme char)))",
                         true);
        /* 4. (scheme complex) */
        assert_eval_bool(env, "(eval '(= (real-part 3+4i) 3) (environment '(scheme base) '(scheme complex)))", true);
        /* 5. (scheme cxr) — all 24 3- and 4-level accessors */
        assert_eval_bool(env,
                         "(eval '(let ((tree '((((a . b) . (c . d)) . ((e . f) . (g . h)))"
                         "                      . (((i . j) . (k . l)) . ((m . n) . (o . p))))))"
                         "         (and (eq? (caaaar tree) 'a) (eq? (cdaaar tree) 'b)"
                         "              (eq? (cadaar tree) 'c) (eq? (cddaar tree) 'd)"
                         "              (eq? (caadar tree) 'e) (eq? (cdadar tree) 'f)"
                         "              (eq? (caddar tree) 'g) (eq? (cdddar tree) 'h)"
                         "              (eq? (caaadr tree) 'i) (eq? (cdaadr tree) 'j)"
                         "              (eq? (cadadr tree) 'k) (eq? (cddadr tree) 'l)"
                         "              (eq? (caaddr tree) 'm) (eq? (cdaddr tree) 'n)"
                         "              (eq? (cadddr tree) 'o) (eq? (cddddr tree) 'p)"
                         "              (equal? (caaar tree) '(a . b))"
                         "              (equal? (cdaar tree) '(c . d))"
                         "              (equal? (cadar tree) '(e . f))"
                         "              (equal? (cddar tree) '(g . h))"
                         "              (equal? (caadr tree) '(i . j))"
                         "              (equal? (cdadr tree) '(k . l))"
                         "              (equal? (caddr tree) '(m . n))"
                         "              (equal? (cdddr tree) '(o . p))))"
                         "      (environment '(scheme base) '(scheme cxr)))",
                         true);
        /* 6. (scheme eval) */
        assert_eval_int(
            env,
            "(eval '(eval '(* 6 7) (environment '(scheme base))) (environment '(scheme base) '(scheme eval)))",
            42);
        /* 7. (scheme file) */
        assert_eval_bool(env, "(eval '(procedure? file-exists?) (environment '(scheme base) '(scheme file)))", true);
        /* 8. (scheme inexact) */
        assert_eval_bool(env, "(eval '(= (sqrt 9.0) 3.0) (environment '(scheme base) '(scheme inexact)))", true);
        /* 9. (scheme lazy) */
        assert_eval_int(env, "(eval '(force (delay (+ 20 22))) (environment '(scheme base) '(scheme lazy)))", 42);
        /* 10. (scheme load) */
        assert_eval_bool(env, "(eval '(procedure? load) (environment '(scheme base) '(scheme load)))", true);
        /* 11. (scheme process-context) */
        assert_eval_bool(
            env, "(eval '(pair? (command-line)) (environment '(scheme base) '(scheme process-context)))", true);
        /* 12. (scheme r5rs) */
        assert_eval_int(env, "(eval '(inexact->exact (exact->inexact 42)) (environment '(scheme r5rs)))", 42);
        /* 13. (scheme read) */
        assert_eval_int(
            env, "(eval '(read (open-input-string \"88\")) (environment '(scheme base) '(scheme read)))", 88);
        /* 14. (scheme repl) */
        assert_eval_bool(
            env, "(eval '(procedure? interaction-environment) (environment '(scheme base) '(scheme repl)))", true);
        /* 15. (scheme time) */
        assert_eval_bool(env, "(eval '(> (jiffies-per-second) 0) (environment '(scheme base) '(scheme time)))", true);
        /* 16. (scheme write) */
        assert_eval_str(env,
                        "(eval '(let ((p (open-output-string))) (write '(1 2) p) (get-output-string p))"
                        "      (environment '(scheme base) '(scheme write)))",
                        "(1 2)");
    }
}

typedef struct {
    char root[512];
    char demo_dir[544];
    char v_dir[576];
    char math_sld[640];
    char impl_scm[640];
    char ci_scm[640];
    char decls_scm[640];
    char ext_sld[640];
    char app_sld[640];
    char v2_sld[640];
    char cyca_sld[640];
    char cycb_sld[640];
} SldFixture;

static SldFixture sld_fixture_create(void) {
    SldFixture f = {};
    make_tmp_path(f.root, sizeof(f.root), "sld_tree");
    snprintf(f.demo_dir, sizeof(f.demo_dir), "%s/demo", f.root);
    snprintf(f.v_dir, sizeof(f.v_dir), "%s/v", f.demo_dir);
    snprintf(f.math_sld, sizeof(f.math_sld), "%s/math.sld", f.demo_dir);
    snprintf(f.impl_scm, sizeof(f.impl_scm), "%s/impl.scm", f.demo_dir);
    snprintf(f.ci_scm, sizeof(f.ci_scm), "%s/ci_inc.scm", f.demo_dir);
    snprintf(f.decls_scm, sizeof(f.decls_scm), "%s/decls.scm", f.demo_dir);
    snprintf(f.ext_sld, sizeof(f.ext_sld), "%s/ext.sld", f.demo_dir);
    snprintf(f.app_sld, sizeof(f.app_sld), "%s/app.sld", f.demo_dir);
    snprintf(f.v2_sld, sizeof(f.v2_sld), "%s/2.sld", f.v_dir);
    snprintf(f.cyca_sld, sizeof(f.cyca_sld), "%s/cyc_a.sld", f.demo_dir);
    snprintf(f.cycb_sld, sizeof(f.cycb_sld), "%s/cyc_b.sld", f.demo_dir);

    mkdir(f.root, 0755);
    mkdir(f.demo_dir, 0755);
    mkdir(f.v_dir, 0755);

    write_text_file(f.math_sld,
                    "(define-library (demo math)\n"
                    "  (export add1 double-it)\n"
                    "  (import (scheme base))\n"
                    "  (begin\n"
                    "    (define (add1 x) (+ x 1))\n"
                    "    (define (double-it x) (* x 2))))\n");
    write_text_file(f.impl_scm, "(define hidden-factor 7)\n(define (mul-factor x) (* x hidden-factor))\n");
    write_text_file(f.ci_scm, "(define CaseFolded 'MIXED)\n");
    write_text_file(f.decls_scm, "(export mul-factor ci-sym)\n(import (scheme base))\n");
    write_text_file(f.ext_sld,
                    "(define-library (demo ext)\n"
                    "  (include-library-declarations \"decls.scm\")\n"
                    "  (include \"impl.scm\")\n"
                    "  (include-ci \"ci_inc.scm\")\n"
                    "  (begin (define ci-sym casefolded)))\n");
    write_text_file(f.app_sld,
                    "(define-library (demo app)\n"
                    "  (export compute)\n"
                    "  (import (scheme base) (demo math) (demo ext))\n"
                    "  (begin (define (compute x) (+ (mul-factor (add1 x)) (double-it x)))))\n");
    write_text_file(f.v2_sld,
                    "(define-library (demo v 2)\n"
                    "  (export version-tag)\n"
                    "  (import (scheme base))\n"
                    "  (begin (define version-tag 'v2)))\n");
    write_text_file(f.cyca_sld,
                    "(define-library (demo cyc_a)\n"
                    "  (export a)\n"
                    "  (import (scheme base) (demo cyc_b))\n"
                    "  (begin (define a 1)))\n");
    write_text_file(f.cycb_sld,
                    "(define-library (demo cyc_b)\n"
                    "  (export b)\n"
                    "  (import (scheme base) (demo cyc_a))\n"
                    "  (begin (define b 2)))\n");
    return f;
}

static void sld_fixture_destroy(SldFixture f) {
    remove(f.math_sld);
    remove(f.impl_scm);
    remove(f.ci_scm);
    remove(f.decls_scm);
    remove(f.ext_sld);
    remove(f.app_sld);
    remove(f.v2_sld);
    remove(f.cyca_sld);
    remove(f.cycb_sld);
    rmdir(f.v_dir);
    rmdir(f.demo_dir);
    rmdir(f.root);
}

typedef struct {
    const char* name;
    char*       prev;
} ScopedEnvVar;

static ScopedEnvVar scoped_env_set(const char* name, const char* value) {
    const char* existing = getenv(name);
    char*       saved    = nullptr;
    if (existing) {
        const size_t n = strlen(existing);
        saved          = malloc(n + 1u);
        if (saved) {
            memcpy(saved, existing, n + 1u);
        }
    }
    setenv(name, value, 1);
    return (ScopedEnvVar){.name = name, .prev = saved};
}

static void scoped_env_restore(ScopedEnvVar s) {
    if (s.prev) {
        setenv(s.name, s.prev, 1);
        free(s.prev);
    } else {
        unsetenv(s.name);
    }
}

void test_scheme_sld_search_paths_and_autoloading(void) {
    SUMMA_TEST_SCOPED_VALUE(SldFixture, fix, sld_fixture_create(), sld_fixture_destroy) {
        SCOPED_GLOBAL_ENV(env) {
            summa_scheme_environment_add_library_path(env, fix.root);

            /* cond-expand probes .sld files prior to import */
            assert_eval_bool(env, "(eq? (cond-expand ((library (demo math)) 'yes) (else 'no)) 'yes)", true);
            assert_eval_bool(env, "(eq? (cond-expand ((library (demo nope)) 'yes) (else 'no)) 'no)", true);

            /* Transitive autoload + relative include + include-ci + include-library-declarations */
            assert_eval_int(env, "(begin (import (demo app)) (compute 3))", 34);
            assert_eval_bool(env, "(begin (import (demo ext)) (eq? ci-sym 'mixed))", true);

            /* Numeric component library name */
            assert_eval_bool(env, "(begin (import (demo v 2)) (eq? version-tag 'v2))", true);

            /* Circular .sld imports fail cleanly without leaking or corrupting loading stack */
            SummaSchemeValue       bad_res = summa_scheme_unspecified();
            const SummaSchemeError cerr    = eval_src(env, "(import (demo cyc_a))", &bad_res);
            SUMMA_TEST_ASSERT(cerr.had);
            summa_scheme_value_free(&bad_res);

            assert_eval_int(env, "(begin (import (demo math)) (add1 41))", 42);
        }

        SUMMA_TEST_SCOPED_VALUE(
            ScopedEnvVar, evar, scoped_env_set("SUMMA_SCHEME_LIBRARY_PATH", fix.root), scoped_env_restore) {
            (void)evar;
            SCOPED_GLOBAL_ENV(env2) {
                assert_eval_int(env2, "(begin (import (demo math)) (add1 9))", 10);
            }
        }
    }
}

void test_scheme_r7rs_large_foundation(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env, "(cond-expand ((library (scheme comparator)) #t) (else #f))", true);
        assert_eval_bool(env, "(cond-expand ((library (summa r7rs-large-internal)) #t) (else #f))", true);

        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (summa r7rs-large-internal) (scheme comparator))\n"
                         "  (let ((c (make-default-comparator))\n"
                         "        (pc (make-pair-comparator (make-default-comparator) (make-default-comparator)))\n"
                         "        (big (expt 2 100)))\n"
                         "    (and (comparator? c)\n"
                         "         (comparator-ordered? c)\n"
                         "         (comparator-hashable? c)\n"
                         "         (=? c 42 42)\n"
                         "         (<? c \"alpha\" \"beta\" \"gamma\")\n"
                         "         (<? pc '(1 . \"a\") '(1 . \"b\") '(2 . \"a\"))\n"
                         "         (eq? (comparator-if<=> c 1 2 'lt 'eq 'gt) 'lt)\n"
                         "         (eq? (comparator-if<=> 5 5 'lt 'eq 'gt) 'eq)\n"
                         "         (= (comparator-hash c \"hello\") (string-hash \"hello\"))\n"
                         "         (= (%bitwise-and #b1100 #b1010) #b1000)\n"
                         "         (= (%bitwise-and -5 3) 3)\n"
                         "         (= (%bitwise-ior -5 3) -5)\n"
                         "         (= (%bitwise-not 0) -1)\n"
                         "         (= (%bitwise-and (+ big 7) 5) 5)\n"
                         "         (= (%arithmetic-shift -5 -1) -3)\n"
                         "         (= (%integer-length big) 101)\n"
                         "         (= (%bit-count big) 1)\n"
                         "         (= (%first-set-bit big) 100))))",
                         true);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.r7rs_libraries", argc, argv);
    SUMMA_TEST_RUN(test_scheme_ports_and_memory_io);
    SUMMA_TEST_RUN(test_scheme_write_and_read_libraries);
    SUMMA_TEST_RUN(test_scheme_file_and_load_and_include);
    SUMMA_TEST_RUN(test_scheme_time_and_process_context);
    SUMMA_TEST_RUN(test_scheme_features_and_cond_expand);
    SUMMA_TEST_RUN(test_scheme_define_library_import_and_eval);
    SUMMA_TEST_RUN(test_scheme_all_sixteen_standard_libraries);
    SUMMA_TEST_RUN(test_scheme_sld_search_paths_and_autoloading);
    SUMMA_TEST_RUN(test_scheme_r7rs_large_foundation);
    return summa_test_end();
}
