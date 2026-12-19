#ifndef SUMMA_CIDR_SCHEME_H
#define SUMMA_CIDR_SCHEME_H

/*
 * summa/cidr/cidr_scheme.h — (summa cidr) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   ip-valid?, ip-normalize, ip-family, ip-classify,
 *   cidr-valid?, cidr-info, cidr-contains?, cidr-overlaps?,
 *   cidr-split, cidr-range, cidr-coalesce, cidr-exclude
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CIDR_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_CIDR_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/cidr/cidr.h>

bool summa_cidr_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_CIDR_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CIDR_SCHEME_IMPLEMENTATION
#ifndef SUMMA_CIDR_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_CIDR_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_cidr_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_cidr_scm__make_ip_str(const SummaIpAddr* a, SummaSchemeValue* out) {
    char   buf[64];
    size_t len = 0u;
    if (summa_ip_format(a, buf, sizeof(buf), &len) != SUMMA_CIDR_OK) {
        return false;
    }
    return summa_cidr_scm__make_str(buf, len, out);
}

static bool summa_cidr_scm__make_cidr_str(const SummaCidr* c, SummaSchemeValue* out) {
    char   buf[80];
    size_t len = 0u;
    if (summa_cidr_format(c, buf, sizeof(buf), &len) != SUMMA_CIDR_OK) {
        return false;
    }
    return summa_cidr_scm__make_str(buf, len, out);
}

static void summa_cidr_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static SummaSchemeError summa_cidr_scm__err(const char* fn, SummaCidrStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%.48s - %.128s", fn, summa_cidr_status_str(st));
    return summa_make_error(msg);
}

static SummaSchemeError
summa_cidr_scm__list_to_scheme(const char* fn, const SummaCidrList* list, SummaSchemeValue* out) {
    SummaSchemeValue res = summa_make_scheme_null();
    for (size_t i = list->count; i > 0u; --i) {
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_cidr_scm__make_cidr_str(&list->items[i - 1u], &sv)) {
            summa_scheme_value_free(&res);
            return summa_cidr_scm__err(fn, SUMMA_CIDR_ERR_OUT_OF_MEMORY);
        }
        res = summa_scheme_pair_make(sv, res);
    }
    *out = res;
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_ip_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString s = args->value[0].value.string.value;
    SummaIpAddr a;
    *out = summa_make_scheme_boolean(summa_ip_parse(s->value, s->length, &a) == SUMMA_CIDR_OK);
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_ip_normalize([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("ip-normalize - expects (ip-string)");
    }
    SummaString     s = args->value[0].value.string.value;
    SummaIpAddr     a;
    SummaCidrStatus st = summa_ip_parse(s->value, s->length, &a);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("ip-normalize", st);
    }
    return summa_cidr_scm__make_ip_str(&a, out) ? summa_success()
                                                : summa_cidr_scm__err("ip-normalize", SUMMA_CIDR_ERR_OUT_OF_MEMORY);
}

static SummaSchemeError summa_cidr_scm_ip_family([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("ip-family - expects (ip-string)");
    }
    SummaString     s = args->value[0].value.string.value;
    SummaIpAddr     a;
    SummaCidrStatus st = summa_ip_parse(s->value, s->length, &a);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("ip-family", st);
    }
    *out = summa_make_scheme_symbol(a.family == SUMMA_IP_V4 ? "ipv4" : "ipv6");
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_ip_classify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("ip-classify - expects (ip-string)");
    }
    SummaString     s = args->value[0].value.string.value;
    SummaIpAddr     a;
    SummaCidrStatus st = summa_ip_parse(s->value, s->length, &a);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("ip-classify", st);
    }
    SummaSchemeValue canon = summa_make_scheme_unspecified();
    if (!summa_cidr_scm__make_ip_str(&a, &canon)) {
        return summa_cidr_scm__err("ip-classify", SUMMA_CIDR_ERR_OUT_OF_MEMORY);
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_cidr_scm__push_kv(&alist, "global-unicast?", summa_make_scheme_boolean(summa_ip_is_global_unicast(&a)));
    summa_cidr_scm__push_kv(&alist, "unspecified?", summa_make_scheme_boolean(summa_ip_is_unspecified(&a)));
    summa_cidr_scm__push_kv(&alist, "documentation?", summa_make_scheme_boolean(summa_ip_is_documentation(&a)));
    summa_cidr_scm__push_kv(&alist, "cgnat?", summa_make_scheme_boolean(summa_ip_is_cgnat(&a)));
    summa_cidr_scm__push_kv(&alist, "multicast?", summa_make_scheme_boolean(summa_ip_is_multicast(&a)));
    summa_cidr_scm__push_kv(&alist, "link-local?", summa_make_scheme_boolean(summa_ip_is_link_local(&a)));
    summa_cidr_scm__push_kv(&alist, "loopback?", summa_make_scheme_boolean(summa_ip_is_loopback(&a)));
    summa_cidr_scm__push_kv(&alist, "private?", summa_make_scheme_boolean(summa_ip_is_private(&a)));
    summa_cidr_scm__push_kv(&alist, "canonical", canon);
    summa_cidr_scm__push_kv(&alist, "family", summa_make_scheme_symbol(a.family == SUMMA_IP_V4 ? "ipv4" : "ipv6"));
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    bool        strict = args->length == 2u ? summa_scheme_truthy(&args->value[1]) : false;
    SummaString s      = args->value[0].value.string.value;
    SummaCidr   c;
    *out = summa_make_scheme_boolean(summa_cidr_parse(s->value, s->length, strict, &c) == SUMMA_CIDR_OK);
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_info([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("cidr-info - expects (cidr-string [strict?])");
    }
    bool            strict = args->length == 2u ? summa_scheme_truthy(&args->value[1]) : false;
    SummaString     s      = args->value[0].value.string.value;
    SummaCidr       c;
    SummaCidrStatus st = summa_cidr_parse(s->value, s->length, strict, &c);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-info", st);
    }
    SummaIpAddr      first = summa_cidr_first_addr(&c);
    SummaIpAddr      last  = summa_cidr_last_addr(&c);
    SummaIpAddr      mask  = summa_cidr_netmask(c.addr.family, c.prefix_len);
    SummaSchemeValue cs = summa_make_scheme_unspecified(), ns = summa_make_scheme_unspecified();
    SummaSchemeValue fs = summa_make_scheme_unspecified(), ls = summa_make_scheme_unspecified();
    SummaSchemeValue ms = summa_make_scheme_unspecified();
    if (!summa_cidr_scm__make_cidr_str(&c, &cs) || !summa_cidr_scm__make_ip_str(&c.addr, &ns) ||
        !summa_cidr_scm__make_ip_str(&first, &fs) || !summa_cidr_scm__make_ip_str(&last, &ls) ||
        !summa_cidr_scm__make_ip_str(&mask, &ms)) {
        summa_scheme_value_free(&cs);
        summa_scheme_value_free(&ns);
        summa_scheme_value_free(&fs);
        summa_scheme_value_free(&ls);
        summa_scheme_value_free(&ms);
        return summa_cidr_scm__err("cidr-info", SUMMA_CIDR_ERR_OUT_OF_MEMORY);
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_cidr_scm__push_kv(&alist, "prefix-len", summa_make_scheme_integer((int64_t)c.prefix_len));
    summa_cidr_scm__push_kv(&alist, "netmask", ms);
    summa_cidr_scm__push_kv(&alist, "last", ls);
    summa_cidr_scm__push_kv(&alist, "first", fs);
    summa_cidr_scm__push_kv(&alist, "network", ns);
    summa_cidr_scm__push_kv(&alist, "cidr", cs);
    summa_cidr_scm__push_kv(
        &alist, "family", summa_make_scheme_symbol(c.addr.family == SUMMA_IP_V4 ? "ipv4" : "ipv6"));
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_contains_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("cidr-contains? - expects (cidr-string ip-or-cidr-string)");
    }
    SummaString     cs = args->value[0].value.string.value;
    SummaString     ts = args->value[1].value.string.value;
    SummaCidr       outer;
    SummaCidrStatus st = summa_cidr_parse(cs->value, cs->length, false, &outer);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-contains?", st);
    }
    if (memchr(ts->value, '/', ts->length) != nullptr) {
        SummaCidr inner;
        st = summa_cidr_parse(ts->value, ts->length, false, &inner);
        if (st != SUMMA_CIDR_OK) {
            return summa_cidr_scm__err("cidr-contains?", st);
        }
        *out = summa_make_scheme_boolean(summa_cidr_contains_cidr(&outer, &inner));
    } else {
        SummaIpAddr ip;
        st = summa_ip_parse(ts->value, ts->length, &ip);
        if (st != SUMMA_CIDR_OK) {
            return summa_cidr_scm__err("cidr-contains?", st);
        }
        *out = summa_make_scheme_boolean(summa_cidr_contains_ip(&outer, &ip));
    }
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_overlaps_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("cidr-overlaps? - expects (cidr-a cidr-b)");
    }
    SummaCidr       a, b;
    SummaCidrStatus st = summa_cidr_parse(
        args->value[0].value.string.value->value, args->value[0].value.string.value->length, false, &a);
    if (st == SUMMA_CIDR_OK) {
        st = summa_cidr_parse(
            args->value[1].value.string.value->value, args->value[1].value.string.value->length, false, &b);
    }
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-overlaps?", st);
    }
    *out = summa_make_scheme_boolean(summa_cidr_overlaps(&a, &b));
    return summa_success();
}

static SummaSchemeError summa_cidr_scm_split([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeIntegerType ||
        args->value[1].value.integer.value < 0 || args->value[1].value.integer.value > 128) {
        return summa_make_error("cidr-split - expects (cidr-string new-prefix-len)");
    }
    SummaCidr       c;
    SummaCidrStatus st = summa_cidr_parse(
        args->value[0].value.string.value->value, args->value[0].value.string.value->length, false, &c);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-split", st);
    }
    SummaCidrList list;
    st = summa_cidr_split(&c, (uint8_t)args->value[1].value.integer.value, &list);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-split", st);
    }
    SummaSchemeError err = summa_cidr_scm__list_to_scheme("cidr-split", &list, out);
    summa_cidr_list_free(&list);
    return err;
}

static SummaSchemeError summa_cidr_scm_range([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("cidr-range - expects (start-ip end-ip)");
    }
    SummaIpAddr     a, b;
    SummaCidrStatus st =
        summa_ip_parse(args->value[0].value.string.value->value, args->value[0].value.string.value->length, &a);
    if (st == SUMMA_CIDR_OK) {
        st = summa_ip_parse(args->value[1].value.string.value->value, args->value[1].value.string.value->length, &b);
    }
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-range", st);
    }
    SummaCidrList list;
    st = summa_cidr_range_to_cidrs(&a, &b, &list);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-range", st);
    }
    SummaSchemeError err = summa_cidr_scm__list_to_scheme("cidr-range", &list, out);
    summa_cidr_list_free(&list);
    return err;
}

static SummaSchemeError summa_cidr_scm_coalesce([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("cidr-coalesce - expects (cidr-list)");
    }
    size_t           n   = 0u;
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (cur.value.pair->car.type != SummaSchemeStringType || !cur.value.pair->car.value.string.value) {
            return summa_make_error("cidr-coalesce - entries must be CIDR strings");
        }
        ++n;
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        return summa_make_error("cidr-coalesce - expects proper list");
    }
    if (n == 0u) {
        *out = summa_make_scheme_null();
        return summa_success();
    }
    SummaCidr* arr = (SummaCidr*)malloc(n * sizeof(SummaCidr));
    if (!arr) {
        return summa_cidr_scm__err("cidr-coalesce", SUMMA_CIDR_ERR_OUT_OF_MEMORY);
    }
    cur = args->value[0];
    for (size_t i = 0u; i < n; ++i) {
        SummaString     s  = cur.value.pair->car.value.string.value;
        SummaCidrStatus st = summa_cidr_parse(s->value, s->length, false, &arr[i]);
        if (st != SUMMA_CIDR_OK) {
            free(arr);
            return summa_cidr_scm__err("cidr-coalesce", st);
        }
        cur = cur.value.pair->cdr;
    }
    SummaCidrList   list;
    SummaCidrStatus st = summa_cidr_coalesce(arr, n, &list);
    free(arr);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-coalesce", st);
    }
    SummaSchemeError err = summa_cidr_scm__list_to_scheme("cidr-coalesce", &list, out);
    summa_cidr_list_free(&list);
    return err;
}

static SummaSchemeError summa_cidr_scm_exclude([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("cidr-exclude - expects (base-cidr remove-cidr)");
    }
    SummaCidr       base, rem;
    SummaCidrStatus st = summa_cidr_parse(
        args->value[0].value.string.value->value, args->value[0].value.string.value->length, false, &base);
    if (st == SUMMA_CIDR_OK) {
        st = summa_cidr_parse(
            args->value[1].value.string.value->value, args->value[1].value.string.value->length, false, &rem);
    }
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-exclude", st);
    }
    SummaCidrList list;
    st = summa_cidr_exclude(&base, &rem, &list);
    if (st != SUMMA_CIDR_OK) {
        return summa_cidr_scm__err("cidr-exclude", st);
    }
    SummaSchemeError err = summa_cidr_scm__list_to_scheme("cidr-exclude", &list, out);
    summa_cidr_list_free(&list);
    return err;
}

bool summa_cidr_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"ip-valid?", summa_cidr_scm_ip_valid_p},
        {"ip-normalize", summa_cidr_scm_ip_normalize},
        {"ip-family", summa_cidr_scm_ip_family},
        {"ip-classify", summa_cidr_scm_ip_classify},
        {"cidr-valid?", summa_cidr_scm_valid_p},
        {"cidr-info", summa_cidr_scm_info},
        {"cidr-contains?", summa_cidr_scm_contains_p},
        {"cidr-overlaps?", summa_cidr_scm_overlaps_p},
        {"cidr-split", summa_cidr_scm_split},
        {"cidr-range", summa_cidr_scm_range},
        {"cidr-coalesce", summa_cidr_scm_coalesce},
        {"cidr-exclude", summa_cidr_scm_exclude},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_CIDR_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CIDR_SCHEME_IMPLEMENTATION */
