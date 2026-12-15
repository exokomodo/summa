#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

static void assert_prints(const char* program, const char* expected) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
        if (!err.had) {
            SUMMA_TEST_SCOPED_FILE(f) {
                const SummaSchemeError perr = summa_scheme_print(result, f.file);
                SUMMA_TEST_ASSERT(!perr.had);
                SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
            }
        }
        summa_scheme_value_free(&result);
    }
}

static void assert_fails(const char* program) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT(err.had);
        summa_scheme_value_free(&result);
    }
}

void test_r7rs_binding_and_control(void) {
    /* §4.1–§4.2 binding forms, conditionals, iteration, quasiquote, lazy, parameters */
    assert_prints("(let ((x 2) (y 3)) (let* ((x 7) (z (+ x y))) (* z x)))", "70");
    assert_prints("(letrec ((even? (lambda (n) (if (zero? n) #t (odd? (- n 1)))))"
                  "         (odd?  (lambda (n) (if (zero? n) #f (even? (- n 1))))))"
                  "  (list (even? 88) (odd? 88)))",
                  "(#t #f)");
    assert_prints("(letrec* ((p (lambda (x) (+ 1 (q (- x 1)))))"
                  "          (q (lambda (y) (if (zero? y) 0 (+ 1 (p (- y 1))))))"
                  "          (x (p 5))"
                  "          (y x))"
                  "  y)",
                  "5");
    assert_prints("(let loop ((numbers '(3 -2 1 6 -5)) (nonneg '()) (neg '()))"
                  "  (cond ((null? numbers) (list nonneg neg))"
                  "        ((>= (car numbers) 0) (loop (cdr numbers) (cons (car numbers) nonneg) neg))"
                  "        (else (loop (cdr numbers) nonneg (cons (car numbers) neg)))))",
                  "((6 1 3) (-5 -2))");
    assert_prints("(let-values (((root rem) (exact-integer-sqrt 32))) (* root rem))", "35");
    assert_prints("(let ((a 'a) (b 'b) (x 'x) (y 'y))"
                  "  (let*-values (((a b) (values x y)) ((x y) (values a b))) (list a b x y)))",
                  "(x y x y)");

    /* cond =>, case =>, tail values in and/or */
    assert_prints("(cond ((assv 'b '((a 1) (b 2))) => cadr) (else #f))", "2");
    assert_prints("(case (car '(c d)) ((a e i o u) 'vowel) ((w y) 'semivowel) (else => (lambda (x) x)))", "c");
    assert_prints("(call-with-values (lambda () (and #t (values 10 20 30))) +)", "60");
    assert_prints("(call-with-values (lambda () (or #f (values 3 4))) *)", "12");
    assert_prints("(let ((x 0)) (when (> 3 2) (set! x (+ x 1)) (set! x (+ x 1))) (unless (< 3 2) (set! x (* x 5))) x)",
                  "10");

    /* do loops & internal mutual defines */
    assert_prints("(do ((vec (make-vector 5)) (i 0 (+ i 1))) ((= i 5) vec) (vector-set! vec i i))", "#(0 1 2 3 4)");
    assert_prints("((lambda () (define (a x) (if (zero? x) 0 (b (- x 1))))"
                  "            (define-values (p q) (values 10 20))"
                  "            (define (b y) (if (zero? y) (+ p q) (a (- y 1))))"
                  "            (a 5)))",
                  "30");

    /* Nested quasiquote (lists & vectors) */
    assert_prints("`(list ,(+ 1 2) 4)", "(list 3 4)");
    assert_prints("`(a `(b ,(+ 1 2) ,(foo ,(+ 1 3) d) e) f)",
                  "(a (quasiquote (b (unquote (+ 1 2)) (unquote (foo 4 d)) e)) f)");
    assert_prints("`#(10 5 ,(sqrt 4) ,@(map sqrt '(16 9)) 8)", "#(10 5 2 4 3 8)");

    /* case-lambda */
    assert_prints("(let ((f (case-lambda (() 'zero) ((x) (list 'one x)) ((x y . r) (list 'many x y r)))))"
                  "  (list (f) (f 1) (f 1 2 3 4)))",
                  "(zero (one 1) (many 1 2 (3 4)))");

    /* delay / delay-force iterative stream (bounded space) + promise memoization */
    assert_prints("(letrec ((stream-filter (lambda (p? s)"
                  "                          (delay-force (if (null? (force s))"
                  "                                           (delay '())"
                  "                                           (let ((h (car (force s))) (t (cdr (force s))))"
                  "                                             (if (p? h)"
                  "                                                 (delay (cons h (stream-filter p? t)))"
                  "                                                 (stream-filter p? t)))))))"
                  "         (integers-from (lambda (n) (delay (cons n (integers-from (+ n 1)))))))"
                  "  (let ((evens (stream-filter even? (integers-from 0))))"
                  "    (list (promise? evens) (car (force evens)) (car (force (cdr (force evens)))))))",
                  "(#t 0 2)");
    assert_prints("(let ((count 0))"
                  "  (let ((p (delay (begin (set! count (+ count 1)) (* count 10)))))"
                  "    (list (force p) (force p) count)))",
                  "(10 10 1)");

    /* parameterize + converter */
    assert_prints("(let ((radix (make-parameter 10 (lambda (x) (if (member x '(2 8 10 16)) x 10)))))"
                  "  (let ((a (radix)))"
                  "    (parameterize ((radix 16))"
                  "      (let ((b (radix)))"
                  "        (parameterize ((radix 99))"
                  "          (list a b (radix)))))))",
                  "(10 16 10)");
}

