#ifndef SUMMA_RHEMA_H
#define SUMMA_RHEMA_H

/*
 * summa/rhema/rhema.h — stratified Datalog fact store with nested rollback transactions
 * No external dependencies. C23.
 *
 * Rhema holds ground facts and rules and answers queries over everything that
 * follows from them. It is the C23 core of the Common Lisp `exokomodo/rhema`.
 *
 * Facts, rules, and patterns are DRON lists (summa/dron):
 *
 *   fact      (edge a b)                         predicate symbol + scalar terms
 *   rule      ((path ?x ?z) (path ?x ?y) (edge ?y ?z))     head, then body
 *   negation  ((leaf ?x) (node ?x) (not (edge ?x ?_)))
 *   compare   ((rich ?p) (gold ?p ?n) (>= ?n 100))   = != < <= > >=
 *   pattern   (path a ?x)
 *
 * - A symbol starting with `?` is a variable; `?` and `?_` match anything and
 *   never bind.
 * - Terms are DRON scalars, equal only when type and value agree (1 is not
 *   1.0). Ordering comparisons hold between two numbers or two strings.
 * - Every named variable in a head, negation, or comparison must also occur in
 *   a positive body literal, and no predicate may depend on its own negation.
 *   Rules breaking either condition are rejected, so evaluation always ends.
 *
 * A store is not synchronized; share one between threads only under a lock.
 *
 * Define SUMMA_DRON_IMPLEMENTATION, SUMMA_HASH_MAP_IMPLEMENTATION, and
 * SUMMA_RHEMA_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <summa/dron/dron.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_RHEMA_MAX_ARITY 16u /* terms per fact, excluding the predicate */
#define SUMMA_RHEMA_MAX_BODY 32u  /* literals per rule body */
#define SUMMA_RHEMA_MAX_VARS 64u  /* distinct named variables per rule */

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaRhemaStatus {
    SUMMA_RHEMA_OK = 0,
    SUMMA_RHEMA_ERR_INVALID_ARG,
    SUMMA_RHEMA_ERR_SYNTAX,
    SUMMA_RHEMA_ERR_NOT_GROUND,
    SUMMA_RHEMA_ERR_UNSAFE_RULE,
    SUMMA_RHEMA_ERR_UNSTRATIFIABLE,
    SUMMA_RHEMA_ERR_LIMIT,
    SUMMA_RHEMA_ERR_NO_TRANSACTION,
    SUMMA_RHEMA_ERR_OUT_OF_MEMORY,
} SummaRhemaStatus;

typedef struct SummaRhema SummaRhema;

/* ── API ──────────────────────────────────────────────────────────────────── */

SummaRhema* summa_rhema_make(void); /* nullptr when out of memory */
void        summa_rhema_free(SummaRhema* r);
const char* summa_rhema_status_str(SummaRhemaStatus status);

/* Assert or retract a ground fact. `changed` (optional) reports whether the
 * set of asserted facts changed. Derived facts cannot be retracted. */
SummaRhemaStatus summa_rhema_assert(SummaRhema* r, const SummaDron* fact, bool* changed);
SummaRhemaStatus summa_rhema_assert_cstr(SummaRhema* r, const char* fact, bool* changed);
SummaRhemaStatus summa_rhema_retract(SummaRhema* r, const SummaDron* fact, bool* changed);
SummaRhemaStatus summa_rhema_retract_cstr(SummaRhema* r, const char* fact, bool* changed);

/* Add a `(head literal...)` rule. A rejected rule leaves the store unchanged. */
SummaRhemaStatus summa_rhema_add_rule(SummaRhema* r, const SummaDron* rule);
SummaRhemaStatus summa_rhema_add_rule_cstr(SummaRhema* r, const char* rule);

/* Collect every asserted or derived fact matching `pattern` into a DRON list,
 * in a fixed order (numbers, strings, then symbols, term by term). On success
 * the caller frees `*out` with summa_dron_free; on failure it is untouched. */
SummaRhemaStatus summa_rhema_query(SummaRhema* r, const SummaDron* pattern, SummaDron* out);
SummaRhemaStatus summa_rhema_query_cstr(SummaRhema* r, const char* pattern, SummaDron* out);

/* Transactions nest. Rollback undoes every fact and rule change since the
 * innermost begin; commit folds them into the enclosing transaction, if any. */
SummaRhemaStatus summa_rhema_begin(SummaRhema* r);
SummaRhemaStatus summa_rhema_commit(SummaRhema* r);
SummaRhemaStatus summa_rhema_rollback(SummaRhema* r);
size_t           summa_rhema_transaction_depth(const SummaRhema* r);

#endif /* SUMMA_RHEMA_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_RHEMA_IMPLEMENTATION
#ifndef SUMMA_RHEMA_IMPLEMENTATION_ONCE
#define SUMMA_RHEMA_IMPLEMENTATION_ONCE

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <summa/hash_map/hash_map.h>

/* A literal's terms are constant ids, or these when the high bit is set. */
#define SUMMA_RHEMA__VAR 0x80000000u
#define SUMMA_RHEMA__ANON 0xffffffffu
#define SUMMA_RHEMA__MAX_ID 0x7ffffffeu

typedef enum SummaRhema__Op {
    SUMMA_RHEMA__ATOM = 0,
    SUMMA_RHEMA__NOT,
    SUMMA_RHEMA__EQ,
    SUMMA_RHEMA__NE,
    SUMMA_RHEMA__LT,
    SUMMA_RHEMA__LE,
    SUMMA_RHEMA__GT,
    SUMMA_RHEMA__GE,
} SummaRhema__Op;

typedef struct SummaRhema__Literal {
    SummaRhema__Op op;
    uint32_t       count; /* predicate + arity */
    uint32_t       terms[SUMMA_RHEMA_MAX_ARITY + 1u];
} SummaRhema__Literal;

