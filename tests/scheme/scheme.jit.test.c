#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/scheme/scheme.h>
#include <summa/scheme/scheme.h> /* verify include guard */

#define SUMMA_SCHEME_JIT_TEST_ENCODERS
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

typedef SummaJitA64Buf* JitTestA64BufPtr;
typedef SummaJitX64Buf* JitTestX64BufPtr;

static void jit_test_free_a64_buf(JitTestA64BufPtr b) {
    summa_jit_a64_dispose(b);
}

static void jit_test_free_x64_buf(JitTestX64BufPtr b) {
    summa_jit_x64_dispose(b);
}

#define SCOPED_A64_BUF(var)  \
    SummaJitA64Buf var = {}; \
    SUMMA_TEST_SCOPED_VALUE(JitTestA64BufPtr, var##_ptr, (summa_jit_a64_init(&var), &var), jit_test_free_a64_buf)

#define SCOPED_X64_BUF(var)  \
    SummaJitX64Buf var = {}; \
    SUMMA_TEST_SCOPED_VALUE(JitTestX64BufPtr, var##_ptr, (summa_jit_x64_init(&var), &var), jit_test_free_x64_buf)

typedef void* JitTestHeapPtr;
#define SCOPED_HEAP_PTR(var, init) SUMMA_TEST_SCOPED_VALUE(JitTestHeapPtr, var, (init), free)

static void assert_eval_prints_mode(const bool jit_on, const char* program, const char* expected) {
    const bool prev = summa_scheme_jit_is_enabled();
    summa_scheme_jit_set_enabled(jit_on);
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
        if (!err.had) {
            SUMMA_TEST_SCOPED_FILE(f) {
                SUMMA_TEST_ASSERT(!summa_scheme_print(result, f.file).had);
                SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
            }
        }
        summa_scheme_value_free(&result); /* out-parameter filled by eval */
    }
    summa_scheme_jit_set_enabled(prev);
}

static void assert_jit_parity(const char* program, const char* expected) {
    assert_eval_prints_mode(false, program, expected);
    assert_eval_prints_mode(true, program, expected);
}

static void assert_jit_error_parity(const char* program) {
    const bool prev = summa_scheme_jit_is_enabled();
    for (int mode = 0; mode < 2; mode++) {
        summa_scheme_jit_set_enabled(mode != 0);
        SCOPED_GLOBAL_ENV(env) {
            SummaSchemeValue       result = {};
            const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
            SUMMA_TEST_ASSERT(err.had);
            summa_scheme_value_free(&result); /* out-parameter filled by eval */
        }
    }
    summa_scheme_jit_set_enabled(prev);
}

void test_jit_feature_flag_api(void) {
    const bool prev = summa_scheme_jit_is_enabled();
    const bool sup  = summa_scheme_jit_is_supported();

    summa_scheme_jit_set_enabled(false);
    SUMMA_TEST_ASSERT(!summa_scheme_jit_is_enabled());

    summa_scheme_jit_set_enabled(true);
    SUMMA_TEST_ASSERT_EQ(sup, summa_scheme_jit_is_enabled());

    summa_scheme_jit_shutdown();
    summa_scheme_jit_set_enabled(prev);
}

void test_jit_cold_start_threshold(void) {
    const bool prev = summa_scheme_jit_is_enabled();
    summa_scheme_jit_set_enabled(true);
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       res = {};
        const SummaSchemeError e0  = summa_scheme_eval_cstr(env, "(define (inc x) (+ x 1)) (inc 10)", &res);
        SUMMA_TEST_ASSERT_MSG(!e0.had, e0.message);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, res.type);
        SUMMA_TEST_ASSERT(res.value.integer.value == 11);
        summa_scheme_value_free(&res); /* out-parameter filled by eval */

        /* After a single call, hotness < threshold so native JIT code is not yet emitted. */
        const SummaSchemeSymbolName inc_sym = summa_scheme_symbol_intern("inc");
        SummaSchemeBinding          b       = {};
        SUMMA_TEST_ASSERT(!summa_scheme_environment_get_name(env, inc_sym, &b).had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeProcedureType, b.value.type);
        const SummaSchemeProcedure inc_proc = b.value.value.procedure;
        SUMMA_TEST_ASSERT(inc_proc != nullptr);
        SUMMA_TEST_ASSERT(inc_proc->vm_proto != nullptr);
        SUMMA_TEST_ASSERT(inc_proc->vm_proto->jit_code == nullptr);

        /* Calling again crosses SUMMA_SCHEME_JIT_THRESHOLD and emits native code when supported. */
        const SummaSchemeError e1 = summa_scheme_eval_cstr(env, "(+ (inc 20) (inc 30))", &res);
        SUMMA_TEST_ASSERT_MSG(!e1.had, e1.message);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, res.type);
        SUMMA_TEST_ASSERT(res.value.integer.value == 52);
        summa_scheme_value_free(&res); /* out-parameter filled by eval */

        if (summa_scheme_jit_is_supported()) {
            SUMMA_TEST_ASSERT(inc_proc->vm_proto->jit_code != nullptr);
        }
    }
    summa_scheme_jit_set_enabled(prev);
}

void test_jit_fixnum_arithmetic_and_overflow(void) {
    /* Tight fixnum loop with +, -, unary -, *, remainder, comparisons, zero?, not */
    assert_jit_parity("(define (arith-loop n acc)"
                      "  (if (zero? n) acc"
                      "      (let* ((a (+ n 7))"
                      "             (b (- a 3))"
                      "             (c (- b))"
                      "             (d (* (remainder n 11) 3))"
                      "             (ok (and (not (< a b)) (>= a b) (> a 0) (<= d 30) (= (+ b c) 0))))"
                      "        (arith-loop (- n 1) (+ acc (if ok d 0))))))"
                      "(arith-loop 100 0)",
                      "1488");

    /* 48-bit fixnum boundary overflow -> int64_t and BigInt exact deoptimization */
    assert_jit_parity("(define (add-n a b k)"
                      "  (if (= k 0) a (add-n (+ a b) b (- k 1))))"
                      "(list (add-n 140737488355320 5 4)"
                      "      (add-n -140737488355320 -5 4)"
                      "      (add-n 9223372036854775800 10 3))",
                      "(140737488355340 -140737488355340 9223372036854775830)");

    /* Multiply overflow & negate of MIN_FIXNUM (-2^47) */
    assert_jit_parity("(define (mul-step a b k)"
                      "  (if (= k 0) a (mul-step (* a b) b (- k 1))))"
                      "(define (neg-loop x k)"
                      "  (if (= k 0) x (neg-loop (- x) (- k 1))))"
                      "(list (mul-step 100000 100000 3)"
                      "      (neg-loop -140737488355328 3)"
                      "      (neg-loop -140737488355328 4))",
                      "(100000000000000000000 140737488355328 -140737488355328)");

    /* Remainder by zero must raise error identically under JIT */
    assert_jit_error_parity("(define (rem-loop k d)"
                            "  (if (= k 0) (remainder 10 d) (rem-loop (- k 1) d)))"
                            "(rem-loop 5 0)");
}

