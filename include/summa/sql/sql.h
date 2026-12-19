#ifndef SUMMA_SQL_H
#define SUMMA_SQL_H

/*
 * summa/sql/sql.h — Zero-dependency C23 embedded SQL engine with B-tree indexes & CRC-32 WAL
 * Single-file STB-style C23 library. No external dependencies.
 *
 * Features:
 *   - Lexer, recursive-descent parser & 3-valued NULL evaluator
 *   - DDL: CREATE/DROP TABLE, CREATE/DROP [UNIQUE] INDEX, ALTER TABLE ADD COLUMN
 *   - DML: multi-row INSERT, UPDATE, DELETE, parameterized (? and ?N) queries
 *   - Queries: INNER/LEFT/CROSS JOIN, GROUP BY/HAVING/aggregates, DISTINCT,
 *              ORDER BY, LIMIT/OFFSET, CASE, LIKE, IN, BETWEEN, scalar functions
 *   - Order-8 B-tree primary/unique/secondary indexes with equality & range scans
 *   - Snapshot-backed ACID transactions (BEGIN/COMMIT/ROLLBACK + statement savepoints)
 *   - Binary CRC-32 WAL persistence, torn-tail recovery & atomic compaction
 *
 * Define SUMMA_SQL_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaSqlDb SummaSqlDb;

typedef enum {
    SUMMA_SQL_OK = 0,
    SUMMA_SQL_ERR_INVALID_ARG,
    SUMMA_SQL_ERR_NOMEM,
    SUMMA_SQL_ERR_SYNTAX,
    SUMMA_SQL_ERR_SEMANTIC,
    SUMMA_SQL_ERR_CONSTRAINT,
    SUMMA_SQL_ERR_IO,
    SUMMA_SQL_ERR_CORRUPT,
    SUMMA_SQL_ERR_TX,
} SummaSqlError;

typedef enum {
    SUMMA_SQL_SYNC_NONE   = 0,
    SUMMA_SQL_SYNC_COMMIT = 1,
} SummaSqlSyncMode;

typedef enum {
    SUMMA_SQL_VAL_NULL = 0,
    SUMMA_SQL_VAL_INT,
    SUMMA_SQL_VAL_REAL,
    SUMMA_SQL_VAL_TEXT,
    SUMMA_SQL_VAL_BLOB,
} SummaSqlValType;

typedef struct {
    SummaSqlValType type;
    union {
        int64_t i;
        double  r;
        struct {
            char*  data;
            size_t len;
        } text;
        struct {
            uint8_t* data;
            size_t   len;
        } blob;
    } as;
} SummaSqlValue;

typedef struct {
    SummaSqlSyncMode sync_mode;
    bool             create_if_missing;
    bool             truncate_corrupt_tail;
} SummaSqlOptions;

typedef struct {
    size_t   table_count;
    size_t   index_count;
    uint64_t index_lookups;
    uint64_t table_scans;
    uint64_t wal_bytes;
    uint64_t total_commits;
    uint64_t recovered_torn_bytes;
    bool     in_memory;
    bool     in_transaction;
} SummaSqlStats;

typedef struct {
    SummaSqlValue* cells;
} SummaSqlResultRow;

typedef struct {
    char**             col_names;
    size_t             col_count;
    SummaSqlResultRow* rows;
    size_t             row_count;
    uint64_t           rows_affected;
    int64_t            last_insert_rowid;
} SummaSqlResult;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*     summa_sql_error_str(SummaSqlError err);
SummaSqlOptions summa_sql_options_default(void);

SummaSqlError summa_sql_open(const char* path, const SummaSqlOptions* opts, SummaSqlDb** out_db);
void          summa_sql_close(SummaSqlDb* db);
SummaSqlError summa_sql_compact(SummaSqlDb* db);
SummaSqlStats summa_sql_stats(const SummaSqlDb* db);
const char*   summa_sql_last_error(const SummaSqlDb* db);

SummaSqlValue summa_sql_val_null(void);
SummaSqlValue summa_sql_val_int(int64_t v);
SummaSqlValue summa_sql_val_real(double v);
SummaSqlValue summa_sql_val_text(const char* s, size_t len);
SummaSqlValue summa_sql_val_blob(const uint8_t* b, size_t len);
void          summa_sql_value_free(SummaSqlValue* v);
void          summa_sql_result_free(SummaSqlResult* res);

SummaSqlError summa_sql_exec(SummaSqlDb* db, const char* sql, SummaSqlResult* out_res);
SummaSqlError summa_sql_exec_params(
    SummaSqlDb* db, const char* sql, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res);

const SummaSqlValue* summa_sql_result_cell(const SummaSqlResult* res, size_t row, size_t col);

#endif /* SUMMA_SQL_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_SQL_IMPLEMENTATION
#ifndef SUMMA_SQL_IMPLEMENTATION_ONCE
#define SUMMA_SQL_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_SQL__BTREE_T 8u
#define SUMMA_SQL__BTREE_MAX_KEYS (2u * SUMMA_SQL__BTREE_T - 1u)
#define SUMMA_SQL__BTREE_MIN_KEYS (SUMMA_SQL__BTREE_T - 1u)
#define SUMMA_SQL__BTREE_MAX_CHILDREN (2u * SUMMA_SQL__BTREE_T)

#define SUMMA_SQL__WAL_MAGIC "SMSQL001"
#define SUMMA_SQL__WAL_MAGIC_LEN 8u
#define SUMMA_SQL__WAL_OP_DDL 1u
#define SUMMA_SQL__WAL_OP_INSERT 2u
#define SUMMA_SQL__WAL_OP_UPDATE 3u
#define SUMMA_SQL__WAL_OP_DELETE 4u

/* ── Small Utilities ──────────────────────────────────────────────────────── */

static char* summa_sql__strndup(const char* s, size_t n) {
    char* copy = (char*)malloc(n + 1u);
    if (!copy) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(copy, s, n);
    }
    copy[n] = '\0';
    return copy;
}

static char* summa_sql__strdup(const char* s) {
    if (!s) {
        return nullptr;
    }
    return summa_sql__strndup(s, strlen(s));
}

static int summa_sql__strcasecmp(const char* a, const char* b) {
    for (;;) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return (int)ca - (int)cb;
        }
        if (ca == 0u) {
            return 0;
        }
    }
}

static uint32_t summa_sql__crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc           = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaSqlBuf;

static bool summa_sql__buf_reserve(SummaSqlBuf* b, size_t add) {
    if (add > SIZE_MAX - b->len) {
        return false;
    }
    size_t need = b->len + add;
    if (need <= b->cap) {
        return true;
    }
    size_t cap = b->cap == 0u ? 128u : b->cap;
    while (cap < need) {
        cap = (cap > SIZE_MAX / 2u) ? need : cap * 2u;
    }
    uint8_t* next = (uint8_t*)realloc(b->data, cap);
    if (!next) {
        return false;
    }
    b->data = next;
    b->cap  = cap;
    return true;
}

static bool summa_sql__buf_append(SummaSqlBuf* b, const void* src, size_t len) {
    if (len == 0u) {
        return true;
    }
    if (!summa_sql__buf_reserve(b, len)) {
        return false;
    }
    memcpy(b->data + b->len, src, len);
    b->len += len;
    return true;
}

static bool summa_sql__buf_u8(SummaSqlBuf* b, uint8_t v) {
    return summa_sql__buf_append(b, &v, 1u);
}

static bool summa_sql__buf_u32(SummaSqlBuf* b, uint32_t v) {
    uint8_t tmp[4] = {
        (uint8_t)(v & 0xFFu),
        (uint8_t)((v >> 8u) & 0xFFu),
        (uint8_t)((v >> 16u) & 0xFFu),
        (uint8_t)((v >> 24u) & 0xFFu),
    };
    return summa_sql__buf_append(b, tmp, 4u);
}