typedef struct SummaRhema__Rule {
    SummaRhema__Literal  head;
    SummaRhema__Literal* body; /* positive literals first */
    uint32_t             body_count;
    uint32_t             positive_count;
} SummaRhema__Rule;

typedef struct SummaRhema__Term {
    SummaDron value;
    uint32_t  first_fact; /* id + 1 of the newest fact with this predicate */
    uint32_t  stratum;
} SummaRhema__Term;

/* Facts are interned forever; `asserted` and `round` say whether one holds.
 * ponytail: retracted facts keep their storage, so a store churning through
 * unbounded distinct facts grows. Compact on commit at depth 0 if that bites. */
typedef struct SummaRhema__Fact {
    size_t   args; /* offset into SummaRhema.args */
    uint32_t count;
    uint32_t next;  /* id + 1 of the next fact with the same predicate */
    uint32_t round; /* evaluation round it became true in; 0 = not true */
    bool     asserted;
} SummaRhema__Fact;

typedef struct SummaRhema__Mark {
    size_t undo_count;
    size_t rule_count;
} SummaRhema__Mark;

struct SummaRhema {
    SummaRhema__Term* terms;
    size_t            term_count, term_cap;
    SummaRhema__Fact* facts;
    size_t            fact_count, fact_cap;
    uint32_t*         args;
    size_t            arg_count, arg_cap;
    SummaRhema__Rule* rules;
    size_t            rule_count, rule_cap;
    uint32_t*         undo; /* facts whose `asserted` flag was toggled */
    size_t            undo_count, undo_cap;
    SummaRhema__Mark* marks;
    size_t            mark_count, mark_cap;
    SummaHashMap      term_ids; /* DRON binary encoding -> id + 1 */
    SummaHashMap      fact_ids; /* term id array -> id + 1 */
    uint32_t          round;
    bool              dirty;
};

typedef struct SummaRhema__Vars {
    const SummaDronSlice* names[SUMMA_RHEMA_MAX_VARS];
    uint32_t              count;
} SummaRhema__Vars;

typedef struct SummaRhema__Env {
    uint32_t values[SUMMA_RHEMA_MAX_VARS]; /* term id + 1; 0 = unbound */
} SummaRhema__Env;

