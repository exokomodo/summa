#define SUMMA_EXPR_IMPLEMENTATION
#include <summa/expr/expr.h>
#include <summa/expr/expr.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

typedef SummaExprProgram ScopedProg;
static void              destroy_scoped_prog(ScopedProg p) {
    summa_expr_program_free(&p);
}
#define SCOPED_PROG(var) SUMMA_TEST_SCOPED_VALUE(ScopedProg, var, (ScopedProg){0}, destroy_scoped_prog)

typedef SummaExprEnv ScopedEnv;
static void          destroy_scoped_env(ScopedEnv e) {
    summa_expr_env_free(&e);
}
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(ScopedEnv, var, (ScopedEnv){0}, destroy_scoped_env)

static double abs_diff(double a, double b) {
    return a < b ? b - a : a - b;
}

static void assert_eval_near(const char* src, const SummaExprEnv* env, double expected, double tol) {
    double          val = 0.0;
    SummaExprError  err = {0};
    SummaExprStatus st  = summa_expr_eval_cstr(src, env, &val, &err);
    SUMMA_TEST_ASSERT(st == SUMMA_EXPR_OK);
    SUMMA_TEST_ASSERT(abs_diff(expected, val) <= tol);
}

static SummaExprStatus custom_sum3(const double* args, size_t argc, void* userdata, double* out) {
    double bias = userdata ? *(const double*)userdata : 0.0;
    if (argc != 3u) {
        return SUMMA_EXPR_ERR_ARITY;
    }
    *out = args[0] + args[1] + args[2] + bias;
    return SUMMA_EXPR_OK;
}

void test_expr_arithmetic_and_precedence(void) {
    assert_eval_near("1 + 2 * 3 - 4 / 2", nullptr, 5.0, 1e-12);
    assert_eval_near("(1 + 2) * (3 - 1)", nullptr, 6.0, 1e-12);
    assert_eval_near("10 % 3", nullptr, 1.0, 1e-12);
    assert_eval_near("+7 + -3", nullptr, 4.0, 1e-12);
    assert_eval_near("!0 + !5", nullptr, 1.0, 1e-12);
    assert_eval_near("0xFF", nullptr, 255.0, 1e-12);
    assert_eval_near("1.5e-2 + .5", nullptr, 0.515, 1e-12);

    /* Right-associative power & unary precedence */
    assert_eval_near("2^3^2", nullptr, 512.0, 1e-12);
    assert_eval_near("2**3**2", nullptr, 512.0, 1e-12);
    assert_eval_near("-2^2", nullptr, -4.0, 1e-12);
    assert_eval_near("(-2)^2", nullptr, 4.0, 1e-12);
    assert_eval_near("2^-3", nullptr, 0.125, 1e-12);

    /* Built-in constants and booleans */
    assert_eval_near("true + false", nullptr, 1.0, 1e-12);
    assert_eval_near("tau - 2 * pi", nullptr, 0.0, 1e-12);
    assert_eval_near("ln(e)", nullptr, 1.0, 1e-12);
}

void test_expr_comparisons_and_short_circuit(void) {
    assert_eval_near("3 == 3", nullptr, 1.0, 1e-12);
    assert_eval_near("3 != 4", nullptr, 1.0, 1e-12);
    assert_eval_near("2 < 3 && 3 <= 3 && 5 > 4 && 4 >= 4", nullptr, 1.0, 1e-12);
    assert_eval_near("false && (1 / 0 == 0)", nullptr, 0.0, 1e-12);
    assert_eval_near("true || (1 / 0 == 0)", nullptr, 1.0, 1e-12);
    assert_eval_near("false ? (1 / 0) : 42", nullptr, 42.0, 1e-12);
    assert_eval_near("true ? 10 : (1 / 0)", nullptr, 10.0, 1e-12);
    assert_eval_near("0 ? 1 : 0 ? 2 : 3", nullptr, 3.0, 1e-12);
    assert_eval_near("0 ? 1 : 1 ? 2 : 3", nullptr, 2.0, 1e-12);

    SCOPED_ENV(env) {
        summa_expr_env_init(&env);
        SUMMA_TEST_ASSERT(summa_expr_env_set_var(&env, "x", 0.0) == SUMMA_EXPR_OK);
        assert_eval_near("if(x != 0, 10 / x, -1)", &env, -1.0, 1e-12);
        SUMMA_TEST_ASSERT(summa_expr_env_set_var(&env, "x", 2.0) == SUMMA_EXPR_OK);
        assert_eval_near("if(x != 0, 10 / x, -1)", &env, 5.0, 1e-12);
    }
}

