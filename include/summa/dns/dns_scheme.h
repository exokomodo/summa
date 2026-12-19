#ifndef SUMMA_DNS_SCHEME_H
#define SUMMA_DNS_SCHEME_H

/*
 * summa/dns/dns_scheme.h — (summa dns) R7RS Scheme bindings for summa/dns.
 * Single-file STB-style C23 header. Zero external dependencies.
 *
 * Define SUMMA_DNS_SCHEME_IMPLEMENTATION in one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <summa/dns/dns.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif

/* Registers DNS codec and stub resolver procedures into `env`. */
bool summa_dns_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_DNS_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DNS_SCHEME_IMPLEMENTATION
#ifndef SUMMA_DNS_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_DNS_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Thread_local char SUMMA_DNS_SCM__ERR[384];

static bool summa_dns_scm__eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_dns_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k || !target)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_dns_scm__eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_dns_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_dns_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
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

static SummaSchemeValue summa_dns_scm__make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static bool summa_dns_scm__parse_type(const SummaSchemeValue* v, uint16_t* out_type) {
    if (!v || !out_type)
        return false;
    int64_t iv = 0;
    if (summa_scheme_number_to_i64(v, &iv)) {
        if (iv < 1 || iv > 65535)
            return false;
        *out_type = (uint16_t)iv;
        return true;
    }
    const char* s = nullptr;
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value)
        s = v->value.symbol.value->value;
    else if (v->type == SummaSchemeStringType && v->value.string.value)
        s = v->value.string.value->value;
    if (!s)
        return false;
    uint16_t t = summa_dns_type_from_name(s);
    if (t == 0u)
        return false;
    *out_type = t;
    return true;
}

static SummaSchemeValue summa_dns_scm__rr_to_scheme(const SummaDnsRecord* rr) {
    char fmt[512];
    (void)summa_dns_record_format_rdata(rr, fmt, sizeof(fmt));

    SummaSchemeValue base[7] = {
        summa_dns_scm__make_assoc("name", summa_make_scheme_string(rr->name)),
        summa_dns_scm__make_assoc("type", summa_make_scheme_string(summa_dns_type_name(rr->rtype))),
        summa_dns_scm__make_assoc("type-id", summa_make_scheme_integer((int64_t)rr->rtype)),
        summa_dns_scm__make_assoc("class", summa_make_scheme_integer((int64_t)rr->rclass)),
        summa_dns_scm__make_assoc("ttl", summa_make_scheme_integer((int64_t)rr->ttl)),
        summa_dns_scm__make_assoc("data", summa_make_scheme_string(fmt)),
        summa_dns_scm__make_assoc(
            "rdata", summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(rr->rdata, rr->rdlength))),
    };
    SummaSchemeValue alist = summa_scheme_list_from_array(base, 7u);

    if (rr->rtype == SUMMA_DNS_TYPE_MX) {
        alist = summa_scheme_pair_make(
            summa_dns_scm__make_assoc("exchange", summa_make_scheme_string(rr->as.mx.exchange)), alist);
        alist = summa_scheme_pair_make(
            summa_dns_scm__make_assoc("preference", summa_make_scheme_integer((int64_t)rr->as.mx.preference)), alist);
    } else if (rr->rtype == SUMMA_DNS_TYPE_SRV) {
        alist = summa_scheme_pair_make(
            summa_dns_scm__make_assoc("target", summa_make_scheme_string(rr->as.srv.target)), alist);
        alist = summa_scheme_pair_make(
            summa_dns_scm__make_assoc("port", summa_make_scheme_integer((int64_t)rr->as.srv.port)), alist);
        alist = summa_scheme_pair_make(
            summa_dns_scm__make_assoc("weight", summa_make_scheme_integer((int64_t)rr->as.srv.weight)), alist);
        alist = summa_scheme_pair_make(
            summa_dns_scm__make_assoc("priority", summa_make_scheme_integer((int64_t)rr->as.srv.priority)), alist);
    } else if (rr->rtype == SUMMA_DNS_TYPE_TXT) {
        SummaSchemeValue tv = {
            .type = SummaSchemeStringType,
            .value.string.value =
                summa_scheme_string_make_n(rr->as.txt.text ? rr->as.txt.text : "", rr->as.txt.text_len),
        };
        alist = summa_scheme_pair_make(summa_dns_scm__make_assoc("text", tv), alist);
    }
    return alist;
}

