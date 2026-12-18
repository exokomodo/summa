#ifndef SUMMA_CSV_SCHEME_H
#define SUMMA_CSV_SCHEME_H

/*
 * summa/csv/csv_scheme.h — (summa csv) R7RS Scheme bindings for summa/csv.
 *
 * Exposes:
 *   csv-parse, csv-parse-headers, csv-format, tsv-parse, tsv-format
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CSV_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_CSV_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <summa/csv/csv.h>
#include <summa/scheme/scheme.h>

/* Registers (summa csv) native procedures into `env`. */
bool summa_csv_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_CSV_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CSV_SCHEME_IMPLEMENTATION
#ifndef SUMMA_CSV_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_CSV_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SummaSchemeError summa_csv_scm__ret_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss)
        return summa_make_error("csv - out of memory allocating string");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static bool summa_csv_scm__eq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_csv_scm__str_or_sym(const SummaSchemeValue* v, const char** out_s) {
    if (!v || !out_s)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_s = v->value.string.value->value ? v->value.string.value->value : "";
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_s = v->value.symbol.value->value;
        return true;
    }
    return false;
}

static const SummaSchemeValue* summa_csv_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static bool summa_csv_scm__parse_char(const SummaSchemeValue* v, char* out_ch) {
    if (!v || !out_ch)
        return false;
    if (v->type == SummaSchemeCharacterType && v->value.character.value <= 127u) {
        *out_ch = (char)v->value.character.value;
        return true;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->length == 1u &&
        v->value.string.value->value) {
        *out_ch = v->value.string.value->value[0];
        return true;
    }
    return false;
}

static bool summa_csv_scm__apply_parse_opts(const SummaSchemeValue* opts_val, SummaCsvOptions* opts) {
    if (!opts_val || opts_val->type == SummaSchemeNullType)
        return true;
    if (!summa_scheme_is_proper_list(opts_val, nullptr))
        return false;

    SummaSchemeValue cur = *opts_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        const char*             k     = nullptr;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* v     = summa_csv_scm__entry_val(entry, &tmp);
        if (!entry || entry->type != SummaSchemePairType || !summa_csv_scm__str_or_sym(&entry->value.pair->car, &k) ||
            !v) {
            return false;
        }

        if (summa_csv_scm__eq_ci(k, "delimiter")) {
            char ch = '\0';
            if (!summa_csv_scm__parse_char(v, &ch))
                return false;
            opts->delimiter = ch;
        } else if (summa_csv_scm__eq_ci(k, "quote")) {
            char ch = '\0';
            if (!summa_csv_scm__parse_char(v, &ch))
                return false;
            opts->quote = ch;
        } else if (summa_csv_scm__eq_ci(k, "comment")) {
            if (v->type == SummaSchemeBooleanType && !summa_scheme_truthy(v)) {
                opts->comment = '\0';
            } else {
                char ch = '\0';
                if (!summa_csv_scm__parse_char(v, &ch))
                    return false;
                opts->comment = ch;
            }
        } else if (summa_csv_scm__eq_ci(k, "header?") || summa_csv_scm__eq_ci(k, "has-header?")) {
            opts->has_header = summa_scheme_truthy(v);
        } else if (summa_csv_scm__eq_ci(k, "strict?") || summa_csv_scm__eq_ci(k, "strict-columns?")) {
            opts->strict_columns = summa_scheme_truthy(v);
        } else if (summa_csv_scm__eq_ci(k, "trim?") || summa_csv_scm__eq_ci(k, "trim-unquoted-spaces?")) {
            opts->trim_unquoted_spaces = summa_scheme_truthy(v);
        } else if (summa_csv_scm__eq_ci(k, "skip-empty?") || summa_csv_scm__eq_ci(k, "skip-empty-lines?")) {
            opts->skip_empty_lines = summa_scheme_truthy(v);
        } else if (summa_csv_scm__eq_ci(k, "strip-bom?")) {
            opts->strip_utf8_bom = summa_scheme_truthy(v);
        } else if (summa_csv_scm__eq_ci(k, "relaxed-quotes?")) {
            opts->relaxed_quotes = summa_scheme_truthy(v);
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

static bool summa_csv_scm__doc_row_list(const SummaCsvRow* row, SummaSchemeValue* out_list) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t c = row->count; c-- > 0u;) {
        const char* data = row->fields[c].data ? row->fields[c].data : "";
        SummaString s    = summa_scheme_string_make_n(data, row->fields[c].len);
        if (!s) {
            summa_scheme_value_free(&list);
            return false;
        }
        SummaSchemeValue sv = {.type = SummaSchemeStringType, .value.string = {.value = s}};
        list                = summa_scheme_pair_make(sv, list);
    }
    *out_list = list;
    return true;
}

