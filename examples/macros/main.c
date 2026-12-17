#include <summa/macros/macros.h>

#include <stdio.h>

#define DEFINE_PAIR_SUM(NAME)                                  \
    static int SUMMA_TOKEN_CONCAT2(sum_, NAME)(int a, int b) { \
        return a + b;                                          \
    }

#define EXAMPLE_TAG item

DEFINE_PAIR_SUM(EXAMPLE_TAG)

int main(void) {
    int SUMMA_TOKEN_CONCAT3(my_, EXAMPLE_TAG, _count) = sum_item(19, 23);
    printf("sum_item(19, 23) = %d\n", my_item_count);
    return 0;
}
