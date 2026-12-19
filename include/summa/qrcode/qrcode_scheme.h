#ifndef SUMMA_QRCODE_SCHEME_H
#define SUMMA_QRCODE_SCHEME_H

/*
 * summa/qrcode/qrcode_scheme.h — (summa qrcode) R7RS Scheme bindings.
 *
 * Exposes:
 *   qr-encode, qr->svg, qr->utf8, qr->pbm
 *
 * Zero external dependencies. C23.
 * Define SUMMA_QRCODE_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_QRCODE_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/qrcode/qrcode.h>

bool summa_qr_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_QRCODE_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_QRCODE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_QRCODE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_QRCODE_SCHEME_IMPLEMENTATION_ONCE

#include <string.h>

static bool summa_qr_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_qr_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static void summa_qr_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static const char* summa_qr_scm__ecc_sym(SummaQrEcc ecc) {
    switch (ecc) {
    case SUMMA_QR_ECC_LOW:
        return "L";
    case SUMMA_QR_ECC_MEDIUM:
        return "M";
    case SUMMA_QR_ECC_QUARTILE:
        return "Q";
    case SUMMA_QR_ECC_HIGH:
        return "H";
    }
    return "M";
}

static const char* summa_qr_scm__mode_sym(SummaQrMode mode) {
    switch (mode) {
    case SUMMA_QR_MODE_NUMERIC:
        return "numeric";
    case SUMMA_QR_MODE_ALPHANUMERIC:
        return "alphanumeric";
    case SUMMA_QR_MODE_BYTE:
    case SUMMA_QR_MODE_AUTO:
        return "byte";
    }
    return "byte";
}

static bool
summa_qr_scm__parse_opts(const SummaSchemeValue* v, SummaQrOptions* qo, int* quiet_zone, int* scale, bool* invert) {
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            return false;
        }
        const SummaSchemeValue* k   = &kv->value.pair->car;
        const SummaSchemeValue* val = &kv->value.pair->cdr;
        if (summa_qr_scm__is_sym(k, "ecc")) {
            if (summa_qr_scm__is_sym(val, "L")) {
                qo->ecc = SUMMA_QR_ECC_LOW;
            } else if (summa_qr_scm__is_sym(val, "M")) {
                qo->ecc = SUMMA_QR_ECC_MEDIUM;
            } else if (summa_qr_scm__is_sym(val, "Q")) {
                qo->ecc = SUMMA_QR_ECC_QUARTILE;
            } else if (summa_qr_scm__is_sym(val, "H")) {
                qo->ecc = SUMMA_QR_ECC_HIGH;
            } else {
                return false;
            }
        } else if (summa_qr_scm__is_sym(k, "mask") && val->type == SummaSchemeIntegerType) {
            qo->mask = (int)val->value.integer.value;
        } else if (summa_qr_scm__is_sym(k, "min-version") && val->type == SummaSchemeIntegerType) {
            qo->min_version = (int)val->value.integer.value;
        } else if (summa_qr_scm__is_sym(k, "max-version") && val->type == SummaSchemeIntegerType) {
            qo->max_version = (int)val->value.integer.value;
        } else if (summa_qr_scm__is_sym(k, "boost-ecc?") && val->type == SummaSchemeBooleanType) {
            qo->boost_ecc = val->value.boolean.value;
        } else if (quiet_zone && summa_qr_scm__is_sym(k, "quiet-zone") && val->type == SummaSchemeIntegerType) {
            *quiet_zone = (int)val->value.integer.value;
        } else if (scale && summa_qr_scm__is_sym(k, "scale") && val->type == SummaSchemeIntegerType) {
            *scale = (int)val->value.integer.value;
        } else if (invert && summa_qr_scm__is_sym(k, "invert?") && val->type == SummaSchemeBooleanType) {
            *invert = val->value.boolean.value;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static SummaSchemeError summa_qr_scm_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("qr-encode - expects (text [opts])");
    }
    SummaQrOptions qo = summa_qr_options_default();
    if (args->length == 2u && !summa_qr_scm__parse_opts(&args->value[1], &qo, nullptr, nullptr, nullptr)) {
        return summa_make_error("qr-encode - invalid opts alist");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaQrCode  qr  = {0};
    SummaQrError err = summa_qr_encode((const uint8_t*)s->value, s->length, &qo, &qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }

    SummaList rows = summa_scheme_list_make_with_capacity((size_t)qr.size);
    if (!rows) {
        summa_qr_free(&qr);
        return summa_make_error("qr-encode - out of memory");
    }
    for (int y = 0; y < qr.size; ++y) {
        SummaList row = summa_scheme_list_make_with_capacity((size_t)qr.size);
        if (!row) {
            SummaSchemeValue wrap = summa_make_scheme_vector(rows);
            summa_scheme_value_free(&wrap);
            summa_qr_free(&qr);
            return summa_make_error("qr-encode - out of memory");
        }
        for (int x = 0; x < qr.size; ++x) {
            SummaSchemeValue bit = summa_make_scheme_integer(summa_qr_get_module(&qr, x, y) ? 1 : 0);
            summa_list_push(row, &bit);
        }
        SummaSchemeValue rv = summa_make_scheme_vector(row);
        summa_list_push(rows, &rv);
    }

    SummaSchemeValue alist = summa_make_scheme_null();
    summa_qr_scm__push_kv(&alist, "matrix", summa_make_scheme_vector(rows));
    summa_qr_scm__push_kv(&alist, "mode", summa_make_scheme_symbol(summa_qr_scm__mode_sym(qr.mode)));
    summa_qr_scm__push_kv(&alist, "ecc", summa_make_scheme_symbol(summa_qr_scm__ecc_sym(qr.ecc)));
    summa_qr_scm__push_kv(&alist, "mask", summa_make_scheme_integer(qr.mask));
    summa_qr_scm__push_kv(&alist, "size", summa_make_scheme_integer(qr.size));
    summa_qr_scm__push_kv(&alist, "version", summa_make_scheme_integer(qr.version));
    summa_qr_free(&qr);
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_qr_scm_to_svg([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("qr->svg - expects (text [opts])");
    }
    SummaQrOptions qo = summa_qr_options_default();
    int            qz = 4;
    if (args->length == 2u && !summa_qr_scm__parse_opts(&args->value[1], &qo, &qz, nullptr, nullptr)) {
        return summa_make_error("qr->svg - invalid opts alist");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaQrCode  qr  = {0};
    SummaQrError err = summa_qr_encode((const uint8_t*)s->value, s->length, &qo, &qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }
    SummaQrBuffer buf = {0};
    err               = summa_qr_to_svg(&qr, qz, &buf);
    summa_qr_free(&qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }
    bool ok = summa_qr_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_qr_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("qr->svg - out of memory");
}

static SummaSchemeError summa_qr_scm_to_utf8([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("qr->utf8 - expects (text [opts])");
    }
    SummaQrOptions qo     = summa_qr_options_default();
    int            qz     = 2;
    bool           invert = false;
    if (args->length == 2u && !summa_qr_scm__parse_opts(&args->value[1], &qo, &qz, nullptr, &invert)) {
        return summa_make_error("qr->utf8 - invalid opts alist");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaQrCode  qr  = {0};
    SummaQrError err = summa_qr_encode((const uint8_t*)s->value, s->length, &qo, &qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }
    SummaQrBuffer buf = {0};
    err               = summa_qr_to_utf8(&qr, qz, invert, &buf);
    summa_qr_free(&qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }
    bool ok = summa_qr_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_qr_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("qr->utf8 - out of memory");
}

static SummaSchemeError summa_qr_scm_to_pbm([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("qr->pbm - expects (text [opts])");
    }
    SummaQrOptions qo    = summa_qr_options_default();
    int            qz    = 4;
    int            scale = 1;
    if (args->length == 2u && !summa_qr_scm__parse_opts(&args->value[1], &qo, &qz, &scale, nullptr)) {
        return summa_make_error("qr->pbm - invalid opts alist");
    }
    SummaString  s   = args->value[0].value.string.value;
    SummaQrCode  qr  = {0};
    SummaQrError err = summa_qr_encode((const uint8_t*)s->value, s->length, &qo, &qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }
    SummaQrBuffer buf = {0};
    err               = summa_qr_to_pbm(&qr, qz, scale, &buf);
    summa_qr_free(&qr);
    if (err != SUMMA_QR_OK) {
        return summa_make_error(summa_qr_error_str(err));
    }
    bool ok = summa_qr_scm__make_str(buf.data ? buf.data : "", buf.len, out);
    summa_qr_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("qr->pbm - out of memory");
}

bool summa_qr_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"qr-encode", summa_qr_scm_encode},
        {"qr->svg", summa_qr_scm_to_svg},
        {"qr->utf8", summa_qr_scm_to_utf8},
        {"qr->pbm", summa_qr_scm_to_pbm},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_QRCODE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_QRCODE_SCHEME_IMPLEMENTATION */
