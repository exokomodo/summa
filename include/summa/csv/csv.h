#ifndef SUMMA_CSV_H
#define SUMMA_CSV_H

/*
 * summa/csv/csv.h — Zero-dependency pure ISO C23 RFC 4180 CSV/TSV streaming &
 *                   DOM parser, header-indexed lookup, and formula-safe writer.
 *
 * Pure ISO C23 standard library only.
 * Define SUMMA_CSV_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_CSV_DEFAULT_MAX_FIELDS 65536u
#define SUMMA_CSV_DEFAULT_MAX_FIELD_BYTES (16u * 1024u * 1024u)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaCsvStatus {
    SUMMA_CSV_OK = 0,
    SUMMA_CSV_ERR_INVALID_ARG,
    SUMMA_CSV_ERR_UNCLOSED_QUOTE,
    SUMMA_CSV_ERR_BARE_QUOTE,
    SUMMA_CSV_ERR_COLUMN_MISMATCH,
    SUMMA_CSV_ERR_LIMIT,
    SUMMA_CSV_ERR_ABORTED,
    SUMMA_CSV_ERR_MEM,
} SummaCsvStatus;

typedef struct SummaCsvError {
    SummaCsvStatus status;
    size_t         line;   /* 1-based line number */
    size_t         column; /* 1-based byte column */
    size_t         row;    /* 0-based logical record index */
} SummaCsvError;

typedef struct SummaCsvOptions {
    char   delimiter;            /* default ',' (or '\t' for TSV) */
    char   quote;                /* default '"' */
    char   comment;              /* optional line comment prefix (default '\0' = disabled) */
    bool   has_header;           /* DOM: treat first emitted row as column headers */
    bool   strict_columns;       /* require every emitted row to match row 0 column count */
    bool   trim_unquoted_spaces; /* trim leading/trailing spaces on unquoted fields */
    bool   skip_empty_lines;     /* ignore empty lines in ROW_START */
    bool   strip_utf8_bom;       /* strip leading EF BB BF UTF-8 BOM (default true) */
    bool   relaxed_quotes;       /* permit bare quotes in unquoted fields */
    size_t max_fields_per_row;   /* 0 => SUMMA_CSV_DEFAULT_MAX_FIELDS */
    size_t max_field_bytes;      /* 0 => SUMMA_CSV_DEFAULT_MAX_FIELD_BYTES */
} SummaCsvOptions;

typedef struct SummaCsvWriteOptions {
    char delimiter;        /* default ',' */
    char quote;            /* default '"' */
    bool crlf;             /* false => '\n' (default), true => "\r\n" */
    bool always_quote;     /* quote every field unconditionally */
    bool sanitize_formula; /* prefix leading = + - @ \t \r with single quote ' */
} SummaCsvWriteOptions;

typedef struct SummaCsvField {
    char*  data;
    size_t len;
    bool   quoted;
} SummaCsvField;

typedef struct SummaCsvRow {
    SummaCsvField* fields;
    size_t         count;
} SummaCsvRow;

typedef struct SummaCsvDoc {
    char**       headers;
    size_t       header_count;
    SummaCsvRow* rows;
    size_t       row_count;
    size_t       row_cap;
} SummaCsvDoc;

typedef bool (*SummaCsvRowCb)(size_t row_index, const SummaCsvRow* row, void* ctx);

typedef struct SummaCsvStream SummaCsvStream;
typedef struct SummaCsvWriter SummaCsvWriter;

/* ── Defaults & Diagnostics API ───────────────────────────────────────────── */

const char*          summa_csv_status_str(SummaCsvStatus st);
SummaCsvOptions      summa_csv_options_default(void);
SummaCsvOptions      summa_csv_options_tsv(void);
SummaCsvWriteOptions summa_csv_write_options_default(void);

/* ── Streaming Parser API ─────────────────────────────────────────────────── */

SummaCsvStream* summa_csv_stream_create(const SummaCsvOptions* opts, SummaCsvRowCb cb, void* ctx);
SummaCsvStatus  summa_csv_stream_feed(SummaCsvStream* s, const char* chunk, size_t len, SummaCsvError* out_err);
SummaCsvStatus  summa_csv_stream_finish(SummaCsvStream* s, SummaCsvError* out_err);
void            summa_csv_stream_destroy(SummaCsvStream* s);

SummaCsvStatus summa_csv_parse_stream(
    const char* data, size_t len, const SummaCsvOptions* opts, SummaCsvRowCb cb, void* ctx, SummaCsvError* out_err);

/* ── DOM Parser & Lookup API ──────────────────────────────────────────────── */

void summa_csv_doc_init(SummaCsvDoc* doc);
void summa_csv_doc_free(SummaCsvDoc* doc);

SummaCsvStatus summa_csv_parse(
    const char* data, size_t len, const SummaCsvOptions* opts, SummaCsvDoc* out_doc, SummaCsvError* out_err);
SummaCsvStatus
summa_csv_parse_cstr(const char* cstr, const SummaCsvOptions* opts, SummaCsvDoc* out_doc, SummaCsvError* out_err);

