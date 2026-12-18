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
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_LOG_IMPLEMENTATION

#include <summa/json/json.h>
#include <summa/log/log.h>
#include <summa/log/log.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef SummaLogger* ScopedLogger;
static void          destroy_scoped_logger(ScopedLogger l) {
    summa_log_destroy(l);
}
#define SCOPED_LOGGER(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedLogger, var, (init), destroy_scoped_logger)

typedef SummaLogRing* ScopedLogRing;
static void           destroy_scoped_ring(ScopedLogRing r) {
    summa_log_ring_destroy(r);
}
#define SCOPED_RING(var, cap) \
    SUMMA_TEST_SCOPED_VALUE(ScopedLogRing, var, summa_log_ring_create(cap), destroy_scoped_ring)

typedef char* ScopedCstr;
static void   destroy_scoped_cstr(ScopedCstr p) {
    free(p);
}
#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), destroy_scoped_cstr)

static void destroy_scoped_json(SummaJsonValue v) {
    summa_json_free(&v);
}
#define SCOPED_JSON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaJsonValue, var, (init), destroy_scoped_json)

static unsigned G_LOG_SEQ = 0u;

static char* make_temp_log_base(const char* tag) {
    char* p = malloc(256u);
    if (p) {
        snprintf(p, 256u, "/tmp/summa_log_test_%ld_%u_%s.log", (long)getpid(), ++G_LOG_SEQ, tag);
        unlink(p);
    }
    return p;
}

static void destroy_temp_log_base(ScopedCstr p) {
    if (p) {
        unlink(p);
        for (int i = 1; i <= 5; ++i) {
            char bkp[300];
            snprintf(bkp, sizeof(bkp), "%s.%d", p, i);
            unlink(bkp);
        }
        free(p);
    }
}
#define SCOPED_LOG_PATH(var, tag) \
    SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, make_temp_log_base(tag), destroy_temp_log_base)

static SummaInstant fixed_clock([[maybe_unused]] void* ctx) {
    return (SummaInstant){.sec = 1734500000, .nsec = 123000000}; /* 2024-12-18T05:33:20.123Z */
}

/* ── Test 1: Levels, Fields, Deterministic Timestamps & RFC 8259 NDJSON ───── */

