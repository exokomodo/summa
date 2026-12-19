#define SUMMA_TRIE_IMPLEMENTATION
#include <summa/trie/trie.h>
#include <summa/trie/trie.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

typedef SummaRadixTrie ScopedRadix;
static void            destroy_scoped_radix(ScopedRadix t) {
    summa_radix_free(&t);
}
#define SCOPED_RADIX(var) SUMMA_TEST_SCOPED_VALUE(ScopedRadix, var, (ScopedRadix){0}, destroy_scoped_radix)

typedef SummaAhoCorasick ScopedAc;
static void              destroy_scoped_ac(ScopedAc ac) {
    summa_ac_free(&ac);
}
#define SCOPED_AC(var) SUMMA_TEST_SCOPED_VALUE(ScopedAc, var, (ScopedAc){0}, destroy_scoped_ac)

typedef struct CollectKeysCtx {
    char     keys[16][32];
    uint64_t vals[16];
    size_t   count;
    size_t   limit;
} CollectKeysCtx;

static bool collect_keys_cb(const uint8_t* key, size_t key_len, uint64_t value, void* userdata) {
    CollectKeysCtx* ctx = (CollectKeysCtx*)userdata;
    if (ctx->count < 16u && key_len < 32u) {
        memcpy(ctx->keys[ctx->count], key, key_len);
        ctx->keys[ctx->count][key_len] = '\0';
        ctx->vals[ctx->count]          = value;
        ctx->count += 1u;
    }
    return ctx->limit == 0u || ctx->count < ctx->limit;
}

typedef struct CollectMatchesCtx {
    SummaAcMatch items[32];
    size_t       count;
    size_t       limit;
} CollectMatchesCtx;

static bool collect_matches_cb(const SummaAcMatch* m, void* userdata) {
    CollectMatchesCtx* ctx = (CollectMatchesCtx*)userdata;
    if (ctx->count < 32u) {
        ctx->items[ctx->count++] = *m;
    }
    return ctx->limit == 0u || ctx->count < ctx->limit;
}

void test_radix_put_get_replace_and_empty(void) {
    static const char* WORDS[] = {"romane", "romanus", "romulus", "rubens", "ruber", "rubicon", "rubicundus"};
    SCOPED_RADIX(t) {
        summa_radix_init(&t);
        bool replaced = false;
        for (size_t i = 0u; i < sizeof(WORDS) / sizeof(WORDS[0]); ++i) {
            SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, WORDS[i], (uint64_t)(i + 1u), &replaced) == SUMMA_TRIE_OK);
            SUMMA_TEST_ASSERT(!replaced);
        }
        SUMMA_TEST_ASSERT(summa_radix_count(&t) == 7u);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 14u);

        for (size_t i = 0u; i < sizeof(WORDS) / sizeof(WORDS[0]); ++i) {
            uint64_t val = 0u;
            SUMMA_TEST_ASSERT(summa_radix_get_cstr(&t, WORDS[i], &val));
            SUMMA_TEST_ASSERT(val == (uint64_t)(i + 1u));
        }

        /* Replace existing */
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "romane", 99u, &replaced) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(replaced);
        uint64_t v = 0u;
        SUMMA_TEST_ASSERT(summa_radix_get_cstr(&t, "romane", &v) && v == 99u);
        SUMMA_TEST_ASSERT(summa_radix_count(&t) == 7u);

        /* Non-terminal prefix and miss */
        SUMMA_TEST_ASSERT(!summa_radix_get_cstr(&t, "rom", &v));
        SUMMA_TEST_ASSERT(!summa_radix_get_cstr(&t, "roman", &v));
        SUMMA_TEST_ASSERT(!summa_radix_get_cstr(&t, "xyz", &v));

        /* Empty key stored on root */
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "", 777u, &replaced) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(!replaced);
        SUMMA_TEST_ASSERT(summa_radix_count(&t) == 8u);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 14u);
        SUMMA_TEST_ASSERT(summa_radix_get_cstr(&t, "", &v) && v == 777u);
    }
}