ptrdiff_t            summa_csv_doc_header_index(const SummaCsvDoc* doc, const char* name);
const SummaCsvField* summa_csv_doc_field(const SummaCsvDoc* doc, size_t row, size_t col);
const SummaCsvField* summa_csv_doc_field_by_name(const SummaCsvDoc* doc, size_t row, const char* header_name);
const char*          summa_csv_doc_cell(const SummaCsvDoc* doc, size_t row, size_t col);
const char*          summa_csv_doc_get(const SummaCsvDoc* doc, size_t row, const char* header_name);

/* ── Writer & Formatter API ───────────────────────────────────────────────── */

SummaCsvWriter* summa_csv_writer_create(const SummaCsvWriteOptions* opts);
void            summa_csv_writer_destroy(SummaCsvWriter* w);

bool summa_csv_writer_row(SummaCsvWriter* w, const char* const* fields, size_t count);
bool summa_csv_writer_row_n(SummaCsvWriter* w, const char* const* fields, const size_t* lens, size_t count);
bool summa_csv_writer_csv_row(SummaCsvWriter* w, const SummaCsvRow* row);

const char* summa_csv_writer_data(const SummaCsvWriter* w, size_t* out_len);
char*       summa_csv_writer_take(SummaCsvWriter* w, size_t* out_len);
char*       summa_csv_format_doc(const SummaCsvDoc* doc, const SummaCsvWriteOptions* opts, size_t* out_len);

#endif /* SUMMA_CSV_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CSV_IMPLEMENTATION
#ifndef SUMMA_CSV_IMPLEMENTATION_ONCE
#define SUMMA_CSV_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static char* summa_csv__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static bool summa_csv__validate_opts(const SummaCsvOptions* o) {
    if (!o)
        return false;
    if (o->delimiter == '\0' || o->delimiter == '\r' || o->delimiter == '\n')
        return false;
    if (o->quote == '\0' || o->quote == '\r' || o->quote == '\n' || o->quote == o->delimiter)
        return false;
    if (o->comment != '\0' &&
        (o->comment == '\r' || o->comment == '\n' || o->comment == o->delimiter || o->comment == o->quote))
        return false;
    return true;
}

static bool summa_csv__validate_write_opts(const SummaCsvWriteOptions* o) {
    if (!o)
        return false;
    if (o->delimiter == '\0' || o->delimiter == '\r' || o->delimiter == '\n')
        return false;
    if (o->quote == '\0' || o->quote == '\r' || o->quote == '\n' || o->quote == o->delimiter)
        return false;
    return true;
}

static void summa_csv__row_free(SummaCsvRow* row) {
    if (!row)
        return;
    for (size_t i = 0u; i < row->count; ++i)
        free(row->fields[i].data);
    free(row->fields);
    row->fields = nullptr;
    row->count  = 0u;
}

static void summa_csv__set_err(SummaCsvError* out_err, SummaCsvStatus st, size_t line, size_t col, size_t row) {
    if (out_err) {
        *out_err = (SummaCsvError){
            .status = st,
            .line   = line,
            .column = col,
            .row    = row,
        };
    }
}

/* ── Defaults & Diagnostics ───────────────────────────────────────────────── */

const char* summa_csv_status_str(SummaCsvStatus st) {
    switch (st) {
    case SUMMA_CSV_OK:
        return "ok";
    case SUMMA_CSV_ERR_INVALID_ARG:
        return "invalid_argument";
    case SUMMA_CSV_ERR_UNCLOSED_QUOTE:
        return "unclosed_quote";
    case SUMMA_CSV_ERR_BARE_QUOTE:
        return "bare_quote";
    case SUMMA_CSV_ERR_COLUMN_MISMATCH:
        return "column_mismatch";
    case SUMMA_CSV_ERR_LIMIT:
        return "limit_exceeded";
    case SUMMA_CSV_ERR_ABORTED:
        return "aborted_by_callback";
    case SUMMA_CSV_ERR_MEM:
        return "out_of_memory";
    default:
        return "unknown";
    }
}

SummaCsvOptions summa_csv_options_default(void) {
    return (SummaCsvOptions){
        .delimiter            = ',',
        .quote                = '"',
        .comment              = '\0',
        .has_header           = false,
        .strict_columns       = false,
        .trim_unquoted_spaces = false,
        .skip_empty_lines     = false,
        .strip_utf8_bom       = true,
        .relaxed_quotes       = false,
        .max_fields_per_row   = SUMMA_CSV_DEFAULT_MAX_FIELDS,
        .max_field_bytes      = SUMMA_CSV_DEFAULT_MAX_FIELD_BYTES,
    };
}

SummaCsvOptions summa_csv_options_tsv(void) {
    SummaCsvOptions o = summa_csv_options_default();
    o.delimiter       = '\t';
    return o;
}

SummaCsvWriteOptions summa_csv_write_options_default(void) {
    return (SummaCsvWriteOptions){
        .delimiter        = ',',
        .quote            = '"',
        .crlf             = false,
        .always_quote     = false,
        .sanitize_formula = false,
    };
}

/* ── Streaming Parser Implementation ──────────────────────────────────────── */

