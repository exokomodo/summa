#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/hash_set/hash_set.h>
#define SUMMA_HASH_SET_IMPLEMENTATION
#include <summa/hash_set/hash_set.h>

#include <stdio.h>
#include <string.h>

#define SCOPED_SET(var, init) SUMMA_TEST_SCOPED_VALUE(SummaHashSet, var, init, summa_hash_set_free)
#define SCOPED_INT_SET(var) SCOPED_SET(var, summa_hash_set_make_empty(sizeof(int)))

void test_hash_is_deterministic() {
    int           a  = 42;
    SummaHashCode h1 = summa_hash(&a, sizeof(a));
    SummaHashCode h2 = summa_hash(&a, sizeof(a));
    SUMMA_TEST_ASSERT_EQ(h1, h2);
}

void test_hash_differs_for_different_values() {
    int           a  = 42;
    int           b  = 43;
    SummaHashCode h1 = summa_hash(&a, sizeof(a));
    SummaHashCode h2 = summa_hash(&b, sizeof(b));
    SUMMA_TEST_ASSERT_NEQ(h1, h2);
}

void test_hash_set_make_empty() {
    SCOPED_INT_SET(set) {
        SUMMA_TEST_ASSERT_NOT_NULL(set);
        SUMMA_TEST_ASSERT_EQ(0u, summa_hash_set_length(set));
    }
}

void test_hash_set_make_inserts_values() {
    int   a         = 1;
    int   b         = 2;
    void* values[2] = {&a, &b};
    SCOPED_SET(set, summa_hash_set_make(values, 2, sizeof(int))) {
        SUMMA_TEST_ASSERT_NOT_NULL(set);
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_set_length(set));
    }
}

void test_hash_set_make_dedupes_equal_values() {
    int   a         = 7;
    int   b         = 7;
    void* values[2] = {&a, &b};
    SCOPED_SET(set, summa_hash_set_make(values, 2, sizeof(int))) {
        SUMMA_TEST_ASSERT_NOT_NULL(set);
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_set_length(set));
    }
}

void test_hash_set_clear() {
    int   a         = 1;
    void* values[1] = {&a};
    SCOPED_SET(set, summa_hash_set_make(values, 1, sizeof(int))) {
        summa_hash_set_clear(set);
        SUMMA_TEST_ASSERT_EQ(0u, summa_hash_set_length(set));
        SUMMA_TEST_ASSERT(!summa_hash_set_contains(set, &a));
    }
}

void test_hash_set_contains_found() {
    int   a         = 1;
    int   b         = 2;
    void* values[2] = {&a, &b};
    SCOPED_SET(set, summa_hash_set_make(values, 2, sizeof(int))) {
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, &a));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, &b));
    }
}

void test_hash_set_contains_not_found() {
    int   a         = 1;
    int   absent    = 99;
    void* values[1] = {&a};
    SCOPED_SET(set, summa_hash_set_make(values, 1, sizeof(int))) {
        SUMMA_TEST_ASSERT(!summa_hash_set_contains(set, &absent));
    }
}

void test_hash_set_add_new_element() {
    SCOPED_INT_SET(set) {
        int a = 5;
        SUMMA_TEST_ASSERT(summa_hash_set_add(set, &a));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_set_length(set));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, &a));
    }
}

void test_hash_set_add_duplicate_is_noop() {
    SCOPED_INT_SET(set) {
        int a = 5;
        SUMMA_TEST_ASSERT(summa_hash_set_add(set, &a));
        SUMMA_TEST_ASSERT(!summa_hash_set_add(set, &a));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_set_length(set));
    }
}

void test_hash_set_remove_existing_element() {
    int   a         = 1;
    int   b         = 2;
    void* values[2] = {&a, &b};
    SCOPED_SET(set, summa_hash_set_make(values, 2, sizeof(int))) {
        SUMMA_TEST_ASSERT(summa_hash_set_remove(set, &a));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_set_length(set));
        SUMMA_TEST_ASSERT(!summa_hash_set_contains(set, &a));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, &b));
    }
}

