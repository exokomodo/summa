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
#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IPC_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_WORKER_POOL_SCHEME_IMPLEMENTATION

#include <summa/worker_pool/worker_pool_scheme.h>
#include <summa/worker_pool/worker_pool_scheme.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef SummaSchemeEnvironment ScopedScmEnv;

static void destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_worker_pool_scheme_shutdown_all();
}

#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void assert_eval_true(SummaSchemeEnvironment env, const char* expr) {
    SummaSchemeValue res = summa_make_scheme_unspecified();
    SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
    if (err.had)
        printf("scheme eval error: %s\n", err.message ? err.message : "(null)");
    SUMMA_TEST_ASSERT(!err.had);
    SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
    summa_scheme_value_free(&res);
}

void test_scheme_worker_pool_submit_thunk_and_closures(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT_NOT_NULL(env);
        SUMMA_TEST_ASSERT(summa_worker_pool_scheme_register(env));

        assert_eval_true(env,
                         "(define factor 7)\n"
                         "(define (scale x) (* x factor))\n"
                         "(define pool (make-worker-pool 4))\n"
                         "(define f1 (worker-pool-submit pool + 10 20 30))\n"
                         "(define f2 (worker-pool-submit pool scale 6))\n"
                         "(define f3 (let ((bias 5))\n"
                         "             (worker-pool-submit pool (lambda (a b) (+ (* a factor) b bias)) 3 4)))\n"
                         "(define f4 (worker-pool-submit-thunk pool (lambda () (list 'ok factor (* 2 3)))))\n"
                         "(define r1 (future-get f1))\n"
                         "(define r2 (future-get f2))\n"
                         "(define r3 (future-get f3))\n"
                         "(define r4 (future-get f4))\n"
                         "(define ready-ok (and (future-ready? f1) (future-ready? f2) (future-ready? f4)))\n"
                         "(define st (worker-pool-stats pool))\n"
                         "(worker-pool-drain pool)\n"
                         "(worker-pool-shutdown! pool)\n"
                         "(and (= r1 60)\n"
                         "     (= r2 42)\n"
                         "     (= r3 30)\n"
                         "     (equal? r4 '(ok 7 6))\n"
                         "     ready-ok\n"
                         "     (eq? (cdr (assq 'backend st)) 'threads)\n"
                         "     (= (cdr (assq 'threads st)) 4)\n"
                         "     (>= (cdr (assq 'completed st)) 4))\n");
    }
}

void test_scheme_worker_pool_map_and_isolation(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_worker_pool_scheme_register(env));

        assert_eval_true(env,
                         "(define shared-counter 100)\n"
                         "(define (fib n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))\n"
                         "(define pool (make-worker-pool 4 'queue-cap 64))\n"
                         "(define fibs (worker-pool-map pool fib '(0 1 2 3 4 5 6 7 8 9 10)))\n"
                         "(define empty-res (worker-pool-map pool fib '()))\n"
                         "; Mutating a top-level variable inside worker isolates must NOT mutate caller state.\n"
                         "(define iso-res (worker-pool-map pool\n"
                         "                  (lambda (x)\n"
                         "                    (set! shared-counter (+ shared-counter x))\n"
                         "                    shared-counter)\n"
                         "                  '(1 2 3 4)))\n"
                         "; Error inside a worker propagates cleanly to caller's guard.\n"
                         "(define caught-err\n"
                         "  (guard (e (#t (error-object? e)))\n"
                         "    (future-get (worker-pool-submit pool (lambda () (error \"worker-boom\"))))\n"
                         "    #f))\n"
                         "(worker-pool-shutdown! pool)\n"
                         "(and (equal? fibs '(0 1 1 2 3 5 8 13 21 34 55))\n"
                         "     (null? empty-res)\n"
                         "     (equal? iso-res '(101 102 103 104))\n"
                         "     (= shared-counter 100)\n"
                         "     caught-err)\n");
    }
}