static SummaSchemeValue summa_dns_scm__msg_to_scheme(const SummaDnsMessage* msg) {
    SummaSchemeValue qs = summa_make_scheme_null();
    for (size_t i = msg->question_count; i > 0u; --i) {
        const SummaDnsQuestion* q     = &msg->questions[i - 1u];
        SummaSchemeValue        qi[4] = {
            summa_dns_scm__make_assoc("name", summa_make_scheme_string(q->name)),
            summa_dns_scm__make_assoc("type", summa_make_scheme_string(summa_dns_type_name(q->qtype))),
            summa_dns_scm__make_assoc("type-id", summa_make_scheme_integer((int64_t)q->qtype)),
            summa_dns_scm__make_assoc("class", summa_make_scheme_integer((int64_t)q->qclass)),
        };
        qs = summa_scheme_pair_make(summa_scheme_list_from_array(qi, 4u), qs);
    }

    SummaSchemeValue ans = summa_make_scheme_null();
    for (size_t i = msg->answer_count; i > 0u; --i)
        ans = summa_scheme_pair_make(summa_dns_scm__rr_to_scheme(&msg->answers[i - 1u]), ans);

    SummaSchemeValue auth = summa_make_scheme_null();
    for (size_t i = msg->authority_count; i > 0u; --i)
        auth = summa_scheme_pair_make(summa_dns_scm__rr_to_scheme(&msg->authorities[i - 1u]), auth);

    SummaSchemeValue add = summa_make_scheme_null();
    for (size_t i = msg->additional_count; i > 0u; --i)
        add = summa_scheme_pair_make(summa_dns_scm__rr_to_scheme(&msg->additionals[i - 1u]), add);

    SummaSchemeValue items[12] = {
        summa_dns_scm__make_assoc("id", summa_make_scheme_integer((int64_t)msg->header.id)),
        summa_dns_scm__make_assoc("qr?", summa_make_scheme_boolean(msg->header.qr)),
        summa_dns_scm__make_assoc("opcode", summa_make_scheme_integer((int64_t)msg->header.opcode)),
        summa_dns_scm__make_assoc("aa?", summa_make_scheme_boolean(msg->header.aa)),
        summa_dns_scm__make_assoc("tc?", summa_make_scheme_boolean(msg->header.tc)),
        summa_dns_scm__make_assoc("rd?", summa_make_scheme_boolean(msg->header.rd)),
        summa_dns_scm__make_assoc("ra?", summa_make_scheme_boolean(msg->header.ra)),
        summa_dns_scm__make_assoc("rcode", summa_make_scheme_symbol(summa_dns_rcode_name(msg->header.rcode))),
        summa_dns_scm__make_assoc("questions", qs),
        summa_dns_scm__make_assoc("answers", ans),
        summa_dns_scm__make_assoc("authorities", auth),
        summa_dns_scm__make_assoc("additionals", add),
    };
    return summa_scheme_list_from_array(items, 12u);
}

