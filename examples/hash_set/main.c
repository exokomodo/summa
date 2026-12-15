#define SUMMA_HASH_SET_IMPLEMENTATION
#include <summa/hash_set/hash_set.h>

#include <stdio.h>
#include <string.h>

static bool print_word(const void* element, size_t element_size, void* user_data) {
    (void)user_data;
    printf("  %.*s\n", (int)element_size, (const char*)element);
    return true;
}

int main(void) {
    SummaHashSet words = summa_hash_set_make_empty(0);
    summa_hash_set_add_n(words, "alpha", strlen("alpha"));
    summa_hash_set_add_n(words, "beta", strlen("beta"));
    summa_hash_set_add_n(words, "alpha", strlen("alpha"));

    printf("set length: %zu\n", summa_hash_set_length(words));
    summa_hash_set_for_each(words, print_word, nullptr);

    summa_hash_set_free(words);
    return 0;
}
