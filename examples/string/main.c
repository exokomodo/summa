#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#include <stdio.h>

int main(void) {
    SummaString greeting = summa_string_make("hello");
    summa_string_push(greeting, '!');

    SummaString copy = summa_string_make_empty();
    summa_string_copy(copy, greeting);

    size_t idx = 0u;
    if (summa_string_index_of(copy, '!', &idx)) {
        printf("String=\"%s\" length=%zu '!' at %zu cmp=%d contains(h)=%s\n",
               copy->value,
               copy->length,
               idx,
               summa_string_cmp(greeting, copy),
               summa_string_contains(copy, 'h') ? "true" : "false");
    }

    summa_string_free(copy);
    summa_string_free(greeting);
    return 0;
}
