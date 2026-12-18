#ifndef SUMMA_UUID_SCHEME_H
#define SUMMA_UUID_SCHEME_H

/*
 * summa/uuid/uuid_scheme.h — (summa uuid) R7RS Scheme bindings for summa/uuid.
 *
 * Exposes:
 *   uuid-nil, uuid-max, uuid-v4, uuid-v5, uuid-v7,
 *   uuid-valid?, uuid-canonical, uuid-version, uuid-v7-timestamp-ms,
 *   uuid->bytevector, bytevector->uuid,
 *   ulid-new, ulid-valid?, ulid-timestamp-ms,
 *   ulid->bytevector, bytevector->ulid,
 *   ulid->uuid, uuid->ulid
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CRYPTO_IMPLEMENTATION, SUMMA_TIME_IMPLEMENTATION,
 * SUMMA_UUID_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_UUID_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <summa/scheme/scheme.h>
#include <summa/uuid/uuid.h>

/* Registers (summa uuid) native procedures into `env`. */
bool summa_uuid_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_UUID_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_UUID_SCHEME_IMPLEMENTATION
#ifndef SUMMA_UUID_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_UUID_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <string.h>

static SummaSchemeError summa_uuid_scm__ret_cstr(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss)
        return summa_make_error("uuid - out of memory allocating string");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_uuid_scm__ret_uuid(SummaUuid u, SummaSchemeValue* out) {
    char   buf[SUMMA_UUID_STR_BUF_SIZE];
    size_t n = summa_uuid_format(u, buf, sizeof(buf));
    if (n == 0u)
        return summa_make_error("uuid - failed formatting uuid");
    return summa_uuid_scm__ret_cstr(buf, n, out);
}

static SummaSchemeError summa_uuid_scm__ret_ulid(SummaUlid u, SummaSchemeValue* out) {
    char   buf[SUMMA_ULID_STR_BUF_SIZE];
    size_t n = summa_ulid_format(u, buf, sizeof(buf));
    if (n == 0u)
        return summa_make_error("uuid - failed formatting ulid");
    return summa_uuid_scm__ret_cstr(buf, n, out);
}

static SummaSchemeError summa_uuid_scm__ret_bv16(const uint8_t bytes[16], SummaSchemeValue* out) {
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(bytes, 16u);
    if (!bv)
        return summa_make_error("uuid - out of memory allocating bytevector");
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static bool summa_uuid_scm__str(const SummaSchemeValue* v, const char** out_ptr, size_t* out_len) {
    if (!v || v->type != SummaSchemeStringType || !v->value.string.value)
        return false;
    *out_ptr = v->value.string.value->value ? v->value.string.value->value : "";
    *out_len = v->value.string.value->length;
    return true;
}

static bool summa_uuid_scm__eq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_uuid_scm__parse_ns(const SummaSchemeValue* v, SummaUuid* out_ns) {
    if (!v || !out_ns)
        return false;

    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        const char* sym = v->value.symbol.value->value;
        if (summa_uuid_scm__eq_ci(sym, "dns")) {
            *out_ns = SUMMA_UUID_NS_DNS;
            return true;
        }
        if (summa_uuid_scm__eq_ci(sym, "url")) {
            *out_ns = SUMMA_UUID_NS_URL;
            return true;
        }
        if (summa_uuid_scm__eq_ci(sym, "oid")) {
            *out_ns = SUMMA_UUID_NS_OID;
            return true;
        }
        if (summa_uuid_scm__eq_ci(sym, "x500")) {
            *out_ns = SUMMA_UUID_NS_X500;
            return true;
        }
        return false;
    }

    if (v->type == SummaSchemeStringType && v->value.string.value) {
        const char* s = v->value.string.value->value ? v->value.string.value->value : "";
        return summa_uuid_parse(s, v->value.string.value->length, out_ns);
    }

    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value &&
        v->value.bytevector.value->length == 16u) {
        memcpy(out_ns->bytes, v->value.bytevector.value->data, 16u);
        return true;
    }

    return false;
}

/* ── UUID Natives ─────────────────────────────────────────────────────────── */