void test_radix_delete_and_coalesce(void) {
    SCOPED_RADIX(t) {
        summa_radix_init(&t);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "apple", 1u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 2u);

        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "application", 2u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 4u);

        /* Deleting missing key returns false */
        uint64_t out = 0u;
        SUMMA_TEST_ASSERT(!summa_radix_delete_cstr(&t, "app", &out));
        SUMMA_TEST_ASSERT(!summa_radix_delete_cstr(&t, "apricot", &out));

        /* Deleting "application" coalesces "appl" + "e" back to "apple" (2 nodes) */
        SUMMA_TEST_ASSERT(summa_radix_delete_cstr(&t, "application", &out));
        SUMMA_TEST_ASSERT(out == 2u);
        SUMMA_TEST_ASSERT(summa_radix_count(&t) == 1u);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 2u);
        SUMMA_TEST_ASSERT(summa_radix_get_cstr(&t, "apple", &out) && out == 1u);

        /* Insert intermediate prefix "app", delete it while "apple" remains */
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "app", 3u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 3u);
        SUMMA_TEST_ASSERT(summa_radix_delete_cstr(&t, "app", &out) && out == 3u);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 2u);
        SUMMA_TEST_ASSERT(summa_radix_get_cstr(&t, "apple", &out) && out == 1u);

        /* Delete final key frees root */
        SUMMA_TEST_ASSERT(summa_radix_delete_cstr(&t, "apple", &out) && out == 1u);
        SUMMA_TEST_ASSERT(summa_radix_count(&t) == 0u);
        SUMMA_TEST_ASSERT(summa_radix_node_count(&t) == 0u);
        SUMMA_TEST_ASSERT(t.root == nullptr);
    }
}