void test_expr_builtin_math(void) {
    assert_eval_near("abs(-7.5)", nullptr, 7.5, 1e-12);
    assert_eval_near("sign(-9)", nullptr, -1.0, 1e-12);
    assert_eval_near("sign(0)", nullptr, 0.0, 1e-12);
    assert_eval_near("sign(42)", nullptr, 1.0, 1e-12);
    assert_eval_near("floor(2.9) + floor(-2.1)", nullptr, -1.0, 1e-12);
    assert_eval_near("ceil(2.1) + ceil(-2.9)", nullptr, 1.0, 1e-12);
    assert_eval_near("round(2.5) + round(-2.5)", nullptr, 0.0, 1e-12);
    assert_eval_near("trunc(2.9) + trunc(-2.9)", nullptr, 0.0, 1e-12);
    assert_eval_near("min(5, 2, 9, -1)", nullptr, -1.0, 1e-12);
    assert_eval_near("max(5, 2, 9, -1)", nullptr, 9.0, 1e-12);
    assert_eval_near("clamp(15, 0, 10) + clamp(-3, 0, 10) + clamp(4, 0, 10)", nullptr, 14.0, 1e-12);
    assert_eval_near("lerp(10, 20, 0.25)", nullptr, 12.5, 1e-12);
    assert_eval_near("sqrt(9)", nullptr, 3.0, 1e-12);
    assert_eval_near("cbrt(-27)", nullptr, -3.0, 1e-12);
    assert_eval_near("pow(-2, 3)", nullptr, -8.0, 1e-12);
    assert_eval_near("hypot(3, 4)", nullptr, 5.0, 1e-12);

    assert_eval_near("exp(ln(3.5))", nullptr, 3.5, 1e-12);
    assert_eval_near("ln(exp(2.25))", nullptr, 2.25, 1e-12);
    assert_eval_near("log(e^4)", nullptr, 4.0, 1e-12);
    assert_eval_near("log2(1024)", nullptr, 10.0, 1e-12);
    assert_eval_near("log10(1000)", nullptr, 3.0, 1e-12);
    assert_eval_near("sin(1.23)^2 + cos(1.23)^2", nullptr, 1.0, 1e-12);
    assert_eval_near("sin(pi / 2)", nullptr, 1.0, 1e-12);
    assert_eval_near("cos(pi)", nullptr, -1.0, 1e-12);
    assert_eval_near("tan(atan(1.75))", nullptr, 1.75, 1e-12);
    assert_eval_near("atan2(-1, -1) + 3 * pi / 4", nullptr, 0.0, 1e-12);
}

