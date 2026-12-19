#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SQL_IMPLEMENTATION
#include <summa/sql/sql.h>
#include <summa/sql/sql.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef SummaSqlDb* ScopedSqlDb;
static void         destroy_sql_db(ScopedSqlDb db) {
    summa_sql_close(db);
}

static void destroy_sql_res(SummaSqlResult res) {
    summa_sql_result_free(&res);
}

#define SCOPED_SQL_DB(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedSqlDb, var, init, destroy_sql_db)
#define SCOPED_SQL_RES(var) SUMMA_TEST_SCOPED_VALUE(SummaSqlResult, var, (SummaSqlResult){0}, destroy_sql_res)

static SummaSqlDb* open_mem_db(void) {
    SummaSqlDb* db = nullptr;
    (void)summa_sql_open(":memory:", nullptr, &db);
    return db;
}

static SummaSqlDb* open_path_db(const char* path, const SummaSqlOptions* opts) {
    SummaSqlDb* db = nullptr;
    (void)summa_sql_open(path, opts, &db);
    return db;
}

void test_sql_ddl_crud_and_constraints(void) {
    SCOPED_SQL_DB(db, open_mem_db()) {
        SUMMA_TEST_ASSERT(db != nullptr);
        SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                         "CREATE TABLE users ("
                                         "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
                                         "  email TEXT NOT NULL UNIQUE,"
                                         "  role TEXT DEFAULT 'member'"
                                         ");",
                                         nullptr) == SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "CREATE TABLE IF NOT EXISTS users (id INT);", nullptr) == SUMMA_SQL_OK);

        SCOPED_SQL_RES(ins) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                             "INSERT INTO users (email) VALUES ('a@ex.com'), ('b@ex.com');",
                                             &ins) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)ins.rows_affected);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)ins.last_insert_rowid);
        }

        /* Atomic rollback on mid-batch UNIQUE violation */
        SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                         "INSERT INTO users (email) VALUES ('c@ex.com'), ('a@ex.com');",
                                         nullptr) == SUMMA_SQL_ERR_CONSTRAINT);

        /* NOT NULL constraint violation */
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "INSERT INTO users (email) VALUES (NULL);", nullptr) ==
                          SUMMA_SQL_ERR_CONSTRAINT);

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "ALTER TABLE users ADD COLUMN active INT DEFAULT 1;", nullptr) ==
                          SUMMA_SQL_OK);

        SCOPED_SQL_RES(upd) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "UPDATE users SET role = 'admin' WHERE email = 'a@ex.com';", &upd) ==
                              SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)upd.rows_affected);
        }

        SCOPED_SQL_RES(q) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT id, email, role, active FROM users ORDER BY id;", &q) ==
                              SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)q.row_count);
            SUMMA_TEST_ASSERT_EQ_STR("a@ex.com", summa_sql_result_cell(&q, 0u, 1u)->as.text.data);
            SUMMA_TEST_ASSERT_EQ_STR("admin", summa_sql_result_cell(&q, 0u, 2u)->as.text.data);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)summa_sql_result_cell(&q, 0u, 3u)->as.i);
            SUMMA_TEST_ASSERT_EQ_STR("member", summa_sql_result_cell(&q, 1u, 2u)->as.text.data);
        }

        SCOPED_SQL_RES(del) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "DELETE FROM users WHERE id = 2;", &del) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)del.rows_affected);
        }

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "DROP TABLE users;", nullptr) == SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "DROP TABLE IF EXISTS users;", nullptr) == SUMMA_SQL_OK);
    }
}