static bool summa_csv_scm__doc_row_alist(const SummaCsvDoc* doc, const SummaCsvRow* row, SummaSchemeValue* out_alist) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t c = doc->header_count; c-- > 0u;) {
        const char* hname = doc->headers[c] ? doc->headers[c] : "";
        const char* data  = (c < row->count && row->fields[c].data) ? row->fields[c].data : "";
        size_t      dlen  = (c < row->count) ? row->fields[c].len : 0u;
        SummaString hs    = summa_scheme_string_make_n(hname, strlen(hname));
        SummaString vs    = summa_scheme_string_make_n(data, dlen);
        if (!hs || !vs) {
            summa_scheme_value_free(&list);
            return false;
        }
        SummaSchemeValue kh   = {.type = SummaSchemeStringType, .value.string = {.value = hs}};
        SummaSchemeValue kv   = {.type = SummaSchemeStringType, .value.string = {.value = vs}};
        SummaSchemeValue pair = summa_scheme_pair_make(kh, kv);
        list                  = summa_scheme_pair_make(pair, list);
    }
    *out_alist = list;
    return true;
}

static SummaSchemeError summa_csv_scm__parse_common(
    const char* fn_name, SummaCsvOptions opts, bool return_header_cons, const SummaList args, SummaSchemeValue* out) {
    if (!args || args->length < 1u || args->length > 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("csv-parse - expects (str [opts])");
    }
    if (args->length == 2u && !summa_csv_scm__apply_parse_opts(&args->value[1], &opts))
        return summa_make_error("csv-parse - invalid options alist");
    if (return_header_cons)
        opts.has_header = true;

    const char* input = args->value[0].value.string.value->value ? args->value[0].value.string.value->value : "";
    size_t      ilen  = args->value[0].value.string.value->length;

    SummaCsvDoc    doc = {0};
    SummaCsvError  err = {0};
    SummaCsvStatus st  = summa_csv_parse(input, ilen, &opts, &doc, &err);
    if (st != SUMMA_CSV_OK) {
        char msg[256];
        snprintf(
            msg, sizeof(msg), "%s - %s at line %zu col %zu", fn_name, summa_csv_status_str(st), err.line, err.column);
        summa_csv_doc_free(&doc);
        return summa_make_error(msg);
    }

    SummaSchemeValue rows_val = summa_make_scheme_null();
    for (size_t r = doc.row_count; r-- > 0u;) {
        SummaSchemeValue row_val = summa_make_scheme_null();
        bool ok = (!return_header_cons && opts.has_header) ? summa_csv_scm__doc_row_alist(&doc, &doc.rows[r], &row_val)
                                                           : summa_csv_scm__doc_row_list(&doc.rows[r], &row_val);
        if (!ok) {
            summa_scheme_value_free(&rows_val);
            summa_csv_doc_free(&doc);
            return summa_make_error("csv-parse - out of memory");
        }
        rows_val = summa_scheme_pair_make(row_val, rows_val);
    }

    if (return_header_cons) {
        SummaSchemeValue hdrs_val = summa_make_scheme_null();
        for (size_t h = doc.header_count; h-- > 0u;) {
            const char* hs = doc.headers[h] ? doc.headers[h] : "";
            SummaString s  = summa_scheme_string_make_n(hs, strlen(hs));
            if (!s) {
                summa_scheme_value_free(&hdrs_val);
                summa_scheme_value_free(&rows_val);
                summa_csv_doc_free(&doc);
                return summa_make_error("csv-parse-headers - out of memory");
            }
            SummaSchemeValue hv = {.type = SummaSchemeStringType, .value.string = {.value = s}};
            hdrs_val            = summa_scheme_pair_make(hv, hdrs_val);
        }
        *out = summa_scheme_pair_make(hdrs_val, rows_val);
    } else {
        *out = rows_val;
    }

    summa_csv_doc_free(&doc);
    return summa_success();
}