void test_expr_vars_reuse_and_custom_fns(void) {
    SCOPED_PROG(prog)
    SCOPED_ENV(env) {
        summa_expr_program_init(&prog);
        summa_expr_env_init(&env);

        SummaExprError err = {0};
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("a * b + a + sum3(a, b, 1)", &prog, &err) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(summa_expr_program_var_count(&prog) == 2u);
        SUMMA_TEST_ASSERT_EQ_STR("a", summa_expr_program_var_name(&prog, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("b", summa_expr_program_var_name(&prog, 1u));
        SUMMA_TEST_ASSERT(summa_expr_program_var_name(&prog, 2u) == nullptr);

        double bias = 10.0;
        SUMMA_TEST_ASSERT(summa_expr_env_set_var(&env, "a", 2.0) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(summa_expr_env_set_var(&env, "b", 3.0) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(summa_expr_env_set_fn(&env, "sum3", custom_sum3, 3u, 3u, &bias) == SUMMA_EXPR_OK);

        double val = 0.0;
        SUMMA_TEST_ASSERT(summa_expr_eval(&prog, &env, &val, &err) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(abs_diff(24.0, val) <= 1e-12);

        SUMMA_TEST_ASSERT(summa_expr_env_set_var(&env, "a", 5.0) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(summa_expr_eval(&prog, &env, &val, &err) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(abs_diff(39.0, val) <= 1e-12);

        SUMMA_TEST_ASSERT(summa_expr_env_unset_var(&env, "b"));
        SUMMA_TEST_ASSERT(summa_expr_eval(&prog, &env, &val, &err) == SUMMA_EXPR_ERR_UNKNOWN_IDENT);
    }
}

void test_expr_errors_and_limits(void) {
    SummaExprError err = {0};
    double         val = 0.0;

    SCOPED_PROG(p) {
        summa_expr_program_init(&p);
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("", &p, &err) == SUMMA_EXPR_ERR_UNEXPECTED_EOF);
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("1 + * 2", &p, &err) == SUMMA_EXPR_ERR_SYNTAX);
        SUMMA_TEST_ASSERT(err.offset == 4u);
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("1 2", &p, &err) == SUMMA_EXPR_ERR_SYNTAX);
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("min()", &p, &err) == SUMMA_EXPR_ERR_ARITY);
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("if(1, 2)", &p, &err) == SUMMA_EXPR_ERR_ARITY);
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("0x", &p, &err) == SUMMA_EXPR_ERR_SYNTAX);

        /* Depth limit */
        char deep[220];
        memset(deep, '(', 100u);
        deep[100] = '1';
        memset(deep + 101u, ')', 100u);
        deep[201] = '\0';
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr(deep, &p, &err) == SUMMA_EXPR_ERR_DEPTH_LIMIT);

        /* Step limit */
        SUMMA_TEST_ASSERT(summa_expr_compile_cstr("1 + 2 + 3 + 4", &p, &err) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(summa_expr_eval_with_limit(&p, nullptr, 2u, &val, &err) == SUMMA_EXPR_ERR_STEP_LIMIT);
    }

    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("1 / 0", nullptr, &val, &err) == SUMMA_EXPR_ERR_DIV_BY_ZERO);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("1 % 0", nullptr, &val, &err) == SUMMA_EXPR_ERR_DIV_BY_ZERO);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("sqrt(-1)", nullptr, &val, &err) == SUMMA_EXPR_ERR_DOMAIN);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("ln(0)", nullptr, &val, &err) == SUMMA_EXPR_ERR_DOMAIN);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("(-2)^0.5", nullptr, &val, &err) == SUMMA_EXPR_ERR_DOMAIN);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("exp(1000)", nullptr, &val, &err) == SUMMA_EXPR_ERR_OVERFLOW);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("missing_fn(1)", nullptr, &val, &err) == SUMMA_EXPR_ERR_UNKNOWN_IDENT);
    SUMMA_TEST_ASSERT(summa_expr_eval_cstr("missing_var", nullptr, &val, &err) == SUMMA_EXPR_ERR_UNKNOWN_IDENT);

    SCOPED_ENV(env) {
        summa_expr_env_init(&env);
        double bias = 0.0;
        SUMMA_TEST_ASSERT(summa_expr_env_set_fn(&env, "sum3", custom_sum3, 3u, 3u, &bias) == SUMMA_EXPR_OK);
        SUMMA_TEST_ASSERT(summa_expr_eval_cstr("sum3(1, 2)", &env, &val, &err) == SUMMA_EXPR_ERR_ARITY);
    }

    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_expr_status_str(SUMMA_EXPR_OK));
    SUMMA_TEST_ASSERT(strlen(summa_expr_status_str(SUMMA_EXPR_ERR_DOMAIN)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_expr_status_str((SummaExprStatus)99)) > 0u);
}

int main(int argc, char** argv) {
    summa_test_begin("expr", argc, argv);
    SUMMA_TEST_RUN(test_expr_arithmetic_and_precedence);
    SUMMA_TEST_RUN(test_expr_comparisons_and_short_circuit);
    SUMMA_TEST_RUN(test_expr_builtin_math);
    SUMMA_TEST_RUN(test_expr_vars_reuse_and_custom_fns);
    SUMMA_TEST_RUN(test_expr_errors_and_limits);
    return summa_test_end();
}
