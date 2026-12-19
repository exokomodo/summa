#define SUMMA_CRON_IMPLEMENTATION
#include <summa/cron/cron.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char*   expr = "0 9 * * MON-FRI";
    const char*   from = "2026-06-12T10:00:00Z";
    SummaCronExpr ce   = {0};
    int64_t       ts   = 0;

    if (summa_cron_parse_cstr(expr, &ce) != SUMMA_CRON_OK || !summa_cron_parse_iso8601(from, strlen(from), &ts)) {
        return 1;
    }

    int64_t runs[3] = {0};
    size_t  got     = 0u;
    if (summa_cron_next_n(&ce, ts, runs, 3u, &got) != SUMMA_CRON_OK) {
        return 1;
    }

    printf("next %zu runs for '%s' after %s:\n", got, expr, from);
    for (size_t i = 0u; i < got; ++i) {
        char buf[64];
        (void)summa_cron_format_iso8601(runs[i], buf, sizeof(buf));
        printf("  %s\n", buf);
    }
    return 0;
}
