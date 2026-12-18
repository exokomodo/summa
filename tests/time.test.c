#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION

#include <summa/time/time.h>
#include <summa/time/time.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <string.h>

void test_calendar_math_and_leap_years(void) {
    SUMMA_TEST_ASSERT(!summa_time_is_leap_year(1900));
    SUMMA_TEST_ASSERT(summa_time_is_leap_year(2000));
    SUMMA_TEST_ASSERT(summa_time_is_leap_year(2024));
    SUMMA_TEST_ASSERT(!summa_time_is_leap_year(2025));
    SUMMA_TEST_ASSERT(!summa_time_is_leap_year(2100));

    SUMMA_TEST_ASSERT(summa_time_days_in_month(2000, 2u) == 29u);
    SUMMA_TEST_ASSERT(summa_time_days_in_month(1900, 2u) == 28u);
    SUMMA_TEST_ASSERT(summa_time_days_in_month(2024, 2u) == 29u);
    SUMMA_TEST_ASSERT(summa_time_days_in_month(2025, 2u) == 28u);
    SUMMA_TEST_ASSERT(summa_time_days_in_month(2025, 0u) == 0u);
    SUMMA_TEST_ASSERT(summa_time_days_in_month(2025, 13u) == 0u);

    /* Known anchor epochs: 1970-01-01 (Thu = 4) and 1969-12-31 (Wed = 3). */
    SUMMA_TEST_ASSERT(summa_time_days_from_civil(1970, 1u, 1u) == 0);
    SUMMA_TEST_ASSERT(summa_time_weekday_from_days(0) == 4u);
    SUMMA_TEST_ASSERT(summa_time_days_from_civil(1969, 12u, 31u) == -1);
    SUMMA_TEST_ASSERT(summa_time_weekday_from_days(-1) == 3u);

    /* Exhaustive day-by-day round-trip & continuity check across 1900-01-01..2100-12-31. */
    int64_t expected_day = summa_time_days_from_civil(1900, 1u, 1u);
    uint8_t prev_wday    = summa_time_weekday_from_days(expected_day - 1);
    for (int32_t y = 1900; y <= 2100; ++y) {
        for (uint8_t m = 1u; m <= 12u; ++m) {
            uint8_t dim = summa_time_days_in_month(y, m);
            for (uint8_t d = 1u; d <= dim; ++d) {
                int64_t days = summa_time_days_from_civil(y, m, d);
                SUMMA_TEST_ASSERT(days == expected_day);

                int32_t oy = 0;
                uint8_t om = 0u, od = 0u;
                summa_time_civil_from_days(days, &oy, &om, &od);
                SUMMA_TEST_ASSERT(oy == y && om == m && od == d);

                uint8_t w = summa_time_weekday_from_days(days);
                SUMMA_TEST_ASSERT(w == ((prev_wday + 1u) % 7u));
                prev_wday = w;
                expected_day++;
            }
        }
    }

    /* Year 0001 check */
    int64_t d0001 = summa_time_days_from_civil(1, 1u, 1u);
    int32_t cy    = 0;
    uint8_t cm = 0u, cd = 0u;
    summa_time_civil_from_days(d0001, &cy, &cm, &cd);
    SUMMA_TEST_ASSERT(cy == 1 && cm == 1u && cd == 1u);
}

