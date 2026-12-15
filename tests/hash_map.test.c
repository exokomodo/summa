#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/hash_map/hash_map.h>
#define SUMMA_HASH_MAP_IMPLEMENTATION
#include <summa/hash_map/hash_map.h>

#include <stdint.h>
#include <string.h>

#define SCOPED_MAP(var, init) SUMMA_TEST_SCOPED_VALUE(SummaHashMap, var, init, summa_hash_map_free)
#define SCOPED_INT_MAP(var) SCOPED_MAP(var, summa_hash_map_make_empty(sizeof(int)))

void test_hash_map_make_empty() {
    SCOPED_INT_MAP(map) {
        SUMMA_TEST_ASSERT_NOT_NULL(map);
        SUMMA_TEST_ASSERT_EQ(sizeof(int), map->key_size);
        SUMMA_TEST_ASSERT_EQ(0u, summa_hash_map_length(map));
    }
}

void test_hash_map_put_new_key() {
    SCOPED_INT_MAP(map) {
        int key = 1;
        int val = 100;
        SUMMA_TEST_ASSERT(summa_hash_map_put(map, &key, &val));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_map_length(map));
    }
}

void test_hash_map_put_and_get_roundtrip() {
    SCOPED_INT_MAP(map) {
        int key = 1;
        int val = 100;
        summa_hash_map_put(map, &key, &val);
        void* out = nullptr;
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, &key, &out));
        SUMMA_TEST_ASSERT_EQ(&val, out);
        SUMMA_TEST_ASSERT_EQ(100, *(int*)out);
    }
}

void test_hash_map_get_missing_key() {
    SCOPED_INT_MAP(map) {
        int key     = 1;
        int val     = 100;
        int missing = 2;
        summa_hash_map_put(map, &key, &val);
        void* out = nullptr;
        SUMMA_TEST_ASSERT(!summa_hash_map_get(map, &missing, &out));
    }
}

void test_hash_map_put_existing_key_updates_value_and_returns_false() {
    SCOPED_INT_MAP(map) {
        int key  = 1;
        int val1 = 100;
        int val2 = 200;
        SUMMA_TEST_ASSERT(summa_hash_map_put(map, &key, &val1));
        SUMMA_TEST_ASSERT(!summa_hash_map_put(map, &key, &val2));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_map_length(map));
        void* out = nullptr;
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, &key, &out));
        SUMMA_TEST_ASSERT_EQ(200, *(int*)out);
    }
}

void test_hash_map_distinct_keys_with_equal_values_both_stored() {
    SCOPED_INT_MAP(map) {
        int key1 = 1;
        int key2 = 2;
        int val  = 42;
        SUMMA_TEST_ASSERT(summa_hash_map_put(map, &key1, &val));
        SUMMA_TEST_ASSERT(summa_hash_map_put(map, &key2, &val));
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_map_length(map));
    }
}

void test_hash_map_contains_found() {
    SCOPED_INT_MAP(map) {
        int key = 1;
        int val = 100;
        summa_hash_map_put(map, &key, &val);
        SUMMA_TEST_ASSERT(summa_hash_map_contains(map, &key));
    }
}

void test_hash_map_contains_not_found() {
    SCOPED_INT_MAP(map) {
        int missing = 1;
        SUMMA_TEST_ASSERT(!summa_hash_map_contains(map, &missing));
    }
}

void test_hash_map_remove_existing_key() {
    SCOPED_INT_MAP(map) {
        int key1 = 1;
        int key2 = 2;
        int val1 = 100;
        int val2 = 200;
        summa_hash_map_put(map, &key1, &val1);
        summa_hash_map_put(map, &key2, &val2);
        SUMMA_TEST_ASSERT(summa_hash_map_remove(map, &key1));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_map_length(map));
        SUMMA_TEST_ASSERT(!summa_hash_map_contains(map, &key1));
        SUMMA_TEST_ASSERT(summa_hash_map_contains(map, &key2));
    }
}

void test_hash_map_remove_missing_key_is_noop() {
    SCOPED_INT_MAP(map) {
        int key     = 1;
        int val     = 100;
        int missing = 2;
        summa_hash_map_put(map, &key, &val);
        SUMMA_TEST_ASSERT(!summa_hash_map_remove(map, &missing));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_map_length(map));
    }
}