const char* summa_rhema_status_str(SummaRhemaStatus status) {
    switch (status) {
    case SUMMA_RHEMA_OK:
        return "ok";
    case SUMMA_RHEMA_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_RHEMA_ERR_SYNTAX:
        return "malformed fact, rule, or pattern";
    case SUMMA_RHEMA_ERR_NOT_GROUND:
        return "facts cannot contain variables";
    case SUMMA_RHEMA_ERR_UNSAFE_RULE:
        return "unsafe rule: a variable is not bound by a positive body literal";
    case SUMMA_RHEMA_ERR_UNSTRATIFIABLE:
        return "unstratifiable rule: a predicate depends on its own negation";
    case SUMMA_RHEMA_ERR_LIMIT:
        return "too many terms, literals, or variables";
    case SUMMA_RHEMA_ERR_NO_TRANSACTION:
        return "no active transaction";
    case SUMMA_RHEMA_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown status";
}

/* Returns `items` with room for `need` elements, or nullptr (original intact). */
static void* summa_rhema__reserve(void* items, size_t* cap, size_t need, size_t elem_size) {
    if (need <= *cap) {
        return items;
    }
    size_t grown = *cap == 0u ? 16u : *cap * 2u;
    while (grown < need) {
        grown *= 2u;
    }
    if (grown > SIZE_MAX / elem_size) {
        return nullptr;
    }
    void* resized = realloc(items, grown * elem_size);
    if (resized) {
        *cap = grown;
    }
    return resized;
}

/* ── Lifecycle ────────────────────────────────────────────────────────────── */

SummaRhema* summa_rhema_make(void) {
    SummaRhema* r = (SummaRhema*)calloc(1u, sizeof(SummaRhema));
    if (!r) {
        return nullptr;
    }
    r->term_ids = summa_hash_map_make_empty(0u);
    r->fact_ids = summa_hash_map_make_empty(0u);
    if (!r->term_ids || !r->fact_ids) {
        summa_rhema_free(r);
        return nullptr;
    }
    return r;
}

static void summa_rhema__truncate_rules(SummaRhema* r, size_t count) {
    while (r->rule_count > count) {
        free(r->rules[--r->rule_count].body);
    }
}

void summa_rhema_free(SummaRhema* r) {
    if (!r) {
        return;
    }
    for (size_t i = 0u; i < r->term_count; ++i) {
        summa_dron_free(&r->terms[i].value);
    }
    summa_rhema__truncate_rules(r, 0u);
    if (r->term_ids) {
        summa_hash_map_free(r->term_ids);
    }
    if (r->fact_ids) {
        summa_hash_map_free(r->fact_ids);
    }
    free(r->terms);
    free(r->facts);
    free(r->args);
    free(r->rules);
    free(r->undo);
    free(r->marks);
    free(r);
}

/* ── Interning ────────────────────────────────────────────────────────────── */

static SummaRhemaStatus summa_rhema__intern_term(SummaRhema* r, const SummaDron* value, uint32_t* out) {
    if (value->type == SummaDronList || value->type == SummaDronMap || value->type == SummaDronTagged) {
        return SUMMA_RHEMA_ERR_SYNTAX;
    }
    SummaDronBytesResult key = summa_dron_encode_binary(value);
    if (!key.ok) {
        return key.error.code == SummaDronErrAlloc ? SUMMA_RHEMA_ERR_OUT_OF_MEMORY : SUMMA_RHEMA_ERR_SYNTAX;
    }
    SummaRhemaStatus status = SUMMA_RHEMA_OK;
    void*            found  = nullptr;
    if (summa_hash_map_get_n(r->term_ids, key.buffer.data, key.buffer.len, &found)) {
        *out = (uint32_t)((uintptr_t)found - 1u);
    } else if (r->term_count >= SUMMA_RHEMA__MAX_ID) {
        status = SUMMA_RHEMA_ERR_LIMIT;
    } else {
        SummaRhema__Term* terms = (SummaRhema__Term*)summa_rhema__reserve(
            r->terms, &r->term_cap, r->term_count + 1u, sizeof(SummaRhema__Term));
        SummaDron copy = summa_dron_make_nil();
        if (terms) {
            r->terms = terms;
            copy     = summa_dron_clone(value); /* nil when out of memory */
        }
        if (!terms || copy.type != value->type) {
            status = SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
        } else {
            *out                      = (uint32_t)r->term_count;
            r->terms[r->term_count++] = (SummaRhema__Term){.value = copy};
            summa_hash_map_put_n(r->term_ids, key.buffer.data, key.buffer.len, (void*)(uintptr_t)r->term_count);
        }
    }
    summa_dron_buffer_free(&key.buffer);
    return status;
}

/* Returns id + 1, or 0 when the fact has never been seen. */
static uint32_t summa_rhema__find_fact(const SummaRhema* r, const uint32_t* terms, uint32_t count) {
    void* found = nullptr;
    return summa_hash_map_get_n(r->fact_ids, terms, count * sizeof(uint32_t), &found) ? (uint32_t)(uintptr_t)found
                                                                                      : 0u;
}

static SummaRhemaStatus summa_rhema__intern_fact(SummaRhema* r, const uint32_t* terms, uint32_t count, uint32_t* out) {
    const uint32_t found = summa_rhema__find_fact(r, terms, count);
    if (found != 0u) {
        *out = found - 1u;
        return SUMMA_RHEMA_OK;
    }
    if (r->fact_count >= SUMMA_RHEMA__MAX_ID) {
        return SUMMA_RHEMA_ERR_LIMIT;
    }
    uint32_t* args = (uint32_t*)summa_rhema__reserve(r->args, &r->arg_cap, r->arg_count + count, sizeof(uint32_t));
    if (!args) {
        return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
    }
    r->args = args;
    SummaRhema__Fact* facts =
        (SummaRhema__Fact*)summa_rhema__reserve(r->facts, &r->fact_cap, r->fact_count + 1u, sizeof(SummaRhema__Fact));
    if (!facts) {
        return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
    }
    r->facts = facts;

    memcpy(&r->args[r->arg_count], terms, count * sizeof(uint32_t));
    SummaRhema__Term* predicate = &r->terms[terms[0]];
    *out                        = (uint32_t)r->fact_count;
    r->facts[r->fact_count++]   = (SummaRhema__Fact){
        .args  = r->arg_count,
        .count = count,
        .next  = predicate->first_fact,
    };
    r->arg_count += count;
    predicate->first_fact = (uint32_t)r->fact_count;
    summa_hash_map_put_n(r->fact_ids, terms, count * sizeof(uint32_t), (void*)(uintptr_t)r->fact_count);
    return SUMMA_RHEMA_OK;
}

/* ── Compiling DRON into literals ─────────────────────────────────────────── */

static bool summa_rhema__symbol_is(const SummaDron* value, const char* name) {
    return value->type == SummaDronSymbol && value->as.slice.len == strlen(name) &&
           memcmp(value->as.slice.data, name, value->as.slice.len) == 0;
}

static bool summa_rhema__is_variable(const SummaDron* value) {
    return value->type == SummaDronSymbol && value->as.slice.len > 0u && value->as.slice.data[0] == '?';
}

static SummaRhemaStatus
summa_rhema__compile_variable(SummaRhema__Vars* vars, const SummaDronSlice* name, uint32_t* out) {
    if (name->len == 1u || (name->len == 2u && name->data[1] == '_')) {
        *out = SUMMA_RHEMA__ANON;
        return SUMMA_RHEMA_OK;
    }
    for (uint32_t i = 0u; i < vars->count; ++i) {
        if (vars->names[i]->len == name->len && memcmp(vars->names[i]->data, name->data, name->len) == 0) {
            *out = SUMMA_RHEMA__VAR | i;
            return SUMMA_RHEMA_OK;
        }
    }
    if (vars->count == SUMMA_RHEMA_MAX_VARS) {
        return SUMMA_RHEMA_ERR_LIMIT;
    }
    *out                       = SUMMA_RHEMA__VAR | vars->count;
    vars->names[vars->count++] = name;
    return SUMMA_RHEMA_OK;
}

/* Compiles `(predicate term...)` or a comparison. A null `vars` demands ground
 * terms. `vars` borrows the names inside `form`. */
static SummaRhemaStatus
summa_rhema__compile_atom(SummaRhema* r, const SummaDron* form, SummaRhema__Vars* vars, SummaRhema__Literal* out) {
    static const char* const COMPARISONS[] = {"=", "!=", "<", "<=", ">", ">="};
    if (form->type != SummaDronList || form->as.list.len == 0u) {
        return SUMMA_RHEMA_ERR_SYNTAX;
    }
    const SummaDron* items = form->as.list.items;
    const size_t     count = form->as.list.len;
    if (items[0].type != SummaDronSymbol || summa_rhema__is_variable(&items[0]) ||
        summa_rhema__symbol_is(&items[0], "not")) {
        return SUMMA_RHEMA_ERR_SYNTAX;
    }
    if (count > SUMMA_RHEMA_MAX_ARITY + 1u) {
        return SUMMA_RHEMA_ERR_LIMIT;
    }
    *out = (SummaRhema__Literal){.op = SUMMA_RHEMA__ATOM, .count = (uint32_t)count};
    for (size_t i = 0u; i < sizeof(COMPARISONS) / sizeof(COMPARISONS[0]); ++i) {
        if (summa_rhema__symbol_is(&items[0], COMPARISONS[i])) {
            out->op = (SummaRhema__Op)((size_t)SUMMA_RHEMA__EQ + i);
            if (count != 3u) {
                return SUMMA_RHEMA_ERR_SYNTAX;
            }
        }
    }
    for (size_t i = 0u; i < count; ++i) {
        SummaRhemaStatus status = SUMMA_RHEMA_OK;
        if (!summa_rhema__is_variable(&items[i])) {
            status = summa_rhema__intern_term(r, &items[i], &out->terms[i]);
        } else if (!vars) {
            status = SUMMA_RHEMA_ERR_NOT_GROUND;
        } else {
            status = summa_rhema__compile_variable(vars, &items[i].as.slice, &out->terms[i]);
        }
        if (status != SUMMA_RHEMA_OK) {
            return status;
        }
    }
    return SUMMA_RHEMA_OK;
}

/* Compiles an atom that must name a real predicate: a fact, head, or pattern. */
static SummaRhemaStatus
summa_rhema__compile_plain(SummaRhema* r, const SummaDron* form, SummaRhema__Vars* vars, SummaRhema__Literal* out) {
    const SummaRhemaStatus status = summa_rhema__compile_atom(r, form, vars, out);
    return status == SUMMA_RHEMA_OK && out->op != SUMMA_RHEMA__ATOM ? SUMMA_RHEMA_ERR_SYNTAX : status;
}

static SummaRhemaStatus summa_rhema__compile_body_literal(SummaRhema*          r,
                                                          const SummaDron*     form,
                                                          SummaRhema__Vars*    vars,
                                                          SummaRhema__Literal* out) {
    if (form->type == SummaDronList && form->as.list.len == 2u &&
        summa_rhema__symbol_is(&form->as.list.items[0], "not")) {
        const SummaRhemaStatus status = summa_rhema__compile_plain(r, &form->as.list.items[1], vars, out);
        out->op                       = SUMMA_RHEMA__NOT;
        return status;
    }
    return summa_rhema__compile_atom(r, form, vars, out);
}

/* Bit set of the named variables in `lit`; `*has_anon` reports wildcards. */
static uint64_t summa_rhema__variables(const SummaRhema__Literal* lit, bool* has_anon) {
    uint64_t mask = 0u;
    *has_anon     = false;
    for (uint32_t i = 0u; i < lit->count; ++i) {
        if (lit->terms[i] == SUMMA_RHEMA__ANON) {
            *has_anon = true;
        } else if (lit->terms[i] & SUMMA_RHEMA__VAR) {
            mask |= UINT64_C(1) << (lit->terms[i] & ~SUMMA_RHEMA__VAR);
        }
    }
    return mask;
}

static bool summa_rhema__is_safe(const SummaRhema__Rule* rule) {
    bool     has_anon = false;
    uint64_t bound    = 0u;
    for (uint32_t i = 0u; i < rule->positive_count; ++i) {
        bound |= summa_rhema__variables(&rule->body[i], &has_anon);
    }
    if ((summa_rhema__variables(&rule->head, &has_anon) & ~bound) != 0u || has_anon) {
        return false;
    }
    for (uint32_t i = rule->positive_count; i < rule->body_count; ++i) {
        const uint64_t used = summa_rhema__variables(&rule->body[i], &has_anon);
        if ((used & ~bound) != 0u || (has_anon && rule->body[i].op != SUMMA_RHEMA__NOT)) {
            return false;
        }
    }
    return true;
}

/* Assigns each predicate a stratum above everything it negates. Returns false
 * when a predicate depends on its own negation. */
static bool summa_rhema__stratify(SummaRhema* r, uint32_t* max_stratum) {
    for (size_t i = 0u; i < r->term_count; ++i) {
        r->terms[i].stratum = 0u;
    }
    *max_stratum = 0u;
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0u; i < r->rule_count; ++i) {
            const SummaRhema__Rule* rule = &r->rules[i];
            uint32_t*               head = &r->terms[rule->head.terms[0]].stratum;
            for (uint32_t b = 0u; b < rule->body_count; ++b) {
                const SummaRhema__Literal* lit = &rule->body[b];
                if (lit->op != SUMMA_RHEMA__ATOM && lit->op != SUMMA_RHEMA__NOT) {
                    continue;
                }
                const uint32_t needed = r->terms[lit->terms[0]].stratum + (lit->op == SUMMA_RHEMA__NOT ? 1u : 0u);
                if (*head < needed) {
                    if (needed > r->rule_count) {
                        return false; /* only a negative cycle climbs past one stratum per rule */
                    }
                    *head   = needed;
                    changed = true;
                }
            }
            if (*max_stratum < *head) {
                *max_stratum = *head;
            }
        }
    }
    return true;
}

