#define SUMMA_TRIE_IMPLEMENTATION
#include <summa/trie/trie.h>

#include <stdio.h>

static bool print_key(const uint8_t* key, size_t key_len, uint64_t value, [[maybe_unused]] void* userdata) {
    printf("  %.*s -> %llu\n", (int)key_len, (const char*)key, (unsigned long long)value);
    return true;
}

static bool print_match(const SummaAcMatch* m, void* userdata) {
    const char* text = (const char*)userdata;
    printf("  id=%u [%zu,%zu) \"%.*s\"\n", m->pattern_id, m->start, m->end, (int)(m->end - m->start), text + m->start);
    return true;
}

int main(void) {
    SummaRadixTrie routes;
    summa_radix_init(&routes);
    summa_radix_put_cstr(&routes, "/", 100u, nullptr);
    summa_radix_put_cstr(&routes, "/api", 200u, nullptr);
    summa_radix_put_cstr(&routes, "/api/v1/users", 210u, nullptr);
    summa_radix_put_cstr(&routes, "/api/v2/items", 220u, nullptr);

    printf("prefix \"/api\":\n");
    summa_radix_prefix_search_cstr(&routes, "/api", print_key, nullptr);

    const char* req  = "/api/v2/items/42";
    size_t      plen = 0u;
    uint64_t    val  = 0u;
    if (summa_radix_longest_prefix_cstr(&routes, req, &plen, &val)) {
        printf("longest match for \"%s\": \"%.*s\" -> %llu\n", req, (int)plen, req, (unsigned long long)val);
    }
    summa_radix_free(&routes);

    SummaAhoCorasick ac;
    summa_ac_init(&ac);
    summa_ac_add_pattern_cstr(&ac, "he", nullptr);
    summa_ac_add_pattern_cstr(&ac, "she", nullptr);
    summa_ac_add_pattern_cstr(&ac, "his", nullptr);
    summa_ac_add_pattern_cstr(&ac, "hers", nullptr);
    summa_ac_compile(&ac);

    const char* text = "ushers";
    printf("ac matches in \"%s\":\n", text);
    summa_ac_search_cstr(&ac, text, print_match, (void*)text);
    summa_ac_free(&ac);
    return 0;
}
