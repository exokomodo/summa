#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_LOG_IMPLEMENTATION
#include <summa/log/log.h>

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    SummaLogConfig cfg = summa_log_config_default("summa");
    cfg.min_level      = SUMMA_LOG_DEBUG;

    SummaLogger*  root = summa_log_create(&cfg);
    SummaLogRing* ring = summa_log_ring_create(8u);
    (void)summa_log_add_stream_sink(root, stdout, SUMMA_LOG_DEBUG, SUMMA_LOG_FMT_TEXT_COLOR, false);
    (void)summa_log_add_ring_sink(root, ring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON, true);

    SUMMA_LOG_INFO_F(root, "server listening", SUMMA_LOG_STR("addr", "127.0.0.1:8080"), SUMMA_LOG_I64("workers", 4));

    const SummaLogField req_fields[] = {SUMMA_LOG_STR("req_id", "9b1deb4d"), SUMMA_LOG_STR("method", "GET")};
    SummaLogger*        req_log      = summa_log_child(root, "http", req_fields, 2u);
    SUMMA_LOG_WARN_F(req_log, "slow query", SUMMA_LOG_F64("ms", 42.5));

    char* line = nullptr;
    if (summa_log_ring_get(ring, 1u, &line, nullptr)) {
        printf("Buffered NDJSON: %s", line);
        free(line);
    }

    summa_log_destroy(req_log);
    summa_log_destroy(root);
    return 0;
}
