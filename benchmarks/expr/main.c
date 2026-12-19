#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_EXPR_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/expr/expr.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 10000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    static const char ARITH[]  = "((x * 2.5 + y * 1.25) - (x - y) / 3.0) * (1.0 + z)";
    static const char TRIG[]   = "sin(x) * cos(y) + exp(-0.1 * z) * sqrt(x^2 + y^2)";
    static const char BRANCH[] = "if(x > y && z != 0, clamp(x / z, 0, 100), lerp(x, y, 0.25))";

    SummaExprEnv env;
    summa_expr_env_init(&env);
    summa_expr_env_set_var(&env, "x", 3.5);
    summa_expr_env_set_var(&env, "y", 2.2);
    summa_expr_env_set_var(&env, "z", 1.7);

    volatile double sink = 0.0;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaExprProgram p;
        if (summa_expr_compile_cstr(ARITH, &p, nullptr) == SUMMA_EXPR_OK) {
            sink += (double)p.op_count;
            summa_expr_program_free(&p);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "expr-compile", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaExprProgram pa, pt, pb;
    (void)summa_expr_compile_cstr(ARITH, &pa, nullptr);
    (void)summa_expr_compile_cstr(TRIG, &pt, nullptr);
    (void)summa_expr_compile_cstr(BRANCH, &pb, nullptr);

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        double v = 0.0;
        if (summa_expr_eval(&pa, &env, &v, nullptr) == SUMMA_EXPR_OK) {
            sink += v;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "expr-eval-arith", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        double v = 0.0;
        if (summa_expr_eval(&pt, &env, &v, nullptr) == SUMMA_EXPR_OK) {
            sink += v;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "expr-eval-trig", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        double v = 0.0;
        if (summa_expr_eval(&pb, &env, &v, nullptr) == SUMMA_EXPR_OK) {
            sink += v;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "expr-eval-branch", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_expr_program_free(&pa);
    summa_expr_program_free(&pt);
    summa_expr_program_free(&pb);
    summa_expr_env_free(&env);
    (void)sink;
    return 0;
}
