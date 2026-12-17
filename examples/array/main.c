#define SUMMA_ARRAY_IMPLEMENTATION
#include <summa/array/array.h>

#include <stdio.h>

SUMMA_ARRAY_GENERATE_TYPE(IntArray, int_array, int)

int main(void) {
    const int  seed[3] = {10, 20, 30};
    SummaArray raw     = summa_array_make(seed, 3u, sizeof(int));
    int        forty   = 40;
    summa_array_push(raw, &forty);

    size_t idx = 0u;
    if (summa_array_index_of(raw, &forty, &idx)) {
        printf("SummaArray length=%zu index(40)=%zu\n", raw->length, idx);
    }
    summa_array_remove_at(raw, 1u);
    printf("After remove_at(1): contains(20)=%s length=%zu\n",
           summa_array_contains(raw, &(int){20}) ? "true" : "false",
           raw->length);
    summa_array_free(raw);

    IntArray ints = summa_int_array_make_empty();
    for (int i = 1; i <= 5; i++) {
        summa_int_array_push(ints, &i);
    }
    printf(
        "Typed IntArray length=%zu first=%d last=%d\n", ints->length, ints->value[0], ints->value[ints->length - 1u]);
    summa_int_array_free(ints);
    return 0;
}
