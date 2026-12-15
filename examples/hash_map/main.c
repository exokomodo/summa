#define SUMMA_HASH_MAP_IMPLEMENTATION
#include <summa/hash_map/hash_map.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool print_entry(const void* key, size_t key_size, void* value, void* user_data) {
    (void)user_data;
    printf("  %.*s => %ld\n", (int)key_size, (const char*)key, (long)(intptr_t)value);
    return true;
}

int main(void) {
    SummaHashMap counts = summa_hash_map_make_empty(0);
    summa_hash_map_put_n(counts, "apples", strlen("apples"), (void*)(intptr_t)3);
    summa_hash_map_put_n(counts, "oranges", strlen("oranges"), (void*)(intptr_t)5);
    summa_hash_map_put_n(counts, "apples", strlen("apples"), (void*)(intptr_t)8);

    void* out = nullptr;
    if (summa_hash_map_get_n(counts, "apples", strlen("apples"), &out)) {
        printf("apples=%ld (len=%zu)\n", (long)(intptr_t)out, summa_hash_map_length(counts));
    }
    summa_hash_map_for_each(counts, print_entry, nullptr);

    summa_hash_map_free(counts);
    return 0;
}