/* ── Comparing terms ──────────────────────────────────────────────────────── */

static bool summa_rhema__is_number(const SummaDron* v) {
    return v->type == SummaDronInt || v->type == SummaDronFloat;
}

/* Unordered (NaN) numbers compare as neither less nor greater. */
static int summa_rhema__compare_numbers(const SummaDron* a, const SummaDron* b) {
    if (a->type == SummaDronInt && b->type == SummaDronInt) {
        return (a->as.integer > b->as.integer) - (a->as.integer < b->as.integer);
    }
    const double x = a->type == SummaDronInt ? (double)a->as.integer : a->as.floating;
    const double y = b->type == SummaDronInt ? (double)b->as.integer : b->as.floating;
    return (x > y) - (x < y);
}

static int summa_rhema__compare_slices(const SummaDronSlice* a, const SummaDronSlice* b) {
    const size_t shared = a->len < b->len ? a->len : b->len;
    const int    order  = shared == 0u ? 0 : memcmp(a->data, b->data, shared);
    return order != 0 ? order : (a->len > b->len) - (a->len < b->len);
}

static bool summa_rhema__comparison_holds(const SummaRhema* r, SummaRhema__Op op, uint32_t left, uint32_t right) {
    if (op == SUMMA_RHEMA__EQ || op == SUMMA_RHEMA__NE) {
        return (left == right) == (op == SUMMA_RHEMA__EQ);
    }
    const SummaDron* a     = &r->terms[left].value;
    const SummaDron* b     = &r->terms[right].value;
    int              order = 0;
    if (summa_rhema__is_number(a) && summa_rhema__is_number(b)) {
        if ((a->type == SummaDronFloat && a->as.floating != a->as.floating) ||
            (b->type == SummaDronFloat && b->as.floating != b->as.floating)) {
            return false;
        }
        order = summa_rhema__compare_numbers(a, b);
    } else if (a->type == SummaDronString && b->type == SummaDronString) {
        order = summa_rhema__compare_slices(&a->as.slice, &b->as.slice);
    } else {
        return false;
    }
    switch (op) {
    case SUMMA_RHEMA__LT:
        return order < 0;
    case SUMMA_RHEMA__LE:
        return order <= 0;
    case SUMMA_RHEMA__GT:
        return order > 0;
    default:
        return order >= 0;
    }
}