void test_jit_quotient_remainder_modulo(void) {
    /* Sign combinations & hot loop execution across JIT threshold */
    assert_jit_parity("(define (triple a b) (list (quotient a b) (remainder a b) (modulo a b)))"
                      "(define (spin k a b acc)"
                      "  (if (= k 0) acc (spin (- k 1) a b (triple a b))))"
                      "(list (spin 25 13 4 '())"
                      "      (spin 25 -13 4 '())"
                      "      (spin 25 13 -4 '())"
                      "      (spin 25 -13 -4 '())"
                      "      (spin 25 12 -4 '())"
                      "      (spin 25 -12 4 '())"
                      "      (spin 25 0 -7 '()))",
                      "((3 1 1) (-3 -1 3) (-3 1 -3) (3 -1 -1) (-3 0 0) (-3 0 0) (0 0 0))");

    /* Hot trial-division and register-aliasing loops */
    assert_jit_parity("(define (divisible-sum n d acc)"
                      "  (if (= n 0) acc"
                      "      (divisible-sum (- n 1) d"
                      "                     (if (zero? (modulo n d)) (+ acc (quotient n d)) acc))))"
                      "(define (halve-count x steps)"
                      "  (if (= x 0) steps (halve-count (quotient x 3) (+ steps 1))))"
                      "(list (divisible-sum 100 7 0)"
                      "      (halve-count 1000000 0))",
                      "(105 13)");

    /* 48-bit fixnum boundary: MIN_FIXNUM / -1 overflows 48 bits -> boxed int64 deopt */
    assert_jit_parity("(define (qstep x d k)"
                      "  (if (= k 0) (quotient x d) (qstep x d (- k 1))))"
                      "(define (mstep x d k)"
                      "  (if (= k 0) (modulo x d) (mstep x d (- k 1))))"
                      "(list (qstep -140737488355328 -1 8)"
                      "      (qstep -140737488355328 2 8)"
                      "      (qstep -140737488355328 -2 8)"
                      "      (mstep 1 -140737488355328 8)"
                      "      (mstep -140737488355328 140737488355327 8)"
                      "      (mstep -140737488355328 -1 8)"
                      "      (mstep -1 140737488355327 8)"
                      "      (qstep 100000000000000000000 3 8)"
                      "      (mstep -100000000000000000001 7 8))",
                      "(140737488355328 -70368744177664 70368744177664"
                      " -140737488355327 140737488355326 0 140737488355326"
                      " 33333333333333333333 4)");

    /* Divide-by-zero parity under JIT */
    assert_jit_error_parity("(define (quot-loop k d)"
                            "  (if (= k 0) (quotient 10 d) (quot-loop (- k 1) d)))"
                            "(quot-loop 10 0)");
    assert_jit_error_parity("(define (mod-loop k d)"
                            "  (if (= k 0) (modulo 10 d) (mod-loop (- k 1) d)))"
                            "(mod-loop 10 0)");

    /* Mid-loop global rebinding must invalidate quotient/modulo JIT fast-ops */
    assert_jit_parity("(define orig-quot quotient)"
                      "(define orig-mod modulo)"
                      "(define (step-qm a b) (list (quotient a b) (modulo a b)))"
                      "(define (warm k)"
                      "  (if (= k 0) (step-qm -13 4)"
                      "      (begin (step-qm 13 4) (warm (- k 1)))))"
                      "(let ((before (warm 10)))"
                      "  (set! quotient (lambda (x y) (+ 100 (orig-quot x y))))"
                      "  (set! modulo (lambda (x y) (+ 200 (orig-mod x y))))"
                      "  (let ((during (step-qm -13 4)))"
                      "    (set! quotient orig-quot)"
                      "    (set! modulo orig-mod)"
                      "    (list before during (step-qm -13 4))))",
                      "((-3 3) (97 203) (-3 3))");
}

void test_jit_floats_and_nan(void) {
    assert_jit_parity("(define (sum-f n acc)"
                      "  (if (= n 0) acc (sum-f (- n 1) (+ acc 0.5))))"
                      "(list (sum-f 10 0.0) (< 1.5 2.5) (= 0.0 -0.0) (nan? (+ +inf.0 -inf.0)))",
                      "(5.0 #t #t #t)");
}

void test_jit_flonum_arithmetic_and_branches(void) {
    /* 1. Hot flonum integration loop (+, -, *, /, multi-arg /, unary -, mixed fixnum/flonum, RI +/-) */
    assert_jit_parity("(define (fp-step n x y)"
                      "  (if (= n 0) (+ x y)"
                      "      (let* ((a (+ x 1))"
                      "             (b (- a 2))"
                      "             (c (- y))"
                      "             (nx (+ x (* y 0.25) (/ (- a b) 4.0) (/ 8.0 2 2))))"
                      "        (fp-step (- n 1) nx (if (> nx 5.0) (+ c 1.5) (- nx 0.5))))))"
                      "(let* ((v (fp-step 40 0.0 1.0))"
                      "       (mix (list (+ 2 0.5) (+ 0.5 2) (- 5 1.25) (- 5.25 1) (* 3 1.5) (* 1.5 3))))"
                      "  (list (and (number? v) (inexact? v) (> v 0.0)) mix))",
                      "(#t (2.5 2.5 3.75 4.25 4.5 4.5))");

    /* 2. All 10 fused RR/RI branches & value comparisons across doubles, mixed fixnum/double, -0.0, +/-inf.0, +nan.0
     */
    assert_jit_parity("(define (cmp-val a b)"
                      "  (list (= a b) (< a b) (> a b) (<= a b) (>= a b) (zero? a)))"
                      "(define (cmp-br a b)"
                      "  (list (if (= a b) 1 0)"
                      "        (if (not (= a b)) 1 0)"
                      "        (if (< a b) 1 0)"
                      "        (if (not (< a b)) 1 0)"
                      "        (if (> a b) 1 0)"
                      "        (if (not (> a b)) 1 0)"
                      "        (if (<= a b) 1 0)"
                      "        (if (not (<= a b)) 1 0)"
                      "        (if (>= a b) 1 0)"
                      "        (if (not (>= a b)) 1 0)))"
                      "(define (cmp-ri x)"
                      "  (list (if (= x 3) 1 0)"
                      "        (if (not (= x 3)) 1 0)"
                      "        (if (< x 3) 1 0)"
                      "        (if (not (< x 3)) 1 0)"
                      "        (if (> x 3) 1 0)"
                      "        (if (not (> x 3)) 1 0)"
                      "        (if (<= x 3) 1 0)"
                      "        (if (not (<= x 3)) 1 0)"
                      "        (if (>= x 3) 1 0)"
                      "        (if (not (>= x 3)) 1 0)"
                      "        (if (zero? x) 1 0)"
                      "        (if (not (zero? x)) 1 0)))"
                      "(define (warm-cmp n a b)"
                      "  (if (= n 0) (list (cmp-val a b) (cmp-br a b)) (warm-cmp (- n 1) a b)))"
                      "(define (warm-ri n x)"
                      "  (if (= n 0) (cmp-ri x) (warm-ri (- n 1) x)))"
                      "(list (warm-cmp 15 1.5 2.5)"
                      "      (warm-cmp 15 42 42.0)"
                      "      (warm-cmp 15 3 3.5)"
                      "      (warm-cmp 15 -0.0 0.0))",
                      "(((#f #t #f #t #f #f) (0 1 1 0 0 1 1 0 0 1))"
                      " ((#t #f #f #t #t #f) (1 0 0 1 0 1 1 0 1 0))"
                      " ((#f #t #f #t #f #f) (0 1 1 0 0 1 1 0 0 1))"
                      " ((#t #f #f #t #t #t) (1 0 0 1 0 1 1 0 1 0)))");

    assert_jit_parity("(define (cmp-val a b)"
                      "  (list (= a b) (< a b) (> a b) (<= a b) (>= a b) (zero? a)))"
                      "(define (cmp-br a b)"
                      "  (list (if (= a b) 1 0)"
                      "        (if (not (= a b)) 1 0)"
                      "        (if (< a b) 1 0)"
                      "        (if (not (< a b)) 1 0)"
                      "        (if (> a b) 1 0)"
                      "        (if (not (> a b)) 1 0)"
                      "        (if (<= a b) 1 0)"
                      "        (if (not (<= a b)) 1 0)"
                      "        (if (>= a b) 1 0)"
                      "        (if (not (>= a b)) 1 0)))"
                      "(define (warm-cmp n a b)"
                      "  (if (= n 0) (list (cmp-val a b) (cmp-br a b)) (warm-cmp (- n 1) a b)))"
                      "(list (warm-cmp 15 -inf.0 +inf.0)"
                      "      (warm-cmp 15 +nan.0 1.0)"
                      "      (warm-cmp 15 1.0 +nan.0)"
                      "      (warm-cmp 15 +nan.0 +nan.0))",
                      "(((#f #t #f #t #f #f) (0 1 1 0 0 1 1 0 0 1))"
                      " ((#f #f #f #f #f #f) (0 1 0 1 0 1 0 1 0 1))"
                      " ((#f #f #f #f #f #f) (0 1 0 1 0 1 0 1 0 1))"
                      " ((#f #f #f #f #f #f) (0 1 0 1 0 1 0 1 0 1)))");

    assert_jit_parity("(define (cmp-ri x)"
                      "  (list (if (= x 3) 1 0)"
                      "        (if (not (= x 3)) 1 0)"
                      "        (if (< x 3) 1 0)"
                      "        (if (not (< x 3)) 1 0)"
                      "        (if (> x 3) 1 0)"
                      "        (if (not (> x 3)) 1 0)"
                      "        (if (<= x 3) 1 0)"
                      "        (if (not (<= x 3)) 1 0)"
                      "        (if (>= x 3) 1 0)"
                      "        (if (not (>= x 3)) 1 0)"
                      "        (if (zero? x) 1 0)"
                      "        (if (not (zero? x)) 1 0)))"
                      "(define (warm-ri n x)"
                      "  (if (= n 0) (cmp-ri x) (warm-ri (- n 1) x)))"
                      "(list (warm-ri 15 3.0)"
                      "      (warm-ri 15 -0.0)"
                      "      (warm-ri 15 +nan.0))",
                      "((1 0 0 1 0 1 1 0 1 0 0 1)"
                      " (0 1 1 0 0 1 1 0 0 1 1 0)"
                      " (0 1 0 1 0 1 0 1 0 1 0 1))");

    /* 3. Signed zero & NaN-producing arithmetic stored across hot JIT loops without corrupting tags */
    assert_jit_parity("(define (mk-nans k)"
                      "  (let ((n1 (+ +inf.0 -inf.0))"
                      "        (n2 (* 0.0 +inf.0))"
                      "        (n3 (/ 1.0 +nan.0))"
                      "        (n4 (- +nan.0))"
                      "        (n5 (- (+ +inf.0 -inf.0)))"
                      "        (z1 (- 0.0))"
                      "        (z2 (- -0.0 0)))"
                      "    (if (= k 0) (list (nan? n1) (nan? n2) (nan? n3) (nan? n4) (nan? n5)"
                      "                    (zero? z1) (zero? z2)"
                      "                    (- z1) (number->string z1) (number->string z2))"
                      "        (mk-nans (- k 1)))))"
                      "(mk-nans 20)",
                      "(#t #t #t #t #t #t #t 0.0 \"-0.0\" \"-0.0\")");

    /* 4. Exact rational/integer preservation and divide-by-zero error parity */
    assert_jit_parity("(define (div-loop k acc)"
                      "  (if (= k 0) acc"
                      "      (div-loop (- k 1) (list (/ 1 2) (/ 6 2) (/ 1 2 3.0) (/ 3.0 2)))))"
                      "(div-loop 20 '())",
                      "(1/2 3 0.16666666666666666 1.5)");

    assert_jit_error_parity("(define (d0-loop k x) (if (= k 0) (/ 1.0 x) (d0-loop (- k 1) x)))"
                            "(d0-loop 15 0.0)");
    assert_jit_error_parity("(define (dneg0-loop k x) (if (= k 0) (/ 1.0 x) (dneg0-loop (- k 1) x)))"
                            "(dneg0-loop 15 -0.0)");
    assert_jit_error_parity("(define (dfix0-loop k x) (if (= k 0) (/ 1.0 x) (dfix0-loop (- k 1) x)))"
                            "(dfix0-loop 15 0)");
    assert_jit_error_parity("(define (dmix0-loop k x) (if (= k 0) (/ 1 x) (dmix0-loop (- k 1) x)))"
                            "(dmix0-loop 15 0.0)");
    assert_jit_error_parity("(define (dint0-loop k x) (if (= k 0) (/ 1 x) (dint0-loop (- k 1) x)))"
                            "(dint0-loop 15 0)");

    /* 5. Mid-loop global rebinding must invalidate `/` JIT fast-ops */
    assert_jit_parity("(define orig-div /)"
                      "(define (halve x) (/ x 2.0))"
                      "(define (warm k)"
                      "  (if (= k 0) (halve 8.0) (begin (halve 4.0) (warm (- k 1)))))"
                      "(let ((before (warm 15)))"
                      "  (set! / (lambda (a b) (+ 100.0 (orig-div a b))))"
                      "  (let ((during (halve 8.0)))"
                      "    (set! / orig-div)"
                      "    (list before during (halve 8.0))))",
                      "(4.0 104.0 4.0)");
}