void test_rfc3339_parse_and_format(void) {
    SummaInstant  inst = {0};
    SummaDateTime dt   = {0};

    /* Canonical UTC & fractional nanoseconds */
    const char* s1 = "1985-04-12T23:20:50.52Z";
    SUMMA_TEST_ASSERT(summa_time_parse_rfc3339(s1, strlen(s1), &inst, &dt));
    SUMMA_TEST_ASSERT(dt.year == 1985 && dt.month == 4u && dt.day == 12u);
    SUMMA_TEST_ASSERT(dt.hour == 23u && dt.minute == 20u && dt.second == 50u && dt.nsec == 520000000);
    SUMMA_TEST_ASSERT(dt.offset_sec == 0 && dt.weekday == 5u); /* Friday */

    char buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    SUMMA_TEST_ASSERT(summa_time_format_rfc3339(inst, 0, 3u, nullptr, 0u) == 24u);
    SUMMA_TEST_ASSERT(summa_time_format_rfc3339(inst, 0, 3u, buf, sizeof(buf)) == 24u);
    SUMMA_TEST_ASSERT_EQ_STR("1985-04-12T23:20:50.520Z", buf);

    /* Non-UTC offset + lowercase separators + truncation past 9 digits */
    const char* s2 = "2024-02-29t01:02:03.123456789999-08:00";
    SUMMA_TEST_ASSERT(summa_time_parse_rfc3339(s2, strlen(s2), &inst, &dt));
    SUMMA_TEST_ASSERT(dt.year == 2024 && dt.month == 2u && dt.day == 29u);
    SUMMA_TEST_ASSERT(dt.nsec == 123456789 && dt.offset_sec == -28800);
    SUMMA_TEST_ASSERT(summa_time_format_rfc3339(inst, 0, 9u, buf, sizeof(buf)) == 30u);
    SUMMA_TEST_ASSERT_EQ_STR("2024-02-29T09:02:03.123456789Z", buf);
    SUMMA_TEST_ASSERT(summa_time_format_rfc3339(inst, -28800, 0u, buf, sizeof(buf)) == 25u);
    SUMMA_TEST_ASSERT_EQ_STR("2024-02-29T01:02:03-08:00", buf);

    /* Negative Unix epoch with sub-second fractional nanoseconds */
    const char* s_neg = "1969-12-31T23:59:59.250Z";
    SUMMA_TEST_ASSERT(summa_time_parse_rfc3339(s_neg, strlen(s_neg), &inst, nullptr));
    SUMMA_TEST_ASSERT(inst.sec == -1 && inst.nsec == 250000000);
    SUMMA_TEST_ASSERT(summa_time_format_rfc3339(inst, 0, 3u, buf, sizeof(buf)) == 24u);
    SUMMA_TEST_ASSERT_EQ_STR("1969-12-31T23:59:59.250Z", buf);

    /* Leap second input & -00:00 + space separator */
    const char* s_leap = "1990-12-31 23:59:60-00:00";
    SUMMA_TEST_ASSERT(summa_time_parse_rfc3339(s_leap, strlen(s_leap), &inst, &dt));
    SUMMA_TEST_ASSERT(dt.second == 60u && dt.offset_sec == 0);
    SUMMA_TEST_ASSERT(summa_time_format_rfc3339(inst, 0, 0u, buf, sizeof(buf)) == 20u);
    SUMMA_TEST_ASSERT_EQ_STR("1991-01-01T00:00:00Z", buf);

    /* Invalid rejections */
    const char* bad[] = {
        "",
        "2023-02-29T00:00:00Z", /* non-leap year */
        "2024-13-01T00:00:00Z",
        "2024-01-01T24:00:00Z",
        "2024-01-01T00:60:00Z",
        "2024-01-01T00:00:61Z",
        "2024-01-01T00:00:00.Z",
        "2024-01-01T00:00:00+24:00",
        "2024-01-01T00:00:00+00:60",
        "2024-01-01T00:00:00Z ",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        SUMMA_TEST_ASSERT(!summa_time_parse_rfc3339(bad[i], strlen(bad[i]), &inst, nullptr));
    }
}

void test_http_date_rfc9110(void) {
    SummaInstant inst = {.sec = 784111777, .nsec = 0}; /* Sun, 06 Nov 1994 08:49:37 GMT */
    char         buf[SUMMA_TIME_HTTP_DATE_BUF_SIZE];
    SUMMA_TEST_ASSERT(summa_time_format_http_date(inst, nullptr, 0u) == 29u);
    SUMMA_TEST_ASSERT(summa_time_format_http_date(inst, buf, sizeof(buf)) == 29u);
    SUMMA_TEST_ASSERT_EQ_STR("Sun, 06 Nov 1994 08:49:37 GMT", buf);

    const char* forms[] = {
        "Sun, 06 Nov 1994 08:49:37 GMT",
        "Sunday, 06-Nov-94 08:49:37 GMT",
        "Sun Nov  6 08:49:37 1994",
    };
    for (size_t i = 0u; i < sizeof(forms) / sizeof(forms[0]); ++i) {
        SummaInstant parsed = {0};
        SUMMA_TEST_ASSERT(summa_time_parse_http_date(forms[i], strlen(forms[i]), &parsed));
        SUMMA_TEST_ASSERT(parsed.sec == 784111777 && parsed.nsec == 0);
    }

    /* RFC 850 pivot: < 70 => 2000+yy, 2-digit asctime day */
    SummaInstant p2 = {0};
    const char*  f2 = "Thursday, 18-Dec-26 12:00:00 GMT";
    SUMMA_TEST_ASSERT(summa_time_parse_http_date(f2, strlen(f2), &p2));
    SummaDateTime dt = summa_datetime_from_instant(p2, 0);
    SUMMA_TEST_ASSERT(dt.year == 2026 && dt.month == 12u && dt.day == 18u);

    const char* asc2 = "Wed Nov 16 01:02:03 2022";
    SUMMA_TEST_ASSERT(summa_time_parse_http_date(asc2, strlen(asc2), &p2));
    dt = summa_datetime_from_instant(p2, 0);
    SUMMA_TEST_ASSERT(dt.year == 2022 && dt.month == 11u && dt.day == 16u);

    /* Rejections */
    const char* bad[] = {
        "Sun, 06 Nov 1994 08:49:37 UTC",
        "Sun, 31 Feb 1994 08:49:37 GMT",
        "Not, 06 Nov 1994 08:49:37 GMT",
        "Sun, 06 Nov 1994 08:49:37 GMT ",
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        SUMMA_TEST_ASSERT(!summa_time_parse_http_date(bad[i], strlen(bad[i]), &p2));
    }
}