void test_log_levels_and_ndjson_validation(void) {
    SUMMA_TEST_ASSERT_EQ_STR("INFO", summa_log_level_name(SUMMA_LOG_INFO));
    SummaLogLevel lvl = SUMMA_LOG_OFF;
    SUMMA_TEST_ASSERT(summa_log_level_parse("warning", &lvl) && lvl == SUMMA_LOG_WARN);
    SUMMA_TEST_ASSERT(summa_log_level_parse("TRACE", &lvl) && lvl == SUMMA_LOG_TRACE);
    SUMMA_TEST_ASSERT(!summa_log_level_parse("verbose", &lvl));

    SummaLogConfig cfg = summa_log_config_default("api");
    cfg.min_level      = SUMMA_LOG_INFO;
    cfg.include_source = true;
    cfg.now_fn         = fixed_clock;

    SCOPED_RING(ring, 16u)
    SCOPED_LOGGER(log, summa_log_create(&cfg)) {
        SUMMA_TEST_ASSERT(log != nullptr);
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(log, ring, SUMMA_LOG_TRACE, SUMMA_LOG_FMT_JSON, false));

        /* Dropped due to min_level == INFO */
        SUMMA_LOG_DEBUG_F(log, "filtered out", SUMMA_LOG_I64("n", 1));
        SUMMA_TEST_ASSERT(summa_log_ring_count(ring) == 0u);

        SUMMA_LOG_WARN_F(log,
                         "line \"quote\"\ncontrol\x07",
                         SUMMA_LOG_STR("user", "alice\t1"),
                         SUMMA_LOG_I64("neg", -42),
                         SUMMA_LOG_U64("big", UINT64_C(9000000000)),
                         SUMMA_LOG_F64("lat", 12.5),
                         SUMMA_LOG_F64("nan_val", NAN),
                         SUMMA_LOG_BOOL("ok", true),
                         SUMMA_LOG_NULL("empty"));

        SUMMA_TEST_ASSERT(summa_log_ring_count(ring) == 1u);
        SummaLogStats st = summa_log_stats(log);
        SUMMA_TEST_ASSERT(st.emitted == 1u && st.dropped == 1u && st.sink_errors == 0u);

        char*  raw = nullptr;
        size_t len = 0u;
        SUMMA_TEST_ASSERT(summa_log_ring_get(ring, 0u, &raw, &len));
        SCOPED_CSTR(line, raw) {
            SummaJsonResult parsed = summa_json_parse(line, len);
            SUMMA_TEST_ASSERT(parsed.ok);
            SCOPED_JSON(j, parsed.value) {
                const SummaJsonValue* ts = summa_json_object_get(&j, "ts");
                SUMMA_TEST_ASSERT(ts && ts->type == SUMMA_JSON_STRING && strstr(ts->as.string.data, "Z") != nullptr);
                const SummaJsonValue* lv = summa_json_object_get(&j, "level");
                SUMMA_TEST_ASSERT(lv && strcmp(lv->as.string.data, "warn") == 0);
                const SummaJsonValue* nm = summa_json_object_get(&j, "logger");
                SUMMA_TEST_ASSERT(nm && strcmp(nm->as.string.data, "api") == 0);
                const SummaJsonValue* src = summa_json_object_get(&j, "src");
                SUMMA_TEST_ASSERT(src && strstr(src->as.string.data, "log.test.c:") != nullptr);
                const SummaJsonValue* nv = summa_json_object_get(&j, "nan_val");
                SUMMA_TEST_ASSERT(nv && nv->type == SUMMA_JSON_NULL);
                const SummaJsonValue* neg = summa_json_object_get(&j, "neg");
                SUMMA_TEST_ASSERT(neg && neg->type == SUMMA_JSON_NUMBER && neg->as.number == -42.0);
                const SummaJsonValue* ok = summa_json_object_get(&j, "ok");
                SUMMA_TEST_ASSERT(ok && ok->type == SUMMA_JSON_BOOL && ok->as.boolean);
            }
        }
    }
}

/* ── Test 2: Text & ANSI Color Formatting + Zero-Arg Macros ───────────────── */

void test_log_text_and_color_formatting(void) {
    SummaLogConfig cfg = summa_log_config_default("cli");
    cfg.now_fn         = fixed_clock;

    SCOPED_RING(ring_plain, 4u)
    SCOPED_RING(ring_color, 4u)
    SCOPED_LOGGER(log, summa_log_create(&cfg)) {
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(log, ring_plain, SUMMA_LOG_TRACE, SUMMA_LOG_FMT_TEXT, false));
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(log, ring_color, SUMMA_LOG_TRACE, SUMMA_LOG_FMT_TEXT_COLOR, false));

        SUMMA_LOG_INFO_F(log, "hello world");
        SUMMA_LOG_ERROR_F(log, "bad input", SUMMA_LOG_STR("val", "a b=c"));

        char* raw_p = nullptr;
        SUMMA_TEST_ASSERT(summa_log_ring_get(ring_plain, 1u, &raw_p, nullptr));
        SCOPED_CSTR(lp, raw_p) {
            SUMMA_TEST_ASSERT(strstr(lp, "ERROR [cli] bad input val=\"a b=c\"") != nullptr);
        }

        char* raw_c = nullptr;
        SUMMA_TEST_ASSERT(summa_log_ring_get(ring_color, 1u, &raw_c, nullptr));
        SCOPED_CSTR(lc, raw_c) {
            SUMMA_TEST_ASSERT(strstr(lc, "\x1b[31mERROR\x1b[0m") != nullptr);
        }
    }
}

/* ── Test 3: Nested Child Loggers & Parent Early Destruction ──────────────── */