/* Total order for query results: by kind, then value. Integers and floats
 * share a kind but fall back to type and id, which only breaks ties. */
static int summa_rhema__order_terms(const SummaRhema* r, uint32_t left, uint32_t right) {
    if (left == right) {
        return 0;
    }
    const SummaDron* a     = &r->terms[left].value;
    const SummaDron* b     = &r->terms[right].value;
    int              order = 0;
    if (summa_rhema__is_number(a) && summa_rhema__is_number(b)) {
        order = summa_rhema__compare_numbers(a, b);
    } else if (a->type == b->type && a->type == SummaDronBool) {
        order = (int)a->as.boolean - (int)b->as.boolean;
    } else if (a->type == b->type && a->type != SummaDronNil) {
        order = summa_rhema__compare_slices(&a->as.slice, &b->as.slice);
    }
    if (order == 0) {
        order = (a->type > b->type) - (a->type < b->type);
    }
    return order != 0 ? order : (left > right) - (left < right);
}

/* ── Evaluation ───────────────────────────────────────────────────────────── */

/* Writes `lit` with bound variables substituted; false if any stay unbound. */
static bool summa_rhema__ground(const SummaRhema__Literal* lit, const SummaRhema__Env* env, uint32_t* out) {
    for (uint32_t i = 0u; i < lit->count; ++i) {
        out[i] = lit->terms[i];
        if (out[i] == SUMMA_RHEMA__ANON) {
            return false;
        }
        if (out[i] & SUMMA_RHEMA__VAR) {
            const uint32_t bound = env->values[out[i] & ~SUMMA_RHEMA__VAR];
            if (bound == 0u) {
                return false;
            }
            out[i] = bound - 1u;
        }
    }
    return true;
}

/* First fact (id + 1) that could match `lit`. A ground literal has at most one
 * candidate, found by hash; otherwise the candidates are the whole predicate.
 * ponytail: joins scan a predicate linearly. Index facts by their first
 * argument if large relations make that hurt. */
static uint32_t summa_rhema__first_candidate(const SummaRhema*          r,
                                             const SummaRhema__Literal* lit,
                                             const SummaRhema__Env*     env,
                                             bool*                      only) {
    uint32_t terms[SUMMA_RHEMA_MAX_ARITY + 1u];
    *only = summa_rhema__ground(lit, env, terms);
    return *only ? summa_rhema__find_fact(r, terms, lit->count) : r->terms[lit->terms[0]].first_fact;
}

/* Matches `lit` against a fact, extending `env`. The slots newly bound are
 * OR-ed into `*bound` even on failure; pass them to summa_rhema__unbind. */
static bool summa_rhema__match(const SummaRhema*          r,
                               const SummaRhema__Literal* lit,
                               const SummaRhema__Fact*    fact,
                               SummaRhema__Env*           env,
                               uint64_t*                  bound) {
    if (fact->count != lit->count) {
        return false;
    }
    const uint32_t* args = &r->args[fact->args];
    for (uint32_t i = 1u; i < lit->count; ++i) {
        const uint32_t term = lit->terms[i];
        if (term == SUMMA_RHEMA__ANON) {
            continue;
        }
        if (!(term & SUMMA_RHEMA__VAR)) {
            if (term != args[i]) {
                return false;
            }
            continue;
        }
        const uint32_t slot = term & ~SUMMA_RHEMA__VAR;
        if (env->values[slot] == 0u) {
            env->values[slot] = args[i] + 1u;
            *bound |= UINT64_C(1) << slot;
        } else if (env->values[slot] != args[i] + 1u) {
            return false;
        }
    }
    return true;
}

static void summa_rhema__unbind(SummaRhema__Env* env, const SummaRhema__Literal* lit, uint64_t bound) {
    for (uint32_t i = 1u; i < lit->count; ++i) {
        const uint32_t slot = lit->terms[i] & ~SUMMA_RHEMA__VAR;
        if (lit->terms[i] != SUMMA_RHEMA__ANON && (lit->terms[i] & SUMMA_RHEMA__VAR) &&
            (bound & (UINT64_C(1) << slot)) != 0u) {
            env->values[slot] = 0u;
        }
    }
}

