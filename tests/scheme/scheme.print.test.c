#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#include <inttypes.h>
#include <stdint.h>
#include <stdlib.h>

#define SCOPED_LIST(var, init) SUMMA_TEST_SCOPED_VALUE(SummaList, var, init, summa_scheme_list_release)
#define SCOPED_VALUE(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, init, free_scheme_value)

/* A procedure's body is the one list inside a value that is not counted, so it
 * is built and released the plain way -- and shallowly, because the values in
 * this one are borrowed from scopes of their own. */
#define SCOPED_BODY(var, init) SUMMA_TEST_SCOPED_VALUE(SummaList, var, init, summa_list_free)

/* A symbol names an interned record the table owns, so the list is all there is
 * to release -- where this used to need a destructor that drained a string out
 * of every element first. */
#define SCOPED_SYMBOL_LIST(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSchemeSymbolList, var, init, summa_symbol_list_free)

/* One destructor for every value type now. A string value used to need its own,
 * reaching a level in to free the SummaString the make macro built; the string
 * is a counted payload and summa_scheme_value_free releases it like any other.
 * A *symbol* value stays a no-op through the same call: its name is interned. */
static void free_scheme_value(SummaSchemeValue value) {
    summa_scheme_value_free(&value);
}

#define SCOPED_SCHEME_STRING(var, cstr) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_string(cstr), free_scheme_value)

#define SCOPED_SCHEME_SYMBOL(var, cstr) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_symbol(cstr), free_scheme_value)

void test_scheme_print_boolean() {
    SUMMA_TEST_SCOPED_FILE(f) {
        SummaSchemeValue value = summa_make_scheme_boolean(true);
        SummaSchemeError error = summa_scheme_print(value, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, SUMMA_SCHEME_TRUE);

        value = summa_make_scheme_boolean(false);
        error = summa_scheme_print(value, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, SUMMA_SCHEME_FALSE);
    }
}

/* `write` output has to read back as source, so a character carries its `#\`
 * prefix -- the bare glyph is `display`. */
void test_scheme_print_character() {
    for (unsigned int i = 0; i < 128; i++) {
        if (i < 0x20 || i == ' ' || i == 0x7F) {
            continue;
        }
        char expected[4] = {'#', '\\', (char)i, '\0'};
        SUMMA_TEST_SCOPED_FILE(f) {
            const SummaSchemeValue value = summa_make_scheme_character(i);
            const SummaSchemeError error = summa_scheme_print(value, f.file);
            SUMMA_TEST_ASSERT(!error.had);
            SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
        }
    }
    SUMMA_TEST_SCOPED_FILE(f_ctl) {
        const SummaSchemeError error = summa_scheme_print(summa_make_scheme_character(0x01u), f_ctl.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_ctl, "#\\x1");
    }
    SUMMA_TEST_SCOPED_FILE(f_uni) {
        const SummaSchemeError error = summa_scheme_print(summa_make_scheme_character(0x03BBu), f_uni.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_uni, "#\\λ");
    }
}

