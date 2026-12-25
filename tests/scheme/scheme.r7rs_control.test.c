#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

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
                const SummaSchemeError print_err = summa_scheme_print(result, f.file);
                SUMMA_TEST_ASSERT(!print_err.had);
                SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
            }
        }
        summa_scheme_value_free(&result);
    }
}

static void assert_true(const char* program) {
    assert_prints(program, "#t");
}

static void assert_fails(const char* program) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT(err.had);
        summa_scheme_value_free(&result);
    }
}

void test_scheme_call_cc_escape_multishot_and_multival(void) {
    assert_prints("(call/cc (lambda (k) (+ 1 (k 42) 99)))", "42");
    assert_prints("(call-with-current-continuation (lambda (k) (+ 10 20)))", "30");
    assert_true("(call/cc procedure?)");

    /* Re-entering a saved continuation multiple times accumulates cleanly. */
    assert_prints("(let ((saved #f) (count 0) (log '())) "
                  "  (let ((v (call/cc (lambda (k) (set! saved k) 'first)))) "
                  "    (set! log (cons v log)) "
                  "    (set! count (+ count 1)) "
                  "    (if (< count 4) (saved count) (reverse log))))",
                  "(first 1 2 3)");

    /* Zero and multiple values passed to a continuation and received by call-with-values. */
    assert_prints("(call-with-values "
                  "  (lambda () (call/cc (lambda (k) (+ 1 (k 10 20 30))))) "
                  "  (lambda (a b c) (list a b c)))",
                  "(10 20 30)");
    assert_prints("(call-with-values "
                  "  (lambda () (call/cc (lambda (k) (k)))) "
                  "  (lambda xs xs))",
                  "()");

    /* Bounded yin-yang coroutine test exercises captured sibling stacks cleanly. */
    assert_prints("(let ((out '())) "
                  "  (call/cc "
                  "   (lambda (done) "
                  "     (let* ((yin ((lambda (cc) "
                  "                    (if (>= (length out) 10) (done (list->string (reverse out)))) "
                  "                    (set! out (cons #\\@ out)) cc) "
                  "                  (call/cc (lambda (c) c)))) "
                  "            (yang ((lambda (cc) "
                  "                     (if (>= (length out) 10) (done (list->string (reverse out)))) "
                  "                     (set! out (cons #\\* out)) cc) "
                  "                   (call/cc (lambda (c) c))))) "
                  "       (yin yang)))))",
                  "\"@*@**@***@\"");
}

void test_scheme_dynamic_wind(void) {
    /* Normal entry/exit ordering. */
    assert_prints("(let ((path '())) "
                  "  (let ((res (dynamic-wind "
                  "               (lambda () (set! path (cons 'in path))) "
                  "               (lambda () (set! path (cons 'body path)) 'ok) "
                  "               (lambda () (set! path (cons 'out path)))))) "
                  "    (list res (reverse path))))",
                  "(ok (in body out))");

    /* Outer + inner re-entry leaves shared outer wind intact! */
    assert_prints("(let ((path '()) (saved #f)) "
                  "  (dynamic-wind "
                  "    (lambda () (set! path (cons 'O-in path))) "
                  "    (lambda () "
                  "      (dynamic-wind "
                  "        (lambda () (set! path (cons 'I-in path))) "
                  "        (lambda () "
                  "          (call/cc (lambda (k) (set! saved k))) "
                  "          (set! path (cons 'B path))) "
                  "        (lambda () (set! path (cons 'I-out path)))) "
                  "      (if saved "
                  "          (let ((k saved)) (set! saved #f) (k 'again)))) "
                  "    (lambda () (set! path (cons 'O-out path)))) "
                  "  (reverse path))",
                  "(O-in I-in B I-out I-in B I-out O-out)");

    /* Escaping out of a before-thunk still unwinds properly. */
    assert_prints("(let ((log '())) "
                  "  (call/cc (lambda (esc) "
                  "             (dynamic-wind "
                  "               (lambda () (set! log (cons 'in1 log))) "
                  "               (lambda () "
                  "                 (dynamic-wind "
                  "                   (lambda () (set! log (cons 'in2 log)) (esc 'escaped)) "
                  "                   (lambda () (set! log (cons 'body2 log))) "
                  "                   (lambda () (set! log (cons 'out2 log))))) "
                  "               (lambda () (set! log (cons 'out1 log)))))) "
                  "  (reverse log))",
                  "(in1 in2 out1)");
}

