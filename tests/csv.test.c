#define SUMMA_CSV_IMPLEMENTATION

#include <summa/csv/csv.h>
#include <summa/csv/csv.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char* ScopedCstr;
static void   free_scoped_cstr(ScopedCstr p) {
    free(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), free_scoped_cstr)

typedef SummaCsvDoc* ScopedCsvDocPtr;
static SummaCsvDoc*  alloc_csv_doc_ptr(void) {
    SummaCsvDoc* d = calloc(1u, sizeof(*d));
    if (d)
        summa_csv_doc_init(d);
    return d;
}
static void free_csv_doc_ptr(ScopedCsvDocPtr d) {
    if (d) {
        summa_csv_doc_free(d);
        free(d);
    }
}
#define SCOPED_CSV_DOC(var) SUMMA_TEST_SCOPED_VALUE(ScopedCsvDocPtr, var, alloc_csv_doc_ptr(), free_csv_doc_ptr)

typedef SummaCsvStream* ScopedCsvStream;
static void             free_scoped_csv_stream(ScopedCsvStream s) {
    summa_csv_stream_destroy(s);
}
#define SCOPED_CSV_STREAM(var, opts, cb, ctx) \
    SUMMA_TEST_SCOPED_VALUE(ScopedCsvStream, var, summa_csv_stream_create((opts), (cb), (ctx)), free_scoped_csv_stream)

typedef SummaCsvWriter* ScopedCsvWriter;
static void             free_scoped_csv_writer(ScopedCsvWriter w) {
    summa_csv_writer_destroy(w);
}
#define SCOPED_CSV_WRITER(var, opts) \
    SUMMA_TEST_SCOPED_VALUE(ScopedCsvWriter, var, summa_csv_writer_create(opts), free_scoped_csv_writer)

typedef struct {
    SummaCsvDoc* doc;
    size_t       abort_after;
    bool         oom;
} StreamCollectCtx;

static bool collect_stream_row([[maybe_unused]] size_t row_index, const SummaCsvRow* row, void* ctx_ptr) {
    StreamCollectCtx* c = (StreamCollectCtx*)ctx_ptr;
    if (c->abort_after > 0u && c->doc->row_count >= c->abort_after)
        return false;

    if (c->doc->row_count == c->doc->row_cap) {
        size_t       ncap = c->doc->row_cap ? c->doc->row_cap * 2u : 16u;
        SummaCsvRow* nr   = realloc(c->doc->rows, ncap * sizeof(*nr));
        if (!nr) {
            c->oom = true;
            return false;
        }
        c->doc->rows    = nr;
        c->doc->row_cap = ncap;
    }

    SummaCsvRow copy = {0};
    if (row->count > 0u) {
        copy.fields = calloc(row->count, sizeof(SummaCsvField));
        if (!copy.fields) {
            c->oom = true;
            return false;
        }
        for (size_t i = 0u; i < row->count; ++i) {
            copy.fields[i].data = calloc(row->fields[i].len + 1u, 1u);
            if (!copy.fields[i].data) {
                for (size_t j = 0u; j < copy.count; ++j)
                    free(copy.fields[j].data);
                free(copy.fields);
                c->oom = true;
                return false;
            }
            if (row->fields[i].len > 0u)
                memcpy(copy.fields[i].data, row->fields[i].data, row->fields[i].len);
            copy.fields[i].len    = row->fields[i].len;
            copy.fields[i].quoted = row->fields[i].quoted;
            copy.count++;
        }
    }
    c->doc->rows[c->doc->row_count++] = copy;
    return true;
}

