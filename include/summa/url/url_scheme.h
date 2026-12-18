#ifndef SUMMA_URL_SCHEME_H
#define SUMMA_URL_SCHEME_H

/*
 * summa/url/url_scheme.h — (summa url) R7RS Scheme bindings for summa/url.
 *
 * Exposes:
 *   url-parse, url-format, url-normalize, url-resolve, url-origin, url-valid?,
 *   url-percent-encode, url-percent-decode, url-query-parse, url-query-encode
 *
 * Zero external dependencies. C23.
 * Define SUMMA_URL_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_URL_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <summa/scheme/scheme.h>
#include <summa/url/url.h>

/* Registers (summa url) native procedures into `env`. */
bool summa_url_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_URL_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_URL_SCHEME_IMPLEMENTATION
#ifndef SUMMA_URL_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_URL_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static SummaSchemeError summa_url_scm__ret_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss)
        return summa_make_error("url - out of memory allocating string");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static bool summa_url_scm__ret_opt_str(const char* s, SummaSchemeValue* out) {
    if (!s) {
        *out = summa_make_scheme_boolean(false);
        return true;
    }
    SummaString ss = summa_scheme_string_make_n(s, strlen(s));
    if (!ss)
        return false;
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_url_scm__str_arg(const SummaSchemeValue* v, const char** out_ptr, size_t* out_len) {
    if (!v || v->type != SummaSchemeStringType || !v->value.string.value)
        return false;
    *out_ptr = v->value.string.value->value ? v->value.string.value->value : "";
    *out_len = v->value.string.value->length;
    return true;
}

static bool summa_url_scm__eq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_url_scm__str_or_sym(const SummaSchemeValue* v, const char** out_s) {
    if (!v || !out_s)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_s = v->value.string.value->value ? v->value.string.value->value : "";
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_s = v->value.symbol.value->value;
        return true;
    }
    return false;
}