typedef enum SummaCsvState {
    CSV_ST_ROW_START = 0,
    CSV_ST_FIELD_START,
    CSV_ST_UNQUOTED,
    CSV_ST_QUOTED,
    CSV_ST_QUOTE_IN_QUOTE,
    CSV_ST_AFTER_QUOTE,
    CSV_ST_COMMENT,
} SummaCsvState;

struct SummaCsvStream {
    SummaCsvOptions opts;
    SummaCsvRowCb   cb;
    void*           ctx;

    SummaCsvState state;
    bool          bom_done;
    uint8_t       bom_buf[3];
    size_t        bom_len;

    bool pending_cr;
    bool quoted_cr;

    size_t line;
    size_t col;
    size_t row_index;
    size_t err_line;
    size_t err_col;

    bool   has_expected_cols;
    size_t expected_cols;

    char*  cur_buf;
    size_t cur_len;
    size_t cur_cap;
    bool   cur_quoted;

    SummaCsvField* fields;
    size_t         field_count;
    size_t         field_cap;

    bool           finished;
    bool           saw_leading_ws;
    SummaCsvStatus err_status;
};

static bool summa_csv_st__is_trimmable(char c, char delim) {
    return c == ' ' || (c == '\t' && delim != '\t');
}

static bool summa_csv_st__append_char(SummaCsvStream* s, char ch) {
    if (s->cur_len >= s->opts.max_field_bytes) {
        s->err_status = SUMMA_CSV_ERR_LIMIT;
        s->err_line   = s->line;
        s->err_col    = s->col;
        return false;
    }
    if (s->cur_len + 1u >= s->cur_cap) {
        size_t ncap = s->cur_cap ? s->cur_cap * 2u : 64u;
        char*  nb   = realloc(s->cur_buf, ncap);
        if (!nb) {
            s->err_status = SUMMA_CSV_ERR_MEM;
            s->err_line   = s->line;
            s->err_col    = s->col;
            return false;
        }
        s->cur_buf = nb;
        s->cur_cap = ncap;
    }
    s->cur_buf[s->cur_len++] = ch;
    return true;
}

static bool summa_csv_st__push_field(SummaCsvStream* s) {
    if (s->field_count >= s->opts.max_fields_per_row) {
        s->err_status = SUMMA_CSV_ERR_LIMIT;
        s->err_line   = s->line;
        s->err_col    = s->col;
        return false;
    }
    if (s->field_count == s->field_cap) {
        size_t         ncap = s->field_cap ? s->field_cap * 2u : 16u;
        SummaCsvField* nf   = realloc(s->fields, ncap * sizeof(*nf));
        if (!nf) {
            s->err_status = SUMMA_CSV_ERR_MEM;
            s->err_line   = s->line;
            s->err_col    = s->col;
            return false;
        }
        s->fields    = nf;
        s->field_cap = ncap;
    }

    const char* ptr = s->cur_buf ? s->cur_buf : "";
    size_t      len = s->cur_len;
    if (!s->cur_quoted && s->opts.trim_unquoted_spaces) {
        while (len > 0u && summa_csv_st__is_trimmable(ptr[0], s->opts.delimiter)) {
            ptr++;
            len--;
        }
        while (len > 0u && summa_csv_st__is_trimmable(ptr[len - 1u], s->opts.delimiter))
            len--;
    }

    char* copy = summa_csv__strdup_n(ptr, len);
    if (!copy) {
        s->err_status = SUMMA_CSV_ERR_MEM;
        s->err_line   = s->line;
        s->err_col    = s->col;
        return false;
    }

    s->fields[s->field_count++] = (SummaCsvField){
        .data   = copy,
        .len    = len,
        .quoted = s->cur_quoted,
    };
    s->cur_len    = 0u;
    s->cur_quoted = false;
    return true;
}

static bool summa_csv_st__emit_row(SummaCsvStream* s) {
    if (s->opts.strict_columns) {
        if (!s->has_expected_cols) {
            s->expected_cols     = s->field_count;
            s->has_expected_cols = true;
        } else if (s->field_count != s->expected_cols) {
            s->err_status = SUMMA_CSV_ERR_COLUMN_MISMATCH;
            s->err_line   = s->line;
            s->err_col    = s->col;
            return false;
        }
    }

    SummaCsvRow row  = {.fields = s->fields, .count = s->field_count};
    bool        cont = true;
    if (s->cb)
        cont = s->cb(s->row_index, &row, s->ctx);

    for (size_t i = 0u; i < s->field_count; ++i) {
        free(s->fields[i].data);
        s->fields[i].data = nullptr;
    }
    s->field_count = 0u;
    s->row_index++;

    if (!cont) {
        s->err_status = SUMMA_CSV_ERR_ABORTED;
        s->err_line   = s->line;
        s->err_col    = s->col;
        return false;
    }
    return true;
}