static bool summa_sql__buf_u64(SummaSqlBuf* b, uint64_t v) {
    uint8_t tmp[8];
    for (int i = 0; i < 8; ++i) {
        tmp[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
    return summa_sql__buf_append(b, tmp, 8u);
}

static bool summa_sql__buf_str(SummaSqlBuf* b, const char* s) {
    size_t len = s ? strlen(s) : 0u;
    if (len > UINT32_MAX) {
        return false;
    }
    return summa_sql__buf_u32(b, (uint32_t)len) && summa_sql__buf_append(b, s, len);
}

static uint32_t summa_sql__r32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static uint64_t summa_sql__r64(const uint8_t* p) {
    uint64_t v = 0u;
    for (int i = 7; i >= 0; --i) {
        v = (v << 8u) | (uint64_t)p[i];
    }
    return v;
}

static bool summa_sql__sbuf_append(SummaSqlBuf* b, const char* s, size_t len) {
    if (!summa_sql__buf_reserve(b, len + 1u)) {
        return false;
    }
    if (len > 0u) {
        memcpy(b->data + b->len, s, len);
        b->len += len;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_sql__sbuf_cstr(SummaSqlBuf* b, const char* s) {
    return summa_sql__sbuf_append(b, s, strlen(s));
}

/* ── Value Helpers & Total Ordering ───────────────────────────────────────── */

const char* summa_sql_error_str(SummaSqlError err) {
    switch (err) {
    case SUMMA_SQL_OK:
        return "ok";
    case SUMMA_SQL_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_SQL_ERR_NOMEM:
        return "out of memory";
    case SUMMA_SQL_ERR_SYNTAX:
        return "sql syntax error";
    case SUMMA_SQL_ERR_SEMANTIC:
        return "sql semantic error";
    case SUMMA_SQL_ERR_CONSTRAINT:
        return "constraint violation";
    case SUMMA_SQL_ERR_IO:
        return "i/o error";
    case SUMMA_SQL_ERR_CORRUPT:
        return "corrupt wal file";
    case SUMMA_SQL_ERR_TX:
        return "transaction state error";
    }
    return "unknown sql error";
}

SummaSqlOptions summa_sql_options_default(void) {
    return (SummaSqlOptions){
        .sync_mode             = SUMMA_SQL_SYNC_COMMIT,
        .create_if_missing     = true,
        .truncate_corrupt_tail = true,
    };
}

SummaSqlValue summa_sql_val_null(void) {
    return (SummaSqlValue){.type = SUMMA_SQL_VAL_NULL};
}

SummaSqlValue summa_sql_val_int(int64_t v) {
    return (SummaSqlValue){.type = SUMMA_SQL_VAL_INT, .as.i = v};
}

SummaSqlValue summa_sql_val_real(double v) {
    return (SummaSqlValue){.type = SUMMA_SQL_VAL_REAL, .as.r = v};
}

SummaSqlValue summa_sql_val_text(const char* s, size_t len) {
    char* copy = summa_sql__strndup(s ? s : "", len);
    if (!copy) {
        return summa_sql_val_null();
    }
    return (SummaSqlValue){.type = SUMMA_SQL_VAL_TEXT, .as.text = {.data = copy, .len = len}};
}

SummaSqlValue summa_sql_val_blob(const uint8_t* b, size_t len) {
    uint8_t* copy = nullptr;
    if (len > 0u) {
        copy = (uint8_t*)malloc(len);
        if (!copy) {
            return summa_sql_val_null();
        }
        memcpy(copy, b, len);
    }
    return (SummaSqlValue){.type = SUMMA_SQL_VAL_BLOB, .as.blob = {.data = copy, .len = len}};
}

void summa_sql_value_free(SummaSqlValue* v) {
    if (!v) {
        return;
    }
    if (v->type == SUMMA_SQL_VAL_TEXT) {
        free(v->as.text.data);
    } else if (v->type == SUMMA_SQL_VAL_BLOB) {
        free(v->as.blob.data);
    }
    v->type = SUMMA_SQL_VAL_NULL;
    v->as.i = 0;
}

static bool summa_sql__val_clone(const SummaSqlValue* src, SummaSqlValue* dst) {
    *dst = summa_sql_val_null();
    switch (src->type) {
    case SUMMA_SQL_VAL_NULL:
        return true;
    case SUMMA_SQL_VAL_INT:
        dst->type = SUMMA_SQL_VAL_INT;
        dst->as.i = src->as.i;
        return true;
    case SUMMA_SQL_VAL_REAL:
        dst->type = SUMMA_SQL_VAL_REAL;
        dst->as.r = src->as.r;
        return true;
    case SUMMA_SQL_VAL_TEXT: {
        char* c = summa_sql__strndup(src->as.text.data ? src->as.text.data : "", src->as.text.len);
        if (!c) {
            return false;
        }
        dst->type         = SUMMA_SQL_VAL_TEXT;
        dst->as.text.data = c;
        dst->as.text.len  = src->as.text.len;
        return true;
    }
    case SUMMA_SQL_VAL_BLOB: {
        uint8_t* c = nullptr;
        if (src->as.blob.len > 0u) {
            c = (uint8_t*)malloc(src->as.blob.len);
            if (!c) {
                return false;
            }
            memcpy(c, src->as.blob.data, src->as.blob.len);
        }
        dst->type         = SUMMA_SQL_VAL_BLOB;
        dst->as.blob.data = c;
        dst->as.blob.len  = src->as.blob.len;
        return true;
    }
    }
    return false;
}

static int summa_sql__cmp_i64_f64(int64_t i, double r) {
    if (r != r) {
        return -1; /* NaN sorts after finite numbers */
    }
    if (r < -9223372036854775808.0) {
        return 1;
    }
    if (r >= 9223372036854775808.0) {
        return -1;
    }
    int64_t ri = (int64_t)r;
    if (i < ri) {
        return -1;
    }
    if (i > ri) {
        return 1;
    }
    double frac = r - (double)ri;
    if (frac > 0.0) {
        return -1;
    }
    if (frac < 0.0) {
        return 1;
    }
    return 0;
}

static int summa_sql__val_rank(SummaSqlValType t) {
    switch (t) {
    case SUMMA_SQL_VAL_NULL:
        return 0;
    case SUMMA_SQL_VAL_INT:
    case SUMMA_SQL_VAL_REAL:
        return 1;
    case SUMMA_SQL_VAL_TEXT:
        return 2;
    case SUMMA_SQL_VAL_BLOB:
        return 3;
    }
    return 0;
}

static int summa_sql__val_cmp(const SummaSqlValue* a, const SummaSqlValue* b) {
    int ra = summa_sql__val_rank(a->type);
    int rb = summa_sql__val_rank(b->type);
    if (ra != rb) {
        return ra < rb ? -1 : 1;
    }
    if (a->type == SUMMA_SQL_VAL_NULL) {
        return 0;
    }
    if (a->type == SUMMA_SQL_VAL_INT && b->type == SUMMA_SQL_VAL_INT) {
        return (a->as.i < b->as.i) ? -1 : (a->as.i > b->as.i ? 1 : 0);
    }
    if (a->type == SUMMA_SQL_VAL_INT && b->type == SUMMA_SQL_VAL_REAL) {
        return summa_sql__cmp_i64_f64(a->as.i, b->as.r);
    }
    if (a->type == SUMMA_SQL_VAL_REAL && b->type == SUMMA_SQL_VAL_INT) {
        return -summa_sql__cmp_i64_f64(b->as.i, a->as.r);
    }
    if (a->type == SUMMA_SQL_VAL_REAL && b->type == SUMMA_SQL_VAL_REAL) {
        bool an = (a->as.r != a->as.r);
        bool bn = (b->as.r != b->as.r);
        if (an && bn) {
            return 0;
        }
        if (an) {
            return 1;
        }
        if (bn) {
            return -1;
        }
        return (a->as.r < b->as.r) ? -1 : (a->as.r > b->as.r ? 1 : 0);
    }
    if (a->type == SUMMA_SQL_VAL_TEXT) {
        size_t n = a->as.text.len < b->as.text.len ? a->as.text.len : b->as.text.len;
        int    c = (n > 0u) ? memcmp(a->as.text.data, b->as.text.data, n) : 0;
        if (c != 0) {
            return c < 0 ? -1 : 1;
        }
        return (a->as.text.len < b->as.text.len) ? -1 : (a->as.text.len > b->as.text.len ? 1 : 0);
    }
    if (a->type == SUMMA_SQL_VAL_BLOB) {
        size_t n = a->as.blob.len < b->as.blob.len ? a->as.blob.len : b->as.blob.len;
        int    c = (n > 0u) ? memcmp(a->as.blob.data, b->as.blob.data, n) : 0;
        if (c != 0) {
            return c < 0 ? -1 : 1;
        }
        return (a->as.blob.len < b->as.blob.len) ? -1 : (a->as.blob.len > b->as.blob.len ? 1 : 0);
    }
    return 0;
}

static bool summa_sql__val_to_number(const SummaSqlValue* v, double* out, bool* is_int, int64_t* out_i) {
    if (v->type == SUMMA_SQL_VAL_INT) {
        if (out) {
            *out = (double)v->as.i;
        }
        if (is_int) {
            *is_int = true;
        }
        if (out_i) {
            *out_i = v->as.i;
        }
        return true;
    }
    if (v->type == SUMMA_SQL_VAL_REAL) {
        if (out) {
            *out = v->as.r;
        }
        if (is_int) {
            *is_int = false;
        }
        return true;
    }
    return false;
}

static bool summa_sql__val_to_text_buf(const SummaSqlValue* v, SummaSqlBuf* out) {
    char tmp[64];
    switch (v->type) {
    case SUMMA_SQL_VAL_NULL:
        return summa_sql__sbuf_cstr(out, "");
    case SUMMA_SQL_VAL_INT: {
        int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)v->as.i);
        return n > 0 && summa_sql__sbuf_append(out, tmp, (size_t)n);
    }
    case SUMMA_SQL_VAL_REAL: {
        int n = snprintf(tmp, sizeof(tmp), "%.15g", v->as.r);
        return n > 0 && summa_sql__sbuf_append(out, tmp, (size_t)n);
    }
    case SUMMA_SQL_VAL_TEXT:
        return summa_sql__sbuf_append(out, v->as.text.data ? v->as.text.data : "", v->as.text.len);
    case SUMMA_SQL_VAL_BLOB:
        return summa_sql__sbuf_append(out, (const char*)v->as.blob.data, v->as.blob.len);
    }
    return false;
}

static bool summa_sql__val_truthy(const SummaSqlValue* v, bool* is_null) {
    if (v->type == SUMMA_SQL_VAL_NULL) {
        if (is_null) {
            *is_null = true;
        }
        return false;
    }
    if (is_null) {
        *is_null = false;
    }
    if (v->type == SUMMA_SQL_VAL_INT) {
        return v->as.i != 0;
    }
    if (v->type == SUMMA_SQL_VAL_REAL) {
        return v->as.r != 0.0;
    }
    if (v->type == SUMMA_SQL_VAL_TEXT) {
        return v->as.text.len > 0u && !(v->as.text.len == 1u && v->as.text.data[0] == '0');
    }
    return v->as.blob.len > 0u;
}

static bool summa_sql__buf_val(SummaSqlBuf* b, const SummaSqlValue* v) {
    switch (v->type) {
    case SUMMA_SQL_VAL_NULL:
        return summa_sql__buf_u8(b, 0u);
    case SUMMA_SQL_VAL_INT:
        return summa_sql__buf_u8(b, 1u) && summa_sql__buf_u64(b, (uint64_t)v->as.i);
    case SUMMA_SQL_VAL_REAL: {
        uint64_t bits = 0u;
        memcpy(&bits, &v->as.r, 8u);
        return summa_sql__buf_u8(b, 2u) && summa_sql__buf_u64(b, bits);
    }
    case SUMMA_SQL_VAL_TEXT:
        return v->as.text.len <= UINT32_MAX && summa_sql__buf_u8(b, 3u) &&
               summa_sql__buf_u32(b, (uint32_t)v->as.text.len) &&
               summa_sql__buf_append(b, v->as.text.data, v->as.text.len);
    case SUMMA_SQL_VAL_BLOB:
        return v->as.blob.len <= UINT32_MAX && summa_sql__buf_u8(b, 4u) &&
               summa_sql__buf_u32(b, (uint32_t)v->as.blob.len) &&
               summa_sql__buf_append(b, v->as.blob.data, v->as.blob.len);
    }
    return false;
}

static bool summa_sql__read_val(const uint8_t* p, size_t len, size_t* pos, SummaSqlValue* out) {
    *out = summa_sql_val_null();
    if (*pos >= len) {
        return false;
    }
    uint8_t tag = p[(*pos)++];
    switch (tag) {
    case 0u:
        return true;
    case 1u:
        if (len - *pos < 8u) {
            return false;
        }
        out->type = SUMMA_SQL_VAL_INT;
        out->as.i = (int64_t)summa_sql__r64(p + *pos);
        *pos += 8u;
        return true;
    case 2u: {
        if (len - *pos < 8u) {
            return false;
        }
        uint64_t bits = summa_sql__r64(p + *pos);
        *pos += 8u;
        out->type = SUMMA_SQL_VAL_REAL;
        memcpy(&out->as.r, &bits, 8u);
        return true;
    }
    case 3u: {
        if (len - *pos < 4u) {
            return false;
        }
        uint32_t sl = summa_sql__r32(p + *pos);
        *pos += 4u;
        if (len - *pos < sl) {
            return false;
        }
        char* copy = summa_sql__strndup((const char*)(p + *pos), sl);
        if (!copy) {
            return false;
        }
        *pos += sl;
        out->type         = SUMMA_SQL_VAL_TEXT;
        out->as.text.data = copy;
        out->as.text.len  = sl;
        return true;
    }
    case 4u: {
        if (len - *pos < 4u) {
            return false;
        }
        uint32_t bl = summa_sql__r32(p + *pos);
        *pos += 4u;
        if (len - *pos < bl) {
            return false;
        }
        uint8_t* copy = nullptr;
        if (bl > 0u) {
            copy = (uint8_t*)malloc(bl);
            if (!copy) {
                return false;
            }
            memcpy(copy, p + *pos, bl);
        }
        *pos += bl;
        out->type         = SUMMA_SQL_VAL_BLOB;
        out->as.blob.data = copy;
        out->as.blob.len  = bl;
        return true;
    }
    default:
        return false;
    }
}

void summa_sql_result_free(SummaSqlResult* res) {
    if (!res) {
        return;
    }
    for (size_t c = 0u; c < res->col_count; ++c) {
        free(res->col_names[c]);
    }
    free(res->col_names);
    for (size_t r = 0u; r < res->row_count; ++r) {
        for (size_t c = 0u; c < res->col_count; ++c) {
            summa_sql_value_free(&res->rows[r].cells[c]);
        }
        free(res->rows[r].cells);
    }
    free(res->rows);
    memset(res, 0, sizeof(*res));
}

const SummaSqlValue* summa_sql_result_cell(const SummaSqlResult* res, size_t row, size_t col) {
    if (!res || row >= res->row_count || col >= res->col_count) {
        return nullptr;
    }
    return &res->rows[row].cells[col];
}

/* ── B-Tree Index (Order T=8) ─────────────────────────────────────────────── */

typedef struct {
    SummaSqlValue key;
    uint64_t      rowid;
} SummaSqlBtKey;

typedef struct SummaSqlBtNode {
    size_t                 n;
    bool                   leaf;
    SummaSqlBtKey          keys[SUMMA_SQL__BTREE_MAX_KEYS];
    struct SummaSqlBtNode* children[SUMMA_SQL__BTREE_MAX_CHILDREN];
} SummaSqlBtNode;

typedef struct {
    SummaSqlBtNode* root;
    size_t          count;
} SummaSqlBTree;

typedef struct {
    uint64_t* items;
    size_t    count;
    size_t    cap;
} SummaSqlRowIdVec;

static bool summa_sql__rowid_vec_push(SummaSqlRowIdVec* v, uint64_t rid) {
    if (v->count == v->cap) {
        size_t    cap  = v->cap == 0u ? 16u : v->cap * 2u;
        uint64_t* next = (uint64_t*)realloc(v->items, cap * sizeof(uint64_t));
        if (!next) {
            return false;
        }
        v->items = next;
        v->cap   = cap;
    }
    v->items[v->count++] = rid;
    return true;
}

static int summa_sql__bt_cmp(const SummaSqlBtKey* a, const SummaSqlBtKey* b) {
    int c = summa_sql__val_cmp(&a->key, &b->key);
    if (c != 0) {
        return c;
    }
    return (a->rowid < b->rowid) ? -1 : (a->rowid > b->rowid ? 1 : 0);
}

static SummaSqlBtNode* summa_sql__bt_node_new(bool leaf) {
    SummaSqlBtNode* n = (SummaSqlBtNode*)calloc(1u, sizeof(SummaSqlBtNode));
    if (n) {
        n->leaf = leaf;
    }
    return n;
}

static void summa_sql__bt_node_free(SummaSqlBtNode* n) {
    if (!n) {
        return;
    }
    if (!n->leaf) {
        for (size_t i = 0u; i <= n->n; ++i) {
            summa_sql__bt_node_free(n->children[i]);
        }
    }
    for (size_t i = 0u; i < n->n; ++i) {
        summa_sql_value_free(&n->keys[i].key);
    }
    free(n);
}

static SummaSqlBTree* summa_sql__bt_new(void) {
    SummaSqlBTree* t = (SummaSqlBTree*)calloc(1u, sizeof(SummaSqlBTree));
    if (!t) {
        return nullptr;
    }
    t->root = summa_sql__bt_node_new(true);
    if (!t->root) {
        free(t);
        return nullptr;
    }
    return t;
}

static void summa_sql__bt_free(SummaSqlBTree* t) {
    if (!t) {
        return;
    }
    summa_sql__bt_node_free(t->root);
    free(t);
}

static bool summa_sql__bt_has_key(const SummaSqlBtNode* x, const SummaSqlValue* key) {
    if (!x) {
        return false;
    }
    size_t i = 0u;
    while (i < x->n && summa_sql__val_cmp(&x->keys[i].key, key) < 0) {
        ++i;
    }
    if (i < x->n && summa_sql__val_cmp(&x->keys[i].key, key) == 0) {
        return true;
    }
    if (x->leaf) {
        return false;
    }
    return summa_sql__bt_has_key(x->children[i], key);
}

static bool summa_sql__bt_split_child(SummaSqlBtNode* x, size_t idx) {
    SummaSqlBtNode* y = x->children[idx];
    SummaSqlBtNode* z = summa_sql__bt_node_new(y->leaf);
    if (!z) {
        return false;
    }
    z->n = SUMMA_SQL__BTREE_MIN_KEYS;
    for (size_t j = 0u; j < SUMMA_SQL__BTREE_MIN_KEYS; ++j) {
        z->keys[j] = y->keys[j + SUMMA_SQL__BTREE_T];
    }
    if (!y->leaf) {
        for (size_t j = 0u; j < SUMMA_SQL__BTREE_T; ++j) {
            z->children[j] = y->children[j + SUMMA_SQL__BTREE_T];
        }
    }
    SummaSqlBtKey median = y->keys[SUMMA_SQL__BTREE_MIN_KEYS];
    y->n                 = SUMMA_SQL__BTREE_MIN_KEYS;

    for (size_t j = x->n + 1u; j > idx + 1u; --j) {
        x->children[j] = x->children[j - 1u];
    }
    x->children[idx + 1u] = z;

    for (size_t j = x->n; j > idx; --j) {
        x->keys[j] = x->keys[j - 1u];
    }
    x->keys[idx] = median;
    x->n++;
    return true;
}

static bool summa_sql__bt_insert_nonfull(SummaSqlBtNode* x, SummaSqlBtKey k) {
    size_t i = x->n;
    if (x->leaf) {
        while (i > 0u && summa_sql__bt_cmp(&k, &x->keys[i - 1u]) < 0) {
            x->keys[i] = x->keys[i - 1u];
            --i;
        }
        x->keys[i] = k;
        x->n++;
        return true;
    }
    while (i > 0u && summa_sql__bt_cmp(&k, &x->keys[i - 1u]) < 0) {
        --i;
    }
    if (x->children[i]->n == SUMMA_SQL__BTREE_MAX_KEYS) {
        if (!summa_sql__bt_split_child(x, i)) {
            summa_sql_value_free(&k.key);
            return false;
        }
        if (summa_sql__bt_cmp(&k, &x->keys[i]) > 0) {
            ++i;
        }
    }
    return summa_sql__bt_insert_nonfull(x->children[i], k);
}

static bool summa_sql__bt_insert(SummaSqlBTree* t, const SummaSqlValue* key, uint64_t rowid) {
    SummaSqlBtKey k = {.rowid = rowid};
    if (!summa_sql__val_clone(key, &k.key)) {
        return false;
    }
    SummaSqlBtNode* r = t->root;
    if (r->n == SUMMA_SQL__BTREE_MAX_KEYS) {
        SummaSqlBtNode* s = summa_sql__bt_node_new(false);
        if (!s) {
            summa_sql_value_free(&k.key);
            return false;
        }
        s->children[0] = r;
        t->root        = s;
        if (!summa_sql__bt_split_child(s, 0u)) {
            summa_sql_value_free(&k.key);
            return false;
        }
        if (!summa_sql__bt_insert_nonfull(s, k)) {
            return false;
        }
    } else {
        if (!summa_sql__bt_insert_nonfull(r, k)) {
            return false;
        }
    }
    t->count++;
    return true;
}

static void summa_sql__bt_merge(SummaSqlBtNode* x, size_t idx) {
    SummaSqlBtNode* c = x->children[idx];
    SummaSqlBtNode* s = x->children[idx + 1u];

    c->keys[SUMMA_SQL__BTREE_MIN_KEYS] = x->keys[idx];
    for (size_t i = 0u; i < s->n; ++i) {
        c->keys[i + SUMMA_SQL__BTREE_T] = s->keys[i];
    }
    if (!c->leaf) {
        for (size_t i = 0u; i <= s->n; ++i) {
            c->children[i + SUMMA_SQL__BTREE_T] = s->children[i];
        }
    }
    for (size_t i = idx + 1u; i < x->n; ++i) {
        x->keys[i - 1u] = x->keys[i];
    }
    for (size_t i = idx + 2u; i <= x->n; ++i) {
        x->children[i - 1u] = x->children[i];
    }
    c->n += s->n + 1u;
    x->n--;
    free(s);
}

static void summa_sql__bt_borrow_prev(SummaSqlBtNode* x, size_t idx) {
    SummaSqlBtNode* c = x->children[idx];
    SummaSqlBtNode* s = x->children[idx - 1u];
    for (size_t i = c->n; i > 0u; --i) {
        c->keys[i] = c->keys[i - 1u];
    }
    if (!c->leaf) {
        for (size_t i = c->n + 1u; i > 0u; --i) {
            c->children[i] = c->children[i - 1u];
        }
    }
    c->keys[0] = x->keys[idx - 1u];
    if (!c->leaf) {
        c->children[0] = s->children[s->n];
    }
    x->keys[idx - 1u] = s->keys[s->n - 1u];
    c->n++;
    s->n--;
}

static void summa_sql__bt_borrow_next(SummaSqlBtNode* x, size_t idx) {
    SummaSqlBtNode* c = x->children[idx];
    SummaSqlBtNode* s = x->children[idx + 1u];
    c->keys[c->n]     = x->keys[idx];
    if (!c->leaf) {
        c->children[c->n + 1u] = s->children[0];
    }
    x->keys[idx] = s->keys[0];
    for (size_t i = 1u; i < s->n; ++i) {
        s->keys[i - 1u] = s->keys[i];
    }
    if (!s->leaf) {
        for (size_t i = 1u; i <= s->n; ++i) {
            s->children[i - 1u] = s->children[i];
        }
    }
    c->n++;
    s->n--;
}

static void summa_sql__bt_fill(SummaSqlBtNode* x, size_t idx) {
    if (idx != 0u && x->children[idx - 1u]->n >= SUMMA_SQL__BTREE_T) {
        summa_sql__bt_borrow_prev(x, idx);
    } else if (idx != x->n && x->children[idx + 1u]->n >= SUMMA_SQL__BTREE_T) {
        summa_sql__bt_borrow_next(x, idx);
    } else if (idx != x->n) {
        summa_sql__bt_merge(x, idx);
    } else {
        summa_sql__bt_merge(x, idx - 1u);
    }
}

static SummaSqlBtKey summa_sql__bt_pred(SummaSqlBtNode* x, size_t idx) {
    SummaSqlBtNode* cur = x->children[idx];
    while (!cur->leaf) {
        cur = cur->children[cur->n];
    }
    return cur->keys[cur->n - 1u];
}

static SummaSqlBtKey summa_sql__bt_succ(SummaSqlBtNode* x, size_t idx) {
    SummaSqlBtNode* cur = x->children[idx + 1u];
    while (!cur->leaf) {
        cur = cur->children[0];
    }
    return cur->keys[0];
}

static bool summa_sql__bt_delete_node(SummaSqlBtNode* x, const SummaSqlBtKey* k) {
    size_t idx = 0u;
    while (idx < x->n && summa_sql__bt_cmp(&x->keys[idx], k) < 0) {
        ++idx;
    }
    if (idx < x->n && summa_sql__bt_cmp(&x->keys[idx], k) == 0) {
        if (x->leaf) {
            summa_sql_value_free(&x->keys[idx].key);
            for (size_t i = idx + 1u; i < x->n; ++i) {
                x->keys[i - 1u] = x->keys[i];
            }
            x->n--;
            return true;
        }
        if (x->children[idx]->n >= SUMMA_SQL__BTREE_T) {
            SummaSqlBtKey pred = summa_sql__bt_pred(x, idx);
            SummaSqlBtKey copy = {.rowid = pred.rowid};
            (void)summa_sql__val_clone(&pred.key, &copy.key);
            summa_sql_value_free(&x->keys[idx].key);
            x->keys[idx] = copy;
            return summa_sql__bt_delete_node(x->children[idx], &pred);
        }
        if (x->children[idx + 1u]->n >= SUMMA_SQL__BTREE_T) {
            SummaSqlBtKey succ = summa_sql__bt_succ(x, idx);
            SummaSqlBtKey copy = {.rowid = succ.rowid};
            (void)summa_sql__val_clone(&succ.key, &copy.key);
            summa_sql_value_free(&x->keys[idx].key);
            x->keys[idx] = copy;
            return summa_sql__bt_delete_node(x->children[idx + 1u], &succ);
        }
        summa_sql__bt_merge(x, idx);
        return summa_sql__bt_delete_node(x->children[idx], k);
    }
    if (x->leaf) {
        return false;
    }
    bool last = (idx == x->n);
    if (x->children[idx]->n < SUMMA_SQL__BTREE_T) {
        summa_sql__bt_fill(x, idx);
    }
    if (last && idx > x->n) {
        return summa_sql__bt_delete_node(x->children[idx - 1u], k);
    }
    return summa_sql__bt_delete_node(x->children[idx], k);
}

static void summa_sql__bt_delete(SummaSqlBTree* t, const SummaSqlValue* key, uint64_t rowid) {
    if (!t || !t->root) {
        return;
    }
    SummaSqlBtKey k = {.key = *key, .rowid = rowid};
    if (summa_sql__bt_delete_node(t->root, &k)) {
        if (t->count > 0u) {
            t->count--;
        }
        if (t->root->n == 0u && !t->root->leaf) {
            SummaSqlBtNode* old = t->root;
            t->root             = old->children[0];
            free(old);
        }
    }
}

static bool summa_sql__bt_range_rec(const SummaSqlBtNode* x,
                                    const SummaSqlValue*  lo,
                                    bool                  lo_inc,
                                    const SummaSqlValue*  hi,
                                    bool                  hi_inc,
                                    SummaSqlRowIdVec*     out) {
    if (!x) {
        return true;
    }
    for (size_t i = 0u; i < x->n; ++i) {
        int c_lo = lo ? summa_sql__val_cmp(&x->keys[i].key, lo) : 1;
        int c_hi = hi ? summa_sql__val_cmp(&x->keys[i].key, hi) : -1;
        if (!x->leaf && (!lo || c_lo >= 0)) {
            if (!summa_sql__bt_range_rec(x->children[i], lo, lo_inc, hi, hi_inc, out)) {
                return false;
            }
        }
        bool ok_lo = !lo || (lo_inc ? c_lo >= 0 : c_lo > 0);
        bool ok_hi = !hi || (hi_inc ? c_hi <= 0 : c_hi < 0);
        if (ok_lo && ok_hi) {
            if (!summa_sql__rowid_vec_push(out, x->keys[i].rowid)) {
                return false;
            }
        }
        if (hi && (hi_inc ? c_hi > 0 : c_hi >= 0)) {
            return true;
        }
    }
    if (!x->leaf) {
        return summa_sql__bt_range_rec(x->children[x->n], lo, lo_inc, hi, hi_inc, out);
    }
    return true;
}

/* ── Schema, Table & Database State ───────────────────────────────────────── */

typedef struct {
    char*         name;
    char*         type_name;
    bool          not_null;
    bool          primary_key;
    bool          autoincrement;
    bool          unique;
    bool          has_default;
    SummaSqlValue default_val;
} SummaSqlColDef;

typedef struct {
    uint64_t       rowid;
    SummaSqlValue* cells;
} SummaSqlRow;

typedef struct {
    char*           name;
    char*           create_sql;
    SummaSqlColDef* cols;
    size_t          col_count;
    SummaSqlRow*    rows;
    size_t          row_count;
    size_t          row_cap;
    uint64_t        next_rowid;
    int             pk_col; /* -1 if none */
} SummaSqlTable;

typedef struct {
    char*          name;
    char*          table_name;
    char*          create_sql;
    size_t         col_idx;
    bool           unique;
    bool           is_auto;
    SummaSqlBTree* tree;
} SummaSqlIndex;

typedef struct {
    SummaSqlTable* tables;
    size_t         table_count;
    SummaSqlIndex* indexes;
    size_t         index_count;
} SummaSqlState;

struct SummaSqlDb {
    char*           path;
    FILE*           wal_fp;
    SummaSqlOptions opts;
    SummaSqlState   state;
    SummaSqlStats   stats;
    bool            in_tx;
    bool            in_replay;
    SummaSqlState*  tx_snap;
    SummaSqlBuf     tx_ops;
    uint32_t        tx_op_count;
    char            last_err[256];
};

static void summa_sql__set_err(SummaSqlDb* db, const char* msg) {
    if (!db) {
        return;
    }
    if (!msg) {
        db->last_err[0] = '\0';
        return;
    }
    size_t n = strlen(msg);
    if (n >= sizeof(db->last_err)) {
        n = sizeof(db->last_err) - 1u;
    }
    memcpy(db->last_err, msg, n);
    db->last_err[n] = '\0';
}

static void summa_sql__table_free(SummaSqlTable* t) {
    free(t->name);
    free(t->create_sql);
    for (size_t c = 0u; c < t->col_count; ++c) {
        free(t->cols[c].name);
        free(t->cols[c].type_name);
        summa_sql_value_free(&t->cols[c].default_val);
    }
    free(t->cols);
    for (size_t r = 0u; r < t->row_count; ++r) {
        for (size_t c = 0u; c < t->col_count; ++c) {
            summa_sql_value_free(&t->rows[r].cells[c]);
        }
        free(t->rows[r].cells);
    }
    free(t->rows);
    memset(t, 0, sizeof(*t));
}

static void summa_sql__index_free(SummaSqlIndex* ix) {
    free(ix->name);
    free(ix->table_name);
    free(ix->create_sql);
    summa_sql__bt_free(ix->tree);
    memset(ix, 0, sizeof(*ix));
}

static void summa_sql__state_free(SummaSqlState* st) {
    for (size_t i = 0u; i < st->table_count; ++i) {
        summa_sql__table_free(&st->tables[i]);
    }
    free(st->tables);
    for (size_t i = 0u; i < st->index_count; ++i) {
        summa_sql__index_free(&st->indexes[i]);
    }
    free(st->indexes);
    memset(st, 0, sizeof(*st));
}

static SummaSqlTable* summa_sql__find_table(SummaSqlState* st, const char* name) {
    for (size_t i = 0u; i < st->table_count; ++i) {
        if (summa_sql__strcasecmp(st->tables[i].name, name) == 0) {
            return &st->tables[i];
        }
    }
    return nullptr;
}

static int summa_sql__find_col(const SummaSqlTable* t, const char* name) {
    for (size_t c = 0u; c < t->col_count; ++c) {
        if (summa_sql__strcasecmp(t->cols[c].name, name) == 0) {
            return (int)c;
        }
    }
    return -1;
}

static size_t summa_sql__find_row_idx(const SummaSqlTable* t, uint64_t rowid) {
    size_t lo = 0u;
    size_t hi = t->row_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (t->rows[mid].rowid < rowid) {
            lo = mid + 1u;
        } else if (t->rows[mid].rowid > rowid) {
            hi = mid;
        } else {
            return mid;
        }
    }
    return SIZE_MAX;
}

static SummaSqlIndex* summa_sql__find_col_index(SummaSqlState* st, const char* tbl_name, size_t col_idx) {
    for (size_t i = 0u; i < st->index_count; ++i) {
        if (summa_sql__strcasecmp(st->indexes[i].table_name, tbl_name) == 0 && st->indexes[i].col_idx == col_idx) {
            return &st->indexes[i];
        }
    }
    return nullptr;
}

static SummaSqlError summa_sql__state_clone(const SummaSqlState* src, SummaSqlState* out) {
    memset(out, 0, sizeof(*out));
    if (src->table_count > 0u) {
        out->tables = (SummaSqlTable*)calloc(src->table_count, sizeof(SummaSqlTable));
        if (!out->tables) {
            return SUMMA_SQL_ERR_NOMEM;
        }
        out->table_count = src->table_count;
        for (size_t ti = 0u; ti < src->table_count; ++ti) {
            const SummaSqlTable* st = &src->tables[ti];
            SummaSqlTable*       dt = &out->tables[ti];
            dt->name                = summa_sql__strdup(st->name);
            dt->create_sql          = summa_sql__strdup(st->create_sql);
            dt->next_rowid          = st->next_rowid;
            dt->pk_col              = st->pk_col;
            dt->col_count           = st->col_count;
            dt->cols                = (SummaSqlColDef*)calloc(st->col_count, sizeof(SummaSqlColDef));
            if (!dt->name || !dt->create_sql || !dt->cols) {
                summa_sql__state_free(out);
                return SUMMA_SQL_ERR_NOMEM;
            }
            for (size_t c = 0u; c < st->col_count; ++c) {
                dt->cols[c].name          = summa_sql__strdup(st->cols[c].name);
                dt->cols[c].type_name     = summa_sql__strdup(st->cols[c].type_name);
                dt->cols[c].not_null      = st->cols[c].not_null;
                dt->cols[c].primary_key   = st->cols[c].primary_key;
                dt->cols[c].autoincrement = st->cols[c].autoincrement;
                dt->cols[c].unique        = st->cols[c].unique;
                dt->cols[c].has_default   = st->cols[c].has_default;
                if (!dt->cols[c].name || !dt->cols[c].type_name ||
                    !summa_sql__val_clone(&st->cols[c].default_val, &dt->cols[c].default_val)) {
                    summa_sql__state_free(out);
                    return SUMMA_SQL_ERR_NOMEM;
                }
            }
            if (st->row_count > 0u) {
                dt->rows = (SummaSqlRow*)calloc(st->row_count, sizeof(SummaSqlRow));
                if (!dt->rows) {
                    summa_sql__state_free(out);
                    return SUMMA_SQL_ERR_NOMEM;
                }
                dt->row_cap   = st->row_count;
                dt->row_count = st->row_count;
                for (size_t r = 0u; r < st->row_count; ++r) {
                    dt->rows[r].rowid = st->rows[r].rowid;
                    dt->rows[r].cells = (SummaSqlValue*)calloc(st->col_count, sizeof(SummaSqlValue));
                    if (!dt->rows[r].cells) {
                        summa_sql__state_free(out);
                        return SUMMA_SQL_ERR_NOMEM;
                    }
                    for (size_t c = 0u; c < st->col_count; ++c) {
                        if (!summa_sql__val_clone(&st->rows[r].cells[c], &dt->rows[r].cells[c])) {
                            summa_sql__state_free(out);
                            return SUMMA_SQL_ERR_NOMEM;
                        }
                    }
                }
            }
        }
    }
    if (src->index_count > 0u) {
        out->indexes = (SummaSqlIndex*)calloc(src->index_count, sizeof(SummaSqlIndex));
        if (!out->indexes) {
            summa_sql__state_free(out);
            return SUMMA_SQL_ERR_NOMEM;
        }
        out->index_count = src->index_count;
        for (size_t i = 0u; i < src->index_count; ++i) {
            const SummaSqlIndex* si = &src->indexes[i];
            SummaSqlIndex*       di = &out->indexes[i];
            di->name                = summa_sql__strdup(si->name);
            di->table_name          = summa_sql__strdup(si->table_name);
            di->create_sql          = si->create_sql ? summa_sql__strdup(si->create_sql) : nullptr;
            di->col_idx             = si->col_idx;
            di->unique              = si->unique;
            di->is_auto             = si->is_auto;
            di->tree                = summa_sql__bt_new();
            if (!di->name || !di->table_name || (si->create_sql && !di->create_sql) || !di->tree) {
                summa_sql__state_free(out);
                return SUMMA_SQL_ERR_NOMEM;
            }
            SummaSqlTable* tbl = summa_sql__find_table(out, di->table_name);
            if (tbl) {
                for (size_t r = 0u; r < tbl->row_count; ++r) {
                    if (!summa_sql__bt_insert(di->tree, &tbl->rows[r].cells[di->col_idx], tbl->rows[r].rowid)) {
                        summa_sql__state_free(out);
                        return SUMMA_SQL_ERR_NOMEM;
                    }
                }
            }
        }
    }
    return SUMMA_SQL_OK;
}

static bool summa_sql__add_index(SummaSqlDb*    db,
                                 const char*    idx_name,
                                 SummaSqlTable* tbl,
                                 size_t         col_idx,
                                 bool           unique,
                                 bool           is_auto,
                                 const char*    create_sql,
                                 SummaSqlError* out_err) {
    SummaSqlBTree* bt = summa_sql__bt_new();
    if (!bt) {
        *out_err = SUMMA_SQL_ERR_NOMEM;
        return false;
    }
    for (size_t r = 0u; r < tbl->row_count; ++r) {
        const SummaSqlValue* v = &tbl->rows[r].cells[col_idx];
        if (unique && v->type != SUMMA_SQL_VAL_NULL && summa_sql__bt_has_key(bt->root, v)) {
            summa_sql__bt_free(bt);
            summa_sql__set_err(db, "duplicate value violates unique index");
            *out_err = SUMMA_SQL_ERR_CONSTRAINT;
            return false;
        }
        if (!summa_sql__bt_insert(bt, v, tbl->rows[r].rowid)) {
            summa_sql__bt_free(bt);
            *out_err = SUMMA_SQL_ERR_NOMEM;
            return false;
        }
    }
    SummaSqlIndex* next =
        (SummaSqlIndex*)realloc(db->state.indexes, (db->state.index_count + 1u) * sizeof(SummaSqlIndex));
    if (!next) {
        summa_sql__bt_free(bt);
        *out_err = SUMMA_SQL_ERR_NOMEM;
        return false;
    }
    db->state.indexes = next;
    SummaSqlIndex* ix = &db->state.indexes[db->state.index_count];
    memset(ix, 0, sizeof(*ix));
    ix->name       = summa_sql__strdup(idx_name);
    ix->table_name = summa_sql__strdup(tbl->name);
    ix->create_sql = create_sql ? summa_sql__strdup(create_sql) : nullptr;
    ix->col_idx    = col_idx;
    ix->unique     = unique;
    ix->is_auto    = is_auto;
    ix->tree       = bt;
    if (!ix->name || !ix->table_name || (create_sql && !ix->create_sql)) {
        summa_sql__index_free(ix);
        *out_err = SUMMA_SQL_ERR_NOMEM;
        return false;
    }
    db->state.index_count++;
    return true;
}

static bool summa_sql__table_insert_sorted(SummaSqlTable* t, SummaSqlRow row) {
    if (t->row_count == t->row_cap) {
        size_t       cap  = t->row_cap == 0u ? 16u : t->row_cap * 2u;
        SummaSqlRow* next = (SummaSqlRow*)realloc(t->rows, cap * sizeof(SummaSqlRow));
        if (!next) {
            return false;
        }
        t->rows    = next;
        t->row_cap = cap;
    }
    size_t pos = t->row_count;
    if (pos > 0u && t->rows[pos - 1u].rowid > row.rowid) {
        size_t lo = 0u, hi = pos;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2u;
            if (t->rows[mid].rowid < row.rowid) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        pos = lo;
        memmove(&t->rows[pos + 1u], &t->rows[pos], (t->row_count - pos) * sizeof(SummaSqlRow));
    }
    t->rows[pos] = row;
    t->row_count++;
    return true;
}

/* ── WAL Frame Recording & Replay ─────────────────────────────────────────── */

static bool summa_sql__wal_record_ddl(SummaSqlBuf* ops, uint32_t* op_count, const char* sql) {
    if (!summa_sql__buf_u8(ops, SUMMA_SQL__WAL_OP_DDL) || !summa_sql__buf_str(ops, sql)) {
        return false;
    }
    (*op_count)++;
    return true;
}

static bool summa_sql__wal_record_row(SummaSqlBuf*         ops,
                                      uint32_t*            op_count,
                                      uint8_t              kind,
                                      const char*          tbl,
                                      uint64_t             rowid,
                                      const SummaSqlValue* cells,
                                      size_t               ncols) {
    if (!summa_sql__buf_u8(ops, kind) || !summa_sql__buf_str(ops, tbl) || !summa_sql__buf_u64(ops, rowid) ||
        !summa_sql__buf_u32(ops, (uint32_t)ncols)) {
        return false;
    }
    for (size_t c = 0u; c < ncols; ++c) {
        if (!summa_sql__buf_val(ops, &cells[c])) {
            return false;
        }
    }
    (*op_count)++;
    return true;
}

static bool summa_sql__wal_record_delete(SummaSqlBuf* ops, uint32_t* op_count, const char* tbl, uint64_t rowid) {
    if (!summa_sql__buf_u8(ops, SUMMA_SQL__WAL_OP_DELETE) || !summa_sql__buf_str(ops, tbl) ||
        !summa_sql__buf_u64(ops, rowid)) {
        return false;
    }
    (*op_count)++;
    return true;
}

static SummaSqlError
summa_sql__wal_flush_frame(SummaSqlDb* db, FILE* fp, const SummaSqlBuf* ops, uint32_t op_count, uint64_t* add_bytes) {
    if (!fp || op_count == 0u) {
        return SUMMA_SQL_OK;
    }
    SummaSqlBuf payload = {0};
    if (!summa_sql__buf_u32(&payload, op_count) || !summa_sql__buf_append(&payload, ops->data, ops->len)) {
        free(payload.data);
        return SUMMA_SQL_ERR_NOMEM;
    }
    uint32_t crc    = summa_sql__crc32(payload.data, payload.len);
    uint8_t  hdr[8] = {
        (uint8_t)(payload.len & 0xFFu),
        (uint8_t)((payload.len >> 8u) & 0xFFu),
        (uint8_t)((payload.len >> 16u) & 0xFFu),
        (uint8_t)((payload.len >> 24u) & 0xFFu),
        (uint8_t)(crc & 0xFFu),
        (uint8_t)((crc >> 8u) & 0xFFu),
        (uint8_t)((crc >> 16u) & 0xFFu),
        (uint8_t)((crc >> 24u) & 0xFFu),
    };
    if (fwrite(hdr, 1u, sizeof(hdr), fp) != sizeof(hdr) || fwrite(payload.data, 1u, payload.len, fp) != payload.len ||
        fflush(fp) != 0) {
        free(payload.data);
        summa_sql__set_err(db, "failed writing wal frame");
        return SUMMA_SQL_ERR_IO;
    }
#ifndef _WIN32
    if (db->opts.sync_mode == SUMMA_SQL_SYNC_COMMIT) {
        (void)fsync(fileno(fp));
    }
#endif
    if (add_bytes) {
        *add_bytes += (uint64_t)(sizeof(hdr) + payload.len);
    }
    free(payload.data);
    return SUMMA_SQL_OK;
}

/* ── Lexer ────────────────────────────────────────────────────────────────── */

typedef enum {
    TOK_EOF = 0,
    TOK_INT,
    TOK_REAL,
    TOK_STRING,
    TOK_BLOB,
    TOK_IDENT,
    TOK_PARAM,
    TOK_LPAREN,
    TOK_RPAREN,
    TOK_COMMA,
    TOK_SEMI,
    TOK_DOT,
    TOK_STAR,
    TOK_PLUS,
    TOK_MINUS,
    TOK_SLASH,
    TOK_PERCENT,
    TOK_CONCAT,
    TOK_EQ,
    TOK_NEQ,
    TOK_LT,
    TOK_LE,
    TOK_GT,
    TOK_GE,
    TOK_BAD,
} SummaSqlTokKind;

typedef struct {
    SummaSqlTokKind kind;
    const char*     start;
    size_t          len;
    int64_t         int_val;
    double          real_val;
    char*           str_val; /* owned for STRING */
    uint8_t*        blob_val;
    size_t          blob_len;
    size_t          param_idx; /* 0 = positional ?, else 1-based */
} SummaSqlTok;

typedef struct {
    const char* src;
    size_t      len;
    size_t      pos;
    SummaSqlTok cur;
    size_t      stmt_start;
} SummaSqlLexer;

static void summa_sql__tok_free(SummaSqlTok* t) {
    free(t->str_val);
    free(t->blob_val);
    t->str_val  = nullptr;
    t->blob_val = nullptr;
    t->blob_len = 0u;
}

static int summa_sql__hex_val(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

static void summa_sql__lex_skip_ws(SummaSqlLexer* lx) {
    while (lx->pos < lx->len) {
        char ch = lx->src[lx->pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            lx->pos++;
            continue;
        }
        if (ch == '-' && lx->pos + 1u < lx->len && lx->src[lx->pos + 1u] == '-') {
            lx->pos += 2u;
            while (lx->pos < lx->len && lx->src[lx->pos] != '\n') {
                lx->pos++;
            }
            continue;
        }
        if (ch == '/' && lx->pos + 1u < lx->len && lx->src[lx->pos + 1u] == '*') {
            lx->pos += 2u;
            while (lx->pos + 1u < lx->len && !(lx->src[lx->pos] == '*' && lx->src[lx->pos + 1u] == '/')) {
                lx->pos++;
            }
            if (lx->pos + 1u < lx->len) {
                lx->pos += 2u;
            }
            continue;
        }
        break;
    }
}

static void summa_sql__lex_next(SummaSqlLexer* lx) {
    summa_sql__tok_free(&lx->cur);
    memset(&lx->cur, 0, sizeof(lx->cur));
    summa_sql__lex_skip_ws(lx);
    if (lx->pos >= lx->len) {
        lx->cur.kind  = TOK_EOF;
        lx->cur.start = lx->src + lx->len;
        return;
    }
    size_t st     = lx->pos;
    char   ch     = lx->src[lx->pos++];
    lx->cur.start = lx->src + st;

    if ((ch == 'x' || ch == 'X') && lx->pos < lx->len && lx->src[lx->pos] == '\'') {
        lx->pos++;
        size_t hs = lx->pos;
        while (lx->pos < lx->len && lx->src[lx->pos] != '\'') {
            lx->pos++;
        }
        size_t hlen = lx->pos - hs;
        if (lx->pos >= lx->len || (hlen % 2u) != 0u) {
            lx->cur.kind = TOK_BAD;
            return;
        }
        lx->pos++;
        size_t   blen = hlen / 2u;
        uint8_t* blob = blen > 0u ? (uint8_t*)malloc(blen) : nullptr;
        if (blen > 0u && !blob) {
            lx->cur.kind = TOK_BAD;
            return;
        }
        for (size_t i = 0u; i < blen; ++i) {
            int hi = summa_sql__hex_val(lx->src[hs + i * 2u]);
            int lo = summa_sql__hex_val(lx->src[hs + i * 2u + 1u]);
            if (hi < 0 || lo < 0) {
                free(blob);
                lx->cur.kind = TOK_BAD;
                return;
            }
            blob[i] = (uint8_t)((hi << 4) | lo);
        }
        lx->cur.kind     = TOK_BLOB;
        lx->cur.blob_val = blob;
        lx->cur.blob_len = blen;
        lx->cur.len      = lx->pos - st;
        return;
    }

    if (ch == '\'') {
        SummaSqlBuf sb = {0};
        for (;;) {
            if (lx->pos >= lx->len) {
                free(sb.data);
                lx->cur.kind = TOK_BAD;
                return;
            }
            char c = lx->src[lx->pos++];
            if (c == '\'') {
                if (lx->pos < lx->len && lx->src[lx->pos] == '\'') {
                    lx->pos++;
                    if (!summa_sql__sbuf_append(&sb, "'", 1u)) {
                        free(sb.data);
                        lx->cur.kind = TOK_BAD;
                        return;
                    }
                    continue;
                }
                break;
            }
            if (!summa_sql__sbuf_append(&sb, &c, 1u)) {
                free(sb.data);
                lx->cur.kind = TOK_BAD;
                return;
            }
        }
        if (!sb.data && !summa_sql__sbuf_append(&sb, "", 0u)) {
            lx->cur.kind = TOK_BAD;
            return;
        }
        lx->cur.kind    = TOK_STRING;
        lx->cur.str_val = (char*)sb.data;
        lx->cur.len     = sb.len;
        return;
    }

    if (isdigit((unsigned char)ch)) {
        bool is_real = false;
        while (lx->pos < lx->len && isdigit((unsigned char)lx->src[lx->pos])) {
            lx->pos++;
        }
        if (lx->pos < lx->len && lx->src[lx->pos] == '.') {
            is_real = true;
            lx->pos++;
            while (lx->pos < lx->len && isdigit((unsigned char)lx->src[lx->pos])) {
                lx->pos++;
            }
        }
        if (lx->pos < lx->len && (lx->src[lx->pos] == 'e' || lx->src[lx->pos] == 'E')) {
            is_real = true;
            lx->pos++;
            if (lx->pos < lx->len && (lx->src[lx->pos] == '+' || lx->src[lx->pos] == '-')) {
                lx->pos++;
            }
            while (lx->pos < lx->len && isdigit((unsigned char)lx->src[lx->pos])) {
                lx->pos++;
            }
        }
        size_t n   = lx->pos - st;
        char*  tmp = summa_sql__strndup(lx->src + st, n);
        if (!tmp) {
            lx->cur.kind = TOK_BAD;
            return;
        }
        lx->cur.len = n;
        if (is_real) {
            lx->cur.kind     = TOK_REAL;
            lx->cur.real_val = strtod(tmp, nullptr);
        } else {
            lx->cur.kind    = TOK_INT;
            lx->cur.int_val = strtoll(tmp, nullptr, 10);
        }
        free(tmp);
        return;
    }

    if (isalpha((unsigned char)ch) || ch == '_') {
        while (lx->pos < lx->len && (isalnum((unsigned char)lx->src[lx->pos]) || lx->src[lx->pos] == '_')) {
            lx->pos++;
        }
        lx->cur.kind = TOK_IDENT;
        lx->cur.len  = lx->pos - st;
        return;
    }

    if (ch == '"') {
        size_t is = lx->pos;
        while (lx->pos < lx->len && lx->src[lx->pos] != '"') {
            lx->pos++;
        }
        if (lx->pos >= lx->len) {
            lx->cur.kind = TOK_BAD;
            return;
        }
        lx->cur.kind  = TOK_IDENT;
        lx->cur.start = lx->src + is;
        lx->cur.len   = lx->pos - is;
        lx->pos++;
        return;
    }

    if (ch == '?') {
        size_t idx = 0u;
        while (lx->pos < lx->len && isdigit((unsigned char)lx->src[lx->pos])) {
            idx = idx * 10u + (size_t)(lx->src[lx->pos] - '0');
            lx->pos++;
        }
        lx->cur.kind      = TOK_PARAM;
        lx->cur.param_idx = idx;
        lx->cur.len       = lx->pos - st;
        return;
    }

    lx->cur.len = 1u;
    switch (ch) {
    case '(':
        lx->cur.kind = TOK_LPAREN;
        return;
    case ')':
        lx->cur.kind = TOK_RPAREN;
        return;
    case ',':
        lx->cur.kind = TOK_COMMA;
        return;
    case ';':
        lx->cur.kind = TOK_SEMI;
        return;
    case '.':
        lx->cur.kind = TOK_DOT;
        return;
    case '*':
        lx->cur.kind = TOK_STAR;
        return;
    case '+':
        lx->cur.kind = TOK_PLUS;
        return;
    case '-':
        lx->cur.kind = TOK_MINUS;
        return;
    case '/':
        lx->cur.kind = TOK_SLASH;
        return;
    case '%':
        lx->cur.kind = TOK_PERCENT;
        return;
    case '|':
        if (lx->pos < lx->len && lx->src[lx->pos] == '|') {
            lx->pos++;
            lx->cur.kind = TOK_CONCAT;
            lx->cur.len  = 2u;
            return;
        }
        break;
    case '=':
        if (lx->pos < lx->len && lx->src[lx->pos] == '=') {
            lx->pos++;
            lx->cur.len = 2u;
        }
        lx->cur.kind = TOK_EQ;
        return;
    case '!':
        if (lx->pos < lx->len && lx->src[lx->pos] == '=') {
            lx->pos++;
            lx->cur.kind = TOK_NEQ;
            lx->cur.len  = 2u;
            return;
        }
        break;
    case '<':
        if (lx->pos < lx->len && lx->src[lx->pos] == '=') {
            lx->pos++;
            lx->cur.kind = TOK_LE;
            lx->cur.len  = 2u;
            return;
        }
        if (lx->pos < lx->len && lx->src[lx->pos] == '>') {
            lx->pos++;
            lx->cur.kind = TOK_NEQ;
            lx->cur.len  = 2u;
            return;
        }
        lx->cur.kind = TOK_LT;
        return;
    case '>':
        if (lx->pos < lx->len && lx->src[lx->pos] == '=') {
            lx->pos++;
            lx->cur.kind = TOK_GE;
            lx->cur.len  = 2u;
            return;
        }
        lx->cur.kind = TOK_GT;
        return;
    default:
        break;
    }
    lx->cur.kind = TOK_BAD;
}

static bool summa_sql__tok_is_kw(const SummaSqlTok* t, const char* kw) {
    if (t->kind != TOK_IDENT) {
        return false;
    }
    size_t klen = strlen(kw);
    if (t->len != klen) {
        return false;
    }
    for (size_t i = 0u; i < klen; ++i) {
        unsigned char a = (unsigned char)t->start[i];
        unsigned char b = (unsigned char)kw[i];
        if (a >= 'A' && a <= 'Z') {
            a = (unsigned char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (unsigned char)(b - 'A' + 'a');
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

static bool summa_sql__lex_match_kw(SummaSqlLexer* lx, const char* kw) {
    if (summa_sql__tok_is_kw(&lx->cur, kw)) {
        summa_sql__lex_next(lx);
        return true;
    }
    return false;
}

static char* summa_sql__lex_take_ident(SummaSqlLexer* lx) {
    if (lx->cur.kind != TOK_IDENT) {
        return nullptr;
    }
    char* s = summa_sql__strndup(lx->cur.start, lx->cur.len);
    summa_sql__lex_next(lx);
    return s;
}

/* ── AST ──────────────────────────────────────────────────────────────────── */

typedef enum {
    EXPR_LITERAL = 0,
    EXPR_PARAM,
    EXPR_COL,
    EXPR_UNARY,
    EXPR_BIN,
    EXPR_IS_NULL,
    EXPR_IN,
    EXPR_BETWEEN,
    EXPR_LIKE,
    EXPR_CASE,
    EXPR_CALL,
} SummaSqlExprKind;

typedef enum {
    UN_NEG = 0,
    UN_POS,
    UN_NOT,
} SummaSqlUnOp;

typedef enum {
    BIN_ADD = 0,
    BIN_SUB,
    BIN_MUL,
    BIN_DIV,
    BIN_MOD,
    BIN_CONCAT,
    BIN_EQ,
    BIN_NEQ,
    BIN_LT,
    BIN_LE,
    BIN_GT,
    BIN_GE,
    BIN_AND,
    BIN_OR,
} SummaSqlBinOp;

typedef struct SummaSqlExpr SummaSqlExpr;

typedef struct {
    SummaSqlExpr* when_expr;
    SummaSqlExpr* then_expr;
} SummaSqlCaseBranch;

struct SummaSqlExpr {
    SummaSqlExprKind kind;
    union {
        SummaSqlValue lit;
        size_t        param_idx; /* 1-based */
        struct {
            char* tbl;
            char* col;
        } col;
        struct {
            SummaSqlUnOp  op;
            SummaSqlExpr* operand;
        } unary;
        struct {
            SummaSqlBinOp op;
            SummaSqlExpr* lhs;
            SummaSqlExpr* rhs;
        } bin;
        struct {
            SummaSqlExpr* operand;
            bool          negated;
        } is_null;
        struct {
            SummaSqlExpr*  operand;
            SummaSqlExpr** items;
            size_t         item_count;
            bool           negated;
        } in_list;
        struct {
            SummaSqlExpr* operand;
            SummaSqlExpr* lo;
            SummaSqlExpr* hi;
            bool          negated;
        } between;
        struct {
            SummaSqlExpr* operand;
            SummaSqlExpr* pattern;
            bool          negated;
        } like;
        struct {
            SummaSqlExpr*       subject;
            SummaSqlCaseBranch* branches;
            size_t              branch_count;
            SummaSqlExpr*       else_expr;
        } case_expr;
        struct {
            char*          name;
            SummaSqlExpr** args;
            size_t         arg_count;
            bool           star;
            bool           distinct;
        } call;
    } as;
};

static void summa_sql__expr_free(SummaSqlExpr* e) {
    if (!e) {
        return;
    }
    switch (e->kind) {
    case EXPR_LITERAL:
        summa_sql_value_free(&e->as.lit);
        break;
    case EXPR_COL:
        free(e->as.col.tbl);
        free(e->as.col.col);
        break;
    case EXPR_UNARY:
        summa_sql__expr_free(e->as.unary.operand);
        break;
    case EXPR_BIN:
        summa_sql__expr_free(e->as.bin.lhs);
        summa_sql__expr_free(e->as.bin.rhs);
        break;
    case EXPR_IS_NULL:
        summa_sql__expr_free(e->as.is_null.operand);
        break;
    case EXPR_IN:
        summa_sql__expr_free(e->as.in_list.operand);
        for (size_t i = 0u; i < e->as.in_list.item_count; ++i) {
            summa_sql__expr_free(e->as.in_list.items[i]);
        }
        free(e->as.in_list.items);
        break;
    case EXPR_BETWEEN:
        summa_sql__expr_free(e->as.between.operand);
        summa_sql__expr_free(e->as.between.lo);
        summa_sql__expr_free(e->as.between.hi);
        break;
    case EXPR_LIKE:
        summa_sql__expr_free(e->as.like.operand);
        summa_sql__expr_free(e->as.like.pattern);
        break;
    case EXPR_CASE:
        summa_sql__expr_free(e->as.case_expr.subject);
        for (size_t i = 0u; i < e->as.case_expr.branch_count; ++i) {
            summa_sql__expr_free(e->as.case_expr.branches[i].when_expr);
            summa_sql__expr_free(e->as.case_expr.branches[i].then_expr);
        }
        free(e->as.case_expr.branches);
        summa_sql__expr_free(e->as.case_expr.else_expr);
        break;
    case EXPR_CALL:
        free(e->as.call.name);
        for (size_t i = 0u; i < e->as.call.arg_count; ++i) {
            summa_sql__expr_free(e->as.call.args[i]);
        }
        free(e->as.call.args);
        break;
    case EXPR_PARAM:
        break;
    }
    free(e);
}

static bool summa_sql__is_agg_name(const char* name) {
    return summa_sql__strcasecmp(name, "COUNT") == 0 || summa_sql__strcasecmp(name, "SUM") == 0 ||
           summa_sql__strcasecmp(name, "AVG") == 0 || summa_sql__strcasecmp(name, "MIN") == 0 ||
           summa_sql__strcasecmp(name, "MAX") == 0;
}

static bool summa_sql__expr_has_agg(const SummaSqlExpr* e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case EXPR_CALL:
        if (summa_sql__is_agg_name(e->as.call.name)) {
            return true;
        }
        for (size_t i = 0u; i < e->as.call.arg_count; ++i) {
            if (summa_sql__expr_has_agg(e->as.call.args[i])) {
                return true;
            }
        }
        return false;
    case EXPR_UNARY:
        return summa_sql__expr_has_agg(e->as.unary.operand);
    case EXPR_BIN:
        return summa_sql__expr_has_agg(e->as.bin.lhs) || summa_sql__expr_has_agg(e->as.bin.rhs);
    case EXPR_IS_NULL:
        return summa_sql__expr_has_agg(e->as.is_null.operand);
    case EXPR_IN:
        if (summa_sql__expr_has_agg(e->as.in_list.operand)) {
            return true;
        }
        for (size_t i = 0u; i < e->as.in_list.item_count; ++i) {
            if (summa_sql__expr_has_agg(e->as.in_list.items[i])) {
                return true;
            }
        }
        return false;
    case EXPR_BETWEEN:
        return summa_sql__expr_has_agg(e->as.between.operand) || summa_sql__expr_has_agg(e->as.between.lo) ||
               summa_sql__expr_has_agg(e->as.between.hi);
    case EXPR_LIKE:
        return summa_sql__expr_has_agg(e->as.like.operand) || summa_sql__expr_has_agg(e->as.like.pattern);
    case EXPR_CASE:
        if (summa_sql__expr_has_agg(e->as.case_expr.subject) || summa_sql__expr_has_agg(e->as.case_expr.else_expr)) {
            return true;
        }
        for (size_t i = 0u; i < e->as.case_expr.branch_count; ++i) {
            if (summa_sql__expr_has_agg(e->as.case_expr.branches[i].when_expr) ||
                summa_sql__expr_has_agg(e->as.case_expr.branches[i].then_expr)) {
                return true;
            }
        }
        return false;
    case EXPR_LITERAL:
    case EXPR_PARAM:
    case EXPR_COL:
        return false;
    }
    return false;
}

/* ── Expression Parser ────────────────────────────────────────────────────── */

typedef struct {
    SummaSqlLexer* lx;
    SummaSqlDb*    db;
    size_t         next_param;
    bool           failed;
} SummaSqlParser;

static SummaSqlExpr* summa_sql__expr_new(SummaSqlExprKind kind) {
    SummaSqlExpr* e = (SummaSqlExpr*)calloc(1u, sizeof(SummaSqlExpr));
    if (e) {
        e->kind = kind;
    }
    return e;
}

static SummaSqlExpr* summa_sql__parse_or(SummaSqlParser* p);

static SummaSqlExpr* summa_sql__parse_primary(SummaSqlParser* p) {
    SummaSqlLexer* lx = p->lx;
    if (lx->cur.kind == TOK_LPAREN) {
        summa_sql__lex_next(lx);
        SummaSqlExpr* inner = summa_sql__parse_or(p);
        if (!inner || lx->cur.kind != TOK_RPAREN) {
            summa_sql__expr_free(inner);
            summa_sql__set_err(p->db, "expected ')'");
            p->failed = true;
            return nullptr;
        }
        summa_sql__lex_next(lx);
        return inner;
    }
    if (lx->cur.kind == TOK_INT) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit = summa_sql_val_int(lx->cur.int_val);
        summa_sql__lex_next(lx);
        return e;
    }
    if (lx->cur.kind == TOK_REAL) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit = summa_sql_val_real(lx->cur.real_val);
        summa_sql__lex_next(lx);
        return e;
    }
    if (lx->cur.kind == TOK_STRING) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit.type         = SUMMA_SQL_VAL_TEXT;
        e->as.lit.as.text.data = lx->cur.str_val;
        e->as.lit.as.text.len  = lx->cur.len;
        lx->cur.str_val        = nullptr;
        summa_sql__lex_next(lx);
        return e;
    }
    if (lx->cur.kind == TOK_BLOB) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit.type         = SUMMA_SQL_VAL_BLOB;
        e->as.lit.as.blob.data = lx->cur.blob_val;
        e->as.lit.as.blob.len  = lx->cur.blob_len;
        lx->cur.blob_val       = nullptr;
        lx->cur.blob_len       = 0u;
        summa_sql__lex_next(lx);
        return e;
    }
    if (lx->cur.kind == TOK_PARAM) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_PARAM);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        if (lx->cur.param_idx > 0u) {
            e->as.param_idx = lx->cur.param_idx;
            if (lx->cur.param_idx >= p->next_param) {
                p->next_param = lx->cur.param_idx + 1u;
            }
        } else {
            e->as.param_idx = p->next_param++;
        }
        summa_sql__lex_next(lx);
        return e;
    }
    if (summa_sql__lex_match_kw(lx, "NULL")) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit = summa_sql_val_null();
        return e;
    }
    if (summa_sql__lex_match_kw(lx, "TRUE")) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit = summa_sql_val_int(1);
        return e;
    }
    if (summa_sql__lex_match_kw(lx, "FALSE")) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LITERAL);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        e->as.lit = summa_sql_val_int(0);
        return e;
    }
    if (summa_sql__lex_match_kw(lx, "CASE")) {
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_CASE);
        if (!e) {
            p->failed = true;
            return nullptr;
        }
        if (!summa_sql__tok_is_kw(&lx->cur, "WHEN")) {
            e->as.case_expr.subject = summa_sql__parse_or(p);
            if (!e->as.case_expr.subject) {
                summa_sql__expr_free(e);
                return nullptr;
            }
        }
        while (summa_sql__lex_match_kw(lx, "WHEN")) {
            SummaSqlExpr* w = summa_sql__parse_or(p);
            if (!w || !summa_sql__lex_match_kw(lx, "THEN")) {
                summa_sql__expr_free(w);
                summa_sql__expr_free(e);
                summa_sql__set_err(p->db, "expected THEN in CASE");
                p->failed = true;
                return nullptr;
            }
            SummaSqlExpr* th = summa_sql__parse_or(p);
            if (!th) {
                summa_sql__expr_free(w);
                summa_sql__expr_free(e);
                return nullptr;
            }
            SummaSqlCaseBranch* next = (SummaSqlCaseBranch*)realloc(
                e->as.case_expr.branches, (e->as.case_expr.branch_count + 1u) * sizeof(SummaSqlCaseBranch));
            if (!next) {
                summa_sql__expr_free(w);
                summa_sql__expr_free(th);
                summa_sql__expr_free(e);
                p->failed = true;
                return nullptr;
            }
            e->as.case_expr.branches                                 = next;
            e->as.case_expr.branches[e->as.case_expr.branch_count++] = (SummaSqlCaseBranch){w, th};
        }
        if (summa_sql__lex_match_kw(lx, "ELSE")) {
            e->as.case_expr.else_expr = summa_sql__parse_or(p);
            if (!e->as.case_expr.else_expr) {
                summa_sql__expr_free(e);
                return nullptr;
            }
        }
        if (!summa_sql__lex_match_kw(lx, "END")) {
            summa_sql__expr_free(e);
            summa_sql__set_err(p->db, "expected END in CASE");
            p->failed = true;
            return nullptr;
        }
        return e;
    }
    if (lx->cur.kind == TOK_IDENT) {
        char* name = summa_sql__lex_take_ident(lx);
        if (!name) {
            p->failed = true;
            return nullptr;
        }
        if (lx->cur.kind == TOK_LPAREN) {
            summa_sql__lex_next(lx);
            SummaSqlExpr* e = summa_sql__expr_new(EXPR_CALL);
            if (!e) {
                free(name);
                p->failed = true;
                return nullptr;
            }
            e->as.call.name = name;
            if (lx->cur.kind != TOK_RPAREN) {
                if (lx->cur.kind == TOK_STAR) {
                    e->as.call.star = true;
                    summa_sql__lex_next(lx);
                } else {
                    if (summa_sql__lex_match_kw(lx, "DISTINCT")) {
                        e->as.call.distinct = true;
                    }
                    for (;;) {
                        SummaSqlExpr* arg = summa_sql__parse_or(p);
                        if (!arg) {
                            summa_sql__expr_free(e);
                            return nullptr;
                        }
                        SummaSqlExpr** next = (SummaSqlExpr**)realloc(
                            e->as.call.args, (e->as.call.arg_count + 1u) * sizeof(SummaSqlExpr*));
                        if (!next) {
                            summa_sql__expr_free(arg);
                            summa_sql__expr_free(e);
                            p->failed = true;
                            return nullptr;
                        }
                        e->as.call.args                         = next;
                        e->as.call.args[e->as.call.arg_count++] = arg;
                        if (lx->cur.kind == TOK_COMMA) {
                            summa_sql__lex_next(lx);
                            continue;
                        }
                        break;
                    }
                }
            }
            if (lx->cur.kind != TOK_RPAREN) {
                summa_sql__expr_free(e);
                summa_sql__set_err(p->db, "expected ')' after function arguments");
                p->failed = true;
                return nullptr;
            }
            summa_sql__lex_next(lx);
            return e;
        }
        if (lx->cur.kind == TOK_DOT) {
            summa_sql__lex_next(lx);
            char* col = summa_sql__lex_take_ident(lx);
            if (!col) {
                free(name);
                summa_sql__set_err(p->db, "expected column name after '.'");
                p->failed = true;
                return nullptr;
            }
            SummaSqlExpr* e = summa_sql__expr_new(EXPR_COL);
            if (!e) {
                free(name);
                free(col);
                p->failed = true;
                return nullptr;
            }
            e->as.col.tbl = name;
            e->as.col.col = col;
            return e;
        }
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_COL);
        if (!e) {
            free(name);
            p->failed = true;
            return nullptr;
        }
        e->as.col.col = name;
        return e;
    }

    summa_sql__set_err(p->db, "unexpected token in expression");
    p->failed = true;
    return nullptr;
}

static SummaSqlExpr* summa_sql__parse_unary(SummaSqlParser* p) {
    if (p->lx->cur.kind == TOK_MINUS || p->lx->cur.kind == TOK_PLUS) {
        SummaSqlUnOp op = (p->lx->cur.kind == TOK_MINUS) ? UN_NEG : UN_POS;
        summa_sql__lex_next(p->lx);
        SummaSqlExpr* rhs = summa_sql__parse_unary(p);
        if (!rhs) {
            return nullptr;
        }
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_UNARY);
        if (!e) {
            summa_sql__expr_free(rhs);
            p->failed = true;
            return nullptr;
        }
        e->as.unary.op      = op;
        e->as.unary.operand = rhs;
        return e;
    }
    if (summa_sql__lex_match_kw(p->lx, "NOT")) {
        SummaSqlExpr* rhs = summa_sql__parse_unary(p);
        if (!rhs) {
            return nullptr;
        }
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_UNARY);
        if (!e) {
            summa_sql__expr_free(rhs);
            p->failed = true;
            return nullptr;
        }
        e->as.unary.op      = UN_NOT;
        e->as.unary.operand = rhs;
        return e;
    }
    return summa_sql__parse_primary(p);
}

static SummaSqlExpr* summa_sql__make_bin(SummaSqlParser* p, SummaSqlBinOp op, SummaSqlExpr* lhs, SummaSqlExpr* rhs) {
    if (!rhs) {
        summa_sql__expr_free(lhs);
        return nullptr;
    }
    SummaSqlExpr* e = summa_sql__expr_new(EXPR_BIN);
    if (!e) {
        summa_sql__expr_free(lhs);
        summa_sql__expr_free(rhs);
        p->failed = true;
        return nullptr;
    }
    e->as.bin.op  = op;
    e->as.bin.lhs = lhs;
    e->as.bin.rhs = rhs;
    return e;
}

static SummaSqlExpr* summa_sql__parse_mul(SummaSqlParser* p) {
    SummaSqlExpr* lhs = summa_sql__parse_unary(p);
    while (lhs && (p->lx->cur.kind == TOK_STAR || p->lx->cur.kind == TOK_SLASH || p->lx->cur.kind == TOK_PERCENT)) {
        SummaSqlBinOp op = p->lx->cur.kind == TOK_STAR ? BIN_MUL : (p->lx->cur.kind == TOK_SLASH ? BIN_DIV : BIN_MOD);
        summa_sql__lex_next(p->lx);
        lhs = summa_sql__make_bin(p, op, lhs, summa_sql__parse_unary(p));
    }
    return lhs;
}

static SummaSqlExpr* summa_sql__parse_add(SummaSqlParser* p) {
    SummaSqlExpr* lhs = summa_sql__parse_mul(p);
    while (lhs && (p->lx->cur.kind == TOK_PLUS || p->lx->cur.kind == TOK_MINUS || p->lx->cur.kind == TOK_CONCAT)) {
        SummaSqlBinOp op =
            p->lx->cur.kind == TOK_PLUS ? BIN_ADD : (p->lx->cur.kind == TOK_MINUS ? BIN_SUB : BIN_CONCAT);
        summa_sql__lex_next(p->lx);
        lhs = summa_sql__make_bin(p, op, lhs, summa_sql__parse_mul(p));
    }
    return lhs;
}