void test_jit_self_and_mutual_recursion(void) {
    /* Deep self recursion: fib, tak, ack */
    assert_jit_parity(
        "(define (fib n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))"
        "(define (tak x y z) (if (not (< y x)) z (tak (tak (- x 1) y z) (tak (- y 1) z x) (tak (- z 1) x y))))"
        "(define (ack m n)"
        "  (cond ((= m 0) (+ n 1))"
        "        ((= n 0) (ack (- m 1) 1))"
        "        (else (ack (- m 1) (ack m (- n 1))))))"
        "(list (fib 20) (tak 12 6 3) (ack 3 4))",
        "(6765 4 125)");

    /* Deep mutual tail recursion across two compiled protos (tests TAIL_CALL_KNOWN TCO) */
    assert_jit_parity("(define (my-even? n) (if (= n 0) #t (my-odd? (- n 1))))"
                      "(define (my-odd? n) (if (= n 0) #f (my-even? (- n 1))))"
                      "(list (my-even? 20000) (my-odd? 20000) (my-odd? 19999))",
                      "(#t #f #t)");

    /* Hard recursion limit error parity */
    assert_jit_error_parity("(define (blow n) (+ 1 (blow (+ n 1))))"
                            "(blow 0)");
}

void test_jit_closures_upvalues_and_boxes(void) {
    /* Closures, mutable captured boxes, closure map, and wide frame (> 16 regs) */
    assert_jit_parity("(define (make-counter start)"
                      "  (let ((n start))"
                      "    (lambda (step) (set! n (+ n step)) n)))"
                      "(define (run-cnt c k acc)"
                      "  (if (= k 0) acc (run-cnt c (- k 1) (+ acc (c 2)))))"
                      "(define (wide a b c d e f g h)"
                      "  (let* ((r1 (+ a b)) (r2 (+ c d)) (r3 (+ e f)) (r4 (+ g h))"
                      "         (r5 (+ r1 r2)) (r6 (+ r3 r4)) (r7 (+ r5 r1)) (r8 (+ r6 r2))"
                      "         (r9 (+ r7 r3)) (r10 (+ r8 r4)) (r11 (+ r9 r10)))"
                      "    (- r11 (+ r5 r6))))"
                      "(define (wide-loop k acc)"
                      "  (if (= k 0) acc (wide-loop (- k 1) (+ acc (wide 1 2 3 4 5 6 7 8)))))"
                      "(list (run-cnt (make-counter 10) 10 0) (wide-loop 20 0))",
                      "(210 720)");
}

void test_jit_pairs_vectors_and_cyclic_gc(void) {
    /* cons/car/cdr/cadr/cddr/list/null?/pair?/vector-ref/vector-set! */
    assert_jit_parity("(define (iota n acc) (if (= n 0) acc (iota (- n 1) (cons n acc))))"
                      "(define (sum-pairs l acc)"
                      "  (if (null? l) acc"
                      "      (if (pair? (cdr l))"
                      "          (sum-pairs (cddr l) (+ acc (+ (car l) (cadr l))))"
                      "          (+ acc (car l)))))"
                      "(define (vec-test n)"
                      "  (let ((v (make-vector n #f)))"
                      "    (let loop ((i 0))"
                      "      (if (< i n)"
                      "          (begin (vector-set! v i (if (= (remainder i 2) 0) i (list i (+ i 1))))"
                      "                 (loop (+ i 1)))"
                      "          (let sum ((j 0) (acc 0))"
                      "            (if (= j n) acc"
                      "                (let ((el (vector-ref v j)))"
                      "                  (sum (+ j 1) (+ acc (if (pair? el) (car el) el))))))))))"
                      "(list (sum-pairs (iota 40 '()) 0) (vec-test 20))",
                      "(820 190)");

    /* Out-of-bounds vector-ref/vector-set! error parity */
    assert_jit_error_parity("(define (bad-vref v k) (if (= k 0) (vector-ref v 99) (bad-vref v (- k 1))))"
                            "(bad-vref #(1 2 3) 4)");
    assert_jit_error_parity("(define (bad-vset v k) (if (= k 0) (vector-set! v -1 0) (bad-vset v (- k 1))))"
                            "(bad-vset (vector 1 2 3) 4)");

    /* Cyclic pair GC inside JITted loop must leave zero live environments/cycles */
    const bool prev = summa_scheme_jit_is_enabled();
    summa_scheme_jit_set_enabled(true);
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       res = {};
        const SummaSchemeError err = summa_scheme_eval_cstr(env,
                                                            "(define (mk-cycles k)"
                                                            "  (if (= k 0) 'done"
                                                            "      (let ((p (cons 1 2)))"
                                                            "        (set-cdr! p p)"
                                                            "        (mk-cycles (- k 1)))))"
                                                            "(mk-cycles 50)",
                                                            &res);
        SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
        summa_scheme_value_free(&res); /* out-parameter filled by eval */
    }
    summa_scheme_collect_cycles();
    summa_scheme_jit_set_enabled(prev);
}