static bool summa_csv_st__step_byte(SummaCsvStream* s, char ch) {
    if (s->pending_cr) {
        s->pending_cr = false;
        if (ch == '\n')
            return true;
    }

    const char delim = s->opts.delimiter;
    const char quote = s->opts.quote;

    switch (s->state) {
    case CSV_ST_ROW_START:
        if (ch == quote) {
            s->saw_leading_ws = false;
            s->state          = CSV_ST_QUOTED;
            s->cur_quoted     = true;
            s->cur_len        = 0u;
            s->quoted_cr      = false;
            s->err_line       = s->line;
            s->err_col        = s->col;
            s->col++;
            return true;
        }
        if (s->opts.comment != '\0' && ch == s->opts.comment) {
            s->saw_leading_ws = false;
            s->state          = CSV_ST_COMMENT;
            s->col++;
            return true;
        }
        if (ch == delim) {
            s->saw_leading_ws = false;
            if (!summa_csv_st__push_field(s))
                return false;
            s->state = CSV_ST_FIELD_START;
            s->col++;
            return true;
        }
        if (ch == '\r' || ch == '\n') {
            s->saw_leading_ws = false;
            if (!s->opts.skip_empty_lines) {
                if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s))
                    return false;
            }
            if (ch == '\r')
                s->pending_cr = true;
            s->line++;
            s->col = 1u;
            return true;
        }
        if (s->opts.trim_unquoted_spaces && summa_csv_st__is_trimmable(ch, delim)) {
            s->saw_leading_ws = true;
            s->col++;
            return true;
        }
        s->saw_leading_ws = false;
        s->cur_quoted     = false;
        s->cur_len        = 0u;
        if (!summa_csv_st__append_char(s, ch))
            return false;
        s->state = CSV_ST_UNQUOTED;
        s->col++;
        return true;

    case CSV_ST_FIELD_START:
        if (ch == quote) {
            s->state      = CSV_ST_QUOTED;
            s->cur_quoted = true;
            s->cur_len    = 0u;
            s->quoted_cr  = false;
            s->err_line   = s->line;
            s->err_col    = s->col;
            s->col++;
            return true;
        }
        if (ch == delim) {
            if (!summa_csv_st__push_field(s))
                return false;
            s->col++;
            return true;
        }
        if (ch == '\r' || ch == '\n') {
            if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s))
                return false;
            if (ch == '\r')
                s->pending_cr = true;
            s->line++;
            s->col   = 1u;
            s->state = CSV_ST_ROW_START;
            return true;
        }
        if (s->opts.trim_unquoted_spaces && summa_csv_st__is_trimmable(ch, delim)) {
            s->col++;
            return true;
        }
        s->cur_quoted = false;
        s->cur_len    = 0u;
        if (!summa_csv_st__append_char(s, ch))
            return false;
        s->state = CSV_ST_UNQUOTED;
        s->col++;
        return true;

    case CSV_ST_UNQUOTED:
        if (ch == delim) {
            if (!summa_csv_st__push_field(s))
                return false;
            s->state = CSV_ST_FIELD_START;
            s->col++;
            return true;
        }
        if (ch == '\r' || ch == '\n') {
            if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s))
                return false;
            if (ch == '\r')
                s->pending_cr = true;
            s->line++;
            s->col   = 1u;
            s->state = CSV_ST_ROW_START;
            return true;
        }
        if (ch == quote && !s->opts.relaxed_quotes) {
            s->err_status = SUMMA_CSV_ERR_BARE_QUOTE;
            s->err_line   = s->line;
            s->err_col    = s->col;
            return false;
        }
        if (!summa_csv_st__append_char(s, ch))
            return false;
        s->col++;
        return true;

    case CSV_ST_QUOTED:
        if (ch == quote) {
            s->quoted_cr = false;
            s->state     = CSV_ST_QUOTE_IN_QUOTE;
            s->col++;
            return true;
        }
        if (!summa_csv_st__append_char(s, ch))
            return false;
        if (ch == '\r') {
            s->quoted_cr = true;
            s->line++;
            s->col = 1u;
        } else if (ch == '\n') {
            if (!s->quoted_cr) {
                s->line++;
                s->col = 1u;
            }
            s->quoted_cr = false;
        } else {
            s->quoted_cr = false;
            s->col++;
        }
        return true;

    case CSV_ST_QUOTE_IN_QUOTE:
        if (ch == quote) {
            if (!summa_csv_st__append_char(s, quote))
                return false;
            s->state = CSV_ST_QUOTED;
            s->col++;
            return true;
        }
        if (ch == delim) {
            if (!summa_csv_st__push_field(s))
                return false;
            s->state = CSV_ST_FIELD_START;
            s->col++;
            return true;
        }
        if (ch == '\r' || ch == '\n') {
            if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s))
                return false;
            if (ch == '\r')
                s->pending_cr = true;
            s->line++;
            s->col   = 1u;
            s->state = CSV_ST_ROW_START;
            return true;
        }
        if (s->opts.trim_unquoted_spaces && summa_csv_st__is_trimmable(ch, delim)) {
            s->state = CSV_ST_AFTER_QUOTE;
            s->col++;
            return true;
        }
        if (s->opts.relaxed_quotes) {
            if (!summa_csv_st__append_char(s, quote) || !summa_csv_st__append_char(s, ch))
                return false;
            s->state = CSV_ST_QUOTED;
            s->col++;
            return true;
        }
        s->err_status = SUMMA_CSV_ERR_BARE_QUOTE;
        s->err_line   = s->line;
        s->err_col    = s->col;
        return false;

    case CSV_ST_AFTER_QUOTE:
        if (ch == delim) {
            if (!summa_csv_st__push_field(s))
                return false;
            s->state = CSV_ST_FIELD_START;
            s->col++;
            return true;
        }
        if (ch == '\r' || ch == '\n') {
            if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s))
                return false;
            if (ch == '\r')
                s->pending_cr = true;
            s->line++;
            s->col   = 1u;
            s->state = CSV_ST_ROW_START;
            return true;
        }
        if (summa_csv_st__is_trimmable(ch, delim)) {
            s->col++;
            return true;
        }
        s->err_status = SUMMA_CSV_ERR_BARE_QUOTE;
        s->err_line   = s->line;
        s->err_col    = s->col;
        return false;

    case CSV_ST_COMMENT:
        if (ch == '\r') {
            s->pending_cr = true;
            s->line++;
            s->col   = 1u;
            s->state = CSV_ST_ROW_START;
        } else if (ch == '\n') {
            s->line++;
            s->col   = 1u;
            s->state = CSV_ST_ROW_START;
        } else {
            s->col++;
        }
        return true;
    }

    return false;
}

