#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_UUID_IMPLEMENTATION

#include <summa/uuid/uuid.h>
#include <summa/uuid/uuid.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef SummaUuid* ScopedUuidBuf;
static void        free_scoped_uuid_buf(ScopedUuidBuf p) {
    free(p);
}
#define SCOPED_UUID_BUF(var, count) \
    SUMMA_TEST_SCOPED_VALUE(ScopedUuidBuf, var, (SummaUuid*)calloc((count), sizeof(SummaUuid)), free_scoped_uuid_buf)

typedef SummaUlid* ScopedUlidBuf;
static void        free_scoped_ulid_buf(ScopedUlidBuf p) {
    free(p);
}
#define SCOPED_ULID_BUF(var, count) \
    SUMMA_TEST_SCOPED_VALUE(ScopedUlidBuf, var, (SummaUlid*)calloc((count), sizeof(SummaUlid)), free_scoped_ulid_buf)

static int cmp_uuid_qsort(const void* a, const void* b) {
    return summa_uuid_cmp(*(const SummaUuid*)a, *(const SummaUuid*)b);
}

static int cmp_ulid_qsort(const void* a, const void* b) {
    return summa_ulid_cmp(*(const SummaUlid*)a, *(const SummaUlid*)b);
}

typedef struct {
    SummaUuid* out;
    size_t     count;
    bool       ok;
} UuidThreadArg;

static void* uuid_v7_worker(void* arg) {
    UuidThreadArg* w = (UuidThreadArg*)arg;
    w->ok            = true;
    for (size_t i = 0u; i < w->count; ++i) {
        if (!summa_uuid_v7(&w->out[i])) {
            w->ok = false;
            return nullptr;
        }
        if (i > 0u && summa_uuid_cmp(w->out[i - 1u], w->out[i]) >= 0) {
            w->ok = false;
            return nullptr;
        }
    }
    return nullptr;
}

typedef struct {
    SummaUlid* out;
    size_t     count;
    bool       ok;
} UlidThreadArg;

static void* ulid_worker(void* arg) {
    UlidThreadArg* w = (UlidThreadArg*)arg;
    w->ok            = true;
    for (size_t i = 0u; i < w->count; ++i) {
        if (!summa_ulid_new(&w->out[i])) {
            w->ok = false;
            return nullptr;
        }
        if (i > 0u && summa_ulid_cmp(w->out[i - 1u], w->out[i]) >= 0) {
            w->ok = false;
            return nullptr;
        }
    }
    return nullptr;
}