static const SummaSchemeValue* summa_url_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static char* summa_url_scm__dup_str_val(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemeStringType || !v->value.string.value)
        return nullptr;
    const char* s = v->value.string.value->value ? v->value.string.value->value : "";
    size_t      n = v->value.string.value->length;
    char*       p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_url_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("url-parse - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len))
        return summa_make_error("url-parse - argument must be a string");

    SummaUrl u = {0};
    if (!summa_url_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    char* origin = summa_url_origin(&u, nullptr);

    SummaSchemeValue v_scheme = {0}, v_uinfo = {0}, v_host = {0}, v_path = {0}, v_query = {0}, v_frag = {0},
                     v_orig = {0};
    bool ok = summa_url_scm__ret_opt_str(u.scheme, &v_scheme) && summa_url_scm__ret_opt_str(u.userinfo, &v_uinfo) &&
              summa_url_scm__ret_opt_str(u.host, &v_host) &&
              summa_url_scm__ret_opt_str(u.path ? u.path : "", &v_path) &&
              summa_url_scm__ret_opt_str(u.has_query ? (u.query ? u.query : "") : nullptr, &v_query) &&
              summa_url_scm__ret_opt_str(u.has_fragment ? (u.fragment ? u.fragment : "") : nullptr, &v_frag) &&
              summa_url_scm__ret_opt_str(origin, &v_orig);

    free(origin);
    uint16_t eff_port = summa_url_effective_port(&u);
    bool     has_auth = u.has_authority;
    bool     is_v6    = u.is_ipv6;
    bool     has_port = u.has_port;
    uint16_t port     = u.port;
    summa_url_free(&u);

    if (!ok)
        return summa_make_error("url-parse - out of memory");

    SummaSchemeValue v_port = has_port ? summa_make_scheme_integer((int64_t)port) : summa_make_scheme_boolean(false);

    SummaSchemeValue items[11] = {
        summa_scheme_pair_make(summa_make_scheme_symbol("scheme"), v_scheme),
        summa_scheme_pair_make(summa_make_scheme_symbol("has-authority?"), summa_make_scheme_boolean(has_auth)),
        summa_scheme_pair_make(summa_make_scheme_symbol("userinfo"), v_uinfo),
        summa_scheme_pair_make(summa_make_scheme_symbol("host"), v_host),
        summa_scheme_pair_make(summa_make_scheme_symbol("ipv6?"), summa_make_scheme_boolean(is_v6)),
        summa_scheme_pair_make(summa_make_scheme_symbol("port"), v_port),
        summa_scheme_pair_make(summa_make_scheme_symbol("effective-port"),
                               summa_make_scheme_integer((int64_t)eff_port)),
        summa_scheme_pair_make(summa_make_scheme_symbol("path"), v_path),
        summa_scheme_pair_make(summa_make_scheme_symbol("query"), v_query),
        summa_scheme_pair_make(summa_make_scheme_symbol("fragment"), v_frag),
        summa_scheme_pair_make(summa_make_scheme_symbol("origin"), v_orig),
    };
    *out = summa_scheme_list_from_array(items, 11u);
    return summa_success();
}

static SummaSchemeError summa_url_scm_format([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || !summa_scheme_is_proper_list(&args->value[0], nullptr)) {
        return summa_make_error("url-format - expects 1 proper alist argument");
    }

    SummaUrl         u   = {0};
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        const char*             k     = nullptr;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* v     = summa_url_scm__entry_val(entry, &tmp);
        if (!entry || entry->type != SummaSchemePairType || !summa_url_scm__str_or_sym(&entry->value.pair->car, &k) ||
            !v) {
            summa_url_free(&u);
            return summa_make_error("url-format - invalid alist entry");
        }

        if (summa_url_scm__eq_ci(k, "scheme")) {
            if (v->type == SummaSchemeStringType) {
                free(u.scheme);
                u.scheme = summa_url_scm__dup_str_val(v);
            }
        } else if (summa_url_scm__eq_ci(k, "has-authority?") || summa_url_scm__eq_ci(k, "has-authority")) {
            if (v->type == SummaSchemeBooleanType)
                u.has_authority = summa_scheme_truthy(v);
        } else if (summa_url_scm__eq_ci(k, "userinfo")) {
            if (v->type == SummaSchemeStringType) {
                free(u.userinfo);
                u.userinfo      = summa_url_scm__dup_str_val(v);
                u.has_authority = true;
            }
        } else if (summa_url_scm__eq_ci(k, "host")) {
            if (v->type == SummaSchemeStringType) {
                free(u.host);
                u.host          = summa_url_scm__dup_str_val(v);
                u.has_authority = true;
            }
        } else if (summa_url_scm__eq_ci(k, "ipv6?") || summa_url_scm__eq_ci(k, "is-ipv6")) {
            if (v->type == SummaSchemeBooleanType)
                u.is_ipv6 = summa_scheme_truthy(v);
        } else if (summa_url_scm__eq_ci(k, "port")) {
            int64_t p = 0;
            if (v->type == SummaSchemeIntegerType && summa_scheme_number_to_i64(v, &p)) {
                if (p < 0 || p > 65535) {
                    summa_url_free(&u);
                    return summa_make_error("url-format - port out of 0..65535");
                }
                u.has_port      = true;
                u.port          = (uint16_t)p;
                u.has_authority = true;
            }
        } else if (summa_url_scm__eq_ci(k, "path")) {
            if (v->type == SummaSchemeStringType) {
                free(u.path);
                u.path = summa_url_scm__dup_str_val(v);
            }
        } else if (summa_url_scm__eq_ci(k, "query")) {
            if (v->type == SummaSchemeStringType) {
                free(u.query);
                u.query     = summa_url_scm__dup_str_val(v);
                u.has_query = true;
            }
        } else if (summa_url_scm__eq_ci(k, "fragment")) {
            if (v->type == SummaSchemeStringType) {
                free(u.fragment);
                u.fragment     = summa_url_scm__dup_str_val(v);
                u.has_fragment = true;
            }
        }

        cur = cur.value.pair->cdr;
    }

    size_t flen      = 0u;
    char*  formatted = summa_url_format(&u, &flen);
    summa_url_free(&u);
    if (!formatted)
        return summa_make_error("url-format - out of memory");

    SummaSchemeError err = summa_url_scm__ret_str(formatted, flen, out);
    free(formatted);
    return err;
}

