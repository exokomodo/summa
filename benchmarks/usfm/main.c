#define SUMMA_USFM_IMPLEMENTATION
#include <summa/usfm/usfm.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_sec(void) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    if (argc > 1 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        printf("Usage: %s\nBenchmark summa/usfm parsing and full-text search.\n", argv[0]);
        return 0;
    }

    const size_t chapters = 50u;
    const size_t verses   = 30u;
    size_t       cap      = chapters * verses * 160u + 1024u;
    char*        doc      = malloc(cap);
    if (!doc)
        return 1;

    size_t pos = (size_t)snprintf(doc, cap, "\\id GEN - Benchmark\n\\h Genesis\n");
    for (size_t c = 1u; c <= chapters; ++c) {
        pos += (size_t)snprintf(doc + pos, cap - pos, "\\c %zu\n\\p\n", c);
        for (size_t v = 1u; v <= verses; ++v) {
            pos += (size_t)snprintf(
                doc + pos,
                cap - pos,
                "\\v %zu \\w In|strong=\"H8064\"\\w* the beginning \\nd LORD\\nd* spoke light \\f + \\fr %zu:%zu \\ft "
                "note\\f*and peace.\n",
                v,
                c,
                v);
        }
    }

    double        t0   = now_sec();
    SummaUsfmBook book = {0};
    if (!summa_usfm_parse_book(doc, pos, &book)) {
        free(doc);
        return 1;
    }
    double t1 = now_sec();

    SummaUsfmBible bible = {0};
    summa_usfm_bible_init(&bible);
    summa_usfm_bible_add_book(&bible, &book);

    double              t2    = now_sec();
    SummaUsfmSearchHit* hits  = nullptr;
    size_t              count = 0u;
    summa_usfm_bible_search(&bible, "light", 2000u, &hits, &count);
    double t3 = now_sec();

    printf("usfm_parse_bytes=%zu parse_ms=%.3f\n", pos, (t1 - t0) * 1000.0);
    printf("usfm_search_hits=%zu search_ms=%.3f\n", count, (t3 - t2) * 1000.0);

    free(hits);
    summa_usfm_bible_free(&bible);
    free(doc);
    return 0;
}