void test_jit_set_rebinding_and_epoch_invalidation(void) {
    /* Rebinding fast-op `+` mid-loop must invalidate JIT fast-ops and use new `+` */
    assert_jit_parity("(define orig+ +)"
                      "(define (step x) (+ x 1))"
                      "(define (run)"
                      "  (let ((a (step 1)) (b (step 2)) (c (step 3)))"
                      "    (set! + (lambda (x y) (orig+ x (orig+ y 10))))"
                      "    (let ((d (step 4)))"
                      "      (set! + orig+)"
                      "      (list a b c d (step 5)))))"
                      "(run)",
                      "(2 3 4 15 6)");

    /* Rebinding a global self-recursive procedure mid-recursion */
    assert_jit_parity("(define (f n)"
                      "  (if (= n 0) 0"
                      "      (begin"
                      "        (if (= n 3) (set! f (lambda (k) (+ k 100))) #f)"
                      "        (+ n (f (- n 1))))))"
                      "(f 6)",
                      "120");
}

void test_jit_callcc_dynamic_wind_and_guard(void) {
    /* call/cc escape out of deep JIT frames */
    assert_jit_parity("(define (search n k)"
                      "  (if (= n 0) 0"
                      "      (if (= n 7) (k 777)"
                      "          (+ n (search (- n 1) k)))))"
                      "(call/cc (lambda (k) (search 20 k)))",
                      "777");

    /* Multi-shot continuation re-entered across JIT frames */
    assert_jit_parity("(define saved #f)"
                      "(define (work n)"
                      "  (if (= n 0) (call/cc (lambda (k) (set! saved k) 1))"
                      "      (+ 10 (work (- n 1)))))"
                      "(let ((r1 (work 5)))"
                      "  (if (= r1 51) (saved 100) r1))",
                      "150");

    /* dynamic-wind around JIT escape */
    assert_jit_parity("(define log '())"
                      "(define (dive n esc)"
                      "  (if (= n 0) (esc 'hit) (+ 1 (dive (- n 1) esc))))"
                      "(let ((res (call/cc (lambda (esc)"
                      "             (dynamic-wind"
                      "               (lambda () (set! log (cons 'in log)))"
                      "               (lambda () (dive 10 esc))"
                      "               (lambda () (set! log (cons 'out log))))))))"
                      "  (list res log))",
                      "(hit (out in))");

    /* guard catching error raised from deep inside JIT frames */
    assert_jit_parity("(define (boom n)"
                      "  (if (= n 0) (car 42) (+ 1 (boom (- n 1)))))"
                      "(guard (ex ((error-object? ex) 'caught))"
                      "  (boom 10))",
                      "caught");

    /* Multi-value return into single-value JIT call site must raise catchable error */
    assert_jit_parity("(define (mv n) (if (= n 0) (values 1 2) (mv (- n 1))))"
                      "(define (caller n) (if (= n 0) (+ 1 (mv 5)) (caller (- n 1))))"
                      "(guard (ex ((error-object? ex) 'mv-caught))"
                      "  (caller 5))",
                      "mv-caught");
}

void test_jit_rest_args_and_arity_errors(void) {
    assert_jit_parity("(define (sum-all first . rest)"
                      "  (let loop ((xs rest) (acc first))"
                      "    (if (null? xs) acc (loop (cdr xs) (+ acc (car xs))))))"
                      "(define (driver k acc)"
                      "  (if (= k 0) acc (driver (- k 1) (+ acc (sum-all 1 2 3 4)))))"
                      "(driver 10 0)",
                      "100");

    assert_jit_error_parity("(define (pair-fn a b) (+ a b))"
                            "(define (driver k) (if (= k 0) (pair-fn 1) (driver (- k 1))))"
                            "(driver 5)");

    assert_jit_error_parity("(define (apply-bad f k) (if (= k 0) (f 1) (apply-bad f (- k 1))))"
                            "(apply-bad 123 5)");
}