void test_hash_map_clear() {
    SCOPED_INT_MAP(map) {
        int key = 1;
        int val = 100;
        summa_hash_map_put(map, &key, &val);
        summa_hash_map_clear(map);
        SUMMA_TEST_ASSERT_EQ(0u, summa_hash_map_length(map));
        SUMMA_TEST_ASSERT(!summa_hash_map_contains(map, &key));
    }
}

void test_hash_map_copy() {
    SCOPED_INT_MAP(src)
    SCOPED_INT_MAP(dest) {
        int key = 1;
        int val = 100;
        summa_hash_map_put(src, &key, &val);
        summa_hash_map_copy(dest, src);
        SUMMA_TEST_ASSERT_EQ(summa_hash_map_length(src), summa_hash_map_length(dest));
        SUMMA_TEST_ASSERT(summa_hash_map_contains(dest, &key));
        void* out = nullptr;
        SUMMA_TEST_ASSERT(summa_hash_map_get(dest, &key, &out));
        SUMMA_TEST_ASSERT_EQ(&val, out);

        summa_hash_map_copy(dest, dest);
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_map_length(dest));
    }
}

void test_hash_map_handles_hash_collisions() {
    const char k1[2] = {'B', '!'};
    const char k2[2] = {'A', 'B'};
    SUMMA_TEST_ASSERT_EQ(summa_hash(k1, 2), summa_hash(k2, 2));

    int v1 = 10, v2 = 20, v1_new = 11;
    SCOPED_MAP(map, summa_hash_map_make_empty(2))
    SCOPED_MAP(copy, summa_hash_map_make_empty(2)) {
        SUMMA_TEST_ASSERT(summa_hash_map_put(map, k1, &v1));
        SUMMA_TEST_ASSERT(summa_hash_map_put(map, k2, &v2));
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_map_length(map));

        void* out = nullptr;
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, k1, &out));
        SUMMA_TEST_ASSERT_EQ(&v1, out);
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, k2, &out));
        SUMMA_TEST_ASSERT_EQ(&v2, out);

        SUMMA_TEST_ASSERT(!summa_hash_map_put(map, k1, &v1_new));
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, k1, &out));
        SUMMA_TEST_ASSERT_EQ(&v1_new, out);
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, k2, &out));
        SUMMA_TEST_ASSERT_EQ(&v2, out);

        summa_hash_map_copy(copy, map);
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_map_length(copy));

        SUMMA_TEST_ASSERT(summa_hash_map_remove(map, k1));
        SUMMA_TEST_ASSERT(!summa_hash_map_contains(map, k1));
        SUMMA_TEST_ASSERT(summa_hash_map_get(map, k2, &out));
        SUMMA_TEST_ASSERT_EQ(&v2, out);

        SUMMA_TEST_ASSERT(summa_hash_map_get(copy, k1, &out));
        SUMMA_TEST_ASSERT_EQ(&v1_new, out);
    }
}

void test_hash_map_variable_length_and_long_keys() {
    const char* short_k = "foo";
    const char* pref_k  = "foobar";
    const char* long1   = "long-heap-map-key-exceeding-sixteen-bytes-01";
    const char* long2   = "long-heap-map-key-exceeding-sixteen-bytes-02";
    int         v0 = 0, v1 = 1, v2 = 2, v3 = 3, v4 = 4;

    SCOPED_MAP(map, summa_hash_map_make_empty(0))
    SCOPED_MAP(copy, summa_hash_map_make_empty(0)) {
        SUMMA_TEST_ASSERT(summa_hash_map_put_n(map, nullptr, 0, &v0));
        SUMMA_TEST_ASSERT(summa_hash_map_put_n(map, short_k, strlen(short_k), &v1));
        SUMMA_TEST_ASSERT(summa_hash_map_put_n(map, pref_k, strlen(pref_k), &v2));
        SUMMA_TEST_ASSERT(summa_hash_map_put_n(map, long1, strlen(long1), &v3));
        SUMMA_TEST_ASSERT(summa_hash_map_put_n(map, long2, strlen(long2), &v4));
        SUMMA_TEST_ASSERT_EQ(5u, summa_hash_map_length(map));

        void* out = nullptr;
        SUMMA_TEST_ASSERT(summa_hash_map_get_n(map, "", 0, &out));
        SUMMA_TEST_ASSERT_EQ(&v0, out);
        SUMMA_TEST_ASSERT(summa_hash_map_get_n(map, long1, strlen(long1), &out));
        SUMMA_TEST_ASSERT_EQ(&v3, out);

        summa_hash_map_copy(copy, map);
        SUMMA_TEST_ASSERT(summa_hash_map_remove_n(map, long1, strlen(long1)));
        SUMMA_TEST_ASSERT(!summa_hash_map_contains_n(map, long1, strlen(long1)));
        SUMMA_TEST_ASSERT(summa_hash_map_get_n(copy, long1, strlen(long1), &out));
        SUMMA_TEST_ASSERT_EQ(&v3, out);
    }
}