static SummaSchemeError summa_dns_scm__native_type_to_num([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("dns-type->number - expects 1 argument");
    uint16_t t = 0u;
    if (summa_dns_scm__parse_type(&args->value[0], &t))
        *out = summa_make_scheme_integer((int64_t)t);
    else
        *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_dns_scm__native_num_to_type([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("dns-number->type - expects 1 integer argument");
    int64_t n = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &n) || n < 0 || n > 65535) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const char* name = summa_dns_type_name((uint16_t)n);
    if (strcmp(name, "UNKNOWN") == 0)
        *out = summa_make_scheme_boolean(false);
    else
        *out = summa_make_scheme_string(name);
    return summa_success();
}

static SummaSchemeError summa_dns_scm__native_parse_resolv([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("dns-parse-resolv-conf - expects 1 string argument");
    }
    char             servers[16][64];
    size_t           count = summa_dns_parse_resolv_conf(args->value[0].value.string.value->value, servers, 16u);
    SummaSchemeValue list  = summa_make_scheme_null();
    for (size_t i = count; i > 0u; --i)
        list = summa_scheme_pair_make(summa_make_scheme_string(servers[i - 1u]), list);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_dns_scm__native_encode_query([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 3u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("dns-encode-query - expects (domain [type [opts]])");
    }
    uint16_t qtype = SUMMA_DNS_TYPE_A;
    if (args->length >= 2u && !summa_dns_scm__parse_type(&args->value[1], &qtype))
        return summa_make_error("dns-encode-query - invalid DNS record type");

    uint16_t id        = 1u;
    bool     rd        = true;
    uint16_t edns_size = SUMMA_DNS_DEFAULT_EDNS_SIZE;
    if (args->length == 3u && args->value[2].type == SummaSchemePairType) {
        SummaSchemeValue cur = args->value[2];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            SummaSchemeValue        tmp   = {0};
            const SummaSchemeValue* v     = summa_dns_scm__entry_val(entry, &tmp);
            if (entry->type == SummaSchemePairType && v) {
                const SummaSchemeValue* k  = &entry->value.pair->car;
                int64_t                 iv = 0;
                if (summa_dns_scm__key_matches(k, "id") && summa_scheme_number_to_i64(v, &iv) && iv >= 0 &&
                    iv <= 65535) {
                    id = (uint16_t)iv;
                } else if (summa_dns_scm__key_matches(k, "rd?")) {
                    rd = summa_scheme_truthy(v);
                } else if (summa_dns_scm__key_matches(k, "edns-size") && summa_scheme_number_to_i64(v, &iv) &&
                           iv >= 0 && iv <= 65535) {
                    edns_size = (uint16_t)iv;
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    uint8_t*       buf = nullptr;
    size_t         len = 0u;
    SummaDnsStatus st =
        summa_dns_build_query(args->value[0].value.string.value->value, qtype, id, rd, edns_size, &buf, &len);
    if (st != SUMMA_DNS_OK) {
        snprintf(SUMMA_DNS_SCM__ERR, sizeof(SUMMA_DNS_SCM__ERR), "dns-encode-query - %s", summa_dns_status_str(st));
        return summa_make_error(SUMMA_DNS_SCM__ERR);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(buf, len));
    free(buf);
    return summa_success();
}

static SummaSchemeError summa_dns_scm__native_decode_msg([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("dns-decode-message - expects 1 bytevector argument");
    }
    SummaDnsMessage msg;
    SummaDnsStatus  st = summa_dns_decode_message(
        args->value[0].value.bytevector.value->data, args->value[0].value.bytevector.value->length, &msg);
    if (st != SUMMA_DNS_OK) {
        snprintf(SUMMA_DNS_SCM__ERR, sizeof(SUMMA_DNS_SCM__ERR), "dns-decode-message - %s", summa_dns_status_str(st));
        return summa_make_error(SUMMA_DNS_SCM__ERR);
    }
    *out = summa_dns_scm__msg_to_scheme(&msg);
    summa_dns_message_free(&msg);
    return summa_success();
}

static SummaSchemeError summa_dns_scm__native_resolve([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 3u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !args->value[0].value.string.value->value) {
        return summa_make_error("dns-resolve - expects (domain [type [opts]])");
    }
    uint16_t qtype = SUMMA_DNS_TYPE_A;
    if (args->length >= 2u && !summa_dns_scm__parse_type(&args->value[1], &qtype))
        return summa_make_error("dns-resolve - invalid DNS record type");

    SummaDnsResolverConfig cfg         = summa_dns_resolver_config_default();
    char                   server[128] = "";
    if (args->length == 3u && args->value[2].type == SummaSchemePairType) {
        SummaSchemeValue cur = args->value[2];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            SummaSchemeValue        tmp   = {0};
            const SummaSchemeValue* v     = summa_dns_scm__entry_val(entry, &tmp);
            if (entry->type == SummaSchemePairType && v) {
                const SummaSchemeValue* k  = &entry->value.pair->car;
                int64_t                 iv = 0;
                if (summa_dns_scm__key_matches(k, "server") && v->type == SummaSchemeStringType &&
                    v->value.string.value && v->value.string.value->value) {
                    snprintf(server, sizeof(server), "%.127s", v->value.string.value->value);
                    cfg.server_host = server;
                } else if (summa_dns_scm__key_matches(k, "port") && summa_scheme_number_to_i64(v, &iv) && iv > 0 &&
                           iv <= 65535) {
                    cfg.server_port = (uint16_t)iv;
                } else if (summa_dns_scm__key_matches(k, "timeout-ms") && summa_scheme_number_to_i64(v, &iv) &&
                           iv > 0) {
                    cfg.timeout_ms = (int)iv;
                } else if (summa_dns_scm__key_matches(k, "retries") && summa_scheme_number_to_i64(v, &iv) && iv >= 0) {
                    cfg.retries = (int)iv;
                } else if (summa_dns_scm__key_matches(k, "tcp?")) {
                    cfg.use_tcp = summa_scheme_truthy(v);
                } else if (summa_dns_scm__key_matches(k, "edns?")) {
                    cfg.edns0 = summa_scheme_truthy(v);
                } else if (summa_dns_scm__key_matches(k, "edns-size") && summa_scheme_number_to_i64(v, &iv) &&
                           iv >= 0 && iv <= 65535) {
                    cfg.edns_udp_size = (uint16_t)iv;
                } else if (summa_dns_scm__key_matches(k, "rd?")) {
                    cfg.recursion_desired = summa_scheme_truthy(v);
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    SummaDnsMessage msg;
    SummaDnsStatus  st = summa_dns_resolve(&cfg, args->value[0].value.string.value->value, qtype, &msg);
    if (st != SUMMA_DNS_OK) {
        snprintf(SUMMA_DNS_SCM__ERR, sizeof(SUMMA_DNS_SCM__ERR), "dns-resolve - %s", summa_dns_status_str(st));
        return summa_make_error(SUMMA_DNS_SCM__ERR);
    }
    *out = summa_dns_scm__msg_to_scheme(&msg);
    summa_dns_message_free(&msg);
    return summa_success();
}

bool summa_dns_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"dns-type->number", summa_dns_scm__native_type_to_num},
        {"dns-number->type", summa_dns_scm__native_num_to_type},
        {"dns-parse-resolv-conf", summa_dns_scm__native_parse_resolv},
        {"dns-encode-query", summa_dns_scm__native_encode_query},
        {"dns-decode-message", summa_dns_scm__native_decode_msg},
        {"dns-resolve", summa_dns_scm__native_resolve},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_DNS_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DNS_SCHEME_IMPLEMENTATION */