void test_scheme_worker_pool_strand_fence_and_cancel(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_worker_pool_scheme_register(env));

        assert_eval_true(env,
                         "(define pool (make-worker-pool 3))\n"
                         "(define strand (make-worker-strand pool))\n"
                         "(define fence (make-worker-fence pool))\n"
                         "(define sf1 (worker-pool-submit-on-strand pool strand fence (lambda (x) (+ x 1)) 10))\n"
                         "(define sf2 (worker-pool-submit-on-strand pool strand fence (lambda (x) (* x 2)) 10))\n"
                         "(define sf3 (worker-pool-submit-on-strand pool strand fence (lambda (x) (- x 3)) 10))\n"
                         "(worker-pool-wait fence)\n"
                         "(define strand-ok (and (future-ready? sf1)\n"
                         "                       (future-ready? sf2)\n"
                         "                       (future-ready? sf3)\n"
                         "                       (= (future-get sf1) 11)\n"
                         "                       (= (future-get sf2) 20)\n"
                         "                       (= (future-get sf3) 7)))\n"
                         "(worker-pool-shutdown! pool)\n"
                         "; Test future-cancel! on a single-worker pool queued behind a busy task.\n"
                         "(define pool1 (make-worker-pool 1))\n"
                         "(define (spin n) (if (<= n 0) 'done (spin (- n 1))))\n"
                         "(define busy (worker-pool-submit pool1 spin 25000))\n"
                         "(define victim (worker-pool-submit pool1 (lambda () 'should-cancel)))\n"
                         "(define cancelled (future-cancel! victim))\n"
                         "(define busy-res (future-get busy))\n"
                         "(define victim-res (future-get victim))\n"
                         "(worker-pool-shutdown! pool1 'cancel? #t)\n"
                         "(and strand-ok\n"
                         "     (eq? busy-res 'done)\n"
                         "     (or (and cancelled (eq? victim-res #f))\n"
                         "         (and (not cancelled) (eq? victim-res 'should-cancel))))\n");
    }
}

void test_scheme_worker_pool_ipc_backends(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_worker_pool_scheme_register(env));

        assert_eval_true(env,
                         "(define (sq x) (* x x))\n"
                         "(define mq-pool (make-worker-pool 2 'backend 'mq))\n"
                         "(define mq-res (worker-pool-map mq-pool sq '(2 3 4 5 6)))\n"
                         "(define mq-st (worker-pool-stats mq-pool))\n"
                         "(worker-pool-shutdown! mq-pool)\n"
                         "(define shm-pool (make-worker-pool 2 'backend 'shm))\n"
                         "(define shm-f (worker-pool-submit shm-pool (lambda (a b) (vector (+ a b) (* a b))) 6 7))\n"
                         "(define shm-v (future-get shm-f))\n"
                         "(define shm-map (worker-pool-map shm-pool sq '(1 2 3 4)))\n"
                         "(define shm-st (worker-pool-stats shm-pool))\n"
                         "(worker-pool-shutdown! shm-pool)\n"
                         "(and (equal? mq-res '(4 9 16 25 36))\n"
                         "     (eq? (cdr (assq 'backend mq-st)) 'mq)\n"
                         "     (equal? shm-v '#(13 42))\n"
                         "     (equal? shm-map '(1 4 9 16))\n"
                         "     (eq? (cdr (assq 'backend shm-st)) 'shm))\n");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("worker_pool_scheme", argc, argv);
    SUMMA_TEST_RUN(test_scheme_worker_pool_submit_thunk_and_closures);
    SUMMA_TEST_RUN(test_scheme_worker_pool_map_and_isolation);
    SUMMA_TEST_RUN(test_scheme_worker_pool_strand_fence_and_cancel);
    SUMMA_TEST_RUN(test_scheme_worker_pool_ipc_backends);
    return summa_test_end();
}
