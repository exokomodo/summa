#define SUMMA_TIME_IMPLEMENTATION
#include <summa/time/time.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    SummaStopwatch sw  = summa_stopwatch_start();
    SummaInstant   now = summa_time_now_utc();

    char rfc[SUMMA_TIME_RFC3339_BUF_SIZE];
    char http_dt[SUMMA_TIME_HTTP_DATE_BUF_SIZE];
    (void)summa_time_format_rfc3339(now, 0, 3u, rfc, sizeof(rfc));
    (void)summa_time_format_http_date(now, http_dt, sizeof(http_dt));

    printf("UTC RFC 3339 : %s\n", rfc);
    printf("HTTP-date    : %s\n", http_dt);

    SummaDuration dur = {0};
    if (summa_duration_parse("2h15m30.5s", 10u, &dur)) {
        char fmt[64];
        (void)summa_duration_format(dur, fmt, sizeof(fmt));
        printf("Parsed dur   : %s (%lld ms)\n", fmt, (long long)summa_duration_to_ms(dur));
    }

    summa_time_sleep_ms(2);
    printf("Elapsed      : %.3f ms\n", summa_stopwatch_elapsed_ms(&sw));
    return 0;
}