void test_jit_containers_chars_and_minmax(void) {
    /* 1. Inline flonum boxing across vector-ref, vector-set!, car, cadr, get-global */
    assert_jit_parity("(define g-flt -0.0)"
                      "(define (vec-accum v i acc)"
                      "  (if (= i (vector-length v)) acc"
                      "      (let ((x (vector-ref v i)))"
                      "        (vector-set! v i (+ x 1.25))"
                      "        (vec-accum v (+ i 1) (+ acc (vector-ref v i))))))"
                      "(define v (vector 1.5 -0.0 2 '#(pair)))"
                      "(vector-set! v 3 -3.5)"
                      "(define p (cons 4.5 (cons -2.25 9.5)))"
                      "(define (read-cells k acc)"
                      "  (if (= k 0) acc"
                      "      (read-cells (- k 1) (+ acc (car p) (cadr p) g-flt))))"
                      "(list (vec-accum v 0 0.0)"
                      "      (let ((s (vector-ref v 1))) (list (inexact? s) s))"
                      "      (eqv? g-flt -0.0)"
                      "      (read-cells 12 0.0))",
                      "(5.0 (#t 1.25) #t 27.0)");

    /* Vector flonum -0.0 / NaN / Inf round-trip in hot JIT loop */
    assert_jit_parity("(define v (vector 0.0 0.0 0.0))"
                      "(define (fill-special k)"
                      "  (if (= k 0)"
                      "      (list (eqv? (vector-ref v 0) -0.0)"
                      "            (= (vector-ref v 1) +inf.0)"
                      "            (nan? (vector-ref v 2)))"
                      "      (begin"
                      "        (vector-set! v 0 -0.0)"
                      "        (vector-set! v 1 +inf.0)"
                      "        (vector-set! v 2 (+ +inf.0 -inf.0))"
                      "        (fill-special (- k 1)))))"
                      "(fill-special 15)",
                      "(#t #t #t)");

    /* 2. abs across fixnums, MIN_FIXNUM overflow, -0.0, -inf.0, +nan.0, rationals */
    assert_jit_parity("(define (run-abs k x acc)"
                      "  (if (= k 0) acc (run-abs (- k 1) x (abs x))))"
                      "(list (run-abs 12 -42 0)"
                      "      (run-abs 12 17 0)"
                      "      (run-abs 12 -140737488355328 0)"
                      "      (eqv? (run-abs 12 -0.0 0.0) 0.0)"
                      "      (run-abs 12 -3.25 0.0)"
                      "      (run-abs 12 -inf.0 0.0)"
                      "      (nan? (run-abs 12 +nan.0 0.0))"
                      "      (run-abs 12 -3/4 0))",
                      "(42 17 140737488355328 #t 3.25 +inf.0 #t 3/4)");
    assert_jit_error_parity("(define (bad-abs k x) (if (= k 0) (abs x) (bad-abs (- k 1) x)))"
                            "(bad-abs 10 'nope)");

    /* 3. min / max across 2-arg, 4-arg, mixed exact/inexact, +/-inf.0, -0.0, NaN in both positions */
    assert_jit_parity("(define (clamp x lo hi) (min hi (max lo x)))"
                      "(define (spin k a b c d)"
                      "  (if (= k 0)"
                      "      (list (min a b) (max a b) (min a b c d) (max a b c d) (clamp b a c))"
                      "      (spin (- k 1) a b c d)))"
                      "(list (spin 15 5 -3 2 -9)"
                      "      (spin 15 3 2.5 4 1)"
                      "      (inexact? (max 3 2.5))"
                      "      (let ((ns (spin 15 1.0 +nan.0 2.0 3.0)))"
                      "        (list (nan? (car ns)) (nan? (cadr ns)) (nan? (list-ref ns 2))"
                      "              (nan? (list-ref ns 3)) (nan? (list-ref ns 4))))"
                      "      (list (nan? (max +nan.0 1.0)) (nan? (min 1 +nan.0)) (= -inf.0 (min -inf.0 5 1.0))))",
                      "((-3 5 -9 5 2) (2.5 3.0 1.0 4.0 3.0) #t (#t #t #t #t #t) (#t #t #t))");
    assert_jit_parity("(define (negz-check k)"
                      "  (if (= k 0)"
                      "      (list (eqv? (min -0.0 0.0) -0.0)"
                      "            (eqv? (max -0.0 0.0) -0.0)"
                      "            (eqv? (min 0.0 -0.0) 0.0))"
                      "      (negz-check (- k 1))))"
                      "(negz-check 15)",
                      "(#t #t #t)");
    assert_jit_error_parity("(define (bad-max k a b) (if (= k 0) (max a b) (bad-max (- k 1) a b)))"
                            "(bad-max 10 1 'bad)");

    /* 4. char=? ASCII/Unicode & wrong-type parity */
    assert_jit_parity("(define (count-eq cs target acc)"
                      "  (if (null? cs) acc"
                      "      (count-eq (cdr cs) target (if (char=? (car cs) target) (+ acc 1) acc))))"
                      "(define (warm k)"
                      "  (if (= k 0)"
                      "      (list (count-eq '(#\\a #\\b #\\a #\\λ #\\a) #\\a 0)"
                      "            (char=? #\\λ #\\λ)"
                      "            (char=? #\\a #\\A))"
                      "      (begin (count-eq '(#\\a #\\b) #\\a 0) (warm (- k 1)))))"
                      "(warm 15)",
                      "(3 #t #f)");
    assert_jit_error_parity("(define (bad-ceq k a b) (if (= k 0) (char=? a b) (bad-ceq (- k 1) a b)))"
                            "(bad-ceq 10 1 1)");

    /* 5. length & list-ref across normal, boundary (>4095), dotted, cyclic, out-of-range, non-list */
    assert_jit_parity("(define (build n acc) (if (= n 0) acc (build (- n 1) (cons n acc))))"
                      "(define long-list (build 4200 '()))"
                      "(define (warm-list k xs)"
                      "  (if (= k 0)"
                      "      (list (length '()) (length xs) (list-ref xs 0) (list-ref xs 3)"
                      "            (list-ref '(9.5 . 7) 0) (length long-list) (list-ref long-list 4100))"
                      "      (begin (length xs) (list-ref xs 1) (warm-list (- k 1) xs))))"
                      "(warm-list 15 '(10 20 30 40.5))",
                      "(0 4 10 40.5 9.5 4200 4101)");
    assert_jit_error_parity("(define (bad-len k xs) (if (= k 0) (length xs) (bad-len (- k 1) xs)))"
                            "(bad-len 10 '(1 2 . 3))");
    assert_jit_error_parity("(define (bad-cyc k)"
                            "  (let ((c (list 1 2))) (set-cdr! (cdr c) c)"
                            "    (if (= k 0) (length c) (length c))))"
                            "(let loop ((k 12)) (if (= k 0) (bad-cyc 0) (begin (length '(1 2)) (loop (- k 1)))))");
    assert_jit_error_parity("(define (bad-lref k xs i) (if (= k 0) (list-ref xs i) (bad-lref (- k 1) xs i)))"
                            "(bad-lref 10 '(1 2) 2)");
    assert_jit_error_parity("(define (neg-lref k xs i) (if (= k 0) (list-ref xs i) (neg-lref (- k 1) xs i)))"
                            "(neg-lref 10 '(1 2) -1)");
    assert_jit_error_parity("(define (bad-vlen k x) (if (= k 0) (vector-length x) (bad-vlen (- k 1) x)))"
                            "(bad-vlen 10 '(1 2))");

    /* 6. Mid-loop global rebinding invalidates new JIT fast-ops */
    assert_jit_parity("(define orig-max max)"
                      "(define orig-len length)"
                      "(define (step x xs) (list (orig-max 1 2) (max x 10) (length xs)))"
                      "(define (warm k)"
                      "  (if (= k 0) (step 5 '(1 2 3))"
                      "      (begin (step 1 '(1)) (warm (- k 1)))))"
                      "(let ((before (warm 12)))"
                      "  (set! max (lambda (a b) (+ 100 (orig-max a b))))"
                      "  (set! length (lambda (xs) (+ 200 (orig-len xs))))"
                      "  (let ((during (step 5 '(1 2 3))))"
                      "    (set! max orig-max)"
                      "    (set! length orig-len)"
                      "    (list before during (step 5 '(1 2 3)))))",
                      "((2 10 3) (2 110 203) (2 10 3))");
}

void test_jit_inline_cons_list_and_pair_release(void) {
    /* 1. cons & small list (1..4 and 5+ args) across all 6 fast inline types + slow heap/imm types */
    assert_jit_parity("(define (mk-all k x s v)"
                      "  (if (= k 0)"
                      "      (let* ((a (list 42))"
                      "             (b (list -0.0 'sym))"
                      "             (c (list #t () +nan.0))"
                      "             (d (list 1 2 3 a))"
                      "             (e (list 1 2 3 4 5))"
                      "             (f (cons #\\z (cons s (cons v (cons 100000000000000000000 (lambda (y) y)))))))"
                      "        (list (car a) (eqv? (car b) -0.0) (cadr b)"
                      "              (car c) (null? (cadr c)) (nan? (list-ref c 2))"
                      "              (length d) (caar (cdddr d)) (length e)"
                      "              (car f) (cadr f) (vector-ref (car (cddr f)) 0) ((cdr (cdddr f)) 9)))"
                      "      (begin (list 1 2) (list 1 2 3 4) (cons x '()) (mk-all (- k 1) x s v))))"
                      "(mk-all 15 7 \"hi\" #(99))",
                      "(42 #t sym #t #t #t 4 42 5 #\\z \"hi\" 99 9)");

    /* 2. Multi-slab live pairs (>1500 across >=3 512-slot slabs) + build/drop reuse cycle */
    assert_jit_parity("(define (build-n n acc)"
                      "  (if (= n 0) acc (build-n (- n 1) (cons n acc))))"
                      "(define (drop-churn k acc)"
                      "  (if (= k 0) acc"
                      "      (let ((xs (build-n 600 '())))"
                      "        (drop-churn (- k 1) (+ acc (car xs) (length xs))))))"
                      "(let* ((big (build-n 1600 '()))"
                      "       (churn (drop-churn 15 0)))"
                      "  (list (length big) (car big) (list-ref big 1599) churn))",
                      "(1600 1 1600 9015)");

    /* 3. Self-cons shared car/cdr retain parity */
    assert_jit_parity("(define (self-cons-loop k acc)"
                      "  (if (= k 0) acc"
                      "      (let* ((p (cons k (+ k 1)))"
                      "             (q (cons p p)))"
                      "        (self-cons-loop (- k 1) (+ acc (car (car q)) (cdr (cdr q)))))))"
                      "(self-cons-loop 30 0)",
                      "960");

    /* 4. Mixed scalar/heap spine release + mid-spine slow handoff + registered circular pairs */
    assert_jit_parity("(define (mixed-churn k acc)"
                      "  (if (= k 0) acc"
                      "      (let* ((tail (list 10 20 \"mid\" #(30)))"
                      "             (head (cons 1 (cons #t (cons 'x tail))))"
                      "             (l2 (list \"front\" 2 3 4)))"
                      "        (mixed-churn (- k 1) (+ acc (car head) (length tail) (length l2))))))"
                      "(define (cycle-step k acc)"
                      "  (if (= k 0) acc"
                      "      (let ((c (cons k (cons (+ k 1) '()))))"
                      "        (set-cdr! (cdr c) c)"
                      "        (cycle-step (- k 1) (+ acc (car c) (cadr c))))))"
                      "(list (mixed-churn 25 0) (cycle-step 40 0))",
                      "(225 1680)");
}