void test_uuid_constants_and_v5_rfc9562(void) {
    SUMMA_TEST_ASSERT(summa_uuid_is_nil(SUMMA_UUID_NIL));
    SUMMA_TEST_ASSERT(!summa_uuid_is_max(SUMMA_UUID_NIL));
    SUMMA_TEST_ASSERT(summa_uuid_is_max(SUMMA_UUID_MAX));
    SUMMA_TEST_ASSERT(!summa_uuid_is_nil(SUMMA_UUID_MAX));
    SUMMA_TEST_ASSERT(summa_uuid_cmp(SUMMA_UUID_NIL, SUMMA_UUID_MAX) < 0);
    SUMMA_TEST_ASSERT(summa_uuid_cmp(SUMMA_UUID_MAX, SUMMA_UUID_NIL) > 0);
    SUMMA_TEST_ASSERT(summa_uuid_cmp(SUMMA_UUID_NIL, SUMMA_UUID_NIL) == 0);

    char buf[SUMMA_UUID_STR_BUF_SIZE];
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(SUMMA_UUID_NIL, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("00000000-0000-0000-0000-000000000000", buf);
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(SUMMA_UUID_MAX, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("ffffffff-ffff-ffff-ffff-ffffffffffff", buf);

    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(SUMMA_UUID_NS_DNS, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("6ba7b810-9dad-11d1-80b4-00c04fd430c8", buf);
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(SUMMA_UUID_NS_URL, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("6ba7b811-9dad-11d1-80b4-00c04fd430c8", buf);
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(SUMMA_UUID_NS_OID, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("6ba7b812-9dad-11d1-80b4-00c04fd430c8", buf);
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(SUMMA_UUID_NS_X500, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("6ba7b814-9dad-11d1-80b4-00c04fd430c8", buf);

    /* RFC 9562 Appendix A.4 exact test vector: DNS + "www.example.com" */
    SummaUuid u = {0};
    SUMMA_TEST_ASSERT(summa_uuid_v5(SUMMA_UUID_NS_DNS, "www.example.com", 15u, &u));
    SUMMA_TEST_ASSERT_EQ(5u, summa_uuid_version(u));
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_RFC9562, summa_uuid_variant(u));
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(u, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("2ed6657d-e927-568b-95e1-2665a8aea6a2", buf);

    /* NS_URL + "https://example.com/foo" verified against Python uuid.uuid5 */
    const char* url = "https://example.com/foo";
    SUMMA_TEST_ASSERT(summa_uuid_v5(SUMMA_UUID_NS_URL, url, strlen(url), &u));
    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(u, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("acf3fc70-1ffe-5b84-93ca-f0303f606193", buf);

    /* Empty name (nullptr with 0 length vs empty string) & invalid args */
    SummaUuid e1 = {0}, e2 = {0};
    SUMMA_TEST_ASSERT(summa_uuid_v5(SUMMA_UUID_NS_DNS, nullptr, 0u, &e1));
    SUMMA_TEST_ASSERT(summa_uuid_v5(SUMMA_UUID_NS_DNS, "", 0u, &e2));
    SUMMA_TEST_ASSERT(summa_uuid_eq(e1, e2));
    SUMMA_TEST_ASSERT(!summa_uuid_v5(SUMMA_UUID_NS_DNS, nullptr, 3u, &e1));
    SUMMA_TEST_ASSERT(!summa_uuid_v5(SUMMA_UUID_NS_DNS, "", 0u, nullptr));
}

void test_uuid_v4(void) {
    SUMMA_TEST_ASSERT(!summa_uuid_v4(nullptr));

    enum {
        N = 256
    };
    SummaUuid ids[N];
    for (size_t i = 0u; i < N; ++i) {
        SUMMA_TEST_ASSERT(summa_uuid_v4(&ids[i]));
        SUMMA_TEST_ASSERT_EQ(4u, summa_uuid_version(ids[i]));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_RFC9562, summa_uuid_variant(ids[i]));

        int64_t ts_out = 0;
        SUMMA_TEST_ASSERT(!summa_uuid_v7_timestamp_ms(ids[i], &ts_out));

        char      buf[SUMMA_UUID_STR_BUF_SIZE];
        SummaUuid parsed = {0};
        SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(ids[i], buf, sizeof(buf)));
        SUMMA_TEST_ASSERT(summa_uuid_parse_cstr(buf, &parsed));
        SUMMA_TEST_ASSERT(summa_uuid_eq(ids[i], parsed));

        for (size_t j = 0u; j < i; ++j)
            SUMMA_TEST_ASSERT(!summa_uuid_eq(ids[i], ids[j]));
    }
}

void test_uuid_v7_monotonic_rollover_and_threads(void) {
    /* Deterministic generator: force 12-bit rand_a rollover (> 4096 same-ms IDs) */
    SummaUuidV7Gen gen;
    summa_uuid_v7_gen_init(&gen);

    const int64_t base_ts = INT64_C(1734500000000);
    SummaUuid     prev    = {0};
    char          prev_str[SUMMA_UUID_STR_BUF_SIZE];
    int64_t       prev_ext_ts = 0;

    for (size_t i = 0u; i < 5000u; ++i) {
        SummaUuid cur = {0};
        SUMMA_TEST_ASSERT(summa_uuid_v7_gen_next(&gen, base_ts, &cur));
        SUMMA_TEST_ASSERT_EQ(7u, summa_uuid_version(cur));
        SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_RFC9562, summa_uuid_variant(cur));

        int64_t ext_ts = -1;
        SUMMA_TEST_ASSERT(summa_uuid_v7_timestamp_ms(cur, &ext_ts));

        char cur_str[SUMMA_UUID_STR_BUF_SIZE];
        SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(cur, cur_str, sizeof(cur_str)));

        if (i > 0u) {
            SUMMA_TEST_ASSERT(summa_uuid_cmp(prev, cur) < 0);
            SUMMA_TEST_ASSERT(strcmp(prev_str, cur_str) < 0);
            SUMMA_TEST_ASSERT(ext_ts >= prev_ext_ts);
        }
        prev        = cur;
        prev_ext_ts = ext_ts;
        memcpy(prev_str, cur_str, sizeof(cur_str));
    }
    /* Initial rand_a top bit is 0 (<= 2047), so 5000 calls must roll over into base_ts + 1. */
    SUMMA_TEST_ASSERT(prev_ext_ts > base_ts);

    /* Backward clock skew must still preserve strict monotonicity */
    SummaUuid skew = {0};
    SUMMA_TEST_ASSERT(summa_uuid_v7_gen_next(&gen, base_ts - 5000, &skew));
    SUMMA_TEST_ASSERT(summa_uuid_cmp(prev, skew) < 0);
    int64_t skew_ts = 0;
    SUMMA_TEST_ASSERT(summa_uuid_v7_timestamp_ms(skew, &skew_ts));
    SUMMA_TEST_ASSERT(skew_ts >= prev_ext_ts);

    /* Max timestamp overflow protection */
    summa_uuid_v7_gen_init(&gen);
    SUMMA_TEST_ASSERT(summa_uuid_v7_gen_next(&gen, SUMMA_UUID_MAX_TS_MS, &prev));
    gen.last_seq = 0x0FFEu;
    SUMMA_TEST_ASSERT(summa_uuid_v7_gen_next(&gen, SUMMA_UUID_MAX_TS_MS, &prev));
    SUMMA_TEST_ASSERT(!summa_uuid_v7_gen_next(&gen, SUMMA_UUID_MAX_TS_MS, &prev));

    /* Stateless v7_at bounds */
    SummaUuid at = {0};
    SUMMA_TEST_ASSERT(!summa_uuid_v7_at(-1, &at));
    SUMMA_TEST_ASSERT(!summa_uuid_v7_at(SUMMA_UUID_MAX_TS_MS + 1, &at));
    SUMMA_TEST_ASSERT(!summa_uuid_v7_at(0, nullptr));
    SUMMA_TEST_ASSERT(summa_uuid_v7_at(0, &at));
    SUMMA_TEST_ASSERT(summa_uuid_v7_timestamp_ms(at, &skew_ts) && skew_ts == 0);
    SUMMA_TEST_ASSERT(summa_uuid_v7_at(SUMMA_UUID_MAX_TS_MS, &at));
    SUMMA_TEST_ASSERT(summa_uuid_v7_timestamp_ms(at, &skew_ts) && skew_ts == SUMMA_UUID_MAX_TS_MS);

    /* Multi-threaded global monotonic summa_uuid_v7 */
    enum {
        THREADS    = 4,
        PER_THREAD = 500,
        TOTAL      = THREADS * PER_THREAD
    };
    SCOPED_UUID_BUF(all, TOTAL) {
        SUMMA_TEST_ASSERT(all != nullptr);
        pthread_t     tids[THREADS];
        UuidThreadArg args[THREADS];
        for (size_t t = 0u; t < THREADS; ++t) {
            args[t] = (UuidThreadArg){.out = all + t * PER_THREAD, .count = PER_THREAD, .ok = false};
            SUMMA_TEST_ASSERT_EQ(0, pthread_create(&tids[t], nullptr, uuid_v7_worker, &args[t]));
        }
        for (size_t t = 0u; t < THREADS; ++t) {
            SUMMA_TEST_ASSERT_EQ(0, pthread_join(tids[t], nullptr));
            SUMMA_TEST_ASSERT(args[t].ok);
        }
        qsort(all, TOTAL, sizeof(SummaUuid), cmp_uuid_qsort);
        for (size_t i = 1u; i < TOTAL; ++i)
            SUMMA_TEST_ASSERT(summa_uuid_cmp(all[i - 1u], all[i]) < 0);
    }
}

void test_uuid_format_and_parse(void) {
    SummaUuid u = {0};
    SUMMA_TEST_ASSERT(summa_uuid_v5(SUMMA_UUID_NS_DNS, "www.example.com", 15u, &u));

    char lower[SUMMA_UUID_STR_BUF_SIZE];
    char upper[SUMMA_UUID_STR_BUF_SIZE];
    char compact[SUMMA_UUID_COMPACT_BUF_SIZE];
    char urn[SUMMA_UUID_URN_BUF_SIZE];

    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format(u, lower, sizeof(lower)));
    SUMMA_TEST_ASSERT_EQ_STR("2ed6657d-e927-568b-95e1-2665a8aea6a2", lower);

    SUMMA_TEST_ASSERT_EQ(36u, summa_uuid_format_upper(u, upper, sizeof(upper)));
    SUMMA_TEST_ASSERT_EQ_STR("2ED6657D-E927-568B-95E1-2665A8AEA6A2", upper);

    SUMMA_TEST_ASSERT_EQ(32u, summa_uuid_format_compact(u, compact, sizeof(compact)));
    SUMMA_TEST_ASSERT_EQ_STR("2ed6657de927568b95e12665a8aea6a2", compact);

    SUMMA_TEST_ASSERT_EQ(45u, summa_uuid_format_urn(u, urn, sizeof(urn)));
    SUMMA_TEST_ASSERT_EQ_STR("urn:uuid:2ed6657d-e927-568b-95e1-2665a8aea6a2", urn);

    /* Too-small buffers return 0 */
    SUMMA_TEST_ASSERT_EQ(0u, summa_uuid_format(u, lower, 36u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_uuid_format_upper(u, upper, 36u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_uuid_format_compact(u, compact, 32u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_uuid_format_urn(u, urn, 45u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_uuid_format(u, nullptr, 64u));

    /* All valid forms parse back identically */
    SummaUuid p = {0};
    SUMMA_TEST_ASSERT(summa_uuid_parse_cstr(upper, &p) && summa_uuid_eq(u, p));
    SUMMA_TEST_ASSERT(summa_uuid_parse_cstr(compact, &p) && summa_uuid_eq(u, p));
    SUMMA_TEST_ASSERT(summa_uuid_parse_cstr(urn, &p) && summa_uuid_eq(u, p));
    SUMMA_TEST_ASSERT(summa_uuid_parse_cstr("URN:UUID:2ED6657D-E927-568B-95E1-2665A8AEA6A2", &p) &&
                      summa_uuid_eq(u, p));
    SUMMA_TEST_ASSERT(summa_uuid_parse_cstr("{2ed6657d-e927-568b-95e1-2665a8aea6a2}", &p) && summa_uuid_eq(u, p));

    /* Variants check */
    SummaUuid v = SUMMA_UUID_NIL;
    v.bytes[8]  = 0x00u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_NCS, summa_uuid_variant(v));
    v.bytes[8] = 0x80u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_RFC9562, summa_uuid_variant(v));
    v.bytes[8] = 0xC0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_MICROSOFT, summa_uuid_variant(v));
    v.bytes[8] = 0xE0u;
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_VARIANT_FUTURE, summa_uuid_variant(v));

    /* Invalid inputs rejected */
    SUMMA_TEST_ASSERT(!summa_uuid_parse(nullptr, 36u, &p));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("2ed6657d-e927-568b-95e1-2665a8aea6a2", nullptr));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("", &p));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("2ed6657de927-568b-95e1-2665a8aea6a2", &p));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("2ed6657d-e927-568b-95e1-2665a8aea6az", &p));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("2ed6657d_e927-568b-95e1-2665a8aea6a2", &p));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("{2ed6657d-e927-568b-95e1-2665a8aea6a2]", &p));
    SUMMA_TEST_ASSERT(!summa_uuid_parse_cstr("urn:oids:2ed6657d-e927-568b-95e1-2665a8aea6a2", &p));
    const char embedded_nul[] = "2ed6657d\0e927-568b-95e1-2665a8aea6a2";
    SUMMA_TEST_ASSERT(!summa_uuid_parse(embedded_nul, 36u, &p));
}