void test_csv_rfc4180_and_errors(void) {
    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_csv_status_str(SUMMA_CSV_OK));
    SUMMA_TEST_ASSERT_EQ_STR("unclosed_quote", summa_csv_status_str(SUMMA_CSV_ERR_UNCLOSED_QUOTE));
    SUMMA_TEST_ASSERT_EQ_STR("bare_quote", summa_csv_status_str(SUMMA_CSV_ERR_BARE_QUOTE));
    SUMMA_TEST_ASSERT_EQ_STR("column_mismatch", summa_csv_status_str(SUMMA_CSV_ERR_COLUMN_MISMATCH));

    SCOPED_CSV_DOC(doc) {
        SummaCsvError err = {0};

        /* Standard RFC 4180: quotes, commas, "", multiline LF & CRLF, trailing comma, trailing newline */
        const char* input = "\xEF\xBB\xBF"
                            "a,\"b,c\",\"d\"\"e\"\r\n"
                            "\"multi\nline\r\ntext\",tail,\r"
                            "x,y,z\n";
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(input, nullptr, doc, &err));
        SUMMA_TEST_ASSERT_EQ(3u, doc->row_count);
        SUMMA_TEST_ASSERT_EQ(3u, doc->rows[0].count);
        SUMMA_TEST_ASSERT(!doc->rows[0].fields[0].quoted);
        SUMMA_TEST_ASSERT_EQ_STR("a", summa_csv_doc_cell(doc, 0u, 0u));
        SUMMA_TEST_ASSERT(doc->rows[0].fields[1].quoted);
        SUMMA_TEST_ASSERT_EQ_STR("b,c", summa_csv_doc_cell(doc, 0u, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("d\"e", summa_csv_doc_cell(doc, 0u, 2u));

        SUMMA_TEST_ASSERT_EQ(3u, doc->rows[1].count);
        SUMMA_TEST_ASSERT_EQ_STR("multi\nline\r\ntext", summa_csv_doc_cell(doc, 1u, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("tail", summa_csv_doc_cell(doc, 1u, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("", summa_csv_doc_cell(doc, 1u, 2u));

        SUMMA_TEST_ASSERT_EQ(3u, doc->rows[2].count);
        SUMMA_TEST_ASSERT_EQ_STR("z", summa_csv_doc_cell(doc, 2u, 2u));

        /* Trailing newline alone on non-empty input with skip_empty_lines=false emits empty line record */
        SummaCsvOptions opts       = summa_csv_options_default();
        const char*     with_blank = "1,2\n\n3,4\n";
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(with_blank, &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(3u, doc->row_count);
        SUMMA_TEST_ASSERT_EQ(1u, doc->rows[1].count);
        SUMMA_TEST_ASSERT_EQ_STR("", summa_csv_doc_cell(doc, 1u, 0u));

        opts.skip_empty_lines = true;
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(with_blank, &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(2u, doc->row_count);

        /* Comments, trim_unquoted_spaces, quoted space preservation */
        opts                      = summa_csv_options_default();
        opts.comment              = '#';
        opts.skip_empty_lines     = true;
        opts.trim_unquoted_spaces = true;
        const char* commented     = "# leading comment\n"
                                    "\n"
                                    "  alpha  , \"  kept  \" , beta \n"
                                    "# trailing comment";
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(commented, &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(1u, doc->row_count);
        SUMMA_TEST_ASSERT_EQ_STR("alpha", summa_csv_doc_cell(doc, 0u, 0u));
        SUMMA_TEST_ASSERT_EQ_STR("  kept  ", summa_csv_doc_cell(doc, 0u, 1u));
        SUMMA_TEST_ASSERT_EQ_STR("beta", summa_csv_doc_cell(doc, 0u, 2u));

        /* TSV */
        SummaCsvOptions tsv = summa_csv_options_tsv();
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr("c1\tc2\n10\t20", &tsv, doc, &err));
        SUMMA_TEST_ASSERT_EQ(2u, doc->row_count);
        SUMMA_TEST_ASSERT_EQ_STR("20", summa_csv_doc_cell(doc, 1u, 1u));

        /* Error diagnostics: unclosed quote, bare quote, trailing garbage after quote, column mismatch, limits */
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_UNCLOSED_QUOTE,
                             summa_csv_parse_cstr("a,\"unclosed\nline2", nullptr, doc, &err));
        SUMMA_TEST_ASSERT_EQ(1u, err.line);
        SUMMA_TEST_ASSERT_EQ(3u, err.column);

        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_BARE_QUOTE, summa_csv_parse_cstr("ok,bad\"quote", nullptr, doc, &err));
        SUMMA_TEST_ASSERT_EQ(1u, err.line);
        SUMMA_TEST_ASSERT_EQ(7u, err.column);

        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_BARE_QUOTE, summa_csv_parse_cstr("\"ok\"garbage,b", nullptr, doc, &err));
        SUMMA_TEST_ASSERT_EQ(1u, err.line);
        SUMMA_TEST_ASSERT_EQ(5u, err.column);

        /* relaxed_quotes permits embedded bare quotes */
        opts                = summa_csv_options_default();
        opts.relaxed_quotes = true;
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr("he said \"hi\",ok", &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ_STR("he said \"hi\"", summa_csv_doc_cell(doc, 0u, 0u));

        /* strict_columns error with exact row index */
        opts                = summa_csv_options_default();
        opts.strict_columns = true;
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_COLUMN_MISMATCH, summa_csv_parse_cstr("a,b\n1,2\n3", &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(2u, err.row);

        /* Field & column limits */
        opts                    = summa_csv_options_default();
        opts.max_fields_per_row = 2u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_LIMIT, summa_csv_parse_cstr("1,2,3", &opts, doc, &err));

        opts                 = summa_csv_options_default();
        opts.max_field_bytes = 4u;
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_LIMIT, summa_csv_parse_cstr("12345", &opts, doc, &err));

        /* Invalid arguments */
        SummaCsvOptions bad_opts = summa_csv_options_default();
        bad_opts.delimiter       = '"';
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_INVALID_ARG, summa_csv_parse_cstr("a,b", &bad_opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_ERR_INVALID_ARG, summa_csv_parse(nullptr, 2u, nullptr, doc, &err));
    }
}

void test_csv_streaming_chunk_invariance(void) {
    const char* complex_csv = "\xEF\xBB\xBF"
                              "id,name,notes\r\n"
                              "1,\"Ada \"\"The First\"\"\",\"Line1\nLine2\r\nLine3\"\r"
                              "2,Bob,plain\n"
                              "3,Cara,";
    size_t      complex_len = strlen(complex_csv);

    SCOPED_CSV_DOC(expected) {
        SummaCsvError err = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse(complex_csv, complex_len, nullptr, expected, &err));

        /* Test 1-byte and 3-byte chunks against full-buffer DOM parse */
        size_t chunk_sizes[2] = {1u, 3u};
        for (size_t k = 0u; k < 2u; ++k) {
            size_t step = chunk_sizes[k];
            SCOPED_CSV_DOC(got) {
                StreamCollectCtx ctx = {.doc = got, .abort_after = 0u, .oom = false};
                SCOPED_CSV_STREAM(st, nullptr, collect_stream_row, &ctx) {
                    SUMMA_TEST_ASSERT(st != nullptr);
                    for (size_t off = 0u; off < complex_len; off += step) {
                        size_t n = (off + step <= complex_len) ? step : (complex_len - off);
                        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_stream_feed(st, complex_csv + off, n, &err));
                    }
                    SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_stream_finish(st, &err));
                    SUMMA_TEST_ASSERT(!ctx.oom);
                }

                SUMMA_TEST_ASSERT_EQ(expected->row_count, got->row_count);
                for (size_t r = 0u; r < expected->row_count; ++r) {
                    SUMMA_TEST_ASSERT_EQ(expected->rows[r].count, got->rows[r].count);
                    for (size_t c = 0u; c < expected->rows[r].count; ++c) {
                        SUMMA_TEST_ASSERT_EQ_STR(expected->rows[r].fields[c].data, got->rows[r].fields[c].data);
                        SUMMA_TEST_ASSERT_EQ(expected->rows[r].fields[c].quoted, got->rows[r].fields[c].quoted);
                    }
                }
            }
        }

        /* Partial BOM prefix replay across chunk + early EOF */
        SCOPED_CSV_DOC(bom_partial) {
            StreamCollectCtx ctx = {.doc = bom_partial, .abort_after = 0u, .oom = false};
            SCOPED_CSV_STREAM(st, nullptr, collect_stream_row, &ctx) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_stream_feed(st, "\xEF\xBB", 2u, &err));
                SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_stream_finish(st, &err));
            }
            SUMMA_TEST_ASSERT_EQ(1u, bom_partial->row_count);
            SUMMA_TEST_ASSERT_EQ(2u, bom_partial->rows[0].fields[0].len);
            SUMMA_TEST_ASSERT_EQ((unsigned char)0xEFu, (unsigned char)bom_partial->rows[0].fields[0].data[0]);
            SUMMA_TEST_ASSERT_EQ((unsigned char)0xBBu, (unsigned char)bom_partial->rows[0].fields[0].data[1]);
        }

        /* Callback early abort returns SUMMA_CSV_ERR_ABORTED */
        SCOPED_CSV_DOC(aborted_doc) {
            StreamCollectCtx ctx = {.doc = aborted_doc, .abort_after = 2u, .oom = false};
            SUMMA_TEST_ASSERT_EQ(
                SUMMA_CSV_ERR_ABORTED,
                summa_csv_parse_stream(complex_csv, complex_len, nullptr, collect_stream_row, &ctx, &err));
            SUMMA_TEST_ASSERT_EQ(2u, aborted_doc->row_count);
        }
    }
}