static SummaSchemeError summa_url_scm_normalize([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("url-normalize - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len))
        return summa_make_error("url-normalize - argument must be a string");

    SummaUrl u = {0};
    if (!summa_url_parse(s, len, &u) || !summa_url_normalize(&u)) {
        summa_url_free(&u);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    size_t nlen = 0u;
    char*  fmt  = summa_url_format(&u, &nlen);
    summa_url_free(&u);
    if (!fmt)
        return summa_make_error("url-normalize - out of memory");
    SummaSchemeError err = summa_url_scm__ret_str(fmt, nlen, out);
    free(fmt);
    return err;
}

static SummaSchemeError summa_url_scm_resolve([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("url-resolve - expects 2 string arguments (base rel)");
    const char *base_s = nullptr, *rel_s = nullptr;
    size_t      base_len = 0u, rel_len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &base_s, &base_len) ||
        !summa_url_scm__str_arg(&args->value[1], &rel_s, &rel_len)) {
        return summa_make_error("url-resolve - arguments must be strings");
    }

    SummaUrl base = {0}, rel = {0}, resolved = {0};
    if (!summa_url_parse(base_s, base_len, &base) || !summa_url_parse(rel_s, rel_len, &rel) ||
        !summa_url_resolve(&base, &rel, &resolved)) {
        summa_url_free(&base);
        summa_url_free(&rel);
        summa_url_free(&resolved);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    size_t rlen = 0u;
    char*  fmt  = summa_url_format(&resolved, &rlen);
    summa_url_free(&base);
    summa_url_free(&rel);
    summa_url_free(&resolved);
    if (!fmt)
        return summa_make_error("url-resolve - out of memory");
    SummaSchemeError err = summa_url_scm__ret_str(fmt, rlen, out);
    free(fmt);
    return err;
}

static SummaSchemeError summa_url_scm_origin([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("url-origin - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len))
        return summa_make_error("url-origin - argument must be a string");

    SummaUrl u = {0};
    if (!summa_url_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    size_t olen = 0u;
    char*  orig = summa_url_origin(&u, &olen);
    summa_url_free(&u);
    if (!orig) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeError err = summa_url_scm__ret_str(orig, olen, out);
    free(orig);
    return err;
}

static SummaSchemeError summa_url_scm_valid([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("url-valid? - expects (val ['absolute])");

    bool absolute = false;
    if (args->length == 2u) {
        const char* mode = nullptr;
        if (!summa_url_scm__str_or_sym(&args->value[1], &mode) || !summa_url_scm__eq_ci(mode, "absolute"))
            return summa_make_error("url-valid? - second argument must be 'absolute");
        absolute = true;
    }

    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaUrl u  = {0};
    bool     ok = absolute ? summa_url_parse_absolute(s, len, &u) : summa_url_parse(s, len, &u);
    summa_url_free(&u);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_url_scm_pct_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("url-percent-encode - expects (str [mode])");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len))
        return summa_make_error("url-percent-encode - first argument must be a string");

    SummaUrlEncodeMode mode = SUMMA_URL_ENCODE_COMPONENT;
    if (args->length == 2u) {
        const char* ms = nullptr;
        if (!summa_url_scm__str_or_sym(&args->value[1], &ms))
            return summa_make_error("url-percent-encode - mode must be 'component/'path/'query/'form");
        if (summa_url_scm__eq_ci(ms, "component"))
            mode = SUMMA_URL_ENCODE_COMPONENT;
        else if (summa_url_scm__eq_ci(ms, "path"))
            mode = SUMMA_URL_ENCODE_PATH;
        else if (summa_url_scm__eq_ci(ms, "query"))
            mode = SUMMA_URL_ENCODE_QUERY;
        else if (summa_url_scm__eq_ci(ms, "form") || summa_url_scm__eq_ci(ms, "query-form"))
            mode = SUMMA_URL_ENCODE_QUERY_FORM;
        else
            return summa_make_error("url-percent-encode - unknown mode (expected 'component/'path/'query/'form)");
    }

    size_t elen = 0u;
    char*  enc  = summa_url_percent_encode(s, len, mode, &elen);
    if (!enc)
        return summa_make_error("url-percent-encode - out of memory");
    SummaSchemeError err = summa_url_scm__ret_str(enc, elen, out);
    free(enc);
    return err;
}

static SummaSchemeError summa_url_scm_pct_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u)
        return summa_make_error("url-percent-decode - expects (str [plus-as-space?])");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len))
        return summa_make_error("url-percent-decode - first argument must be a string");

    bool plus_as_space = false;
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeBooleanType)
            return summa_make_error("url-percent-decode - plus-as-space? must be a boolean");
        plus_as_space = summa_scheme_truthy(&args->value[1]);
    }

    char*  dec  = nullptr;
    size_t dlen = 0u;
    if (!summa_url_percent_decode(s, len, plus_as_space, &dec, &dlen)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeError err = summa_url_scm__ret_str(dec, dlen, out);
    free(dec);
    return err;
}

