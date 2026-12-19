#ifndef SUMMA_SEMVER_SCHEME_H
#define SUMMA_SEMVER_SCHEME_H

/*
 * summa/semver/semver_scheme.h — (summa semver) R7RS Scheme bindings.
 *
 * Exposes:
 *   semver-valid?, semver-parse, semver-compare, semver-satisfies?,
 *   semver-bump, semver-sort, semver-max-satisfying
 *
 * Zero external dependencies. C23.
 * Define SUMMA_SEMVER_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_SEMVER_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/semver/semver.h>

bool summa_semver_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_SEMVER_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_SEMVER_SCHEME_IMPLEMENTATION
#ifndef SUMMA_SEMVER_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_SEMVER_SCHEME_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static bool summa_semver_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_semver_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static void summa_semver_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static SummaSchemeError summa_semver_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("semver-valid? - expects 1 argument");
    }
    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString s  = args->value[0].value.string.value;
    SummaSemver v  = {0};
    bool        ok = summa_semver_parse(s->value, s->length, &v) == SUMMA_SEMVER_OK;
    summa_semver_free(&v);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_semver_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("semver-parse - expects (string)");
    }
    SummaString      s   = args->value[0].value.string.value;
    SummaSemver      v   = {0};
    SummaSemverError err = summa_semver_parse(s->value, s->length, &v);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }

    SummaSchemeValue bld = summa_make_scheme_null();
    for (size_t i = v.build_count; i > 0u; --i) {
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_semver_scm__make_str(v.build[i - 1u], v.build_lens[i - 1u], &sv)) {
            summa_scheme_value_free(&bld);
            summa_semver_free(&v);
            return summa_make_error("semver-parse - out of memory");
        }
        bld = summa_scheme_pair_make(sv, bld);
    }

    SummaSchemeValue pre = summa_make_scheme_null();
    for (size_t i = v.prerelease_count; i > 0u; --i) {
        const SummaSemverIdent* id = &v.prerelease[i - 1u];
        SummaSchemeValue        iv = summa_make_scheme_unspecified();
        if (id->is_numeric && id->num <= (uint64_t)INT64_MAX) {
            iv = summa_make_scheme_integer((int64_t)id->num);
        } else if (!summa_semver_scm__make_str(id->text, id->len, &iv)) {
            summa_scheme_value_free(&pre);
            summa_scheme_value_free(&bld);
            summa_semver_free(&v);
            return summa_make_error("semver-parse - out of memory");
        }
        pre = summa_scheme_pair_make(iv, pre);
    }

    SummaSchemeValue alist = summa_make_scheme_null();
    summa_semver_scm__push_kv(&alist, "build", bld);
    summa_semver_scm__push_kv(&alist, "prerelease", pre);
    summa_semver_scm__push_kv(&alist, "patch", summa_make_scheme_integer((int64_t)v.patch));
    summa_semver_scm__push_kv(&alist, "minor", summa_make_scheme_integer((int64_t)v.minor));
    summa_semver_scm__push_kv(&alist, "major", summa_make_scheme_integer((int64_t)v.major));
    summa_semver_free(&v);
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_semver_scm_compare([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("semver-compare - expects (a b)");
    }
    SummaSemver      a = {0};
    SummaSemver      b = {0};
    SummaSemverError err =
        summa_semver_parse(args->value[0].value.string.value->value, args->value[0].value.string.value->length, &a);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }
    err = summa_semver_parse(args->value[1].value.string.value->value, args->value[1].value.string.value->length, &b);
    if (err != SUMMA_SEMVER_OK) {
        summa_semver_free(&a);
        return summa_make_error(summa_semver_error_str(err));
    }
    int cmp = summa_semver_compare(&a, &b);
    summa_semver_free(&a);
    summa_semver_free(&b);
    *out = summa_make_scheme_integer(cmp);
    return summa_success();
}

static SummaSchemeError summa_semver_scm_satisfies_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("semver-satisfies? - expects (version range [include-prerelease?])");
    }
    bool inc_pre = false;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeBooleanType) {
            return summa_make_error("semver-satisfies? - include-prerelease? must be a boolean");
        }
        inc_pre = args->value[2].value.boolean.value;
    }
    SummaSemver       v = {0};
    SummaSemverRange* r = nullptr;
    SummaSemverError  err =
        summa_semver_parse(args->value[0].value.string.value->value, args->value[0].value.string.value->length, &v);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }
    err = summa_semver_range_parse(
        args->value[1].value.string.value->value, args->value[1].value.string.value->length, &r);
    if (err != SUMMA_SEMVER_OK) {
        summa_semver_free(&v);
        return summa_make_error(summa_semver_error_str(err));
    }
    bool ok = summa_semver_range_satisfies_ex(r, &v, inc_pre);
    summa_semver_range_free(r);
    summa_semver_free(&v);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_semver_scm_bump([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeSymbolType) {
        return summa_make_error("semver-bump - expects (version 'major|'minor|'patch)");
    }
    SummaSemver      v = {0};
    SummaSemver      b = {0};
    SummaSemverError err =
        summa_semver_parse(args->value[0].value.string.value->value, args->value[0].value.string.value->length, &v);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }
    if (summa_semver_scm__is_sym(&args->value[1], "major")) {
        err = summa_semver_bump_major(&v, &b);
    } else if (summa_semver_scm__is_sym(&args->value[1], "minor")) {
        err = summa_semver_bump_minor(&v, &b);
    } else if (summa_semver_scm__is_sym(&args->value[1], "patch")) {
        err = summa_semver_bump_patch(&v, &b);
    } else {
        summa_semver_free(&v);
        return summa_make_error("semver-bump - part must be 'major, 'minor, or 'patch");
    }
    summa_semver_free(&v);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }
    SummaSemverBuffer buf = {0};
    err                   = summa_semver_format(&b, &buf);
    summa_semver_free(&b);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }
    bool ok = summa_semver_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_semver_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("semver-bump - out of memory");
}

static bool summa_semver_scm__read_list(const SummaSchemeValue* list, SummaSemver** out_arr, size_t* out_count) {
    *out_arr             = nullptr;
    *out_count           = 0u;
    SummaSemver*     arr = nullptr;
    size_t           cnt = 0u;
    size_t           cap = 0u;
    SummaSchemeValue cur = *list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* item = &cur.value.pair->car;
        if (item->type != SummaSchemeStringType || !item->value.string.value) {
            goto fail;
        }
        if (cnt == cap) {
            size_t       ncap = cap ? cap * 2u : 8u;
            SummaSemver* tmp  = (SummaSemver*)realloc(arr, ncap * sizeof(SummaSemver));
            if (!tmp) {
                goto fail;
            }
            arr = tmp;
            cap = ncap;
        }
        SummaSemver v = {0};
        if (summa_semver_parse(item->value.string.value->value, item->value.string.value->length, &v) !=
            SUMMA_SEMVER_OK) {
            goto fail;
        }
        arr[cnt++] = v;
        cur        = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        goto fail;
    }
    *out_arr   = arr;
    *out_count = cnt;
    return true;

fail:
    for (size_t i = 0u; i < cnt; ++i) {
        summa_semver_free(&arr[i]);
    }
    free(arr);
    return false;
}

static SummaSchemeError summa_semver_scm_sort([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("semver-sort - expects (version-list)");
    }
    SummaSemver* arr = nullptr;
    size_t       cnt = 0u;
    if (!summa_semver_scm__read_list(&args->value[0], &arr, &cnt)) {
        return summa_make_error("semver-sort - expects a proper list of valid semver strings");
    }
    summa_semver_sort(arr, cnt);
    SummaSchemeValue res = summa_make_scheme_null();
    for (size_t i = cnt; i > 0u; --i) {
        SummaSemverBuffer buf = {0};
        SummaSchemeValue  sv  = summa_make_scheme_unspecified();
        if (summa_semver_format(&arr[i - 1u], &buf) != SUMMA_SEMVER_OK ||
            !summa_semver_scm__make_str(buf.data ? buf.data : "", buf.len, &sv)) {
            summa_semver_buffer_free(&buf);
            summa_scheme_value_free(&res);
            for (size_t k = 0u; k < cnt; ++k) {
                summa_semver_free(&arr[k]);
            }
            free(arr);
            return summa_make_error("semver-sort - out of memory");
        }
        summa_semver_buffer_free(&buf);
        res = summa_scheme_pair_make(sv, res);
    }
    for (size_t k = 0u; k < cnt; ++k) {
        summa_semver_free(&arr[k]);
    }
    free(arr);
    *out = res;
    return summa_success();
}

static SummaSchemeError summa_semver_scm_max_satisfying([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("semver-max-satisfying - expects (version-list range [include-prerelease?])");
    }
    bool inc_pre = false;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeBooleanType) {
            return summa_make_error("semver-max-satisfying - include-prerelease? must be a boolean");
        }
        inc_pre = args->value[2].value.boolean.value;
    }
    SummaSemver* arr = nullptr;
    size_t       cnt = 0u;
    if (!summa_semver_scm__read_list(&args->value[0], &arr, &cnt)) {
        return summa_make_error("semver-max-satisfying - expects a proper list of valid semver strings");
    }
    SummaSemverRange* r   = nullptr;
    SummaSemverError  err = summa_semver_range_parse(
        args->value[1].value.string.value->value, args->value[1].value.string.value->length, &r);
    if (err != SUMMA_SEMVER_OK) {
        for (size_t k = 0u; k < cnt; ++k) {
            summa_semver_free(&arr[k]);
        }
        free(arr);
        return summa_make_error(summa_semver_error_str(err));
    }
    size_t best = summa_semver_max_satisfying(arr, cnt, r, inc_pre);
    summa_semver_range_free(r);
    if (best == SIZE_MAX) {
        for (size_t k = 0u; k < cnt; ++k) {
            summa_semver_free(&arr[k]);
        }
        free(arr);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSemverBuffer buf = {0};
    err                   = summa_semver_format(&arr[best], &buf);
    for (size_t k = 0u; k < cnt; ++k) {
        summa_semver_free(&arr[k]);
    }
    free(arr);
    if (err != SUMMA_SEMVER_OK) {
        return summa_make_error(summa_semver_error_str(err));
    }
    bool ok = summa_semver_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_semver_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("semver-max-satisfying - out of memory");
}

bool summa_semver_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"semver-valid?", summa_semver_scm_valid_p},
        {"semver-parse", summa_semver_scm_parse},
        {"semver-compare", summa_semver_scm_compare},
        {"semver-satisfies?", summa_semver_scm_satisfies_p},
        {"semver-bump", summa_semver_scm_bump},
        {"semver-sort", summa_semver_scm_sort},
        {"semver-max-satisfying", summa_semver_scm_max_satisfying},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_SEMVER_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SEMVER_SCHEME_IMPLEMENTATION */