void test_r7rs_hygienic_macros(void) {
    /* §4.3 Hygienic syntax-rules: ellipses, custom ellipsis, _ wildcard, literals, hygiene */
    assert_prints("(begin"
                  "  (define-syntax my-or"
                  "    (syntax-rules ()"
                  "      ((my-or) #f)"
                  "      ((my-or e) e)"
                  "      ((my-or e1 e2 ...)"
                  "       (let ((temp e1))"
                  "         (if temp temp (my-or e2 ...))))))"
                  "  (let ((temp 99) (if #f))"
                  "    (my-or if temp)))",
                  "99");

    assert_prints("(begin"
                  "  (define-syntax custom-list"
                  "    (syntax-rules ::: ()"
                  "      ((custom-list _ x :::) (list x :::))))"
                  "  (custom-list ignored 10 20 30))",
                  "(10 20 30)");

    /* Nested ellipses + escaped (... ...) generating an inner syntax-rules */
    assert_prints("(begin"
                  "  (define-syntax be-like-begin"
                  "    (syntax-rules ()"
                  "      ((be-like-begin name)"
                  "       (define-syntax name"
                  "         (syntax-rules ()"
                  "           ((name expr (... ...))"
                  "            (begin expr (... ...))))))))"
                  "  (be-like-begin sequence)"
                  "  (sequence 1 2 (+ 3 4)))",
                  "7");

    /* Vector and dotted-pair patterns + shadowed cond literal */
    assert_prints("(begin"
                  "  (define-syntax v-unpack"
                  "    (syntax-rules ()"
                  "      ((v-unpack #(a ...)) (list 'a ...))))"
                  "  (list (v-unpack #(x y z)) (let ((=> #f)) (cond (#t => 'ok)))))",
                  "((x y z) ok)");

    /* let-syntax & letrec-syntax */
    assert_prints(
        "(let-syntax ((when-not (syntax-rules () ((when-not test body ...) (if (not test) (begin body ...))))))"
        "  (letrec-syntax ((my-even?"
        "                   (syntax-rules ()"
        "                     ((my-even? 'z) #t)"
        "                     ((my-even? '(s x)) (my-odd? 'x))))"
        "                  (my-odd?"
        "                   (syntax-rules ()"
        "                     ((my-odd? 'z) #f)"
        "                     ((my-odd? '(s x)) (my-even? 'x)))))"
        "    (when-not #f (list (my-even? '(s (s (s (s z))))) (my-odd? '(s (s z)))))))",
        "(#t #f)");
}

