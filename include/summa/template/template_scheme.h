#ifndef SUMMA_TEMPLATE_SCHEME_H
#define SUMMA_TEMPLATE_SCHEME_H

/*
 * summa/template/template_scheme.h — (summa template) R7RS Scheme bindings.
 *
 * Exposes:
 *   template-render, template-valid?, template-escape-html
 *
 * Zero external dependencies. C23.
 * Define SUMMA_TEMPLATE_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/template/template.h>

bool summa_tpl_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_TEMPLATE_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

static bool summa_tpl_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_tpl_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_tpl_scm__is_string_alist(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* e = &cur.value.pair->car;
        if (e->type != SummaSchemePairType || !e->value.pair || e->value.pair->car.type != SummaSchemeStringType ||
            !e->value.pair->car.value.string.value) {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool summa_tpl_scm__from_scheme(const SummaSchemeValue* sv, SummaTplValue* out, size_t depth) {
    *out = summa_tpl_null();
    if (!sv || depth > SUMMA_TPL_DEFAULT_MAX_DEPTH) {
        return false;
    }
    switch (sv->type) {
    case SummaSchemeNullType:
        *out = summa_tpl_map();
        return true;
    case SummaSchemeSymbolType:
        if (summa_tpl_scm__is_sym(sv, "null")) {
            *out = summa_tpl_null();
            return true;
        }
        return false;
    case SummaSchemeBooleanType:
        *out = summa_tpl_bool(sv->value.boolean.value);
        return true;
    case SummaSchemeIntegerType:
        *out = summa_tpl_int(sv->value.integer.value);
        return true;
    case SummaSchemeFloatingType:
        *out = summa_tpl_float(sv->value.floating.value);
        return true;
    case SummaSchemeStringType:
        if (!sv->value.string.value) {
            return false;
        }
        *out = summa_tpl_string(sv->value.string.value->value, sv->value.string.value->length);
        return true;
    case SummaSchemeVectorType: {
        SummaList vec = sv->value.vector.value;
        if (!vec) {
            return false;
        }
        SummaTplValue list = summa_tpl_list();
        for (size_t i = 0u; i < vec->length; ++i) {
            SummaTplValue item = summa_tpl_null();
            if (!summa_tpl_scm__from_scheme(&vec->value[i], &item, depth + 1u) || !summa_tpl_list_push(&list, item)) {
                summa_tpl_value_free(&item);
                summa_tpl_value_free(&list);
                return false;
            }
        }
        *out = list;
        return true;
    }
    case SummaSchemePairType: {
        if (summa_tpl_scm__is_string_alist(sv)) {
            SummaTplValue    map = summa_tpl_map();
            SummaSchemeValue cur = *sv;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* kv = &cur.value.pair->car;
                SummaString             ks = kv->value.pair->car.value.string.value;
                SummaTplValue           vv = summa_tpl_null();
                if (!summa_tpl_scm__from_scheme(&kv->value.pair->cdr, &vv, depth + 1u) ||
                    !summa_tpl_map_set(&map, ks->value, ks->length, vv)) {
                    summa_tpl_value_free(&vv);
                    summa_tpl_value_free(&map);
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = map;
            return true;
        }
        SummaTplValue    list = summa_tpl_list();
        SummaSchemeValue cur  = *sv;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaTplValue item = summa_tpl_null();
            if (!summa_tpl_scm__from_scheme(&cur.value.pair->car, &item, depth + 1u) ||
                !summa_tpl_list_push(&list, item)) {
                summa_tpl_value_free(&item);
                summa_tpl_value_free(&list);
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            summa_tpl_value_free(&list);
            return false;
        }
        *out = list;
        return true;
    }
    default:
        return false;
    }
}

static bool summa_tpl_scm__parse_opts(const SummaSchemeValue* v,
                                      SummaTplCompileOptions* copts,
                                      SummaTplRenderOptions*  ropts,
                                      SummaTplPartials*       partials,
                                      SummaTplErrorInfo*      err_info) {
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            return false;
        }
        const SummaSchemeValue* k   = &kv->value.pair->car;
        const SummaSchemeValue* val = &kv->value.pair->cdr;
        if (val->type == SummaSchemeBooleanType) {
            bool b = val->value.boolean.value;
            if (summa_tpl_scm__is_sym(k, "auto-escape?")) {
                ropts->auto_escape = b;
            } else if (summa_tpl_scm__is_sym(k, "strict-vars?")) {
                ropts->strict_vars = b;
            } else if (summa_tpl_scm__is_sym(k, "strip-standalone?")) {
                copts->strip_standalone = b;
            }
        } else if (summa_tpl_scm__is_sym(k, "partials")) {
            if (val->type == SummaSchemeNullType) {
                /* Empty partials list is valid. */
            } else if (!summa_tpl_scm__is_string_alist(val)) {
                return false;
            } else {
                SummaSchemeValue pcur = *val;
                while (pcur.type == SummaSchemePairType && pcur.value.pair) {
                    const SummaSchemeValue* pe = &pcur.value.pair->car;
                    SummaString             pn = pe->value.pair->car.value.string.value;
                    if (pe->value.pair->cdr.type != SummaSchemeStringType || !pe->value.pair->cdr.value.string.value) {
                        return false;
                    }
                    SummaString   ps  = pe->value.pair->cdr.value.string.value;
                    SummaTplError per = summa_tpl_partials_add(
                        partials, pn->value, pn->length, ps->value, ps->length, copts, err_info);
                    if (per != SUMMA_TPL_OK) {
                        return false;
                    }
                    pcur = pcur.value.pair->cdr;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static SummaSchemeError summa_tpl_scm_render([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("template-render - expects (template-string data [opts])");
    }
    SummaTplCompileOptions copts = summa_tpl_compile_options_default();
    SummaTplRenderOptions  ropts = summa_tpl_render_options_default();
    SummaTplPartials       partials;
    SummaTplErrorInfo      ei = {0};
    summa_tpl_partials_init(&partials);

    if (args->length == 3u && !summa_tpl_scm__parse_opts(&args->value[2], &copts, &ropts, &partials, &ei)) {
        summa_tpl_partials_free(&partials);
        if (ei.message[0]) {
            char msg[256];
            snprintf(msg, sizeof(msg), "template-render (%zu:%zu) - %s", ei.line, ei.col, ei.message);
            return summa_make_error(msg);
        }
        return summa_make_error("template-render - invalid opts alist");
    }
    ropts.partials = &partials;

    SummaTplValue root = summa_tpl_null();
    if (!summa_tpl_scm__from_scheme(&args->value[1], &root, 0u)) {
        summa_tpl_partials_free(&partials);
        return summa_make_error("template-render - unsupported Scheme data value");
    }

    SummaString    tpl_s = args->value[0].value.string.value;
    SummaTplBuffer buf   = {0};
    SummaTplError  err   = summa_tpl_render_str(tpl_s->value, tpl_s->length, &root, &copts, &ropts, &buf, &ei);
    summa_tpl_value_free(&root);
    summa_tpl_partials_free(&partials);
    if (err != SUMMA_TPL_OK) {
        char msg[256];
        snprintf(msg,
                 sizeof(msg),
                 "template-render (%zu:%zu) - %s",
                 ei.line,
                 ei.col,
                 ei.message[0] ? ei.message : summa_tpl_error_str(err));
        return summa_make_error(msg);
    }

    bool ok = summa_tpl_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_tpl_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("template-render - out of memory");
}

static SummaSchemeError summa_tpl_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("template-valid? - expects 1 argument");
    }
    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString s   = args->value[0].value.string.value;
    SummaTpl*   tpl = nullptr;
    bool        ok  = summa_tpl_compile(s->value, s->length, nullptr, &tpl, nullptr) == SUMMA_TPL_OK;
    summa_tpl_free(tpl);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_tpl_scm_escape_html([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("template-escape-html - expects (string)");
    }
    SummaString    s   = args->value[0].value.string.value;
    SummaTplBuffer buf = {0};
    if (!summa_tpl_escape_html(s->value, s->length, &buf)) {
        summa_tpl_buffer_free(&buf);
        return summa_make_error("template-escape-html - out of memory");
    }
    bool ok = summa_tpl_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_tpl_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("template-escape-html - out of memory");
}

bool summa_tpl_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"template-render", summa_tpl_scm_render},
        {"template-valid?", summa_tpl_scm_valid_p},
        {"template-escape-html", summa_tpl_scm_escape_html},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION */
