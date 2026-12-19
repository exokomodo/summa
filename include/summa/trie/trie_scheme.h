#ifndef SUMMA_TRIE_SCHEME_H
#define SUMMA_TRIE_SCHEME_H

/*
 * summa/trie/trie_scheme.h — (summa trie) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   trie-prefix-keys, trie-prefix-lookup, trie-longest-prefix, trie-sort,
 *   ac-search, ac-contains?, ac-count, ac-find-first
 *
 * Zero external dependencies. C23.
 * Define SUMMA_TRIE_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_TRIE_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/trie/trie.h>

bool summa_trie_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_TRIE_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TRIE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_TRIE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_TRIE_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_trie_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static void summa_trie_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static SummaSchemeError summa_trie_scm__err(const char* fn, SummaTrieStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%.80s - %.128s", fn, summa_trie_status_str(st));
    return summa_make_error(msg);
}

static SummaSchemeError
summa_trie_scm__build_radix_keys(const char* fn, const SummaSchemeValue* list, SummaRadixTrie* out_trie) {
    SummaSchemeValue cur = *list;
    size_t           idx = 0u;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemeStringType || !elem->value.string.value) {
            char msg[256];
            snprintf(msg, sizeof(msg), "%.80s - keys must be strings", fn);
            return summa_make_error(msg);
        }
        SummaString     s  = elem->value.string.value;
        SummaTrieStatus st = summa_radix_put(out_trie, (const uint8_t*)s->value, s->length, (uint64_t)idx++, nullptr);
        if (st != SUMMA_TRIE_OK) {
            return summa_trie_scm__err(fn, st);
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        char msg[256];
        snprintf(msg, sizeof(msg), "%.80s - expected proper list", fn);
        return summa_make_error(msg);
    }
    return summa_success();
}

static SummaSchemeError
summa_trie_scm__build_radix_alist(const char* fn, const SummaSchemeValue* list, SummaRadixTrie* out_trie) {
    SummaSchemeValue cur = *list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair ||
            entry->value.pair->car.type != SummaSchemeStringType || !entry->value.pair->car.value.string.value ||
            entry->value.pair->cdr.type != SummaSchemeIntegerType) {
            char msg[256];
            snprintf(msg, sizeof(msg), "%.80s - entries must be (string . integer) pairs", fn);
            return summa_make_error(msg);
        }
        SummaString     k  = entry->value.pair->car.value.string.value;
        uint64_t        v  = (uint64_t)entry->value.pair->cdr.value.integer.value;
        SummaTrieStatus st = summa_radix_put(out_trie, (const uint8_t*)k->value, k->length, v, nullptr);
        if (st != SUMMA_TRIE_OK) {
            return summa_trie_scm__err(fn, st);
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        char msg[256];
        snprintf(msg, sizeof(msg), "%.80s - expected proper alist", fn);
        return summa_make_error(msg);
    }
    return summa_success();
}

static SummaSchemeError
summa_trie_scm__build_ac(const char* fn, const SummaSchemeValue* list, SummaAhoCorasick* out_ac) {
    SummaSchemeValue cur = *list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemeStringType || !elem->value.string.value) {
            char msg[256];
            snprintf(msg, sizeof(msg), "%.80s - patterns must be non-empty strings", fn);
            return summa_make_error(msg);
        }
        SummaString     s  = elem->value.string.value;
        SummaTrieStatus st = summa_ac_add_pattern(out_ac, (const uint8_t*)s->value, s->length, nullptr);
        if (st != SUMMA_TRIE_OK) {
            return summa_trie_scm__err(fn, st);
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        char msg[256];
        snprintf(msg, sizeof(msg), "%.80s - expected proper list", fn);
        return summa_make_error(msg);
    }
    SummaTrieStatus st = summa_ac_compile(out_ac);
    return st == SUMMA_TRIE_OK ? summa_success() : summa_trie_scm__err(fn, st);
}

typedef struct SummaTrieScm__KV {
    uint8_t* key;
    size_t   len;
    uint64_t val;
} SummaTrieScm__KV;

typedef struct SummaTrieScm__KVVec {
    SummaTrieScm__KV* items;
    size_t            count;
    size_t            cap;
    bool              oom;
} SummaTrieScm__KVVec;

static void summa_trie_scm__kvvec_free(SummaTrieScm__KVVec* v) {
    for (size_t i = 0u; i < v->count; ++i) {
        free(v->items[i].key);
    }
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static bool summa_trie_scm__collect_kv(const uint8_t* key, size_t key_len, uint64_t value, void* userdata) {
    SummaTrieScm__KVVec* vec = (SummaTrieScm__KVVec*)userdata;
    if (vec->count == vec->cap) {
        size_t            ncap  = vec->cap == 0u ? 16u : vec->cap * 2u;
        SummaTrieScm__KV* grown = (SummaTrieScm__KV*)realloc(vec->items, ncap * sizeof(SummaTrieScm__KV));
        if (!grown) {
            vec->oom = true;
            return false;
        }
        vec->items = grown;
        vec->cap   = ncap;
    }
    uint8_t* copy = (uint8_t*)malloc(key_len + 1u);
    if (!copy) {
        vec->oom = true;
        return false;
    }
    if (key_len > 0u) {
        memcpy(copy, key, key_len);
    }
    copy[key_len]              = 0u;
    vec->items[vec->count].key = copy;
    vec->items[vec->count].len = key_len;
    vec->items[vec->count].val = value;
    vec->count += 1u;
    return true;
}

static SummaSchemeError summa_trie_scm__kvvec_to_list(const char*                fn,
                                                      const SummaTrieScm__KVVec* vec,
                                                      bool                       include_val,
                                                      SummaSchemeValue*          out) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = vec->count; i > 0u; --i) {
        const SummaTrieScm__KV* kv = &vec->items[i - 1u];
        SummaSchemeValue        ks = summa_make_scheme_unspecified();
        if (!summa_trie_scm__make_str((const char*)kv->key, kv->len, &ks)) {
            summa_scheme_value_free(&list);
            return summa_trie_scm__err(fn, SUMMA_TRIE_ERR_OUT_OF_MEMORY);
        }
        if (include_val) {
            SummaSchemeValue entry = summa_scheme_pair_make(ks, summa_make_scheme_integer((int64_t)kv->val));
            list                   = summa_scheme_pair_make(entry, list);
        } else {
            list = summa_scheme_pair_make(ks, list);
        }
    }
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_trie_scm_prefix_keys([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("trie-prefix-keys - expects (keys prefix)");
    }
    SummaRadixTrie trie;
    summa_radix_init(&trie);
    SummaSchemeError err = summa_trie_scm__build_radix_keys("trie-prefix-keys", &args->value[0], &trie);
    if (err.had) {
        summa_radix_free(&trie);
        return err;
    }
    SummaString         pfx = args->value[1].value.string.value;
    SummaTrieScm__KVVec vec = {0};
    SummaTrieStatus     st =
        summa_radix_prefix_search(&trie, (const uint8_t*)pfx->value, pfx->length, summa_trie_scm__collect_kv, &vec);
    summa_radix_free(&trie);
    if (st != SUMMA_TRIE_OK || vec.oom) {
        summa_trie_scm__kvvec_free(&vec);
        return summa_trie_scm__err("trie-prefix-keys", vec.oom ? SUMMA_TRIE_ERR_OUT_OF_MEMORY : st);
    }
    err = summa_trie_scm__kvvec_to_list("trie-prefix-keys", &vec, false, out);
    summa_trie_scm__kvvec_free(&vec);
    return err;
}

static SummaSchemeError summa_trie_scm_prefix_lookup([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("trie-prefix-lookup - expects (alist prefix)");
    }
    SummaRadixTrie trie;
    summa_radix_init(&trie);
    SummaSchemeError err = summa_trie_scm__build_radix_alist("trie-prefix-lookup", &args->value[0], &trie);
    if (err.had) {
        summa_radix_free(&trie);
        return err;
    }
    SummaString         pfx = args->value[1].value.string.value;
    SummaTrieScm__KVVec vec = {0};
    SummaTrieStatus     st =
        summa_radix_prefix_search(&trie, (const uint8_t*)pfx->value, pfx->length, summa_trie_scm__collect_kv, &vec);
    summa_radix_free(&trie);
    if (st != SUMMA_TRIE_OK || vec.oom) {
        summa_trie_scm__kvvec_free(&vec);
        return summa_trie_scm__err("trie-prefix-lookup", vec.oom ? SUMMA_TRIE_ERR_OUT_OF_MEMORY : st);
    }
    err = summa_trie_scm__kvvec_to_list("trie-prefix-lookup", &vec, true, out);
    summa_trie_scm__kvvec_free(&vec);
    return err;
}

static SummaSchemeError summa_trie_scm_longest_prefix([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("trie-longest-prefix - expects (alist text)");
    }
    SummaRadixTrie trie;
    summa_radix_init(&trie);
    SummaSchemeError err = summa_trie_scm__build_radix_alist("trie-longest-prefix", &args->value[0], &trie);
    if (err.had) {
        summa_radix_free(&trie);
        return err;
    }
    SummaString txt  = args->value[1].value.string.value;
    size_t      plen = 0u;
    uint64_t    val  = 0u;
    bool        hit  = summa_radix_longest_prefix(&trie, (const uint8_t*)txt->value, txt->length, &plen, &val);
    summa_radix_free(&trie);
    if (!hit) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeValue ks = summa_make_scheme_unspecified();
    if (!summa_trie_scm__make_str(txt->value, plen, &ks)) {
        return summa_trie_scm__err("trie-longest-prefix", SUMMA_TRIE_ERR_OUT_OF_MEMORY);
    }
    *out = summa_scheme_pair_make(ks, summa_make_scheme_integer((int64_t)val));
    return summa_success();
}

static SummaSchemeError summa_trie_scm_sort([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("trie-sort - expects (keys)");
    }
    SummaRadixTrie trie;
    summa_radix_init(&trie);
    SummaSchemeError err = summa_trie_scm__build_radix_keys("trie-sort", &args->value[0], &trie);
    if (err.had) {
        summa_radix_free(&trie);
        return err;
    }
    SummaTrieScm__KVVec vec = {0};
    SummaTrieStatus     st  = summa_radix_each(&trie, summa_trie_scm__collect_kv, &vec);
    summa_radix_free(&trie);
    if (st != SUMMA_TRIE_OK || vec.oom) {
        summa_trie_scm__kvvec_free(&vec);
        return summa_trie_scm__err("trie-sort", vec.oom ? SUMMA_TRIE_ERR_OUT_OF_MEMORY : st);
    }
    err = summa_trie_scm__kvvec_to_list("trie-sort", &vec, false, out);
    summa_trie_scm__kvvec_free(&vec);
    return err;
}

typedef struct SummaTrieScm__MatchVec {
    SummaAcMatch* items;
    size_t        count;
    size_t        cap;
    bool          oom;
} SummaTrieScm__MatchVec;

static bool summa_trie_scm__collect_match(const SummaAcMatch* m, void* userdata) {
    SummaTrieScm__MatchVec* vec = (SummaTrieScm__MatchVec*)userdata;
    if (vec->count == vec->cap) {
        size_t        ncap  = vec->cap == 0u ? 16u : vec->cap * 2u;
        SummaAcMatch* grown = (SummaAcMatch*)realloc(vec->items, ncap * sizeof(SummaAcMatch));
        if (!grown) {
            vec->oom = true;
            return false;
        }
        vec->items = grown;
        vec->cap   = ncap;
    }
    vec->items[vec->count++] = *m;
    return true;
}

static bool summa_trie_scm__match_to_alist(const SummaAcMatch* m, const char* text, SummaSchemeValue* out) {
    SummaSchemeValue sub = summa_make_scheme_unspecified();
    if (!summa_trie_scm__make_str(text + m->start, m->end - m->start, &sub)) {
        return false;
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_trie_scm__push_kv(&alist, "match", sub);
    summa_trie_scm__push_kv(&alist, "end", summa_make_scheme_integer((int64_t)m->end));
    summa_trie_scm__push_kv(&alist, "start", summa_make_scheme_integer((int64_t)m->start));
    summa_trie_scm__push_kv(&alist, "pattern-id", summa_make_scheme_integer((int64_t)m->pattern_id));
    *out = alist;
    return true;
}

static SummaSchemeError summa_trie_scm_ac_search([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("ac-search - expects (patterns text)");
    }
    SummaAhoCorasick ac;
    summa_ac_init(&ac);
    SummaSchemeError err = summa_trie_scm__build_ac("ac-search", &args->value[0], &ac);
    if (err.had) {
        summa_ac_free(&ac);
        return err;
    }
    SummaString            txt = args->value[1].value.string.value;
    SummaTrieScm__MatchVec vec = {0};
    SummaTrieStatus        st =
        summa_ac_search(&ac, (const uint8_t*)txt->value, txt->length, summa_trie_scm__collect_match, &vec);
    summa_ac_free(&ac);
    if (st != SUMMA_TRIE_OK || vec.oom) {
        free(vec.items);
        return summa_trie_scm__err("ac-search", vec.oom ? SUMMA_TRIE_ERR_OUT_OF_MEMORY : st);
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = vec.count; i > 0u; --i) {
        SummaSchemeValue alist = summa_make_scheme_unspecified();
        if (!summa_trie_scm__match_to_alist(&vec.items[i - 1u], txt->value, &alist)) {
            summa_scheme_value_free(&list);
            free(vec.items);
            return summa_trie_scm__err("ac-search", SUMMA_TRIE_ERR_OUT_OF_MEMORY);
        }
        list = summa_scheme_pair_make(alist, list);
    }
    free(vec.items);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_trie_scm_ac_contains_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("ac-contains? - expects (patterns text)");
    }
    SummaAhoCorasick ac;
    summa_ac_init(&ac);
    SummaSchemeError err = summa_trie_scm__build_ac("ac-contains?", &args->value[0], &ac);
    if (err.had) {
        summa_ac_free(&ac);
        return err;
    }
    SummaString     txt   = args->value[1].value.string.value;
    bool            found = false;
    SummaTrieStatus st    = summa_ac_contains(&ac, (const uint8_t*)txt->value, txt->length, &found);
    summa_ac_free(&ac);
    if (st != SUMMA_TRIE_OK) {
        return summa_trie_scm__err("ac-contains?", st);
    }
    *out = summa_make_scheme_boolean(found);
    return summa_success();
}

static SummaSchemeError summa_trie_scm_ac_count([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("ac-count - expects (patterns text)");
    }
    SummaAhoCorasick ac;
    summa_ac_init(&ac);
    SummaSchemeError err = summa_trie_scm__build_ac("ac-count", &args->value[0], &ac);
    if (err.had) {
        summa_ac_free(&ac);
        return err;
    }
    SummaString     txt   = args->value[1].value.string.value;
    size_t          count = 0u;
    SummaTrieStatus st    = summa_ac_count(&ac, (const uint8_t*)txt->value, txt->length, &count);
    summa_ac_free(&ac);
    if (st != SUMMA_TRIE_OK) {
        return summa_trie_scm__err("ac-count", st);
    }
    *out = summa_make_scheme_integer((int64_t)count);
    return summa_success();
}

static SummaSchemeError summa_trie_scm_ac_find_first([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("ac-find-first - expects (patterns text)");
    }
    SummaAhoCorasick ac;
    summa_ac_init(&ac);
    SummaSchemeError err = summa_trie_scm__build_ac("ac-find-first", &args->value[0], &ac);
    if (err.had) {
        summa_ac_free(&ac);
        return err;
    }
    SummaString     txt   = args->value[1].value.string.value;
    SummaAcMatch    m     = {0};
    bool            found = false;
    SummaTrieStatus st    = summa_ac_find_first(&ac, (const uint8_t*)txt->value, txt->length, &m, &found);
    summa_ac_free(&ac);
    if (st != SUMMA_TRIE_OK) {
        return summa_trie_scm__err("ac-find-first", st);
    }
    if (!found) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    if (!summa_trie_scm__match_to_alist(&m, txt->value, out)) {
        return summa_trie_scm__err("ac-find-first", SUMMA_TRIE_ERR_OUT_OF_MEMORY);
    }
    return summa_success();
}

bool summa_trie_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"trie-prefix-keys", summa_trie_scm_prefix_keys},
        {"trie-prefix-lookup", summa_trie_scm_prefix_lookup},
        {"trie-longest-prefix", summa_trie_scm_longest_prefix},
        {"trie-sort", summa_trie_scm_sort},
        {"ac-search", summa_trie_scm_ac_search},
        {"ac-contains?", summa_trie_scm_ac_contains_p},
        {"ac-count", summa_trie_scm_ac_count},
        {"ac-find-first", summa_trie_scm_ac_find_first},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_TRIE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TRIE_SCHEME_IMPLEMENTATION */