void test_ulid_vectors_monotonic_and_interop(void) {
    char      buf[SUMMA_ULID_STR_BUF_SIZE];
    SummaUlid u = {0};

    /* Exact ULID spec vector: ts = 1469918176385, zero randomness */
    SUMMA_TEST_ASSERT(summa_ulid_parse_cstr("01ARYZ6S410000000000000000", &u));
    SUMMA_TEST_ASSERT_EQ(INT64_C(1469918176385), summa_ulid_timestamp_ms(u));
    SUMMA_TEST_ASSERT_EQ(26u, summa_ulid_format(u, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("01ARYZ6S410000000000000000", buf);

    /* Nil / Max / Max-ts-zero-rand ULID vectors */
    SummaUlid zero = {0};
    SUMMA_TEST_ASSERT_EQ(26u, summa_ulid_format(zero, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("00000000000000000000000000", buf);

    SummaUlid max_u;
    memset(max_u.bytes, 0xFF, sizeof(max_u.bytes));
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_MAX_TS_MS, summa_ulid_timestamp_ms(max_u));
    SUMMA_TEST_ASSERT_EQ(26u, summa_ulid_format(max_u, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("7ZZZZZZZZZZZZZZZZZZZZZZZZZ", buf);

    SummaUlid parsed_max = {0};
    SUMMA_TEST_ASSERT(summa_ulid_parse_cstr("7ZZZZZZZZZ0000000000000000", &parsed_max));
    SUMMA_TEST_ASSERT_EQ(SUMMA_UUID_MAX_TS_MS, summa_ulid_timestamp_ms(parsed_max));

    /* Crockford Base32 aliases (i/I/l/L -> 1, o/O -> 0, lowercase) */
    SummaUlid alias = {0};
    SUMMA_TEST_ASSERT(summa_ulid_parse_cstr("o1aryz6s4i00000000000000Ol", &alias));
    SUMMA_TEST_ASSERT_EQ(26u, summa_ulid_format(alias, buf, sizeof(buf)));
    SUMMA_TEST_ASSERT_EQ_STR("01ARYZ6S410000000000000001", buf);

    /* Rejection of 'U'/'u', bad length, 128-bit overflow, nullptr */
    SUMMA_TEST_ASSERT(!summa_ulid_parse_cstr("01ARYZ6S4U0000000000000000", &u));
    SUMMA_TEST_ASSERT(!summa_ulid_parse_cstr("01aryz6s4u0000000000000000", &u));
    SUMMA_TEST_ASSERT(!summa_ulid_parse_cstr("01ARYZ6S41000000000000000", &u));
    SUMMA_TEST_ASSERT(!summa_ulid_parse_cstr("01ARYZ6S4100000000000000000", &u));
    SUMMA_TEST_ASSERT(!summa_ulid_parse_cstr("80000000000000000000000000", &u));
    SUMMA_TEST_ASSERT(!summa_ulid_parse_cstr("ZZZZZZZZZZZZZZZZZZZZZZZZZZ", &u));
    SUMMA_TEST_ASSERT(!summa_ulid_parse(nullptr, 26u, &u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_ulid_format(u, buf, 26u));

    /* Monotonic SummaUlidGen within same millisecond + skew + forced 80-bit rollover */
    SummaUlidGen gen;
    summa_ulid_gen_init(&gen);
    const int64_t ts   = INT64_C(1734500000123);
    SummaUlid     prev = {0};
    char          prev_str[SUMMA_ULID_STR_BUF_SIZE];
    for (size_t i = 0u; i < 1000u; ++i) {
        SummaUlid cur = {0};
        SUMMA_TEST_ASSERT(summa_ulid_gen_next(&gen, ts, &cur));
        char cur_str[SUMMA_ULID_STR_BUF_SIZE];
        SUMMA_TEST_ASSERT_EQ(26u, summa_ulid_format(cur, cur_str, sizeof(cur_str)));
        if (i > 0u) {
            SUMMA_TEST_ASSERT(summa_ulid_cmp(prev, cur) < 0);
            SUMMA_TEST_ASSERT(strcmp(prev_str, cur_str) < 0);
        }
        prev = cur;
        memcpy(prev_str, cur_str, sizeof(cur_str));
    }

    /* Forced 80-bit rollover advances timestamp cleanly */
    memset(gen.last_rand, 0xFF, sizeof(gen.last_rand));
    SUMMA_TEST_ASSERT(summa_ulid_gen_next(&gen, ts - 100, &u));
    SUMMA_TEST_ASSERT_EQ(ts + 1, summa_ulid_timestamp_ms(u));
    SUMMA_TEST_ASSERT(summa_ulid_cmp(prev, u) < 0);

    /* Overflow at MAX_TS_MS returns false */
    gen.last_ts_ms = SUMMA_UUID_MAX_TS_MS;
    memset(gen.last_rand, 0xFF, sizeof(gen.last_rand));
    SUMMA_TEST_ASSERT(!summa_ulid_gen_next(&gen, SUMMA_UUID_MAX_TS_MS, &u));

    /* Multi-threaded global monotonic summa_ulid_new */
    enum {
        THREADS    = 4,
        PER_THREAD = 500,
        TOTAL      = THREADS * PER_THREAD
    };
    SCOPED_ULID_BUF(all, TOTAL) {
        SUMMA_TEST_ASSERT(all != nullptr);
        pthread_t     tids[THREADS];
        UlidThreadArg args[THREADS];
        for (size_t t = 0u; t < THREADS; ++t) {
            args[t] = (UlidThreadArg){.out = all + t * PER_THREAD, .count = PER_THREAD, .ok = false};
            SUMMA_TEST_ASSERT_EQ(0, pthread_create(&tids[t], nullptr, ulid_worker, &args[t]));
        }
        for (size_t t = 0u; t < THREADS; ++t) {
            SUMMA_TEST_ASSERT_EQ(0, pthread_join(tids[t], nullptr));
            SUMMA_TEST_ASSERT(args[t].ok);
        }
        qsort(all, TOTAL, sizeof(SummaUlid), cmp_ulid_qsort);
        for (size_t i = 1u; i < TOTAL; ++i)
            SUMMA_TEST_ASSERT(summa_ulid_cmp(all[i - 1u], all[i]) < 0);
    }

    /* Lossless ULID <-> UUID conversion */
    SummaUlid ul_orig = {0};
    SUMMA_TEST_ASSERT(summa_ulid_new_at(ts, &ul_orig));
    SummaUuid uu      = summa_ulid_to_uuid(ul_orig);
    SummaUlid ul_back = summa_uuid_to_ulid(uu);
    SUMMA_TEST_ASSERT(summa_ulid_eq(ul_orig, ul_back));
}

int main(int argc, char** argv) {
    summa_test_begin("uuid", argc, argv);
    SUMMA_TEST_RUN(test_uuid_constants_and_v5_rfc9562);
    SUMMA_TEST_RUN(test_uuid_v4);
    SUMMA_TEST_RUN(test_uuid_v7_monotonic_rollover_and_threads);
    SUMMA_TEST_RUN(test_uuid_format_and_parse);
    SUMMA_TEST_RUN(test_ulid_vectors_monotonic_and_interop);
    return summa_test_end();
}