void test_csv_dom_headers_and_lookup(void) {
    SummaCsvOptions opts = summa_csv_options_default();
    opts.has_header      = true;

    SCOPED_CSV_DOC(doc) {
        const char*   txt = "name,role,city\n"
                            "Alice,engineer,Seattle\n"
                            "Bob,designer\n";
        SummaCsvError err = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(txt, &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(3u, doc->header_count);
        SUMMA_TEST_ASSERT_EQ(2u, doc->row_count);

        SUMMA_TEST_ASSERT_EQ((ptrdiff_t)0, summa_csv_doc_header_index(doc, "name"));
        SUMMA_TEST_ASSERT_EQ((ptrdiff_t)2, summa_csv_doc_header_index(doc, "city"));
        SUMMA_TEST_ASSERT_EQ((ptrdiff_t)-1, summa_csv_doc_header_index(doc, "missing"));

        SUMMA_TEST_ASSERT_EQ_STR("engineer", summa_csv_doc_get(doc, 0u, "role"));
        SUMMA_TEST_ASSERT_EQ_STR("Seattle", summa_csv_doc_cell(doc, 0u, 2u));
        SUMMA_TEST_ASSERT(summa_csv_doc_field_by_name(doc, 0u, "name") != nullptr);

        /* Ragged row missing trailing "city" column returns nullptr cleanly */
        SUMMA_TEST_ASSERT_EQ_STR("Bob", summa_csv_doc_get(doc, 1u, "name"));
        SUMMA_TEST_ASSERT(summa_csv_doc_get(doc, 1u, "city") == nullptr);
        SUMMA_TEST_ASSERT(summa_csv_doc_get(doc, 1u, "missing") == nullptr);
        SUMMA_TEST_ASSERT(summa_csv_doc_field(doc, 9u, 0u) == nullptr);

        /* Re-parse into existing doc cleanly frees previous headers & rows */
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr("k,v\nx,1", &opts, doc, &err));
        SUMMA_TEST_ASSERT_EQ(2u, doc->header_count);
        SUMMA_TEST_ASSERT_EQ(1u, doc->row_count);
        SUMMA_TEST_ASSERT_EQ_STR("1", summa_csv_doc_get(doc, 0u, "v"));
    }
}

