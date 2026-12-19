#ifndef SUMMA_PATH_SCHEME_H
#define SUMMA_PATH_SCHEME_H

/*
 * summa/path/path_scheme.h — (summa path) pure functional R7RS Scheme bindings.
 *
 * Exposes (optional trailing 'posix or 'windows flavor symbol):
 *   path-clean, path-join, path-join-safe, path-dirname, path-basename,
 *   path-ext, path-stem, path-with-ext, path-abs?, path-relative,
 *   path-common-prefix, path-within?, path-split
 *
 * Zero external dependencies. C23.
 * Define SUMMA_PATH_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_PATH_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/path/path.h>

bool summa_path_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_PATH_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_PATH_SCHEME_IMPLEMENTATION
#ifndef SUMMA_PATH_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_PATH_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_path_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_path_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_path_scm__parse_flavor(const SummaSchemeValue* v, SummaPathFlavor* out) {
    if (summa_path_scm__is_sym(v, "posix")) {
        *out = SUMMA_PATH_POSIX;
        return true;
    }
    if (summa_path_scm__is_sym(v, "windows")) {
        *out = SUMMA_PATH_WINDOWS;
        return true;
    }
    return false;
}

static SummaSchemeError summa_path_scm__err(const char* fn, SummaPathStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%s - %.128s", fn, summa_path_status_str(st));
    return summa_make_error(msg);
}

static SummaSchemeError summa_path_scm_clean([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("path-clean - expects (str [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 2u && !summa_path_scm__parse_flavor(&args->value[1], &fl)) {
        return summa_make_error("path-clean - flavor must be 'posix or 'windows");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaPathBuffer buf = {0};
    SummaPathStatus st  = summa_path_clean(s->value, s->length, fl, &buf);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-clean", st);
    }
    bool ok = summa_path_scm__make_str(buf.data, buf.len, out);
    summa_path_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("path-clean - out of memory");
}

static SummaSchemeError summa_path_scm_join([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length == 0u) {
        return summa_make_error("path-join - expects at least 1 string");
    }
    size_t          n  = args->length;
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->value[n - 1u].type == SummaSchemeSymbolType) {
        if (!summa_path_scm__parse_flavor(&args->value[n - 1u], &fl) || n == 1u) {
            return summa_make_error("path-join - invalid trailing flavor");
        }
        n -= 1u;
    }
    const char** parts = (const char**)malloc(n * sizeof(const char*));
    if (!parts) {
        return summa_make_error("path-join - out of memory");
    }
    for (size_t i = 0u; i < n; ++i) {
        if (args->value[i].type != SummaSchemeStringType || !args->value[i].value.string.value) {
            free(parts);
            return summa_make_error("path-join - parts must be strings");
        }
        parts[i] = args->value[i].value.string.value->value;
    }
    SummaPathBuffer buf = {0};
    SummaPathStatus st  = summa_path_join_many(parts, n, fl, &buf);
    free(parts);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-join", st);
    }
    bool ok = summa_path_scm__make_str(buf.data, buf.len, out);
    summa_path_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("path-join - out of memory");
}

static SummaSchemeError summa_path_scm_join_safe([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("path-join-safe - expects (root rel [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 3u && !summa_path_scm__parse_flavor(&args->value[2], &fl)) {
        return summa_make_error("path-join-safe - flavor must be 'posix or 'windows");
    }
    SummaString     r   = args->value[0].value.string.value;
    SummaString     rel = args->value[1].value.string.value;
    SummaPathBuffer buf = {0};
    SummaPathStatus st  = summa_path_join_safe(r->value, r->length, rel->value, rel->length, fl, &buf);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-join-safe", st);
    }
    bool ok = summa_path_scm__make_str(buf.data, buf.len, out);
    summa_path_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("path-join-safe - out of memory");
}

static SummaSchemeError
summa_path_scm__view_fn(const SummaList args, const char* name, int which, SummaSchemeValue* out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - expects (str [flavor])", name);
        return summa_make_error(msg);
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 2u && !summa_path_scm__parse_flavor(&args->value[1], &fl)) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s - flavor must be 'posix or 'windows", name);
        return summa_make_error(msg);
    }
    SummaString   s = args->value[0].value.string.value;
    SummaPathView v = (which == 0)   ? summa_path_dirname(s->value, s->length, fl)
                      : (which == 1) ? summa_path_basename(s->value, s->length, fl)
                      : (which == 2) ? summa_path_ext(s->value, s->length, fl)
                                     : summa_path_stem(s->value, s->length, fl);
    return summa_path_scm__make_str(v.ptr, v.len, out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_path_scm_dirname([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    return summa_path_scm__view_fn(args, "path-dirname", 0, out);
}
static SummaSchemeError summa_path_scm_basename([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    return summa_path_scm__view_fn(args, "path-basename", 1, out);
}
static SummaSchemeError summa_path_scm_ext([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    return summa_path_scm__view_fn(args, "path-ext", 2, out);
}
static SummaSchemeError summa_path_scm_stem([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    return summa_path_scm__view_fn(args, "path-stem", 3, out);
}

static SummaSchemeError summa_path_scm_with_ext([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("path-with-ext - expects (path new-ext [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 3u && !summa_path_scm__parse_flavor(&args->value[2], &fl)) {
        return summa_make_error("path-with-ext - flavor must be 'posix or 'windows");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaPathBuffer buf = {0};
    SummaPathStatus st  = summa_path_with_ext(s->value, s->length, args->value[1].value.string.value->value, fl, &buf);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-with-ext", st);
    }
    bool ok = summa_path_scm__make_str(buf.data, buf.len, out);
    summa_path_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("path-with-ext - out of memory");
}

static SummaSchemeError summa_path_scm_abs_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("path-abs? - expects (str [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 2u && !summa_path_scm__parse_flavor(&args->value[1], &fl)) {
        return summa_make_error("path-abs? - flavor must be 'posix or 'windows");
    }
    SummaString s = args->value[0].value.string.value;
    *out          = summa_make_scheme_boolean(summa_path_is_abs(s->value, s->length, fl));
    return summa_success();
}

static SummaSchemeError summa_path_scm_relative([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("path-relative - expects (base target [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 3u && !summa_path_scm__parse_flavor(&args->value[2], &fl)) {
        return summa_make_error("path-relative - flavor must be 'posix or 'windows");
    }
    SummaString     b   = args->value[0].value.string.value;
    SummaString     t   = args->value[1].value.string.value;
    SummaPathBuffer buf = {0};
    SummaPathStatus st  = summa_path_relative(b->value, b->length, t->value, t->length, fl, &buf);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-relative", st);
    }
    bool ok = summa_path_scm__make_str(buf.data, buf.len, out);
    summa_path_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("path-relative - out of memory");
}

static SummaSchemeError summa_path_scm_common_prefix([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("path-common-prefix - expects (paths-list [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 2u && !summa_path_scm__parse_flavor(&args->value[1], &fl)) {
        return summa_make_error("path-common-prefix - flavor must be 'posix or 'windows");
    }
    size_t           n   = 0u;
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (cur.value.pair->car.type != SummaSchemeStringType || !cur.value.pair->car.value.string.value) {
            return summa_make_error("path-common-prefix - paths must be strings");
        }
        n += 1u;
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType || n == 0u) {
        return summa_make_error("path-common-prefix - expects a non-empty proper list of strings");
    }
    const char** arr = (const char**)malloc(n * sizeof(const char*));
    if (!arr) {
        return summa_make_error("path-common-prefix - out of memory");
    }
    cur = args->value[0];
    for (size_t i = 0u; i < n; ++i) {
        arr[i] = cur.value.pair->car.value.string.value->value;
        cur    = cur.value.pair->cdr;
    }
    SummaPathBuffer buf = {0};
    SummaPathStatus st  = summa_path_common_prefix(arr, n, fl, &buf);
    free(arr);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-common-prefix", st);
    }
    bool ok = summa_path_scm__make_str(buf.data, buf.len, out);
    summa_path_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("path-common-prefix - out of memory");
}

static SummaSchemeError summa_path_scm_within_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[1].type != SummaSchemeStringType ||
        !args->value[1].value.string.value) {
        return summa_make_error("path-within? - expects (root candidate [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 3u && !summa_path_scm__parse_flavor(&args->value[2], &fl)) {
        return summa_make_error("path-within? - flavor must be 'posix or 'windows");
    }
    SummaString r = args->value[0].value.string.value;
    SummaString c = args->value[1].value.string.value;
    *out          = summa_make_scheme_boolean(summa_path_is_within(r->value, r->length, c->value, c->length, fl));
    return summa_success();
}

static SummaSchemeError summa_path_scm_split([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("path-split - expects (str [flavor])");
    }
    SummaPathFlavor fl = SUMMA_PATH_POSIX;
    if (args->length == 2u && !summa_path_scm__parse_flavor(&args->value[1], &fl)) {
        return summa_make_error("path-split - flavor must be 'posix or 'windows");
    }
    SummaString     s     = args->value[0].value.string.value;
    SummaPathParts  parts = {0};
    SummaPathStatus st    = summa_path_split(s->value, s->length, fl, &parts);
    if (st != SUMMA_PATH_OK) {
        return summa_path_scm__err("path-split", st);
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = parts.count; i > 0u; --i) {
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_path_scm__make_str(parts.items[i - 1u], strlen(parts.items[i - 1u]), &sv)) {
            summa_scheme_value_free(&list);
            summa_path_parts_free(&parts);
            return summa_make_error("path-split - out of memory");
        }
        list = summa_scheme_pair_make(sv, list);
    }
    summa_path_parts_free(&parts);
    *out = list;
    return summa_success();
}

bool summa_path_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"path-clean", summa_path_scm_clean},
        {"path-join", summa_path_scm_join},
        {"path-join-safe", summa_path_scm_join_safe},
        {"path-dirname", summa_path_scm_dirname},
        {"path-basename", summa_path_scm_basename},
        {"path-ext", summa_path_scm_ext},
        {"path-stem", summa_path_scm_stem},
        {"path-with-ext", summa_path_scm_with_ext},
        {"path-abs?", summa_path_scm_abs_p},
        {"path-relative", summa_path_scm_relative},
        {"path-common-prefix", summa_path_scm_common_prefix},
        {"path-within?", summa_path_scm_within_p},
        {"path-split", summa_path_scm_split},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_PATH_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_PATH_SCHEME_IMPLEMENTATION */
