#ifndef SUMMA_ZIP_SCHEME_H
#define SUMMA_ZIP_SCHEME_H

/*
 * summa/zip/zip_scheme.h — (summa zip) R7RS Scheme bindings.
 *
 * An archive is a path string or a bytevector holding the zip.
 *
 *   (zip-entries archive)          → list of entry names, directories left out
 *   (zip-read-all archive [max])   → list of (name . bytevector), directories and unsafe paths left out
 *
 * `max` limits each entry's uncompressed size in bytes (default 64 MiB). A broken archive raises.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_ZIP_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_ZIP_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/zip/zip.h>

bool summa_zip_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_ZIP_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_ZIP_SCHEME_IMPLEMENTATION
#ifndef SUMMA_ZIP_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_ZIP_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* summa_make_error keeps the pointer, so the message must outlive this call. */
static _Thread_local char SUMMA_ZIP_SCM__ERR[256];

static SummaSchemeError summa_zip_scm__err(const char* who, const char* what) {
    char* msg = SUMMA_ZIP_SCM__ERR;
    snprintf(msg, sizeof(SUMMA_ZIP_SCM__ERR), "%s - %s", who, what);
    return summa_make_error(msg);
}

static SummaSchemeError summa_zip_scm__open(const char* who, const SummaList args, SummaZipReader* r) {
    if (!args || args->length < 1u)
        return summa_zip_scm__err(who, "expects (archive ...), a path or a bytevector");
    const SummaSchemeValue* v  = &args->value[0];
    SummaZipError           st = SUMMA_ZIP_ERR_INVALID_ARG;
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        st = summa_zip_reader_open_memory(r, v->value.bytevector.value->data, v->value.bytevector.value->length);
    } else if (v->type == SummaSchemeStringType && v->value.string.value) {
        char path[4096];
        snprintf(path, sizeof(path), "%.*s", (int)v->value.string.value->length, v->value.string.value->value);
        st = summa_zip_reader_open_file(r, path);
    } else {
        return summa_zip_scm__err(who, "expects a path or a bytevector");
    }
    return st == SUMMA_ZIP_OK ? summa_success() : summa_zip_scm__err(who, summa_zip_error_str(st));
}

static SummaSchemeValue summa_zip_scm__str(const char* s) {
    const SummaString str = summa_scheme_string_make(s);
    return str ? (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = str}}
               : summa_make_scheme_boolean(false);
}

static SummaSchemeError summa_zip_scm_entries([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    SummaZipReader   r   = {0};
    SummaSchemeError err = summa_zip_scm__open("zip-entries", args, &r);
    if (err.had)
        return err;
    SummaSchemeValue result = summa_make_scheme_null();
    for (size_t i = summa_zip_reader_count(&r); i > 0u; --i) {
        const SummaZipEntryInfo* info = summa_zip_reader_entry(&r, i - 1u);
        if (info && info->name && !info->is_dir)
            result = summa_scheme_pair_make(summa_zip_scm__str(info->name), result);
    }
    summa_zip_reader_close(&r);
    *out = result;
    return summa_success();
}

static SummaSchemeError summa_zip_scm_read_all([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    size_t max = 64u * 1024u * 1024u;
    if (args && args->length == 2u) {
        if (args->value[1].type != SummaSchemeIntegerType || args->value[1].value.integer.value <= 0)
            return summa_zip_scm__err("zip-read-all", "max must be a positive integer");
        max = (size_t)args->value[1].value.integer.value;
    } else if (!args || args->length != 1u) {
        return summa_zip_scm__err("zip-read-all", "expects (archive [max])");
    }
    SummaZipReader   r   = {0};
    SummaSchemeError err = summa_zip_scm__open("zip-read-all", args, &r);
    if (err.had)
        return err;
    SummaSchemeValue result = summa_make_scheme_null();
    for (size_t i = summa_zip_reader_count(&r); i > 0u; --i) {
        const SummaZipEntryInfo* info = summa_zip_reader_entry(&r, i - 1u);
        if (!info || !info->name || info->is_dir || !summa_zip_is_safe_path(info->name))
            continue;
        uint8_t*            data = nullptr;
        size_t              size = 0u;
        const SummaZipError st   = summa_zip_reader_extract(&r, i - 1u, max, &data, &size);
        if (st != SUMMA_ZIP_OK) {
            char msg[192];
            snprintf(msg, sizeof(msg), "%.100s: %s", info->name, summa_zip_error_str(st));
            summa_scheme_value_free(&result);
            summa_zip_reader_close(&r);
            return summa_zip_scm__err("zip-read-all", msg);
        }
        const SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(data, size);
        free(data);
        if (!bv) {
            summa_scheme_value_free(&result);
            summa_zip_reader_close(&r);
            return summa_zip_scm__err("zip-read-all", "out of memory");
        }
        result = summa_scheme_pair_make(
            summa_scheme_pair_make(summa_zip_scm__str(info->name), summa_make_scheme_bytevector(bv)), result);
    }
    summa_zip_reader_close(&r);
    *out = result;
    return summa_success();
}

bool summa_zip_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;
    return !summa_scheme_environment_define_native(env, "zip-entries", summa_zip_scm_entries, nullptr).had &&
           !summa_scheme_environment_define_native(env, "zip-read-all", summa_zip_scm_read_all, nullptr).had;
}

#endif /* SUMMA_ZIP_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_ZIP_SCHEME_IMPLEMENTATION */