void test_scheme_multiple_values_and_math_div(void) {
    assert_prints("(call-with-values (lambda () (values 1 2 3)) +)", "6");
    assert_prints("(call-with-values (lambda () (values)) (lambda () 'empty))", "empty");
    assert_prints("(call-with-values * -)", "-1");

    assert_prints("(let-values (((a b) (values 1 2)) "
                  "             ((c . d) (values 3 4 5)) "
                  "             (all (values 'x 'y)) "
                  "             (() (values))) "
                  "  (list a b c d all))",
                  "(1 2 3 (4 5) (x y))");

    assert_prints("(let*-values (((a b) (values 2 3)) "
                  "              ((x y) (values (+ a b) (* a b)))) "
                  "  (list x y))",
                  "(5 6)");

    assert_prints("(begin "
                  "  (define-values (dv1 dv2 . dvrest) (values 10 20 30 40)) "
                  "  (list dv1 dv2 dvrest))",
                  "(10 20 (30 40))");

    assert_prints("(let ((fn (lambda () "
                  "            (define-values (x y) (values 7 8)) "
                  "            (+ x y)))) "
                  "  (fn))",
                  "15");

    /* Exact arithmetic multi-value procedures from (scheme base). */
    assert_prints("(call-with-values (lambda () (floor/ 5 2)) list)", "(2 1)");
    assert_prints("(call-with-values (lambda () (floor/ -5 2)) list)", "(-3 1)");
    assert_prints("(call-with-values (lambda () (truncate/ -5 2)) list)", "(-2 -1)");
    assert_prints("(call-with-values (lambda () (exact-integer-sqrt 11)) list)", "(3 2)");
    assert_prints("(call-with-values (lambda () (exact-integer-sqrt 0)) list)", "(0 0)");
    assert_prints("(call-with-values (lambda () (floor/ 5.0 2)) list)", "(2.0 1.0)");
}

void test_scheme_exceptions_and_guard(void) {
    /* raise-continuable resumes when handler returns, including repeated raises. */
    assert_prints("(with-exception-handler "
                  "  (lambda (c) (+ c 10)) "
                  "  (lambda () (* 2 (raise-continuable 5))))",
                  "30");
    assert_prints("(with-exception-handler "
                  "  (lambda (c) (+ c 10)) "
                  "  (lambda () "
                  "    (let* ((a (raise-continuable 1)) "
                  "           (b (raise-continuable 2)) "
                  "           (c (raise-continuable 3))) "
                  "      (list a b c))))",
                  "(11 12 13)");

    /* Non-continuable raise escalates a secondary exception if inner handler returns. */
    assert_prints("(call/cc "
                  "  (lambda (exit) "
                  "    (with-exception-handler "
                  "      (lambda (c) (exit (list 'outer (error-object? c) (error-object-message c)))) "
                  "      (lambda () "
                  "        (with-exception-handler "
                  "          (lambda (c) 'ignored-return) "
                  "          (lambda () (raise 'boom)))))))",
                  "(outer #t \"exception handler returned\")");

    /* error and error-object predicates/accessors + catching runtime VM errors. */
    assert_prints("(guard (e "
                  "        ((error-object? e) "
                  "         (list (error-object? e) "
                  "               (read-error? e) "
                  "               (file-error? e) "
                  "               (error-object-message e) "
                  "               (error-object-irritants e)))) "
                  "  (error \"bad input\" 1 'two))",
                  "(#t #f #f \"bad input\" (1 two))");

    assert_true("(guard (e ((error-object? e) #t) (else #f)) (/ 1 0))");
    assert_true("(guard (e ((error-object? e) #t) (else #f)) unbound-symbol-xyz)");

    /* guard supports => and else; re-raising re-enters inner dynamic-wind per R7RS 4.2.7! */
    assert_prints("(let ((log '())) "
                  "  (let ((res (guard (e "
                  "                     ((and (symbol? e) e) => (lambda (s) (list 'sym s)))) "
                  "               (guard (e2 ((number? e2) 'num)) "
                  "                 (dynamic-wind "
                  "                   (lambda () (set! log (cons 'in log))) "
                  "                   (lambda () (raise 'miss)) "
                  "                   (lambda () (set! log (cons 'out log)))))))) "
                  "    (list res (reverse log))))",
                  "((sym miss) (in out in out))");

    assert_prints("(guard (e (else 'fallback)) (raise 99))", "fallback");
    assert_fails("(raise 'uncaught)");
}

