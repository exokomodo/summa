#ifndef SUMMA_SQL_SCHEME_H
#define SUMMA_SQL_SCHEME_H

/*
 * summa/sql/sql_scheme.h — (summa sql) R7RS Scheme bindings for summa/sql.
 *
 * Exposes:
 *   sql-open, sql-close!, sql-exec!, sql-query, sql-query-rows,
 *   sql-compact!, sql-stats
 *
 * Zero external dependencies. C23.
 * Define SUMMA_SQL_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_SQL_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/sql/sql.h>

bool summa_sql_scheme_register(SummaSchemeEnvironment env);
void summa_sql_scheme_close_all(void);

#endif /* SUMMA_SQL_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_SQL_SCHEME_IMPLEMENTATION
#ifndef SUMMA_SQL_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_SQL_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_SQL_SCM__MAX_HANDLES 64u

static SummaSqlDb* g_summa_sql_scm_handles[SUMMA_SQL_SCM__MAX_HANDLES] = {0};

static int summa_sql_scm__alloc_handle(SummaSqlDb* db) {
    for (size_t i = 0u; i < SUMMA_SQL_SCM__MAX_HANDLES; ++i) {
        if (!g_summa_sql_scm_handles[i]) {
            g_summa_sql_scm_handles[i] = db;
            return (int)(i + 1u);
        }
    }
    return -1;
}

static SummaSqlDb* summa_sql_scm__get_handle(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemeIntegerType) {
        return nullptr;
    }
    int64_t h = v->value.integer.value;
    if (h < 1 || h > (int64_t)SUMMA_SQL_SCM__MAX_HANDLES) {
        return nullptr;
    }
    return g_summa_sql_scm_handles[h - 1];
}

void summa_sql_scheme_close_all(void) {
    for (size_t i = 0u; i < SUMMA_SQL_SCM__MAX_HANDLES; ++i) {
        if (g_summa_sql_scm_handles[i]) {
            summa_sql_close(g_summa_sql_scm_handles[i]);
            g_summa_sql_scm_handles[i] = nullptr;
        }
    }
}

static bool summa_sql_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_sql_scm__val_from_scheme(const SummaSchemeValue* sv, SummaSqlValue* out) {
    *out = summa_sql_val_null();
    if (!sv) {
        return false;
    }
    switch (sv->type) {
    case SummaSchemeNullType:
        return true;
    case SummaSchemeSymbolType:
        if (summa_sql_scm__is_sym(sv, "null")) {
            return true;
        }
        return false;
    case SummaSchemeBooleanType:
        *out = summa_sql_val_int(sv->value.boolean.value ? 1 : 0);
        return true;
    case SummaSchemeIntegerType:
        *out = summa_sql_val_int(sv->value.integer.value);
        return true;
    case SummaSchemeFloatingType:
        *out = summa_sql_val_real(sv->value.floating.value);
        return true;
    case SummaSchemeStringType:
        if (!sv->value.string.value) {
            return false;
        }
        *out = summa_sql_val_text(sv->value.string.value->value, sv->value.string.value->length);
        return true;
    case SummaSchemeBytevectorType:
        if (!sv->value.bytevector.value) {
            return false;
        }
        *out = summa_sql_val_blob(sv->value.bytevector.value->data, sv->value.bytevector.value->length);
        return true;
    default:
        return false;
    }
}

static bool summa_sql_scm__val_to_scheme(const SummaSqlValue* v, SummaSchemeValue* out) {
    switch (v->type) {
    case SUMMA_SQL_VAL_NULL:
        *out = summa_make_scheme_symbol("null");
        return true;
    case SUMMA_SQL_VAL_INT:
        *out = summa_make_scheme_integer(v->as.i);
        return true;
    case SUMMA_SQL_VAL_REAL:
        *out = summa_make_scheme_floating(v->as.r);
        return true;
    case SUMMA_SQL_VAL_TEXT: {
        SummaString s = summa_scheme_string_make_n(v->as.text.data ? v->as.text.data : "", v->as.text.len);
        if (!s) {
            return false;
        }
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
        return true;
    }
    case SUMMA_SQL_VAL_BLOB: {
        SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(v->as.blob.data, v->as.blob.len);
        if (!bv) {
            return false;
        }
        *out = summa_make_scheme_bytevector(bv);
        return true;
    }
    }
    return false;
}

static bool
summa_sql_scm__parse_params(const SummaSchemeValue* list_val, SummaSqlValue** out_params, size_t* out_count) {
    *out_params          = nullptr;
    *out_count           = 0u;
    size_t           cap = 0u;
    SummaSchemeValue cur = *list_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        SummaSqlValue v = summa_sql_val_null();
        if (!summa_sql_scm__val_from_scheme(&cur.value.pair->car, &v)) {
            for (size_t i = 0u; i < *out_count; ++i) {
                summa_sql_value_free(&(*out_params)[i]);
            }
            free(*out_params);
            *out_params = nullptr;
            *out_count  = 0u;
            return false;
        }
        if (*out_count == cap) {
            size_t         nc = cap == 0u ? 8u : cap * 2u;
            SummaSqlValue* np = (SummaSqlValue*)realloc(*out_params, nc * sizeof(SummaSqlValue));
            if (!np) {
                summa_sql_value_free(&v);
                for (size_t i = 0u; i < *out_count; ++i) {
                    summa_sql_value_free(&(*out_params)[i]);
                }
                free(*out_params);
                *out_params = nullptr;
                *out_count  = 0u;
                return false;
            }
            *out_params = np;
            cap         = nc;
        }
        (*out_params)[(*out_count)++] = v;
        cur                           = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        for (size_t i = 0u; i < *out_count; ++i) {
            summa_sql_value_free(&(*out_params)[i]);
        }
        free(*out_params);
        *out_params = nullptr;
        *out_count  = 0u;
        return false;
    }
    return true;
}

static void summa_sql_scm__free_params(SummaSqlValue* params, size_t count) {
    for (size_t i = 0u; i < count; ++i) {
        summa_sql_value_free(&params[i]);
    }
    free(params);
}

static SummaSchemeError summa_sql_scm_open([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length > 1u) {
        return summa_make_error("sql-open - expects ([path])");
    }
    const char* path = nullptr;
    if (args->length == 1u) {
        if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value) {
            return summa_make_error("sql-open - path must be string");
        }
        path = args->value[0].value.string.value->value;
    }
    SummaSqlDb*   db  = nullptr;
    SummaSqlError err = summa_sql_open(path, nullptr, &db);
    if (err != SUMMA_SQL_OK) {
        return summa_make_error(summa_sql_error_str(err));
    }
    int h = summa_sql_scm__alloc_handle(db);
    if (h < 0) {
        summa_sql_close(db);
        return summa_make_error("sql-open - handle table full");
    }
    *out = summa_make_scheme_integer((int64_t)h);
    return summa_success();
}

static SummaSchemeError summa_sql_scm_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeIntegerType) {
        return summa_make_error("sql-close! - expects (db)");
    }
    int64_t h = args->value[0].value.integer.value;
    if (h < 1 || h > (int64_t)SUMMA_SQL_SCM__MAX_HANDLES || !g_summa_sql_scm_handles[h - 1]) {
        return summa_make_error("sql-close! - invalid handle");
    }
    summa_sql_close(g_summa_sql_scm_handles[h - 1]);
    g_summa_sql_scm_handles[h - 1] = nullptr;
    *out                           = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_sql_scm_exec([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("sql-exec! - expects (db sql [params])");
    }
    SummaSqlDb* db = summa_sql_scm__get_handle(&args->value[0]);
    if (!db) {
        return summa_make_error("sql-exec! - invalid db handle");
    }
    SummaSqlValue* params      = nullptr;
    size_t         param_count = 0u;
    if (args->length == 3u && !summa_sql_scm__parse_params(&args->value[2], &params, &param_count)) {
        return summa_make_error("sql-exec! - invalid params list");
    }
    SummaSqlResult res = {0};
    SummaSqlError err = summa_sql_exec_params(db, args->value[1].value.string.value->value, params, param_count, &res);
    summa_sql_scm__free_params(params, param_count);
    if (err != SUMMA_SQL_OK) {
        summa_sql_result_free(&res);
        return summa_make_error(summa_sql_last_error(db)[0] ? summa_sql_last_error(db) : summa_sql_error_str(err));
    }
    uint64_t affected = res.rows_affected;
    int64_t  last_id  = res.last_insert_rowid;
    summa_sql_result_free(&res);

    SummaSchemeValue alist = summa_make_scheme_null();
    alist                  = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("last-insert-rowid"), summa_make_scheme_integer(last_id)),
        alist);
    alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("rows-affected"),
                                                          summa_make_scheme_integer((int64_t)affected)),
                                   alist);
    *out  = alist;
    return summa_success();
}

static SummaSchemeError summa_sql_scm_query([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("sql-query - expects (db sql [params])");
    }
    SummaSqlDb* db = summa_sql_scm__get_handle(&args->value[0]);
    if (!db) {
        return summa_make_error("sql-query - invalid db handle");
    }
    SummaSqlValue* params      = nullptr;
    size_t         param_count = 0u;
    if (args->length == 3u && !summa_sql_scm__parse_params(&args->value[2], &params, &param_count)) {
        return summa_make_error("sql-query - invalid params list");
    }
    SummaSqlResult res = {0};
    SummaSqlError err = summa_sql_exec_params(db, args->value[1].value.string.value->value, params, param_count, &res);
    summa_sql_scm__free_params(params, param_count);
    if (err != SUMMA_SQL_OK) {
        summa_sql_result_free(&res);
        return summa_make_error(summa_sql_last_error(db)[0] ? summa_sql_last_error(db) : summa_sql_error_str(err));
    }

    SummaSchemeValue rows = summa_make_scheme_null();
    for (size_t r = res.row_count; r > 0u; --r) {
        SummaSchemeValue row = summa_make_scheme_null();
        for (size_t c = res.col_count; c > 0u; --c) {
            SummaSchemeValue sv = summa_make_scheme_unspecified();
            if (!summa_sql_scm__val_to_scheme(&res.rows[r - 1u].cells[c - 1u], &sv)) {
                summa_scheme_value_free(&row);
                summa_scheme_value_free(&rows);
                summa_sql_result_free(&res);
                return summa_make_error("sql-query - out of memory");
            }
            SummaSchemeValue kv = summa_scheme_pair_make(summa_make_scheme_symbol(res.col_names[c - 1u]), sv);
            row                 = summa_scheme_pair_make(kv, row);
        }
        rows = summa_scheme_pair_make(row, rows);
    }
    summa_sql_result_free(&res);
    *out = rows;
    return summa_success();
}

static SummaSchemeError summa_sql_scm_query_rows([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("sql-query-rows - expects (db sql [params])");
    }
    SummaSqlDb* db = summa_sql_scm__get_handle(&args->value[0]);
    if (!db) {
        return summa_make_error("sql-query-rows - invalid db handle");
    }
    SummaSqlValue* params      = nullptr;
    size_t         param_count = 0u;
    if (args->length == 3u && !summa_sql_scm__parse_params(&args->value[2], &params, &param_count)) {
        return summa_make_error("sql-query-rows - invalid params list");
    }
    SummaSqlResult res = {0};
    SummaSqlError err = summa_sql_exec_params(db, args->value[1].value.string.value->value, params, param_count, &res);
    summa_sql_scm__free_params(params, param_count);
    if (err != SUMMA_SQL_OK) {
        summa_sql_result_free(&res);
        return summa_make_error(summa_sql_last_error(db)[0] ? summa_sql_last_error(db) : summa_sql_error_str(err));
    }

    SummaSchemeValue cols = summa_make_scheme_null();
    for (size_t c = res.col_count; c > 0u; --c) {
        cols = summa_scheme_pair_make(summa_make_scheme_symbol(res.col_names[c - 1u]), cols);
    }
    SummaSchemeValue rows = summa_make_scheme_null();
    for (size_t r = res.row_count; r > 0u; --r) {
        SummaSchemeValue row = summa_make_scheme_null();
        for (size_t c = res.col_count; c > 0u; --c) {
            SummaSchemeValue sv = summa_make_scheme_unspecified();
            if (!summa_sql_scm__val_to_scheme(&res.rows[r - 1u].cells[c - 1u], &sv)) {
                summa_scheme_value_free(&row);
                summa_scheme_value_free(&rows);
                summa_scheme_value_free(&cols);
                summa_sql_result_free(&res);
                return summa_make_error("sql-query-rows - out of memory");
            }
            row = summa_scheme_pair_make(sv, row);
        }
        rows = summa_scheme_pair_make(row, rows);
    }
    summa_sql_result_free(&res);
    *out = summa_scheme_pair_make(cols, rows);
    return summa_success();
}

static SummaSchemeError summa_sql_scm_compact([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("sql-compact! - expects (db)");
    }
    SummaSqlDb* db = summa_sql_scm__get_handle(&args->value[0]);
    if (!db) {
        return summa_make_error("sql-compact! - invalid db handle");
    }
    SummaSqlError err = summa_sql_compact(db);
    if (err != SUMMA_SQL_OK) {
        return summa_make_error(summa_sql_error_str(err));
    }
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_sql_scm_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("sql-stats - expects (db)");
    }
    SummaSqlDb* db = summa_sql_scm__get_handle(&args->value[0]);
    if (!db) {
        return summa_make_error("sql-stats - invalid db handle");
    }
    SummaSqlStats    st   = summa_sql_stats(db);
    SummaSchemeValue list = summa_make_scheme_null();
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("commits"),
                                                         summa_make_scheme_integer((int64_t)st.total_commits)),
                                  list);
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("wal-bytes"),
                                                         summa_make_scheme_integer((int64_t)st.wal_bytes)),
                                  list);
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("table-scans"),
                                                         summa_make_scheme_integer((int64_t)st.table_scans)),
                                  list);
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("index-lookups"),
                                                         summa_make_scheme_integer((int64_t)st.index_lookups)),
                                  list);
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("indexes"),
                                                         summa_make_scheme_integer((int64_t)st.index_count)),
                                  list);
    list = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("tables"), summa_make_scheme_integer((int64_t)st.table_count)),
        list);
    *out = list;
    return summa_success();
}

bool summa_sql_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"sql-open", summa_sql_scm_open},
        {"sql-close!", summa_sql_scm_close},
        {"sql-exec!", summa_sql_scm_exec},
        {"sql-query", summa_sql_scm_query},
        {"sql-query-rows", summa_sql_scm_query_rows},
        {"sql-compact!", summa_sql_scm_compact},
        {"sql-stats", summa_sql_scm_stats},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_SQL_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SQL_SCHEME_IMPLEMENTATION */