static SummaSqlExpr* summa_sql__parse_cmp(SummaSqlParser* p) {
    SummaSqlExpr* lhs = summa_sql__parse_add(p);
    if (!lhs) {
        return nullptr;
    }
    if (summa_sql__lex_match_kw(p->lx, "IS")) {
        bool neg = summa_sql__lex_match_kw(p->lx, "NOT");
        if (!summa_sql__lex_match_kw(p->lx, "NULL")) {
            summa_sql__expr_free(lhs);
            summa_sql__set_err(p->db, "expected NULL after IS");
            p->failed = true;
            return nullptr;
        }
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_IS_NULL);
        if (!e) {
            summa_sql__expr_free(lhs);
            p->failed = true;
            return nullptr;
        }
        e->as.is_null.operand = lhs;
        e->as.is_null.negated = neg;
        return e;
    }
    bool neg = false;
    if (summa_sql__tok_is_kw(&p->lx->cur, "NOT")) {
        SummaSqlLexer save = *p->lx;
        save.cur.str_val   = nullptr;
        save.cur.blob_val  = nullptr;
        summa_sql__lex_next(p->lx);
        if (summa_sql__tok_is_kw(&p->lx->cur, "IN") || summa_sql__tok_is_kw(&p->lx->cur, "BETWEEN") ||
            summa_sql__tok_is_kw(&p->lx->cur, "LIKE")) {
            neg = true;
        } else {
            summa_sql__tok_free(&p->lx->cur);
            *p->lx = save;
            return lhs;
        }
    }
    if (summa_sql__lex_match_kw(p->lx, "IN")) {
        if (p->lx->cur.kind != TOK_LPAREN) {
            summa_sql__expr_free(lhs);
            summa_sql__set_err(p->db, "expected '(' after IN");
            p->failed = true;
            return nullptr;
        }
        summa_sql__lex_next(p->lx);
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_IN);
        if (!e) {
            summa_sql__expr_free(lhs);
            p->failed = true;
            return nullptr;
        }
        e->as.in_list.operand = lhs;
        e->as.in_list.negated = neg;
        if (p->lx->cur.kind != TOK_RPAREN) {
            for (;;) {
                SummaSqlExpr* it = summa_sql__parse_or(p);
                if (!it) {
                    summa_sql__expr_free(e);
                    return nullptr;
                }
                SummaSqlExpr** next = (SummaSqlExpr**)realloc(e->as.in_list.items,
                                                              (e->as.in_list.item_count + 1u) * sizeof(SummaSqlExpr*));
                if (!next) {
                    summa_sql__expr_free(it);
                    summa_sql__expr_free(e);
                    p->failed = true;
                    return nullptr;
                }
                e->as.in_list.items                             = next;
                e->as.in_list.items[e->as.in_list.item_count++] = it;
                if (p->lx->cur.kind == TOK_COMMA) {
                    summa_sql__lex_next(p->lx);
                    continue;
                }
                break;
            }
        }
        if (p->lx->cur.kind != TOK_RPAREN) {
            summa_sql__expr_free(e);
            summa_sql__set_err(p->db, "expected ')' after IN list");
            p->failed = true;
            return nullptr;
        }
        summa_sql__lex_next(p->lx);
        return e;
    }
    if (summa_sql__lex_match_kw(p->lx, "BETWEEN")) {
        SummaSqlExpr* lo = summa_sql__parse_add(p);
        if (!lo || !summa_sql__lex_match_kw(p->lx, "AND")) {
            summa_sql__expr_free(lo);
            summa_sql__expr_free(lhs);
            summa_sql__set_err(p->db, "expected AND in BETWEEN");
            p->failed = true;
            return nullptr;
        }
        SummaSqlExpr* hi = summa_sql__parse_add(p);
        if (!hi) {
            summa_sql__expr_free(lo);
            summa_sql__expr_free(lhs);
            return nullptr;
        }
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_BETWEEN);
        if (!e) {
            summa_sql__expr_free(hi);
            summa_sql__expr_free(lo);
            summa_sql__expr_free(lhs);
            p->failed = true;
            return nullptr;
        }
        e->as.between.operand = lhs;
        e->as.between.lo      = lo;
        e->as.between.hi      = hi;
        e->as.between.negated = neg;
        return e;
    }
    if (summa_sql__lex_match_kw(p->lx, "LIKE")) {
        SummaSqlExpr* pat = summa_sql__parse_add(p);
        if (!pat) {
            summa_sql__expr_free(lhs);
            return nullptr;
        }
        SummaSqlExpr* e = summa_sql__expr_new(EXPR_LIKE);
        if (!e) {
            summa_sql__expr_free(pat);
            summa_sql__expr_free(lhs);
            p->failed = true;
            return nullptr;
        }
        e->as.like.operand = lhs;
        e->as.like.pattern = pat;
        e->as.like.negated = neg;
        return e;
    }
    SummaSqlTokKind tk = p->lx->cur.kind;
    if (tk == TOK_EQ || tk == TOK_NEQ || tk == TOK_LT || tk == TOK_LE || tk == TOK_GT || tk == TOK_GE) {
        SummaSqlBinOp op =
            tk == TOK_EQ
                ? BIN_EQ
                : (tk == TOK_NEQ
                       ? BIN_NEQ
                       : (tk == TOK_LT ? BIN_LT : (tk == TOK_LE ? BIN_LE : (tk == TOK_GT ? BIN_GT : BIN_GE))));
        summa_sql__lex_next(p->lx);
        return summa_sql__make_bin(p, op, lhs, summa_sql__parse_add(p));
    }
    return lhs;
}

static SummaSqlExpr* summa_sql__parse_and(SummaSqlParser* p) {
    SummaSqlExpr* lhs = summa_sql__parse_cmp(p);
    while (lhs && summa_sql__lex_match_kw(p->lx, "AND")) {
        lhs = summa_sql__make_bin(p, BIN_AND, lhs, summa_sql__parse_cmp(p));
    }
    return lhs;
}

static SummaSqlExpr* summa_sql__parse_or(SummaSqlParser* p) {
    SummaSqlExpr* lhs = summa_sql__parse_and(p);
    while (lhs && summa_sql__lex_match_kw(p->lx, "OR")) {
        lhs = summa_sql__make_bin(p, BIN_OR, lhs, summa_sql__parse_and(p));
    }
    return lhs;
}

/* ── Evaluator Context ────────────────────────────────────────────────────── */

typedef struct {
    const char*          alias;
    const SummaSqlTable* tbl;
    size_t               row_idx;
    bool                 is_null_row;
} SummaSqlScopeTable;

typedef struct {
    SummaSqlDb*          db;
    const SummaSqlValue* params;
    size_t               param_count;
    SummaSqlScopeTable*  tables;
    size_t               table_count;
    /* Optional group rows for aggregate evaluation */
    const size_t* group_indices; /* packed row indexes for each table */
    size_t        group_count;
    bool          in_agg;
} SummaSqlEvalCtx;

static bool summa_sql__like_match(const char* str, size_t slen, const char* pat, size_t plen) {
    size_t si = 0u, pi = 0u, star_p = SIZE_MAX, star_s = 0u;
    while (si < slen) {
        if (pi < plen && pat[pi] == '%') {
            star_p = pi++;
            star_s = si;
        } else if (pi < plen &&
                   (pat[pi] == '_' || tolower((unsigned char)pat[pi]) == tolower((unsigned char)str[si]))) {
            ++pi;
            ++si;
        } else if (star_p != SIZE_MAX) {
            pi = star_p + 1u;
            si = ++star_s;
        } else {
            return false;
        }
    }
    while (pi < plen && pat[pi] == '%') {
        ++pi;
    }
    return pi == plen;
}

static SummaSqlError summa_sql__eval_expr(const SummaSqlEvalCtx* ctx, const SummaSqlExpr* e, SummaSqlValue* out);

static SummaSqlError summa_sql__eval_agg(const SummaSqlEvalCtx* ctx, const SummaSqlExpr* e, SummaSqlValue* out) {
    *out             = summa_sql_val_null();
    const char* name = e->as.call.name;
    size_t      n    = ctx->group_count;

    if (summa_sql__strcasecmp(name, "COUNT") == 0 && e->as.call.star) {
        *out = summa_sql_val_int((int64_t)n);
        return SUMMA_SQL_OK;
    }
    if (e->as.call.arg_count != 1u) {
        summa_sql__set_err(ctx->db, "aggregate expects 1 argument");
        return SUMMA_SQL_ERR_SEMANTIC;
    }

    int64_t        count    = 0;
    double         sum      = 0.0;
    bool           all_int  = true;
    int64_t        isum     = 0;
    bool           has_best = false;
    SummaSqlValue  best     = summa_sql_val_null();
    SummaSqlValue* seen     = nullptr;
    size_t         seen_n   = 0u;

    for (size_t gi = 0u; gi < n; ++gi) {
        SummaSqlScopeTable* saved = (SummaSqlScopeTable*)ctx->tables;
        size_t*             old_r = (size_t*)malloc(ctx->table_count * sizeof(size_t));
        bool*               old_n = (bool*)malloc(ctx->table_count * sizeof(bool));
        if (!old_r || !old_n) {
            free(old_r);
            free(old_n);
            free(seen);
            summa_sql_value_free(&best);
            return SUMMA_SQL_ERR_NOMEM;
        }
        for (size_t t = 0u; t < ctx->table_count; ++t) {
            old_r[t]             = saved[t].row_idx;
            old_n[t]             = saved[t].is_null_row;
            size_t enc           = ctx->group_indices[gi * ctx->table_count + t];
            saved[t].is_null_row = (enc == SIZE_MAX);
            saved[t].row_idx     = (enc == SIZE_MAX) ? 0u : enc;
        }
        SummaSqlValue v   = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.call.args[0], &v);
        for (size_t t = 0u; t < ctx->table_count; ++t) {
            saved[t].row_idx     = old_r[t];
            saved[t].is_null_row = old_n[t];
        }
        free(old_r);
        free(old_n);
        if (err != SUMMA_SQL_OK) {
            for (size_t k = 0u; k < seen_n; ++k) {
                summa_sql_value_free(&seen[k]);
            }
            free(seen);
            summa_sql_value_free(&best);
            return err;
        }
        if (v.type == SUMMA_SQL_VAL_NULL) {
            continue;
        }
        if (e->as.call.distinct) {
            bool dup = false;
            for (size_t k = 0u; k < seen_n; ++k) {
                if (summa_sql__val_cmp(&seen[k], &v) == 0) {
                    dup = true;
                    break;
                }
            }
            if (dup) {
                summa_sql_value_free(&v);
                continue;
            }
            SummaSqlValue* next = (SummaSqlValue*)realloc(seen, (seen_n + 1u) * sizeof(SummaSqlValue));
            if (!next) {
                summa_sql_value_free(&v);
                for (size_t k = 0u; k < seen_n; ++k) {
                    summa_sql_value_free(&seen[k]);
                }
                free(seen);
                summa_sql_value_free(&best);
                return SUMMA_SQL_ERR_NOMEM;
            }
            seen = next;
            (void)summa_sql__val_clone(&v, &seen[seen_n++]);
        }
        ++count;
        if (summa_sql__strcasecmp(name, "SUM") == 0 || summa_sql__strcasecmp(name, "AVG") == 0) {
            double  dv = 0.0;
            bool    ii = false;
            int64_t iv = 0;
            if (summa_sql__val_to_number(&v, &dv, &ii, &iv)) {
                sum += dv;
                if (ii && all_int) {
                    isum += iv;
                } else {
                    all_int = false;
                }
            }
        } else if (summa_sql__strcasecmp(name, "MIN") == 0) {
            if (!has_best || summa_sql__val_cmp(&v, &best) < 0) {
                summa_sql_value_free(&best);
                best     = v;
                v        = summa_sql_val_null();
                has_best = true;
            }
        } else if (summa_sql__strcasecmp(name, "MAX") == 0) {
            if (!has_best || summa_sql__val_cmp(&v, &best) > 0) {
                summa_sql_value_free(&best);
                best     = v;
                v        = summa_sql_val_null();
                has_best = true;
            }
        }
        summa_sql_value_free(&v);
    }

    for (size_t k = 0u; k < seen_n; ++k) {
        summa_sql_value_free(&seen[k]);
    }
    free(seen);

    if (summa_sql__strcasecmp(name, "COUNT") == 0) {
        summa_sql_value_free(&best);
        *out = summa_sql_val_int(count);
    } else if (summa_sql__strcasecmp(name, "SUM") == 0) {
        summa_sql_value_free(&best);
        *out = (count == 0) ? summa_sql_val_null() : (all_int ? summa_sql_val_int(isum) : summa_sql_val_real(sum));
    } else if (summa_sql__strcasecmp(name, "AVG") == 0) {
        summa_sql_value_free(&best);
        *out = (count == 0) ? summa_sql_val_null() : summa_sql_val_real(sum / (double)count);
    } else {
        *out = has_best ? best : summa_sql_val_null();
    }
    return SUMMA_SQL_OK;
}

static SummaSqlError summa_sql__eval_scalar(const SummaSqlEvalCtx* ctx, const SummaSqlExpr* e, SummaSqlValue* out) {
    const char*    name = e->as.call.name;
    size_t         argc = e->as.call.arg_count;
    SummaSqlValue* argv = argc > 0u ? (SummaSqlValue*)calloc(argc, sizeof(SummaSqlValue)) : nullptr;
    if (argc > 0u && !argv) {
        return SUMMA_SQL_ERR_NOMEM;
    }
    for (size_t i = 0u; i < argc; ++i) {
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.call.args[i], &argv[i]);
        if (err != SUMMA_SQL_OK) {
            for (size_t j = 0u; j <= i; ++j) {
                summa_sql_value_free(&argv[j]);
            }
            free(argv);
            return err;
        }
    }

    *out              = summa_sql_val_null();
    SummaSqlError err = SUMMA_SQL_OK;
    if (summa_sql__strcasecmp(name, "COALESCE") == 0) {
        for (size_t i = 0u; i < argc; ++i) {
            if (argv[i].type != SUMMA_SQL_VAL_NULL) {
                *out    = argv[i];
                argv[i] = summa_sql_val_null();
                break;
            }
        }
    } else if (summa_sql__strcasecmp(name, "IFNULL") == 0 && argc == 2u) {
        size_t pick = argv[0].type != SUMMA_SQL_VAL_NULL ? 0u : 1u;
        *out        = argv[pick];
        argv[pick]  = summa_sql_val_null();
    } else if (summa_sql__strcasecmp(name, "NULLIF") == 0 && argc == 2u) {
        if (summa_sql__val_cmp(&argv[0], &argv[1]) != 0) {
            *out    = argv[0];
            argv[0] = summa_sql_val_null();
        }
    } else if (summa_sql__strcasecmp(name, "ABS") == 0 && argc == 1u) {
        if (argv[0].type == SUMMA_SQL_VAL_INT) {
            int64_t v = argv[0].as.i;
            *out      = summa_sql_val_int(v < 0 ? -v : v);
        } else if (argv[0].type == SUMMA_SQL_VAL_REAL) {
            double v = argv[0].as.r;
            *out     = summa_sql_val_real(v < 0.0 ? -v : v);
        }
    } else if (summa_sql__strcasecmp(name, "LENGTH") == 0 && argc == 1u) {
        if (argv[0].type == SUMMA_SQL_VAL_TEXT) {
            *out = summa_sql_val_int((int64_t)argv[0].as.text.len);
        } else if (argv[0].type == SUMMA_SQL_VAL_BLOB) {
            *out = summa_sql_val_int((int64_t)argv[0].as.blob.len);
        }
    } else if ((summa_sql__strcasecmp(name, "LOWER") == 0 || summa_sql__strcasecmp(name, "UPPER") == 0) &&
               argc == 1u) {
        if (argv[0].type == SUMMA_SQL_VAL_TEXT) {
            bool  up = (summa_sql__strcasecmp(name, "UPPER") == 0);
            char* s  = summa_sql__strndup(argv[0].as.text.data, argv[0].as.text.len);
            if (!s) {
                err = SUMMA_SQL_ERR_NOMEM;
            } else {
                for (size_t i = 0u; i < argv[0].as.text.len; ++i) {
                    s[i] = (char)(up ? toupper((unsigned char)s[i]) : tolower((unsigned char)s[i]));
                }
                *out = (SummaSqlValue){.type = SUMMA_SQL_VAL_TEXT, .as.text = {s, argv[0].as.text.len}};
            }
        }
    } else if ((summa_sql__strcasecmp(name, "SUBSTR") == 0 || summa_sql__strcasecmp(name, "SUBSTRING") == 0) &&
               (argc == 2u || argc == 3u)) {
        if (argv[0].type == SUMMA_SQL_VAL_TEXT && argv[1].type == SUMMA_SQL_VAL_INT) {
            size_t  slen  = argv[0].as.text.len;
            int64_t st_i  = argv[1].as.i;
            size_t  start = st_i <= 1 ? 0u : ((size_t)(st_i - 1) > slen ? slen : (size_t)(st_i - 1));
            size_t  sub_l = slen - start;
            if (argc == 3u && argv[2].type == SUMMA_SQL_VAL_INT) {
                int64_t req = argv[2].as.i;
                sub_l       = req <= 0 ? 0u : ((size_t)req < sub_l ? (size_t)req : sub_l);
            }
            *out = summa_sql_val_text(argv[0].as.text.data + start, sub_l);
        }
    } else if (summa_sql__strcasecmp(name, "TRIM") == 0 && argc == 1u) {
        if (argv[0].type == SUMMA_SQL_VAL_TEXT) {
            size_t s = 0u, end = argv[0].as.text.len;
            while (s < end && isspace((unsigned char)argv[0].as.text.data[s])) {
                ++s;
            }
            while (end > s && isspace((unsigned char)argv[0].as.text.data[end - 1u])) {
                --end;
            }
            *out = summa_sql_val_text(argv[0].as.text.data + s, end - s);
        }
    } else if (summa_sql__strcasecmp(name, "TYPEOF") == 0 && argc == 1u) {
        const char* tname = "null";
        switch (argv[0].type) {
        case SUMMA_SQL_VAL_NULL:
            tname = "null";
            break;
        case SUMMA_SQL_VAL_INT:
            tname = "integer";
            break;
        case SUMMA_SQL_VAL_REAL:
            tname = "real";
            break;
        case SUMMA_SQL_VAL_TEXT:
            tname = "text";
            break;
        case SUMMA_SQL_VAL_BLOB:
            tname = "blob";
            break;
        }
        *out = summa_sql_val_text(tname, strlen(tname));
    } else if (summa_sql__strcasecmp(name, "ROUND") == 0 && (argc == 1u || argc == 2u)) {
        double v = 0.0;
        if (summa_sql__val_to_number(&argv[0], &v, nullptr, nullptr)) {
            int64_t prec = (argc == 2u && argv[1].type == SUMMA_SQL_VAL_INT && argv[1].as.i > 0) ? argv[1].as.i : 0;
            double  fac  = 1.0;
            for (int64_t k = 0; k < prec && k < 12; ++k) {
                fac *= 10.0;
            }
            double  scaled = v * fac;
            int64_t ri     = (int64_t)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
            *out           = (prec == 0) ? summa_sql_val_real((double)ri) : summa_sql_val_real((double)ri / fac);
        }
    } else if (summa_sql__strcasecmp(name, "REPLACE") == 0 && argc == 3u) {
        if (argv[0].type == SUMMA_SQL_VAL_TEXT && argv[1].type == SUMMA_SQL_VAL_TEXT &&
            argv[2].type == SUMMA_SQL_VAL_TEXT) {
            const char* src  = argv[0].as.text.data;
            size_t      slen = argv[0].as.text.len;
            const char* from = argv[1].as.text.data;
            size_t      flen = argv[1].as.text.len;
            const char* to   = argv[2].as.text.data;
            size_t      tlen = argv[2].as.text.len;
            if (flen == 0u) {
                *out = summa_sql_val_text(src, slen);
            } else {
                SummaSqlBuf sb = {0};
                size_t      p  = 0u;
                while (p < slen) {
                    if (p + flen <= slen && memcmp(src + p, from, flen) == 0) {
                        (void)summa_sql__sbuf_append(&sb, to, tlen);
                        p += flen;
                    } else {
                        (void)summa_sql__sbuf_append(&sb, src + p, 1u);
                        ++p;
                    }
                }
                *out = summa_sql_val_text(sb.data ? (const char*)sb.data : "", sb.len);
                free(sb.data);
            }
        }
    } else if (summa_sql__strcasecmp(name, "INSTR") == 0 && argc == 2u) {
        if (argv[0].type == SUMMA_SQL_VAL_TEXT && argv[1].type == SUMMA_SQL_VAL_TEXT) {
            size_t  slen = argv[0].as.text.len;
            size_t  nlen = argv[1].as.text.len;
            int64_t hit  = 0;
            if (nlen == 0u) {
                hit = 1;
            } else if (nlen <= slen) {
                for (size_t i = 0u; i + nlen <= slen; ++i) {
                    if (memcmp(argv[0].as.text.data + i, argv[1].as.text.data, nlen) == 0) {
                        hit = (int64_t)(i + 1u);
                        break;
                    }
                }
            }
            *out = summa_sql_val_int(hit);
        }
    } else {
        summa_sql__set_err(ctx->db, "unknown scalar function or invalid arity");
        err = SUMMA_SQL_ERR_SEMANTIC;
    }

    for (size_t i = 0u; i < argc; ++i) {
        summa_sql_value_free(&argv[i]);
    }
    free(argv);
    return err;
}

static SummaSqlError summa_sql__eval_expr(const SummaSqlEvalCtx* ctx, const SummaSqlExpr* e, SummaSqlValue* out) {
    *out = summa_sql_val_null();
    switch (e->kind) {
    case EXPR_LITERAL:
        return summa_sql__val_clone(&e->as.lit, out) ? SUMMA_SQL_OK : SUMMA_SQL_ERR_NOMEM;
    case EXPR_PARAM:
        if (e->as.param_idx == 0u || e->as.param_idx > ctx->param_count) {
            summa_sql__set_err(ctx->db, "parameter index out of range");
            return SUMMA_SQL_ERR_SEMANTIC;
        }
        return summa_sql__val_clone(&ctx->params[e->as.param_idx - 1u], out) ? SUMMA_SQL_OK : SUMMA_SQL_ERR_NOMEM;
    case EXPR_COL: {
        bool found = false;
        for (size_t t = 0u; t < ctx->table_count; ++t) {
            const SummaSqlScopeTable* st = &ctx->tables[t];
            if (e->as.col.tbl) {
                if (summa_sql__strcasecmp(st->alias, e->as.col.tbl) != 0 &&
                    summa_sql__strcasecmp(st->tbl->name, e->as.col.tbl) != 0) {
                    continue;
                }
            }
            int ci = summa_sql__find_col(st->tbl, e->as.col.col);
            if (ci >= 0) {
                if (found) {
                    summa_sql__set_err(ctx->db, "ambiguous column reference");
                    return SUMMA_SQL_ERR_SEMANTIC;
                }
                found = true;
                if (st->is_null_row) {
                    *out = summa_sql_val_null();
                } else if (!summa_sql__val_clone(&st->tbl->rows[st->row_idx].cells[ci], out)) {
                    return SUMMA_SQL_ERR_NOMEM;
                }
            }
        }
        if (!found) {
            summa_sql__set_err(ctx->db, "unknown column");
            return SUMMA_SQL_ERR_SEMANTIC;
        }
        return SUMMA_SQL_OK;
    }
    case EXPR_UNARY: {
        SummaSqlValue v   = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.unary.operand, &v);
        if (err != SUMMA_SQL_OK) {
            return err;
        }
        if (e->as.unary.op == UN_NOT) {
            bool is_n = false;
            bool tr   = summa_sql__val_truthy(&v, &is_n);
            summa_sql_value_free(&v);
            *out = is_n ? summa_sql_val_null() : summa_sql_val_int(tr ? 0 : 1);
            return SUMMA_SQL_OK;
        }
        if (v.type == SUMMA_SQL_VAL_INT) {
            *out = summa_sql_val_int(e->as.unary.op == UN_NEG ? -v.as.i : v.as.i);
        } else if (v.type == SUMMA_SQL_VAL_REAL) {
            *out = summa_sql_val_real(e->as.unary.op == UN_NEG ? -v.as.r : v.as.r);
        }
        summa_sql_value_free(&v);
        return SUMMA_SQL_OK;
    }
    case EXPR_BIN: {
        SummaSqlValue l = summa_sql_val_null(), r = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.bin.lhs, &l);
        if (err != SUMMA_SQL_OK) {
            return err;
        }
        err = summa_sql__eval_expr(ctx, e->as.bin.rhs, &r);
        if (err != SUMMA_SQL_OK) {
            summa_sql_value_free(&l);
            return err;
        }
        SummaSqlBinOp op = e->as.bin.op;
        if (op == BIN_AND) {
            bool ln = false, rn = false;
            bool lt = summa_sql__val_truthy(&l, &ln);
            bool rt = summa_sql__val_truthy(&r, &rn);
            if ((!ln && !lt) || (!rn && !rt)) {
                *out = summa_sql_val_int(0);
            } else if (ln || rn) {
                *out = summa_sql_val_null();
            } else {
                *out = summa_sql_val_int(1);
            }
        } else if (op == BIN_OR) {
            bool ln = false, rn = false;
            bool lt = summa_sql__val_truthy(&l, &ln);
            bool rt = summa_sql__val_truthy(&r, &rn);
            if ((!ln && lt) || (!rn && rt)) {
                *out = summa_sql_val_int(1);
            } else if (ln || rn) {
                *out = summa_sql_val_null();
            } else {
                *out = summa_sql_val_int(0);
            }
        } else if (l.type == SUMMA_SQL_VAL_NULL || r.type == SUMMA_SQL_VAL_NULL) {
            *out = summa_sql_val_null();
        } else if (op == BIN_CONCAT) {
            SummaSqlBuf sb = {0};
            if (!summa_sql__val_to_text_buf(&l, &sb) || !summa_sql__val_to_text_buf(&r, &sb)) {
                free(sb.data);
                summa_sql_value_free(&l);
                summa_sql_value_free(&r);
                return SUMMA_SQL_ERR_NOMEM;
            }
            *out = summa_sql_val_text((const char*)sb.data, sb.len);
            free(sb.data);
        } else if (op == BIN_EQ || op == BIN_NEQ || op == BIN_LT || op == BIN_LE || op == BIN_GT || op == BIN_GE) {
            int  c  = summa_sql__val_cmp(&l, &r);
            bool ok = false;
            switch (op) {
            case BIN_EQ:
                ok = (c == 0);
                break;
            case BIN_NEQ:
                ok = (c != 0);
                break;
            case BIN_LT:
                ok = (c < 0);
                break;
            case BIN_LE:
                ok = (c <= 0);
                break;
            case BIN_GT:
                ok = (c > 0);
                break;
            case BIN_GE:
                ok = (c >= 0);
                break;
            default:
                break;
            }
            *out = summa_sql_val_int(ok ? 1 : 0);
        } else {
            double  ld = 0.0, rd = 0.0;
            bool    li = false, ri = false;
            int64_t li64 = 0, ri64 = 0;
            if (summa_sql__val_to_number(&l, &ld, &li, &li64) && summa_sql__val_to_number(&r, &rd, &ri, &ri64)) {
                if (li && ri && op != BIN_DIV) {
                    if (op == BIN_ADD) {
                        *out = summa_sql_val_int(li64 + ri64);
                    } else if (op == BIN_SUB) {
                        *out = summa_sql_val_int(li64 - ri64);
                    } else if (op == BIN_MUL) {
                        *out = summa_sql_val_int(li64 * ri64);
                    } else if (op == BIN_MOD && ri64 != 0) {
                        *out = summa_sql_val_int(li64 % ri64);
                    }
                } else {
                    if (op == BIN_ADD) {
                        *out = summa_sql_val_real(ld + rd);
                    } else if (op == BIN_SUB) {
                        *out = summa_sql_val_real(ld - rd);
                    } else if (op == BIN_MUL) {
                        *out = summa_sql_val_real(ld * rd);
                    } else if (op == BIN_DIV && rd != 0.0) {
                        *out = summa_sql_val_real(ld / rd);
                    }
                }
            }
        }
        summa_sql_value_free(&l);
        summa_sql_value_free(&r);
        return SUMMA_SQL_OK;
    }
    case EXPR_IS_NULL: {
        SummaSqlValue v   = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.is_null.operand, &v);
        if (err != SUMMA_SQL_OK) {
            return err;
        }
        bool is_n = (v.type == SUMMA_SQL_VAL_NULL);
        summa_sql_value_free(&v);
        *out = summa_sql_val_int((e->as.is_null.negated ? !is_n : is_n) ? 1 : 0);
        return SUMMA_SQL_OK;
    }
    case EXPR_IN: {
        SummaSqlValue lhs = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.in_list.operand, &lhs);
        if (err != SUMMA_SQL_OK) {
            return err;
        }
        if (lhs.type == SUMMA_SQL_VAL_NULL) {
            *out = summa_sql_val_null();
            return SUMMA_SQL_OK;
        }
        bool hit      = false;
        bool saw_null = false;
        for (size_t i = 0u; i < e->as.in_list.item_count; ++i) {
            SummaSqlValue it = summa_sql_val_null();
            err              = summa_sql__eval_expr(ctx, e->as.in_list.items[i], &it);
            if (err != SUMMA_SQL_OK) {
                summa_sql_value_free(&lhs);
                return err;
            }
            if (it.type == SUMMA_SQL_VAL_NULL) {
                saw_null = true;
            } else if (summa_sql__val_cmp(&lhs, &it) == 0) {
                hit = true;
            }
            summa_sql_value_free(&it);
            if (hit) {
                break;
            }
        }
        summa_sql_value_free(&lhs);
        if (hit) {
            *out = summa_sql_val_int(e->as.in_list.negated ? 0 : 1);
        } else if (saw_null) {
            *out = summa_sql_val_null();
        } else {
            *out = summa_sql_val_int(e->as.in_list.negated ? 1 : 0);
        }
        return SUMMA_SQL_OK;
    }
    case EXPR_BETWEEN: {
        SummaSqlValue v = summa_sql_val_null(), lo = summa_sql_val_null(), hi = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.between.operand, &v);
        if (err == SUMMA_SQL_OK) {
            err = summa_sql__eval_expr(ctx, e->as.between.lo, &lo);
        }
        if (err == SUMMA_SQL_OK) {
            err = summa_sql__eval_expr(ctx, e->as.between.hi, &hi);
        }
        if (err != SUMMA_SQL_OK) {
            summa_sql_value_free(&v);
            summa_sql_value_free(&lo);
            summa_sql_value_free(&hi);
            return err;
        }
        if (v.type == SUMMA_SQL_VAL_NULL || lo.type == SUMMA_SQL_VAL_NULL || hi.type == SUMMA_SQL_VAL_NULL) {
            *out = summa_sql_val_null();
        } else {
            bool ok = (summa_sql__val_cmp(&v, &lo) >= 0 && summa_sql__val_cmp(&v, &hi) <= 0);
            *out    = summa_sql_val_int((e->as.between.negated ? !ok : ok) ? 1 : 0);
        }
        summa_sql_value_free(&v);
        summa_sql_value_free(&lo);
        summa_sql_value_free(&hi);
        return SUMMA_SQL_OK;
    }
    case EXPR_LIKE: {
        SummaSqlValue s = summa_sql_val_null(), pat = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(ctx, e->as.like.operand, &s);
        if (err == SUMMA_SQL_OK) {
            err = summa_sql__eval_expr(ctx, e->as.like.pattern, &pat);
        }
        if (err != SUMMA_SQL_OK) {
            summa_sql_value_free(&s);
            summa_sql_value_free(&pat);
            return err;
        }
        if (s.type == SUMMA_SQL_VAL_NULL || pat.type == SUMMA_SQL_VAL_NULL) {
            *out = summa_sql_val_null();
        } else {
            SummaSqlBuf sb = {0}, pb = {0};
            (void)summa_sql__val_to_text_buf(&s, &sb);
            (void)summa_sql__val_to_text_buf(&pat, &pb);
            bool m = summa_sql__like_match(
                sb.data ? (const char*)sb.data : "", sb.len, pb.data ? (const char*)pb.data : "", pb.len);
            free(sb.data);
            free(pb.data);
            *out = summa_sql_val_int((e->as.like.negated ? !m : m) ? 1 : 0);
        }
        summa_sql_value_free(&s);
        summa_sql_value_free(&pat);
        return SUMMA_SQL_OK;
    }
    case EXPR_CASE: {
        SummaSqlValue subj = summa_sql_val_null();
        if (e->as.case_expr.subject) {
            SummaSqlError err = summa_sql__eval_expr(ctx, e->as.case_expr.subject, &subj);
            if (err != SUMMA_SQL_OK) {
                return err;
            }
        }
        for (size_t i = 0u; i < e->as.case_expr.branch_count; ++i) {
            SummaSqlValue w   = summa_sql_val_null();
            SummaSqlError err = summa_sql__eval_expr(ctx, e->as.case_expr.branches[i].when_expr, &w);
            if (err != SUMMA_SQL_OK) {
                summa_sql_value_free(&subj);
                return err;
            }
            bool match = false;
            if (e->as.case_expr.subject) {
                match = (subj.type != SUMMA_SQL_VAL_NULL && w.type != SUMMA_SQL_VAL_NULL &&
                         summa_sql__val_cmp(&subj, &w) == 0);
            } else {
                bool is_n = false;
                match     = summa_sql__val_truthy(&w, &is_n) && !is_n;
            }
            summa_sql_value_free(&w);
            if (match) {
                summa_sql_value_free(&subj);
                return summa_sql__eval_expr(ctx, e->as.case_expr.branches[i].then_expr, out);
            }
        }
        summa_sql_value_free(&subj);
        if (e->as.case_expr.else_expr) {
            return summa_sql__eval_expr(ctx, e->as.case_expr.else_expr, out);
        }
        *out = summa_sql_val_null();
        return SUMMA_SQL_OK;
    }
    case EXPR_CALL:
        if (summa_sql__is_agg_name(e->as.call.name)) {
            if (!ctx->in_agg) {
                summa_sql__set_err(ctx->db, "misuse of aggregate function");
                return SUMMA_SQL_ERR_SEMANTIC;
            }
            return summa_sql__eval_agg(ctx, e, out);
        }
        return summa_sql__eval_scalar(ctx, e, out);
    }
    return SUMMA_SQL_OK;
}