void test_scheme_parameters_and_parameterize(void) {
    assert_prints("(let ((p (make-parameter 10 (lambda (x) (* x 2))))) "
                  "  (let ((a (p))) "
                  "    (p 3) "
                  "    (let ((b (p))) "
                  "      (list a b))))",
                  "(20 6)");

    assert_prints("(let ((radix (make-parameter 10)) (saved #f)) "
                  "  (let ((v1 (parameterize ((radix 16)) "
                  "              (radix 8) "
                  "              (let ((inside (radix))) "
                  "                (call/cc (lambda (k) (set! saved k) inside)))))) "
                  "    (list v1 (radix) (call/cc (lambda (done) (let ((old saved)) (set! saved #f) (if old (done "
                  "(list (radix) (parameterize ((radix 2)) (radix)))) 'never)))))))",
                  "(8 10 (10 2))");

    /* Re-entering continuation captured inside parameterize restores the parameterized value! */
    assert_prints("(let ((p (make-parameter 'root)) (k #f) (res '())) "
                  "  (parameterize ((p 'inner)) "
                  "    (call/cc (lambda (c) (set! k c))) "
                  "    (set! res (cons (p) res))) "
                  "  (set! res (cons (p) res)) "
                  "  (if (< (length res) 3) (k #t) (reverse res)))",
                  "(inner root inner root)");
}

void test_scheme_promises_and_streams(void) {
    assert_prints("(let ((count 0)) "
                  "  (let ((p (delay (begin (set! count (+ count 1)) (* 6 7))))) "
                  "    (list (promise? p) (promise? 42) (force p) (force p) count)))",
                  "(#t #f 42 42 1)");

    assert_true("(let* ((p (delay 5)) (q (make-promise p)) (r (make-promise 9))) "
                "  (and (eq? p q) (promise? r) (= (force r) 9) (= (force 7) 7)))");

    /* Reentrant self-forcing promise keeps the inner settled value per R7RS 4.2.5 / SRFI-45! */
    assert_prints("(let ((count 0) (q #f)) "
                  "  (set! q (delay (begin (set! count (+ count 1)) "
                  "                        (if (> count 1) count (+ (force q) 100))))) "
                  "  (list (force q) (force q) count))",
                  "(2 2 2)");
    /* Iterative O(1)-space delay-force stream traversal over 5000 steps. */
    assert_prints("(let () "
                  "  (define (stream-filter p? s) "
                  "    (delay-force "
                  "      (let ((v (force s))) "
                  "        (if (null? v) (delay '()) "
                  "            (if (p? (car v)) "
                  "                (delay (cons (car v) (stream-filter p? (cdr v)))) "
                  "                (stream-filter p? (cdr v))))))) "
                  "  (define (from n limit) "
                  "    (delay (if (> n limit) '() (cons n (from (+ n 1) limit))))) "
                  "  (define found (stream-filter (lambda (n) (= n 5000)) (from 1 5000))) "
                  "  (car (force found)))",
                  "5000");
}

void test_scheme_define_record_type_generative(void) {
    assert_prints("(begin "
                  "  (define-record-type <pare> "
                  "    (kons x y) "
                  "    pare? "
                  "    (x kar set-kar!) "
                  "    (y kdr)) "
                  "  (let ((p (kons 1 2))) "
                  "    (set-kar! p 99) "
                  "    (list (pare? p) (pare? '(1 . 2)) (kar p) (kdr p))))",
                  "(#t #f 99 2)");

    /* Calling define-record-type inside a procedure twice creates distinct generative types! */
    assert_prints("(let ((mk (lambda () "
                  "            (define-record-type <box> (box v) box? (v unbox)) "
                  "            (list (box 7) box?)))) "
                  "  (let ((r1 (mk)) (r2 (mk))) "
                  "    (list ((cadr r1) (car r1)) "
                  "          ((cadr r1) (car r2)) "
                  "          ((cadr r2) (car r2)))))",
                  "(#t #f #t)");

    /* Constructor initializing only a subset of fields leaves others unspecified until mutated. */
    assert_prints("(begin "
                  "  (define-record-type <slot> "
                  "    (make-slot a) "
                  "    slot? "
                  "    (a slot-a) "
                  "    (b slot-b set-slot-b!)) "
                  "  (let ((s (make-slot 'first))) "
                  "    (set-slot-b! s 'second) "
                  "    (list (slot-a s) (slot-b s))))",
                  "(first second)");
}