void test_r7rs_records_and_equivalence(void) {
    /* §5.5 Generative records + §6.1 eq? / eqv? / equal? */
    assert_prints("(begin"
                  "  (define-record-type <pare> (kons x y) pare? (x kar set-kar!) (y kdr))"
                  "  (define-record-type <other> (make-other x) other? (x other-x))"
                  "  (let ((p (kons 1 2)) (o (make-other 1)))"
                  "    (set-kar! p 9)"
                  "    (list (pare? p) (pare? o) (other? p) (kar p) (kdr p))))",
                  "(#t #f #f 9 2)");

    assert_prints("(list (eqv? 'a 'a) (eqv? 2 2) (eqv? 2 2.0) (eqv? 0.0 -0.0)"
                  "      (eqv? +nan.0 +nan.0) (eqv? (list 'a) (list 'a)))",
                  "(#t #t #f #f #t #f)");

    assert_prints("(let ((c1 '#0=(1 . #0#)) (c2 '#1=(1 1 . #1#))"
                  "      (v1 '#2=#(a #2#)) (v2 '#3=#(a #(a #3#))))"
                  "  (list (equal? c1 c2) (equal? v1 v2) (equal? #u8(1 2 3) #u8(1 2 3))))",
                  "(#t #t #t)");
}

void test_r7rs_numeric_tower(void) {
    /* §6.2 Exact-closed bignums, rationals, complex, mixed comparisons & radix conversion */
    assert_prints("(list (= (expt 2 100) (+ 1 (- (expt 2 100) 1)))"
                  "      (exact? (expt 2 100))"
                  "      (exact? (* 3/4 8/9))"
                  "      (* 100000000000000000000/3 6/100000000000000000000)"
                  "      (= (* 0+1i 0+1i) -1)"
                  "      (expt 1+1i 4)"
                  "      (real? -2.5+0i)"
                  "      (real? -2.5+0.0i))",
                  "(#t #t #t 2 #t -4 #t #f)");

    assert_prints("(list (call-with-values (lambda () (floor/ -9 4)) list)"
                  "      (call-with-values (lambda () (truncate/ -9 4)) list)"
                  "      (call-with-values (lambda () (exact-integer-sqrt 10000000000000000000000)) list)"
                  "      (rationalize (exact .3) 1/10)"
                  "      (= 9007199254740993 9007199254740992.0)"
                  "      (< 9007199254740992.0 9007199254740993))",
                  "((-3 3) (-2 -1) (100000000000 0) 1/3 #f #t)");

    assert_prints("(list (string->number \"#b1111\") (string->number \"#o77\")"
                  "      (string->number \"#xff\") (number->string #xff 16)"
                  "      (number->string (expt 2 65) 16))",
                  "(15 63 255 \"ff\" \"20000000000000000\")");

    assert_fails("(/ 1 0)");
    assert_fails("(< 1 1+2i)");
}