void test_jit_symbol_boxing_proc_ret_and_indirect_tail_call(void) {
    /* 1. Inline symbol boxing from pairs and globals across >=30 iterations */
    assert_jit_parity("(define g-sym 'alpha)"
                      "(define (walk-sym expr k acc)"
                      "  (if (= k 0) acc"
                      "      (let ((op (car expr)) (lhs (cadr expr)) (rhs (caddr expr)) (dot '(p . q)))"
                      "        (walk-sym expr (- k 1)"
                      "                  (+ acc (if (eq? op '+) 1 0)"
                      "                         (if (eq? lhs 'x) 2 0)"
                      "                         (if (eq? (car dot) 'p) 4 0)"
                      "                         (if (eq? g-sym 'alpha) 8 0)"
                      "                         (if (symbol? rhs) 0 16))))))"
                      "(walk-sym '(+ x 3) 40 0)",
                      "1240");

    /* 2. Inline OWNS_PROC fast-path closure returns (count >= 2) + one-shot closure slow disposal (count == 1) */
    assert_jit_parity("(define (my-map f xs)"
                      "  (if (null? xs) '() (cons (f (car xs)) (my-map f (cdr xs)))))"
                      "(define (my-fold f init xs)"
                      "  (if (null? xs) init (my-fold f (f init (car xs)) (cdr xs))))"
                      "(define (mk-iota n acc)"
                      "  (if (= n 0) acc (mk-iota (- n 1) (cons n acc))))"
                      "(define (oneshot-churn k acc)"
                      "  (if (= k 0) acc"
                      "      (oneshot-churn (- k 1)"
                      "                     (+ acc (((lambda (y) (lambda (x) (+ x y))) k) k)))))"
                      "(let* ((xs (mk-iota 50 '()))"
                      "       (bias 3)"
                      "       (mapped (my-map (lambda (n) (+ n bias)) xs))"
                      "       (sum (my-fold (lambda (a b) (+ a b)) 0 mapped)))"
                      "  (list sum (oneshot-churn 25 0)))",
                      "(1425 650)");

    /* 3. Native indirect VM_OP_TAIL_CALL: deep 100k TCO, callee_reg < argc, mutual closure TCO */
    assert_jit_parity("(define (tco-driver n acc step)"
                      "  (if (= n 0) acc (step n acc step)))"
                      "(define (make-stepper delta)"
                      "  (lambda (n acc self)"
                      "    (if (= n 0) acc (tco-driver (- n 1) (+ acc delta) self))))"
                      "(define (tramp-0 f x y) (f x y))"
                      "(define (tramp-hi a b f) (f (+ a 1) (+ b 2)))"
                      "(define (mutual-indirect n e? o?)"
                      "  (if (= n 0) #t (o? (- n 1) o? e?)))"
                      "(define (odd-k n self other)"
                      "  (if (= n 0) #f (other (- n 1) other self)))"
                      "(let* ((delta 2)"
                      "       (stepper (make-stepper delta))"
                      "       (deep (tco-driver 100000 0 stepper))"
                      "       (t0 (tramp-0 (lambda (u v) (+ (* u 10) v)) 3 4))"
                      "       (thi (tramp-hi 5 6 (lambda (u v) (+ u v))))"
                      "       (ev (mutual-indirect 20000 mutual-indirect odd-k)))"
                      "  (list deep t0 thi ev))",
                      "(200000 34 14 #t)");

    /* 4. One-shot (count==1) -> one-shot -> static proc indirect tail chains & larger callee max_regs */
    assert_jit_parity("(define (static-fin x) (+ x 1000))"
                      "(define (call-static f n) (f n))"
                      "(define (big-frame x)"
                      "  (let* ((a (+ x 1)) (b (+ a 2)) (c (+ b 3)) (d (+ c 4))"
                      "         (e (+ d 5)) (g (+ e 6)) (h (+ g 7)) (i (+ h 8))"
                      "         (j (+ i 9)) (k (+ j 10)) (l (+ k 11)) (m (+ l 12)))"
                      "    (+ m 1)))"
                      "(define (chain-step k acc)"
                      "  (if (= k 0) acc"
                      "      (let ((res (((lambda (f1)"
                      "                     (lambda (x) (f1 (+ x 1))))"
                      "                   ((lambda (bias)"
                      "                      (lambda (v) (call-static static-fin (+ v bias))))"
                      "                    k))"
                      "                  k)))"
                      "        (chain-step (- k 1) (+ acc (call-static big-frame k) res)))))"
                      "(chain-step 30 0)",
                      "33795");

    /* 5. Indirect tail call deopt fallbacks: variadic closure, C builtin, arity error & call/cc */
    assert_jit_parity("(define (apply2 f x y) (f x y))"
                      "(define (apply1 f x) (f x))"
                      "(define (run-fallbacks k acc)"
                      "  (if (= k 0) acc"
                      "      (let* ((v1 (apply2 (lambda (a . rest) (+ a (car rest))) k (+ k 1)))"
                      "             (v2 (apply2 + k 2))"
                      "             (v3 (call-with-current-continuation"
                      "                  (lambda (esc) (apply1 (lambda (n) (esc (+ n 3))) k))))"
                      "             (v4 (guard (err (#t 100)) (apply2 (lambda (one) one) k 99))))"
                      "        (run-fallbacks (- k 1) (+ acc v1 v2 v3 v4)))))"
                      "(run-fallbacks 25 0)",
                      "3950");
}