SummaCsvStream* summa_csv_stream_create(const SummaCsvOptions* opts, SummaCsvRowCb cb, void* ctx) {
    SummaCsvOptions cfg = opts ? *opts : summa_csv_options_default();
    if (!summa_csv__validate_opts(&cfg))
        return nullptr;
    if (cfg.max_fields_per_row == 0u)
        cfg.max_fields_per_row = SUMMA_CSV_DEFAULT_MAX_FIELDS;
    if (cfg.max_field_bytes == 0u)
        cfg.max_field_bytes = SUMMA_CSV_DEFAULT_MAX_FIELD_BYTES;

    SummaCsvStream* s = calloc(1u, sizeof(*s));
    if (!s)
        return nullptr;
    s->opts     = cfg;
    s->cb       = cb;
    s->ctx      = ctx;
    s->line     = 1u;
    s->col      = 1u;
    s->bom_done = !cfg.strip_utf8_bom;
    return s;
}

SummaCsvStatus summa_csv_stream_feed(SummaCsvStream* s, const char* chunk, size_t len, SummaCsvError* out_err) {
    if (!s || (!chunk && len > 0u)) {
        summa_csv__set_err(out_err, SUMMA_CSV_ERR_INVALID_ARG, 0u, 0u, 0u);
        return SUMMA_CSV_ERR_INVALID_ARG;
    }
    if (s->err_status != SUMMA_CSV_OK) {
        summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
        return s->err_status;
    }
    if (s->finished) {
        summa_csv__set_err(out_err, SUMMA_CSV_ERR_INVALID_ARG, s->line, s->col, s->row_index);
        return SUMMA_CSV_ERR_INVALID_ARG;
    }

    size_t i = 0u;
    if (!s->bom_done) {
        static const uint8_t UTF8_BOM[3] = {0xEFu, 0xBBu, 0xBFu};
        while (i < len && !s->bom_done) {
            uint8_t b = (uint8_t)chunk[i++];
            if (b == UTF8_BOM[s->bom_len]) {
                s->bom_buf[s->bom_len++] = b;
                if (s->bom_len == 3u) {
                    s->bom_len  = 0u;
                    s->bom_done = true;
                }
            } else {
                s->bom_done = true;
                for (size_t j = 0u; j < s->bom_len; ++j) {
                    if (!summa_csv_st__step_byte(s, (char)s->bom_buf[j])) {
                        summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
                        return s->err_status;
                    }
                }
                s->bom_len = 0u;
                if (!summa_csv_st__step_byte(s, (char)b)) {
                    summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
                    return s->err_status;
                }
            }
        }
    }

    for (; i < len; ++i) {
        if (!summa_csv_st__step_byte(s, chunk[i])) {
            summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
            return s->err_status;
        }
    }

    summa_csv__set_err(out_err, SUMMA_CSV_OK, s->line, s->col, s->row_index);
    return SUMMA_CSV_OK;
}

