#ifndef SUMMA_OTP_SCHEME_H
#define SUMMA_OTP_SCHEME_H

/*
 * summa/otp/otp_scheme.h — (summa otp) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   otp-hotp, otp-hotp-verify, otp-totp, otp-totp-verify,
 *   otp-totp-remaining, otp-secret->base32, otp-base32->secret,
 *   otp-uri-parse, otp-uri-build
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CRYPTO_IMPLEMENTATION, SUMMA_OTP_IMPLEMENTATION,
 * SUMMA_SCHEME_IMPLEMENTATION, and SUMMA_OTP_SCHEME_IMPLEMENTATION in one
 * translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/otp/otp.h>

bool summa_otp_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_OTP_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_OTP_SCHEME_IMPLEMENTATION
#ifndef SUMMA_OTP_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_OTP_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_otp_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_otp_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static void summa_otp_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static SummaSchemeError summa_otp_scm__err(const char* fn, SummaOtpStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%.48s - %.128s", fn, summa_otp_status_str(st));
    return summa_make_error(msg);
}

static bool summa_otp_scm__parse_alg(const SummaSchemeValue* v, SummaOtpAlg* out) {
    if (summa_otp_scm__is_sym(v, "sha1")) {
        *out = SUMMA_OTP_SHA1;
        return true;
    }
    if (summa_otp_scm__is_sym(v, "sha256")) {
        *out = SUMMA_OTP_SHA256;
        return true;
    }
    if (summa_otp_scm__is_sym(v, "sha512")) {
        *out = SUMMA_OTP_SHA512;
        return true;
    }
    return false;
}

static SummaOtpStatus summa_otp_scm__extract_secret(const SummaSchemeValue* v, uint8_t** out_buf, size_t* out_len) {
    *out_buf = nullptr;
    *out_len = 0u;
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        SummaSchemeBytevectorData bv = v->value.bytevector.value;
        if (bv->length == 0u) {
            return SUMMA_OTP_ERR_INVALID_SECRET;
        }
        uint8_t* copy = (uint8_t*)malloc(bv->length);
        if (!copy) {
            return SUMMA_OTP_ERR_OUT_OF_MEMORY;
        }
        memcpy(copy, bv->data, bv->length);
        *out_buf = copy;
        *out_len = bv->length;
        return SUMMA_OTP_OK;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        SummaString s = v->value.string.value;
        if (s->length == 0u) {
            return SUMMA_OTP_ERR_INVALID_SECRET;
        }
        uint8_t* buf = (uint8_t*)malloc(s->length);
        if (!buf) {
            return SUMMA_OTP_ERR_OUT_OF_MEMORY;
        }
        size_t         len = 0u;
        SummaOtpStatus st  = summa_otp_secret_decode_base32(s->value, s->length, buf, s->length, &len);
        if (st != SUMMA_OTP_OK) {
            summa_crypto_wipe(buf, s->length);
            free(buf);
            return st;
        }
        *out_buf = buf;
        *out_len = len;
        return SUMMA_OTP_OK;
    }
    return SUMMA_OTP_ERR_INVALID_SECRET;
}

static void summa_otp_scm__free_secret(uint8_t* buf, size_t len) {
    if (buf) {
        summa_crypto_wipe(buf, len);
        free(buf);
    }
}

static SummaSchemeError summa_otp_scm_hotp([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 4u || args->value[1].type != SummaSchemeIntegerType ||
        args->value[1].value.integer.value < 0) {
        return summa_make_error("otp-hotp - expects (secret counter [digits [alg]])");
    }
    uint32_t    digits = 6u;
    SummaOtpAlg alg    = SUMMA_OTP_SHA1;
    if (args->length >= 3u) {
        if (args->value[2].type != SummaSchemeIntegerType || args->value[2].value.integer.value < 6 ||
            args->value[2].value.integer.value > 9) {
            return summa_make_error("otp-hotp - digits must be 6..9");
        }
        digits = (uint32_t)args->value[2].value.integer.value;
    }
    if (args->length == 4u && !summa_otp_scm__parse_alg(&args->value[3], &alg)) {
        return summa_make_error("otp-hotp - alg must be 'sha1, 'sha256, or 'sha512");
    }
    uint8_t*       secret = nullptr;
    size_t         slen   = 0u;
    SummaOtpStatus st     = summa_otp_scm__extract_secret(&args->value[0], &secret, &slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-hotp", st);
    }
    char code[16];
    st = summa_otp_hotp_str(
        secret, slen, (uint64_t)args->value[1].value.integer.value, alg, digits, code, sizeof(code));
    summa_otp_scm__free_secret(secret, slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-hotp", st);
    }
    bool ok = summa_otp_scm__make_str(code, (size_t)digits, out);
    summa_crypto_wipe(code, sizeof(code));
    return ok ? summa_success() : summa_otp_scm__err("otp-hotp", SUMMA_OTP_ERR_OUT_OF_MEMORY);
}

static SummaSchemeError summa_otp_scm_hotp_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length < 3u || args->length > 6u || args->value[1].type != SummaSchemeIntegerType ||
        args->value[1].value.integer.value < 0 || args->value[2].type != SummaSchemeStringType ||
        !args->value[2].value.string.value) {
        return summa_make_error("otp-hotp-verify - expects (secret counter code [lookahead [digits [alg]]])");
    }
    uint64_t    lookahead = 0u;
    uint32_t    digits    = 6u;
    SummaOtpAlg alg       = SUMMA_OTP_SHA1;
    if (args->length >= 4u) {
        if (args->value[3].type != SummaSchemeIntegerType || args->value[3].value.integer.value < 0) {
            return summa_make_error("otp-hotp-verify - lookahead must be non-negative integer");
        }
        lookahead = (uint64_t)args->value[3].value.integer.value;
    }
    if (args->length >= 5u) {
        if (args->value[4].type != SummaSchemeIntegerType || args->value[4].value.integer.value < 6 ||
            args->value[4].value.integer.value > 9) {
            return summa_make_error("otp-hotp-verify - digits must be 6..9");
        }
        digits = (uint32_t)args->value[4].value.integer.value;
    }
    if (args->length == 6u && !summa_otp_scm__parse_alg(&args->value[5], &alg)) {
        return summa_make_error("otp-hotp-verify - alg must be 'sha1, 'sha256, or 'sha512");
    }
    uint8_t*       secret = nullptr;
    size_t         slen   = 0u;
    SummaOtpStatus st     = summa_otp_scm__extract_secret(&args->value[0], &secret, &slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-hotp-verify", st);
    }
    bool     valid   = false;
    uint64_t matched = 0u;
    st               = summa_otp_hotp_verify(secret,
                                             slen,
                                             (uint64_t)args->value[1].value.integer.value,
                                             lookahead,
                                             alg,
                                             digits,
                                             args->value[2].value.string.value->value,
                                             &valid,
                                             &matched);
    summa_otp_scm__free_secret(secret, slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-hotp-verify", st);
    }
    *out = valid ? summa_make_scheme_integer((int64_t)matched) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_otp_scm_totp([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 5u || args->value[1].type != SummaSchemeIntegerType) {
        return summa_make_error("otp-totp - expects (secret unix-time [period [digits [alg]]])");
    }
    uint32_t    period = 30u;
    uint32_t    digits = 6u;
    SummaOtpAlg alg    = SUMMA_OTP_SHA1;
    if (args->length >= 3u) {
        if (args->value[2].type != SummaSchemeIntegerType || args->value[2].value.integer.value < 1) {
            return summa_make_error("otp-totp - period must be positive integer");
        }
        period = (uint32_t)args->value[2].value.integer.value;
    }
    if (args->length >= 4u) {
        if (args->value[3].type != SummaSchemeIntegerType || args->value[3].value.integer.value < 6 ||
            args->value[3].value.integer.value > 9) {
            return summa_make_error("otp-totp - digits must be 6..9");
        }
        digits = (uint32_t)args->value[3].value.integer.value;
    }
    if (args->length == 5u && !summa_otp_scm__parse_alg(&args->value[4], &alg)) {
        return summa_make_error("otp-totp - alg must be 'sha1, 'sha256, or 'sha512");
    }
    uint8_t*       secret = nullptr;
    size_t         slen   = 0u;
    SummaOtpStatus st     = summa_otp_scm__extract_secret(&args->value[0], &secret, &slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-totp", st);
    }
    char code[16];
    st = summa_otp_totp_str(
        secret, slen, args->value[1].value.integer.value, 0, period, alg, digits, code, sizeof(code));
    summa_otp_scm__free_secret(secret, slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-totp", st);
    }
    bool ok = summa_otp_scm__make_str(code, (size_t)digits, out);
    summa_crypto_wipe(code, sizeof(code));
    return ok ? summa_success() : summa_otp_scm__err("otp-totp", SUMMA_OTP_ERR_OUT_OF_MEMORY);
}

static SummaSchemeError summa_otp_scm_totp_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length < 3u || args->length > 6u || args->value[1].type != SummaSchemeIntegerType ||
        args->value[2].type != SummaSchemeStringType || !args->value[2].value.string.value) {
        return summa_make_error("otp-totp-verify - expects (secret unix-time code [skew [period [digits [alg]]]])");
    }
    uint32_t    skew   = 1u;
    uint32_t    period = 30u;
    uint32_t    digits = 6u;
    SummaOtpAlg alg    = SUMMA_OTP_SHA1;
    if (args->length >= 4u) {
        if (args->value[3].type != SummaSchemeIntegerType || args->value[3].value.integer.value < 0) {
            return summa_make_error("otp-totp-verify - skew must be non-negative integer");
        }
        skew = (uint32_t)args->value[3].value.integer.value;
    }
    if (args->length >= 5u) {
        if (args->value[4].type != SummaSchemeIntegerType || args->value[4].value.integer.value < 1) {
            return summa_make_error("otp-totp-verify - period must be positive integer");
        }
        period = (uint32_t)args->value[4].value.integer.value;
    }
    if (args->length == 6u) {
        if (args->value[5].type == SummaSchemeIntegerType) {
            if (args->value[5].value.integer.value < 6 || args->value[5].value.integer.value > 9) {
                return summa_make_error("otp-totp-verify - digits must be 6..9");
            }
            digits = (uint32_t)args->value[5].value.integer.value;
        } else if (!summa_otp_scm__parse_alg(&args->value[5], &alg)) {
            return summa_make_error("otp-totp-verify - invalid 6th argument");
        }
    }
    uint8_t*       secret = nullptr;
    size_t         slen   = 0u;
    SummaOtpStatus st     = summa_otp_scm__extract_secret(&args->value[0], &secret, &slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-totp-verify", st);
    }
    bool    valid  = false;
    int64_t offset = 0;
    st             = summa_otp_totp_verify(secret,
                                           slen,
                                           args->value[1].value.integer.value,
                                           0,
                                           period,
                                           skew,
                                           alg,
                                           digits,
                                           args->value[2].value.string.value->value,
                                           &valid,
                                           &offset);
    summa_otp_scm__free_secret(secret, slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-totp-verify", st);
    }
    *out = valid ? summa_make_scheme_integer(offset) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_otp_scm_totp_verify7([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length < 3u || args->length > 7u || args->value[1].type != SummaSchemeIntegerType ||
        args->value[2].type != SummaSchemeStringType || !args->value[2].value.string.value) {
        return summa_make_error("otp-totp-verify - expects (secret unix-time code [skew [period [digits [alg]]]])");
    }
    if (args->length <= 6u) {
        return summa_otp_scm_totp_verify(env, args, userdata, out);
    }
    if (args->value[3].type != SummaSchemeIntegerType || args->value[3].value.integer.value < 0 ||
        args->value[4].type != SummaSchemeIntegerType || args->value[4].value.integer.value < 1 ||
        args->value[5].type != SummaSchemeIntegerType || args->value[5].value.integer.value < 6 ||
        args->value[5].value.integer.value > 9) {
        return summa_make_error("otp-totp-verify - invalid numeric parameter");
    }
    SummaOtpAlg alg = SUMMA_OTP_SHA1;
    if (!summa_otp_scm__parse_alg(&args->value[6], &alg)) {
        return summa_make_error("otp-totp-verify - alg must be 'sha1, 'sha256, or 'sha512");
    }
    uint8_t*       secret = nullptr;
    size_t         slen   = 0u;
    SummaOtpStatus st     = summa_otp_scm__extract_secret(&args->value[0], &secret, &slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-totp-verify", st);
    }
    bool    valid  = false;
    int64_t offset = 0;
    st             = summa_otp_totp_verify(secret,
                                           slen,
                                           args->value[1].value.integer.value,
                                           0,
                                           (uint32_t)args->value[4].value.integer.value,
                                           (uint32_t)args->value[3].value.integer.value,
                                           alg,
                                           (uint32_t)args->value[5].value.integer.value,
                                           args->value[2].value.string.value->value,
                                           &valid,
                                           &offset);
    summa_otp_scm__free_secret(secret, slen);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-totp-verify", st);
    }
    *out = valid ? summa_make_scheme_integer(offset) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_otp_scm_totp_remaining([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeIntegerType) {
        return summa_make_error("otp-totp-remaining - expects (unix-time [period])");
    }
    uint32_t period = 30u;
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeIntegerType || args->value[1].value.integer.value < 1) {
            return summa_make_error("otp-totp-remaining - period must be positive integer");
        }
        period = (uint32_t)args->value[1].value.integer.value;
    }
    *out = summa_make_scheme_integer((int64_t)summa_otp_totp_remaining(args->value[0].value.integer.value, 0, period));
    return summa_success();
}

static SummaSchemeError summa_otp_scm_secret_to_b32([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("otp-secret->base32 - expects (bytevector)");
    }
    SummaSchemeBytevectorData bv  = args->value[0].value.bytevector.value;
    size_t                    cap = ((bv->length * 8u + 4u) / 5u) + 1u;
    char*                     buf = (char*)malloc(cap);
    if (!buf) {
        return summa_otp_scm__err("otp-secret->base32", SUMMA_OTP_ERR_OUT_OF_MEMORY);
    }
    size_t         len = 0u;
    SummaOtpStatus st  = summa_otp_secret_encode_base32(bv->data, bv->length, false, buf, cap, &len);
    if (st != SUMMA_OTP_OK) {
        summa_crypto_wipe(buf, cap);
        free(buf);
        return summa_otp_scm__err("otp-secret->base32", st);
    }
    bool ok = summa_otp_scm__make_str(buf, len, out);
    summa_crypto_wipe(buf, cap);
    free(buf);
    return ok ? summa_success() : summa_otp_scm__err("otp-secret->base32", SUMMA_OTP_ERR_OUT_OF_MEMORY);
}

static SummaSchemeError summa_otp_scm_b32_to_secret([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("otp-base32->secret - expects (string)");
    }
    SummaString s   = args->value[0].value.string.value;
    uint8_t*    buf = (uint8_t*)malloc(s->length > 0u ? s->length : 1u);
    if (!buf) {
        return summa_otp_scm__err("otp-base32->secret", SUMMA_OTP_ERR_OUT_OF_MEMORY);
    }
    size_t         len = 0u;
    SummaOtpStatus st  = summa_otp_secret_decode_base32(s->value, s->length, buf, s->length, &len);
    if (st != SUMMA_OTP_OK) {
        summa_crypto_wipe(buf, s->length > 0u ? s->length : 1u);
        free(buf);
        return summa_otp_scm__err("otp-base32->secret", st);
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(buf, len);
    summa_crypto_wipe(buf, s->length > 0u ? s->length : 1u);
    free(buf);
    if (!bv) {
        return summa_otp_scm__err("otp-base32->secret", SUMMA_OTP_ERR_OUT_OF_MEMORY);
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_otp_scm_uri_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("otp-uri-parse - expects (uri-string)");
    }
    SummaString    s = args->value[0].value.string.value;
    SummaOtpUri    uri;
    SummaOtpStatus st = summa_otp_uri_parse(s->value, s->length, &uri);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-uri-parse", st);
    }

    SummaSchemeValue          label_v = summa_make_scheme_unspecified();
    SummaSchemeValue          acc_v   = summa_make_scheme_unspecified();
    SummaSchemeValue          iss_v   = summa_make_scheme_boolean(false);
    SummaSchemeBytevectorData bv      = summa_scheme_bytevector_make_from_bytes(uri.secret, uri.secret_len);
    bool ok = bv != nullptr &&
              summa_otp_scm__make_str(uri.label ? uri.label : "", uri.label ? strlen(uri.label) : 0u, &label_v) &&
              summa_otp_scm__make_str(uri.account ? uri.account : "", uri.account ? strlen(uri.account) : 0u, &acc_v);
    if (ok && uri.issuer) {
        ok = summa_otp_scm__make_str(uri.issuer, strlen(uri.issuer), &iss_v);
    }
    if (!ok) {
        if (bv) {
            SummaSchemeValue tmp = summa_make_scheme_bytevector(bv);
            summa_scheme_value_free(&tmp);
        }
        summa_scheme_value_free(&label_v);
        summa_scheme_value_free(&acc_v);
        summa_scheme_value_free(&iss_v);
        summa_otp_uri_free(&uri);
        return summa_otp_scm__err("otp-uri-parse", SUMMA_OTP_ERR_OUT_OF_MEMORY);
    }

    const char* alg_sym = uri.alg == SUMMA_OTP_SHA256 ? "sha256" : (uri.alg == SUMMA_OTP_SHA512 ? "sha512" : "sha1");
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_otp_scm__push_kv(&alist, "counter", summa_make_scheme_integer((int64_t)uri.counter));
    summa_otp_scm__push_kv(&alist, "period", summa_make_scheme_integer((int64_t)uri.period));
    summa_otp_scm__push_kv(&alist, "digits", summa_make_scheme_integer((int64_t)uri.digits));
    summa_otp_scm__push_kv(&alist, "alg", summa_make_scheme_symbol(alg_sym));
    summa_otp_scm__push_kv(&alist, "secret", summa_make_scheme_bytevector(bv));
    summa_otp_scm__push_kv(&alist, "account", acc_v);
    summa_otp_scm__push_kv(&alist, "issuer", iss_v);
    summa_otp_scm__push_kv(&alist, "label", label_v);
    summa_otp_scm__push_kv(&alist, "kind", summa_make_scheme_symbol(uri.kind == SUMMA_OTP_HOTP ? "hotp" : "totp"));
    summa_otp_uri_free(&uri);
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_otp_scm_uri_build([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("otp-uri-build - expects (alist)");
    }
    SummaOtpUri uri;
    summa_otp_uri_init(&uri);

    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair ||
            entry->value.pair->car.type != SummaSchemeSymbolType || !entry->value.pair->car.value.symbol.value) {
            summa_otp_uri_free(&uri);
            return summa_make_error("otp-uri-build - expects proper symbol-keyed alist");
        }
        const char*             k = entry->value.pair->car.value.symbol.value->value;
        const SummaSchemeValue* v = &entry->value.pair->cdr;
        if (strcmp(k, "kind") == 0) {
            if (summa_otp_scm__is_sym(v, "hotp")) {
                uri.kind = SUMMA_OTP_HOTP;
            } else if (summa_otp_scm__is_sym(v, "totp")) {
                uri.kind = SUMMA_OTP_TOTP;
            } else {
                summa_otp_uri_free(&uri);
                return summa_make_error("otp-uri-build - kind must be 'totp or 'hotp");
            }
        } else if (strcmp(k, "secret") == 0) {
            if (uri.secret) {
                summa_crypto_wipe(uri.secret, uri.secret_len);
                free(uri.secret);
                uri.secret     = nullptr;
                uri.secret_len = 0u;
            }
            SummaOtpStatus st = summa_otp_scm__extract_secret(v, &uri.secret, &uri.secret_len);
            if (st != SUMMA_OTP_OK) {
                summa_otp_uri_free(&uri);
                return summa_otp_scm__err("otp-uri-build", st);
            }
        } else if (strcmp(k, "issuer") == 0) {
            if (v->type == SummaSchemeStringType && v->value.string.value) {
                free(uri.issuer);
                uri.issuer = summa_otp__strdup_n(v->value.string.value->value, v->value.string.value->length);
            } else if (v->type != SummaSchemeBooleanType) {
                summa_otp_uri_free(&uri);
                return summa_make_error("otp-uri-build - issuer must be string or #f");
            }
        } else if (strcmp(k, "account") == 0 && v->type == SummaSchemeStringType && v->value.string.value) {
            free(uri.account);
            uri.account = summa_otp__strdup_n(v->value.string.value->value, v->value.string.value->length);
        } else if (strcmp(k, "label") == 0 && v->type == SummaSchemeStringType && v->value.string.value) {
            free(uri.label);
            uri.label = summa_otp__strdup_n(v->value.string.value->value, v->value.string.value->length);
        } else if (strcmp(k, "alg") == 0) {
            if (!summa_otp_scm__parse_alg(v, &uri.alg)) {
                summa_otp_uri_free(&uri);
                return summa_make_error("otp-uri-build - alg must be 'sha1, 'sha256, or 'sha512");
            }
        } else if (strcmp(k, "digits") == 0 && v->type == SummaSchemeIntegerType) {
            uri.digits = (uint32_t)v->value.integer.value;
        } else if (strcmp(k, "period") == 0 && v->type == SummaSchemeIntegerType && v->value.integer.value > 0) {
            uri.period = (uint32_t)v->value.integer.value;
        } else if (strcmp(k, "counter") == 0 && v->type == SummaSchemeIntegerType && v->value.integer.value >= 0) {
            uri.counter     = (uint64_t)v->value.integer.value;
            uri.has_counter = true;
        }
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        summa_otp_uri_free(&uri);
        return summa_make_error("otp-uri-build - expects proper alist");
    }

    char*          built = nullptr;
    size_t         blen  = 0u;
    SummaOtpStatus st    = summa_otp_uri_build(&uri, &built, &blen);
    summa_otp_uri_free(&uri);
    if (st != SUMMA_OTP_OK) {
        return summa_otp_scm__err("otp-uri-build", st);
    }
    bool ok = summa_otp_scm__make_str(built, blen, out);
    summa_crypto_wipe(built, blen);
    free(built);
    return ok ? summa_success() : summa_otp_scm__err("otp-uri-build", SUMMA_OTP_ERR_OUT_OF_MEMORY);
}

bool summa_otp_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"otp-hotp", summa_otp_scm_hotp},
        {"otp-hotp-verify", summa_otp_scm_hotp_verify},
        {"otp-totp", summa_otp_scm_totp},
        {"otp-totp-verify", summa_otp_scm_totp_verify7},
        {"otp-totp-remaining", summa_otp_scm_totp_remaining},
        {"otp-secret->base32", summa_otp_scm_secret_to_b32},
        {"otp-base32->secret", summa_otp_scm_b32_to_secret},
        {"otp-uri-parse", summa_otp_scm_uri_parse},
        {"otp-uri-build", summa_otp_scm_uri_build},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_OTP_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_OTP_SCHEME_IMPLEMENTATION */