void test_log_child_loggers_and_parent_early_destroy(void) {
    SummaLogRing* raw_ring = summa_log_ring_create(8u);
    SUMMA_TEST_ASSERT(raw_ring != nullptr);

    SummaLogConfig cfg    = summa_log_config_default("srv");
    SummaLogger*   parent = summa_log_create(&cfg);
    SUMMA_TEST_ASSERT(summa_log_add_ring_sink(parent, raw_ring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON, true));

    const SummaLogField req_f[] = {SUMMA_LOG_STR("req_id", "r-77"), SUMMA_LOG_I64("uid", 7)};
    SCOPED_LOGGER(child, summa_log_child(parent, "auth", req_f, 2u)) {
        /* Destroy parent BEFORE child — shared refcounted core must keep working safely! */
        summa_log_destroy(parent);
        parent = nullptr;

        SUMMA_LOG_INFO_F(child, "login ok", SUMMA_LOG_BOOL("mfa", true));
        SUMMA_TEST_ASSERT(summa_log_ring_count(raw_ring) == 1u);

        char*  raw = nullptr;
        size_t len = 0u;
        SUMMA_TEST_ASSERT(summa_log_ring_get(raw_ring, 0u, &raw, &len));
        SCOPED_CSTR(line, raw) {
            SummaJsonResult res = summa_json_parse(line, len);
            SUMMA_TEST_ASSERT(res.ok);
            SCOPED_JSON(j, res.value) {
                SUMMA_TEST_ASSERT(strcmp(summa_json_object_get(&j, "logger")->as.string.data, "srv.auth") == 0);
                SUMMA_TEST_ASSERT(strcmp(summa_json_object_get(&j, "req_id")->as.string.data, "r-77") == 0);
                SUMMA_TEST_ASSERT(summa_json_object_get(&j, "uid")->as.number == 7.0);
                SUMMA_TEST_ASSERT(summa_json_object_get(&j, "mfa")->as.boolean);
            }
        }
    }
}

/* ── Test 4: Rotating File Sink ───────────────────────────────────────────── */