SummaCsvStatus summa_csv_stream_finish(SummaCsvStream* s, SummaCsvError* out_err) {
    if (!s) {
        summa_csv__set_err(out_err, SUMMA_CSV_ERR_INVALID_ARG, 0u, 0u, 0u);
        return SUMMA_CSV_ERR_INVALID_ARG;
    }
    if (s->err_status != SUMMA_CSV_OK) {
        summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
        return s->err_status;
    }
    if (s->finished) {
        summa_csv__set_err(out_err, SUMMA_CSV_OK, s->line, s->col, s->row_index);
        return SUMMA_CSV_OK;
    }
    s->finished = true;

    if (!s->bom_done) {
        s->bom_done = true;
        for (size_t j = 0u; j < s->bom_len; ++j) {
            if (!summa_csv_st__step_byte(s, (char)s->bom_buf[j])) {
                summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
                return s->err_status;
            }
        }
        s->bom_len = 0u;
    }

    switch (s->state) {
    case CSV_ST_ROW_START:
        if (s->saw_leading_ws && !s->opts.skip_empty_lines) {
            if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s)) {
                summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
                return s->err_status;
            }
        }
        break;
    case CSV_ST_COMMENT:
        break;

    case CSV_ST_QUOTED:
        s->err_status = SUMMA_CSV_ERR_UNCLOSED_QUOTE;
        summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
        return s->err_status;

    case CSV_ST_FIELD_START:
    case CSV_ST_UNQUOTED:
    case CSV_ST_QUOTE_IN_QUOTE:
    case CSV_ST_AFTER_QUOTE:
        if (!summa_csv_st__push_field(s) || !summa_csv_st__emit_row(s)) {
            summa_csv__set_err(out_err, s->err_status, s->err_line, s->err_col, s->row_index);
            return s->err_status;
        }
        break;
    }

    summa_csv__set_err(out_err, SUMMA_CSV_OK, s->line, s->col, s->row_index);
    return SUMMA_CSV_OK;
}

void summa_csv_stream_destroy(SummaCsvStream* s) {
    if (!s)
        return;
    for (size_t i = 0u; i < s->field_count; ++i)
        free(s->fields[i].data);
    free(s->fields);
    free(s->cur_buf);
    free(s);
}

SummaCsvStatus summa_csv_parse_stream(
    const char* data, size_t len, const SummaCsvOptions* opts, SummaCsvRowCb cb, void* ctx, SummaCsvError* out_err) {
    if (!data && len > 0u) {
        summa_csv__set_err(out_err, SUMMA_CSV_ERR_INVALID_ARG, 0u, 0u, 0u);
        return SUMMA_CSV_ERR_INVALID_ARG;
    }
    SummaCsvStream* st = summa_csv_stream_create(opts, cb, ctx);
    if (!st) {
        SummaCsvOptions chk = opts ? *opts : summa_csv_options_default();
        SummaCsvStatus  ret = summa_csv__validate_opts(&chk) ? SUMMA_CSV_ERR_MEM : SUMMA_CSV_ERR_INVALID_ARG;
        summa_csv__set_err(out_err, ret, 0u, 0u, 0u);
        return ret;
    }
    SummaCsvStatus rc = summa_csv_stream_feed(st, data ? data : "", len, out_err);
    if (rc == SUMMA_CSV_OK)
        rc = summa_csv_stream_finish(st, out_err);
    summa_csv_stream_destroy(st);
    return rc;
}

/* ── DOM Parser & Lookup ──────────────────────────────────────────────────── */

typedef struct SummaCsvDomCtx {
    SummaCsvDoc* doc;
    bool         has_header;
    bool         header_captured;
    bool         oom;
} SummaCsvDomCtx;

static bool summa_csv__dom_on_row([[maybe_unused]] size_t row_index, const SummaCsvRow* row, void* ctx_ptr) {
    SummaCsvDomCtx* dc = (SummaCsvDomCtx*)ctx_ptr;
    if (dc->has_header && !dc->header_captured) {
        dc->header_captured = true;
        if (row->count > 0u) {
            dc->doc->headers = calloc(row->count, sizeof(char*));
            if (!dc->doc->headers) {
                dc->oom = true;
                return false;
            }
            for (size_t i = 0u; i < row->count; ++i) {
                dc->doc->headers[i] = summa_csv__strdup_n(row->fields[i].data, row->fields[i].len);
                if (!dc->doc->headers[i]) {
                    dc->oom = true;
                    return false;
                }
                dc->doc->header_count++;
            }
        }
        return true;
    }

    if (dc->doc->row_count == dc->doc->row_cap) {
        size_t       ncap = dc->doc->row_cap ? dc->doc->row_cap * 2u : 16u;
        SummaCsvRow* nr   = realloc(dc->doc->rows, ncap * sizeof(*nr));
        if (!nr) {
            dc->oom = true;
            return false;
        }
        dc->doc->rows    = nr;
        dc->doc->row_cap = ncap;
    }

    SummaCsvRow copy = {0};
    if (row->count > 0u) {
        copy.fields = calloc(row->count, sizeof(SummaCsvField));
        if (!copy.fields) {
            dc->oom = true;
            return false;
        }
        for (size_t i = 0u; i < row->count; ++i) {
            copy.fields[i].data = summa_csv__strdup_n(row->fields[i].data, row->fields[i].len);
            if (!copy.fields[i].data) {
                summa_csv__row_free(&copy);
                dc->oom = true;
                return false;
            }
            copy.fields[i].len    = row->fields[i].len;
            copy.fields[i].quoted = row->fields[i].quoted;
            copy.count++;
        }
    }

    dc->doc->rows[dc->doc->row_count++] = copy;
    return true;
}

void summa_csv_doc_init(SummaCsvDoc* doc) {
    if (!doc)
        return;
    memset(doc, 0, sizeof(*doc));
}

