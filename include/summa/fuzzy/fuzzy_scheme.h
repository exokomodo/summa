#ifndef SUMMA_FUZZY_SCHEME_H
#define SUMMA_FUZZY_SCHEME_H

/*
 * summa/fuzzy/fuzzy_scheme.h — (summa fuzzy) R7RS Scheme bindings.
 *
 * Exposes:
 *   fuzzy-match, fuzzy-rank, fuzzy-levenshtein, fuzzy-damerau,
 *   fuzzy-jaro-winkler, fuzzy-trigram
 *
 * Zero external dependencies. C23.
 * Define SUMMA_FUZZY_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_FUZZY_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/fuzzy/fuzzy.h>

bool summa_fuzzy_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_FUZZY_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_FUZZY_SCHEME_IMPLEMENTATION
#ifndef SUMMA_FUZZY_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_FUZZY_SCHEME_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

static bool summa_fuzzy_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_fuzzy_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static void summa_fuzzy_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static bool summa_fuzzy_scm__parse_opts(const SummaSchemeValue* v, SummaFuzzyOptions* fo, size_t* limit) {
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            return false;
        }
        const SummaSchemeValue* k   = &kv->value.pair->car;
        const SummaSchemeValue* val = &kv->value.pair->cdr;
        if (val->type == SummaSchemeBooleanType) {
            if (summa_fuzzy_scm__is_sym(k, "case-sensitive?")) {
                fo->case_sensitive = val->value.boolean.value;
            } else if (summa_fuzzy_scm__is_sym(k, "smart-case?")) {
                fo->smart_case = val->value.boolean.value;
            }
        } else if (limit && val->type == SummaSchemeIntegerType && val->value.integer.value >= 0 &&
                   summa_fuzzy_scm__is_sym(k, "limit")) {
            *limit = (size_t)val->value.integer.value;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static SummaSchemeValue summa_fuzzy_scm__positions_list(const size_t* pos, size_t count) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = count; i > 0u; --i) {
        list = summa_scheme_pair_make(summa_make_scheme_integer((int64_t)pos[i - 1u]), list);
    }
    return list;
}

static SummaSchemeError summa_fuzzy_scm_match([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("fuzzy-match - expects (pattern text [opts])");
    }
    SummaFuzzyOptions fo = summa_fuzzy_options_default();
    if (args->length == 3u && !summa_fuzzy_scm__parse_opts(&args->value[2], &fo, nullptr)) {
        return summa_make_error("fuzzy-match - invalid opts alist");
    }
    SummaString     p   = args->value[0].value.string.value;
    SummaString     t   = args->value[1].value.string.value;
    SummaFuzzyMatch m   = {0};
    SummaFuzzyError err = summa_fuzzy_match(p->value, p->length, t->value, t->length, &fo, &m);
    if (err != SUMMA_FUZZY_OK) {
        return summa_make_error(summa_fuzzy_error_str(err));
    }
    if (!m.matched) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_fuzzy_scm__push_kv(&alist, "positions", summa_fuzzy_scm__positions_list(m.positions, m.pos_count));
    summa_fuzzy_scm__push_kv(&alist, "score", summa_make_scheme_integer(m.score));
    summa_fuzzy_match_free(&m);
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_fuzzy_scm_rank([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("fuzzy-rank - expects (pattern candidates [opts])");
    }
    SummaFuzzyOptions fo    = summa_fuzzy_options_default();
    size_t            limit = 0u;
    if (args->length == 3u && !summa_fuzzy_scm__parse_opts(&args->value[2], &fo, &limit)) {
        return summa_make_error("fuzzy-rank - invalid opts alist");
    }
    const char**     cands = nullptr;
    size_t*          clens = nullptr;
    size_t           cnt   = 0u;
    size_t           cap   = 0u;
    SummaSchemeValue cur   = args->value[1];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* item = &cur.value.pair->car;
        if (item->type != SummaSchemeStringType || !item->value.string.value) {
            free(cands);
            free(clens);
            return summa_make_error("fuzzy-rank - candidates must be strings");
        }
        if (cnt == cap) {
            size_t       ncap = cap ? cap * 2u : 8u;
            const char** nc   = (const char**)realloc(cands, ncap * sizeof(const char*));
            size_t*      nl   = (size_t*)realloc(clens, ncap * sizeof(size_t));
            if (nc) {
                cands = nc;
            }
            if (nl) {
                clens = nl;
            }
            if (!nc || !nl) {
                free(cands);
                free(clens);
                return summa_make_error("fuzzy-rank - out of memory");
            }
            cap = ncap;
        }
        cands[cnt] = item->value.string.value->value;
        clens[cnt] = item->value.string.value->length;
        ++cnt;
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        free(cands);
        free(clens);
        return summa_make_error("fuzzy-rank - candidates must be a proper list");
    }

    SummaString        p    = args->value[0].value.string.value;
    SummaFuzzyRankList list = {0};
    SummaFuzzyError    err  = summa_fuzzy_rank(p->value, p->length, cands, clens, cnt, &fo, limit, &list);
    if (err != SUMMA_FUZZY_OK) {
        free(cands);
        free(clens);
        return summa_make_error(summa_fuzzy_error_str(err));
    }

    SummaSchemeValue res = summa_make_scheme_null();
    for (size_t i = list.count; i > 0u; --i) {
        const SummaFuzzyRankItem* it = &list.items[i - 1u];
        SummaSchemeValue          sv = summa_make_scheme_unspecified();
        if (!summa_fuzzy_scm__make_str(cands[it->index], clens[it->index], &sv)) {
            summa_scheme_value_free(&res);
            summa_fuzzy_rank_list_free(&list);
            free(cands);
            free(clens);
            return summa_make_error("fuzzy-rank - out of memory");
        }
        SummaSchemeValue entry = summa_make_scheme_null();
        summa_fuzzy_scm__push_kv(&entry, "positions", summa_fuzzy_scm__positions_list(it->positions, it->pos_count));
        summa_fuzzy_scm__push_kv(&entry, "score", summa_make_scheme_integer(it->score));
        summa_fuzzy_scm__push_kv(&entry, "index", summa_make_scheme_integer((int64_t)it->index));
        summa_fuzzy_scm__push_kv(&entry, "item", sv);
        res = summa_scheme_pair_make(entry, res);
    }
    summa_fuzzy_rank_list_free(&list);
    free(cands);
    free(clens);
    *out = res;
    return summa_success();
}

static SummaSchemeError summa_fuzzy_scm_levenshtein([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("fuzzy-levenshtein - expects (a b)");
    }
    size_t          d   = 0u;
    SummaFuzzyError err = summa_fuzzy_levenshtein(args->value[0].value.string.value->value,
                                                  args->value[0].value.string.value->length,
                                                  args->value[1].value.string.value->value,
                                                  args->value[1].value.string.value->length,
                                                  &d);
    if (err != SUMMA_FUZZY_OK) {
        return summa_make_error(summa_fuzzy_error_str(err));
    }
    *out = summa_make_scheme_integer((int64_t)d);
    return summa_success();
}

static SummaSchemeError summa_fuzzy_scm_damerau([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("fuzzy-damerau - expects (a b)");
    }
    size_t          d   = 0u;
    SummaFuzzyError err = summa_fuzzy_damerau_levenshtein(args->value[0].value.string.value->value,
                                                          args->value[0].value.string.value->length,
                                                          args->value[1].value.string.value->value,
                                                          args->value[1].value.string.value->length,
                                                          &d);
    if (err != SUMMA_FUZZY_OK) {
        return summa_make_error(summa_fuzzy_error_str(err));
    }
    *out = summa_make_scheme_integer((int64_t)d);
    return summa_success();
}

static SummaSchemeError summa_fuzzy_scm_jaro_winkler([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("fuzzy-jaro-winkler - expects (a b)");
    }
    *out = summa_make_scheme_floating(summa_fuzzy_jaro_winkler(args->value[0].value.string.value->value,
                                                               args->value[0].value.string.value->length,
                                                               args->value[1].value.string.value->value,
                                                               args->value[1].value.string.value->length));
    return summa_success();
}

static SummaSchemeError summa_fuzzy_scm_trigram([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("fuzzy-trigram - expects (a b)");
    }
    *out = summa_make_scheme_floating(summa_fuzzy_trigram_similarity(args->value[0].value.string.value->value,
                                                                     args->value[0].value.string.value->length,
                                                                     args->value[1].value.string.value->value,
                                                                     args->value[1].value.string.value->length));
    return summa_success();
}

bool summa_fuzzy_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"fuzzy-match", summa_fuzzy_scm_match},
        {"fuzzy-rank", summa_fuzzy_scm_rank},
        {"fuzzy-levenshtein", summa_fuzzy_scm_levenshtein},
        {"fuzzy-damerau", summa_fuzzy_scm_damerau},
        {"fuzzy-jaro-winkler", summa_fuzzy_scm_jaro_winkler},
        {"fuzzy-trigram", summa_fuzzy_scm_trigram},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_FUZZY_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_FUZZY_SCHEME_IMPLEMENTATION */
