
#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#include <inttypes.h>
#include <stdint.h>
#include <stdlib.h>

#define HELLO "hello"
#define WORLD "world"
#define HELLO_WORLD HELLO " " WORLD

#define SCOPED_LIST(var, init) SUMMA_TEST_SCOPED_VALUE(SummaList, var, init, summa_scheme_list_release)
#define SCOPED_VALUE(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, init, free_scheme_value)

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

void test_scheme_equals_boolean() {
    SummaSchemeValue* left;
    SummaSchemeValue* right;

    left  = &summa_make_scheme_boolean(true);
    right = &summa_make_scheme_boolean(true);
    SUMMA_TEST_ASSERT(summa_scheme_value_equals(left, right));

    left  = &summa_make_scheme_boolean(false);
    right = &summa_make_scheme_boolean(false);
    SUMMA_TEST_ASSERT(summa_scheme_value_equals(left, right));

    left  = &summa_make_scheme_boolean(true);
    right = &summa_make_scheme_boolean(false);
    SUMMA_TEST_ASSERT(!summa_scheme_value_equals(left, right));

    left  = &summa_make_scheme_boolean(false);
    right = &summa_make_scheme_boolean(true);
    SUMMA_TEST_ASSERT(!summa_scheme_value_equals(left, right));
}

void test_scheme_equals_character() {
    SummaSchemeValue* left;
    SummaSchemeValue* right;

    left  = &summa_make_scheme_character('a');
    right = &summa_make_scheme_character('a');
    SUMMA_TEST_ASSERT(summa_scheme_value_equals(left, right));

    left  = &summa_make_scheme_character('a');
    right = &summa_make_scheme_character('b');
    SUMMA_TEST_ASSERT(!summa_scheme_value_equals(left, right));
}

void test_scheme_equals_floating() {
    summa_test_random_seed();

    SummaSchemeValue* left;
    SummaSchemeValue* right;

    left =
        &summa_make_scheme_floating(summa_test_random_double_between(-1 * 1000 * 1000 * 1000, 1 * 1000 * 1000 * 1000));
    right = &summa_make_scheme_floating(left->value.floating.value);
    SUMMA_TEST_ASSERT(summa_scheme_value_equals(left, right));

    left =
        &summa_make_scheme_floating(summa_test_random_double_between(-1 * 1000 * 1000 * 1000, 1 * 1000 * 1000 * 1000));
    right = &summa_make_scheme_floating(left->value.floating.value + 1.0);
    SUMMA_TEST_ASSERT(!summa_scheme_value_equals(left, right));
}

void test_scheme_equals_integer() {
    SummaSchemeValue* left;
    SummaSchemeValue* right;

    left  = &summa_make_scheme_character('a');
    right = &summa_make_scheme_character('a');
    SUMMA_TEST_ASSERT(summa_scheme_value_equals(left, right));

    left  = &summa_make_scheme_character('a');
    right = &summa_make_scheme_character('b');
    SUMMA_TEST_ASSERT(!summa_scheme_value_equals(left, right));
}

void test_scheme_equals_list() {
    /* Each nested list is owned by the list it is put into -- one owner per
     * payload -- so neither gets a scope of its own. */
    SummaSchemeValue left_values[5] = {
        summa_make_scheme_boolean(true),
        summa_make_scheme_integer(420),
        summa_make_scheme_floating(3.14),
        summa_make_scheme_null(),
        summa_make_scheme_boolean(false),
    };
    SummaSchemeValue right_values[5] = {
        summa_make_scheme_boolean(true),
        summa_make_scheme_integer(420),
        summa_make_scheme_floating(3.14),
        summa_make_scheme_null(),
        summa_make_scheme_boolean(false),
    };

    SCOPED_VALUE(left, summa_scheme_list_from_array(left_values, sizeof(left_values) / sizeof(left_values[0])))
    SCOPED_VALUE(right, summa_scheme_list_from_array(right_values, sizeof(right_values) / sizeof(right_values[0]))) {
        SUMMA_TEST_ASSERT(summa_scheme_value_equals(&left, &right));

        SummaSchemePair tail = right.value.pair->cdr.value.pair->cdr.value.pair->cdr.value.pair->cdr.value.pair;
        tail->car.value.boolean.value = !tail->car.value.boolean.value;
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }
}

