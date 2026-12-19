#ifndef SUMMA_GLOB_SCHEME_H
#define SUMMA_GLOB_SCHEME_H

/*
 * summa/glob/glob_scheme.h — (summa glob) R7RS Scheme bindings.
 *
 * Exposes:
 *   glob-match?, glob-expand, glob-filter, gitignore-ignored?
 *
 * Zero external dependencies. C23.
 * Define SUMMA_GLOB_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_GLOB_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/glob/glob.h>

bool summa_glob_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_GLOB_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_GLOB_SCHEME_IMPLEMENTATION
#ifndef SUMMA_GLOB_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_GLOB_SCHEME_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

static bool summa_glob_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_glob_scm__parse_flags(const SummaSchemeValue* v, unsigned* out_flags) {
    unsigned         flags = SUMMA_GLOB_DEFAULT;
    SummaSchemeValue cur   = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            return false;
        }
        const SummaSchemeValue* k   = &kv->value.pair->car;
        const SummaSchemeValue* val = &kv->value.pair->cdr;
        if (val->type == SummaSchemeBooleanType) {
            bool b = val->value.boolean.value;
            if (summa_glob_scm__is_sym(k, "case-insensitive?")) {
                flags = b ? (flags | SUMMA_GLOB_CASE_INSENSITIVE) : (flags & ~SUMMA_GLOB_CASE_INSENSITIVE);
            } else if (summa_glob_scm__is_sym(k, "pathname?")) {
                flags = b ? (flags | SUMMA_GLOB_PATHNAME) : (flags & ~SUMMA_GLOB_PATHNAME);
            } else if (summa_glob_scm__is_sym(k, "noescape?")) {
                flags = b ? (flags | SUMMA_GLOB_NOESCAPE) : (flags & ~SUMMA_GLOB_NOESCAPE);
            } else if (summa_glob_scm__is_sym(k, "period?")) {
                flags = b ? (flags | SUMMA_GLOB_PERIOD) : (flags & ~SUMMA_GLOB_PERIOD);
            } else if (summa_glob_scm__is_sym(k, "braces?")) {
                flags = b ? (flags | SUMMA_GLOB_BRACES) : (flags & ~SUMMA_GLOB_BRACES);
            }
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        return false;
    }
    *out_flags = flags;
    return true;
}

static SummaSchemeError summa_glob_scm_match_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("glob-match? - expects (pattern text [opts])");
    }
    unsigned flags = SUMMA_GLOB_DEFAULT;
    if (args->length == 3u && !summa_glob_scm__parse_flags(&args->value[2], &flags)) {
        return summa_make_error("glob-match? - invalid opts alist");
    }
    SummaString p = args->value[0].value.string.value;
    SummaString t = args->value[1].value.string.value;
    *out          = summa_make_scheme_boolean(summa_glob_match(p->value, p->length, t->value, t->length, flags));
    return summa_success();
}

static SummaSchemeError summa_glob_scm_expand([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("glob-expand - expects (pattern [max-results])");
    }
    size_t max_results = 0u;
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeIntegerType || args->value[1].value.integer.value < 0) {
            return summa_make_error("glob-expand - max-results must be a non-negative integer");
        }
        max_results = (size_t)args->value[1].value.integer.value;
    }
    SummaString    p    = args->value[0].value.string.value;
    SummaGlobList  list = {0};
    SummaGlobError err  = summa_glob_expand(p->value, p->length, max_results, &list);
    if (err != SUMMA_GLOB_OK) {
        return summa_make_error(summa_glob_error_str(err));
    }
    SummaSchemeValue res = summa_make_scheme_null();
    for (size_t i = list.count; i > 0u; --i) {
        SummaString ss = summa_scheme_string_make_n(list.items[i - 1u], list.lens[i - 1u]);
        if (!ss) {
            summa_scheme_value_free(&res);
            summa_glob_list_free(&list);
            return summa_make_error("glob-expand - out of memory");
        }
        SummaSchemeValue sv = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
        res                 = summa_scheme_pair_make(sv, res);
    }
    summa_glob_list_free(&list);
    *out = res;
    return summa_success();
}

static SummaSchemeError summa_glob_scm_filter([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("glob-filter - expects (pattern string-list [opts])");
    }
    unsigned flags = SUMMA_GLOB_DEFAULT;
    if (args->length == 3u && !summa_glob_scm__parse_flags(&args->value[2], &flags)) {
        return summa_make_error("glob-filter - invalid opts alist");
    }
    SummaString    p   = args->value[0].value.string.value;
    SummaGlob*     g   = nullptr;
    SummaGlobError err = summa_glob_compile(p->value, p->length, flags, &g);
    if (err != SUMMA_GLOB_OK) {
        return summa_make_error(summa_glob_error_str(err));
    }

    struct {
        const char* ptr;
        size_t      len;
    }*               matches = nullptr;
    size_t           mcount  = 0u;
    size_t           mcap    = 0u;
    SummaSchemeValue cur     = args->value[1];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* item = &cur.value.pair->car;
        if (item->type != SummaSchemeStringType || !item->value.string.value) {
            free(matches);
            summa_glob_free(g);
            return summa_make_error("glob-filter - list elements must be strings");
        }
        SummaString s = item->value.string.value;
        if (summa_glob_match_compiled(g, s->value, s->length)) {
            if (mcount == mcap) {
                size_t ncap = mcap ? mcap * 2u : 8u;
                void*  tmp  = realloc(matches, ncap * sizeof(*matches));
                if (!tmp) {
                    free(matches);
                    summa_glob_free(g);
                    return summa_make_error("glob-filter - out of memory");
                }
                matches = tmp;
                mcap    = ncap;
            }
            matches[mcount].ptr = s->value;
            matches[mcount].len = s->length;
            ++mcount;
        }
        cur = cur.value.pair->cdr;
    }
    summa_glob_free(g);
    if (cur.type != SummaSchemeNullType) {
        free(matches);
        return summa_make_error("glob-filter - expects a proper list of strings");
    }
    SummaSchemeValue res = summa_make_scheme_null();
    for (size_t i = mcount; i > 0u; --i) {
        SummaString copy = summa_scheme_string_make_n(matches[i - 1u].ptr, matches[i - 1u].len);
        if (!copy) {
            free(matches);
            summa_scheme_value_free(&res);
            return summa_make_error("glob-filter - out of memory");
        }
        SummaSchemeValue sv = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = copy}};
        res                 = summa_scheme_pair_make(sv, res);
    }
    free(matches);
    *out = res;
    return summa_success();
}

static SummaSchemeError summa_glob_scm_gitignore_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("gitignore-ignored? - expects (rules-string path [is-dir?])");
    }
    bool is_dir = false;
    if (args->length == 3u) {
        if (args->value[2].type != SummaSchemeBooleanType) {
            return summa_make_error("gitignore-ignored? - is-dir? must be a boolean");
        }
        is_dir = args->value[2].value.boolean.value;
    }
    SummaString    rules = args->value[0].value.string.value;
    SummaString    path  = args->value[1].value.string.value;
    SummaGitignore gi;
    summa_gitignore_init(&gi);
    SummaGlobError err = summa_gitignore_parse(&gi, rules->value, rules->length);
    if (err != SUMMA_GLOB_OK) {
        summa_gitignore_free(&gi);
        return summa_make_error(summa_glob_error_str(err));
    }
    bool ignored = summa_gitignore_is_ignored(&gi, path->value, path->length, is_dir);
    summa_gitignore_free(&gi);
    *out = summa_make_scheme_boolean(ignored);
    return summa_success();
}

bool summa_glob_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"glob-match?", summa_glob_scm_match_p},
        {"glob-expand", summa_glob_scm_expand},
        {"glob-filter", summa_glob_scm_filter},
        {"gitignore-ignored?", summa_glob_scm_gitignore_p},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_GLOB_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_GLOB_SCHEME_IMPLEMENTATION */
