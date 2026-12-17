#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/macros/macros.h>
#include <summa/macros/macros.h> /* verify include guard */

#define TEST_MACRO_LHS foo
#define TEST_MACRO_MID _bar_
#define TEST_MACRO_RHS baz

void test_macros_concat2(void) {
    int SUMMA_TOKEN_CONCAT2(local_, var) = 42;
    SUMMA_TEST_ASSERT_EQ(42, local_var);

    int SUMMA_TOKEN_CONCAT2(TEST_MACRO_LHS, _value) = 7;
    SUMMA_TEST_ASSERT_EQ(7, foo_value);
}

void test_macros_concat3(void) {
    int SUMMA_TOKEN_CONCAT3(pre_, mid_, post) = 99;
    SUMMA_TEST_ASSERT_EQ(99, pre_mid_post);

    /* Macro arguments expand before pasting so nested definitions resolve cleanly. */
    int SUMMA_TOKEN_CONCAT3(TEST_MACRO_LHS, TEST_MACRO_MID, TEST_MACRO_RHS) = 123;
    SUMMA_TEST_ASSERT_EQ(123, foo_bar_baz);
}

int main(int argc, char** argv) {
    summa_test_begin("macros", argc, argv);
    SUMMA_TEST_RUN(test_macros_concat2);
    SUMMA_TEST_RUN(test_macros_concat3);
    return summa_test_end();
}