void test_r7rs_data_types(void) {
    /* §6.3–§6.9 Lists, symbols, Unicode chars, UTF-8 strings, vectors, bytevectors */
    assert_prints("(let ((xs (list 1 2 3 4)))"
                  "  (list-set! xs 2 99)"
                  "  (list xs (list-copy '(a b . c)) (append '(1) '(2 . 3))"
                  "        (member 2.0 '(1 2 3) =) (assoc 2.0 '((1 a) (2 b)) =)))",
                  "((1 2 99 4) (a b . c) (1 2 . 3) (2 3) (2 b))");

    assert_prints("(list (symbol=? 'a 'a 'a) (symbol=? 'a 'b) (string->symbol \"hi there\")"
                  "      (symbol->string '|x y|))",
                  "(#t #f |hi there| \"x y\")");

    assert_prints("(list (char=? #\\a #\\a) (char-ci=? #\\A #\\a) (char-foldcase #\\Z)"
                  "      (digit-value #\\7) (digit-value #\\x) (char->integer (integer->char #x3BB)))",
                  "(#t #t #\\z 7 #f 955)");

    assert_prints("(let ((s (string-copy \"hello world\")))"
                  "  (string-copy! s 6 \"R7RS!\" 0 4)"
                  "  (list s"
                  "        (string-map char-upcase \"λabc\")"
                  "        (string-map (lambda (c1 c2) (if (char>? c1 c2) c1 c2)) \"abz\" \"xy\")"
                  "        (string-ci=? \"AbC\" \"aBc\")))",
                  "(\"hello R7RSd\" \"ΛABC\" \"xy\" #t)");

    /* Vectors & overlapping vector-copy! (both directions) */
    assert_prints("(let ((v1 (vector 'a 'b 'c 'd 'e))"
                  "      (v2 (vector 'a 'b 'c 'd 'e)))"
                  "  (vector-copy! v1 2 v1 0 3)"
                  "  (vector-copy! v2 0 v2 2 5)"
                  "  (list v1 v2 (vector-append #(1 2) #(3 4))"
                  "        (vector-map + #(1 2 3) #(10 20))))",
                  "(#(a b a b c) #(c d e d e) #(1 2 3 4) #(11 22))");

    /* Bytevectors, overlapping bytevector-copy!, UTF-8 conversions */
    assert_prints("(let ((bv (bytevector 1 2 3 4 5)))"
                  "  (bytevector-copy! bv 2 bv 0 3)"
                  "  (list bv"
                  "        (bytevector-append #u8(1 2) #u8(3))"
                  "        (utf8->string (string->utf8 \"héllo λ!\"))"
                  "        (utf8->string #u8(#xCE #xBB) 0 2)))",
                  "(#u8(1 2 1 2 3) #u8(1 2 3) \"héllo λ!\" \"λ\")");
}

void test_r7rs_control_and_exceptions(void) {
    /* §6.10–§6.11 apply, map, multi-shot call/cc, dynamic-wind, values, exceptions */
    assert_prints("(list (apply + 1 2 '(3 4)) (map + '(1 2 3) '(10 20)))", "(10 (11 22))");

    /* Multi-shot continuation re-entry */
    assert_prints("(let ((k #f) (count 0) (res '()))"
                  "  (let ((v (call/cc (lambda (c) (set! k c) 1))))"
                  "    (set! res (cons v res))"
                  "    (set! count (+ count 1))"
                  "    (when (< count 3) (k (+ count 1))))"
                  "  (reverse res))",
                  "(1 2 3)");

    /* dynamic-wind ordering across escape and re-entry */
    assert_prints("(let ((log '()) (saved #f))"
                  "  (let ((add (lambda (x) (set! log (cons x log)))))"
                  "    (let ((val (call/cc"
                  "                 (lambda (exit)"
                  "                   (dynamic-wind"
                  "                     (lambda () (add 'in))"
                  "                     (lambda ()"
                  "                       (add 'body-1)"
                  "                       (let ((r (call/cc (lambda (k) (set! saved k) 'first))))"
                  "                         (add (list 'body-2 r))"
                  "                         (if (eq? r 'first) (exit 'escaped) r)))"
                  "                     (lambda () (add 'out)))))))"
                  "      (if (eq? val 'escaped) (saved 'second) (list val (reverse log))))))",
                  "(second (in body-1 (body-2 first) out in (body-2 second) out))");

    /* dynamic-wind unwinding during raise + guard preserving raise dynamic extent */
    assert_prints("(let ((log '()))"
                  "  (let ((add (lambda (x) (set! log (cons x log)))))"
                  "    (guard (ex ((eq? ex 'boom) (reverse (cons 'caught log))))"
                  "      (dynamic-wind"
                  "        (lambda () (add 'enter))"
                  "        (lambda () (add 'raise) (raise 'boom))"
                  "        (lambda () (add 'leave))))))",
                  "(enter raise leave caught)");

    /* guard fallthrough re-raises with handler still running inside outer handler */
    assert_prints("(with-exception-handler"
                  "  (lambda (e) (list 'outer e))"
                  "  (lambda ()"
                  "    (guard (e ((eq? e 'not-this) 'nope))"
                  "      (raise-continuable 'pass-through))))",
                  "(outer pass-through)");

    /* error-object predicates */
    assert_prints("(guard (e (#t (list (error-object? e)"
                  "                    (error-object-message e)"
                  "                    (error-object-irritants e)"
                  "                    (read-error? e)"
                  "                    (file-error? e))))"
                  "  (error \"bad input\" 1 2))",
                  "(#t \"bad input\" (1 2) #f #f)");
}