static SummaSchemeError summa_uuid_scm_nil([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("uuid-nil - expects 0 arguments");
    return summa_uuid_scm__ret_uuid(SUMMA_UUID_NIL, out);
}

static SummaSchemeError summa_uuid_scm_max([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("uuid-max - expects 0 arguments");
    return summa_uuid_scm__ret_uuid(SUMMA_UUID_MAX, out);
}

static SummaSchemeError summa_uuid_scm_v4([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("uuid-v4 - expects 0 arguments");
    SummaUuid u = {0};
    if (!summa_uuid_v4(&u))
        return summa_make_error("uuid-v4 - OS CSPRNG failed");
    return summa_uuid_scm__ret_uuid(u, out);
}

static SummaSchemeError summa_uuid_scm_v5([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("uuid-v5 - expects (namespace name)");

    SummaUuid ns = {0};
    if (!summa_uuid_scm__parse_ns(&args->value[0], &ns))
        return summa_make_error("uuid-v5 - namespace must be 'dns/'url/'oid/'x500, UUID string, or 16B bytevector");

    const uint8_t* name     = nullptr;
    size_t         name_len = 0u;
    if (args->value[1].type == SummaSchemeStringType && args->value[1].value.string.value) {
        name =
            (const uint8_t*)(args->value[1].value.string.value->value ? args->value[1].value.string.value->value : "");
        name_len = args->value[1].value.string.value->length;
    } else if (args->value[1].type == SummaSchemeBytevectorType && args->value[1].value.bytevector.value) {
        name     = args->value[1].value.bytevector.value->data;
        name_len = args->value[1].value.bytevector.value->length;
    } else {
        return summa_make_error("uuid-v5 - name must be a string or bytevector");
    }

    SummaUuid u = {0};
    if (!summa_uuid_v5(ns, name, name_len, &u))
        return summa_make_error("uuid-v5 - generation failed");
    return summa_uuid_scm__ret_uuid(u, out);
}

static SummaSchemeError summa_uuid_scm_v7([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length > 1u)
        return summa_make_error("uuid-v7 - expects ([unix-ms])");

    SummaUuid u = {0};
    if (args->length == 0u) {
        if (!summa_uuid_v7(&u))
            return summa_make_error("uuid-v7 - generation failed");
    } else {
        int64_t ts_ms = 0;
        if (!summa_scheme_number_to_i64(&args->value[0], &ts_ms) || ts_ms < 0 || ts_ms > SUMMA_UUID_MAX_TS_MS)
            return summa_make_error("uuid-v7 - unix-ms must be an exact integer in 0..281474976710655");
        if (!summa_uuid_v7_at(ts_ms, &u))
            return summa_make_error("uuid-v7 - generation failed");
    }
    return summa_uuid_scm__ret_uuid(u, out);
}

static SummaSchemeError summa_uuid_scm_valid([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("uuid-valid? - expects 1 argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaUuid u = {0};
    *out        = summa_make_scheme_boolean(summa_uuid_parse(s, len, &u));
    return summa_success();
}

static SummaSchemeError summa_uuid_scm_canonical([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("uuid-canonical - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("uuid-canonical - argument must be a string");
    SummaUuid u = {0};
    if (!summa_uuid_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_uuid_scm__ret_uuid(u, out);
}

static SummaSchemeError summa_uuid_scm_version([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("uuid-version - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("uuid-version - argument must be a string");
    SummaUuid u = {0};
    if (!summa_uuid_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_integer((int64_t)summa_uuid_version(u));
    return summa_success();
}

static SummaSchemeError summa_uuid_scm_v7_ts([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("uuid-v7-timestamp-ms - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("uuid-v7-timestamp-ms - argument must be a string");
    SummaUuid u     = {0};
    int64_t   ts_ms = 0;
    if (!summa_uuid_parse(s, len, &u) || !summa_uuid_v7_timestamp_ms(u, &ts_ms)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_integer(ts_ms);
    return summa_success();
}

static SummaSchemeError summa_uuid_scm_to_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("uuid->bytevector - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("uuid->bytevector - argument must be a string");
    SummaUuid u = {0};
    if (!summa_uuid_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_uuid_scm__ret_bv16(u.bytes, out);
}

static SummaSchemeError summa_uuid_scm_from_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value || args->value[0].value.bytevector.value->length != 16u) {
        return summa_make_error("bytevector->uuid - expects a 16-byte bytevector");
    }
    SummaUuid u = {0};
    memcpy(u.bytes, args->value[0].value.bytevector.value->data, 16u);
    return summa_uuid_scm__ret_uuid(u, out);
}

/* ── ULID & Interop Natives ───────────────────────────────────────────────── */

static SummaSchemeError summa_ulid_scm_new([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length > 1u)
        return summa_make_error("ulid-new - expects ([unix-ms])");

    SummaUlid u = {0};
    if (args->length == 0u) {
        if (!summa_ulid_new(&u))
            return summa_make_error("ulid-new - generation failed");
    } else {
        int64_t ts_ms = 0;
        if (!summa_scheme_number_to_i64(&args->value[0], &ts_ms) || ts_ms < 0 || ts_ms > SUMMA_UUID_MAX_TS_MS)
            return summa_make_error("ulid-new - unix-ms must be an exact integer in 0..281474976710655");
        if (!summa_ulid_new_at(ts_ms, &u))
            return summa_make_error("ulid-new - generation failed");
    }
    return summa_uuid_scm__ret_ulid(u, out);
}

static SummaSchemeError summa_ulid_scm_valid([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ulid-valid? - expects 1 argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaUlid u = {0};
    *out        = summa_make_scheme_boolean(summa_ulid_parse(s, len, &u));
    return summa_success();
}

static SummaSchemeError summa_ulid_scm_ts([[maybe_unused]] const SummaSchemeEnvironment env,
                                          const SummaList                               args,
                                          [[maybe_unused]] void*                        userdata,
                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ulid-timestamp-ms - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("ulid-timestamp-ms - argument must be a string");
    SummaUlid u = {0};
    if (!summa_ulid_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_integer(summa_ulid_timestamp_ms(u));
    return summa_success();
}

static SummaSchemeError summa_ulid_scm_to_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ulid->bytevector - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("ulid->bytevector - argument must be a string");
    SummaUlid u = {0};
    if (!summa_ulid_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_uuid_scm__ret_bv16(u.bytes, out);
}

static SummaSchemeError summa_ulid_scm_from_bv([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value || args->value[0].value.bytevector.value->length != 16u) {
        return summa_make_error("bytevector->ulid - expects a 16-byte bytevector");
    }
    SummaUlid u = {0};
    memcpy(u.bytes, args->value[0].value.bytevector.value->data, 16u);
    return summa_uuid_scm__ret_ulid(u, out);
}

static SummaSchemeError summa_ulid_scm_to_uuid([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("ulid->uuid - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("ulid->uuid - argument must be a string");
    SummaUlid ul = {0};
    if (!summa_ulid_parse(s, len, &ul)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_uuid_scm__ret_uuid(summa_ulid_to_uuid(ul), out);
}

static SummaSchemeError summa_uuid_scm_to_ulid([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("uuid->ulid - expects 1 string argument");
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_uuid_scm__str(&args->value[0], &s, &len))
        return summa_make_error("uuid->ulid - argument must be a string");
    SummaUuid u = {0};
    if (!summa_uuid_parse(s, len, &u)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_uuid_scm__ret_ulid(summa_uuid_to_ulid(u), out);
}

bool summa_uuid_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"uuid-nil", summa_uuid_scm_nil},
        {"uuid-max", summa_uuid_scm_max},
        {"uuid-v4", summa_uuid_scm_v4},
        {"uuid-v5", summa_uuid_scm_v5},
        {"uuid-v7", summa_uuid_scm_v7},
        {"uuid-valid?", summa_uuid_scm_valid},
        {"uuid-canonical", summa_uuid_scm_canonical},
        {"uuid-version", summa_uuid_scm_version},
        {"uuid-v7-timestamp-ms", summa_uuid_scm_v7_ts},
        {"uuid->bytevector", summa_uuid_scm_to_bv},
        {"bytevector->uuid", summa_uuid_scm_from_bv},
        {"ulid-new", summa_ulid_scm_new},
        {"ulid-valid?", summa_ulid_scm_valid},
        {"ulid-timestamp-ms", summa_ulid_scm_ts},
        {"ulid->bytevector", summa_ulid_scm_to_bv},
        {"bytevector->ulid", summa_ulid_scm_from_bv},
        {"ulid->uuid", summa_ulid_scm_to_uuid},
        {"uuid->ulid", summa_uuid_scm_to_ulid},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_UUID_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_UUID_SCHEME_IMPLEMENTATION */