void test_csv_writer_and_roundtrip(void) {
    SummaCsvWriteOptions wopts = summa_csv_write_options_default();
    wopts.sanitize_formula     = true;
    wopts.crlf                 = true;

    SCOPED_CSV_WRITER(w, &wopts) {
        SUMMA_TEST_ASSERT(w != nullptr);
        const char* r0[] = {"user", "formula", "notes"};
        const char* r1[] = {"=SUM(A1)", "+1-2", "a,\"b\"\nc"};
        const char* r2[] = {"-cmd", "@evil", "\ttab"};
        SUMMA_TEST_ASSERT(summa_csv_writer_row(w, r0, 3u));
        SUMMA_TEST_ASSERT(summa_csv_writer_row(w, r1, 3u));
        SUMMA_TEST_ASSERT(summa_csv_writer_row(w, r2, 3u));

        size_t      cur_len = 0u;
        const char* cur     = summa_csv_writer_data(w, &cur_len);
        SUMMA_TEST_ASSERT(cur != nullptr && cur_len > 0u);
        SUMMA_TEST_ASSERT(strstr(cur, "'=SUM(A1),'+1-2,\"a,\"\"b\"\"\nc\"\r\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(cur, "'-cmd,'@evil,'\ttab\r\n") != nullptr);

        size_t taken_len = 0u;
        SCOPED_STR(taken, summa_csv_writer_take(w, &taken_len)) {
            SUMMA_TEST_ASSERT_EQ(cur_len, taken_len);
            SUMMA_TEST_ASSERT(strstr(taken, "user,formula,notes\r\n") != nullptr);
        }

        /* Writer remains reusable after take() */
        const char* r3[] = {"next", "row"};
        SUMMA_TEST_ASSERT(summa_csv_writer_row(w, r3, 2u));
        SUMMA_TEST_ASSERT_EQ_STR("next,row\r\n", summa_csv_writer_data(w, nullptr));
    }

    /* always_quote + doc format round-trip */
    SummaCsvOptions popts = summa_csv_options_default();
    popts.has_header      = true;
    SCOPED_CSV_DOC(doc1)
    SCOPED_CSV_DOC(doc2) {
        const char* src = "col1,col2,col3\n\"alpha\",\"a,b\",\"say \"\"hi\"\"\"\n";
        SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(src, &popts, doc1, nullptr));

        SummaCsvWriteOptions aq = summa_csv_write_options_default();
        aq.always_quote         = true;
        SCOPED_STR(out, summa_csv_format_doc(doc1, &aq, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_STR("\"col1\",\"col2\",\"col3\"\n\"alpha\",\"a,b\",\"say \"\"hi\"\"\"\n", out);
            SUMMA_TEST_ASSERT_EQ(SUMMA_CSV_OK, summa_csv_parse_cstr(out, &popts, doc2, nullptr));
            SUMMA_TEST_ASSERT_EQ_STR(summa_csv_doc_get(doc1, 0u, "col2"), summa_csv_doc_get(doc2, 0u, "col2"));
            SUMMA_TEST_ASSERT_EQ_STR(summa_csv_doc_get(doc1, 0u, "col3"), summa_csv_doc_get(doc2, 0u, "col3"));
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("csv", argc, argv);
    SUMMA_TEST_RUN(test_csv_rfc4180_and_errors);
    SUMMA_TEST_RUN(test_csv_streaming_chunk_invariance);
    SUMMA_TEST_RUN(test_csv_dom_headers_and_lookup);
    SUMMA_TEST_RUN(test_csv_writer_and_roundtrip);
    return summa_test_end();
}