void test_sql_btree_index_and_range_scans(void) {
    SCOPED_SQL_DB(db, open_mem_db()) {
        SUMMA_TEST_ASSERT(db != nullptr);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "CREATE TABLE items (id INTEGER PRIMARY KEY, score INT);", nullptr) ==
                          SUMMA_SQL_OK);

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "BEGIN;", nullptr) == SUMMA_SQL_OK);
        char stmt[128];
        for (int i = 1; i <= 300; ++i) {
            int score = (i * 37) % 100;
            snprintf(stmt, sizeof(stmt), "INSERT INTO items (id, score) VALUES (%d, %d);", i, score);
            SUMMA_TEST_ASSERT(summa_sql_exec(db, stmt, nullptr) == SUMMA_SQL_OK);
        }
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "COMMIT;", nullptr) == SUMMA_SQL_OK);

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "CREATE INDEX idx_score ON items (score);", nullptr) == SUMMA_SQL_OK);

        /* Delete 100 rows to exercise B-tree borrow & merge rebalancing */
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "DELETE FROM items WHERE id <= 100;", nullptr) == SUMMA_SQL_OK);

        SummaSqlStats before = summa_sql_stats(db);
        SCOPED_SQL_RES(eq_q) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT id FROM items WHERE score = 50 ORDER BY id;", &eq_q) ==
                              SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT(eq_q.row_count == 2u);
        }
        SCOPED_SQL_RES(rng_q) {
            SUMMA_TEST_ASSERT(
                summa_sql_exec(db,
                               "SELECT id, score FROM items WHERE score BETWEEN 10 AND 19 ORDER BY score;",
                               &rng_q) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(20, (int)rng_q.row_count);
            for (size_t r = 0u; r < rng_q.row_count; ++r) {
                int64_t s = summa_sql_result_cell(&rng_q, r, 1u)->as.i;
                SUMMA_TEST_ASSERT(s >= 10 && s <= 19);
            }
        }
        SummaSqlStats after = summa_sql_stats(db);
        SUMMA_TEST_ASSERT(after.index_lookups >= before.index_lookups + 2u);

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "DROP INDEX idx_score;", nullptr) == SUMMA_SQL_OK);
    }
}

void test_sql_joins_group_by_aggregates_and_expressions(void) {
    SCOPED_SQL_DB(db, open_mem_db()) {
        SUMMA_TEST_ASSERT(db != nullptr);
        SUMMA_TEST_ASSERT(
            summa_sql_exec(db,
                           "CREATE TABLE depts (id INTEGER PRIMARY KEY, name TEXT NOT NULL);"
                           "CREATE TABLE emps (id INTEGER PRIMARY KEY, dept_id INT, name TEXT, salary REAL, tag BLOB);"
                           "INSERT INTO depts VALUES (1, 'Eng'), (2, 'Sales'), (3, 'Empty');",
                           nullptr) == SUMMA_SQL_OK);

        static const uint8_t RAW[3] = {0xDE, 0xAD, 0xBE};
        SummaSqlValue        p[4]   = {
            summa_sql_val_int(1),
            summa_sql_val_text("Alice", 5u),
            summa_sql_val_real(120.5),
            summa_sql_val_blob(RAW, sizeof(RAW)),
        };
        SUMMA_TEST_ASSERT(
            summa_sql_exec_params(
                db, "INSERT INTO emps (dept_id, name, salary, tag) VALUES (?, ?, ?, ?);", p, 4u, nullptr) ==
            SUMMA_SQL_OK);
        for (int i = 0; i < 4; ++i) {
            summa_sql_value_free(&p[i]);
        }

        SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                         "INSERT INTO emps (dept_id, name, salary) VALUES "
                                         "(1, 'Bob', 100.0), (1, 'Carol', 140.0), (2, 'Dan', 90.0);",
                                         nullptr) == SUMMA_SQL_OK);

        /* INNER JOIN + GROUP BY + HAVING + aggregates */
        SCOPED_SQL_RES(jg) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                             "SELECT d.name AS dept, COUNT(*) AS cnt, SUM(e.salary) AS total, "
                                             "       AVG(e.salary) AS avg_sal, MAX(e.salary) AS top "
                                             "FROM depts d INNER JOIN emps e ON d.id = e.dept_id "
                                             "GROUP BY d.name HAVING COUNT(*) >= 1 ORDER BY total DESC;",
                                             &jg) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)jg.row_count);
            SUMMA_TEST_ASSERT_EQ_STR("Eng", summa_sql_result_cell(&jg, 0u, 0u)->as.text.data);
            SUMMA_TEST_ASSERT_EQ_INT(3, (int)summa_sql_result_cell(&jg, 0u, 1u)->as.i);
            SUMMA_TEST_ASSERT(summa_sql_result_cell(&jg, 0u, 2u)->as.r > 360.0);
        }

        /* LEFT JOIN preserves unmatched dept */
        SCOPED_SQL_RES(lj) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                             "SELECT d.name, e.name AS emp FROM depts d "
                                             "LEFT JOIN emps e ON d.id = e.dept_id "
                                             "WHERE d.name = 'Empty';",
                                             &lj) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)lj.row_count);
            SUMMA_TEST_ASSERT(summa_sql_result_cell(&lj, 0u, 1u)->type == SUMMA_SQL_VAL_NULL);
        }

        /* Expressions & scalar functions */
        SCOPED_SQL_RES(ex) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                             "SELECT UPPER(SUBSTR('summa', 1, 3)) AS u, "
                                             "       COALESCE(NULL, 'ok') AS c, "
                                             "       CASE WHEN 5 BETWEEN 1 AND 10 THEN 'yes' ELSE 'no' END AS b, "
                                             "       ('Alice' LIKE 'a%') AS lk, "
                                             "       (2 IN (1, 2, 3)) AS mem, "
                                             "       ABS(-7) AS ab, "
                                             "       REPLACE('a-b-c', '-', ':') AS rp;",
                                             &ex) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_STR("SUM", summa_sql_result_cell(&ex, 0u, 0u)->as.text.data);
            SUMMA_TEST_ASSERT_EQ_STR("ok", summa_sql_result_cell(&ex, 0u, 1u)->as.text.data);
            SUMMA_TEST_ASSERT_EQ_STR("yes", summa_sql_result_cell(&ex, 0u, 2u)->as.text.data);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)summa_sql_result_cell(&ex, 0u, 3u)->as.i);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)summa_sql_result_cell(&ex, 0u, 4u)->as.i);
            SUMMA_TEST_ASSERT_EQ_INT(7, (int)summa_sql_result_cell(&ex, 0u, 5u)->as.i);
            SUMMA_TEST_ASSERT_EQ_STR("a:b:c", summa_sql_result_cell(&ex, 0u, 6u)->as.text.data);
        }

        /* LIMIT / OFFSET + DISTINCT + COUNT(DISTINCT) */
        SCOPED_SQL_RES(lo) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                             "SELECT DISTINCT dept_id FROM emps ORDER BY dept_id LIMIT 1 OFFSET 1;",
                                             &lo) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)lo.row_count);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_sql_result_cell(&lo, 0u, 0u)->as.i);
        }
        SCOPED_SQL_RES(cd) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT COUNT(DISTINCT dept_id) FROM emps;", &cd) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_sql_result_cell(&cd, 0u, 0u)->as.i);
        }
        /* BLOB round-trip */
        SCOPED_SQL_RES(bl) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT tag FROM emps WHERE name = 'Alice';", &bl) == SUMMA_SQL_OK);
            const SummaSqlValue* cell = summa_sql_result_cell(&bl, 0u, 0u);
            SUMMA_TEST_ASSERT(cell && cell->type == SUMMA_SQL_VAL_BLOB && cell->as.blob.len == 3u &&
                              memcmp(cell->as.blob.data, RAW, 3u) == 0);
        }
    }
}