void test_r7rs_environments_io_modules(void) {
    /* §6.12–§6.14 ports, datum labels, write-shared/simple, eval, features, modules */
    assert_prints("(let ((x (read (open-input-string \"#0=(a . #0#)\"))))"
                  "  (and (pair? x) (eq? (car x) 'a) (eq? (cdr x) x)))",
                  "#t");

    assert_prints("(let ((p (open-input-string \"line1\\nline2\\r\\nline3\")))"
                  "  (list (read-line p) (read-line p) (read-line p) (eof-object? (read-line p))))",
                  "(\"line1\" \"line2\" \"line3\" #t)");

    assert_prints("(let ((p (open-output-string)))"
                  "  (let ((shared (list 1 2)))"
                  "    (let ((pair (cons shared shared)))"
                  "      (write-simple pair p)"
                  "      (display \"|\" p)"
                  "      (write-shared pair p)"
                  "      (get-output-string p))))",
                  "\"((1 2) 1 2)|(#0=(1 2) . #0#)\"");

    /* eval with environment / scheme-report-environment / null-environment + immutability */
    assert_prints("(list (eval '((case-lambda ((x) (+ x 1)) ((x y) (+ x y))) 10 20)"
                  "            (environment '(scheme base) '(scheme case-lambda)))"
                  "      (eval '(car '(1 2)) (scheme-report-environment 5))"
                  "      (eval '(let ((x 7)) (if #t x 0)) (null-environment 5)))",
                  "(30 1 7)");
    assert_fails("(eval '(define bad 1) (environment '(scheme base)))");

    /* features & cond-expand */
    assert_prints("(let ((f (features)))"
                  "  (and (pair? (memq 'r7rs f))"
                  "       (pair? (memq 'exact-closed f))"
                  "       (pair? (memq 'exact-complex f))"
                  "       (pair? (memq 'ratios f))"
                  "       (pair? (memq 'ieee-float f))"
                  "       (pair? (memq 'full-unicode f))"
                  "       #t))",
                  "#t");

    /* define-library + only/except/prefix/rename import sets */
    assert_prints("(begin"
                  "  (define-library (conf lib)"
                  "    (export (rename internal-a pub-a) pub-b pub-c)"
                  "    (import (scheme base))"
                  "    (begin (define internal-a 10) (define pub-b 20) (define pub-c 30)))"
                  "  (import (prefix (only (conf lib) pub-a pub-b) m:))"
                  "  (import (rename (except (conf lib) pub-a pub-b) (pub-c alias-c)))"
                  "  (+ m:pub-a m:pub-b alias-c))",
                  "60");
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.r7rs_conformance", argc, argv);
    SUMMA_TEST_RUN(test_r7rs_binding_and_control);
    SUMMA_TEST_RUN(test_r7rs_hygienic_macros);
    SUMMA_TEST_RUN(test_r7rs_records_and_equivalence);
    SUMMA_TEST_RUN(test_r7rs_numeric_tower);
    SUMMA_TEST_RUN(test_r7rs_data_types);
    SUMMA_TEST_RUN(test_r7rs_control_and_exceptions);
    SUMMA_TEST_RUN(test_r7rs_environments_io_modules);
    return summa_test_end();
}
