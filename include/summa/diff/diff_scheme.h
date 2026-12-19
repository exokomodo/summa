#ifndef SUMMA_DIFF_SCHEME_H
#define SUMMA_DIFF_SCHEME_H

/*
 * summa/diff/diff_scheme.h — (summa diff) R7RS Scheme bindings for summa/diff.
 *
 * Exposes:
 *   diff-lines, diff-unified, diff-apply, diff-merge3, diff-stats
 *
 * Zero external dependencies. C23.
 * Define SUMMA_DIFF_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_DIFF_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <summa/diff/diff.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif

bool summa_diff_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_DIFF_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DIFF_SCHEME_IMPLEMENTATION
#ifndef SUMMA_DIFF_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_DIFF_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

static bool summa_diff_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_diff_scm__parse_algo(const SummaSchemeValue* v, SummaDiffAlgo* out) {
    if (summa_diff_scm__is_sym(v, "myers")) {
        *out = SUMMA_DIFF_ALGO_MYERS;
        return true;
    }
    if (summa_diff_scm__is_sym(v, "patience")) {
        *out = SUMMA_DIFF_ALGO_PATIENCE;
        return true;
    }
    return false;
}

static bool summa_diff_scm__parse_diff_opts(const SummaSchemeValue* opts_val,
                                            SummaDiffOptions*       out,
                                            const char**            out_old_label,
                                            const char**            out_new_label,
                                            char*                   err_buf,
                                            size_t                  err_cap) {
    *out = summa_diff_options_default();
    if (out_old_label) {
        *out_old_label = nullptr;
    }
    if (out_new_label) {
        *out_new_label = nullptr;
    }
    SummaSchemeValue cur = *opts_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            snprintf(err_buf, err_cap, "options must be an alist");
            return false;
        }
        const SummaSchemeValue* k = &kv->value.pair->car;
        const SummaSchemeValue* v = &kv->value.pair->cdr;
        if (summa_diff_scm__is_sym(k, "algo")) {
            if (!summa_diff_scm__parse_algo(v, &out->algo)) {
                snprintf(err_buf, err_cap, "algo must be 'myers or 'patience");
                return false;
            }
        } else if (summa_diff_scm__is_sym(k, "context")) {
            if (v->type != SummaSchemeIntegerType || v->value.integer.value < 0) {
                snprintf(err_buf, err_cap, "context must be non-negative integer");
                return false;
            }
            out->context_lines = (size_t)v->value.integer.value;
        } else if (summa_diff_scm__is_sym(k, "ignore-crlf")) {
            if (v->type != SummaSchemeBooleanType) {
                snprintf(err_buf, err_cap, "ignore-crlf must be boolean");
                return false;
            }
            out->ignore_crlf = v->value.boolean.value;
        } else if (summa_diff_scm__is_sym(k, "ignore-trailing-ws")) {
            if (v->type != SummaSchemeBooleanType) {
                snprintf(err_buf, err_cap, "ignore-trailing-ws must be boolean");
                return false;
            }
            out->ignore_trailing_ws = v->value.boolean.value;
        } else if (summa_diff_scm__is_sym(k, "old-label") && out_old_label) {
            if (v->type != SummaSchemeStringType || !v->value.string.value) {
                snprintf(err_buf, err_cap, "old-label must be string");
                return false;
            }
            *out_old_label = v->value.string.value->value;
        } else if (summa_diff_scm__is_sym(k, "new-label") && out_new_label) {
            if (v->type != SummaSchemeStringType || !v->value.string.value) {
                snprintf(err_buf, err_cap, "new-label must be string");
                return false;
            }
            *out_new_label = v->value.string.value->value;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        snprintf(err_buf, err_cap, "options must be a proper alist");
        return false;
    }
    return true;
}

static bool summa_diff_scm__parse_merge_opts(const SummaSchemeValue* opts_val,
                                             SummaDiffMergeOptions*  out,
                                             char*                   err_buf,
                                             size_t                  err_cap) {
    *out                 = summa_diff_merge_options_default();
    SummaSchemeValue cur = *opts_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            snprintf(err_buf, err_cap, "options must be an alist");
            return false;
        }
        const SummaSchemeValue* k = &kv->value.pair->car;
        const SummaSchemeValue* v = &kv->value.pair->cdr;
        if (summa_diff_scm__is_sym(k, "algo")) {
            if (!summa_diff_scm__parse_algo(v, &out->algo)) {
                snprintf(err_buf, err_cap, "algo must be 'myers or 'patience");
                return false;
            }
        } else if (summa_diff_scm__is_sym(k, "ours-label")) {
            if (v->type != SummaSchemeStringType || !v->value.string.value) {
                snprintf(err_buf, err_cap, "ours-label must be string");
                return false;
            }
            out->ours_label = v->value.string.value->value;
        } else if (summa_diff_scm__is_sym(k, "base-label")) {
            if (v->type != SummaSchemeStringType || !v->value.string.value) {
                snprintf(err_buf, err_cap, "base-label must be string");
                return false;
            }
            out->base_label = v->value.string.value->value;
        } else if (summa_diff_scm__is_sym(k, "theirs-label")) {
            if (v->type != SummaSchemeStringType || !v->value.string.value) {
                snprintf(err_buf, err_cap, "theirs-label must be string");
                return false;
            }
            out->theirs_label = v->value.string.value->value;
        } else if (summa_diff_scm__is_sym(k, "diff3?")) {
            if (v->type != SummaSchemeBooleanType) {
                snprintf(err_buf, err_cap, "diff3? must be boolean");
                return false;
            }
            out->diff3_style = v->value.boolean.value;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        snprintf(err_buf, err_cap, "options must be a proper alist");
        return false;
    }
    return true;
}

static SummaSchemeError summa_diff_scm_lines([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("diff-lines - expects (old-str new-str [opts])");
    }
    SummaDiffOptions opts = summa_diff_options_default();
    if (args->length == 3u) {
        char err_buf[128];
        if (!summa_diff_scm__parse_diff_opts(&args->value[2], &opts, nullptr, nullptr, err_buf, sizeof(err_buf))) {
            char msg[192];
            snprintf(msg, sizeof(msg), "diff-lines - %s", err_buf);
            return summa_make_error(msg);
        }
    }
    SummaString     old_s = args->value[0].value.string.value;
    SummaString     new_s = args->value[1].value.string.value;
    SummaDiffScript sc;
    SummaDiffError  err = summa_diff_lines(old_s->value, old_s->length, new_s->value, new_s->length, &opts, &sc);
    if (err != SUMMA_DIFF_OK) {
        return summa_make_error(summa_diff_error_str(err));
    }

    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = sc.count; i > 0u; --i) {
        const SummaDiffEdit* ed = &sc.edits[i - 1u];
        const char* sym = ed->op == SUMMA_DIFF_EQUAL ? "equal" : (ed->op == SUMMA_DIFF_DELETE ? "delete" : "insert");
        SummaString ls  = summa_scheme_string_make_n(ed->text, ed->len);
        if (!ls) {
            summa_scheme_value_free(&list);
            summa_diff_script_free(&sc);
            return summa_make_error("diff-lines - out of memory");
        }
        SummaSchemeValue sv   = {.type = SummaSchemeStringType, .value.string = {.value = ls}};
        SummaSchemeValue pair = summa_scheme_pair_make(summa_make_scheme_symbol(sym), sv);
        list                  = summa_scheme_pair_make(pair, list);
    }
    summa_diff_script_free(&sc);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_diff_scm_unified([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("diff-unified - expects (old-str new-str [opts])");
    }
    SummaDiffOptions opts      = summa_diff_options_default();
    const char*      old_label = nullptr;
    const char*      new_label = nullptr;
    if (args->length == 3u) {
        char err_buf[128];
        if (!summa_diff_scm__parse_diff_opts(
                &args->value[2], &opts, &old_label, &new_label, err_buf, sizeof(err_buf))) {
            char msg[192];
            snprintf(msg, sizeof(msg), "diff-unified - %s", err_buf);
            return summa_make_error(msg);
        }
    }
    SummaString     old_s = args->value[0].value.string.value;
    SummaString     new_s = args->value[1].value.string.value;
    SummaDiffBuffer buf   = {0};
    SummaDiffError  err   = summa_diff_unified(
        old_s->value, old_s->length, new_s->value, new_s->length, old_label, new_label, &opts, &buf);
    if (err != SUMMA_DIFF_OK) {
        return summa_make_error(summa_diff_error_str(err));
    }
    SummaString ss = summa_scheme_string_make_n(buf.data ? buf.data : "", buf.len);
    summa_diff_buffer_free(&buf);
    if (!ss) {
        return summa_make_error("diff-unified - out of memory");
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_diff_scm_apply([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("diff-apply - expects (orig-str patch-str [reverse?])");
    }
    bool reverse = false;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeBooleanType) {
            return summa_make_error("diff-apply - reverse? must be boolean");
        }
        reverse = args->value[2].value.boolean.value;
    }
    SummaString     orig_s  = args->value[0].value.string.value;
    SummaString     patch_s = args->value[1].value.string.value;
    SummaDiffBuffer buf     = {0};
    SummaDiffError  err =
        summa_diff_apply_unified(orig_s->value, orig_s->length, patch_s->value, patch_s->length, reverse, &buf);
    if (err != SUMMA_DIFF_OK) {
        return summa_make_error(summa_diff_error_str(err));
    }
    SummaString ss = summa_scheme_string_make_n(buf.data ? buf.data : "", buf.len);
    summa_diff_buffer_free(&buf);
    if (!ss) {
        return summa_make_error("diff-apply - out of memory");
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_diff_scm_merge3([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value || args->value[2].type != SummaSchemeStringType ||
        !args->value[2].value.string.value) {
        return summa_make_error("diff-merge3 - expects (base-str ours-str theirs-str [opts])");
    }
    SummaDiffMergeOptions opts = summa_diff_merge_options_default();
    if (args->length == 4u) {
        char err_buf[128];
        if (!summa_diff_scm__parse_merge_opts(&args->value[3], &opts, err_buf, sizeof(err_buf))) {
            char msg[192];
            snprintf(msg, sizeof(msg), "diff-merge3 - %s", err_buf);
            return summa_make_error(msg);
        }
    }
    SummaString          base_s   = args->value[0].value.string.value;
    SummaString          ours_s   = args->value[1].value.string.value;
    SummaString          theirs_s = args->value[2].value.string.value;
    SummaDiffMergeResult res      = {0};
    SummaDiffError       err      = summa_diff_merge3(
        base_s->value, base_s->length, ours_s->value, ours_s->length, theirs_s->value, theirs_s->length, &opts, &res);
    if (err != SUMMA_DIFF_OK) {
        return summa_make_error(summa_diff_error_str(err));
    }

    SummaString text_s = summa_scheme_string_make_n(res.output.data ? res.output.data : "", res.output.len);
    size_t      ccnt   = res.conflict_count;
    bool        clean  = !res.has_conflicts;
    summa_diff_merge_result_free(&res);
    if (!text_s) {
        return summa_make_error("diff-merge3 - out of memory");
    }

    SummaSchemeValue list = summa_make_scheme_null();
    list                  = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("clean?"), summa_make_scheme_boolean(clean)), list);
    list = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("conflicts"), summa_make_scheme_integer((int64_t)ccnt)), list);
    list = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("text"),
                               (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = text_s}}),
        list);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_diff_scm_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("diff-stats - expects (old-str new-str [opts])");
    }
    SummaDiffOptions opts = summa_diff_options_default();
    if (args->length == 3u) {
        char err_buf[128];
        if (!summa_diff_scm__parse_diff_opts(&args->value[2], &opts, nullptr, nullptr, err_buf, sizeof(err_buf))) {
            char msg[192];
            snprintf(msg, sizeof(msg), "diff-stats - %s", err_buf);
            return summa_make_error(msg);
        }
    }
    SummaString     old_s = args->value[0].value.string.value;
    SummaString     new_s = args->value[1].value.string.value;
    SummaDiffScript sc;
    SummaDiffError  err = summa_diff_lines(old_s->value, old_s->length, new_s->value, new_s->length, &opts, &sc);
    if (err != SUMMA_DIFF_OK) {
        return summa_make_error(summa_diff_error_str(err));
    }
    SummaDiffStats st = summa_diff_stats(&sc, opts.context_lines);
    summa_diff_script_free(&sc);

    SummaSchemeValue list = summa_make_scheme_null();
    list                  = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("hunks"), summa_make_scheme_integer((int64_t)st.hunk_count)),
        list);
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("deleted"),
                                                         summa_make_scheme_integer((int64_t)st.deleted_lines)),
                                  list);
    list = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("inserted"),
                                                         summa_make_scheme_integer((int64_t)st.inserted_lines)),
                                  list);
    list = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("equal"), summa_make_scheme_integer((int64_t)st.equal_lines)),
        list);
    *out = list;
    return summa_success();
}

bool summa_diff_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"diff-lines", summa_diff_scm_lines},
        {"diff-unified", summa_diff_scm_unified},
        {"diff-apply", summa_diff_scm_apply},
        {"diff-merge3", summa_diff_scm_merge3},
        {"diff-stats", summa_diff_scm_stats},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_DIFF_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DIFF_SCHEME_IMPLEMENTATION */