void test_duration_arithmetic_and_codec(void) {
    /* Sub-second normalization across negative boundary */
    SummaInstant  a = {.sec = 10, .nsec = 200000000};
    SummaInstant  b = {.sec = 10, .nsec = 700000000};
    SummaDuration d = summa_instant_diff(a, b); /* -0.5s */
    SUMMA_TEST_ASSERT(d.sec == -1 && d.nsec == 500000000);
    SUMMA_TEST_ASSERT(summa_duration_to_ns(d) == -500000000LL);
    SUMMA_TEST_ASSERT(summa_instant_cmp(summa_instant_add(b, d), a) == 0);

    SummaDuration d_parsed = {0};
    char          buf[96];

    SUMMA_TEST_ASSERT(summa_duration_parse("0", 1u, &d_parsed));
    SUMMA_TEST_ASSERT(summa_duration_format(d_parsed, buf, sizeof(buf)) == 2u);
    SUMMA_TEST_ASSERT_EQ_STR("0s", buf);

    SUMMA_TEST_ASSERT(summa_duration_parse("1h2m3.5s", 8u, &d_parsed));
    SUMMA_TEST_ASSERT(d_parsed.sec == 3723 && d_parsed.nsec == 500000000);
    SUMMA_TEST_ASSERT(summa_duration_format(d_parsed, buf, sizeof(buf)) > 0u);
    SUMMA_TEST_ASSERT_EQ_STR("1h2m3.5s", buf);

    SUMMA_TEST_ASSERT(summa_duration_parse("-250ms", 6u, &d_parsed));
    SUMMA_TEST_ASSERT(summa_duration_to_ms(d_parsed) == -250);
    (void)summa_duration_format(d_parsed, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("-250ms", buf);

    const char* micro_utf8 = "-45\xc2\xb5s";
    SUMMA_TEST_ASSERT(summa_duration_parse(micro_utf8, strlen(micro_utf8), &d_parsed));
    SUMMA_TEST_ASSERT(summa_duration_to_ns(d_parsed) == -45000LL);
    (void)summa_duration_format(d_parsed, buf, sizeof(buf));
    SUMMA_TEST_ASSERT_EQ_STR("-45us", buf);

    SUMMA_TEST_ASSERT(summa_duration_parse("1d12h", 5u, &d_parsed));
    SUMMA_TEST_ASSERT(d_parsed.sec == 129600 && d_parsed.nsec == 0);

    SUMMA_TEST_ASSERT(summa_duration_parse(".5s", 3u, &d_parsed));
    SUMMA_TEST_ASSERT(d_parsed.sec == 0 && d_parsed.nsec == 500000000);

    const char* bad[] = {"", "-", "+", "10", "1..5s", ".s", "10xs", "1s ", "999999999999999d"};
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        SUMMA_TEST_ASSERT(!summa_duration_parse(bad[i], strlen(bad[i]), &d_parsed));
    }
}

void test_clocks_and_stopwatch(void) {
    SummaInstant wall = summa_time_now_utc();
    SUMMA_TEST_ASSERT(wall.sec > 1577836800); /* after 2020-01-01 */
    SUMMA_TEST_ASSERT(summa_time_now_ms() > 1577836800000LL);
    SUMMA_TEST_ASSERT(summa_time_now_us() > 1577836800000000LL);

    int64_t m0 = summa_time_monotonic_ns();
    SUMMA_TEST_ASSERT(summa_time_monotonic_sec() >= 0.0);

    SummaStopwatch sw = summa_stopwatch_start();
    summa_time_sleep_ms(6);
    summa_stopwatch_pause(&sw);
    int64_t paused_ns = summa_stopwatch_elapsed_ns(&sw);
    SUMMA_TEST_ASSERT(paused_ns >= 4000000LL);
    SUMMA_TEST_ASSERT(summa_stopwatch_elapsed_ms(&sw) >= 4.0);

    summa_time_sleep_ms(5);
    SUMMA_TEST_ASSERT(summa_stopwatch_elapsed_ns(&sw) == paused_ns);

    summa_stopwatch_resume(&sw);
    summa_time_sleep_ms(4);
    SUMMA_TEST_ASSERT(summa_stopwatch_elapsed_ns(&sw) > paused_ns);

    summa_stopwatch_pause(&sw);
    summa_stopwatch_reset(&sw);
    SUMMA_TEST_ASSERT(summa_stopwatch_elapsed_ns(&sw) == 0);

    int64_t m1 = summa_time_monotonic_ns();
    SUMMA_TEST_ASSERT(m1 >= m0);
}

int main(int argc, char** argv) {
    summa_test_begin("time", argc, argv);
    SUMMA_TEST_RUN(test_calendar_math_and_leap_years);
    SUMMA_TEST_RUN(test_rfc3339_parse_and_format);
    SUMMA_TEST_RUN(test_http_date_rfc9110);
    SUMMA_TEST_RUN(test_duration_arithmetic_and_codec);
    SUMMA_TEST_RUN(test_clocks_and_stopwatch);
    return summa_test_end();
}