/* ── B-Tree Index Planner Helper ──────────────────────────────────────────── */

static bool summa_sql__expr_to_const(const SummaSqlEvalCtx* ctx, const SummaSqlExpr* e, SummaSqlValue* out) {
    if (e->kind == EXPR_LITERAL) {
        return summa_sql__val_clone(&e->as.lit, out);
    }
    if (e->kind == EXPR_PARAM) {
        return summa_sql__eval_expr(ctx, e, out) == SUMMA_SQL_OK;
    }
    if (e->kind == EXPR_UNARY && e->as.unary.op == UN_NEG && e->as.unary.operand->kind == EXPR_LITERAL) {
        SummaSqlValue* lit = &e->as.unary.operand->as.lit;
        if (lit->type == SUMMA_SQL_VAL_INT) {
            *out = summa_sql_val_int(-lit->as.i);
            return true;
        }
        if (lit->type == SUMMA_SQL_VAL_REAL) {
            *out = summa_sql_val_real(-lit->as.r);
            return true;
        }
    }
    return false;
}

static bool summa_sql__try_index_scan(SummaSqlDb*            db,
                                      SummaSqlTable*         tbl,
                                      const SummaSqlExpr*    where,
                                      const SummaSqlEvalCtx* base_ctx,
                                      SummaSqlRowIdVec*      out_rids) {
    if (!where) {
        return false;
    }
    if (where->kind == EXPR_BIN && where->as.bin.op == BIN_AND) {
        return summa_sql__try_index_scan(db, tbl, where->as.bin.lhs, base_ctx, out_rids) ||
               summa_sql__try_index_scan(db, tbl, where->as.bin.rhs, base_ctx, out_rids);
    }
    if (where->kind == EXPR_BETWEEN && where->as.between.operand->kind == EXPR_COL && !where->as.between.negated) {
        int ci = summa_sql__find_col(tbl, where->as.between.operand->as.col.col);
        if (ci < 0) {
            return false;
        }
        SummaSqlIndex* ix = summa_sql__find_col_index(&db->state, tbl->name, (size_t)ci);
        if (!ix) {
            return false;
        }
        SummaSqlValue lo = summa_sql_val_null(), hi = summa_sql_val_null();
        if (summa_sql__expr_to_const(base_ctx, where->as.between.lo, &lo) &&
            summa_sql__expr_to_const(base_ctx, where->as.between.hi, &hi)) {
            bool ok = summa_sql__bt_range_rec(ix->tree->root, &lo, true, &hi, true, out_rids);
            summa_sql_value_free(&lo);
            summa_sql_value_free(&hi);
            if (ok) {
                db->stats.index_lookups++;
                return true;
            }
        }
        summa_sql_value_free(&lo);
        summa_sql_value_free(&hi);
        return false;
    }
    if (where->kind == EXPR_BIN &&
        (where->as.bin.op == BIN_EQ || where->as.bin.op == BIN_LT || where->as.bin.op == BIN_LE ||
         where->as.bin.op == BIN_GT || where->as.bin.op == BIN_GE)) {
        const SummaSqlExpr* col_e = nullptr;
        const SummaSqlExpr* val_e = nullptr;
        SummaSqlBinOp       op    = where->as.bin.op;
        if (where->as.bin.lhs->kind == EXPR_COL) {
            col_e = where->as.bin.lhs;
            val_e = where->as.bin.rhs;
        } else if (where->as.bin.rhs->kind == EXPR_COL) {
            col_e = where->as.bin.rhs;
            val_e = where->as.bin.lhs;
            if (op == BIN_LT) {
                op = BIN_GT;
            } else if (op == BIN_LE) {
                op = BIN_GE;
            } else if (op == BIN_GT) {
                op = BIN_LT;
            } else if (op == BIN_GE) {
                op = BIN_LE;
            }
        }
        if (!col_e) {
            return false;
        }
        int ci = summa_sql__find_col(tbl, col_e->as.col.col);
        if (ci < 0) {
            return false;
        }
        SummaSqlIndex* ix = summa_sql__find_col_index(&db->state, tbl->name, (size_t)ci);
        if (!ix) {
            return false;
        }
        SummaSqlValue val = summa_sql_val_null();
        if (!summa_sql__expr_to_const(base_ctx, val_e, &val)) {
            return false;
        }
        bool ok = false;
        if (op == BIN_EQ) {
            ok = summa_sql__bt_range_rec(ix->tree->root, &val, true, &val, true, out_rids);
        } else if (op == BIN_LT) {
            ok = summa_sql__bt_range_rec(ix->tree->root, nullptr, false, &val, false, out_rids);
        } else if (op == BIN_LE) {
            ok = summa_sql__bt_range_rec(ix->tree->root, nullptr, false, &val, true, out_rids);
        } else if (op == BIN_GT) {
            ok = summa_sql__bt_range_rec(ix->tree->root, &val, false, nullptr, false, out_rids);
        } else if (op == BIN_GE) {
            ok = summa_sql__bt_range_rec(ix->tree->root, &val, true, nullptr, false, out_rids);
        }
        summa_sql_value_free(&val);
        if (ok) {
            db->stats.index_lookups++;
            return true;
        }
    }
    return false;
}

/* ── Row Validation & Index Maintenance ───────────────────────────────────── */