void test_jit_arm64_encoder_unit(void) {
    SCOPED_A64_BUF(b) {
        /* Verify canonical AArch64 instruction words */
        summa_jit_a64_movz(&b, A64_X0, 0x1234u, 0u);
        SUMMA_TEST_ASSERT_EQ(0xD2824680u, b.words[0]);

        summa_jit_a64_movk(&b, A64_X0, 0x5678u, 1u);
        SUMMA_TEST_ASSERT_EQ(0xF2AACF00u, b.words[1]);

        summa_jit_a64_add_imm(&b, A64_X0, A64_X0, 42u);
        SUMMA_TEST_ASSERT_EQ(0x9100A800u, b.words[2]);

        summa_jit_a64_ubfx(&b, A64_X1, A64_X0, 0u, 48u);
        SUMMA_TEST_ASSERT_EQ(0xD340BC01u, b.words[3]);

        summa_jit_a64_sbfx(&b, A64_X2, A64_X0, 0u, 48u);
        SUMMA_TEST_ASSERT_EQ(0x9340BC02u, b.words[4]);

        summa_jit_a64_eor_reg(&b, A64_X3, A64_X0, A64_X2);
        SUMMA_TEST_ASSERT_EQ(0xCA020003u, b.words[5]);

        summa_jit_a64_ret(&b);
        SUMMA_TEST_ASSERT_EQ(0xD65F03C0u, b.words[6]);

        /* Forward & backward branch patching */
        const uint32_t fwd_b    = summa_jit_a64_b(&b, 0);
        const uint32_t fwd_cond = summa_jit_a64_b_cond(&b, A64_COND_EQ, 0);
        const uint32_t fwd_cbz  = summa_jit_a64_cbz_x(&b, A64_X0, 0);
        const uint32_t fwd_adr  = summa_jit_a64_adr(&b, A64_X16, 0);
        const uint32_t target_w = b.len;
        summa_jit_a64_ret(&b);
        const uint32_t back_b = summa_jit_a64_b(&b, 0);

        SUMMA_TEST_ASSERT(summa_jit_a64_patch(&b, fwd_b, target_w, A64_FIXUP_B26));
        SUMMA_TEST_ASSERT(summa_jit_a64_patch(&b, fwd_cond, target_w, A64_FIXUP_BCOND19));
        SUMMA_TEST_ASSERT(summa_jit_a64_patch(&b, fwd_cbz, target_w, A64_FIXUP_CBZ19));
        SUMMA_TEST_ASSERT(summa_jit_a64_patch(&b, fwd_adr, target_w, A64_FIXUP_ADR21));
        SUMMA_TEST_ASSERT(summa_jit_a64_patch(&b, back_b, target_w, A64_FIXUP_B26));

        SUMMA_TEST_ASSERT_EQ(0x14000004u, b.words[fwd_b]);    /* B +4 words */
        SUMMA_TEST_ASSERT_EQ(0x54000060u, b.words[fwd_cond]); /* B.EQ +3 words */
        SUMMA_TEST_ASSERT_EQ(0xB4000040u, b.words[fwd_cbz]);  /* CBZ X0, +2 words */
        SUMMA_TEST_ASSERT_EQ(0x10000030u, b.words[fwd_adr]);  /* ADR X16, +4 bytes */
        SUMMA_TEST_ASSERT_EQ(0x17FFFFFFu, b.words[back_b]);   /* B -1 word */
        SUMMA_TEST_ASSERT(!b.failed);
    }

    SCOPED_A64_BUF(fb) {
        summa_jit_a64_sub_reg(&fb, A64_X3, A64_X1, A64_X2);
        SUMMA_TEST_ASSERT_EQ(0xCB020023u, fb.words[0]);

        summa_jit_a64_csel(&fb, A64_X0, A64_X3, A64_X0, A64_COND_VS);
        SUMMA_TEST_ASSERT_EQ(0x9A806060u, fb.words[1]);

        summa_jit_a64_fmov_d_x(&fb, A64_D0, A64_X1);
        SUMMA_TEST_ASSERT_EQ(0x9E670020u, fb.words[2]);

        summa_jit_a64_fmov_x_d(&fb, A64_X0, A64_D0);
        SUMMA_TEST_ASSERT_EQ(0x9E660000u, fb.words[3]);

        summa_jit_a64_scvtf_d_x(&fb, A64_D0, A64_X1);
        SUMMA_TEST_ASSERT_EQ(0x9E620020u, fb.words[4]);

        summa_jit_a64_fadd_d(&fb, A64_D0, A64_D0, A64_D1);
        SUMMA_TEST_ASSERT_EQ(0x1E612800u, fb.words[5]);

        summa_jit_a64_fsub_d(&fb, A64_D0, A64_D0, A64_D1);
        SUMMA_TEST_ASSERT_EQ(0x1E613800u, fb.words[6]);

        summa_jit_a64_fmul_d(&fb, A64_D0, A64_D0, A64_D1);
        SUMMA_TEST_ASSERT_EQ(0x1E610800u, fb.words[7]);

        summa_jit_a64_fdiv_d(&fb, A64_D0, A64_D0, A64_D1);
        SUMMA_TEST_ASSERT_EQ(0x1E611800u, fb.words[8]);

        summa_jit_a64_fneg_d(&fb, A64_D0, A64_D0);
        SUMMA_TEST_ASSERT_EQ(0x1E614000u, fb.words[9]);

        summa_jit_a64_fcmp_d(&fb, A64_D0, A64_D1);
        SUMMA_TEST_ASSERT_EQ(0x1E612000u, fb.words[10]);

        summa_jit_a64_fcmp_d_zero(&fb, A64_D0);
        SUMMA_TEST_ASSERT_EQ(0x1E602008u, fb.words[11]);

        summa_jit_a64_fabs_d(&fb, A64_D0, A64_D0);
        SUMMA_TEST_ASSERT_EQ(0x1E60C000u, fb.words[12]);

        summa_jit_a64_fcsel_d(&fb, A64_D0, A64_D1, A64_D0, A64_COND_GT);
        SUMMA_TEST_ASSERT_EQ(0x1E60CC20u, fb.words[13]);

        summa_jit_a64_fcsel_d(&fb, A64_D0, A64_D1, A64_D0, A64_COND_MI);
        SUMMA_TEST_ASSERT_EQ(0x1E604C20u, fb.words[14]);
        SUMMA_TEST_ASSERT(!fb.failed);
    }

    /* Emit full ARM64 code for a real compiled Scheme procedure */
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue res = {};
        SUMMA_TEST_ASSERT(
            !summa_scheme_eval_cstr(env, "(define (f n) (if (< n 2) n (+ (f (- n 1)) (f (- n 2))))) (f 3)", &res).had);
        summa_scheme_value_free(&res); /* out-parameter filled by eval */
        SummaSchemeBinding b = {};
        SUMMA_TEST_ASSERT(!summa_scheme_environment_get_name(env, summa_scheme_symbol_intern("f"), &b).had);
        const SummaSchemeVmProto proto = b.value.value.procedure->vm_proto;
        SUMMA_TEST_ASSERT(proto != nullptr);

        uint32_t* words    = nullptr;
        uint32_t  word_len = 0u;
        uint32_t  fast_off = 0u;
        uint32_t  tail_off = 0u;
        uint32_t* pc_offs  = nullptr;
        SUMMA_TEST_ASSERT(summa_scheme_jit_emit_arm64(proto, &words, &word_len, &fast_off, &tail_off, &pc_offs));
        SCOPED_HEAP_PTR(words_guard, words)
        SCOPED_HEAP_PTR(pcoffs_guard, pc_offs) {
            SUMMA_TEST_ASSERT(word_len > 20u);
            SUMMA_TEST_ASSERT(fast_off > 0u && tail_off > fast_off);
            SUMMA_TEST_ASSERT_EQ(0u, pc_offs[0]);
            for (uint32_t i = 1u; i < proto->code_len; i++) {
                SUMMA_TEST_ASSERT(pc_offs[i] >= pc_offs[i - 1u]);
            }
        }
    }
}