/* Two procedures are equal when their names are. Interning is what makes that a
 * pointer compare: the two `equal-check`s below are separate `intern` calls and
 * still the same record. */
void test_scheme_equals_procedure() {
    SCOPED_VALUE(left1, summa_make_scheme_procedure(summa_scheme_symbol_intern("equal-check"), nullptr, nullptr))
    SCOPED_VALUE(right1, summa_make_scheme_procedure(summa_scheme_symbol_intern("equal-check"), nullptr, nullptr)) {
        SUMMA_TEST_ASSERT(summa_scheme_value_equals(&left1, &right1));
    }

    SCOPED_VALUE(left2, summa_make_scheme_procedure(summa_scheme_symbol_intern("equal-check"), nullptr, nullptr))
    SCOPED_VALUE(right2, summa_make_scheme_procedure(summa_scheme_symbol_intern("notequal-check"), nullptr, nullptr)) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left2, &right2));
    }
}

void test_scheme_equals_string() {
    SCOPED_SCHEME_STRING(left, HELLO_WORLD)
    SCOPED_SCHEME_STRING(right, HELLO_WORLD) {
        SUMMA_TEST_ASSERT(summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_STRING(left, HELLO_WORLD)
    SCOPED_SCHEME_STRING(right, HELLO) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_STRING(left, HELLO_WORLD)
    SCOPED_SCHEME_STRING(right, WORLD) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_STRING(left, HELLO)
    SCOPED_SCHEME_STRING(right, HELLO_WORLD) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_STRING(left, WORLD)
    SCOPED_SCHEME_STRING(right, HELLO_WORLD) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }
}

void test_scheme_equals_symbol() {
    SCOPED_SCHEME_SYMBOL(left, HELLO_WORLD)
    SCOPED_SCHEME_SYMBOL(right, HELLO_WORLD) {
        SUMMA_TEST_ASSERT(summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_SYMBOL(left, HELLO_WORLD)
    SCOPED_SCHEME_SYMBOL(right, HELLO) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_SYMBOL(left, HELLO_WORLD)
    SCOPED_SCHEME_SYMBOL(right, WORLD) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_SYMBOL(left, HELLO)
    SCOPED_SCHEME_SYMBOL(right, HELLO_WORLD) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }

    SCOPED_SCHEME_SYMBOL(left, WORLD)
    SCOPED_SCHEME_SYMBOL(right, HELLO_WORLD) {
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(&left, &right));
    }
}

void test_scheme_equals_vector() {
    SummaSchemeValue left_values[2] = {
        summa_make_scheme_boolean(true),
        summa_make_scheme_boolean(false),
    };
    SummaSchemeValue right_values[2] = {
        summa_make_scheme_boolean(true),
        summa_make_scheme_boolean(false),
    };

    SCOPED_LIST(left_vector, summa_scheme_list_make(left_values, sizeof(left_values) / sizeof(left_values[0])))
    SCOPED_LIST(right_vector, summa_scheme_list_make(right_values, sizeof(right_values) / sizeof(right_values[0]))) {
        SummaSchemeValue* left  = &summa_make_scheme_vector(left_vector);
        SummaSchemeValue* right = &summa_make_scheme_vector(right_vector);

        SUMMA_TEST_ASSERT(summa_scheme_value_equals(left, right));

        right->value.vector.value->value[1].value.boolean.value =
            !right->value.vector.value->value[1].value.boolean.value;
        SUMMA_TEST_ASSERT(!summa_scheme_value_equals(left, right));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.equals", argc, argv);

    SUMMA_TEST_RUN(test_scheme_equals_boolean);
    SUMMA_TEST_RUN(test_scheme_equals_character);
    SUMMA_TEST_RUN(test_scheme_equals_floating);
    SUMMA_TEST_RUN(test_scheme_equals_integer);
    SUMMA_TEST_RUN(test_scheme_equals_list);
    SUMMA_TEST_RUN(test_scheme_equals_procedure);
    SUMMA_TEST_RUN(test_scheme_equals_string);
    SUMMA_TEST_RUN(test_scheme_equals_symbol);
    SUMMA_TEST_RUN(test_scheme_equals_vector);

    return summa_test_end();
}