static SummaSqlError summa_sql__validate_and_index_insert(
    SummaSqlDb* db, SummaSqlTable* tbl, uint64_t rowid, SummaSqlValue* cells, bool check_unique) {
    for (size_t c = 0u; c < tbl->col_count; ++c) {
        if ((tbl->cols[c].not_null || tbl->cols[c].primary_key) && cells[c].type == SUMMA_SQL_VAL_NULL) {
            summa_sql__set_err(db, "NOT NULL constraint failed");
            return SUMMA_SQL_ERR_CONSTRAINT;
        }
    }
    if (check_unique) {
        for (size_t i = 0u; i < db->state.index_count; ++i) {
            SummaSqlIndex* ix = &db->state.indexes[i];
            if (summa_sql__strcasecmp(ix->table_name, tbl->name) != 0) {
                continue;
            }
            if (ix->unique && cells[ix->col_idx].type != SUMMA_SQL_VAL_NULL &&
                summa_sql__bt_has_key(ix->tree->root, &cells[ix->col_idx])) {
                summa_sql__set_err(db, "UNIQUE constraint failed");
                return SUMMA_SQL_ERR_CONSTRAINT;
            }
        }
    }
    for (size_t i = 0u; i < db->state.index_count; ++i) {
        SummaSqlIndex* ix = &db->state.indexes[i];
        if (summa_sql__strcasecmp(ix->table_name, tbl->name) != 0) {
            continue;
        }
        if (!summa_sql__bt_insert(ix->tree, &cells[ix->col_idx], rowid)) {
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    return SUMMA_SQL_OK;
}

/* ── Forward decl for SQL statement execution ─────────────────────────────── */

static SummaSqlError summa_sql__exec_sql_internal(
    SummaSqlDb* db, const char* sql, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res);

/* ── Statement Executors ──────────────────────────────────────────────────── */

static SummaSqlError summa_sql__exec_create_table(SummaSqlParser* p, const char* stmt_sql, size_t stmt_len) {
    SummaSqlLexer* lx        = p->lx;
    SummaSqlDb*    db        = p->db;
    bool           if_not_ex = false;
    if (summa_sql__lex_match_kw(lx, "IF")) {
        if (!summa_sql__lex_match_kw(lx, "NOT") || !summa_sql__lex_match_kw(lx, "EXISTS")) {
            summa_sql__set_err(db, "expected NOT EXISTS");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        if_not_ex = true;
    }
    char* tname = summa_sql__lex_take_ident(lx);
    if (!tname || lx->cur.kind != TOK_LPAREN) {
        free(tname);
        summa_sql__set_err(db, "expected table name and '('");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    summa_sql__lex_next(lx);

    SummaSqlTable tbl;
    memset(&tbl, 0, sizeof(tbl));
    tbl.name       = tname;
    tbl.create_sql = summa_sql__strndup(stmt_sql, stmt_len);
    tbl.next_rowid = 1u;
    tbl.pk_col     = -1;
    if (!tbl.create_sql) {
        summa_sql__table_free(&tbl);
        return SUMMA_SQL_ERR_NOMEM;
    }

    for (;;) {
        char* cname = summa_sql__lex_take_ident(lx);
        if (!cname) {
            summa_sql__table_free(&tbl);
            summa_sql__set_err(db, "expected column name");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        SummaSqlColDef col;
        memset(&col, 0, sizeof(col));
        col.name      = cname;
        col.type_name = summa_sql__strdup("TEXT");
        if (lx->cur.kind == TOK_IDENT && !summa_sql__tok_is_kw(&lx->cur, "PRIMARY") &&
            !summa_sql__tok_is_kw(&lx->cur, "NOT") && !summa_sql__tok_is_kw(&lx->cur, "UNIQUE") &&
            !summa_sql__tok_is_kw(&lx->cur, "DEFAULT")) {
            free(col.type_name);
            col.type_name = summa_sql__lex_take_ident(lx);
        }
        for (;;) {
            if (summa_sql__lex_match_kw(lx, "PRIMARY")) {
                if (!summa_sql__lex_match_kw(lx, "KEY")) {
                    summa_sql_value_free(&col.default_val);
                    free(col.name);
                    free(col.type_name);
                    summa_sql__table_free(&tbl);
                    summa_sql__set_err(db, "expected KEY after PRIMARY");
                    return SUMMA_SQL_ERR_SYNTAX;
                }
                col.primary_key = true;
                col.unique      = true;
                col.not_null    = true;
                if (summa_sql__lex_match_kw(lx, "AUTOINCREMENT")) {
                    col.autoincrement = true;
                }
            } else if (summa_sql__lex_match_kw(lx, "NOT")) {
                if (!summa_sql__lex_match_kw(lx, "NULL")) {
                    summa_sql_value_free(&col.default_val);
                    free(col.name);
                    free(col.type_name);
                    summa_sql__table_free(&tbl);
                    summa_sql__set_err(db, "expected NULL after NOT");
                    return SUMMA_SQL_ERR_SYNTAX;
                }
                col.not_null = true;
            } else if (summa_sql__lex_match_kw(lx, "UNIQUE")) {
                col.unique = true;
            } else if (summa_sql__lex_match_kw(lx, "DEFAULT")) {
                SummaSqlExpr* def_e = summa_sql__parse_unary(p);
                if (!def_e) {
                    summa_sql_value_free(&col.default_val);
                    free(col.name);
                    free(col.type_name);
                    summa_sql__table_free(&tbl);
                    return SUMMA_SQL_ERR_SYNTAX;
                }
                SummaSqlEvalCtx ectx = {.db = db};
                SummaSqlError   ee   = summa_sql__eval_expr(&ectx, def_e, &col.default_val);
                summa_sql__expr_free(def_e);
                if (ee != SUMMA_SQL_OK) {
                    summa_sql_value_free(&col.default_val);
                    free(col.name);
                    free(col.type_name);
                    summa_sql__table_free(&tbl);
                    return ee;
                }
                col.has_default = true;
            } else {
                break;
            }
        }
        SummaSqlColDef* next = (SummaSqlColDef*)realloc(tbl.cols, (tbl.col_count + 1u) * sizeof(SummaSqlColDef));
        if (!next) {
            summa_sql_value_free(&col.default_val);
            free(col.name);
            free(col.type_name);
            summa_sql__table_free(&tbl);
            return SUMMA_SQL_ERR_NOMEM;
        }
        tbl.cols = next;
        if (col.primary_key && tbl.pk_col < 0) {
            tbl.pk_col = (int)tbl.col_count;
        }
        tbl.cols[tbl.col_count++] = col;
        if (lx->cur.kind == TOK_COMMA) {
            summa_sql__lex_next(lx);
            continue;
        }
        break;
    }
    if (lx->cur.kind != TOK_RPAREN) {
        summa_sql__table_free(&tbl);
        summa_sql__set_err(db, "expected ')' closing CREATE TABLE");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    summa_sql__lex_next(lx);

    if (summa_sql__find_table(&db->state, tbl.name)) {
        summa_sql__table_free(&tbl);
        if (if_not_ex) {
            return SUMMA_SQL_OK;
        }
        summa_sql__set_err(db, "table already exists");
        return SUMMA_SQL_ERR_SEMANTIC;
    }

    SummaSqlTable* next_t =
        (SummaSqlTable*)realloc(db->state.tables, (db->state.table_count + 1u) * sizeof(SummaSqlTable));
    if (!next_t) {
        summa_sql__table_free(&tbl);
        return SUMMA_SQL_ERR_NOMEM;
    }
    db->state.tables       = next_t;
    size_t tidx            = db->state.table_count++;
    db->state.tables[tidx] = tbl;

    SummaSqlTable* stored = &db->state.tables[tidx];
    for (size_t c = 0u; c < stored->col_count; ++c) {
        if (stored->cols[c].primary_key || stored->cols[c].unique) {
            char* aname = (char*)malloc(strlen(stored->name) + strlen(stored->cols[c].name) + 16u);
            if (!aname) {
                return SUMMA_SQL_ERR_NOMEM;
            }
            snprintf(aname,
                     strlen(stored->name) + strlen(stored->cols[c].name) + 16u,
                     "auto_%s_%s",
                     stored->name,
                     stored->cols[c].name);
            SummaSqlError ie = SUMMA_SQL_OK;
            bool          ok = summa_sql__add_index(db, aname, stored, c, true, true, nullptr, &ie);
            free(aname);
            if (!ok) {
                return ie;
            }
        }
    }
    if (!db->in_replay && !summa_sql__wal_record_ddl(&db->tx_ops, &db->tx_op_count, stored->create_sql)) {
        return SUMMA_SQL_ERR_NOMEM;
    }
    return SUMMA_SQL_OK;
}

static SummaSqlError summa_sql__exec_drop_table(SummaSqlParser* p, const char* stmt_sql, size_t stmt_len) {
    SummaSqlLexer* lx   = p->lx;
    SummaSqlDb*    db   = p->db;
    bool           ifex = false;
    if (summa_sql__lex_match_kw(lx, "IF")) {
        if (!summa_sql__lex_match_kw(lx, "EXISTS")) {
            summa_sql__set_err(db, "expected EXISTS");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        ifex = true;
    }
    char* tname = summa_sql__lex_take_ident(lx);
    if (!tname) {
        summa_sql__set_err(db, "expected table name");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    size_t found = SIZE_MAX;
    for (size_t i = 0u; i < db->state.table_count; ++i) {
        if (summa_sql__strcasecmp(db->state.tables[i].name, tname) == 0) {
            found = i;
            break;
        }
    }
    if (found == SIZE_MAX) {
        free(tname);
        if (ifex) {
            return SUMMA_SQL_OK;
        }
        summa_sql__set_err(db, "no such table");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    /* Remove indexes belonging to dropped table */
    size_t w = 0u;
    for (size_t i = 0u; i < db->state.index_count; ++i) {
        if (summa_sql__strcasecmp(db->state.indexes[i].table_name, tname) == 0) {
            summa_sql__index_free(&db->state.indexes[i]);
        } else {
            db->state.indexes[w++] = db->state.indexes[i];
        }
    }
    db->state.index_count = w;
    summa_sql__table_free(&db->state.tables[found]);
    if (found + 1u < db->state.table_count) {
        memmove(&db->state.tables[found],
                &db->state.tables[found + 1u],
                (db->state.table_count - found - 1u) * sizeof(SummaSqlTable));
    }
    db->state.table_count--;
    free(tname);
    if (!db->in_replay) {
        char* dsql = summa_sql__strndup(stmt_sql, stmt_len);
        bool  ok   = dsql && summa_sql__wal_record_ddl(&db->tx_ops, &db->tx_op_count, dsql);
        free(dsql);
        if (!ok) {
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    return SUMMA_SQL_OK;
}

static SummaSqlError
summa_sql__exec_create_index(SummaSqlParser* p, bool unique, const char* stmt_sql, size_t stmt_len) {
    SummaSqlLexer* lx        = p->lx;
    SummaSqlDb*    db        = p->db;
    bool           if_not_ex = false;
    if (summa_sql__lex_match_kw(lx, "IF")) {
        if (!summa_sql__lex_match_kw(lx, "NOT") || !summa_sql__lex_match_kw(lx, "EXISTS")) {
            summa_sql__set_err(db, "expected NOT EXISTS");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        if_not_ex = true;
    }
    char* iname = summa_sql__lex_take_ident(lx);
    if (!iname || !summa_sql__lex_match_kw(lx, "ON")) {
        free(iname);
        summa_sql__set_err(db, "expected index name and ON");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    char* tname = summa_sql__lex_take_ident(lx);
    if (!tname || lx->cur.kind != TOK_LPAREN) {
        free(iname);
        free(tname);
        summa_sql__set_err(db, "expected table name and '('");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    summa_sql__lex_next(lx);
    char* cname = summa_sql__lex_take_ident(lx);
    if (!cname || lx->cur.kind != TOK_RPAREN) {
        free(iname);
        free(tname);
        free(cname);
        summa_sql__set_err(db, "expected column name and ')'");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    summa_sql__lex_next(lx);

    for (size_t i = 0u; i < db->state.index_count; ++i) {
        if (summa_sql__strcasecmp(db->state.indexes[i].name, iname) == 0) {
            free(iname);
            free(tname);
            free(cname);
            if (if_not_ex) {
                return SUMMA_SQL_OK;
            }
            summa_sql__set_err(db, "index already exists");
            return SUMMA_SQL_ERR_SEMANTIC;
        }
    }
    SummaSqlTable* tbl = summa_sql__find_table(&db->state, tname);
    if (!tbl) {
        free(iname);
        free(tname);
        free(cname);
        summa_sql__set_err(db, "no such table");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    int ci = summa_sql__find_col(tbl, cname);
    free(tname);
    free(cname);
    if (ci < 0) {
        free(iname);
        summa_sql__set_err(db, "no such column");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    char*         csql = summa_sql__strndup(stmt_sql, stmt_len);
    SummaSqlError err  = SUMMA_SQL_OK;
    bool          ok   = csql && summa_sql__add_index(db, iname, tbl, (size_t)ci, unique, false, csql, &err);
    free(iname);
    if (!ok) {
        free(csql);
        return err == SUMMA_SQL_OK ? SUMMA_SQL_ERR_NOMEM : err;
    }
    if (!db->in_replay && !summa_sql__wal_record_ddl(&db->tx_ops, &db->tx_op_count, csql)) {
        free(csql);
        return SUMMA_SQL_ERR_NOMEM;
    }
    free(csql);
    return SUMMA_SQL_OK;
}

static SummaSqlError summa_sql__exec_drop_index(SummaSqlParser* p, const char* stmt_sql, size_t stmt_len) {
    SummaSqlLexer* lx   = p->lx;
    SummaSqlDb*    db   = p->db;
    bool           ifex = false;
    if (summa_sql__lex_match_kw(lx, "IF")) {
        if (!summa_sql__lex_match_kw(lx, "EXISTS")) {
            summa_sql__set_err(db, "expected EXISTS");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        ifex = true;
    }
    char* iname = summa_sql__lex_take_ident(lx);
    if (!iname) {
        summa_sql__set_err(db, "expected index name");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    size_t found = SIZE_MAX;
    for (size_t i = 0u; i < db->state.index_count; ++i) {
        if (summa_sql__strcasecmp(db->state.indexes[i].name, iname) == 0 && !db->state.indexes[i].is_auto) {
            found = i;
            break;
        }
    }
    free(iname);
    if (found == SIZE_MAX) {
        if (ifex) {
            return SUMMA_SQL_OK;
        }
        summa_sql__set_err(db, "no such index");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    summa_sql__index_free(&db->state.indexes[found]);
    if (found + 1u < db->state.index_count) {
        memmove(&db->state.indexes[found],
                &db->state.indexes[found + 1u],
                (db->state.index_count - found - 1u) * sizeof(SummaSqlIndex));
    }
    db->state.index_count--;
    if (!db->in_replay) {
        char* dsql = summa_sql__strndup(stmt_sql, stmt_len);
        bool  ok   = dsql && summa_sql__wal_record_ddl(&db->tx_ops, &db->tx_op_count, dsql);
        free(dsql);
        if (!ok) {
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    return SUMMA_SQL_OK;
}

static SummaSqlError summa_sql__exec_alter_table(SummaSqlParser* p, const char* stmt_sql, size_t stmt_len) {
    SummaSqlLexer* lx    = p->lx;
    SummaSqlDb*    db    = p->db;
    char*          tname = summa_sql__lex_take_ident(lx);
    if (!tname || !summa_sql__lex_match_kw(lx, "ADD")) {
        free(tname);
        summa_sql__set_err(db, "expected ALTER TABLE tbl ADD COLUMN ...");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    (void)summa_sql__lex_match_kw(lx, "COLUMN");
    SummaSqlTable* tbl = summa_sql__find_table(&db->state, tname);
    free(tname);
    if (!tbl) {
        summa_sql__set_err(db, "no such table");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    char* cname = summa_sql__lex_take_ident(lx);
    if (!cname) {
        summa_sql__set_err(db, "expected column name");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    if (summa_sql__find_col(tbl, cname) >= 0) {
        free(cname);
        summa_sql__set_err(db, "duplicate column name");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    SummaSqlColDef col;
    memset(&col, 0, sizeof(col));
    col.name      = cname;
    col.type_name = summa_sql__strdup("TEXT");
    if (lx->cur.kind == TOK_IDENT && !summa_sql__tok_is_kw(&lx->cur, "DEFAULT")) {
        free(col.type_name);
        col.type_name = summa_sql__lex_take_ident(lx);
    }
    if (summa_sql__lex_match_kw(lx, "DEFAULT")) {
        SummaSqlExpr* de = summa_sql__parse_unary(p);
        if (!de) {
            free(col.name);
            free(col.type_name);
            return SUMMA_SQL_ERR_SYNTAX;
        }
        SummaSqlEvalCtx ectx = {.db = db};
        SummaSqlError   ee   = summa_sql__eval_expr(&ectx, de, &col.default_val);
        summa_sql__expr_free(de);
        if (ee != SUMMA_SQL_OK) {
            summa_sql_value_free(&col.default_val);
            free(col.name);
            free(col.type_name);
            return ee;
        }
        col.has_default = true;
    }
    SummaSqlColDef* next_c = (SummaSqlColDef*)realloc(tbl->cols, (tbl->col_count + 1u) * sizeof(SummaSqlColDef));
    if (!next_c) {
        summa_sql_value_free(&col.default_val);
        free(col.name);
        free(col.type_name);
        return SUMMA_SQL_ERR_NOMEM;
    }
    tbl->cols                   = next_c;
    size_t old_cc               = tbl->col_count;
    tbl->cols[tbl->col_count++] = col;
    for (size_t r = 0u; r < tbl->row_count; ++r) {
        SummaSqlValue* nc = (SummaSqlValue*)realloc(tbl->rows[r].cells, tbl->col_count * sizeof(SummaSqlValue));
        if (!nc) {
            return SUMMA_SQL_ERR_NOMEM;
        }
        tbl->rows[r].cells = nc;
        if (col.has_default) {
            (void)summa_sql__val_clone(&col.default_val, &nc[old_cc]);
        } else {
            nc[old_cc] = summa_sql_val_null();
        }
    }
    if (!db->in_replay) {
        char* dsql = summa_sql__strndup(stmt_sql, stmt_len);
        bool  ok   = dsql && summa_sql__wal_record_ddl(&db->tx_ops, &db->tx_op_count, dsql);
        free(dsql);
        if (!ok) {
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    return SUMMA_SQL_OK;
}

static SummaSqlError
summa_sql__exec_insert(SummaSqlParser* p, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res) {
    SummaSqlLexer* lx = p->lx;
    SummaSqlDb*    db = p->db;
    if (!summa_sql__lex_match_kw(lx, "INTO")) {
        summa_sql__set_err(db, "expected INTO");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    char* tname = summa_sql__lex_take_ident(lx);
    if (!tname) {
        summa_sql__set_err(db, "expected table name");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    SummaSqlTable* tbl = summa_sql__find_table(&db->state, tname);
    free(tname);
    if (!tbl) {
        summa_sql__set_err(db, "no such table");
        return SUMMA_SQL_ERR_SEMANTIC;
    }

    size_t* col_map = nullptr;
    size_t  map_cnt = 0u;
    if (lx->cur.kind == TOK_LPAREN) {
        summa_sql__lex_next(lx);
        for (;;) {
            char* cn = summa_sql__lex_take_ident(lx);
            if (!cn) {
                free(col_map);
                summa_sql__set_err(db, "expected column name in INSERT");
                return SUMMA_SQL_ERR_SYNTAX;
            }
            int ci = summa_sql__find_col(tbl, cn);
            free(cn);
            if (ci < 0) {
                free(col_map);
                summa_sql__set_err(db, "unknown column in INSERT");
                return SUMMA_SQL_ERR_SEMANTIC;
            }
            size_t* nm = (size_t*)realloc(col_map, (map_cnt + 1u) * sizeof(size_t));
            if (!nm) {
                free(col_map);
                return SUMMA_SQL_ERR_NOMEM;
            }
            col_map            = nm;
            col_map[map_cnt++] = (size_t)ci;
            if (lx->cur.kind == TOK_COMMA) {
                summa_sql__lex_next(lx);
                continue;
            }
            break;
        }
        if (lx->cur.kind != TOK_RPAREN) {
            free(col_map);
            summa_sql__set_err(db, "expected ')' after column list");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        summa_sql__lex_next(lx);
    }
    if (!summa_sql__lex_match_kw(lx, "VALUES")) {
        free(col_map);
        summa_sql__set_err(db, "expected VALUES");
        return SUMMA_SQL_ERR_SYNTAX;
    }

    size_t          expected = col_map ? map_cnt : tbl->col_count;
    SummaSqlEvalCtx ectx     = {.db = db, .params = params, .param_count = param_count};
    uint64_t        affected = 0u;
    int64_t         last_id  = 0;

    for (;;) {
        if (lx->cur.kind != TOK_LPAREN) {
            free(col_map);
            summa_sql__set_err(db, "expected '(' in VALUES");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        summa_sql__lex_next(lx);
        SummaSqlValue* cells = (SummaSqlValue*)calloc(tbl->col_count, sizeof(SummaSqlValue));
        if (!cells) {
            free(col_map);
            return SUMMA_SQL_ERR_NOMEM;
        }
        for (size_t c = 0u; c < tbl->col_count; ++c) {
            if (tbl->cols[c].has_default) {
                (void)summa_sql__val_clone(&tbl->cols[c].default_val, &cells[c]);
            }
        }
        size_t vi = 0u;
        for (;;) {
            SummaSqlExpr* ve = summa_sql__parse_or(p);
            if (!ve) {
                for (size_t c = 0u; c < tbl->col_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                free(col_map);
                return SUMMA_SQL_ERR_SYNTAX;
            }
            if (vi >= expected) {
                summa_sql__expr_free(ve);
                for (size_t c = 0u; c < tbl->col_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                free(col_map);
                summa_sql__set_err(db, "too many values in INSERT");
                return SUMMA_SQL_ERR_SEMANTIC;
            }
            size_t        dc = col_map ? col_map[vi] : vi;
            SummaSqlValue v  = summa_sql_val_null();
            SummaSqlError ee = summa_sql__eval_expr(&ectx, ve, &v);
            summa_sql__expr_free(ve);
            if (ee != SUMMA_SQL_OK) {
                for (size_t c = 0u; c < tbl->col_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                free(col_map);
                return ee;
            }
            summa_sql_value_free(&cells[dc]);
            cells[dc] = v;
            ++vi;
            if (lx->cur.kind == TOK_COMMA) {
                summa_sql__lex_next(lx);
                continue;
            }
            break;
        }
        if (vi != expected || lx->cur.kind != TOK_RPAREN) {
            for (size_t c = 0u; c < tbl->col_count; ++c) {
                summa_sql_value_free(&cells[c]);
            }
            free(cells);
            free(col_map);
            summa_sql__set_err(db, "column/value count mismatch in INSERT");
            return SUMMA_SQL_ERR_SEMANTIC;
        }
        summa_sql__lex_next(lx);

        uint64_t rowid = tbl->next_rowid;
        if (tbl->pk_col >= 0 && (summa_sql__strcasecmp(tbl->cols[tbl->pk_col].type_name, "INTEGER") == 0 ||
                                 summa_sql__strcasecmp(tbl->cols[tbl->pk_col].type_name, "INT") == 0)) {
            if (cells[tbl->pk_col].type == SUMMA_SQL_VAL_NULL) {
                cells[tbl->pk_col] = summa_sql_val_int((int64_t)rowid);
                tbl->next_rowid++;
            } else if (cells[tbl->pk_col].type == SUMMA_SQL_VAL_INT && cells[tbl->pk_col].as.i > 0) {
                uint64_t cand = (uint64_t)cells[tbl->pk_col].as.i;
                if (summa_sql__find_row_idx(tbl, cand) == SIZE_MAX) {
                    rowid = cand;
                    if (cand >= tbl->next_rowid) {
                        tbl->next_rowid = cand + 1u;
                    }
                } else {
                    tbl->next_rowid++;
                }
            } else {
                tbl->next_rowid++;
            }
        } else {
            tbl->next_rowid++;
        }

        SummaSqlError ce = summa_sql__validate_and_index_insert(db, tbl, rowid, cells, true);
        if (ce != SUMMA_SQL_OK) {
            for (size_t c = 0u; c < tbl->col_count; ++c) {
                summa_sql_value_free(&cells[c]);
            }
            free(cells);
            free(col_map);
            return ce;
        }
        SummaSqlRow row = {.rowid = rowid, .cells = cells};
        if (!summa_sql__table_insert_sorted(tbl, row)) {
            for (size_t c = 0u; c < tbl->col_count; ++c) {
                summa_sql_value_free(&cells[c]);
            }
            free(cells);
            free(col_map);
            return SUMMA_SQL_ERR_NOMEM;
        }
        if (!db->in_replay &&
            !summa_sql__wal_record_row(
                &db->tx_ops, &db->tx_op_count, SUMMA_SQL__WAL_OP_INSERT, tbl->name, rowid, cells, tbl->col_count)) {
            free(col_map);
            return SUMMA_SQL_ERR_NOMEM;
        }
        affected++;
        last_id = (int64_t)rowid;

        if (lx->cur.kind == TOK_COMMA) {
            summa_sql__lex_next(lx);
            continue;
        }
        break;
    }

    free(col_map);
    if (out_res) {
        out_res->rows_affected     = affected;
        out_res->last_insert_rowid = last_id;
    }
    return SUMMA_SQL_OK;
}

static SummaSqlError summa_sql__collect_target_rows(SummaSqlDb*          db,
                                                    SummaSqlTable*       tbl,
                                                    const SummaSqlExpr*  where,
                                                    const SummaSqlValue* params,
                                                    size_t               param_count,
                                                    SummaSqlRowIdVec*    out_rids) {
    memset(out_rids, 0, sizeof(*out_rids));
    SummaSqlScopeTable st = {.alias = tbl->name, .tbl = tbl, .row_idx = 0u, .is_null_row = false};
    SummaSqlEvalCtx ectx  = {.db = db, .params = params, .param_count = param_count, .tables = &st, .table_count = 1u};

    SummaSqlRowIdVec cand    = {0};
    bool             indexed = summa_sql__try_index_scan(db, tbl, where, &ectx, &cand);
    if (!indexed) {
        db->stats.table_scans++;
        for (size_t r = 0u; r < tbl->row_count; ++r) {
            if (!summa_sql__rowid_vec_push(&cand, tbl->rows[r].rowid)) {
                free(cand.items);
                return SUMMA_SQL_ERR_NOMEM;
            }
        }
    }

    for (size_t i = 0u; i < cand.count; ++i) {
        size_t ridx = summa_sql__find_row_idx(tbl, cand.items[i]);
        if (ridx == SIZE_MAX) {
            continue;
        }
        if (!where) {
            if (!summa_sql__rowid_vec_push(out_rids, cand.items[i])) {
                free(cand.items);
                free(out_rids->items);
                memset(out_rids, 0, sizeof(*out_rids));
                return SUMMA_SQL_ERR_NOMEM;
            }
            continue;
        }
        st.row_idx        = ridx;
        SummaSqlValue val = summa_sql_val_null();
        SummaSqlError err = summa_sql__eval_expr(&ectx, where, &val);
        if (err != SUMMA_SQL_OK) {
            free(cand.items);
            free(out_rids->items);
            memset(out_rids, 0, sizeof(*out_rids));
            return err;
        }
        bool is_n = false;
        bool ok   = summa_sql__val_truthy(&val, &is_n) && !is_n;
        summa_sql_value_free(&val);
        if (ok && !summa_sql__rowid_vec_push(out_rids, cand.items[i])) {
            free(cand.items);
            free(out_rids->items);
            memset(out_rids, 0, sizeof(*out_rids));
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    free(cand.items);
    return SUMMA_SQL_OK;
}

static SummaSqlError
summa_sql__exec_update(SummaSqlParser* p, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res) {
    SummaSqlLexer* lx    = p->lx;
    SummaSqlDb*    db    = p->db;
    char*          tname = summa_sql__lex_take_ident(lx);
    if (!tname || !summa_sql__lex_match_kw(lx, "SET")) {
        free(tname);
        summa_sql__set_err(db, "expected table name and SET");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    SummaSqlTable* tbl = summa_sql__find_table(&db->state, tname);
    free(tname);
    if (!tbl) {
        summa_sql__set_err(db, "no such table");
        return SUMMA_SQL_ERR_SEMANTIC;
    }

    size_t*        set_cols  = nullptr;
    SummaSqlExpr** set_exprs = nullptr;
    size_t         set_count = 0u;
    for (;;) {
        char* cn = summa_sql__lex_take_ident(lx);
        if (!cn || lx->cur.kind != TOK_EQ) {
            free(cn);
            for (size_t i = 0u; i < set_count; ++i) {
                summa_sql__expr_free(set_exprs[i]);
            }
            free(set_exprs);
            free(set_cols);
            summa_sql__set_err(db, "expected col = expr in SET");
            return SUMMA_SQL_ERR_SYNTAX;
        }
        int ci = summa_sql__find_col(tbl, cn);
        free(cn);
        summa_sql__lex_next(lx);
        SummaSqlExpr* ve = summa_sql__parse_or(p);
        if (ci < 0 || !ve) {
            summa_sql__expr_free(ve);
            for (size_t i = 0u; i < set_count; ++i) {
                summa_sql__expr_free(set_exprs[i]);
            }
            free(set_exprs);
            free(set_cols);
            if (ci < 0) {
                summa_sql__set_err(db, "unknown column in SET");
                return SUMMA_SQL_ERR_SEMANTIC;
            }
            return SUMMA_SQL_ERR_SYNTAX;
        }
        size_t*        nc = (size_t*)realloc(set_cols, (set_count + 1u) * sizeof(size_t));
        SummaSqlExpr** ne = (SummaSqlExpr**)realloc(set_exprs, (set_count + 1u) * sizeof(SummaSqlExpr*));
        if (!nc || !ne) {
            free(nc ? nc : set_cols);
            free(ne ? ne : set_exprs);
            summa_sql__expr_free(ve);
            return SUMMA_SQL_ERR_NOMEM;
        }
        set_cols               = nc;
        set_exprs              = ne;
        set_cols[set_count]    = (size_t)ci;
        set_exprs[set_count++] = ve;
        if (lx->cur.kind == TOK_COMMA) {
            summa_sql__lex_next(lx);
            continue;
        }
        break;
    }

    SummaSqlExpr* where = nullptr;
    if (summa_sql__lex_match_kw(lx, "WHERE")) {
        where = summa_sql__parse_or(p);
        if (!where) {
            for (size_t i = 0u; i < set_count; ++i) {
                summa_sql__expr_free(set_exprs[i]);
            }
            free(set_exprs);
            free(set_cols);
            return SUMMA_SQL_ERR_SYNTAX;
        }
    }

    SummaSqlRowIdVec rids = {0};
    SummaSqlError    err  = summa_sql__collect_target_rows(db, tbl, where, params, param_count, &rids);
    summa_sql__expr_free(where);
    if (err != SUMMA_SQL_OK) {
        for (size_t i = 0u; i < set_count; ++i) {
            summa_sql__expr_free(set_exprs[i]);
        }
        free(set_exprs);
        free(set_cols);
        return err;
    }

    SummaSqlScopeTable st = {.alias = tbl->name, .tbl = tbl};
    SummaSqlEvalCtx ectx  = {.db = db, .params = params, .param_count = param_count, .tables = &st, .table_count = 1u};
    uint64_t        affected = 0u;

    for (size_t i = 0u; i < rids.count; ++i) {
        uint64_t rid  = rids.items[i];
        size_t   ridx = summa_sql__find_row_idx(tbl, rid);
        if (ridx == SIZE_MAX) {
            continue;
        }
        st.row_idx                = ridx;
        SummaSqlValue* next_cells = (SummaSqlValue*)calloc(tbl->col_count, sizeof(SummaSqlValue));
        if (!next_cells) {
            err = SUMMA_SQL_ERR_NOMEM;
            break;
        }
        for (size_t c = 0u; c < tbl->col_count; ++c) {
            (void)summa_sql__val_clone(&tbl->rows[ridx].cells[c], &next_cells[c]);
        }
        for (size_t k = 0u; k < set_count; ++k) {
            SummaSqlValue v = summa_sql_val_null();
            err             = summa_sql__eval_expr(&ectx, set_exprs[k], &v);
            if (err != SUMMA_SQL_OK) {
                break;
            }
            summa_sql_value_free(&next_cells[set_cols[k]]);
            next_cells[set_cols[k]] = v;
        }
        if (err == SUMMA_SQL_OK) {
            for (size_t c = 0u; c < tbl->col_count; ++c) {
                if ((tbl->cols[c].not_null || tbl->cols[c].primary_key) && next_cells[c].type == SUMMA_SQL_VAL_NULL) {
                    summa_sql__set_err(db, "NOT NULL constraint failed");
                    err = SUMMA_SQL_ERR_CONSTRAINT;
                    break;
                }
            }
        }
        if (err != SUMMA_SQL_OK) {
            for (size_t c = 0u; c < tbl->col_count; ++c) {
                summa_sql_value_free(&next_cells[c]);
            }
            free(next_cells);
            break;
        }
        /* Remove old index keys, check unique, insert new keys */
        for (size_t ix_i = 0u; ix_i < db->state.index_count; ++ix_i) {
            SummaSqlIndex* ix = &db->state.indexes[ix_i];
            if (summa_sql__strcasecmp(ix->table_name, tbl->name) == 0) {
                summa_sql__bt_delete(ix->tree, &tbl->rows[ridx].cells[ix->col_idx], rid);
            }
        }
        err = summa_sql__validate_and_index_insert(db, tbl, rid, next_cells, true);
        if (err != SUMMA_SQL_OK) {
            for (size_t c = 0u; c < tbl->col_count; ++c) {
                summa_sql_value_free(&next_cells[c]);
            }
            free(next_cells);
            break;
        }
        for (size_t c = 0u; c < tbl->col_count; ++c) {
            summa_sql_value_free(&tbl->rows[ridx].cells[c]);
        }
        free(tbl->rows[ridx].cells);
        tbl->rows[ridx].cells = next_cells;
        if (!db->in_replay &&
            !summa_sql__wal_record_row(
                &db->tx_ops, &db->tx_op_count, SUMMA_SQL__WAL_OP_UPDATE, tbl->name, rid, next_cells, tbl->col_count)) {
            err = SUMMA_SQL_ERR_NOMEM;
            break;
        }
        affected++;
    }

    free(rids.items);
    for (size_t i = 0u; i < set_count; ++i) {
        summa_sql__expr_free(set_exprs[i]);
    }
    free(set_exprs);
    free(set_cols);
    if (err == SUMMA_SQL_OK && out_res) {
        out_res->rows_affected = affected;
    }
    return err;
}

static SummaSqlError
summa_sql__exec_delete(SummaSqlParser* p, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res) {
    SummaSqlLexer* lx = p->lx;
    SummaSqlDb*    db = p->db;
    if (!summa_sql__lex_match_kw(lx, "FROM")) {
        summa_sql__set_err(db, "expected FROM");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    char* tname = summa_sql__lex_take_ident(lx);
    if (!tname) {
        summa_sql__set_err(db, "expected table name");
        return SUMMA_SQL_ERR_SYNTAX;
    }
    SummaSqlTable* tbl = summa_sql__find_table(&db->state, tname);
    free(tname);
    if (!tbl) {
        summa_sql__set_err(db, "no such table");
        return SUMMA_SQL_ERR_SEMANTIC;
    }
    SummaSqlExpr* where = nullptr;
    if (summa_sql__lex_match_kw(lx, "WHERE")) {
        where = summa_sql__parse_or(p);
        if (!where) {
            return SUMMA_SQL_ERR_SYNTAX;
        }
    }
    SummaSqlRowIdVec rids = {0};
    SummaSqlError    err  = summa_sql__collect_target_rows(db, tbl, where, params, param_count, &rids);
    summa_sql__expr_free(where);
    if (err != SUMMA_SQL_OK) {
        return err;
    }

    uint64_t affected = 0u;
    for (size_t i = 0u; i < rids.count; ++i) {
        uint64_t rid  = rids.items[i];
        size_t   ridx = summa_sql__find_row_idx(tbl, rid);
        if (ridx == SIZE_MAX) {
            continue;
        }
        for (size_t ix_i = 0u; ix_i < db->state.index_count; ++ix_i) {
            SummaSqlIndex* ix = &db->state.indexes[ix_i];
            if (summa_sql__strcasecmp(ix->table_name, tbl->name) == 0) {
                summa_sql__bt_delete(ix->tree, &tbl->rows[ridx].cells[ix->col_idx], rid);
            }
        }
        for (size_t c = 0u; c < tbl->col_count; ++c) {
            summa_sql_value_free(&tbl->rows[ridx].cells[c]);
        }
        free(tbl->rows[ridx].cells);
        if (ridx + 1u < tbl->row_count) {
            memmove(&tbl->rows[ridx], &tbl->rows[ridx + 1u], (tbl->row_count - ridx - 1u) * sizeof(SummaSqlRow));
        }
        tbl->row_count--;
        if (!db->in_replay && !summa_sql__wal_record_delete(&db->tx_ops, &db->tx_op_count, tbl->name, rid)) {
            free(rids.items);
            return SUMMA_SQL_ERR_NOMEM;
        }
        affected++;
    }
    free(rids.items);
    if (out_res) {
        out_res->rows_affected = affected;
    }
    return SUMMA_SQL_OK;
}

/* ── SELECT Execution (JOIN, GROUP BY, HAVING, DISTINCT, ORDER BY, LIMIT) ─── */

typedef struct {
    SummaSqlExpr* expr;
    char*         alias;
    bool          star;
    char*         star_tbl;
} SummaSqlSelItem;

typedef enum {
    JOIN_NONE = 0,
    JOIN_INNER,
    JOIN_LEFT,
    JOIN_CROSS,
} SummaSqlJoinType;

typedef struct {
    SummaSqlJoinType join_type;
    SummaSqlTable*   tbl;
    char*            alias;
    SummaSqlExpr*    on_expr;
} SummaSqlFromItem;

typedef struct {
    SummaSqlExpr* expr;
    bool          desc;
} SummaSqlOrderItem;

static SummaSqlOrderItem* g_sort_orders = nullptr;
static size_t             g_sort_ncols  = 0u;

typedef struct {
    SummaSqlValue* cells;
    SummaSqlValue* order_keys;
} SummaSqlSortRow;

static bool summa_sql__push_tuple(size_t** tuples, size_t* count, size_t* cap, size_t ntbl, const size_t* tup) {
    if (*count == *cap) {
        size_t  nc   = *cap == 0u ? 16u : (*cap) * 2u;
        size_t* next = (size_t*)realloc(*tuples, nc * ntbl * sizeof(size_t));
        if (!next) {
            return false;
        }
        *tuples = next;
        *cap    = nc;
    }
    memcpy(*tuples + (*count) * ntbl, tup, ntbl * sizeof(size_t));
    (*count)++;
    return true;
}

static void summa_sql__free_srows(SummaSqlSortRow** srows, size_t* srow_cnt, size_t exp_count, size_t order_cnt) {
    for (size_t r = 0u; r < *srow_cnt; ++r) {
        if ((*srows)[r].cells) {
            for (size_t c = 0u; c < exp_count; ++c) {
                summa_sql_value_free(&(*srows)[r].cells[c]);
            }
            free((*srows)[r].cells);
        }
        for (size_t k = 0u; k < order_cnt; ++k) {
            summa_sql_value_free(&(*srows)[r].order_keys[k]);
        }
        free((*srows)[r].order_keys);
    }
    free(*srows);
    *srows    = nullptr;
    *srow_cnt = 0u;
}

static SummaSqlError summa_sql__eval_order_keys(const SummaSqlEvalCtx*   ectx,
                                                const SummaSqlOrderItem* orders,
                                                size_t                   order_cnt,
                                                char**                   exp_names,
                                                size_t                   exp_count,
                                                const SummaSqlValue*     row_cells,
                                                SummaSqlValue**          out_keys) {
    if (order_cnt == 0u) {
        *out_keys = nullptr;
        return SUMMA_SQL_OK;
    }
    SummaSqlValue* keys = (SummaSqlValue*)calloc(order_cnt, sizeof(SummaSqlValue));
    if (!keys) {
        return SUMMA_SQL_ERR_NOMEM;
    }
    for (size_t oi = 0u; oi < order_cnt; ++oi) {
        bool matched_alias = false;
        if (orders[oi].expr->kind == EXPR_COL && !orders[oi].expr->as.col.tbl) {
            for (size_t c = 0u; c < exp_count; ++c) {
                if (summa_sql__strcasecmp(exp_names[c], orders[oi].expr->as.col.col) == 0) {
                    (void)summa_sql__val_clone(&row_cells[c], &keys[oi]);
                    matched_alias = true;
                    break;
                }
            }
        }
        if (!matched_alias) {
            SummaSqlError oe = summa_sql__eval_expr(ectx, orders[oi].expr, &keys[oi]);
            if (oe != SUMMA_SQL_OK) {
                for (size_t k = 0u; k <= oi; ++k) {
                    summa_sql_value_free(&keys[k]);
                }
                free(keys);
                return oe;
            }
        }
    }
    *out_keys = keys;
    return SUMMA_SQL_OK;
}

static int summa_sql__sort_cmp(const void* a, const void* b) {
    const SummaSqlSortRow* ra = (const SummaSqlSortRow*)a;
    const SummaSqlSortRow* rb = (const SummaSqlSortRow*)b;
    for (size_t i = 0u; i < g_sort_ncols; ++i) {
        int c = summa_sql__val_cmp(&ra->order_keys[i], &rb->order_keys[i]);
        if (c != 0) {
            return g_sort_orders[i].desc ? -c : c;
        }
    }
    return 0;
}

static char* summa_sql__expr_default_name(const SummaSqlExpr* e, size_t idx) {
    if (e->kind == EXPR_COL) {
        return summa_sql__strdup(e->as.col.col);
    }
    if (e->kind == EXPR_CALL) {
        return summa_sql__strdup(e->as.call.name);
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "col%zu", idx + 1u);
    return summa_sql__strdup(buf);
}

static SummaSqlError
summa_sql__exec_select(SummaSqlParser* p, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res) {
    SummaSqlLexer* lx       = p->lx;
    SummaSqlDb*    db       = p->db;
    bool           distinct = summa_sql__lex_match_kw(lx, "DISTINCT");
    (void)summa_sql__lex_match_kw(lx, "ALL");

    SummaSqlSelItem*   items      = nullptr;
    size_t             item_count = 0u;
    SummaSqlFromItem*  froms      = nullptr;
    size_t             from_count = 0u;
    SummaSqlExpr*      where      = nullptr;
    SummaSqlExpr**     groups     = nullptr;
    size_t             group_cnt  = 0u;
    SummaSqlExpr*      having     = nullptr;
    SummaSqlOrderItem* orders     = nullptr;
    size_t             order_cnt  = 0u;
    SummaSqlExpr*      limit_e    = nullptr;
    SummaSqlExpr*      offset_e   = nullptr;
    SummaSqlError      err        = SUMMA_SQL_OK;

    /* SELECT list */
    for (;;) {
        SummaSqlSelItem it;
        memset(&it, 0, sizeof(it));
        if (lx->cur.kind == TOK_STAR) {
            it.star = true;
            summa_sql__lex_next(lx);
        } else {
            if (lx->cur.kind == TOK_IDENT && lx->pos < lx->len && lx->src[lx->pos] == '.') {
                SummaSqlLexer save = *lx;
                save.cur.str_val   = nullptr;
                save.cur.blob_val  = nullptr;
                char* maybe_tbl    = summa_sql__lex_take_ident(lx);
                summa_sql__lex_next(lx); /* '.' */
                if (lx->cur.kind == TOK_STAR) {
                    it.star     = true;
                    it.star_tbl = maybe_tbl;
                    summa_sql__lex_next(lx);
                } else {
                    free(maybe_tbl);
                    summa_sql__tok_free(&lx->cur);
                    *lx     = save;
                    it.expr = summa_sql__parse_or(p);
                }
            } else {
                it.expr = summa_sql__parse_or(p);
            }
            if (!it.star && !it.expr) {
                err = SUMMA_SQL_ERR_SYNTAX;
                goto cleanup;
            }
            if (!it.star) {
                if (summa_sql__lex_match_kw(lx, "AS")) {
                    it.alias = summa_sql__lex_take_ident(lx);
                    if (!it.alias) {
                        summa_sql__expr_free(it.expr);
                        summa_sql__set_err(db, "expected alias after AS");
                        err = SUMMA_SQL_ERR_SYNTAX;
                        goto cleanup;
                    }
                } else if (lx->cur.kind == TOK_IDENT && !summa_sql__tok_is_kw(&lx->cur, "FROM") &&
                           !summa_sql__tok_is_kw(&lx->cur, "WHERE") && !summa_sql__tok_is_kw(&lx->cur, "GROUP") &&
                           !summa_sql__tok_is_kw(&lx->cur, "ORDER") && !summa_sql__tok_is_kw(&lx->cur, "LIMIT")) {
                    it.alias = summa_sql__lex_take_ident(lx);
                }
            }
        }
        SummaSqlSelItem* ni = (SummaSqlSelItem*)realloc(items, (item_count + 1u) * sizeof(SummaSqlSelItem));
        if (!ni) {
            summa_sql__expr_free(it.expr);
            free(it.alias);
            free(it.star_tbl);
            err = SUMMA_SQL_ERR_NOMEM;
            goto cleanup;
        }
        items               = ni;
        items[item_count++] = it;
        if (lx->cur.kind == TOK_COMMA) {
            summa_sql__lex_next(lx);
            continue;
        }
        break;
    }

    /* FROM / JOINs */
    if (summa_sql__lex_match_kw(lx, "FROM")) {
        SummaSqlJoinType next_j = JOIN_NONE;
        for (;;) {
            char* tname = summa_sql__lex_take_ident(lx);
            if (!tname) {
                summa_sql__set_err(db, "expected table name in FROM");
                err = SUMMA_SQL_ERR_SYNTAX;
                goto cleanup;
            }
            SummaSqlTable* tbl = summa_sql__find_table(&db->state, tname);
            if (!tbl) {
                free(tname);
                summa_sql__set_err(db, "no such table");
                err = SUMMA_SQL_ERR_SEMANTIC;
                goto cleanup;
            }
            char* alias = nullptr;
            if (summa_sql__lex_match_kw(lx, "AS")) {
                alias = summa_sql__lex_take_ident(lx);
            } else if (lx->cur.kind == TOK_IDENT && !summa_sql__tok_is_kw(&lx->cur, "WHERE") &&
                       !summa_sql__tok_is_kw(&lx->cur, "JOIN") && !summa_sql__tok_is_kw(&lx->cur, "INNER") &&
                       !summa_sql__tok_is_kw(&lx->cur, "LEFT") && !summa_sql__tok_is_kw(&lx->cur, "CROSS") &&
                       !summa_sql__tok_is_kw(&lx->cur, "ON") && !summa_sql__tok_is_kw(&lx->cur, "GROUP") &&
                       !summa_sql__tok_is_kw(&lx->cur, "HAVING") && !summa_sql__tok_is_kw(&lx->cur, "ORDER") &&
                       !summa_sql__tok_is_kw(&lx->cur, "LIMIT")) {
                alias = summa_sql__lex_take_ident(lx);
            }
            if (!alias) {
                alias = tname;
            } else {
                free(tname);
            }
            SummaSqlExpr* on_e = nullptr;
            if ((next_j == JOIN_INNER || next_j == JOIN_LEFT) && summa_sql__lex_match_kw(lx, "ON")) {
                on_e = summa_sql__parse_or(p);
                if (!on_e) {
                    free(alias);
                    err = SUMMA_SQL_ERR_SYNTAX;
                    goto cleanup;
                }
            }
            SummaSqlFromItem* nf = (SummaSqlFromItem*)realloc(froms, (from_count + 1u) * sizeof(SummaSqlFromItem));
            if (!nf) {
                free(alias);
                summa_sql__expr_free(on_e);
                err = SUMMA_SQL_ERR_NOMEM;
                goto cleanup;
            }
            froms               = nf;
            froms[from_count++] = (SummaSqlFromItem){next_j, tbl, alias, on_e};

            if (lx->cur.kind == TOK_COMMA || summa_sql__lex_match_kw(lx, "CROSS")) {
                if (lx->cur.kind == TOK_COMMA) {
                    summa_sql__lex_next(lx);
                } else if (!summa_sql__lex_match_kw(lx, "JOIN")) {
                    summa_sql__set_err(db, "expected JOIN after CROSS");
                    err = SUMMA_SQL_ERR_SYNTAX;
                    goto cleanup;
                }
                next_j = JOIN_CROSS;
                continue;
            }
            if (summa_sql__lex_match_kw(lx, "INNER")) {
                if (!summa_sql__lex_match_kw(lx, "JOIN")) {
                    summa_sql__set_err(db, "expected JOIN after INNER");
                    err = SUMMA_SQL_ERR_SYNTAX;
                    goto cleanup;
                }
                next_j = JOIN_INNER;
                continue;
            }
            if (summa_sql__lex_match_kw(lx, "LEFT")) {
                (void)summa_sql__lex_match_kw(lx, "OUTER");
                if (!summa_sql__lex_match_kw(lx, "JOIN")) {
                    summa_sql__set_err(db, "expected JOIN after LEFT");
                    err = SUMMA_SQL_ERR_SYNTAX;
                    goto cleanup;
                }
                next_j = JOIN_LEFT;
                continue;
            }
            if (summa_sql__lex_match_kw(lx, "JOIN")) {
                next_j = JOIN_INNER;
                continue;
            }
            break;
        }
    }

    if (summa_sql__lex_match_kw(lx, "WHERE")) {
        where = summa_sql__parse_or(p);
        if (!where) {
            err = SUMMA_SQL_ERR_SYNTAX;
            goto cleanup;
        }
    }
    if (summa_sql__lex_match_kw(lx, "GROUP")) {
        if (!summa_sql__lex_match_kw(lx, "BY")) {
            summa_sql__set_err(db, "expected BY after GROUP");
            err = SUMMA_SQL_ERR_SYNTAX;
            goto cleanup;
        }
        for (;;) {
            SummaSqlExpr* ge = summa_sql__parse_or(p);
            if (!ge) {
                err = SUMMA_SQL_ERR_SYNTAX;
                goto cleanup;
            }
            SummaSqlExpr** ng = (SummaSqlExpr**)realloc(groups, (group_cnt + 1u) * sizeof(SummaSqlExpr*));
            if (!ng) {
                summa_sql__expr_free(ge);
                err = SUMMA_SQL_ERR_NOMEM;
                goto cleanup;
            }
            groups              = ng;
            groups[group_cnt++] = ge;
            if (lx->cur.kind == TOK_COMMA) {
                summa_sql__lex_next(lx);
                continue;
            }
            break;
        }
    }
    if (summa_sql__lex_match_kw(lx, "HAVING")) {
        having = summa_sql__parse_or(p);
        if (!having) {
            err = SUMMA_SQL_ERR_SYNTAX;
            goto cleanup;
        }
    }
    if (summa_sql__lex_match_kw(lx, "ORDER")) {
        if (!summa_sql__lex_match_kw(lx, "BY")) {
            summa_sql__set_err(db, "expected BY after ORDER");
            err = SUMMA_SQL_ERR_SYNTAX;
            goto cleanup;
        }
        for (;;) {
            SummaSqlExpr* oe = summa_sql__parse_or(p);
            if (!oe) {
                err = SUMMA_SQL_ERR_SYNTAX;
                goto cleanup;
            }
            bool desc = false;
            if (summa_sql__lex_match_kw(lx, "DESC")) {
                desc = true;
            } else {
                (void)summa_sql__lex_match_kw(lx, "ASC");
            }
            SummaSqlOrderItem* no = (SummaSqlOrderItem*)realloc(orders, (order_cnt + 1u) * sizeof(SummaSqlOrderItem));
            if (!no) {
                summa_sql__expr_free(oe);
                err = SUMMA_SQL_ERR_NOMEM;
                goto cleanup;
            }
            orders              = no;
            orders[order_cnt++] = (SummaSqlOrderItem){oe, desc};
            if (lx->cur.kind == TOK_COMMA) {
                summa_sql__lex_next(lx);
                continue;
            }
            break;
        }
    }
    if (summa_sql__lex_match_kw(lx, "LIMIT")) {
        limit_e = summa_sql__parse_or(p);
        if (!limit_e) {
            err = SUMMA_SQL_ERR_SYNTAX;
            goto cleanup;
        }
        if (summa_sql__lex_match_kw(lx, "OFFSET")) {
            offset_e = summa_sql__parse_or(p);
            if (!offset_e) {
                err = SUMMA_SQL_ERR_SYNTAX;
                goto cleanup;
            }
        }
    }

    /* Resolve expanded SELECT columns */
    SummaSqlExpr** exp_exprs = nullptr;
    char**         exp_names = nullptr;
    size_t         exp_count = 0u;
    for (size_t i = 0u; i < item_count; ++i) {
        if (items[i].star) {
            bool matched_tbl = false;
            for (size_t t = 0u; t < from_count; ++t) {
                if (items[i].star_tbl && summa_sql__strcasecmp(froms[t].alias, items[i].star_tbl) != 0 &&
                    summa_sql__strcasecmp(froms[t].tbl->name, items[i].star_tbl) != 0) {
                    continue;
                }
                matched_tbl = true;
                for (size_t c = 0u; c < froms[t].tbl->col_count; ++c) {
                    SummaSqlExpr* ce = summa_sql__expr_new(EXPR_COL);
                    if (!ce) {
                        err = SUMMA_SQL_ERR_NOMEM;
                        goto free_exp;
                    }
                    ce->as.col.tbl    = summa_sql__strdup(froms[t].alias);
                    ce->as.col.col    = summa_sql__strdup(froms[t].tbl->cols[c].name);
                    char*          nm = summa_sql__strdup(froms[t].tbl->cols[c].name);
                    SummaSqlExpr** ne = (SummaSqlExpr**)realloc(exp_exprs, (exp_count + 1u) * sizeof(SummaSqlExpr*));
                    char**         nn = (char**)realloc(exp_names, (exp_count + 1u) * sizeof(char*));
                    if (!ne || !nn || !nm) {
                        summa_sql__expr_free(ce);
                        free(nm);
                        if (ne) {
                            exp_exprs = ne;
                        }
                        if (nn) {
                            exp_names = nn;
                        }
                        err = SUMMA_SQL_ERR_NOMEM;
                        goto free_exp;
                    }
                    exp_exprs            = ne;
                    exp_names            = nn;
                    exp_exprs[exp_count] = ce;
                    exp_names[exp_count] = nm;
                    exp_count++;
                }
            }
            if (!matched_tbl) {
                summa_sql__set_err(db, "no table for *");
                err = SUMMA_SQL_ERR_SEMANTIC;
                goto free_exp;
            }
        } else {
            char*          nm = items[i].alias ? summa_sql__strdup(items[i].alias)
                                               : summa_sql__expr_default_name(items[i].expr, exp_count);
            SummaSqlExpr** ne = (SummaSqlExpr**)realloc(exp_exprs, (exp_count + 1u) * sizeof(SummaSqlExpr*));
            char**         nn = (char**)realloc(exp_names, (exp_count + 1u) * sizeof(char*));
            if (!ne || !nn || !nm) {
                free(nm);
                if (ne) {
                    exp_exprs = ne;
                }
                if (nn) {
                    exp_names = nn;
                }
                err = SUMMA_SQL_ERR_NOMEM;
                goto free_exp;
            }
            exp_exprs            = ne;
            exp_names            = nn;
            exp_exprs[exp_count] = items[i].expr;
            items[i].expr        = nullptr; /* ownership moved */
            exp_names[exp_count] = nm;
            exp_count++;
        }
    }

    /* Check if aggregation is active */
    bool has_agg = (group_cnt > 0u || having != nullptr);
    for (size_t i = 0u; !has_agg && i < exp_count; ++i) {
        has_agg = summa_sql__expr_has_agg(exp_exprs[i]);
    }

    /* Materialize combined FROM/JOIN row tuples (packed as row_count * from_count) */
    size_t              ntbl    = from_count;
    size_t*             tuples  = nullptr;
    size_t              ntuples = 0u;
    size_t              tcap    = 0u;
    SummaSqlScopeTable* scope   = ntbl > 0u ? (SummaSqlScopeTable*)calloc(ntbl, sizeof(SummaSqlScopeTable)) : nullptr;
    for (size_t t = 0u; t < ntbl; ++t) {
        scope[t].alias = froms[t].alias;
        scope[t].tbl   = froms[t].tbl;
    }

    if (ntbl == 0u) {
        ntuples = 1u;
    } else if (ntbl == 1u) {
        SummaSqlEvalCtx ectx = {
            .db = db, .params = params, .param_count = param_count, .tables = scope, .table_count = 1u};
        SummaSqlRowIdVec cand = {0};
        if (!summa_sql__try_index_scan(db, froms[0].tbl, where, &ectx, &cand)) {
            db->stats.table_scans++;
            for (size_t r = 0u; r < froms[0].tbl->row_count; ++r) {
                if (!summa_sql__rowid_vec_push(&cand, froms[0].tbl->rows[r].rowid)) {
                    free(cand.items);
                    err = SUMMA_SQL_ERR_NOMEM;
                    goto free_join;
                }
            }
        }
        for (size_t i = 0u; i < cand.count; ++i) {
            size_t ridx = summa_sql__find_row_idx(froms[0].tbl, cand.items[i]);
            if (ridx == SIZE_MAX) {
                continue;
            }
            if (where) {
                scope[0].row_idx = ridx;
                SummaSqlValue wv = summa_sql_val_null();
                err              = summa_sql__eval_expr(&ectx, where, &wv);
                if (err != SUMMA_SQL_OK) {
                    free(cand.items);
                    goto free_join;
                }
                bool is_n = false;
                bool ok   = summa_sql__val_truthy(&wv, &is_n) && !is_n;
                summa_sql_value_free(&wv);
                if (!ok) {
                    continue;
                }
            }
            if (!summa_sql__push_tuple(&tuples, &ntuples, &tcap, ntbl, &ridx)) {
                free(cand.items);
                err = SUMMA_SQL_ERR_NOMEM;
                goto free_join;
            }
        }
        free(cand.items);
    } else {
        db->stats.table_scans++;
        /* Start with table 0 */
        size_t* cur = (size_t*)calloc(ntbl, sizeof(size_t));
        for (size_t r = 0u; r < froms[0].tbl->row_count; ++r) {
            cur[0] = r;
            if (!summa_sql__push_tuple(&tuples, &ntuples, &tcap, ntbl, cur)) {
                free(cur);
                err = SUMMA_SQL_ERR_NOMEM;
                goto free_join;
            }
        }
        free(cur);
        for (size_t jt = 1u; jt < ntbl; ++jt) {
            size_t*         next_tuples = nullptr;
            size_t          next_n      = 0u;
            size_t          next_cap    = 0u;
            SummaSqlEvalCtx jctx        = {
                .db = db, .params = params, .param_count = param_count, .tables = scope, .table_count = jt + 1u};
            for (size_t ti = 0u; ti < ntuples; ++ti) {
                for (size_t k = 0u; k < jt; ++k) {
                    size_t enc           = tuples[ti * ntbl + k];
                    scope[k].is_null_row = (enc == SIZE_MAX);
                    scope[k].row_idx     = (enc == SIZE_MAX) ? 0u : enc;
                }
                bool matched_any = false;
                for (size_t r = 0u; r < froms[jt].tbl->row_count; ++r) {
                    scope[jt].is_null_row = false;
                    scope[jt].row_idx     = r;
                    bool ok               = true;
                    if (froms[jt].on_expr) {
                        SummaSqlValue ov = summa_sql_val_null();
                        err              = summa_sql__eval_expr(&jctx, froms[jt].on_expr, &ov);
                        if (err != SUMMA_SQL_OK) {
                            free(next_tuples);
                            goto free_join;
                        }
                        bool is_n = false;
                        ok        = summa_sql__val_truthy(&ov, &is_n) && !is_n;
                        summa_sql_value_free(&ov);
                    }
                    if (ok) {
                        matched_any = true;
                        if (next_n == next_cap) {
                            size_t  nc = next_cap == 0u ? 16u : next_cap * 2u;
                            size_t* nt = (size_t*)realloc(next_tuples, nc * ntbl * sizeof(size_t));
                            if (!nt) {
                                free(next_tuples);
                                err = SUMMA_SQL_ERR_NOMEM;
                                goto free_join;
                            }
                            next_tuples = nt;
                            next_cap    = nc;
                        }
                        memcpy(next_tuples + next_n * ntbl, tuples + ti * ntbl, jt * sizeof(size_t));
                        next_tuples[next_n * ntbl + jt] = r;
                        next_n++;
                    }
                }
                if (!matched_any && froms[jt].join_type == JOIN_LEFT) {
                    if (next_n == next_cap) {
                        size_t  nc = next_cap == 0u ? 16u : next_cap * 2u;
                        size_t* nt = (size_t*)realloc(next_tuples, nc * ntbl * sizeof(size_t));
                        if (!nt) {
                            free(next_tuples);
                            err = SUMMA_SQL_ERR_NOMEM;
                            goto free_join;
                        }
                        next_tuples = nt;
                        next_cap    = nc;
                    }
                    memcpy(next_tuples + next_n * ntbl, tuples + ti * ntbl, jt * sizeof(size_t));
                    next_tuples[next_n * ntbl + jt] = SIZE_MAX;
                    next_n++;
                }
            }
            free(tuples);
            tuples  = next_tuples;
            ntuples = next_n;
            tcap    = next_cap;
        }
        /* Apply WHERE after JOINs */
        if (where) {
            SummaSqlEvalCtx wctx = {
                .db = db, .params = params, .param_count = param_count, .tables = scope, .table_count = ntbl};
            size_t wn = 0u;
            for (size_t ti = 0u; ti < ntuples; ++ti) {
                for (size_t k = 0u; k < ntbl; ++k) {
                    size_t enc           = tuples[ti * ntbl + k];
                    scope[k].is_null_row = (enc == SIZE_MAX);
                    scope[k].row_idx     = (enc == SIZE_MAX) ? 0u : enc;
                }
                SummaSqlValue wv = summa_sql_val_null();
                err              = summa_sql__eval_expr(&wctx, where, &wv);
                if (err != SUMMA_SQL_OK) {
                    goto free_join;
                }
                bool is_n = false;
                bool ok   = summa_sql__val_truthy(&wv, &is_n) && !is_n;
                summa_sql_value_free(&wv);
                if (ok) {
                    if (wn != ti) {
                        memcpy(tuples + wn * ntbl, tuples + ti * ntbl, ntbl * sizeof(size_t));
                    }
                    wn++;
                }
            }
            ntuples = wn;
        }
    }

    /* Group & project into sortable rows */
    SummaSqlSortRow* srows    = nullptr;
    size_t           srow_cnt = 0u;
    size_t           srow_cap = 0u;

    if (!has_agg) {
        SummaSqlEvalCtx ectx = {
            .db = db, .params = params, .param_count = param_count, .tables = scope, .table_count = ntbl};
        for (size_t ti = 0u; ti < ntuples; ++ti) {
            for (size_t k = 0u; k < ntbl; ++k) {
                size_t enc           = tuples[ti * ntbl + k];
                scope[k].is_null_row = (enc == SIZE_MAX);
                scope[k].row_idx     = (enc == SIZE_MAX) ? 0u : enc;
            }
            SummaSqlValue* cells = (SummaSqlValue*)calloc(exp_count, sizeof(SummaSqlValue));
            if (!cells) {
                err = SUMMA_SQL_ERR_NOMEM;
                break;
            }
            for (size_t c = 0u; c < exp_count; ++c) {
                err = summa_sql__eval_expr(&ectx, exp_exprs[c], &cells[c]);
                if (err != SUMMA_SQL_OK) {
                    break;
                }
            }
            if (err != SUMMA_SQL_OK) {
                for (size_t c = 0u; c < exp_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                break;
            }
            SummaSqlValue* okeys = nullptr;
            err = summa_sql__eval_order_keys(&ectx, orders, order_cnt, exp_names, exp_count, cells, &okeys);
            if (err != SUMMA_SQL_OK) {
                for (size_t c = 0u; c < exp_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                break;
            }
            if (srow_cnt == srow_cap) {
                size_t           nc = srow_cap == 0u ? 16u : srow_cap * 2u;
                SummaSqlSortRow* ns = (SummaSqlSortRow*)realloc(srows, nc * sizeof(SummaSqlSortRow));
                if (!ns) {
                    for (size_t c = 0u; c < exp_count; ++c) {
                        summa_sql_value_free(&cells[c]);
                    }
                    free(cells);
                    for (size_t k = 0u; k < order_cnt; ++k) {
                        summa_sql_value_free(&okeys[k]);
                    }
                    free(okeys);
                    err = SUMMA_SQL_ERR_NOMEM;
                    break;
                }
                srows    = ns;
                srow_cap = nc;
            }
            srows[srow_cnt++] = (SummaSqlSortRow){cells, okeys};
        }
    } else {
        typedef struct {
            SummaSqlValue* keys;
            size_t*        rows;
            size_t         count;
            size_t         cap;
        } SummaSqlGroup;

        SummaSqlGroup*  glist = nullptr;
        size_t          gcnt  = 0u;
        SummaSqlEvalCtx gctx  = {
            .db = db, .params = params, .param_count = param_count, .tables = scope, .table_count = ntbl};

        if (group_cnt == 0u) {
            /* Single whole-table aggregate group (even if 0 input rows) */
            glist = (SummaSqlGroup*)calloc(1u, sizeof(SummaSqlGroup));
            gcnt  = 1u;
            if (ntuples > 0u) {
                glist[0].rows  = tuples;
                glist[0].count = ntuples;
            }
        } else {
            for (size_t ti = 0u; ti < ntuples; ++ti) {
                for (size_t k = 0u; k < ntbl; ++k) {
                    size_t enc           = tuples[ti * ntbl + k];
                    scope[k].is_null_row = (enc == SIZE_MAX);
                    scope[k].row_idx     = (enc == SIZE_MAX) ? 0u : enc;
                }
                SummaSqlValue* gkeys = (SummaSqlValue*)calloc(group_cnt, sizeof(SummaSqlValue));
                for (size_t gk = 0u; gk < group_cnt; ++gk) {
                    err = summa_sql__eval_expr(&gctx, groups[gk], &gkeys[gk]);
                    if (err != SUMMA_SQL_OK) {
                        break;
                    }
                }
                if (err != SUMMA_SQL_OK) {
                    for (size_t gk = 0u; gk < group_cnt; ++gk) {
                        summa_sql_value_free(&gkeys[gk]);
                    }
                    free(gkeys);
                    break;
                }
                size_t hit = SIZE_MAX;
                for (size_t gi = 0u; gi < gcnt; ++gi) {
                    bool eq = true;
                    for (size_t gk = 0u; gk < group_cnt; ++gk) {
                        if (summa_sql__val_cmp(&glist[gi].keys[gk], &gkeys[gk]) != 0) {
                            eq = false;
                            break;
                        }
                    }
                    if (eq) {
                        hit = gi;
                        break;
                    }
                }
                if (hit == SIZE_MAX) {
                    SummaSqlGroup* ng = (SummaSqlGroup*)realloc(glist, (gcnt + 1u) * sizeof(SummaSqlGroup));
                    if (!ng) {
                        for (size_t gk = 0u; gk < group_cnt; ++gk) {
                            summa_sql_value_free(&gkeys[gk]);
                        }
                        free(gkeys);
                        err = SUMMA_SQL_ERR_NOMEM;
                        break;
                    }
                    glist      = ng;
                    hit        = gcnt++;
                    glist[hit] = (SummaSqlGroup){.keys = gkeys};
                } else {
                    for (size_t gk = 0u; gk < group_cnt; ++gk) {
                        summa_sql_value_free(&gkeys[gk]);
                    }
                    free(gkeys);
                }
                if (glist[hit].count == glist[hit].cap) {
                    size_t  nc = glist[hit].cap == 0u ? 8u : glist[hit].cap * 2u;
                    size_t* nr = (size_t*)realloc(glist[hit].rows, nc * ntbl * sizeof(size_t));
                    if (!nr) {
                        err = SUMMA_SQL_ERR_NOMEM;
                        break;
                    }
                    glist[hit].rows = nr;
                    glist[hit].cap  = nc;
                }
                memcpy(glist[hit].rows + glist[hit].count * ntbl, tuples + ti * ntbl, ntbl * sizeof(size_t));
                glist[hit].count++;
            }
        }

        for (size_t gi = 0u; err == SUMMA_SQL_OK && gi < gcnt; ++gi) {
            if (glist[gi].count > 0u && ntbl > 0u) {
                for (size_t k = 0u; k < ntbl; ++k) {
                    size_t enc           = glist[gi].rows[k];
                    scope[k].is_null_row = (enc == SIZE_MAX);
                    scope[k].row_idx     = (enc == SIZE_MAX) ? 0u : enc;
                }
            }
            SummaSqlEvalCtx actx = {
                .db            = db,
                .params        = params,
                .param_count   = param_count,
                .tables        = scope,
                .table_count   = ntbl,
                .group_indices = glist[gi].rows,
                .group_count   = glist[gi].count,
                .in_agg        = true,
            };
            if (having) {
                SummaSqlValue hv = summa_sql_val_null();
                err              = summa_sql__eval_expr(&actx, having, &hv);
                if (err != SUMMA_SQL_OK) {
                    break;
                }
                bool is_n = false;
                bool ok   = summa_sql__val_truthy(&hv, &is_n) && !is_n;
                summa_sql_value_free(&hv);
                if (!ok) {
                    continue;
                }
            }
            SummaSqlValue* cells = (SummaSqlValue*)calloc(exp_count, sizeof(SummaSqlValue));
            if (!cells) {
                err = SUMMA_SQL_ERR_NOMEM;
                break;
            }
            for (size_t c = 0u; c < exp_count; ++c) {
                err = summa_sql__eval_expr(&actx, exp_exprs[c], &cells[c]);
                if (err != SUMMA_SQL_OK) {
                    break;
                }
            }
            if (err != SUMMA_SQL_OK) {
                for (size_t c = 0u; c < exp_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                break;
            }
            SummaSqlValue* okeys = nullptr;
            err = summa_sql__eval_order_keys(&actx, orders, order_cnt, exp_names, exp_count, cells, &okeys);
            if (err != SUMMA_SQL_OK) {
                for (size_t c = 0u; c < exp_count; ++c) {
                    summa_sql_value_free(&cells[c]);
                }
                free(cells);
                break;
            }
            if (srow_cnt == srow_cap) {
                size_t           nc = srow_cap == 0u ? 16u : srow_cap * 2u;
                SummaSqlSortRow* ns = (SummaSqlSortRow*)realloc(srows, nc * sizeof(SummaSqlSortRow));
                if (!ns) {
                    for (size_t c = 0u; c < exp_count; ++c) {
                        summa_sql_value_free(&cells[c]);
                    }
                    free(cells);
                    for (size_t k = 0u; k < order_cnt; ++k) {
                        summa_sql_value_free(&okeys[k]);
                    }
                    free(okeys);
                    err = SUMMA_SQL_ERR_NOMEM;
                    break;
                }
                srows    = ns;
                srow_cap = nc;
            }
            srows[srow_cnt++] = (SummaSqlSortRow){cells, okeys};
        }

        if (group_cnt == 0u) {
            free(glist);
        } else {
            for (size_t gi = 0u; gi < gcnt; ++gi) {
                for (size_t gk = 0u; gk < group_cnt; ++gk) {
                    summa_sql_value_free(&glist[gi].keys[gk]);
                }
                free(glist[gi].keys);
                free(glist[gi].rows);
            }
            free(glist);
        }
    }

    if (err != SUMMA_SQL_OK) {
        summa_sql__free_srows(&srows, &srow_cnt, exp_count, order_cnt);
        goto free_join;
    }

    /* DISTINCT deduplication */
    if (distinct && srow_cnt > 1u) {
        size_t w = 0u;
        for (size_t r = 0u; r < srow_cnt; ++r) {
            bool dup = false;
            for (size_t pr = 0u; pr < w; ++pr) {
                bool eq = true;
                for (size_t c = 0u; c < exp_count; ++c) {
                    if (summa_sql__val_cmp(&srows[pr].cells[c], &srows[r].cells[c]) != 0) {
                        eq = false;
                        break;
                    }
                }
                if (eq) {
                    dup = true;
                    break;
                }
            }
            if (dup) {
                for (size_t c = 0u; c < exp_count; ++c) {
                    summa_sql_value_free(&srows[r].cells[c]);
                }
                free(srows[r].cells);
                for (size_t k = 0u; k < order_cnt; ++k) {
                    summa_sql_value_free(&srows[r].order_keys[k]);
                }
                free(srows[r].order_keys);
            } else {
                srows[w++] = srows[r];
            }
        }
        srow_cnt = w;
    }

    /* ORDER BY */
    if (order_cnt > 0u && srow_cnt > 1u) {
        g_sort_orders = orders;
        g_sort_ncols  = order_cnt;
        qsort(srows, srow_cnt, sizeof(SummaSqlSortRow), summa_sql__sort_cmp);
    }

    /* LIMIT / OFFSET */
    size_t start_r = 0u;
    size_t end_r   = srow_cnt;
    if (offset_e) {
        SummaSqlEvalCtx lctx = {.db = db, .params = params, .param_count = param_count};
        SummaSqlValue   ov   = summa_sql_val_null();
        err                  = summa_sql__eval_expr(&lctx, offset_e, &ov);
        if (err == SUMMA_SQL_OK && ov.type == SUMMA_SQL_VAL_INT && ov.as.i > 0) {
            start_r = (size_t)ov.as.i < srow_cnt ? (size_t)ov.as.i : srow_cnt;
        }
        summa_sql_value_free(&ov);
        if (err != SUMMA_SQL_OK) {
            summa_sql__free_srows(&srows, &srow_cnt, exp_count, order_cnt);
            goto free_join;
        }
    }
    if (limit_e) {
        SummaSqlEvalCtx lctx = {.db = db, .params = params, .param_count = param_count};
        SummaSqlValue   lv   = summa_sql_val_null();
        err                  = summa_sql__eval_expr(&lctx, limit_e, &lv);
        if (err == SUMMA_SQL_OK && lv.type == SUMMA_SQL_VAL_INT) {
            if (lv.as.i <= 0) {
                end_r = start_r;
            } else {
                size_t want = (size_t)lv.as.i;
                end_r       = (start_r + want < srow_cnt) ? (start_r + want) : srow_cnt;
            }
        }
        summa_sql_value_free(&lv);
        if (err != SUMMA_SQL_OK) {
            summa_sql__free_srows(&srows, &srow_cnt, exp_count, order_cnt);
            goto free_join;
        }
    }

    if (out_res) {
        summa_sql_result_free(out_res);
        out_res->col_names = exp_names;
        out_res->col_count = exp_count;
        exp_names          = nullptr;
        size_t out_n       = end_r - start_r;
        if (out_n > 0u) {
            out_res->rows = (SummaSqlResultRow*)calloc(out_n, sizeof(SummaSqlResultRow));
            if (!out_res->rows) {
                summa_sql__free_srows(&srows, &srow_cnt, exp_count, order_cnt);
                err = SUMMA_SQL_ERR_NOMEM;
                goto free_join;
            }
            out_res->row_count = out_n;
            for (size_t r = 0u; r < out_n; ++r) {
                out_res->rows[r].cells   = srows[start_r + r].cells;
                srows[start_r + r].cells = nullptr;
            }
        }
    }
    for (size_t r = 0u; r < srow_cnt; ++r) {
        if (srows[r].cells) {
            for (size_t c = 0u; c < exp_count; ++c) {
                summa_sql_value_free(&srows[r].cells[c]);
            }
            free(srows[r].cells);
        }
        for (size_t k = 0u; k < order_cnt; ++k) {
            summa_sql_value_free(&srows[r].order_keys[k]);
        }
        free(srows[r].order_keys);
    }
    free(srows);

free_join:
    free(tuples);
    free(scope);
free_exp:
    for (size_t i = 0u; i < exp_count; ++i) {
        summa_sql__expr_free(exp_exprs[i]);
        if (exp_names) {
            free(exp_names[i]);
        }
    }
    free(exp_exprs);
    free(exp_names);
cleanup:
    for (size_t i = 0u; i < item_count; ++i) {
        summa_sql__expr_free(items[i].expr);
        free(items[i].alias);
        free(items[i].star_tbl);
    }
    free(items);
    for (size_t i = 0u; i < from_count; ++i) {
        free(froms[i].alias);
        summa_sql__expr_free(froms[i].on_expr);
    }
    free(froms);
    summa_sql__expr_free(where);
    for (size_t i = 0u; i < group_cnt; ++i) {
        summa_sql__expr_free(groups[i]);
    }
    free(groups);
    summa_sql__expr_free(having);
    for (size_t i = 0u; i < order_cnt; ++i) {
        summa_sql__expr_free(orders[i].expr);
    }
    free(orders);
    summa_sql__expr_free(limit_e);
    summa_sql__expr_free(offset_e);
    return err;
}

/* ── Top-Level Statement Dispatch & Atomic Savepoints ─────────────────────── */

static SummaSqlError summa_sql__exec_sql_internal(
    SummaSqlDb* db, const char* sql, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res) {
    SummaSqlLexer lx;
    memset(&lx, 0, sizeof(lx));
    lx.src = sql;
    lx.len = strlen(sql);
    summa_sql__lex_next(&lx);

    SummaSqlError err = SUMMA_SQL_OK;
    while (lx.cur.kind != TOK_EOF) {
        if (lx.cur.kind == TOK_SEMI) {
            summa_sql__lex_next(&lx);
            continue;
        }
        if (lx.cur.kind == TOK_BAD) {
            summa_sql__set_err(db, "lexical error in sql");
            err = SUMMA_SQL_ERR_SYNTAX;
            break;
        }
        const char* stmt_start = lx.cur.start;
        if (summa_sql__tok_is_kw(&lx.cur, "BEGIN")) {
            summa_sql__lex_next(&lx);
            (void)summa_sql__lex_match_kw(&lx, "TRANSACTION");
            if (db->in_tx) {
                summa_sql__set_err(db, "cannot start nested transaction");
                err = SUMMA_SQL_ERR_TX;
                break;
            }
            SummaSqlState* snap = (SummaSqlState*)calloc(1u, sizeof(SummaSqlState));
            if (!snap) {
                err = SUMMA_SQL_ERR_NOMEM;
                break;
            }
            err = summa_sql__state_clone(&db->state, snap);
            if (err != SUMMA_SQL_OK) {
                free(snap);
                break;
            }
            db->tx_snap     = snap;
            db->in_tx       = true;
            db->tx_ops.len  = 0u;
            db->tx_op_count = 0u;
            continue;
        }
        if (summa_sql__tok_is_kw(&lx.cur, "COMMIT") || summa_sql__tok_is_kw(&lx.cur, "END")) {
            summa_sql__lex_next(&lx);
            (void)summa_sql__lex_match_kw(&lx, "TRANSACTION");
            if (!db->in_tx) {
                summa_sql__set_err(db, "no active transaction to commit");
                err = SUMMA_SQL_ERR_TX;
                break;
            }
            err = summa_sql__wal_flush_frame(db, db->wal_fp, &db->tx_ops, db->tx_op_count, &db->stats.wal_bytes);
            if (err != SUMMA_SQL_OK) {
                break;
            }
            summa_sql__state_free(db->tx_snap);
            free(db->tx_snap);
            db->tx_snap     = nullptr;
            db->in_tx       = false;
            db->tx_ops.len  = 0u;
            db->tx_op_count = 0u;
            db->stats.total_commits++;
            continue;
        }
        if (summa_sql__tok_is_kw(&lx.cur, "ROLLBACK")) {
            summa_sql__lex_next(&lx);
            (void)summa_sql__lex_match_kw(&lx, "TRANSACTION");
            if (!db->in_tx) {
                summa_sql__set_err(db, "no active transaction to rollback");
                err = SUMMA_SQL_ERR_TX;
                break;
            }
            summa_sql__state_free(&db->state);
            db->state = *db->tx_snap;
            free(db->tx_snap);
            db->tx_snap     = nullptr;
            db->in_tx       = false;
            db->tx_ops.len  = 0u;
            db->tx_op_count = 0u;
            continue;
        }

        /* Find end of current statement for DDL WAL recording */
        const char* scan = stmt_start;
        bool        in_s = false;
        while (scan < lx.src + lx.len) {
            if (*scan == '\'') {
                in_s = !in_s;
            } else if (!in_s && *scan == ';') {
                break;
            }
            ++scan;
        }
        size_t stmt_len = (size_t)(scan - stmt_start);
        while (stmt_len > 0u && isspace((unsigned char)stmt_start[stmt_len - 1u])) {
            --stmt_len;
        }

        bool          is_write  = !summa_sql__tok_is_kw(&lx.cur, "SELECT");
        SummaSqlState stmt_snap = {0};
        size_t        saved_ops = db->tx_ops.len;
        uint32_t      saved_cnt = db->tx_op_count;
        if (is_write && !db->in_replay) {
            err = summa_sql__state_clone(&db->state, &stmt_snap);
            if (err != SUMMA_SQL_OK) {
                break;
            }
        }

        SummaSqlParser p = {.lx = &lx, .db = db, .next_param = 1u};
        if (summa_sql__lex_match_kw(&lx, "SELECT")) {
            err = summa_sql__exec_select(&p, params, param_count, out_res);
        } else if (summa_sql__lex_match_kw(&lx, "CREATE")) {
            if (summa_sql__lex_match_kw(&lx, "TABLE")) {
                err = summa_sql__exec_create_table(&p, stmt_start, stmt_len);
            } else if (summa_sql__lex_match_kw(&lx, "UNIQUE")) {
                if (!summa_sql__lex_match_kw(&lx, "INDEX")) {
                    summa_sql__set_err(db, "expected INDEX after UNIQUE");
                    err = SUMMA_SQL_ERR_SYNTAX;
                } else {
                    err = summa_sql__exec_create_index(&p, true, stmt_start, stmt_len);
                }
            } else if (summa_sql__lex_match_kw(&lx, "INDEX")) {
                err = summa_sql__exec_create_index(&p, false, stmt_start, stmt_len);
            } else {
                summa_sql__set_err(db, "expected TABLE or INDEX after CREATE");
                err = SUMMA_SQL_ERR_SYNTAX;
            }
        } else if (summa_sql__lex_match_kw(&lx, "DROP")) {
            if (summa_sql__lex_match_kw(&lx, "TABLE")) {
                err = summa_sql__exec_drop_table(&p, stmt_start, stmt_len);
            } else if (summa_sql__lex_match_kw(&lx, "INDEX")) {
                err = summa_sql__exec_drop_index(&p, stmt_start, stmt_len);
            } else {
                summa_sql__set_err(db, "expected TABLE or INDEX after DROP");
                err = SUMMA_SQL_ERR_SYNTAX;
            }
        } else if (summa_sql__lex_match_kw(&lx, "ALTER")) {
            if (!summa_sql__lex_match_kw(&lx, "TABLE")) {
                summa_sql__set_err(db, "expected TABLE after ALTER");
                err = SUMMA_SQL_ERR_SYNTAX;
            } else {
                err = summa_sql__exec_alter_table(&p, stmt_start, stmt_len);
            }
        } else if (summa_sql__lex_match_kw(&lx, "INSERT")) {
            err = summa_sql__exec_insert(&p, params, param_count, out_res);
        } else if (summa_sql__lex_match_kw(&lx, "UPDATE")) {
            err = summa_sql__exec_update(&p, params, param_count, out_res);
        } else if (summa_sql__lex_match_kw(&lx, "DELETE")) {
            err = summa_sql__exec_delete(&p, params, param_count, out_res);
        } else {
            summa_sql__set_err(db, "unsupported SQL statement");
            err = SUMMA_SQL_ERR_SYNTAX;
        }

        if (err == SUMMA_SQL_OK && lx.cur.kind != TOK_SEMI && lx.cur.kind != TOK_EOF) {
            summa_sql__set_err(db, "unexpected trailing tokens");
            err = SUMMA_SQL_ERR_SYNTAX;
        }

        if (is_write && !db->in_replay) {
            if (err != SUMMA_SQL_OK) {
                summa_sql__state_free(&db->state);
                db->state       = stmt_snap;
                db->tx_ops.len  = saved_ops;
                db->tx_op_count = saved_cnt;
                break;
            }
            summa_sql__state_free(&stmt_snap);
            if (!db->in_tx && db->tx_op_count > 0u) {
                err = summa_sql__wal_flush_frame(db, db->wal_fp, &db->tx_ops, db->tx_op_count, &db->stats.wal_bytes);
                db->tx_ops.len  = 0u;
                db->tx_op_count = 0u;
                if (err != SUMMA_SQL_OK) {
                    break;
                }
                db->stats.total_commits++;
            }
        } else if (err != SUMMA_SQL_OK) {
            break;
        }
    }

    summa_sql__tok_free(&lx.cur);
    return err;
}

/* ── WAL Replay, Open, Close, Compact & Stats ─────────────────────────────── */

static SummaSqlError summa_sql__replay_frame(SummaSqlDb* db, const uint8_t* payload, size_t plen) {
    if (plen < 4u) {
        return SUMMA_SQL_ERR_CORRUPT;
    }
    size_t   pos      = 0u;
    uint32_t op_count = summa_sql__r32(payload);
    pos += 4u;
    db->in_replay     = true;
    SummaSqlError err = SUMMA_SQL_OK;

    for (uint32_t oi = 0u; oi < op_count && err == SUMMA_SQL_OK; ++oi) {
        if (pos >= plen) {
            err = SUMMA_SQL_ERR_CORRUPT;
            break;
        }
        uint8_t kind = payload[pos++];
        if (kind == SUMMA_SQL__WAL_OP_DDL) {
            if (plen - pos < 4u) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            uint32_t sl = summa_sql__r32(payload + pos);
            pos += 4u;
            if (plen - pos < sl) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            char* sql = summa_sql__strndup((const char*)(payload + pos), sl);
            pos += sl;
            if (!sql) {
                err = SUMMA_SQL_ERR_NOMEM;
                break;
            }
            err = summa_sql__exec_sql_internal(db, sql, nullptr, 0u, nullptr);
            free(sql);
        } else if (kind == SUMMA_SQL__WAL_OP_INSERT || kind == SUMMA_SQL__WAL_OP_UPDATE) {
            if (plen - pos < 4u) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            uint32_t tl = summa_sql__r32(payload + pos);
            pos += 4u;
            if (plen - pos < tl + 12u) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            char* tname = summa_sql__strndup((const char*)(payload + pos), tl);
            pos += tl;
            uint64_t rowid = summa_sql__r64(payload + pos);
            pos += 8u;
            uint32_t ncols = summa_sql__r32(payload + pos);
            pos += 4u;
            SummaSqlTable* tbl = tname ? summa_sql__find_table(&db->state, tname) : nullptr;
            free(tname);
            if (!tbl || ncols != tbl->col_count) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            SummaSqlValue* cells = (SummaSqlValue*)calloc(ncols, sizeof(SummaSqlValue));
            if (!cells) {
                err = SUMMA_SQL_ERR_NOMEM;
                break;
            }
            for (uint32_t c = 0u; c < ncols; ++c) {
                if (!summa_sql__read_val(payload, plen, &pos, &cells[c])) {
                    for (uint32_t j = 0u; j <= c; ++j) {
                        summa_sql_value_free(&cells[j]);
                    }
                    free(cells);
                    err = SUMMA_SQL_ERR_CORRUPT;
                    break;
                }
            }
            if (err != SUMMA_SQL_OK) {
                break;
            }
            if (kind == SUMMA_SQL__WAL_OP_INSERT) {
                if (rowid >= tbl->next_rowid) {
                    tbl->next_rowid = rowid + 1u;
                }
                err = summa_sql__validate_and_index_insert(db, tbl, rowid, cells, false);
                if (err != SUMMA_SQL_OK || !summa_sql__table_insert_sorted(tbl, (SummaSqlRow){rowid, cells})) {
                    for (uint32_t c = 0u; c < ncols; ++c) {
                        summa_sql_value_free(&cells[c]);
                    }
                    free(cells);
                    if (err == SUMMA_SQL_OK) {
                        err = SUMMA_SQL_ERR_NOMEM;
                    }
                    break;
                }
            } else {
                size_t ridx = summa_sql__find_row_idx(tbl, rowid);
                if (ridx == SIZE_MAX) {
                    for (uint32_t c = 0u; c < ncols; ++c) {
                        summa_sql_value_free(&cells[c]);
                    }
                    free(cells);
                    err = SUMMA_SQL_ERR_CORRUPT;
                    break;
                }
                for (size_t ix_i = 0u; ix_i < db->state.index_count; ++ix_i) {
                    SummaSqlIndex* ix = &db->state.indexes[ix_i];
                    if (summa_sql__strcasecmp(ix->table_name, tbl->name) == 0) {
                        summa_sql__bt_delete(ix->tree, &tbl->rows[ridx].cells[ix->col_idx], rowid);
                    }
                }
                for (size_t c = 0u; c < tbl->col_count; ++c) {
                    summa_sql_value_free(&tbl->rows[ridx].cells[c]);
                }
                free(tbl->rows[ridx].cells);
                tbl->rows[ridx].cells = cells;
                err                   = summa_sql__validate_and_index_insert(db, tbl, rowid, cells, false);
            }
        } else if (kind == SUMMA_SQL__WAL_OP_DELETE) {
            if (plen - pos < 4u) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            uint32_t tl = summa_sql__r32(payload + pos);
            pos += 4u;
            if (plen - pos < tl + 8u) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            char* tname = summa_sql__strndup((const char*)(payload + pos), tl);
            pos += tl;
            uint64_t rowid = summa_sql__r64(payload + pos);
            pos += 8u;
            SummaSqlTable* tbl = tname ? summa_sql__find_table(&db->state, tname) : nullptr;
            free(tname);
            if (!tbl) {
                err = SUMMA_SQL_ERR_CORRUPT;
                break;
            }
            size_t ridx = summa_sql__find_row_idx(tbl, rowid);
            if (ridx != SIZE_MAX) {
                for (size_t ix_i = 0u; ix_i < db->state.index_count; ++ix_i) {
                    SummaSqlIndex* ix = &db->state.indexes[ix_i];
                    if (summa_sql__strcasecmp(ix->table_name, tbl->name) == 0) {
                        summa_sql__bt_delete(ix->tree, &tbl->rows[ridx].cells[ix->col_idx], rowid);
                    }
                }
                for (size_t c = 0u; c < tbl->col_count; ++c) {
                    summa_sql_value_free(&tbl->rows[ridx].cells[c]);
                }
                free(tbl->rows[ridx].cells);
                if (ridx + 1u < tbl->row_count) {
                    memmove(
                        &tbl->rows[ridx], &tbl->rows[ridx + 1u], (tbl->row_count - ridx - 1u) * sizeof(SummaSqlRow));
                }
                tbl->row_count--;
            }
        } else {
            err = SUMMA_SQL_ERR_CORRUPT;
            break;
        }
    }

    db->in_replay = false;
    return err;
}

SummaSqlError summa_sql_open(const char* path, const SummaSqlOptions* opts, SummaSqlDb** out_db) {
    if (!out_db) {
        return SUMMA_SQL_ERR_INVALID_ARG;
    }
    *out_db        = nullptr;
    SummaSqlDb* db = (SummaSqlDb*)calloc(1u, sizeof(SummaSqlDb));
    if (!db) {
        return SUMMA_SQL_ERR_NOMEM;
    }
    db->opts = opts ? *opts : summa_sql_options_default();
    if (!path || strcmp(path, ":memory:") == 0) {
        db->stats.in_memory = true;
        *out_db             = db;
        return SUMMA_SQL_OK;
    }

    db->path = summa_sql__strdup(path);
    if (!db->path) {
        free(db);
        return SUMMA_SQL_ERR_NOMEM;
    }

    FILE* fp = fopen(path, "r+b");
    if (!fp) {
        if (!db->opts.create_if_missing) {
            free(db->path);
            free(db);
            return SUMMA_SQL_ERR_IO;
        }
        fp = fopen(path, "w+b");
        if (!fp) {
            free(db->path);
            free(db);
            return SUMMA_SQL_ERR_IO;
        }
    }
    db->wal_fp = fp;

    if (fseek(fp, 0, SEEK_END) != 0) {
        summa_sql_close(db);
        return SUMMA_SQL_ERR_IO;
    }
    long fsz_l = ftell(fp);
    if (fsz_l < 0) {
        summa_sql_close(db);
        return SUMMA_SQL_ERR_IO;
    }
    size_t fsz = (size_t)fsz_l;
    if (fsz == 0u) {
        if (fwrite(SUMMA_SQL__WAL_MAGIC, 1u, SUMMA_SQL__WAL_MAGIC_LEN, fp) != SUMMA_SQL__WAL_MAGIC_LEN ||
            fflush(fp) != 0) {
            summa_sql_close(db);
            return SUMMA_SQL_ERR_IO;
        }
        db->stats.wal_bytes = SUMMA_SQL__WAL_MAGIC_LEN;
        *out_db             = db;
        return SUMMA_SQL_OK;
    }

    if (fseek(fp, 0, SEEK_SET) != 0) {
        summa_sql_close(db);
        return SUMMA_SQL_ERR_IO;
    }
    uint8_t magic[SUMMA_SQL__WAL_MAGIC_LEN];
    if (fsz < SUMMA_SQL__WAL_MAGIC_LEN || fread(magic, 1u, SUMMA_SQL__WAL_MAGIC_LEN, fp) != SUMMA_SQL__WAL_MAGIC_LEN ||
        memcmp(magic, SUMMA_SQL__WAL_MAGIC, SUMMA_SQL__WAL_MAGIC_LEN) != 0) {
        summa_sql_close(db);
        return SUMMA_SQL_ERR_CORRUPT;
    }

    size_t valid_end = SUMMA_SQL__WAL_MAGIC_LEN;
    bool   torn      = false;
    while (valid_end < fsz) {
        if (fsz - valid_end < 8u) {
            torn = true;
            break;
        }
        uint8_t fh[8];
        if (fread(fh, 1u, 8u, fp) != 8u) {
            torn = true;
            break;
        }
        uint32_t plen       = summa_sql__r32(fh);
        uint32_t stored_crc = summa_sql__r32(fh + 4u);
        if (plen < 4u || (size_t)plen > fsz - valid_end - 8u) {
            torn = true;
            break;
        }
        uint8_t* payload = (uint8_t*)malloc(plen);
        if (!payload) {
            summa_sql_close(db);
            return SUMMA_SQL_ERR_NOMEM;
        }
        if (fread(payload, 1u, plen, fp) != plen) {
            free(payload);
            torn = true;
            break;
        }
        if (summa_sql__crc32(payload, plen) != stored_crc) {
            free(payload);
            torn = true;
            break;
        }
        SummaSqlError rerr = summa_sql__replay_frame(db, payload, plen);
        free(payload);
        if (rerr != SUMMA_SQL_OK) {
            summa_sql_close(db);
            return rerr;
        }
        valid_end += 8u + (size_t)plen;
        db->stats.total_commits++;
    }

    if (torn) {
        if (!db->opts.truncate_corrupt_tail) {
            summa_sql_close(db);
            return SUMMA_SQL_ERR_CORRUPT;
        }
#ifndef _WIN32
        if (ftruncate(fileno(fp), (off_t)valid_end) != 0) {
            summa_sql_close(db);
            return SUMMA_SQL_ERR_IO;
        }
#endif
        db->stats.recovered_torn_bytes = (uint64_t)(fsz - valid_end);
    }
    if (fseek(fp, (long)valid_end, SEEK_SET) != 0) {
        summa_sql_close(db);
        return SUMMA_SQL_ERR_IO;
    }
    db->stats.wal_bytes = (uint64_t)valid_end;
    *out_db             = db;
    return SUMMA_SQL_OK;
}

void summa_sql_close(SummaSqlDb* db) {
    if (!db) {
        return;
    }
    if (db->wal_fp) {
        fclose(db->wal_fp);
    }
    if (db->tx_snap) {
        summa_sql__state_free(db->tx_snap);
        free(db->tx_snap);
    }
    free(db->tx_ops.data);
    summa_sql__state_free(&db->state);
    free(db->path);
    free(db);
}

SummaSqlError summa_sql_compact(SummaSqlDb* db) {
    if (!db) {
        return SUMMA_SQL_ERR_INVALID_ARG;
    }
    if (db->in_tx) {
        summa_sql__set_err(db, "cannot compact during active transaction");
        return SUMMA_SQL_ERR_TX;
    }
    if (db->stats.in_memory || !db->path) {
        return SUMMA_SQL_OK;
    }

    size_t plen     = strlen(db->path);
    char*  tmp_path = (char*)malloc(plen + 5u);
    if (!tmp_path) {
        return SUMMA_SQL_ERR_NOMEM;
    }
    memcpy(tmp_path, db->path, plen);
    memcpy(tmp_path + plen, ".tmp", 5u);

    FILE* tfp = fopen(tmp_path, "w+b");
    if (!tfp) {
        free(tmp_path);
        return SUMMA_SQL_ERR_IO;
    }
    if (fwrite(SUMMA_SQL__WAL_MAGIC, 1u, SUMMA_SQL__WAL_MAGIC_LEN, tfp) != SUMMA_SQL__WAL_MAGIC_LEN) {
        fclose(tfp);
        remove(tmp_path);
        free(tmp_path);
        return SUMMA_SQL_ERR_IO;
    }

    SummaSqlBuf ops = {0};
    uint32_t    cnt = 0u;
    for (size_t ti = 0u; ti < db->state.table_count; ++ti) {
        const SummaSqlTable* t = &db->state.tables[ti];
        if (!summa_sql__wal_record_ddl(&ops, &cnt, t->create_sql)) {
            free(ops.data);
            fclose(tfp);
            remove(tmp_path);
            free(tmp_path);
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    for (size_t ii = 0u; ii < db->state.index_count; ++ii) {
        const SummaSqlIndex* ix = &db->state.indexes[ii];
        if (!ix->is_auto && ix->create_sql && !summa_sql__wal_record_ddl(&ops, &cnt, ix->create_sql)) {
            free(ops.data);
            fclose(tfp);
            remove(tmp_path);
            free(tmp_path);
            return SUMMA_SQL_ERR_NOMEM;
        }
    }
    for (size_t ti = 0u; ti < db->state.table_count; ++ti) {
        const SummaSqlTable* t = &db->state.tables[ti];
        for (size_t r = 0u; r < t->row_count; ++r) {
            if (!summa_sql__wal_record_row(
                    &ops, &cnt, SUMMA_SQL__WAL_OP_INSERT, t->name, t->rows[r].rowid, t->rows[r].cells, t->col_count)) {
                free(ops.data);
                fclose(tfp);
                remove(tmp_path);
                free(tmp_path);
                return SUMMA_SQL_ERR_NOMEM;
            }
        }
    }

    uint64_t      new_bytes = SUMMA_SQL__WAL_MAGIC_LEN;
    SummaSqlError err       = summa_sql__wal_flush_frame(db, tfp, &ops, cnt, &new_bytes);
    free(ops.data);
    if (err != SUMMA_SQL_OK) {
        fclose(tfp);
        remove(tmp_path);
        free(tmp_path);
        return err;
    }
#ifndef _WIN32
    (void)fsync(fileno(tfp));
#endif
    fclose(tfp);
    if (db->wal_fp) {
        fclose(db->wal_fp);
        db->wal_fp = nullptr;
    }
    if (rename(tmp_path, db->path) != 0) {
        remove(tmp_path);
        free(tmp_path);
        db->wal_fp = fopen(db->path, "r+b");
        if (db->wal_fp) {
            (void)fseek(db->wal_fp, 0, SEEK_END);
        }
        return SUMMA_SQL_ERR_IO;
    }
    free(tmp_path);
    db->wal_fp = fopen(db->path, "r+b");
    if (!db->wal_fp || fseek(db->wal_fp, 0, SEEK_END) != 0) {
        return SUMMA_SQL_ERR_IO;
    }
    db->stats.wal_bytes = new_bytes;
    return SUMMA_SQL_OK;
}

SummaSqlStats summa_sql_stats(const SummaSqlDb* db) {
    SummaSqlStats st = {0};
    if (!db) {
        return st;
    }
    st                = db->stats;
    st.table_count    = db->state.table_count;
    st.index_count    = db->state.index_count;
    st.in_transaction = db->in_tx;
    return st;
}

const char* summa_sql_last_error(const SummaSqlDb* db) {
    return db ? db->last_err : "null database";
}

SummaSqlError summa_sql_exec(SummaSqlDb* db, const char* sql, SummaSqlResult* out_res) {
    return summa_sql_exec_params(db, sql, nullptr, 0u, out_res);
}

SummaSqlError summa_sql_exec_params(
    SummaSqlDb* db, const char* sql, const SummaSqlValue* params, size_t param_count, SummaSqlResult* out_res) {
    if (!db || !sql || (!params && param_count > 0u)) {
        return SUMMA_SQL_ERR_INVALID_ARG;
    }
    summa_sql__set_err(db, "");
    if (out_res) {
        memset(out_res, 0, sizeof(*out_res));
    }
    return summa_sql__exec_sql_internal(db, sql, params, param_count, out_res);
}

#endif /* SUMMA_SQL_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SQL_IMPLEMENTATION */