static SummaSchemeError summa_url_scm_query_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("url-query-parse - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_url_scm__str_arg(&args->value[0], &s, &len))
        return summa_make_error("url-query-parse - argument must be a string");

    SummaUrlQuery q = {0};
    if (!summa_url_query_parse(s, len, &q)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = q.count; i-- > 0u;) {
        const char* ks = q.items[i].key ? q.items[i].key : "";
        const char* vs = q.items[i].value ? q.items[i].value : "";
        SummaString sk = summa_scheme_string_make_n(ks, strlen(ks));
        SummaString sv = summa_scheme_string_make_n(vs, strlen(vs));
        if (!sk || !sv) {
            summa_url_query_free(&q);
            summa_scheme_value_free(&list);
            return summa_make_error("url-query-parse - out of memory");
        }
        SummaSchemeValue pk   = {.type = SummaSchemeStringType, .value.string = {.value = sk}};
        SummaSchemeValue pv   = {.type = SummaSchemeStringType, .value.string = {.value = sv}};
        SummaSchemeValue pair = summa_scheme_pair_make(pk, pv);
        list                  = summa_scheme_pair_make(pair, list);
    }

    summa_url_query_free(&q);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_url_scm_query_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || !summa_scheme_is_proper_list(&args->value[0], nullptr))
        return summa_make_error("url-query-encode - expects 1 proper alist argument");

    SummaUrlQuery    q   = {0};
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        const char*             k     = nullptr;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* v     = summa_url_scm__entry_val(entry, &tmp);
        if (!entry || entry->type != SummaSchemePairType || !summa_url_scm__str_or_sym(&entry->value.pair->car, &k) ||
            !v) {
            summa_url_query_free(&q);
            return summa_make_error("url-query-encode - invalid alist entry");
        }

        const char* vs     = "";
        char*       tofree = nullptr;
        if (v->type == SummaSchemeStringType && v->value.string.value) {
            vs = v->value.string.value->value ? v->value.string.value->value : "";
        } else if (v->type == SummaSchemeIntegerType || v->type == SummaSchemeFloatingType) {
            tofree = summa_scheme_number_to_cstr(v, 10);
            if (!tofree) {
                summa_url_query_free(&q);
                return summa_make_error("url-query-encode - out of memory");
            }
            vs = tofree;
        } else if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
            vs = v->value.symbol.value->value;
        } else if (v->type == SummaSchemeBooleanType) {
            vs = summa_scheme_truthy(v) ? "true" : "false";
        } else {
            summa_url_query_free(&q);
            return summa_make_error("url-query-encode - unsupported value type");
        }

        bool ok = summa_url_query_append(&q, k, vs);
        free(tofree);
        if (!ok) {
            summa_url_query_free(&q);
            return summa_make_error("url-query-encode - out of memory");
        }
        cur = cur.value.pair->cdr;
    }

    size_t elen = 0u;
    char*  enc  = summa_url_query_encode(&q, &elen);
    summa_url_query_free(&q);
    if (!enc)
        return summa_make_error("url-query-encode - out of memory");
    SummaSchemeError err = summa_url_scm__ret_str(enc, elen, out);
    free(enc);
    return err;
}

bool summa_url_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"url-parse", summa_url_scm_parse},
        {"url-format", summa_url_scm_format},
        {"url-normalize", summa_url_scm_normalize},
        {"url-resolve", summa_url_scm_resolve},
        {"url-origin", summa_url_scm_origin},
        {"url-valid?", summa_url_scm_valid},
        {"url-percent-encode", summa_url_scm_pct_encode},
        {"url-percent-decode", summa_url_scm_pct_decode},
        {"url-query-parse", summa_url_scm_query_parse},
        {"url-query-encode", summa_url_scm_query_encode},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_URL_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_URL_SCHEME_IMPLEMENTATION */