static bool summa_rhema__exists(const SummaRhema* r, const SummaRhema__Literal* lit, SummaRhema__Env* env) {
    bool only = false;
    for (uint32_t f = summa_rhema__first_candidate(r, lit, env, &only); f != 0u;
         f          = only ? 0u : r->facts[f - 1u].next) {
        uint64_t   bound = 0u;
        const bool matched =
            r->facts[f - 1u].round != 0u && summa_rhema__match(r, lit, &r->facts[f - 1u], env, &bound);
        summa_rhema__unbind(env, lit, bound);
        if (matched) {
            return true;
        }
    }
    return false;
}

/* Checks the negations and comparisons, then records the head as true from the
 * next round on. */
static SummaRhemaStatus
summa_rhema__derive(SummaRhema* r, const SummaRhema__Rule* rule, SummaRhema__Env* env, bool* derived) {
    uint32_t terms[SUMMA_RHEMA_MAX_ARITY + 1u];
    for (uint32_t i = rule->positive_count; i < rule->body_count; ++i) {
        const SummaRhema__Literal* lit   = &rule->body[i];
        const bool                 holds = lit->op == SUMMA_RHEMA__NOT
                                               ? !summa_rhema__exists(r, lit, env)
                                               : summa_rhema__ground(lit, env, terms) &&
                                                     summa_rhema__comparison_holds(r, lit->op, terms[1], terms[2]);
        if (!holds) {
            return SUMMA_RHEMA_OK;
        }
    }
    (void)summa_rhema__ground(&rule->head, env, terms); /* total: the rule is safe */
    uint32_t               id     = 0u;
    const SummaRhemaStatus status = summa_rhema__intern_fact(r, terms, rule->head.count, &id);
    if (status == SUMMA_RHEMA_OK && r->facts[id].round == 0u) {
        r->facts[id].round = r->round + 1u;
        *derived           = true;
    }
    return status;
}

/* Joins the positive literals from `pos` on. Semi-naive: with `delta` set, that
 * literal reads only facts new this round and earlier ones only older facts, so
 * each combination is tried once. `delta` == positive_count reads everything. */
static SummaRhemaStatus summa_rhema__join(
    SummaRhema* r, const SummaRhema__Rule* rule, uint32_t pos, uint32_t delta, SummaRhema__Env* env, bool* derived) {
    if (pos == rule->positive_count) {
        return summa_rhema__derive(r, rule, env, derived);
    }
    const SummaRhema__Literal* lit      = &rule->body[pos];
    const bool                 is_delta = delta < rule->positive_count;
    const uint32_t             oldest   = is_delta && pos == delta ? r->round : 1u;
    const uint32_t             newest   = is_delta && pos < delta ? r->round - 1u : r->round;
    bool                       only     = false;
    for (uint32_t f = summa_rhema__first_candidate(r, lit, env, &only); f != 0u;
         f          = only ? 0u : r->facts[f - 1u].next) {
        const uint32_t round = r->facts[f - 1u].round;
        if (round < oldest || round > newest) {
            continue;
        }
        uint64_t         bound  = 0u;
        SummaRhemaStatus status = SUMMA_RHEMA_OK;
        if (summa_rhema__match(r, lit, &r->facts[f - 1u], env, &bound)) {
            status = summa_rhema__join(r, rule, pos + 1u, delta, env, derived);
        }
        summa_rhema__unbind(env, lit, bound);
        if (status != SUMMA_RHEMA_OK) {
            return status;
        }
    }
    return SUMMA_RHEMA_OK;
}

static SummaRhemaStatus summa_rhema__evaluate_stratum(SummaRhema* r, uint32_t stratum) {
    for (bool first = true, derived = true; derived; first = false) {
        derived = false;
        for (size_t i = 0u; i < r->rule_count; ++i) {
            const SummaRhema__Rule* rule = &r->rules[i];
            if (r->terms[rule->head.terms[0]].stratum != stratum) {
                continue;
            }
            const uint32_t begin = first ? rule->positive_count : 0u;
            const uint32_t end   = first ? rule->positive_count + 1u : rule->positive_count;
            for (uint32_t delta = begin; delta < end; ++delta) {
                SummaRhema__Env        env    = {0};
                const SummaRhemaStatus status = summa_rhema__join(r, rule, 0u, delta, &env, &derived);
                if (status != SUMMA_RHEMA_OK) {
                    return status;
                }
            }
        }
        if (derived) {
            r->round += 1u;
        }
    }
    return SUMMA_RHEMA_OK;
}

static SummaRhemaStatus summa_rhema__evaluate(SummaRhema* r) {
    if (!r->dirty) {
        return SUMMA_RHEMA_OK;
    }
    uint32_t max_stratum = 0u;
    if (!summa_rhema__stratify(r, &max_stratum)) {
        return SUMMA_RHEMA_ERR_UNSTRATIFIABLE; /* unreachable: add_rule rejects these */
    }
    for (size_t i = 0u; i < r->fact_count; ++i) {
        r->facts[i].round = r->facts[i].asserted ? 1u : 0u;
    }
    r->round = 1u;
    for (uint32_t s = 0u; s <= max_stratum; ++s) {
        const SummaRhemaStatus status = summa_rhema__evaluate_stratum(r, s);
        if (status != SUMMA_RHEMA_OK) {
            return status;
        }
    }
    r->dirty = false;
    return SUMMA_RHEMA_OK;
}

/* ── Facts & rules ────────────────────────────────────────────────────────── */