void test_radix_binary_keys(void) {
    static const uint8_t K1[] = {'a', 0x00u, 'b'};
    static const uint8_t K2[] = {'a', 0x00u, 'c'};
    static const uint8_t K3[] = {'a', 0x00u};

    SCOPED_RADIX(t) {
        summa_radix_init(&t);
        SUMMA_TEST_ASSERT(summa_radix_put(&t, K1, sizeof(K1), 10u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put(&t, K2, sizeof(K2), 20u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put(&t, K3, sizeof(K3), 30u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_count(&t) == 3u);

        uint64_t v = 0u;
        SUMMA_TEST_ASSERT(summa_radix_get(&t, K1, sizeof(K1), &v) && v == 10u);
        SUMMA_TEST_ASSERT(summa_radix_get(&t, K2, sizeof(K2), &v) && v == 20u);
        SUMMA_TEST_ASSERT(summa_radix_get(&t, K3, sizeof(K3), &v) && v == 30u);

        SUMMA_TEST_ASSERT(summa_radix_delete(&t, K1, sizeof(K1), &v) && v == 10u);
        SUMMA_TEST_ASSERT(!summa_radix_get(&t, K1, sizeof(K1), &v));
        SUMMA_TEST_ASSERT(summa_radix_get(&t, K2, sizeof(K2), &v) && v == 20u);
        SUMMA_TEST_ASSERT(summa_radix_get(&t, K3, sizeof(K3), &v) && v == 30u);
    }
}

void test_radix_prefix_and_longest_prefix(void) {
    SCOPED_RADIX(t) {
        summa_radix_init(&t);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "rubicon", 1u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "romane", 2u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "ruber", 3u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "romanus", 4u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&t, "rubicundus", 5u, nullptr) == SUMMA_TRIE_OK);

        /* Lexicographical each */
        CollectKeysCtx ctx = {0};
        SUMMA_TEST_ASSERT(summa_radix_each(&t, collect_keys_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 5u);
        SUMMA_TEST_ASSERT_EQ_STR("romane", ctx.keys[0]);
        SUMMA_TEST_ASSERT_EQ_STR("romanus", ctx.keys[1]);
        SUMMA_TEST_ASSERT_EQ_STR("ruber", ctx.keys[2]);
        SUMMA_TEST_ASSERT_EQ_STR("rubicon", ctx.keys[3]);
        SUMMA_TEST_ASSERT_EQ_STR("rubicundus", ctx.keys[4]);

        /* Mid-edge prefix search */
        memset(&ctx, 0, sizeof(ctx));
        SUMMA_TEST_ASSERT(summa_radix_prefix_search_cstr(&t, "ru", collect_keys_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 3u);
        SUMMA_TEST_ASSERT_EQ_STR("ruber", ctx.keys[0]);
        SUMMA_TEST_ASSERT_EQ_STR("rubicon", ctx.keys[1]);
        SUMMA_TEST_ASSERT_EQ_STR("rubicundus", ctx.keys[2]);

        memset(&ctx, 0, sizeof(ctx));
        SUMMA_TEST_ASSERT(summa_radix_prefix_search_cstr(&t, "rubi", collect_keys_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 2u);
        SUMMA_TEST_ASSERT_EQ_STR("rubicon", ctx.keys[0]);
        SUMMA_TEST_ASSERT_EQ_STR("rubicundus", ctx.keys[1]);

        /* Early stop */
        memset(&ctx, 0, sizeof(ctx));
        ctx.limit = 2u;
        SUMMA_TEST_ASSERT(summa_radix_each(&t, collect_keys_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 2u);

        /* Miss prefix */
        memset(&ctx, 0, sizeof(ctx));
        SUMMA_TEST_ASSERT(summa_radix_prefix_search_cstr(&t, "zzz", collect_keys_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 0u);
    }

    /* Longest-prefix URL routing */
    SCOPED_RADIX(routes) {
        summa_radix_init(&routes);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&routes, "/", 100u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&routes, "/api", 200u, nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_radix_put_cstr(&routes, "/api/v2", 300u, nullptr) == SUMMA_TRIE_OK);

        size_t   plen = 0u;
        uint64_t val  = 0u;
        SUMMA_TEST_ASSERT(summa_radix_longest_prefix_cstr(&routes, "/api/v2/users", &plen, &val));
        SUMMA_TEST_ASSERT(plen == 7u && val == 300u);

        SUMMA_TEST_ASSERT(summa_radix_longest_prefix_cstr(&routes, "/api/v1", &plen, &val));
        SUMMA_TEST_ASSERT(plen == 4u && val == 200u);

        SUMMA_TEST_ASSERT(summa_radix_longest_prefix_cstr(&routes, "/other", &plen, &val));
        SUMMA_TEST_ASSERT(plen == 1u && val == 100u);

        SUMMA_TEST_ASSERT(!summa_radix_longest_prefix_cstr(&routes, "relative", &plen, &val));
    }
}

void test_ac_classic_overlapping(void) {
    SCOPED_AC(ac) {
        summa_ac_init(&ac);
        uint32_t id_he = 0u, id_she = 0u, id_his = 0u, id_hers = 0u;
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&ac, "he", &id_he) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&ac, "she", &id_she) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&ac, "his", &id_his) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&ac, "hers", &id_hers) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_pattern_count(&ac) == 4u);
        SUMMA_TEST_ASSERT(summa_ac_compile(&ac) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_compile(&ac) == SUMMA_TRIE_OK); /* idempotent */

        CollectMatchesCtx ctx = {0};
        SUMMA_TEST_ASSERT(summa_ac_search_cstr(&ac, "ushers", collect_matches_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 3u);
        SUMMA_TEST_ASSERT(ctx.items[0].pattern_id == id_she && ctx.items[0].start == 1u && ctx.items[0].end == 4u);
        SUMMA_TEST_ASSERT(ctx.items[1].pattern_id == id_he && ctx.items[1].start == 2u && ctx.items[1].end == 4u);
        SUMMA_TEST_ASSERT(ctx.items[2].pattern_id == id_hers && ctx.items[2].start == 2u && ctx.items[2].end == 6u);
    }

    /* Nested overlapping counts: "a" (4) + "aa" (3) + "aaa" (2) = 9 */
    SCOPED_AC(nested) {
        summa_ac_init(&nested);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&nested, "a", nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&nested, "aa", nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&nested, "aaa", nullptr) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_compile(&nested) == SUMMA_TRIE_OK);

        size_t count = 0u;
        SUMMA_TEST_ASSERT(summa_ac_count(&nested, (const uint8_t*)"aaaa", 4u, &count) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(count == 9u);
    }
}