void test_sql_transactions_commit_and_rollback(void) {
    SCOPED_SQL_DB(db, open_mem_db()) {
        SUMMA_TEST_ASSERT(db != nullptr);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "CREATE TABLE acct (id INTEGER PRIMARY KEY, bal INT);", nullptr) ==
                          SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "INSERT INTO acct VALUES (1, 100), (2, 50);", nullptr) == SUMMA_SQL_OK);

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "COMMIT;", nullptr) == SUMMA_SQL_ERR_TX);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "ROLLBACK;", nullptr) == SUMMA_SQL_ERR_TX);

        SUMMA_TEST_ASSERT(summa_sql_exec(db, "BEGIN;", nullptr) == SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "BEGIN;", nullptr) == SUMMA_SQL_ERR_TX);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "UPDATE acct SET bal = bal - 40 WHERE id = 1;", nullptr) == SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "INSERT INTO acct VALUES (3, 999);", nullptr) == SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_exec(db, "ROLLBACK;", nullptr) == SUMMA_SQL_OK);

        SCOPED_SQL_RES(q1) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT bal FROM acct WHERE id = 1;", &q1) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(100, (int)summa_sql_result_cell(&q1, 0u, 0u)->as.i);
        }
        SCOPED_SQL_RES(q2) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT COUNT(*) FROM acct;", &q2) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(2, (int)summa_sql_result_cell(&q2, 0u, 0u)->as.i);
        }

        SUMMA_TEST_ASSERT(summa_sql_exec(db,
                                         "BEGIN;"
                                         "UPDATE acct SET bal = bal - 25 WHERE id = 1;"
                                         "UPDATE acct SET bal = bal + 25 WHERE id = 2;"
                                         "COMMIT;",
                                         nullptr) == SUMMA_SQL_OK);
        SCOPED_SQL_RES(q3) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db, "SELECT bal FROM acct ORDER BY id;", &q3) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(75, (int)summa_sql_result_cell(&q3, 0u, 0u)->as.i);
            SUMMA_TEST_ASSERT_EQ_INT(75, (int)summa_sql_result_cell(&q3, 1u, 0u)->as.i);
        }
    }
}

