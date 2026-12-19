#ifndef SUMMA_EXPR_SCHEME_H
#define SUMMA_EXPR_SCHEME_H

/*
 * summa/expr/expr_scheme.h — (summa expr) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   expr-eval, expr-valid?, expr-vars, expr-eval-batch
 *
 * Zero external dependencies. C23.
 * Define SUMMA_EXPR_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_EXPR_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/expr/expr.h>

bool summa_expr_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_EXPR_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_EXPR_SCHEME_IMPLEMENTATION
#ifndef SUMMA_EXPR_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_EXPR_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_expr_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static SummaSchemeError summa_expr_scm__err(const char* fn, SummaExprStatus st, const SummaExprError* err) {
    char msg[256];
    snprintf(msg,
             sizeof(msg),
             "%.48s - %.160s",
             fn,
             (err && err->message[0] != '\0') ? err->message : summa_expr_status_str(st));
    return summa_make_error(msg);
}

static SummaSchemeError
summa_expr_scm__populate_env(const char* fn, const SummaSchemeValue* alist, SummaExprEnv* env) {
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair) {
            return summa_make_error("expr - env alist entries must be (name . number) pairs");
        }
        const char* name = nullptr;
        if (entry->value.pair->car.type == SummaSchemeSymbolType && entry->value.pair->car.value.symbol.value) {
            name = entry->value.pair->car.value.symbol.value->value;
        } else if (entry->value.pair->car.type == SummaSchemeStringType && entry->value.pair->car.value.string.value) {
            name = entry->value.pair->car.value.string.value->value;
        } else {
            return summa_make_error("expr - env key must be symbol or string");
        }
        double val = 0.0;
        if (entry->value.pair->cdr.type == SummaSchemeFloatingType) {
            val = entry->value.pair->cdr.value.floating.value;
        } else if (entry->value.pair->cdr.type == SummaSchemeIntegerType) {
            val = (double)entry->value.pair->cdr.value.integer.value;
        } else {
            return summa_make_error("expr - env value must be a number");
        }
        SummaExprStatus st = summa_expr_env_set_var(env, name, val);
        if (st != SUMMA_EXPR_OK) {
            return summa_expr_scm__err(fn, st, nullptr);
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        return summa_make_error("expr - env must be a proper alist");
    }
    return summa_success();
}

static SummaSchemeError summa_expr_scm_eval([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("expr-eval - expects (string [vars-alist])");
    }
    SummaExprEnv e;
    summa_expr_env_init(&e);
    if (args->length == 2u) {
        SummaSchemeError perr = summa_expr_scm__populate_env("expr-eval", &args->value[1], &e);
        if (perr.had) {
            summa_expr_env_free(&e);
            return perr;
        }
    }
    SummaString     src = args->value[0].value.string.value;
    SummaExprError  err = {0};
    double          val = 0.0;
    SummaExprStatus st  = summa_expr_eval_cstr(src->value, &e, &val, &err);
    summa_expr_env_free(&e);
    if (st != SUMMA_EXPR_OK) {
        return summa_expr_scm__err("expr-eval", st, &err);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_expr_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("expr-valid? - expects (string)");
    }
    SummaString      src = args->value[0].value.string.value;
    SummaExprProgram prog;
    SummaExprStatus  st = summa_expr_compile(src->value, src->length, &prog, nullptr);
    summa_expr_program_free(&prog);
    *out = summa_make_scheme_boolean(st == SUMMA_EXPR_OK);
    return summa_success();
}

static SummaSchemeError summa_expr_scm_vars([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("expr-vars - expects (string)");
    }
    SummaString      src = args->value[0].value.string.value;
    SummaExprProgram prog;
    SummaExprError   err = {0};
    SummaExprStatus  st  = summa_expr_compile(src->value, src->length, &prog, &err);
    if (st != SUMMA_EXPR_OK) {
        return summa_expr_scm__err("expr-vars", st, &err);
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = summa_expr_program_var_count(&prog); i > 0u; --i) {
        const char*      name = summa_expr_program_var_name(&prog, i - 1u);
        SummaSchemeValue sv   = summa_make_scheme_unspecified();
        if (!summa_expr_scm__make_str(name, strlen(name), &sv)) {
            summa_scheme_value_free(&list);
            summa_expr_program_free(&prog);
            return summa_expr_scm__err("expr-vars", SUMMA_EXPR_ERR_OUT_OF_MEMORY, nullptr);
        }
        list = summa_scheme_pair_make(sv, list);
    }
    summa_expr_program_free(&prog);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_expr_scm_eval_batch([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("expr-eval-batch - expects (string env-list)");
    }
    SummaString      src = args->value[0].value.string.value;
    SummaExprProgram prog;
    SummaExprError   err = {0};
    SummaExprStatus  st  = summa_expr_compile(src->value, src->length, &prog, &err);
    if (st != SUMMA_EXPR_OK) {
        return summa_expr_scm__err("expr-eval-batch", st, &err);
    }

    size_t           n   = 0u;
    SummaSchemeValue cur = args->value[1];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        n += 1u;
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_expr_program_free(&prog);
        return summa_make_error("expr-eval-batch - env-list must be a proper list");
    }

    double* results = n > 0u ? (double*)malloc(n * sizeof(double)) : nullptr;
    if (n > 0u && !results) {
        summa_expr_program_free(&prog);
        return summa_expr_scm__err("expr-eval-batch", SUMMA_EXPR_ERR_OUT_OF_MEMORY, nullptr);
    }

    cur = args->value[1];
    for (size_t i = 0u; i < n; ++i) {
        SummaExprEnv e;
        summa_expr_env_init(&e);
        SummaSchemeError perr = summa_expr_scm__populate_env("expr-eval-batch", &cur.value.pair->car, &e);
        if (perr.had) {
            summa_expr_env_free(&e);
            free(results);
            summa_expr_program_free(&prog);
            return perr;
        }
        st = summa_expr_eval(&prog, &e, &results[i], &err);
        summa_expr_env_free(&e);
        if (st != SUMMA_EXPR_OK) {
            free(results);
            summa_expr_program_free(&prog);
            return summa_expr_scm__err("expr-eval-batch", st, &err);
        }
        cur = cur.value.pair->cdr;
    }

    summa_expr_program_free(&prog);
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = n; i > 0u; --i) {
        list = summa_scheme_pair_make(summa_make_scheme_floating(results[i - 1u]), list);
    }
    free(results);
    *out = list;
    return summa_success();
}

bool summa_expr_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"expr-eval", summa_expr_scm_eval},
        {"expr-valid?", summa_expr_scm_valid_p},
        {"expr-vars", summa_expr_scm_vars},
        {"expr-eval-batch", summa_expr_scm_eval_batch},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_EXPR_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_EXPR_SCHEME_IMPLEMENTATION */