void summa_csv_doc_free(SummaCsvDoc* doc) {
    if (!doc)
        return;
    for (size_t i = 0u; i < doc->header_count; ++i)
        free(doc->headers[i]);
    free(doc->headers);
    for (size_t i = 0u; i < doc->row_count; ++i)
        summa_csv__row_free(&doc->rows[i]);
    free(doc->rows);
    memset(doc, 0, sizeof(*doc));
}

SummaCsvStatus summa_csv_parse(
    const char* data, size_t len, const SummaCsvOptions* opts, SummaCsvDoc* out_doc, SummaCsvError* out_err) {
    if (!out_doc || (!data && len > 0u)) {
        summa_csv__set_err(out_err, SUMMA_CSV_ERR_INVALID_ARG, 0u, 0u, 0u);
        return SUMMA_CSV_ERR_INVALID_ARG;
    }

    SummaCsvOptions cfg = opts ? *opts : summa_csv_options_default();
    SummaCsvDoc     tmp = {0};
    SummaCsvDomCtx  dc  = {.doc = &tmp, .has_header = cfg.has_header};
    SummaCsvStatus  st  = summa_csv_parse_stream(data, len, &cfg, summa_csv__dom_on_row, &dc, out_err);
    if (dc.oom) {
        st = SUMMA_CSV_ERR_MEM;
        if (out_err)
            out_err->status = SUMMA_CSV_ERR_MEM;
    }
    if (st != SUMMA_CSV_OK) {
        summa_csv_doc_free(&tmp);
        return st;
    }

    summa_csv_doc_free(out_doc);
    *out_doc = tmp;
    return SUMMA_CSV_OK;
}

SummaCsvStatus
summa_csv_parse_cstr(const char* cstr, const SummaCsvOptions* opts, SummaCsvDoc* out_doc, SummaCsvError* out_err) {
    if (!cstr || !out_doc) {
        summa_csv__set_err(out_err, SUMMA_CSV_ERR_INVALID_ARG, 0u, 0u, 0u);
        return SUMMA_CSV_ERR_INVALID_ARG;
    }
    return summa_csv_parse(cstr, strlen(cstr), opts, out_doc, out_err);
}

ptrdiff_t summa_csv_doc_header_index(const SummaCsvDoc* doc, const char* name) {
    if (!doc || !name)
        return -1;
    for (size_t i = 0u; i < doc->header_count; ++i) {
        if (doc->headers[i] && strcmp(doc->headers[i], name) == 0)
            return (ptrdiff_t)i;
    }
    return -1;
}

const SummaCsvField* summa_csv_doc_field(const SummaCsvDoc* doc, size_t row, size_t col) {
    if (!doc || row >= doc->row_count)
        return nullptr;
    const SummaCsvRow* r = &doc->rows[row];
    if (col >= r->count)
        return nullptr;
    return &r->fields[col];
}

const SummaCsvField* summa_csv_doc_field_by_name(const SummaCsvDoc* doc, size_t row, const char* header_name) {
    ptrdiff_t idx = summa_csv_doc_header_index(doc, header_name);
    if (idx < 0)
        return nullptr;
    return summa_csv_doc_field(doc, row, (size_t)idx);
}

const char* summa_csv_doc_cell(const SummaCsvDoc* doc, size_t row, size_t col) {
    const SummaCsvField* f = summa_csv_doc_field(doc, row, col);
    return f ? f->data : nullptr;
}

const char* summa_csv_doc_get(const SummaCsvDoc* doc, size_t row, const char* header_name) {
    const SummaCsvField* f = summa_csv_doc_field_by_name(doc, row, header_name);
    return f ? f->data : nullptr;
}

/* ── Writer & Formatter Implementation ────────────────────────────────────── */

struct SummaCsvWriter {
    SummaCsvWriteOptions opts;
    char*                buf;
    size_t               len;
    size_t               cap;
};

static bool summa_csv_wr__reserve(SummaCsvWriter* w, size_t extra) {
    size_t need = w->len + extra + 1u;
    if (need <= w->cap)
        return true;
    size_t ncap = w->cap ? w->cap : 128u;
    while (ncap < need)
        ncap *= 2u;
    char* nb = realloc(w->buf, ncap);
    if (!nb)
        return false;
    w->buf = nb;
    w->cap = ncap;
    return true;
}

static bool summa_csv_wr__putc(SummaCsvWriter* w, char c) {
    if (!summa_csv_wr__reserve(w, 1u))
        return false;
    w->buf[w->len++] = c;
    w->buf[w->len]   = '\0';
    return true;
}

static bool summa_csv_wr__is_formula_prefix(char c) {
    return c == '=' || c == '+' || c == '-' || c == '@' || c == '\t' || c == '\r';
}

