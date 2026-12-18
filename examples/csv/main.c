#define SUMMA_CSV_IMPLEMENTATION
#include <summa/csv/csv.h>

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    const char* input = "id,name,note\r\n"
                        "101,\"Ada Lovelace\",\"Countess, mathematician\"\r\n"
                        "102,Bob,\"=HYPERLINK(\"\"bad\"\")\"\r\n";

    SummaCsvOptions popts = summa_csv_options_default();
    popts.has_header      = true;
    popts.strict_columns  = true;

    SummaCsvDoc   doc = {0};
    SummaCsvError err = {0};
    if (summa_csv_parse_cstr(input, &popts, &doc, &err) != SUMMA_CSV_OK) {
        fprintf(
            stderr, "parse error (%s) at line %zu col %zu\n", summa_csv_status_str(err.status), err.line, err.column);
        return 1;
    }

    for (size_t r = 0u; r < doc.row_count; ++r) {
        printf("Row %zu: id=%s name=%s\n", r, summa_csv_doc_get(&doc, r, "id"), summa_csv_doc_get(&doc, r, "name"));
    }

    SummaCsvWriteOptions wopts = summa_csv_write_options_default();
    wopts.sanitize_formula     = true;
    char* safe_csv             = summa_csv_format_doc(&doc, &wopts, nullptr);
    printf("--- Formula-Safe Output ---\n%s", safe_csv ? safe_csv : "");

    free(safe_csv);
    summa_csv_doc_free(&doc);
    return 0;
}
