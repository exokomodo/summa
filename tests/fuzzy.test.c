#define SUMMA_FUZZY_IMPLEMENTATION
#include <summa/fuzzy/fuzzy.h>
#include <summa/fuzzy/fuzzy.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_fuzzy_match(SummaFuzzyMatch m) {
    summa_fuzzy_match_free(&m);
}
#define SCOPED_FUZZY_MATCH(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaFuzzyMatch, var, ((SummaFuzzyMatch){0}), destroy_fuzzy_match)

static void destroy_fuzzy_rank(SummaFuzzyRankList l) {
    summa_fuzzy_rank_list_free(&l);
}
#define SCOPED_FUZZY_RANK(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaFuzzyRankList, var, ((SummaFuzzyRankList){0}), destroy_fuzzy_rank)

void test_fuzzy_dp_optimal_and_bonuses(void) {
    /* Optimal DP picks contiguous "abc" at [6,7,8], NOT scattered [0,2,8]. */
    SCOPED_FUZZY_MATCH(m1) {
        SUMMA_TEST_ASSERT(summa_fuzzy_match_cstr("abc", "a_b_x_abc", nullptr, &m1) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT(m1.matched && m1.pos_count == 3u);
        SUMMA_TEST_ASSERT_EQ_INT(6, (int)m1.positions[0]);
        SUMMA_TEST_ASSERT_EQ_INT(7, (int)m1.positions[1]);
        SUMMA_TEST_ASSERT_EQ_INT(8, (int)m1.positions[2]);
    }

    /* Boundary & camelCase bonuses rank "foo_bar" and "fooBar" ahead of "foobar". */
    const char* cands[] = {"foobar", "fooBar", "foo_bar", "nomatch"};
    SCOPED_FUZZY_RANK(rk) {
        SUMMA_TEST_ASSERT(summa_fuzzy_rank("fb", 2u, cands, nullptr, 4u, nullptr, 0u, &rk) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT_EQ_INT(3, (int)rk.count);
        SUMMA_TEST_ASSERT_EQ_STR("foo_bar", cands[rk.items[0].index]);
        SUMMA_TEST_ASSERT_EQ_STR("fooBar", cands[rk.items[1].index]);
        SUMMA_TEST_ASSERT_EQ_STR("foobar", cands[rk.items[2].index]);
    }

    /* Limit cap frees discarded items cleanly. */
    SCOPED_FUZZY_RANK(lim) {
        SUMMA_TEST_ASSERT(summa_fuzzy_rank("fb", 2u, cands, nullptr, 4u, nullptr, 1u, &lim) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT_EQ_INT(1, (int)lim.count);
        SUMMA_TEST_ASSERT_EQ_STR("foo_bar", cands[lim.items[0].index]);
    }

    /* Smart-case & explicit case_sensitive. */
    SCOPED_FUZZY_MATCH(sc1) {
        SUMMA_TEST_ASSERT(summa_fuzzy_match_cstr("fb", "FooBar", nullptr, &sc1) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT(sc1.matched);
    }
    SCOPED_FUZZY_MATCH(sc2) {
        SUMMA_TEST_ASSERT(summa_fuzzy_match_cstr("FB", "foobar", nullptr, &sc2) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT(!sc2.matched);
    }
    SCOPED_FUZZY_MATCH(miss) {
        SUMMA_TEST_ASSERT(summa_fuzzy_match_cstr("xyz", "abcdef", nullptr, &miss) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT(!miss.matched && miss.positions == nullptr);
    }
    SCOPED_FUZZY_MATCH(empty) {
        SUMMA_TEST_ASSERT(summa_fuzzy_match_cstr("", "abcdef", nullptr, &empty) == SUMMA_FUZZY_OK);
        SUMMA_TEST_ASSERT(empty.matched && empty.pos_count == 0u);
    }
}

void test_fuzzy_edit_distances_and_similarity(void) {
    size_t d = 0u;
    SUMMA_TEST_ASSERT(summa_fuzzy_levenshtein("kitten", 6u, "sitting", 7u, &d) == SUMMA_FUZZY_OK);
    SUMMA_TEST_ASSERT_EQ_INT(3, (int)d);

    SUMMA_TEST_ASSERT(summa_fuzzy_damerau_levenshtein("teh", 3u, "the", 3u, &d) == SUMMA_FUZZY_OK);
    SUMMA_TEST_ASSERT_EQ_INT(1, (int)d);
    SUMMA_TEST_ASSERT(summa_fuzzy_damerau_levenshtein("ca", 2u, "abc", 3u, &d) == SUMMA_FUZZY_OK);
    SUMMA_TEST_ASSERT_EQ_INT(3, (int)d); /* OSA distance */

    double jw_exact = summa_fuzzy_jaro_winkler("summa", 5u, "summa", 5u);
    double jw_marth = summa_fuzzy_jaro_winkler("MARTHA", 6u, "MARHTA", 6u);
    double jw_none  = summa_fuzzy_jaro_winkler("abc", 3u, "xyz", 3u);
    SUMMA_TEST_ASSERT(jw_exact == 1.0);
    SUMMA_TEST_ASSERT(jw_marth > 0.96);
    SUMMA_TEST_ASSERT(jw_none == 0.0);

    double tg_exact = summa_fuzzy_trigram_similarity("summa", 5u, "summa", 5u);
    double tg_close = summa_fuzzy_trigram_similarity("hello", 5u, "hallo", 5u);
    double tg_far   = summa_fuzzy_trigram_similarity("hello", 5u, "world", 5u);
    SUMMA_TEST_ASSERT(tg_exact == 1.0);
    SUMMA_TEST_ASSERT(tg_close > tg_far);
}

int main(int argc, char** argv) {
    summa_test_begin("fuzzy", argc, argv);
    SUMMA_TEST_RUN(test_fuzzy_dp_optimal_and_bonuses);
    SUMMA_TEST_RUN(test_fuzzy_edit_distances_and_similarity);
    return summa_test_end();
}