static SummaRhemaStatus summa_rhema__set_asserted(SummaRhema* r, const SummaDron* form, bool asserted, bool* changed) {
    if (changed) {
        *changed = false;
    }
    if (!r || !form) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    SummaRhema__Literal fact   = {0};
    uint32_t            id     = 0u;
    SummaRhemaStatus    status = summa_rhema__compile_plain(r, form, nullptr, &fact);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema__intern_fact(r, fact.terms, fact.count, &id);
    }
    if (status != SUMMA_RHEMA_OK || r->facts[id].asserted == asserted) {
        return status;
    }
    if (r->mark_count > 0u) {
        uint32_t* undo = (uint32_t*)summa_rhema__reserve(r->undo, &r->undo_cap, r->undo_count + 1u, sizeof(uint32_t));
        if (!undo) {
            return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
        }
        r->undo                  = undo;
        r->undo[r->undo_count++] = id;
    }
    r->facts[id].asserted = asserted;
    r->dirty              = true;
    if (changed) {
        *changed = true;
    }
    return SUMMA_RHEMA_OK;
}

SummaRhemaStatus summa_rhema_assert(SummaRhema* r, const SummaDron* fact, bool* changed) {
    return summa_rhema__set_asserted(r, fact, true, changed);
}

SummaRhemaStatus summa_rhema_retract(SummaRhema* r, const SummaDron* fact, bool* changed) {
    return summa_rhema__set_asserted(r, fact, false, changed);
}

static SummaRhemaStatus summa_rhema__compile_rule(SummaRhema* r, const SummaDron* form, SummaRhema__Rule* rule) {
    const SummaDron* items      = form->as.list.items;
    const uint32_t   body_count = rule->body_count;
    SummaRhema__Vars vars       = {0};
    SummaRhemaStatus status     = summa_rhema__compile_plain(r, &items[0], &vars, &rule->head);
    uint32_t         checks     = 0u;
    for (uint32_t i = 0u; i < body_count && status == SUMMA_RHEMA_OK; ++i) {
        SummaRhema__Literal lit = {0};
        status                  = summa_rhema__compile_body_literal(r, &items[i + 1u], &vars, &lit);
        /* Positive literals fill from the front, checks from the back. */
        rule->body[lit.op == SUMMA_RHEMA__ATOM ? rule->positive_count++ : body_count - ++checks] = lit;
    }
    if (status == SUMMA_RHEMA_OK && !summa_rhema__is_safe(rule)) {
        status = SUMMA_RHEMA_ERR_UNSAFE_RULE;
    }
    return status;
}

SummaRhemaStatus summa_rhema_add_rule(SummaRhema* r, const SummaDron* form) {
    if (!r || !form) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    if (form->type != SummaDronList || form->as.list.len == 0u) {
        return SUMMA_RHEMA_ERR_SYNTAX;
    }
    if (form->as.list.len > SUMMA_RHEMA_MAX_BODY + 1u) {
        return SUMMA_RHEMA_ERR_LIMIT;
    }
    SummaRhema__Rule* rules =
        (SummaRhema__Rule*)summa_rhema__reserve(r->rules, &r->rule_cap, r->rule_count + 1u, sizeof(SummaRhema__Rule));
    if (!rules) {
        return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
    }
    r->rules              = rules;
    SummaRhema__Rule rule = {.body_count = (uint32_t)(form->as.list.len - 1u)};
    if (rule.body_count > 0u) {
        rule.body = (SummaRhema__Literal*)calloc(rule.body_count, sizeof(SummaRhema__Literal));
        if (!rule.body) {
            return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
        }
    }
    const SummaRhemaStatus status = summa_rhema__compile_rule(r, form, &rule);
    if (status != SUMMA_RHEMA_OK) {
        free(rule.body);
        return status;
    }
    r->rules[r->rule_count++] = rule;
    uint32_t max_stratum      = 0u;
    if (!summa_rhema__stratify(r, &max_stratum)) {
        summa_rhema__truncate_rules(r, r->rule_count - 1u);
        return SUMMA_RHEMA_ERR_UNSTRATIFIABLE;
    }
    r->dirty = true;
    return SUMMA_RHEMA_OK;
}

/* ── Queries ──────────────────────────────────────────────────────────────── */

typedef struct SummaRhema__Hit {
    const SummaRhema* r;
    uint32_t          fact;
} SummaRhema__Hit;

static int summa_rhema__order_hits(const void* left, const void* right) {
    const SummaRhema__Hit*  a  = (const SummaRhema__Hit*)left;
    const SummaRhema__Hit*  b  = (const SummaRhema__Hit*)right;
    const SummaRhema__Fact* fa = &a->r->facts[a->fact];
    const SummaRhema__Fact* fb = &b->r->facts[b->fact];
    for (uint32_t i = 0u; i < fa->count && i < fb->count; ++i) {
        const int order = summa_rhema__order_terms(a->r, a->r->args[fa->args + i], b->r->args[fb->args + i]);
        if (order != 0) {
            return order;
        }
    }
    return (fa->count > fb->count) - (fa->count < fb->count);
}

/* Takes ownership of `item`, even on failure. */
static bool summa_rhema__push(SummaDron* list, SummaDron item) {
    if (summa_dron_list_push(list, item)) {
        return true;
    }
    summa_dron_free(&item);
    return false;
}

static bool summa_rhema__push_fact(const SummaRhema* r, uint32_t id, SummaDron* list) {
    const SummaRhema__Fact* fact = &r->facts[id];
    SummaDron               form = summa_dron_make_list();
    for (uint32_t i = 0u; i < fact->count; ++i) {
        const SummaDron* term = &r->terms[r->args[fact->args + i]].value;
        SummaDron        copy = summa_dron_clone(term); /* nil when out of memory */
        if (copy.type != term->type || !summa_rhema__push(&form, copy)) {
            summa_dron_free(&form);
            return false;
        }
    }
    return summa_rhema__push(list, form);
}