void test_hash_set_remove_missing_element_is_noop() {
    int   a         = 1;
    int   absent    = 99;
    void* values[1] = {&a};
    SCOPED_SET(set, summa_hash_set_make(values, 1, sizeof(int))) {
        SUMMA_TEST_ASSERT(!summa_hash_set_remove(set, &absent));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_set_length(set));
    }
}

void test_hash_set_copy() {
    int   a         = 1;
    int   b         = 2;
    void* values[2] = {&a, &b};
    SCOPED_SET(src, summa_hash_set_make(values, 2, sizeof(int)))
    SCOPED_INT_SET(dest) {
        summa_hash_set_copy(dest, src);
        SUMMA_TEST_ASSERT_EQ(summa_hash_set_length(src), summa_hash_set_length(dest));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(dest, &a));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(dest, &b));

        summa_hash_set_copy(dest, dest);
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_set_length(dest));
    }
}

void test_hash_set_handles_hash_collisions() {
    /* Deterministic djb2 collision: 33 * 'B' + '!' == 2211 == 33 * 'A' + 'B'. */
    const char k1[2] = {'B', '!'};
    const char k2[2] = {'A', 'B'};
    SUMMA_TEST_ASSERT_EQ(summa_hash(k1, 2), summa_hash(k2, 2));

    SCOPED_SET(set, summa_hash_set_make_empty(2)) {
        SUMMA_TEST_ASSERT(summa_hash_set_add(set, k1));
        SUMMA_TEST_ASSERT(summa_hash_set_add(set, k2));
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_set_length(set));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, k1));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, k2));

        SUMMA_TEST_ASSERT(summa_hash_set_remove(set, k1));
        SUMMA_TEST_ASSERT_EQ(1u, summa_hash_set_length(set));
        SUMMA_TEST_ASSERT(!summa_hash_set_contains(set, k1));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, k2));

        SUMMA_TEST_ASSERT(summa_hash_set_add(set, k1));
        SUMMA_TEST_ASSERT_EQ(2u, summa_hash_set_length(set));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, k1));
        SUMMA_TEST_ASSERT(summa_hash_set_contains(set, k2));
    }
}

void test_hash_set_variable_length_and_long_keys() {
    const char* short_k = "foo";
    const char* pref_k  = "foobar";
    const char* long1   = "this-is-a-heap-stored-key-longer-than-16-bytes-A";
    const char* long2   = "this-is-a-heap-stored-key-longer-than-16-bytes-B";

    SCOPED_SET(set, summa_hash_set_make_empty(0))
    SCOPED_SET(copy, summa_hash_set_make_empty(0)) {
        SUMMA_TEST_ASSERT(summa_hash_set_add_n(set, nullptr, 0));
        SUMMA_TEST_ASSERT(!summa_hash_set_add_n(set, "", 0));
        SUMMA_TEST_ASSERT(summa_hash_set_contains_n(set, "", 0));

        SUMMA_TEST_ASSERT(summa_hash_set_add_n(set, short_k, strlen(short_k)));
        SUMMA_TEST_ASSERT(summa_hash_set_add_n(set, pref_k, strlen(pref_k)));
        SUMMA_TEST_ASSERT(summa_hash_set_add_n(set, long1, strlen(long1)));
        SUMMA_TEST_ASSERT(summa_hash_set_add_n(set, long2, strlen(long2)));
        SUMMA_TEST_ASSERT_EQ(5u, summa_hash_set_length(set));

        summa_hash_set_copy(copy, set);
        SUMMA_TEST_ASSERT(summa_hash_set_remove_n(set, long1, strlen(long1)));
        SUMMA_TEST_ASSERT(!summa_hash_set_contains_n(set, long1, strlen(long1)));
        SUMMA_TEST_ASSERT(summa_hash_set_contains_n(copy, long1, strlen(long1)));
        SUMMA_TEST_ASSERT(summa_hash_set_contains_n(copy, long2, strlen(long2)));
    }
}