void test_scheme_print_character_names_the_r7rs_named_chars() {
    const struct {
        uint32_t    character;
        const char* written;
    } cases[] = {
        {0x00u, "#\\null"},
        {0x07u, "#\\alarm"},
        {0x08u, "#\\backspace"},
        {'\t', "#\\tab"},
        {'\n', "#\\newline"},
        {'\r', "#\\return"},
        {0x1Bu, "#\\escape"},
        {' ', "#\\space"},
        {0x7Fu, "#\\delete"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        SUMMA_TEST_SCOPED_FILE(f) {
            const SummaSchemeValue value = summa_make_scheme_character(cases[i].character);
            const SummaSchemeError error = summa_scheme_print(value, f.file);
            SUMMA_TEST_ASSERT(!error.had);
            SUMMA_TEST_ASSERT_FILE_EQ_STR(f, cases[i].written);
        }
    }
}

/* `display` is the other half of the split: the character itself in the
 * stream, so displaying a newline breaks the line rather than spelling it. */
void test_scheme_display_character_is_the_glyph_itself() {
    for (unsigned int i = 0; i < 128; i++) {
        const char c = (char)i;
        SUMMA_TEST_SCOPED_FILE(f) {
            const SummaSchemeValue value = summa_make_scheme_character(c);
            const SummaSchemeError error = summa_scheme_display(value, f.file);
            SUMMA_TEST_ASSERT(!error.had);
            SUMMA_TEST_ASSERT_FILE_EQ_CHAR(f, c);
        }
    }
}

/* A character nested in a container follows the same rule as a string does --
 * the style reaches all the way down rather than stopping at the top level. */
void test_scheme_print_character_inside_a_list() {
    SummaSchemeValue values[2] = {
        summa_make_scheme_character('a'),
        summa_make_scheme_character(' '),
    };
    SUMMA_TEST_SCOPED_FILE(written)
    SUMMA_TEST_SCOPED_FILE(displayed)
    SCOPED_VALUE(value, summa_scheme_list_from_array(values, sizeof(values) / sizeof(values[0]))) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(value, written.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(written, "(#\\a #\\space)");

        SUMMA_TEST_ASSERT(!summa_scheme_display(value, displayed.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(displayed, "(a  )");
    }
}

#define NUM_RANDOM_CASES 1024
#define NUM_STR_LEN 32

void test_scheme_print_floating() {
    summa_test_random_seed();
    SUMMA_TEST_SCOPED_VALUE(
        SummaSchemeEnvironment, env, summa_scheme_environment_make_empty(), summa_scheme_environment_free) {
        const struct {
            double      value;
            const char* expected;
        } fixed[] = {
            {0.0, "0.0"},
            {-0.0, "-0.0"},
            {5.0, "5.0"},
            {3.14, "3.14"},
            {1.0 / 0.0, "+inf.0"},
            {-1.0 / 0.0, "-inf.0"},
            {0.0 / 0.0, "+nan.0"},
        };
        for (size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++) {
            SUMMA_TEST_SCOPED_FILE(f) {
                SummaSchemeError error = summa_scheme_print(summa_make_scheme_floating(fixed[i].value), f.file);
                SUMMA_TEST_ASSERT(!error.had);
                SUMMA_TEST_ASSERT_FILE_EQ_STR(f, fixed[i].expected);
            }
        }
        /* Shortest round-trip property across random doubles: reading back the
         * printed form reproduces the exact IEEE 754 bit pattern. */
        for (int i = 0; i < NUM_RANDOM_CASES; i++) {
            const double d = summa_test_random_double_between(-1e9, 1e9);
            SUMMA_TEST_SCOPED_FILE(f) {
                SummaSchemeError error = summa_scheme_print(summa_make_scheme_floating(d), f.file);
                SUMMA_TEST_ASSERT(!error.had);
                fflush(f.file);
                rewind(f.file);
                char buf[128] = {};
                SUMMA_TEST_ASSERT_NOT_NULL(fgets(buf, sizeof(buf), f.file));
                SummaSchemeValue parsed = {};
                SummaSchemeError rerr   = summa_scheme_read(env, buf, nullptr, &parsed);
                SUMMA_TEST_ASSERT(!rerr.had);
                SUMMA_TEST_ASSERT_EQ(SummaSchemeFloatingType, parsed.type);
                SUMMA_TEST_ASSERT(parsed.value.floating.value == d);
                summa_scheme_value_free(&parsed);
            }
        }
    }
}

void test_scheme_print_integer() {
    summa_test_random_seed();
    char str[NUM_STR_LEN] = "\0";
    for (int i = 0; i < NUM_RANDOM_CASES; i++) {
        SUMMA_TEST_SCOPED_FILE(f) {
            SummaSchemeValue value =
                summa_make_scheme_integer(summa_test_random_integer_between(INT64_MIN, INT64_MAX));
            snprintf(str, sizeof(str), "%" PRId64, value.value.integer.value);
            SummaSchemeError error = summa_scheme_print(value, f.file);
            SUMMA_TEST_ASSERT(!error.had);
            SUMMA_TEST_ASSERT_FILE_EQ_STR(f, str);
        }
    }
}

void test_scheme_print_list() {
    /* The nested list belongs to the outer one from the moment it is handed
     * over, so it gets no scope of its own -- one owner per payload. */
    SummaSchemeValue values[5] = {
        summa_make_scheme_boolean(true),
        summa_make_scheme_integer(420),
        summa_make_scheme_floating(3.14),
        summa_make_scheme_null(),
        summa_make_scheme_boolean(false),
    };
    SUMMA_TEST_SCOPED_FILE(f)
    SCOPED_VALUE(value, summa_scheme_list_from_array(values, sizeof(values) / sizeof(values[0]))) {
        SummaSchemeError error = summa_scheme_print(value, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, "(#t 420 3.14 () #f)");
    }
}

void test_scheme_print_dotted_and_cyclic_pairs() {
    SUMMA_TEST_SCOPED_FILE(f_dot)
    SCOPED_VALUE(dotted, summa_scheme_pair_make(summa_make_scheme_integer(1), summa_make_scheme_integer(2))) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(dotted, f_dot.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_dot, "(1 . 2)");
    }

    SUMMA_TEST_SCOPED_FILE(f_cyc)
    SCOPED_VALUE(cyclic, summa_scheme_pair_make(summa_make_scheme_symbol("a"), summa_make_scheme_null())) {
        cyclic.value.pair->cdr = summa_make_scheme_pair(summa_scheme_pair_retain(cyclic.value.pair));
        SUMMA_TEST_ASSERT(!summa_scheme_print(cyclic, f_cyc.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_cyc, "#0=(a . #0#)");
        cyclic.value.pair->cdr = summa_make_scheme_null();
        summa_scheme_pair_release(cyclic.value.pair);
    }
}

static SummaSchemeError print_test_native_noop([[maybe_unused]] SummaSchemeEnvironment env,
                                               [[maybe_unused]] const SummaList        args,
                                               [[maybe_unused]] void*                  userdata,
                                               SummaSchemeValue*                       out) {
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

void test_scheme_print_procedure() {
    SummaSchemeSymbolList def_bindings       = summa_symbol_list_make_empty();
    SummaList             def_body           = summa_list_make_empty();
    SummaSchemeSymbolList body_proc_bindings = summa_symbol_list_make_empty();

    summa_symbol_list_push(def_bindings, &(SummaSchemeMarkedSymbol){.value = summa_scheme_symbol_intern("x")});
    summa_symbol_list_push(def_bindings, &(SummaSchemeMarkedSymbol){.value = summa_scheme_symbol_intern("y")});

    summa_symbol_list_push(body_proc_bindings, &(SummaSchemeMarkedSymbol){.value = summa_scheme_symbol_intern("x")});
    summa_symbol_list_push(body_proc_bindings, &(SummaSchemeMarkedSymbol){.value = summa_scheme_symbol_intern("y")});
    SummaSchemeValue inner = summa_make_scheme_procedure(summa_scheme_symbol_intern("+"), body_proc_bindings, nullptr);
    summa_list_push(def_body, &inner);

    /* `summa_make_scheme_procedure` takes ownership of `def_bindings` and
     * `def_body` (including `inner`), so scoping `def` frees the tree. */
    SCOPED_VALUE(def, summa_make_scheme_procedure(summa_scheme_symbol_intern("add2"), def_bindings, def_body))
    SUMMA_TEST_SCOPED_FILE(f) {
        SummaSchemeError error = summa_scheme_print(def, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, "#<procedure add2 (x y)>");
    }

    SUMMA_TEST_SCOPED_VALUE(
        SummaSchemeEnvironment, env, summa_scheme_environment_make_global(), summa_scheme_environment_free) {
        const struct {
            const char* expr;
            const char* expected;
        } proc_cases[] = {
            {"(lambda (x y) (+ x y))", "#<procedure lambda (x y)>"},
            {"(lambda (x . rest) rest)", "#<procedure lambda (x . rest)>"},
            {"(lambda args args)", "#<procedure lambda (args)>"},
            {"+", "#<procedure + ()>"},
        };
        for (size_t i = 0; i < sizeof(proc_cases) / sizeof(proc_cases[0]); i++) {
            SummaSchemeValue evaluated = {};
            SUMMA_TEST_ASSERT(!summa_scheme_eval_cstr(env, proc_cases[i].expr, &evaluated).had);
            SCOPED_VALUE(val, evaluated)
            SUMMA_TEST_SCOPED_FILE(pf) {
                SUMMA_TEST_ASSERT(!summa_scheme_print(val, pf.file).had);
                SUMMA_TEST_ASSERT_FILE_EQ_STR(pf, proc_cases[i].expected);
            }
        }
    }

    SCOPED_VALUE(
        nat, summa_make_scheme_native(summa_scheme_symbol_intern("custom-native"), print_test_native_noop, nullptr))
    SUMMA_TEST_SCOPED_FILE(nf) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(nat, nf.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(nf, "#<procedure custom-native (native)>");
    }
}

#define HELLO "hello"
#define WORLD "world"
#define HELLO_WORLD HELLO " " WORLD

void test_scheme_print_string() {
    SUMMA_TEST_SCOPED_FILE(f)
    SCOPED_SCHEME_STRING(value, HELLO_WORLD) {
        SummaSchemeError error = summa_scheme_print(value, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, "\"" HELLO_WORLD "\"");
    }
}

void test_scheme_print_symbol() {
    SUMMA_TEST_SCOPED_FILE(f)
    SCOPED_SCHEME_SYMBOL(value, HELLO) {
        SummaSchemeError error = summa_scheme_print(value, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, HELLO);
    }
}

void test_scheme_print_vector() {
    SummaSchemeValue values[2] = {
        summa_make_scheme_integer(69),
        summa_make_scheme_integer(420),
    };
    SUMMA_TEST_SCOPED_FILE(f)
    SCOPED_LIST(vector, summa_scheme_list_make(values, sizeof(values) / sizeof(values[0]))) {
        SummaSchemeValue value = summa_make_scheme_vector(vector);
        SummaSchemeError error = summa_scheme_print(value, f.file);
        SUMMA_TEST_ASSERT(!error.had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f, "#(69 420)");
    }
}

void test_scheme_print_r7rs_bytevectors_rationals_complex_pipes() {
    const uint8_t bytes[3] = {1, 2, 255};
    SUMMA_TEST_SCOPED_FILE(f_bv)
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeBytevectorData,
                            bv,
                            summa_scheme_bytevector_make_from_bytes(bytes, 3),
                            summa_scheme_bytevector_release) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(summa_make_scheme_bytevector(bv), f_bv.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_bv, "#u8(1 2 255)");
    }

    SUMMA_TEST_SCOPED_FILE(f_rat)
    SCOPED_VALUE(rat, summa_scheme_make_rational_i64(-3, 4)) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(rat, f_rat.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_rat, "-3/4");
    }

    SUMMA_TEST_SCOPED_FILE(f_cx)
    SCOPED_VALUE(cx, summa_scheme_make_complex_i64(1, 2, -3, 4)) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(cx, f_cx.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_cx, "1/2-3/4i");
    }

    SUMMA_TEST_SCOPED_FILE(f_sym) {
        SUMMA_TEST_ASSERT(!summa_scheme_print(summa_make_scheme_symbol("a b"), f_sym.file).had);
        SUMMA_TEST_ASSERT_FILE_EQ_STR(f_sym, "|a b|");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.print", argc, argv);

    SUMMA_TEST_RUN(test_scheme_print_boolean);
    SUMMA_TEST_RUN(test_scheme_print_character);
    SUMMA_TEST_RUN(test_scheme_print_character_names_the_r7rs_named_chars);
    SUMMA_TEST_RUN(test_scheme_display_character_is_the_glyph_itself);
    SUMMA_TEST_RUN(test_scheme_print_character_inside_a_list);
    SUMMA_TEST_RUN(test_scheme_print_floating);
    SUMMA_TEST_RUN(test_scheme_print_integer);
    SUMMA_TEST_RUN(test_scheme_print_list);
    SUMMA_TEST_RUN(test_scheme_print_dotted_and_cyclic_pairs);
    SUMMA_TEST_RUN(test_scheme_print_procedure);
    SUMMA_TEST_RUN(test_scheme_print_string);
    SUMMA_TEST_RUN(test_scheme_print_symbol);
    SUMMA_TEST_RUN(test_scheme_print_vector);
    SUMMA_TEST_RUN(test_scheme_print_r7rs_bytevectors_rationals_complex_pipes);

    return summa_test_end();
}
