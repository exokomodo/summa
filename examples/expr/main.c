#define SUMMA_EXPR_IMPLEMENTATION
#include <summa/expr/expr.h>

#include <stdio.h>

static SummaExprStatus deg2rad_fn(const double* args, size_t argc, [[maybe_unused]] void* userdata, double* out) {
    if (argc != 1u) {
        return SUMMA_EXPR_ERR_ARITY;
    }
    *out = args[0] * (3.14159265358979323846 / 180.0);
    return SUMMA_EXPR_OK;
}

int main(void) {
    SummaExprProgram prog;
    SummaExprError   err = {0};
    const char*      src = "clamp(sqrt(x^2 + y^2) * scale, 0, 100)";
    if (summa_expr_compile_cstr(src, &prog, &err) != SUMMA_EXPR_OK) {
        fprintf(stderr, "compile error at %zu: %s\n", err.offset, err.message);
        return 1;
    }

    printf("formula: %s\nvars:", src);
    for (size_t i = 0u; i < summa_expr_program_var_count(&prog); ++i) {
        printf(" %s", summa_expr_program_var_name(&prog, i));
    }
    printf("\n");

    SummaExprEnv env;
    summa_expr_env_init(&env);
    summa_expr_env_set_var(&env, "scale", 10.0);
    summa_expr_env_set_fn(&env, "deg2rad", deg2rad_fn, 1u, 1u, nullptr);

    static const double PTS[3][2] = {{3.0, 4.0}, {1.0, 1.0}, {12.0, 9.0}};
    for (size_t i = 0u; i < 3u; ++i) {
        summa_expr_env_set_var(&env, "x", PTS[i][0]);
        summa_expr_env_set_var(&env, "y", PTS[i][1]);
        double val = 0.0;
        if (summa_expr_eval(&prog, &env, &val, &err) == SUMMA_EXPR_OK) {
            printf("  (%.1f, %.1f) -> %.2f\n", PTS[i][0], PTS[i][1], val);
        }
    }

    double s = 0.0;
    if (summa_expr_eval_cstr("sin(deg2rad(30))", &env, &s, &err) == SUMMA_EXPR_OK) {
        printf("sin(deg2rad(30)) = %.6f\n", s);
    }

    summa_expr_env_free(&env);
    summa_expr_program_free(&prog);
    return 0;
}
