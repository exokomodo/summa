#define SUMMA_CRON_IMPLEMENTATION
#include <summa/cron/cron.h>
#include <summa/cron/cron.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static int64_t must_iso(const char* s) {
    int64_t ts = 0;
    SUMMA_TEST_ASSERT(summa_cron_parse_iso8601(s, strlen(s), &ts));
    return ts;
}

static void assert_iso_eq(int64_t ts, const char* expected) {
    char   buf[64];
    size_t n = summa_cron_format_iso8601(ts, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_INT((int)strlen(expected), (int)n);
    SUMMA_TEST_ASSERT_EQ_STR(expected, buf);
}

void test_cron_parse_macros_and_errors(void) {
    SummaCronExpr ce = {0};

    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("@daily", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-15T00:00:00Z")));
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-15T00:01:00Z")));

    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("@weekly", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-14T00:00:00Z"))); /* Sunday */
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-15T00:00:00Z")));

    const char* s6 = "*/15 0 9 * * MON-FRI";
    SUMMA_TEST_ASSERT(summa_cron_parse_ex(s6, strlen(s6), false, &ce) == SUMMA_CRON_ERR_SYNTAX);
    SUMMA_TEST_ASSERT(summa_cron_parse_ex(s6, strlen(s6), true, &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-15T09:00:30Z")));
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-15T09:00:31Z")));

    /* Named months & DOW 5-7 wraparound (Fri, Sat, Sun). */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 12 * JAN,JUN 5-7", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-12T12:00:00Z")));  /* Fri */
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-13T12:00:00Z")));  /* Sat */
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-14T12:00:00Z")));  /* Sun */
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-15T12:00:00Z"))); /* Mon */

    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("60 0 * * *", &ce) == SUMMA_CRON_ERR_RANGE);
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 24 * * *", &ce) == SUMMA_CRON_ERR_RANGE);
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("@nope", &ce) == SUMMA_CRON_ERR_SYNTAX);
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 0 1 1", &ce) == SUMMA_CRON_ERR_SYNTAX);
}

void test_cron_special_dom_dow_and_posix_or(void) {
    SummaCronExpr ce = {0};

    /* DOM L: Feb 28 in non-leap 2026, Feb 29 in leap 2024. */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 8 L 2 *", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2024-02-29T08:00:00Z")));
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-02-28T08:00:00Z")));
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2024-02-28T08:00:00Z")));

    /* Last Friday of June 2026 is June 26. */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 17 * 6 FRIL", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-26T17:00:00Z")));
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-19T17:00:00Z")));

    /* 3rd Friday of June 2026 is June 19. */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 10 * 6 FRI#3", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-19T10:00:00Z")));
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-12T10:00:00Z")));

    /* POSIX Vixie-cron OR rule when both DOM and DOW are restricted. */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 0 13 * FRI", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-13T00:00:00Z"))); /* Sat 13th */
    SUMMA_TEST_ASSERT(summa_cron_matches_unix(&ce, must_iso("2026-06-12T00:00:00Z"))); /* Fri 12th */
    SUMMA_TEST_ASSERT(!summa_cron_matches_unix(&ce, must_iso("2026-06-14T00:00:00Z")));
}

void test_cron_calendar_jump_leap_and_iso(void) {
    SummaCronExpr ce   = {0};
    int64_t       next = 0;
    int64_t       prev = 0;

    /* 2096-02-29 -> 2104-02-29 (skips non-leap century year 2100). */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 0 29 2 *", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_next(&ce, must_iso("2096-02-29T00:00:00Z"), &next) == SUMMA_CRON_OK);
    assert_iso_eq(next, "2104-02-29T00:00:00Z");
    SUMMA_TEST_ASSERT(summa_cron_prev(&ce, next, &prev) == SUMMA_CRON_OK);
    assert_iso_eq(prev, "2096-02-29T00:00:00Z");

    /* Impossible date returns NO_MATCH cleanly. */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("0 0 30 2 *", &ce) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT(summa_cron_next(&ce, must_iso("2026-01-01T00:00:00Z"), &next) == SUMMA_CRON_ERR_NO_MATCH);

    /* next_n & pre-1970 Euclidean floor division. */
    SUMMA_TEST_ASSERT(summa_cron_parse_cstr("@hourly", &ce) == SUMMA_CRON_OK);
    int64_t arr[3] = {0};
    size_t  got    = 0u;
    SUMMA_TEST_ASSERT(summa_cron_next_n(&ce, must_iso("2026-01-01T22:30:00Z"), arr, 3u, &got) == SUMMA_CRON_OK);
    SUMMA_TEST_ASSERT_EQ_INT(3, (int)got);
    assert_iso_eq(arr[0], "2026-01-01T23:00:00Z");
    assert_iso_eq(arr[1], "2026-01-02T00:00:00Z");
    assert_iso_eq(arr[2], "2026-01-02T01:00:00Z");

    SummaCronDateTime pre = summa_cron_datetime_from_unix(-1);
    SUMMA_TEST_ASSERT(pre.year == 1969 && pre.month == 12 && pre.day == 31 && pre.hour == 23 && pre.minute == 59 &&
                      pre.second == 59 && pre.weekday == 3);
}

int main(int argc, char** argv) {
    summa_test_begin("cron", argc, argv);
    SUMMA_TEST_RUN(test_cron_parse_macros_and_errors);
    SUMMA_TEST_RUN(test_cron_special_dom_dow_and_posix_or);
    SUMMA_TEST_RUN(test_cron_calendar_jump_leap_and_iso);
    return summa_test_end();
}