static bool
summa_csv_scm__val_to_cstr(const SummaSchemeValue* v, const char** out_ptr, size_t* out_len, char** out_alloc) {
    *out_alloc = nullptr;
    if (!v)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_ptr = v->value.string.value->value ? v->value.string.value->value : "";
        *out_len = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeIntegerType || v->type == SummaSchemeFloatingType) {
        char* ns = summa_scheme_number_to_cstr(v, 10);
        if (!ns)
            return false;
        *out_alloc = ns;
        *out_ptr   = ns;
        *out_len   = strlen(ns);
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_ptr = v->value.symbol.value->value;
        *out_len = v->value.symbol.value->length;
        return true;
    }
    if (v->type == SummaSchemeBooleanType) {
        *out_ptr = summa_scheme_truthy(v) ? "true" : "false";
        *out_len = strlen(*out_ptr);
        return true;
    }
    if (v->type == SummaSchemeNullType) {
        *out_ptr = "";
        *out_len = 0u;
        return true;
    }
    return false;
}

static bool summa_csv_scm__write_list_row(SummaCsvWriter* w, const SummaSchemeValue* row_list) {
    if (!summa_scheme_is_proper_list(row_list, nullptr))
        return false;

    size_t       cap    = 16u;
    size_t       count  = 0u;
    const char** ptrs   = calloc(cap, sizeof(char*));
    size_t*      lens   = calloc(cap, sizeof(size_t));
    char**       allocs = calloc(cap, sizeof(char*));
    if (!ptrs || !lens || !allocs) {
        free((void*)ptrs);
        free(lens);
        free((void*)allocs);
        return false;
    }

    bool             ok  = true;
    SummaSchemeValue cur = *row_list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (count == cap) {
            size_t       ncap = cap * 2u;
            const char** np   = realloc((void*)ptrs, ncap * sizeof(char*));
            size_t*      nl   = realloc(lens, ncap * sizeof(size_t));
            char**       na   = realloc((void*)allocs, ncap * sizeof(char*));
            if (!np || !nl || !na) {
                free((void*)(np ? np : ptrs));
                free(nl ? nl : lens);
                for (size_t i = 0u; i < count; ++i)
                    free((na ? na : allocs)[i]);
                free((void*)(na ? na : allocs));
                return false;
            }
            ptrs   = np;
            lens   = nl;
            allocs = na;
            cap    = ncap;
        }
        const char* p = nullptr;
        size_t      l = 0u;
        char*       a = nullptr;
        if (!summa_csv_scm__val_to_cstr(&cur.value.pair->car, &p, &l, &a)) {
            ok = false;
            break;
        }
        ptrs[count]   = p;
        lens[count]   = l;
        allocs[count] = a;
        count++;
        cur = cur.value.pair->cdr;
    }

    if (ok)
        ok = summa_csv_writer_row_n(w, ptrs, lens, count);

    for (size_t i = 0u; i < count; ++i)
        free(allocs[i]);
    free((void*)ptrs);
    free(lens);
    free((void*)allocs);
    return ok;
}