SummaRhemaStatus summa_rhema_query(SummaRhema* r, const SummaDron* pattern, SummaDron* out) {
    if (!r || !pattern || !out) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    SummaRhema__Vars    vars   = {0};
    SummaRhema__Literal lit    = {0};
    SummaRhemaStatus    status = summa_rhema__compile_plain(r, pattern, &vars, &lit);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema__evaluate(r);
    }
    if (status != SUMMA_RHEMA_OK) {
        return status;
    }

    SummaRhema__Env  env   = {0};
    SummaRhema__Hit* hits  = nullptr;
    size_t           count = 0u;
    size_t           cap   = 0u;
    bool             only  = false;
    for (uint32_t f = summa_rhema__first_candidate(r, &lit, &env, &only); f != 0u;
         f          = only ? 0u : r->facts[f - 1u].next) {
        uint64_t   bound = 0u;
        const bool matched =
            r->facts[f - 1u].round != 0u && summa_rhema__match(r, &lit, &r->facts[f - 1u], &env, &bound);
        summa_rhema__unbind(&env, &lit, bound);
        if (!matched) {
            continue;
        }
        SummaRhema__Hit* grown =
            (SummaRhema__Hit*)summa_rhema__reserve(hits, &cap, count + 1u, sizeof(SummaRhema__Hit));
        if (!grown) {
            free(hits);
            return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
        }
        hits          = grown;
        hits[count++] = (SummaRhema__Hit){.r = r, .fact = f - 1u};
    }
    if (count > 1u) {
        qsort(hits, count, sizeof(SummaRhema__Hit), summa_rhema__order_hits);
    }

    SummaDron list = summa_dron_make_list();
    for (size_t i = 0u; i < count && status == SUMMA_RHEMA_OK; ++i) {
        if (!summa_rhema__push_fact(r, hits[i].fact, &list)) {
            status = SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
        }
    }
    free(hits);
    if (status != SUMMA_RHEMA_OK) {
        summa_dron_free(&list);
        return status;
    }
    *out = list;
    return SUMMA_RHEMA_OK;
}

/* ── Text entry points ────────────────────────────────────────────────────── */

static SummaRhemaStatus summa_rhema__parse(const char* text, SummaDron* out) {
    if (!text) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    const SummaDronResult parsed = summa_dron_parse_cstr(text);
    if (!parsed.ok) {
        return parsed.error.code == SummaDronErrAlloc ? SUMMA_RHEMA_ERR_OUT_OF_MEMORY : SUMMA_RHEMA_ERR_SYNTAX;
    }
    *out = parsed.value;
    return SUMMA_RHEMA_OK;
}

SummaRhemaStatus summa_rhema_assert_cstr(SummaRhema* r, const char* fact, bool* changed) {
    SummaDron        form   = summa_dron_make_nil();
    SummaRhemaStatus status = summa_rhema__parse(fact, &form);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_assert(r, &form, changed);
    }
    summa_dron_free(&form);
    return status;
}

SummaRhemaStatus summa_rhema_retract_cstr(SummaRhema* r, const char* fact, bool* changed) {
    SummaDron        form   = summa_dron_make_nil();
    SummaRhemaStatus status = summa_rhema__parse(fact, &form);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_retract(r, &form, changed);
    }
    summa_dron_free(&form);
    return status;
}

SummaRhemaStatus summa_rhema_add_rule_cstr(SummaRhema* r, const char* rule) {
    SummaDron        form   = summa_dron_make_nil();
    SummaRhemaStatus status = summa_rhema__parse(rule, &form);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_add_rule(r, &form);
    }
    summa_dron_free(&form);
    return status;
}

SummaRhemaStatus summa_rhema_query_cstr(SummaRhema* r, const char* pattern, SummaDron* out) {
    SummaDron        form   = summa_dron_make_nil();
    SummaRhemaStatus status = summa_rhema__parse(pattern, &form);
    if (status == SUMMA_RHEMA_OK) {
        status = summa_rhema_query(r, &form, out);
    }
    summa_dron_free(&form);
    return status;
}

/* ── Transactions ─────────────────────────────────────────────────────────── */

SummaRhemaStatus summa_rhema_begin(SummaRhema* r) {
    if (!r) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    SummaRhema__Mark* marks =
        (SummaRhema__Mark*)summa_rhema__reserve(r->marks, &r->mark_cap, r->mark_count + 1u, sizeof(SummaRhema__Mark));
    if (!marks) {
        return SUMMA_RHEMA_ERR_OUT_OF_MEMORY;
    }
    r->marks                  = marks;
    r->marks[r->mark_count++] = (SummaRhema__Mark){.undo_count = r->undo_count, .rule_count = r->rule_count};
    return SUMMA_RHEMA_OK;
}

SummaRhemaStatus summa_rhema_commit(SummaRhema* r) {
    if (!r) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    if (r->mark_count == 0u) {
        return SUMMA_RHEMA_ERR_NO_TRANSACTION;
    }
    r->mark_count -= 1u;
    if (r->mark_count == 0u) {
        r->undo_count = 0u;
    }
    return SUMMA_RHEMA_OK;
}

SummaRhemaStatus summa_rhema_rollback(SummaRhema* r) {
    if (!r) {
        return SUMMA_RHEMA_ERR_INVALID_ARG;
    }
    if (r->mark_count == 0u) {
        return SUMMA_RHEMA_ERR_NO_TRANSACTION;
    }
    const SummaRhema__Mark mark = r->marks[--r->mark_count];
    while (r->undo_count > mark.undo_count) {
        SummaRhema__Fact* fact = &r->facts[r->undo[--r->undo_count]];
        fact->asserted         = !fact->asserted;
    }
    summa_rhema__truncate_rules(r, mark.rule_count);
    r->dirty = true;
    return SUMMA_RHEMA_OK;
}

size_t summa_rhema_transaction_depth(const SummaRhema* r) {
    return r ? r->mark_count : 0u;
}

#endif /* SUMMA_RHEMA_IMPLEMENTATION_ONCE */
#endif /* SUMMA_RHEMA_IMPLEMENTATION */
