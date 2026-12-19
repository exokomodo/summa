#ifndef SUMMA_INI_SCHEME_H
#define SUMMA_INI_SCHEME_H

/*
 * summa/ini/ini_scheme.h — (summa ini) R7RS Scheme bindings.
 *
 * Pure functional representation:
 *   INI doc   <-> (("section" . (("key" . "val") ...)) ...)  (root section is "")
 *   .env doc  <-> (("KEY" . "VAL") ...)
 *
 * Exposes:
 *   ini-parse, ini-write, ini-get, dotenv-parse, dotenv-write, ini-expand
 *
 * Zero external dependencies. C23.
 * Define SUMMA_INI_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_INI_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/ini/ini.h>

bool summa_ini_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_INI_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_INI_SCHEME_IMPLEMENTATION
#ifndef SUMMA_INI_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_INI_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_ini_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_ini_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static SummaSchemeError summa_ini_scm__err(const char* fn, const SummaIniError* err, SummaIniStatus st) {
    char msg[256];
    if (err && err->message[0] != '\0') {
        snprintf(msg, sizeof(msg), "%s (line %zu): %.128s", fn, err->line, err->message);
    } else {
        snprintf(msg, sizeof(msg), "%s - %.128s", fn, summa_ini_status_str(st));
    }
    return summa_make_error(msg);
}

typedef struct SummaIniScmEnvCtx {
    const SummaSchemeValue* alist;
} SummaIniScmEnvCtx;

static const char* summa_ini_scm__env_lookup(const char* name, size_t name_len, void* userdata) {
    const SummaIniScmEnvCtx* ctx = (const SummaIniScmEnvCtx*)userdata;
    if (!ctx || !ctx->alist) {
        return nullptr;
    }
    SummaSchemeValue cur = *ctx->alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* pair = &cur.value.pair->car;
        if (pair->type == SummaSchemePairType && pair->value.pair &&
            pair->value.pair->car.type == SummaSchemeStringType && pair->value.pair->car.value.string.value &&
            pair->value.pair->cdr.type == SummaSchemeStringType && pair->value.pair->cdr.value.string.value) {
            SummaString k = pair->value.pair->car.value.string.value;
            if (k->length == name_len && (name_len == 0u || memcmp(k->value, name, name_len) == 0)) {
                return pair->value.pair->cdr.value.string.value->value;
            }
        }
        cur = cur.value.pair->cdr;
    }
    return nullptr;
}

static bool summa_ini_scm__doc_to_alist(const SummaIniDoc* doc, SummaSchemeValue* out) {
    SummaSchemeValue sections = summa_make_scheme_null();
    for (size_t s = doc->count; s > 0u; --s) {
        const SummaIniSection* sec     = &doc->sections[s - 1u];
        SummaSchemeValue       entries = summa_make_scheme_null();
        for (size_t e = sec->count; e > 0u; --e) {
            const SummaIniEntry* ent = &sec->entries[e - 1u];
            SummaSchemeValue     kv  = summa_make_scheme_unspecified();
            SummaSchemeValue     vv  = summa_make_scheme_unspecified();
            if (!summa_ini_scm__make_str(ent->key, ent->key_len, &kv) ||
                !summa_ini_scm__make_str(ent->value, ent->value_len, &vv)) {
                summa_scheme_value_free(&kv);
                summa_scheme_value_free(&vv);
                summa_scheme_value_free(&entries);
                summa_scheme_value_free(&sections);
                return false;
            }
            entries = summa_scheme_pair_make(summa_scheme_pair_make(kv, vv), entries);
        }
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_ini_scm__make_str(sec->name, sec->name_len, &sv)) {
            summa_scheme_value_free(&entries);
            summa_scheme_value_free(&sections);
            return false;
        }
        sections = summa_scheme_pair_make(summa_scheme_pair_make(sv, entries), sections);
    }
    *out = sections;
    return true;
}

static bool summa_ini_scm__doc_to_flat_alist(const SummaIniDoc* doc, SummaSchemeValue* out) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t s = doc->count; s > 0u; --s) {
        const SummaIniSection* sec = &doc->sections[s - 1u];
        for (size_t e = sec->count; e > 0u; --e) {
            const SummaIniEntry* ent = &sec->entries[e - 1u];
            SummaSchemeValue     kv  = summa_make_scheme_unspecified();
            SummaSchemeValue     vv  = summa_make_scheme_unspecified();
            if (!summa_ini_scm__make_str(ent->key, ent->key_len, &kv) ||
                !summa_ini_scm__make_str(ent->value, ent->value_len, &vv)) {
                summa_scheme_value_free(&kv);
                summa_scheme_value_free(&vv);
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(summa_scheme_pair_make(kv, vv), list);
        }
    }
    *out = list;
    return true;
}

static bool summa_ini_scm__alist_to_doc(const SummaSchemeValue* alist, SummaIniDoc* doc, const char** out_err) {
    summa_ini_init(doc, false);
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* sec_pair = &cur.value.pair->car;
        if (sec_pair->type != SummaSchemePairType || !sec_pair->value.pair ||
            sec_pair->value.pair->car.type != SummaSchemeStringType || !sec_pair->value.pair->car.value.string.value) {
            summa_ini_free(doc);
            *out_err = "section entry must be (\"name\" . ((key . val) ...))";
            return false;
        }
        const char*      sname = sec_pair->value.pair->car.value.string.value->value;
        SummaSchemeValue ents  = sec_pair->value.pair->cdr;
        while (ents.type == SummaSchemePairType && ents.value.pair) {
            const SummaSchemeValue* kv = &ents.value.pair->car;
            if (kv->type != SummaSchemePairType || !kv->value.pair ||
                kv->value.pair->car.type != SummaSchemeStringType || !kv->value.pair->car.value.string.value ||
                kv->value.pair->cdr.type != SummaSchemeStringType || !kv->value.pair->cdr.value.string.value) {
                summa_ini_free(doc);
                *out_err = "entry must be (\"key\" . \"value\")";
                return false;
            }
            SummaString ks = kv->value.pair->car.value.string.value;
            SummaString vs = kv->value.pair->cdr.value.string.value;
            if (summa_ini_append(doc, sname, ks->value, vs->value, vs->length) != SUMMA_INI_OK) {
                summa_ini_free(doc);
                *out_err = "out of memory";
                return false;
            }
            ents = ents.value.pair->cdr;
        }
        if (ents.type != SummaSchemeNullType) {
            summa_ini_free(doc);
            *out_err = "section entries must be a proper list";
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_ini_free(doc);
        *out_err = "sections must be a proper list";
        return false;
    }
    return true;
}

static bool summa_ini_scm__flat_alist_to_doc(const SummaSchemeValue* alist, SummaIniDoc* doc, const char** out_err) {
    summa_ini_init(doc, false);
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair || kv->value.pair->car.type != SummaSchemeStringType ||
            !kv->value.pair->car.value.string.value || kv->value.pair->cdr.type != SummaSchemeStringType ||
            !kv->value.pair->cdr.value.string.value) {
            summa_ini_free(doc);
            *out_err = "entry must be (\"KEY\" . \"VAL\")";
            return false;
        }
        SummaString ks = kv->value.pair->car.value.string.value;
        SummaString vs = kv->value.pair->cdr.value.string.value;
        if (summa_ini_append(doc, "", ks->value, vs->value, vs->length) != SUMMA_INI_OK) {
            summa_ini_free(doc);
            *out_err = "out of memory";
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_ini_free(doc);
        *out_err = "env entries must be a proper list";
        return false;
    }
    return true;
}

static bool summa_ini_scm__validate_env_alist(const SummaSchemeValue* v) {
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair || kv->value.pair->car.type != SummaSchemeStringType ||
            kv->value.pair->cdr.type != SummaSchemeStringType) {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_ini_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("ini-parse - expects (str [opts-alist])");
    }
    SummaIniOptions   opts    = summa_ini_options_default();
    SummaIniScmEnvCtx env_ctx = {0};
    if (args->length == 2u) {
        SummaSchemeValue cur = args->value[1];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* item = &cur.value.pair->car;
            if (item->type != SummaSchemePairType || !item->value.pair) {
                return summa_make_error("ini-parse - opts must be an alist");
            }
            const SummaSchemeValue* k = &item->value.pair->car;
            const SummaSchemeValue* v = &item->value.pair->cdr;
            if (summa_ini_scm__is_sym(k, "dotenv")) {
                opts.dotenv_mode = summa_scheme_truthy(v);
            } else if (summa_ini_scm__is_sym(k, "case-insensitive")) {
                opts.case_insensitive = summa_scheme_truthy(v);
            } else if (summa_ini_scm__is_sym(k, "interpolate")) {
                opts.interpolate = summa_scheme_truthy(v);
            } else if (summa_ini_scm__is_sym(k, "allow-colon")) {
                opts.allow_colon_sep = summa_scheme_truthy(v);
            } else if (summa_ini_scm__is_sym(k, "allow-bare-keys")) {
                opts.allow_bare_keys = summa_scheme_truthy(v);
            } else if (summa_ini_scm__is_sym(k, "allow-inline-comments")) {
                opts.allow_inline_comments = summa_scheme_truthy(v);
            } else if (summa_ini_scm__is_sym(k, "env")) {
                if (!summa_ini_scm__validate_env_alist(v)) {
                    return summa_make_error("ini-parse - env option must be an alist of (string . string)");
                }
                env_ctx.alist     = v;
                opts.env_lookup   = summa_ini_scm__env_lookup;
                opts.env_userdata = &env_ctx;
            } else {
                return summa_make_error("ini-parse - unknown option key");
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            return summa_make_error("ini-parse - opts must be a proper alist");
        }
    }

    SummaString    src = args->value[0].value.string.value;
    SummaIniDoc    doc = {0};
    SummaIniError  err = {0};
    SummaIniStatus st  = summa_ini_parse(src->value, src->length, &opts, &doc, &err);
    if (st != SUMMA_INI_OK) {
        return summa_ini_scm__err("ini-parse", &err, st);
    }
    bool ok = summa_ini_scm__doc_to_alist(&doc, out);
    summa_ini_free(&doc);
    return ok ? summa_success() : summa_make_error("ini-parse - out of memory");
}

static SummaSchemeError summa_ini_scm_write([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("ini-write - expects (sections-alist [dotenv?])");
    }
    bool dotenv = false;
    if (args->length == 2u) {
        dotenv = summa_scheme_truthy(&args->value[1]);
    }
    SummaIniDoc doc  = {0};
    const char* emsg = nullptr;
    if (!summa_ini_scm__alist_to_doc(&args->value[0], &doc, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaIniBuffer buf = {0};
    SummaIniStatus st  = summa_ini_write(&doc, dotenv, &buf);
    summa_ini_free(&doc);
    if (st != SUMMA_INI_OK) {
        return summa_ini_scm__err("ini-write", nullptr, st);
    }
    bool ok = summa_ini_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_ini_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("ini-write - out of memory");
}

static SummaSchemeError summa_ini_scm_get([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u) || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value || args->value[2].type != SummaSchemeStringType ||
        !args->value[2].value.string.value) {
        return summa_make_error("ini-get - expects (sections-alist section key [fallback])");
    }
    SummaIniDoc doc  = {0};
    const char* emsg = nullptr;
    if (!summa_ini_scm__alist_to_doc(&args->value[0], &doc, &emsg)) {
        return summa_make_error(emsg);
    }
    const char* val   = nullptr;
    size_t      len   = 0u;
    bool        found = summa_ini_get_n(
        &doc, args->value[1].value.string.value->value, args->value[2].value.string.value->value, &val, &len);
    if (!found) {
        summa_ini_free(&doc);
        if (args->length == 4u) {
            return summa_scheme_value_copy(out, &args->value[3]);
        }
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool ok = summa_ini_scm__make_str(val, len, out);
    summa_ini_free(&doc);
    return ok ? summa_success() : summa_make_error("ini-get - out of memory");
}

static SummaSchemeError summa_ini_scm_dotenv_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("dotenv-parse - expects (str [env-alist])");
    }
    SummaIniScmEnvCtx   env_ctx = {0};
    SummaIniEnvLookupFn fn      = nullptr;
    if (args->length == 2u) {
        if (!summa_ini_scm__validate_env_alist(&args->value[1])) {
            return summa_make_error("dotenv-parse - env must be an alist of (string . string)");
        }
        env_ctx.alist = &args->value[1];
        fn            = summa_ini_scm__env_lookup;
    }
    SummaString    src = args->value[0].value.string.value;
    SummaIniDoc    doc = {0};
    SummaIniError  err = {0};
    SummaIniStatus st  = summa_ini_parse_dotenv(src->value, src->length, fn, &env_ctx, &doc, &err);
    if (st != SUMMA_INI_OK) {
        return summa_ini_scm__err("dotenv-parse", &err, st);
    }
    bool ok = summa_ini_scm__doc_to_flat_alist(&doc, out);
    summa_ini_free(&doc);
    return ok ? summa_success() : summa_make_error("dotenv-parse - out of memory");
}

static SummaSchemeError summa_ini_scm_dotenv_write([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("dotenv-write - expects (env-alist)");
    }
    SummaIniDoc doc  = {0};
    const char* emsg = nullptr;
    if (!summa_ini_scm__flat_alist_to_doc(&args->value[0], &doc, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaIniBuffer buf = {0};
    SummaIniStatus st  = summa_ini_write(&doc, true, &buf);
    summa_ini_free(&doc);
    if (st != SUMMA_INI_OK) {
        return summa_ini_scm__err("dotenv-write", nullptr, st);
    }
    bool ok = summa_ini_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_ini_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("dotenv-write - out of memory");
}

static SummaSchemeError summa_ini_scm_expand([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u) || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value || args->value[2].type != SummaSchemeStringType ||
        !args->value[2].value.string.value) {
        return summa_make_error("ini-expand - expects (sections-alist section template-str [env-alist])");
    }
    SummaIniScmEnvCtx   env_ctx = {0};
    SummaIniEnvLookupFn fn      = nullptr;
    if (args->length == 4u) {
        if (!summa_ini_scm__validate_env_alist(&args->value[3])) {
            return summa_make_error("ini-expand - env must be an alist of (string . string)");
        }
        env_ctx.alist = &args->value[3];
        fn            = summa_ini_scm__env_lookup;
    }
    SummaIniDoc doc  = {0};
    const char* emsg = nullptr;
    if (!summa_ini_scm__alist_to_doc(&args->value[0], &doc, &emsg)) {
        return summa_make_error(emsg);
    }
    SummaString    tpl = args->value[2].value.string.value;
    SummaIniBuffer buf = {0};
    SummaIniError  err = {0};
    SummaIniStatus st  = summa_ini_expand(
        &doc, args->value[1].value.string.value->value, tpl->value, tpl->length, fn, &env_ctx, &buf, &err);
    summa_ini_free(&doc);
    if (st != SUMMA_INI_OK) {
        return summa_ini_scm__err("ini-expand", &err, st);
    }
    bool ok = summa_ini_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_ini_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("ini-expand - out of memory");
}

bool summa_ini_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"ini-parse", summa_ini_scm_parse},
        {"ini-write", summa_ini_scm_write},
        {"ini-get", summa_ini_scm_get},
        {"dotenv-parse", summa_ini_scm_dotenv_parse},
        {"dotenv-write", summa_ini_scm_dotenv_write},
        {"ini-expand", summa_ini_scm_expand},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_INI_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_INI_SCHEME_IMPLEMENTATION */
