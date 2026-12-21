#ifndef SUMMA_RHEMA_SCHEME_H
#define SUMMA_RHEMA_SCHEME_H

/*
 * summa/rhema/rhema_scheme.h — (summa rhema) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   (rhema-query facts rules pattern) -> list of matching facts
 *
 * Facts and rules are ordinary lists, so speculative reasoning is just a query
 * over a different list; there is no store handle to manage or roll back.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_DRON_IMPLEMENTATION, SUMMA_HASH_MAP_IMPLEMENTATION,
 * SUMMA_RHEMA_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_RHEMA_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/rhema/rhema.h>

bool summa_rhema_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_RHEMA_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_RHEMA_SCHEME_IMPLEMENTATION
#ifndef SUMMA_RHEMA_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_RHEMA_SCHEME_IMPLEMENTATION_ONCE

#include <stdint.h>

/* The deepest valid form is a rule: rule > (not ...) > atom > term. */
#define SUMMA_RHEMA_SCM__MAX_DEPTH 4u
/* No valid form is longer than a rule or an atom, so this also stops at
 * circular lists. */
#define SUMMA_RHEMA_SCM__MAX_LENGTH (SUMMA_RHEMA_MAX_BODY + 1u)
static_assert(SUMMA_RHEMA_MAX_ARITY <= SUMMA_RHEMA_MAX_BODY, "an atom must fit SUMMA_RHEMA_SCM__MAX_LENGTH");

static SummaRhemaStatus summa_rhema_scm__to_dron(const SummaSchemeValue* v, size_t depth, SummaDron* out) {
    switch (v->type) {
    case SummaSchemeBooleanType:
        *out = summa_dron_make_bool(v->value.boolean.value);
        return SUMMA_RHEMA_OK;
    case SummaSchemeIntegerType:
        *out = summa_dron_make_int(v->value.integer.value);
        return SUMMA_RHEMA_OK;
    case SummaSchemeFloatingType:
        *out = summa_dron_make_float(v->value.floating.value);
        return SUMMA_RHEMA_OK;
    case SummaSchemeStringType:
        *out = summa_dron_make_string_len(v->value.string.value->value, v->value.string.value->length);
        return out->type == SummaDronString ? SUMMA_RHEMA_OK : SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
    case SummaSchemeSymbolType:
        *out = summa_dron_make_symbol_len(v->value.symbol.value->value, v->value.symbol.value->length);
        return out->type == SummaDronSymbol ? SUMMA_RHEMA_OK : SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
    case SummaSchemeNullType:
    case SummaSchemePairType:
        break;
    default:
        return SUMMA_RHEMA_ERR_SYNTAX;
    }
    if (depth == SUMMA_RHEMA_SCM__MAX_DEPTH) {
        return SUMMA_RHEMA_ERR_SYNTAX;
    }

    SummaDron        list   = summa_dron_make_list();
    SummaRhemaStatus status = SUMMA_RHEMA_OK;
    while (v->type == SummaSchemePairType && status == SUMMA_RHEMA_OK) {
        SummaDron item = summa_dron_make_nil();
        status         = list.as.list.len == SUMMA_RHEMA_SCM__MAX_LENGTH
                             ? SUMMA_RHEMA_ERR_LIMIT
                             : summa_rhema_scm__to_dron(&v->value.pair->car, depth + 1u, &item);
        if (status == SUMMA_RHEMA_OK && !summa_dron_list_push(&list, item)) {
            summa_dron_free(&item);
            status = SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
        }
        v = &v->value.pair->cdr;
    }
    if (status == SUMMA_RHEMA_OK && v->type != SummaSchemeNullType) {
        status = SUMMA_RHEMA_ERR_SYNTAX;
    }
    if (status != SUMMA_RHEMA_OK) {
        summa_dron_free(&list);
        return status;
    }
    *out = list;
    return SUMMA_RHEMA_OK;
}

/* Converts query results, which only hold what summa_rhema_scm__to_dron made. */
static SummaSchemeValue summa_rhema_scm__from_dron(const SummaDron* v) {
    switch (v->type) {
    case SummaDronBool:
        return summa_make_scheme_boolean(v->as.boolean);
    case SummaDronInt:
        return summa_make_scheme_integer(v->as.integer);
    case SummaDronFloat:
        return summa_make_scheme_floating(v->as.floating);
    case SummaDronString:
        return (SummaSchemeValue){
            .type         = SummaSchemeStringType,
            .value.string = {.value = summa_scheme_string_make_n(v->as.slice.data, v->as.slice.len)}};
    case SummaDronSymbol:
        return summa_make_scheme_symbol(v->as.slice.data);
    case SummaDronList: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = v->as.list.len; i > 0u; --i) {
            list = summa_scheme_pair_make(summa_rhema_scm__from_dron(&v->as.list.items[i - 1u]), list);
        }
        return list;
    }
    default:
        return summa_make_scheme_unspecified();
    }
}

/* Feeds each element of a proper list to the store as a fact or a rule. */
static SummaRhemaStatus summa_rhema_scm__load(SummaRhema* r, const SummaSchemeValue* list, bool rules) {
    const SummaSchemeValue* slow = list;
    for (bool odd = false; list->type == SummaSchemePairType; odd = !odd) {
        SummaDron        form   = summa_dron_make_nil();
        SummaRhemaStatus status = summa_rhema_scm__to_dron(&list->value.pair->car, 0u, &form);
        if (status == SUMMA_RHEMA_OK) {
            status = rules ? summa_rhema_add_rule(r, &form) : summa_rhema_assert(r, &form, nullptr);
        }
        summa_dron_free(&form);
        if (status != SUMMA_RHEMA_OK) {
            return status;
        }
        list = &list->value.pair->cdr;
        if (odd) {
            slow = &slow->value.pair->cdr;
        }
        if (list->type == SummaSchemePairType && slow->type == SummaSchemePairType &&
            list->value.pair == slow->value.pair) {
            return SUMMA_RHEMA_ERR_SYNTAX; /* circular */
        }
    }
    return list->type == SummaSchemeNullType ? SUMMA_RHEMA_OK : SUMMA_RHEMA_ERR_SYNTAX;
}

static SummaSchemeError summa_rhema_scm_query([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 3u) {
        return summa_make_error("rhema-query - expects (facts rules pattern)");
    }
    SummaRhema* r = summa_rhema_make();
    if (!r) {
        return summa_make_error(summa_rhema_status_str(SUMMA_RHEMA_ERR_OUT_OF_MEMORY));
    }
    SummaDron        pattern = summa_dron_make_nil();
    SummaDron        facts   = summa_dron_make_nil();
    SummaRhemaStatus status  = summa_rhema_scm__load(r, &args->value[0], false);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_scm__load(r, &args->value[1], true);
    }
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_scm__to_dron(&args->value[2], 0u, &pattern);
    }
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_query(r, &pattern, &facts);
    }
    if (status == SUMMA_RHEMA_OK) {
        *out = summa_rhema_scm__from_dron(&facts);
    }
    summa_dron_free(&facts);
    summa_dron_free(&pattern);
    summa_rhema_free(r);
    return status == SUMMA_RHEMA_OK ? summa_success() : summa_make_error(summa_rhema_status_str(status));
}

bool summa_rhema_scheme_register(SummaSchemeEnvironment env) {
    return env && !summa_scheme_environment_define_native(env, "rhema-query", summa_rhema_scm_query, nullptr).had;
}

#endif /* SUMMA_RHEMA_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_RHEMA_SCHEME_IMPLEMENTATION */