void test_hash_set_tombstones_and_scale() {
    SCOPED_INT_SET(churn) {
        const size_t initial_cap = churn->capacity;
        for (int i = 0; i < 5000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_set_add(churn, &i));
            SUMMA_TEST_ASSERT(summa_hash_set_remove(churn, &i));
        }
        SUMMA_TEST_ASSERT_EQ(0u, summa_hash_set_length(churn));
        SUMMA_TEST_ASSERT_EQ(initial_cap, churn->capacity);
    }

    SCOPED_SET(big, summa_hash_set_make_with_capacity(sizeof(int), 20000)) {
        for (int i = 0; i < 20000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_set_add(big, &i));
        }
        SUMMA_TEST_ASSERT_EQ(20000u, summa_hash_set_length(big));
        for (int i = 0; i < 20000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_set_contains(big, &i));
        }
        for (int i = 0; i < 10000; i++) {
            SUMMA_TEST_ASSERT(summa_hash_set_remove(big, &i));
        }
        SUMMA_TEST_ASSERT_EQ(10000u, summa_hash_set_length(big));
        for (int i = 0; i < 20000; i++) {
            SUMMA_TEST_ASSERT_EQ(i >= 10000, summa_hash_set_contains(big, &i));
        }
    }
}

typedef struct {
    size_t count;
    int    sum;
    size_t stop_after;
} set_iter_ctx_t;

static bool count_int_set_entry(const void* element, size_t element_size, void* user_data) {
    (void)element_size;
    set_iter_ctx_t* ctx = user_data;
    int             val = 0;
    memcpy(&val, element, sizeof(val));
    ctx->count++;
    ctx->sum += val;
    return ctx->stop_after == 0u || ctx->count < ctx->stop_after;
}

void test_hash_set_for_each() {
    int   a = 10, b = 20, c = 30;
    void* vals[3] = {&a, &b, &c};
    SCOPED_SET(set, summa_hash_set_make(vals, 3, sizeof(int))) {
        set_iter_ctx_t all = {};
        summa_hash_set_for_each(set, count_int_set_entry, &all);
        SUMMA_TEST_ASSERT_EQ(3u, all.count);
        SUMMA_TEST_ASSERT_EQ(60, all.sum);

        set_iter_ctx_t early = {.stop_after = 2u};
        summa_hash_set_for_each(set, count_int_set_entry, &early);
        SUMMA_TEST_ASSERT_EQ(2u, early.count);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("hash_set", argc, argv);
    SUMMA_TEST_RUN(test_hash_is_deterministic);
    SUMMA_TEST_RUN(test_hash_differs_for_different_values);
    SUMMA_TEST_RUN(test_hash_set_make_empty);
    SUMMA_TEST_RUN(test_hash_set_make_inserts_values);
    SUMMA_TEST_RUN(test_hash_set_make_dedupes_equal_values);
    SUMMA_TEST_RUN(test_hash_set_contains_found);
    SUMMA_TEST_RUN(test_hash_set_contains_not_found);
    SUMMA_TEST_RUN(test_hash_set_add_new_element);
    SUMMA_TEST_RUN(test_hash_set_add_duplicate_is_noop);
    SUMMA_TEST_RUN(test_hash_set_remove_existing_element);
    SUMMA_TEST_RUN(test_hash_set_remove_missing_element_is_noop);
    SUMMA_TEST_RUN(test_hash_set_clear);
    SUMMA_TEST_RUN(test_hash_set_copy);
    SUMMA_TEST_RUN(test_hash_set_handles_hash_collisions);
    SUMMA_TEST_RUN(test_hash_set_variable_length_and_long_keys);
    SUMMA_TEST_RUN(test_hash_set_tombstones_and_scale);
    SUMMA_TEST_RUN(test_hash_set_for_each);
    return summa_test_end();
}