void test_scheme_higher_order_cek_and_callcc(void) {
    assert_prints("(apply + 1 2 '(3 4 5))", "15");
    assert_prints("(map + '(1 2 3) '(10 20 30 40))", "(11 22 33)");
    assert_prints(
        "(let ((acc '())) (for-each (lambda (x y) (set! acc (cons (+ x y) acc))) '(1 2) '(10 20)) (reverse acc))",
        "(11 22)");
    assert_prints("(vector-map (lambda (a b) (+ a b)) #(1 2 3) #(10 20))", "#(11 22)");
    assert_prints("(let ((s 0)) (vector-for-each (lambda (x) (set! s (+ s x))) #(2 4 6)) s)", "12");
    assert_prints("(string-map char-upcase \"aλ\")", "\"AΛ\"");
    assert_prints("(let ((out '())) (string-for-each (lambda (c) (set! out (cons c out))) \"abc\") (reverse out))",
                  "(#\\a #\\b #\\c)");
    assert_prints("(list (member 'b '(a b c) eq?) (assoc 2 '((1 a) (2 b) (3 c)) =))", "((b c) (2 b))");

    /* Escaping and re-entering via call/cc inside map works without leaking/corrupting state! */
    assert_prints("(let ((saved #f)) "
                  "  (let ((res (map (lambda (x) (if (= x 2) (call/cc (lambda (k) (set! saved k) 20)) x)) '(1 2 3)))) "
                  "    (if (< (cadr res) 100) (saved 200) res)))",
                  "(1 200 3)");
}

void test_scheme_quasiquote_control_and_shadowing(void) {
    /* Nested quasiquote, vectors, dotted tails, multi-arg unquote & unquote-splicing. */
    assert_prints("`(1 ,(+ 1 1) ,@(list 3 4) . ,(+ 2 3))", "(1 2 3 4 . 5)");
    assert_prints("`#(10 ,(* 2 3) ,@(list 7 8) 9)", "#(10 6 7 8 9)");
    assert_prints("`(1 (unquote 2 3) (unquote) 4)", "(1 2 3 4)");
    assert_prints("`(1 (unquote-splicing (list 2) (list 3 4)) 5)", "(1 2 3 4 5)");
    assert_true("(let ((name1 'x) (name2 'y)) "
                "  (equal? `(a `(b ,,name1 ,',name2 d) e) "
                "          '(a (quasiquote (b (unquote x) (unquote (quote y)) d)) e)))");
    assert_prints("(call/cc (lambda (k) `(1 ,(k 'qq-escaped) 3)))", "qq-escaped");

    /* cond =>, case / case =>, do, named let, let* closure isolation, case-lambda, internal define + splicing begin.
     */
    assert_prints("(cond ((assv 'b '((a 1) (b 2))) => cadr) (else #f))", "2");
    assert_prints("(list (case (* 2 3) ((2 3 5 7) 'prime) ((1 4 6 8 9) 'composite)) "
                  "      (case (car '(c d)) ((a e i o u) 'vowel) ((w y) 'semivowel) (else => symbol->string)))",
                  "(composite \"c\")");
    assert_prints("(do ((vec (make-vector 5)) (i 0 (+ i 1))) ((= i 5) vec) (vector-set! vec i i))", "#(0 1 2 3 4)");
    assert_prints("(let loop ((numbers '(3 -2 1 6 -5)) (nonneg '()) (neg '())) "
                  "  (cond ((null? numbers) (list nonneg neg)) "
                  "        ((>= (car numbers) 0) (loop (cdr numbers) (cons (car numbers) nonneg) neg)) "
                  "        (else (loop (cdr numbers) nonneg (cons (car numbers) neg)))))",
                  "((6 1 3) (-5 -2))");
    assert_prints("(let* ((x 1) (f1 (lambda () x)) (x 2) (f2 (lambda () x))) "
                  "  (set! x 20) "
                  "  (list (f1) (f2)))",
                  "(1 20)");
    assert_prints("(let ((f (case-lambda "
                  "           ((e) e) "
                  "           ((e . rest) (cons e rest))))) "
                  "  (list (f 'one) (f 1 2 3)))",
                  "(one (1 2 3))");
    assert_prints("(let () "
                  "  (begin "
                  "    (define (even? n) (if (= n 0) #t (odd? (- n 1)))) "
                  "    (define (odd? n) (if (= n 0) #f (even? (- n 1))))) "
                  "  (list (even? 6) (odd? 6)))",
                  "(#t #f)");

    /* Keyword shadowing (if, else, =>, unquote). */
    assert_prints("(let ((if (lambda (a b c) (list a b c)))) (if 1 2 3))", "(1 2 3)");
    assert_prints("(let ((else #f)) (cond (else 'no) (#t 'yes)))", "yes");
    assert_prints("(let ((=> (lambda (x) (* x 2)))) (cond (#t => 5)))", "5");
    assert_prints("(let ((unquote 'shadowed)) (list unquote `(a ,unquote b)))", "(shadowed (a (unquote unquote) b))");
}

