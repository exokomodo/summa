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
#define SUMMA_SQL_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/sql/sql.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 500;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    SummaSqlDb* db = nullptr;
    if (summa_sql_open(":memory:", nullptr, &db) != SUMMA_SQL_OK) {
        return 1;
    }
    (void)summa_sql_exec(db,
                         "CREATE TABLE groups (id INTEGER PRIMARY KEY, name TEXT);"
                         "CREATE TABLE items (id INTEGER PRIMARY KEY, grp INT, val INT);"
                         "CREATE INDEX idx_val ON items (val);"
                         "INSERT INTO groups VALUES (0, 'g0'), (1, 'g1'), (2, 'g2'), (3, 'g3');",
                         nullptr);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    (void)summa_sql_exec(db, "BEGIN;", nullptr);
    for (int i = 0; i < iterations; ++i) {
        SummaSqlValue p[3] = {
            summa_sql_val_int(i + 1),
            summa_sql_val_int(i % 4),
            summa_sql_val_int((i * 19) % 1000),
        };
        (void)summa_sql_exec_params(db, "INSERT INTO items VALUES (?, ?, ?);", p, 3u, nullptr);
    }
    (void)summa_sql_exec(db, "COMMIT;", nullptr);
    printf("%-18s %8d rows   %8.2f ms\n", "sql-insert-rows", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaSqlValue  p[1] = {summa_sql_val_int((i * 19) % 1000)};
        SummaSqlResult res  = {0};
        if (summa_sql_exec_params(db, "SELECT id FROM items WHERE val = ?;", p, 1u, &res) == SUMMA_SQL_OK) {
            sink += res.row_count;
            summa_sql_result_free(&res);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "sql-btree-point", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaSqlResult res = {0};
        if (summa_sql_exec(db, "SELECT id FROM items WHERE val BETWEEN 100 AND 199;", &res) == SUMMA_SQL_OK) {
            sink += res.row_count;
            summa_sql_result_free(&res);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "sql-btree-range", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < 50; ++i) {
        SummaSqlResult res = {0};
        if (summa_sql_exec(db,
                           "SELECT g.name, COUNT(*), SUM(i.val) FROM groups g "
                           "INNER JOIN items i ON g.id = i.grp GROUP BY g.name;",
                           &res) == SUMMA_SQL_OK) {
            sink += res.row_count;
            summa_sql_result_free(&res);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "sql-join-groupby", 50, summa_stopwatch_elapsed_ms(&sw));

    summa_sql_close(db);
    (void)sink;
    return 0;
}