static bool summa_csv_scm__write_alist_row(SummaCsvWriter*         w,
                                           const char* const*      headers,
                                           size_t                  header_count,
                                           const SummaSchemeValue* alist) {
    const char** ptrs   = calloc(header_count, sizeof(char*));
    size_t*      lens   = calloc(header_count, sizeof(size_t));
    char**       allocs = calloc(header_count, sizeof(char*));
    if (!ptrs || !lens || !allocs) {
        free((void*)ptrs);
        free(lens);
        free((void*)allocs);
        return false;
    }

    bool ok = true;
    for (size_t h = 0u; h < header_count; ++h) {
        ptrs[h] = "";
        lens[h] = 0u;

        SummaSchemeValue cur = *alist;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            const char*             ek    = nullptr;
            SummaSchemeValue        tmp   = {0};
            const SummaSchemeValue* ev    = summa_csv_scm__entry_val(entry, &tmp);
            if (entry && entry->type == SummaSchemePairType &&
                summa_csv_scm__str_or_sym(&entry->value.pair->car, &ek) && strcmp(ek, headers[h]) == 0 && ev) {
                const char* p = nullptr;
                size_t      l = 0u;
                char*       a = nullptr;
                if (!summa_csv_scm__val_to_cstr(ev, &p, &l, &a)) {
                    ok = false;
                } else {
                    ptrs[h]   = p;
                    lens[h]   = l;
                    allocs[h] = a;
                }
                break;
            }
            cur = cur.value.pair->cdr;
        }
        if (!ok)
            break;
    }

    if (ok)
        ok = summa_csv_writer_row_n(w, ptrs, lens, header_count);

    for (size_t h = 0u; h < header_count; ++h)
        free(allocs[h]);
    free((void*)ptrs);
    free(lens);
    free((void*)allocs);
    return ok;
}