void test_sql_wal_persistence_torn_tail_and_compact(void) {
    char path[] = "/tmp/summa_sql_test_XXXXXX";
    int  fd     = mkstemp(path);
    SUMMA_TEST_ASSERT(fd >= 0);
    if (fd >= 0) {
        close(fd);
    }

    uint64_t wal_before_compact = 0u;
    SCOPED_SQL_DB(db1, open_path_db(path, nullptr)) {
        SUMMA_TEST_ASSERT(db1 != nullptr);
        SUMMA_TEST_ASSERT(summa_sql_exec(db1,
                                         "CREATE TABLE kv (id INTEGER PRIMARY KEY, k TEXT UNIQUE, v REAL, b BLOB);"
                                         "CREATE INDEX idx_v ON kv (v);"
                                         "INSERT INTO kv VALUES (1, 'alpha', 1.5, X'010203'), (2, 'beta', 2.5, NULL);",
                                         nullptr) == SUMMA_SQL_OK);
        for (int i = 0; i < 20; ++i) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db1, "UPDATE kv SET v = v + 1.0 WHERE id = 1;", nullptr) == SUMMA_SQL_OK);
        }
        SUMMA_TEST_ASSERT(summa_sql_exec(db1, "DELETE FROM kv WHERE id = 2;", nullptr) == SUMMA_SQL_OK);
        wal_before_compact = summa_sql_stats(db1).wal_bytes;
    }

    /* Append corrupt torn tail bytes */
    FILE* fp = fopen(path, "ab");
    SUMMA_TEST_ASSERT(fp != nullptr);
    if (fp) {
        static const uint8_t GARBAGE[7] = {0x99, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33};
        (void)fwrite(GARBAGE, 1u, sizeof(GARBAGE), fp);
        fclose(fp);
    }

    SCOPED_SQL_DB(db2, open_path_db(path, nullptr)) {
        SUMMA_TEST_ASSERT(db2 != nullptr);
        SummaSqlStats st = summa_sql_stats(db2);
        SUMMA_TEST_ASSERT_EQ_INT(7, (int)st.recovered_torn_bytes);

        SCOPED_SQL_RES(q) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db2, "SELECT k, v, b FROM kv WHERE k = 'alpha';", &q) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)q.row_count);
            SUMMA_TEST_ASSERT_EQ_STR("alpha", summa_sql_result_cell(&q, 0u, 0u)->as.text.data);
            SUMMA_TEST_ASSERT(summa_sql_result_cell(&q, 0u, 1u)->as.r > 21.4 &&
                              summa_sql_result_cell(&q, 0u, 1u)->as.r < 21.6);
            SUMMA_TEST_ASSERT(summa_sql_result_cell(&q, 0u, 2u)->as.blob.len == 3u);
        }

        SUMMA_TEST_ASSERT(summa_sql_compact(db2) == SUMMA_SQL_OK);
        SUMMA_TEST_ASSERT(summa_sql_stats(db2).wal_bytes < wal_before_compact);
    }

    SCOPED_SQL_DB(db3, open_path_db(path, nullptr)) {
        SUMMA_TEST_ASSERT(db3 != nullptr);
        SCOPED_SQL_RES(q) {
            SUMMA_TEST_ASSERT(summa_sql_exec(db3, "SELECT COUNT(*) FROM kv;", &q) == SUMMA_SQL_OK);
            SUMMA_TEST_ASSERT_EQ_INT(1, (int)summa_sql_result_cell(&q, 0u, 0u)->as.i);
        }
    }

    (void)unlink(path);
}

int main(int argc, char** argv) {
    summa_test_begin("sql", argc, argv);
    SUMMA_TEST_RUN(test_sql_ddl_crud_and_constraints);
    SUMMA_TEST_RUN(test_sql_btree_index_and_range_scans);
    SUMMA_TEST_RUN(test_sql_joins_group_by_aggregates_and_expressions);
    SUMMA_TEST_RUN(test_sql_transactions_commit_and_rollback);
    SUMMA_TEST_RUN(test_sql_wal_persistence_torn_tail_and_compact);
    return summa_test_end();
}