/* do restores its own environment after a callee whose body (case, do) leaves the evaluator elsewhere (#418). */
#define DO_CALLEES                                       \
    "(define (f x) (case x ((0) 'zero) (else 'other))) " \
    "(define (g) (do ((i 0 (+ i 1))) ((= i 2) 'done))) " \
    "(define (h x) (case x ((3) #t) (else #f))) "        \
    "(define (gt i) (do ((i 0 (+ i 1))) ((= i 2) (>= i 9)))) "

void test_scheme_do_restores_env_after_call(void) {
    /* The issue's programs: command position, top level. */
    assert_prints(DO_CALLEES "(define acc '()) (do ((i 0 (+ i 1))) ((= i 3)) (f i) (set! acc (cons i acc))) acc",
                  "(2 1 0)");
    assert_prints(DO_CALLEES "(define acc '()) (do ((i 0 (+ i 1))) ((= i 3)) (g) (set! acc (cons i acc))) acc",
                  "(2 1 0)");
    /* Command position, inside a procedure. */
    assert_prints(DO_CALLEES
                  "(define (t n) (do ((i 0 (+ i 1)) (acc '())) ((= i n) acc) (f i) (set! acc (cons i acc)))) "
                  "(t 3)",
                  "(2 1 0)");
    assert_prints(DO_CALLEES "(define (t n) (do ((i 0 (+ i 1)) (acc '())) ((= i n) acc) (g) (set! acc (cons i acc)))) "
                             "(t 3)",
                  "(2 1 0)");
    /* Init position: a later init reads the enclosing scope. */
    assert_prints(DO_CALLEES "(define (t n) (do ((a (f n)) (b n)) (#t (list a b)))) (t 7)", "(other 7)");
    assert_prints(DO_CALLEES "(define (t i) (do ((a (g)) (b i)) (#t (list a b)))) (t 7)", "(done 7)");
    /* Test position: the test itself calls the callee, then commands and steps run. */
    assert_prints(DO_CALLEES
                  "(define (t n) (do ((i 0 (+ i 1)) (acc '())) ((h i) (list n acc)) (set! acc (cons i acc)))) "
                  "(t 7)",
                  "(7 (2 1 0))");
    assert_prints(DO_CALLEES "(define (t n) (do ((i 0 (+ i 1)) (acc '())) ((or (gt i) (= i 3)) (list n acc)) "
                             "(set! acc (cons i acc)))) (t 7)",
                  "(7 (2 1 0))");
    /* Step position: a later step reads the loop variables. */
    assert_prints(DO_CALLEES "(define (t) (do ((i 0 (+ i 1)) (a 'x (f i)) (acc '() (cons i acc))) ((= i 3) acc))) (t)",
                  "(2 1 0)");
    assert_prints(DO_CALLEES "(define (t) (do ((i 0 (+ i 1)) (a 'x (g)) (acc '() (cons i acc))) ((= i 3) acc))) (t)",
                  "(2 1 0)");
    /* parameterize evaluates its later parameter and value expressions in its own scope too. */
    assert_prints(DO_CALLEES "(define p (make-parameter 0)) (define q (make-parameter 0)) "
                             "(define (t n) (parameterize ((p (f n)) (q n)) (list (p) (q)))) (t 7)",
                  "(other 7)");
    assert_prints(DO_CALLEES "(define p (make-parameter 0)) (define q (make-parameter 0)) "
                             "(define (t i) (parameterize ((p (g)) (q i)) (list (p) (q)))) (t 7)",
                  "(done 7)");
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.r7rs_control", argc, argv);
    SUMMA_TEST_RUN(test_scheme_call_cc_escape_multishot_and_multival);
    SUMMA_TEST_RUN(test_scheme_dynamic_wind);
    SUMMA_TEST_RUN(test_scheme_multiple_values_and_math_div);
    SUMMA_TEST_RUN(test_scheme_exceptions_and_guard);
    SUMMA_TEST_RUN(test_scheme_parameters_and_parameterize);
    SUMMA_TEST_RUN(test_scheme_promises_and_streams);
    SUMMA_TEST_RUN(test_scheme_define_record_type_generative);
    SUMMA_TEST_RUN(test_scheme_higher_order_cek_and_callcc);
    SUMMA_TEST_RUN(test_scheme_quasiquote_control_and_shadowing);
    SUMMA_TEST_RUN(test_scheme_do_restores_env_after_call);
    return summa_test_end();
}
