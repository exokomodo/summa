#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#include <stdint.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

static void free_scheme_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}

#define SCOPED_VAL(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, init, free_scheme_val)

typedef struct {
    int64_t calls;
    int64_t accumulator;
} NativeHostState;

static SummaSchemeError host_add_to_acc(const SummaSchemeEnvironment env,
                                        const SummaList              args,
                                        void* const                  userdata,
                                        SummaSchemeValue* const      out) {
    (void)env;
    NativeHostState* st = (NativeHostState*)userdata;
    if (args->length != 1 || args->value[0].type != SummaSchemeIntegerType) {
        return summa_make_error("host-add expects 1 integer");
    }
    st->calls++;
    st->accumulator += args->value[0].value.integer.value;
    *out = summa_make_scheme_integer(st->accumulator);
    return summa_success();
}

static SummaSchemeError
host_fail(const SummaSchemeEnvironment env, const SummaList args, void* const userdata, SummaSchemeValue* const out) {
    (void)env;
    (void)args;
    (void)userdata;
    (void)out;
    return summa_make_error("intentional host error");
}

void test_native_registration_and_eval(void) {
    SCOPED_GLOBAL_ENV(env) {
        NativeHostState  state = {.calls = 0, .accumulator = 10};
        SummaSchemeError err   = summa_scheme_environment_define_native(env, "host-add", host_add_to_acc, &state);
        SUMMA_TEST_ASSERT(!err.had);

        SummaSchemeValue out = {};
        err                  = summa_scheme_eval_cstr(env,
                                                      "; test comments and multiple top-level forms\n"
                                                      "(define (step x) (host-add (* x 2)))\n"
                                                      "(list (procedure? host-add) (step 5) (step 3))\n",
                                                      &out);
        SUMMA_TEST_ASSERT(!err.had);
        SCOPED_VAL(res, out) {
            size_t len = 0;
            SUMMA_TEST_ASSERT_EQ(SummaSchemePairType, res.type);
            SUMMA_TEST_ASSERT(summa_scheme_is_proper_list(&res, &len));
            SUMMA_TEST_ASSERT_EQ(3u, len);
            SUMMA_TEST_ASSERT(res.value.pair->car.value.boolean.value);
            SUMMA_TEST_ASSERT_EQ(20, res.value.pair->cdr.value.pair->car.value.integer.value);
            SUMMA_TEST_ASSERT_EQ(26, res.value.pair->cdr.value.pair->cdr.value.pair->car.value.integer.value);
        }
        SUMMA_TEST_ASSERT_EQ(2, state.calls);
        SUMMA_TEST_ASSERT_EQ(26, state.accumulator);
    }
}

void test_native_closure_and_host_call_procedure(void) {
    SCOPED_GLOBAL_ENV(env) {
        NativeHostState  state = {.calls = 0, .accumulator = 0};
        SummaSchemeError err   = summa_scheme_environment_define_native(env, "host-add", host_add_to_acc, &state);
        SUMMA_TEST_ASSERT(!err.had);

        SummaSchemeValue out = {};
        err                  = summa_scheme_eval_cstr(env,
                                                      "(define (make-adder k)\n"
                                                      "  (lambda (x) (host-add (+ x k))))\n"
                                                      "(define fn (make-adder 100))\n"
                                                      "fn\n",
                                                      &out);
        SUMMA_TEST_ASSERT(!err.had);
        SCOPED_VAL(fn_val, out) {
            SUMMA_TEST_ASSERT_EQ(SummaSchemeProcedureType, fn_val.type);

            SummaList_t args = {};
            summa_list_init_with_capacity(&args, 1);
            SummaSchemeValue arg0 = summa_make_scheme_integer(7);
            summa_list_push(&args, &arg0);

            SummaSchemeValue call_out = {};
            err                       = summa_scheme_call_procedure(env, fn_val.value.procedure, &args, &call_out);
            summa_list_dispose(&args);
            SUMMA_TEST_ASSERT(!err.had);
            SCOPED_VAL(r, call_out) {
                SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, r.type);
                SUMMA_TEST_ASSERT_EQ(107, r.value.integer.value);
            }
        }
    }
}

void test_native_print_equals_and_errors(void) {
    SCOPED_GLOBAL_ENV(env) {
        NativeHostState state = {};
        SUMMA_TEST_ASSERT(!summa_scheme_environment_define_native(env, "host-add", host_add_to_acc, &state).had);
        SUMMA_TEST_ASSERT(!summa_scheme_environment_define_native(env, "host-fail", host_fail, nullptr).had);

        SummaSchemeBinding b_add  = {};
        SummaSchemeBinding b_fail = {};
        SUMMA_TEST_ASSERT(!summa_scheme_environment_get_name(env, summa_scheme_symbol_intern("host-add"), &b_add).had);
        SUMMA_TEST_ASSERT(
            !summa_scheme_environment_get_name(env, summa_scheme_symbol_intern("host-fail"), &b_fail).had);

        SUMMA_TEST_ASSERT(summa_scheme_value_equals(&b_add.value, &b_add.value));
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&b_add.value, &b_fail.value));

        SUMMA_TEST_SCOPED_FILE(tf) {
            SUMMA_TEST_ASSERT(!summa_scheme_print(b_add.value, tf.file).had);
            SUMMA_TEST_ASSERT_FILE_EQ_STR(tf, "#<procedure host-add (native)>");
        }

        SummaSchemeValue bad_out = {};
        SummaSchemeError err     = summa_scheme_eval_cstr(env, "(host-fail 1 2)", &bad_out);
        SUMMA_TEST_ASSERT(err.had);
        SUMMA_TEST_ASSERT_EQ_STR("intentional host error", err.message);
        summa_scheme_value_free(&bad_out);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.native", argc, argv);
    SUMMA_TEST_RUN(test_native_registration_and_eval);
    SUMMA_TEST_RUN(test_native_closure_and_host_call_procedure);
    SUMMA_TEST_RUN(test_native_print_equals_and_errors);
    return summa_test_end();
}