void test_ac_binary_duplicates_and_early_stop(void) {
    static const uint8_t P0[]  = {0x00u, 0x01u};
    static const uint8_t P1[]  = {0x00u, 0x01u};
    static const uint8_t TXT[] = {0xffu, 0x00u, 0x01u, 0x00u, 0x01u};

    SCOPED_AC(ac) {
        summa_ac_init(&ac);
        uint32_t id0 = 0u, id1 = 0u;
        SUMMA_TEST_ASSERT(summa_ac_add_pattern(&ac, P0, sizeof(P0), &id0) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern(&ac, P1, sizeof(P1), &id1) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(id0 == 0u && id1 == 1u);
        SUMMA_TEST_ASSERT(summa_ac_compile(&ac) == SUMMA_TRIE_OK);

        size_t count = 0u;
        SUMMA_TEST_ASSERT(summa_ac_count(&ac, TXT, sizeof(TXT), &count) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(count == 4u);

        bool         found = false;
        SummaAcMatch first = {0};
        SUMMA_TEST_ASSERT(summa_ac_find_first(&ac, TXT, sizeof(TXT), &first, &found) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(found && first.start == 1u && first.end == 3u);

        SUMMA_TEST_ASSERT(summa_ac_contains(&ac, TXT, sizeof(TXT), &found) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(found);

        CollectMatchesCtx ctx = {.limit = 2u};
        SUMMA_TEST_ASSERT(summa_ac_search(&ac, TXT, sizeof(TXT), collect_matches_cb, &ctx) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(ctx.count == 2u);
    }

    /* Empty pattern set compiles and reports no matches */
    SCOPED_AC(empty) {
        summa_ac_init(&empty);
        SUMMA_TEST_ASSERT(summa_ac_compile(&empty) == SUMMA_TRIE_OK);
        bool   found = true;
        size_t count = 99u;
        SUMMA_TEST_ASSERT(summa_ac_contains(&empty, (const uint8_t*)"abc", 3u, &found) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(!found);
        SUMMA_TEST_ASSERT(summa_ac_count(&empty, (const uint8_t*)"abc", 3u, &count) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(count == 0u);
    }
}

void test_trie_errors_and_status(void) {
    SCOPED_AC(ac) {
        summa_ac_init(&ac);
        bool found = false;
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&ac, "", nullptr) == SUMMA_TRIE_ERR_INVALID_ARG);
        SUMMA_TEST_ASSERT(summa_ac_contains(&ac, (const uint8_t*)"a", 1u, &found) == SUMMA_TRIE_ERR_NOT_COMPILED);
        SUMMA_TEST_ASSERT(summa_ac_compile(&ac) == SUMMA_TRIE_OK);
        SUMMA_TEST_ASSERT(summa_ac_add_pattern_cstr(&ac, "a", nullptr) == SUMMA_TRIE_ERR_ALREADY_COMPILED);
    }

    SUMMA_TEST_ASSERT(summa_radix_put(nullptr, (const uint8_t*)"a", 1u, 1u, nullptr) == SUMMA_TRIE_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_ac_compile(nullptr) == SUMMA_TRIE_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_trie_status_str(SUMMA_TRIE_OK));
    SUMMA_TEST_ASSERT(strlen(summa_trie_status_str(SUMMA_TRIE_ERR_NOT_COMPILED)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_trie_status_str(SUMMA_TRIE_ERR_ALREADY_COMPILED)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_trie_status_str(SUMMA_TRIE_ERR_OUT_OF_MEMORY)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_trie_status_str((SummaTrieStatus)99)) > 0u);
}

int main(int argc, char** argv) {
    summa_test_begin("trie", argc, argv);
    SUMMA_TEST_RUN(test_radix_put_get_replace_and_empty);
    SUMMA_TEST_RUN(test_radix_delete_and_coalesce);
    SUMMA_TEST_RUN(test_radix_binary_keys);
    SUMMA_TEST_RUN(test_radix_prefix_and_longest_prefix);
    SUMMA_TEST_RUN(test_ac_classic_overlapping);
    SUMMA_TEST_RUN(test_ac_binary_duplicates_and_early_stop);
    SUMMA_TEST_RUN(test_trie_errors_and_status);
    return summa_test_end();
}