static bool summa_csv_wr__write_field(SummaCsvWriter* w, const char* data, size_t len) {
    if (!data && len > 0u)
        return false;

    const char delim        = w->opts.delimiter;
    const char quote        = w->opts.quote;
    bool       add_tick     = w->opts.sanitize_formula && len > 0u && summa_csv_wr__is_formula_prefix(data[0]);
    bool       needs_quotes = w->opts.always_quote;

    if (!needs_quotes) {
        for (size_t i = 0u; i < len; ++i) {
            char c = data[i];
            if (c == delim || c == quote || c == '\r' || c == '\n') {
                needs_quotes = true;
                break;
            }
        }
    }

    if (!needs_quotes) {
        size_t extra = len + (add_tick ? 1u : 0u);
        if (!summa_csv_wr__reserve(w, extra))
            return false;
        if (add_tick)
            w->buf[w->len++] = '\'';
        if (len > 0u)
            memcpy(w->buf + w->len, data, len);
        w->len += len;
        w->buf[w->len] = '\0';
        return true;
    }

    if (!summa_csv_wr__putc(w, quote))
        return false;
    if (add_tick && !summa_csv_wr__putc(w, '\''))
        return false;
    for (size_t i = 0u; i < len; ++i) {
        char c = data[i];
        if (c == quote && !summa_csv_wr__putc(w, quote))
            return false;
        if (!summa_csv_wr__putc(w, c))
            return false;
    }
    return summa_csv_wr__putc(w, quote);
}

SummaCsvWriter* summa_csv_writer_create(const SummaCsvWriteOptions* opts) {
    SummaCsvWriteOptions cfg = opts ? *opts : summa_csv_write_options_default();
    if (!summa_csv__validate_write_opts(&cfg))
        return nullptr;

    SummaCsvWriter* w = calloc(1u, sizeof(*w));
    if (!w)
        return nullptr;
    w->opts = cfg;
    if (!summa_csv_wr__reserve(w, 0u)) {
        free(w);
        return nullptr;
    }
    w->buf[0] = '\0';
    return w;
}

void summa_csv_writer_destroy(SummaCsvWriter* w) {
    if (!w)
        return;
    free(w->buf);
    free(w);
}

bool summa_csv_writer_row_n(SummaCsvWriter* w, const char* const* fields, const size_t* lens, size_t count) {
    if (!w || (count > 0u && !fields))
        return false;

    size_t saved_len = w->len;
    for (size_t i = 0u; i < count; ++i) {
        if (i > 0u && !summa_csv_wr__putc(w, w->opts.delimiter))
            goto fail;
        const char* f    = fields[i] ? fields[i] : "";
        size_t      flen = (lens && fields[i]) ? lens[i] : strlen(f);
        if (!summa_csv_wr__write_field(w, f, flen))
            goto fail;
    }
    if (w->opts.crlf && !summa_csv_wr__putc(w, '\r'))
        goto fail;
    if (!summa_csv_wr__putc(w, '\n'))
        goto fail;
    return true;

fail:
    w->len = saved_len;
    if (w->buf)
        w->buf[w->len] = '\0';
    return false;
}

bool summa_csv_writer_row(SummaCsvWriter* w, const char* const* fields, size_t count) {
    return summa_csv_writer_row_n(w, fields, nullptr, count);
}

bool summa_csv_writer_csv_row(SummaCsvWriter* w, const SummaCsvRow* row) {
    if (!w || !row)
        return false;
    size_t saved_len = w->len;
    for (size_t i = 0u; i < row->count; ++i) {
        if (i > 0u && !summa_csv_wr__putc(w, w->opts.delimiter))
            goto fail;
        if (!summa_csv_wr__write_field(w, row->fields[i].data ? row->fields[i].data : "", row->fields[i].len)) {
            goto fail;
        }
    }
    if (w->opts.crlf && !summa_csv_wr__putc(w, '\r'))
        goto fail;
    if (!summa_csv_wr__putc(w, '\n'))
        goto fail;
    return true;

fail:
    w->len = saved_len;
    if (w->buf)
        w->buf[w->len] = '\0';
    return false;
}

const char* summa_csv_writer_data(const SummaCsvWriter* w, size_t* out_len) {
    if (out_len)
        *out_len = w ? w->len : 0u;
    return w ? w->buf : nullptr;
}

char* summa_csv_writer_take(SummaCsvWriter* w, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!w)
        return nullptr;
    char*  taken = w->buf;
    size_t tlen  = w->len;
    w->buf       = nullptr;
    w->len       = 0u;
    w->cap       = 0u;
    if (out_len)
        *out_len = tlen;
    return taken;
}

char* summa_csv_format_doc(const SummaCsvDoc* doc, const SummaCsvWriteOptions* opts, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!doc)
        return nullptr;
    SummaCsvWriter* w = summa_csv_writer_create(opts);
    if (!w)
        return nullptr;
    if (doc->header_count > 0u) {
        if (!summa_csv_writer_row(w, (const char* const*)doc->headers, doc->header_count)) {
            summa_csv_writer_destroy(w);
            return nullptr;
        }
    }
    for (size_t r = 0u; r < doc->row_count; ++r) {
        if (!summa_csv_writer_csv_row(w, &doc->rows[r])) {
            summa_csv_writer_destroy(w);
            return nullptr;
        }
    }
    char* out = summa_csv_writer_take(w, out_len);
    summa_csv_writer_destroy(w);
    return out;
}

#endif /* SUMMA_CSV_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CSV_IMPLEMENTATION */
