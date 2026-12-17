#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#include <stdio.h>

int main(void) {
    const bool jit_supported = summa_scheme_jit_is_supported();
    printf("Tier 5 JIT supported=%s default_enabled=%s\n",
           jit_supported ? "true" : "false",
           summa_scheme_jit_is_enabled() ? "true" : "false");
    if (jit_supported) {
        summa_scheme_jit_set_enabled(true);
    }

    const SummaSchemeEnvironment env     = summa_scheme_environment_make_global();
    const char*                  program = "(define (fib n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))"
                                           "(list 'fib-12 (fib 12))";

    SummaSchemeValue       result = {};
    const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
    if (err.had) {
        fprintf(stderr, "Scheme error: %s\n", err.message);
        summa_scheme_value_free(&result);
        summa_scheme_environment_free(env);
        return 1;
    }

    printf("Result: ");
    summa_scheme_print(result, stdout);
    printf("\n");

    summa_scheme_value_free(&result);
    summa_scheme_environment_free(env);
    summa_scheme_jit_set_enabled(false);
    return 0;
}