void test_jit_x64_encoder_unit(void) {
    SCOPED_X64_BUF(b) {
        /* Verify canonical x86-64 encodings including R12 SIB & RBP disp0 rules */
        summa_jit_x64_push(&b, X64_RBP);
        SUMMA_TEST_ASSERT_EQ(0x55u, b.bytes[0]);

        summa_jit_x64_push(&b, X64_R12);
        SUMMA_TEST_ASSERT_EQ(0x41u, b.bytes[1]);
        SUMMA_TEST_ASSERT_EQ(0x54u, b.bytes[2]);

        /* mov rax, [r12 + 0x10] -> REX.WB (0x49) 8B 44 24 10 */
        const uint32_t o_r12 = b.len;
        summa_jit_x64_mov_rm64(&b, X64_RAX, X64_R12, 0x10);
        SUMMA_TEST_ASSERT_EQ(5u, b.len - o_r12);
        SUMMA_TEST_ASSERT_EQ(0x49u, b.bytes[o_r12 + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x8Bu, b.bytes[o_r12 + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x44u, b.bytes[o_r12 + 2u]);
        SUMMA_TEST_ASSERT_EQ(0x24u, b.bytes[o_r12 + 3u]);
        SUMMA_TEST_ASSERT_EQ(0x10u, b.bytes[o_r12 + 4u]);

        /* mov rcx, [rbp + 0] -> REX.W (0x48) 8B 4D 00 (must use mod=01 disp8=0!) */
        const uint32_t o_rbp = b.len;
        summa_jit_x64_mov_rm64(&b, X64_RCX, X64_RBP, 0);
        SUMMA_TEST_ASSERT_EQ(4u, b.len - o_rbp);
        SUMMA_TEST_ASSERT_EQ(0x48u, b.bytes[o_rbp + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x8Bu, b.bytes[o_rbp + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x4Du, b.bytes[o_rbp + 2u]);
        SUMMA_TEST_ASSERT_EQ(0x00u, b.bytes[o_rbp + 3u]);

        /* xor rdx, rcx -> REX.W (0x48) 31 CA */
        const uint32_t o_xor = b.len;
        summa_jit_x64_xor_rr(&b, X64_RDX, X64_RCX);
        SUMMA_TEST_ASSERT_EQ(3u, b.len - o_xor);
        SUMMA_TEST_ASSERT_EQ(0x48u, b.bytes[o_xor + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x31u, b.bytes[o_xor + 1u]);
        SUMMA_TEST_ASSERT_EQ(0xCAu, b.bytes[o_xor + 2u]);

        /* movq xmm0, rax -> 66 48 0F 6E C0 */
        const uint32_t o_mq1 = b.len;
        summa_jit_x64_movq_xmm_r64(&b, X64_XMM0, X64_RAX);
        SUMMA_TEST_ASSERT_EQ(5u, b.len - o_mq1);
        SUMMA_TEST_ASSERT_EQ(0x66u, b.bytes[o_mq1 + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x48u, b.bytes[o_mq1 + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x0Fu, b.bytes[o_mq1 + 2u]);
        SUMMA_TEST_ASSERT_EQ(0x6Eu, b.bytes[o_mq1 + 3u]);
        SUMMA_TEST_ASSERT_EQ(0xC0u, b.bytes[o_mq1 + 4u]);

        /* movq rax, xmm0 -> 66 48 0F 7E C0 */
        const uint32_t o_mq2 = b.len;
        summa_jit_x64_movq_r64_xmm(&b, X64_RAX, X64_XMM0);
        SUMMA_TEST_ASSERT_EQ(5u, b.len - o_mq2);
        SUMMA_TEST_ASSERT_EQ(0x66u, b.bytes[o_mq2 + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x48u, b.bytes[o_mq2 + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x0Fu, b.bytes[o_mq2 + 2u]);
        SUMMA_TEST_ASSERT_EQ(0x7Eu, b.bytes[o_mq2 + 3u]);
        SUMMA_TEST_ASSERT_EQ(0xC0u, b.bytes[o_mq2 + 4u]);

        /* cvtsi2sd xmm0, rax -> F2 48 0F 2A C0 */
        const uint32_t o_cv = b.len;
        summa_jit_x64_cvtsi2sd(&b, X64_XMM0, X64_RAX);
        SUMMA_TEST_ASSERT_EQ(5u, b.len - o_cv);
        SUMMA_TEST_ASSERT_EQ(0xF2u, b.bytes[o_cv + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x48u, b.bytes[o_cv + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x0Fu, b.bytes[o_cv + 2u]);
        SUMMA_TEST_ASSERT_EQ(0x2Au, b.bytes[o_cv + 3u]);
        SUMMA_TEST_ASSERT_EQ(0xC0u, b.bytes[o_cv + 4u]);

        /* addsd/subsd/mulsd/divsd xmm0, xmm1 -> F2 0F 58|5C|59|5E C1 */
        const uint32_t o_sd = b.len;
        summa_jit_x64_addsd(&b, X64_XMM0, X64_XMM1);
        summa_jit_x64_subsd(&b, X64_XMM0, X64_XMM1);
        summa_jit_x64_mulsd(&b, X64_XMM0, X64_XMM1);
        summa_jit_x64_divsd(&b, X64_XMM0, X64_XMM1);
        SUMMA_TEST_ASSERT_EQ(16u, b.len - o_sd);
        SUMMA_TEST_ASSERT_EQ(0x58u, b.bytes[o_sd + 2u]);
        SUMMA_TEST_ASSERT_EQ(0x5Cu, b.bytes[o_sd + 6u]);
        SUMMA_TEST_ASSERT_EQ(0x59u, b.bytes[o_sd + 10u]);
        SUMMA_TEST_ASSERT_EQ(0x5Eu, b.bytes[o_sd + 14u]);
        SUMMA_TEST_ASSERT_EQ(0xC1u, b.bytes[o_sd + 15u]);

        /* ucomisd xmm0, xmm1 -> 66 0F 2E C1 */
        const uint32_t o_uc = b.len;
        summa_jit_x64_ucomisd(&b, X64_XMM0, X64_XMM1);
        SUMMA_TEST_ASSERT_EQ(4u, b.len - o_uc);
        SUMMA_TEST_ASSERT_EQ(0x66u, b.bytes[o_uc + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x0Fu, b.bytes[o_uc + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x2Eu, b.bytes[o_uc + 2u]);
        SUMMA_TEST_ASSERT_EQ(0xC1u, b.bytes[o_uc + 3u]);

        /* cmovp rax, rdx -> 48 0F 4A C2 */
        const uint32_t o_cm = b.len;
        summa_jit_x64_cmovcc_rr(&b, X64_CC_P, X64_RAX, X64_RDX);
        SUMMA_TEST_ASSERT_EQ(4u, b.len - o_cm);
        SUMMA_TEST_ASSERT_EQ(0x48u, b.bytes[o_cm + 0u]);
        SUMMA_TEST_ASSERT_EQ(0x0Fu, b.bytes[o_cm + 1u]);
        SUMMA_TEST_ASSERT_EQ(0x4Au, b.bytes[o_cm + 2u]);
        SUMMA_TEST_ASSERT_EQ(0xC2u, b.bytes[o_cm + 3u]);

        /* Forward & backward rel32 patching */
        const uint32_t fwd_jmp = summa_jit_x64_jmp_rel32(&b);
        const uint32_t fwd_je  = summa_jit_x64_jcc_rel32(&b, X64_CC_E);
        const uint32_t target  = b.len;
        summa_jit_x64_ret(&b);
        const uint32_t back_jmp = summa_jit_x64_jmp_rel32(&b);

        SUMMA_TEST_ASSERT(summa_jit_x64_patch_rel32(&b, fwd_jmp, target));
        SUMMA_TEST_ASSERT(summa_jit_x64_patch_rel32(&b, fwd_je, target));
        SUMMA_TEST_ASSERT(summa_jit_x64_patch_rel32(&b, back_jmp, target));

        /* fwd_jmp is followed by 6-byte JE rel32 -> rel32 == +6 */
        int32_t rel_fwd = 0;
        memcpy(&rel_fwd, b.bytes + fwd_jmp, sizeof(rel_fwd));
        SUMMA_TEST_ASSERT_EQ(6, rel_fwd);

        /* fwd_je lands immediately after itself -> rel32 == 0 */
        int32_t rel_je = 0;
        memcpy(&rel_je, b.bytes + fwd_je, sizeof(rel_je));
        SUMMA_TEST_ASSERT_EQ(0, rel_je);

        /* back_jmp jumps over ret (1) + jmp rel32 (5) -> rel32 == -6 */
        int32_t rel_back = 0;
        memcpy(&rel_back, b.bytes + back_jmp, sizeof(rel_back));
        SUMMA_TEST_ASSERT_EQ(-6, rel_back);
        SUMMA_TEST_ASSERT(!b.failed);
    }

    /* Emit full x86-64 code for a real compiled Scheme procedure */
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue res = {};
        SUMMA_TEST_ASSERT(
            !summa_scheme_eval_cstr(env, "(define (f n) (if (< n 2) n (+ (f (- n 1)) (f (- n 2))))) (f 3)", &res).had);
        summa_scheme_value_free(&res); /* out-parameter filled by eval */
        SummaSchemeBinding b = {};
        SUMMA_TEST_ASSERT(!summa_scheme_environment_get_name(env, summa_scheme_symbol_intern("f"), &b).had);
        const SummaSchemeVmProto proto = b.value.value.procedure->vm_proto;
        SUMMA_TEST_ASSERT(proto != nullptr);

        uint8_t*  bytes    = nullptr;
        uint32_t  byte_len = 0u;
        uint32_t  fast_off = 0u;
        uint32_t  tail_off = 0u;
        uint32_t* pc_offs  = nullptr;
        SUMMA_TEST_ASSERT(summa_scheme_jit_emit_x64(proto, &bytes, &byte_len, &fast_off, &tail_off, &pc_offs));
        SCOPED_HEAP_PTR(bytes_guard, bytes)
        SCOPED_HEAP_PTR(pcoffs_guard, pc_offs) {
            SUMMA_TEST_ASSERT(byte_len > 64u);
            SUMMA_TEST_ASSERT(fast_off > 0u && tail_off > fast_off);
            SUMMA_TEST_ASSERT_EQ(0u, pc_offs[0]);
            for (uint32_t i = 1u; i < proto->code_len; i++) {
                SUMMA_TEST_ASSERT(pc_offs[i] >= pc_offs[i - 1u]);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.jit", argc, argv);
    SUMMA_TEST_RUN(test_jit_feature_flag_api);
    SUMMA_TEST_RUN(test_jit_cold_start_threshold);
    SUMMA_TEST_RUN(test_jit_fixnum_arithmetic_and_overflow);
    SUMMA_TEST_RUN(test_jit_quotient_remainder_modulo);
    SUMMA_TEST_RUN(test_jit_floats_and_nan);
    SUMMA_TEST_RUN(test_jit_flonum_arithmetic_and_branches);
    SUMMA_TEST_RUN(test_jit_self_and_mutual_recursion);
    SUMMA_TEST_RUN(test_jit_closures_upvalues_and_boxes);
    SUMMA_TEST_RUN(test_jit_pairs_vectors_and_cyclic_gc);
    SUMMA_TEST_RUN(test_jit_set_rebinding_and_epoch_invalidation);
    SUMMA_TEST_RUN(test_jit_callcc_dynamic_wind_and_guard);
    SUMMA_TEST_RUN(test_jit_rest_args_and_arity_errors);
    SUMMA_TEST_RUN(test_jit_containers_chars_and_minmax);
    SUMMA_TEST_RUN(test_jit_inline_cons_list_and_pair_release);
    SUMMA_TEST_RUN(test_jit_symbol_boxing_proc_ret_and_indirect_tail_call);
    SUMMA_TEST_RUN(test_jit_arm64_encoder_unit);
    SUMMA_TEST_RUN(test_jit_x64_encoder_unit);
    summa_scheme_jit_shutdown();
    return summa_test_end();
}