static SummaSchemeError
summa_csv_scm__format_common(SummaCsvWriteOptions wopts, const SummaList args, SummaSchemeValue* out) {
    if (!args || args->length < 1u || args->length > 2u || !summa_scheme_is_proper_list(&args->value[0], nullptr)) {
        return summa_make_error("csv-format - expects (rows [opts])");
    }

    const SummaSchemeValue* hdr_list = nullptr;
    if (args->length == 2u) {
        if (!summa_scheme_is_proper_list(&args->value[1], nullptr))
            return summa_make_error("csv-format - opts must be an alist");
        SummaSchemeValue cur = args->value[1];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            const char*             k     = nullptr;
            SummaSchemeValue        tmp   = {0};
            const SummaSchemeValue* v     = summa_csv_scm__entry_val(entry, &tmp);
            if (!entry || entry->type != SummaSchemePairType ||
                !summa_csv_scm__str_or_sym(&entry->value.pair->car, &k) || !v) {
                return summa_make_error("csv-format - invalid option entry");
            }
            if (summa_csv_scm__eq_ci(k, "delimiter")) {
                if (!summa_csv_scm__parse_char(v, &wopts.delimiter))
                    return summa_make_error("csv-format - invalid delimiter");
            } else if (summa_csv_scm__eq_ci(k, "quote")) {
                if (!summa_csv_scm__parse_char(v, &wopts.quote))
                    return summa_make_error("csv-format - invalid quote");
            } else if (summa_csv_scm__eq_ci(k, "crlf?")) {
                wopts.crlf = summa_scheme_truthy(v);
            } else if (summa_csv_scm__eq_ci(k, "always-quote?")) {
                wopts.always_quote = summa_scheme_truthy(v);
            } else if (summa_csv_scm__eq_ci(k, "sanitize-formula?")) {
                wopts.sanitize_formula = summa_scheme_truthy(v);
            } else if (summa_csv_scm__eq_ci(k, "headers")) {
                hdr_list = &entry->value.pair->cdr;
                if (hdr_list->type == SummaSchemePairType && hdr_list->value.pair &&
                    hdr_list->value.pair->cdr.type == SummaSchemeNullType &&
                    (hdr_list->value.pair->car.type == SummaSchemePairType ||
                     hdr_list->value.pair->car.type == SummaSchemeNullType)) {
                    hdr_list = &hdr_list->value.pair->car;
                }
                if (!summa_scheme_is_proper_list(hdr_list, nullptr))
                    return summa_make_error("csv-format - headers must be a list of column names");
            }
            cur = cur.value.pair->cdr;
        }
    }

    SummaCsvWriter* w = summa_csv_writer_create(&wopts);
    if (!w)
        return summa_make_error("csv-format - invalid write options");

    const char** hdr_names    = nullptr;
    size_t       header_count = 0u;
    if (hdr_list && hdr_list->type == SummaSchemePairType) {
        size_t hcap = 16u;
        hdr_names   = calloc(hcap, sizeof(char*));
        if (!hdr_names) {
            summa_csv_writer_destroy(w);
            return summa_make_error("csv-format - out of memory");
        }
        SummaSchemeValue hc = *hdr_list;
        while (hc.type == SummaSchemePairType && hc.value.pair) {
            if (header_count == hcap) {
                size_t       nhcap = hcap * 2u;
                const char** nh    = realloc((void*)hdr_names, nhcap * sizeof(char*));
                if (!nh) {
                    free((void*)hdr_names);
                    summa_csv_writer_destroy(w);
                    return summa_make_error("csv-format - out of memory");
                }
                hdr_names = nh;
                hcap      = nhcap;
            }
            const char* hn = nullptr;
            if (!summa_csv_scm__str_or_sym(&hc.value.pair->car, &hn)) {
                free((void*)hdr_names);
                summa_csv_writer_destroy(w);
                return summa_make_error("csv-format - header names must be strings or symbols");
            }
            hdr_names[header_count++] = hn;
            hc                        = hc.value.pair->cdr;
        }
        if (!summa_csv_writer_row(w, hdr_names, header_count)) {
            free((void*)hdr_names);
            summa_csv_writer_destroy(w);
            return summa_make_error("csv-format - failed formatting headers");
        }
    }

    bool             ok  = true;
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* row = &cur.value.pair->car;
        if (hdr_names && row->type == SummaSchemePairType && row->value.pair &&
            row->value.pair->car.type == SummaSchemePairType) {
            ok = summa_csv_scm__write_alist_row(w, hdr_names, header_count, row);
        } else {
            ok = summa_csv_scm__write_list_row(w, row);
        }
        if (!ok)
            break;
        cur = cur.value.pair->cdr;
    }

    free((void*)hdr_names);
    if (!ok) {
        summa_csv_writer_destroy(w);
        return summa_make_error("csv-format - invalid row value");
    }

    size_t flen = 0u;
    char*  txt  = summa_csv_writer_take(w, &flen);
    summa_csv_writer_destroy(w);
    if (!txt)
        return summa_make_error("csv-format - out of memory");
    SummaSchemeError err = summa_csv_scm__ret_str(txt, flen, out);
    free(txt);
    return err;
}

static SummaSchemeError summa_csv_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    return summa_csv_scm__parse_common("csv-parse", summa_csv_options_default(), false, args, out);
}

static SummaSchemeError summa_csv_scm_parse_headers([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    return summa_csv_scm__parse_common("csv-parse-headers", summa_csv_options_default(), true, args, out);
}

static SummaSchemeError summa_csv_scm_format([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    return summa_csv_scm__format_common(summa_csv_write_options_default(), args, out);
}

static SummaSchemeError summa_tsv_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    return summa_csv_scm__parse_common("tsv-parse", summa_csv_options_tsv(), false, args, out);
}

static SummaSchemeError summa_tsv_scm_format([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    SummaCsvWriteOptions wo = summa_csv_write_options_default();
    wo.delimiter            = '\t';
    return summa_csv_scm__format_common(wo, args, out);
}

bool summa_csv_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"csv-parse", summa_csv_scm_parse},
        {"csv-parse-headers", summa_csv_scm_parse_headers},
        {"csv-format", summa_csv_scm_format},
        {"tsv-parse", summa_tsv_scm_parse},
        {"tsv-format", summa_tsv_scm_format},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_CSV_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CSV_SCHEME_IMPLEMENTATION */