void test_hash_map_tombstones_and_scale() {
    SCOPED_INT_MAP(churn) {
        const size_t initial_cap = churn->capacity;
        for (int i = 0; i < 5000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_map_put(churn, &i, (void*)(intptr_t)(i + 1)));
            SUMMA_TEST_ASSERT(summa_hash_map_remove(churn, &i));
        }
        SUMMA_TEST_ASSERT_EQ(0u, summa_hash_map_length(churn));
        SUMMA_TEST_ASSERT_EQ(initial_cap, churn->capacity);
    }

    SCOPED_MAP(big, summa_hash_map_make_with_capacity(sizeof(int), 20000)) {
        for (int i = 0; i < 20000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_map_put(big, &i, (void*)(intptr_t)(i * 3)));
        }
        SUMMA_TEST_ASSERT_EQ(20000u, summa_hash_map_length(big));
        for (int i = 0; i < 20000; i++) {
            void* out = nullptr;
            SUMMA_TEST_ASSERT(summa_hash_map_get(big, &i, &out));
            SUMMA_TEST_ASSERT_EQ((void*)(intptr_t)(i * 3), out);
        }
        for (int i = 0; i < 10000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_map_remove(big, &i));
        }
        SUMMA_TEST_ASSERT_EQ(10000u, summa_hash_map_length(big));
        for (int i = 0; i < 20000; i++) {
            void* out = nullptr;
            SUMMA_TEST_ASSERT_EQ(i >= 10000, summa_hash_map_get(big, &i, &out));
        }
    }
}

typedef struct {
    size_t count;
    long   value_sum;
    size_t stop_after;
} map_iter_ctx_t;

static bool count_map_entry(const void* key, size_t key_size, void* value, void* user_data) {
    (void)key;
    (void)key_size;
    map_iter_ctx_t* ctx = user_data;
    ctx->count++;
    ctx->value_sum += (long)(intptr_t)value;
    return ctx->stop_after == 0u || ctx->count < ctx->stop_after;
}

void test_hash_map_for_each() {
    int k1 = 1, k2 = 2, k3 = 3;
    SCOPED_INT_MAP(map) {
        summa_hash_map_put(map, &k1, (void*)(intptr_t)10);
        summa_hash_map_put(map, &k2, (void*)(intptr_t)20);
        summa_hash_map_put(map, &k3, (void*)(intptr_t)30);

        map_iter_ctx_t all = {};
        summa_hash_map_for_each(map, count_map_entry, &all);
        SUMMA_TEST_ASSERT_EQ(3u, all.count);
        SUMMA_TEST_ASSERT_EQ(60L, all.value_sum);

        map_iter_ctx_t early = {.stop_after = 2u};
        summa_hash_map_for_each(map, count_map_entry, &early);
        SUMMA_TEST_ASSERT_EQ(2u, early.count);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("hash_map", argc, argv);
    SUMMA_TEST_RUN(test_hash_map_make_empty);
    SUMMA_TEST_RUN(test_hash_map_put_new_key);
    SUMMA_TEST_RUN(test_hash_map_put_and_get_roundtrip);
    SUMMA_TEST_RUN(test_hash_map_get_missing_key);
    SUMMA_TEST_RUN(test_hash_map_put_existing_key_updates_value_and_returns_false);
    SUMMA_TEST_RUN(test_hash_map_distinct_keys_with_equal_values_both_stored);
    SUMMA_TEST_RUN(test_hash_map_contains_found);
    SUMMA_TEST_RUN(test_hash_map_contains_not_found);
    SUMMA_TEST_RUN(test_hash_map_remove_existing_key);
    SUMMA_TEST_RUN(test_hash_map_remove_missing_key_is_noop);
    SUMMA_TEST_RUN(test_hash_map_clear);
    SUMMA_TEST_RUN(test_hash_map_copy);
    SUMMA_TEST_RUN(test_hash_map_handles_hash_collisions);
    SUMMA_TEST_RUN(test_hash_map_variable_length_and_long_keys);
    SUMMA_TEST_RUN(test_hash_map_tombstones_and_scale);
    SUMMA_TEST_RUN(test_hash_map_for_each);
    return summa_test_end();
}