static void verify_file_ndjson(const char* path, size_t* out_lines) {
    FILE* f = fopen(path, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    char   buf[2048];
    size_t n = 0u;
    while (fgets(buf, sizeof(buf), f)) {
        SummaJsonResult r = summa_json_parse_cstr(buf);
        SUMMA_TEST_ASSERT(r.ok);
        summa_json_free(&r.value);
        n++;
    }
    fclose(f);
    *out_lines = n;
}

void test_log_rotating_file_sink(void) {
    SCOPED_LOG_PATH(base, "rot") {
        SummaLogConfig cfg = summa_log_config_default("rot");
        SCOPED_LOGGER(log, summa_log_create(&cfg)) {
            SUMMA_TEST_ASSERT(
                summa_log_add_rotating_file_sink(log, base, 220u, 2u, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON));
            for (int i = 0; i < 18; ++i)
                SUMMA_LOG_INFO_F(log, "rotation event payload message", SUMMA_LOG_I64("seq", i));
            summa_log_flush(log);

            SummaLogStats st = summa_log_stats(log);
            SUMMA_TEST_ASSERT(st.emitted == 18u);
            SUMMA_TEST_ASSERT(st.rotations >= 2u);
            SUMMA_TEST_ASSERT(st.sink_errors == 0u);
        }

        char b1[300], b2[300], b3[300];
        snprintf(b1, sizeof(b1), "%s.1", base);
        snprintf(b2, sizeof(b2), "%s.2", base);
        snprintf(b3, sizeof(b3), "%s.3", base);

        SUMMA_TEST_ASSERT(access(base, F_OK) == 0);
        SUMMA_TEST_ASSERT(access(b1, F_OK) == 0);
        SUMMA_TEST_ASSERT(access(b2, F_OK) == 0);
        SUMMA_TEST_ASSERT(access(b3, F_OK) != 0);

        size_t l0 = 0u, l1 = 0u, l2 = 0u;
        verify_file_ndjson(base, &l0);
        verify_file_ndjson(b1, &l1);
        verify_file_ndjson(b2, &l2);
        SUMMA_TEST_ASSERT(l0 > 0u && l1 > 0u && l2 > 0u);
    }
}

/* ── Test 5: Ring Eviction & Concurrent Multi-Threaded Logging ────────────── */

typedef struct {
    SummaLogger* logger;
    int          tid;
    int          iters;
} LogWorkerArg;

static void* log_worker(void* arg) {
    LogWorkerArg* w     = (LogWorkerArg*)arg;
    SummaLogField bound = SUMMA_LOG_I64("tid", w->tid);
    SummaLogger*  child = summa_log_child(w->logger, nullptr, &bound, 1u);
    for (int i = 0; i < w->iters; ++i)
        SUMMA_LOG_INFO_F(child, "concurrent tick", SUMMA_LOG_I64("i", i));
    summa_log_destroy(child);
    return nullptr;
}

void test_log_ring_eviction_and_concurrency(void) {
    /* Ring wrap-around retains newest entries */
    SummaLogConfig cfg = summa_log_config_default("ring");
    SCOPED_RING(small_ring, 4u)
    SCOPED_LOGGER(log1, summa_log_create(&cfg)) {
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(log1, small_ring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON, false));
        for (int i = 0; i < 10; ++i)
            SUMMA_LOG_INFO_F(log1, "item", SUMMA_LOG_I64("idx", i));
        SUMMA_TEST_ASSERT(summa_log_ring_count(small_ring) == 4u);
        char* raw = nullptr;
        SUMMA_TEST_ASSERT(summa_log_ring_get(small_ring, 0u, &raw, nullptr));
        SCOPED_CSTR(first, raw) {
            SUMMA_TEST_ASSERT(strstr(first, "\"idx\":6") != nullptr);
        }
        summa_log_ring_clear(small_ring);
        SUMMA_TEST_ASSERT(summa_log_ring_count(small_ring) == 0u);
    }

    /* Concurrent threads emitting NDJSON into shared ring sink */
    SCOPED_RING(conc_ring, 200u)
    SCOPED_LOGGER(root, summa_log_create(&cfg)) {
        SUMMA_TEST_ASSERT(summa_log_add_ring_sink(root, conc_ring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON, false));

        pthread_t    th[4];
        LogWorkerArg args[4];
        for (int t = 0; t < 4; ++t) {
            args[t] = (LogWorkerArg){.logger = root, .tid = t, .iters = 50};
            SUMMA_TEST_ASSERT(pthread_create(&th[t], nullptr, log_worker, &args[t]) == 0);
        }
        for (int t = 0; t < 4; ++t)
            pthread_join(th[t], nullptr);

        SummaLogStats st = summa_log_stats(root);
        SUMMA_TEST_ASSERT(st.emitted == 200u && st.sink_errors == 0u);
        SUMMA_TEST_ASSERT(summa_log_ring_count(conc_ring) == 200u);
        for (size_t i = 0u; i < 200u; ++i) {
            char*  raw = nullptr;
            size_t len = 0u;
            SUMMA_TEST_ASSERT(summa_log_ring_get(conc_ring, i, &raw, &len));
            SCOPED_CSTR(line, raw) {
                SummaJsonResult r = summa_json_parse(line, len);
                SUMMA_TEST_ASSERT(r.ok);
                summa_json_free(&r.value);
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("log", argc, argv);
    SUMMA_TEST_RUN(test_log_levels_and_ndjson_validation);
    SUMMA_TEST_RUN(test_log_text_and_color_formatting);
    SUMMA_TEST_RUN(test_log_child_loggers_and_parent_early_destroy);
    SUMMA_TEST_RUN(test_log_rotating_file_sink);
    SUMMA_TEST_RUN(test_log_ring_eviction_and_concurrency);
    return summa_test_end();
}
