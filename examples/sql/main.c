#define SUMMA_SQL_IMPLEMENTATION
#include <summa/sql/sql.h>

#include <stdio.h>

int main(void) {
    SummaSqlDb* db = nullptr;
    if (summa_sql_open(":memory:", nullptr, &db) != SUMMA_SQL_OK) {
        fprintf(stderr, "open failed\n");
        return 1;
    }
    if (summa_sql_exec(db,
                       "CREATE TABLE teams (id INTEGER PRIMARY KEY, name TEXT);"
                       "CREATE TABLE players (id INTEGER PRIMARY KEY, team_id INT, name TEXT, score INT);"
                       "CREATE INDEX idx_team ON players (team_id);"
                       "INSERT INTO teams VALUES (1, 'Red'), (2, 'Blue');"
                       "INSERT INTO players VALUES (1, 1, 'Ada', 10), (2, 1, 'Lin', 15), (3, 2, 'Grace', 22);",
                       nullptr) != SUMMA_SQL_OK) {
        fprintf(stderr, "setup failed: %s\n", summa_sql_last_error(db));
        summa_sql_close(db);
        return 1;
    }

    SummaSqlResult res = {0};
    if (summa_sql_exec(db,
                       "SELECT t.name AS team, COUNT(*) AS players, SUM(p.score) AS total "
                       "FROM teams t INNER JOIN players p ON t.id = p.team_id "
                       "GROUP BY t.name ORDER BY total DESC;",
                       &res) != SUMMA_SQL_OK) {
        fprintf(stderr, "query failed: %s\n", summa_sql_last_error(db));
        summa_sql_close(db);
        return 1;
    }

    for (size_t r = 0u; r < res.row_count; ++r) {
        printf("%s: %lld players, %lld pts\n",
               summa_sql_result_cell(&res, r, 0u)->as.text.data,
               (long long)summa_sql_result_cell(&res, r, 1u)->as.i,
               (long long)summa_sql_result_cell(&res, r, 2u)->as.i);
    }
    summa_sql_result_free(&res);
    summa_sql_close(db);
    return 0;
}
