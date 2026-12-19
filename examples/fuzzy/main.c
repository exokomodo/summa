#define SUMMA_FUZZY_IMPLEMENTATION
#include <summa/fuzzy/fuzzy.h>

#include <stdio.h>

int main(void) {
    const char*        cands[] = {"include/summa/fuzzy/fuzzy.h",
                                  "include/summa/yaml/yaml.h",
                                  "include/summa/qrcode/qrcode.h",
                                  "benchmarks/fuzzy/main.c",
                                  "foo_bar_baz"};
    SummaFuzzyRankList list    = {0};
    if (summa_fuzzy_rank("fz", 2u, cands, nullptr, 5u, nullptr, 3u, &list) != SUMMA_FUZZY_OK) {
        return 1;
    }
    printf("top matches for 'fz':\n");
    for (size_t i = 0u; i < list.count; ++i) {
        printf("  score=%d  %s\n", list.items[i].score, cands[list.items[i].index]);
    }
    summa_fuzzy_rank_list_free(&list);
    return 0;
}
