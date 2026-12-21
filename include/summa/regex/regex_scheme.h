#ifndef SUMMA_REGEX_SCHEME_H
#define SUMMA_REGEX_SCHEME_H

/*
 * summa/regex/regex_scheme.h — (summa regex) R7RS Scheme bindings for the
 *                              linear-time regular expression engine.
 *
 * Exposes, with any of the trailing flag symbols 'icase 'multiline 'dotall:
 *   (regex-valid? pattern flag ...)        -> boolean
 *   (regex-match? pattern text flag ...)   -> boolean, matching anywhere in text
 *   (regex-find pattern text flag ...)     -> (whole group1 ...) or #f
 *   (regex-find-all pattern text flag ...) -> ((whole group1 ...) ...)
 *   (regex-replace-all pattern text replacement flag ...) -> string
 *
 * A group that did not take part in the match is #f. An invalid pattern is an
 * error everywhere but in regex-valid?. The engine works on bytes: `.` and
 * negated classes match one byte of a multi-byte UTF-8 character.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_REGEX_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_REGEX_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/regex/regex.h>

bool summa_regex_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_REGEX_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_REGEX_SCHEME_IMPLEMENTATION
#ifndef SUMMA_REGEX_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_REGEX_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* summa_make_error borrows its message, so formatted ones need storage that outlives the call. */
static _Thread_local char SUMMA_REGEX_SCM__ERR[256];

static SummaSchemeError summa_regex_scm__fail(const char* const fn, const char* const why) {
    snprintf(SUMMA_REGEX_SCM__ERR, sizeof(SUMMA_REGEX_SCM__ERR), "%s - %s", fn, why);
    return summa_make_error(SUMMA_REGEX_SCM__ERR);
}

/* The engine takes the pattern and the replacement as C strings, so an embedded NUL would cut them short. */
static bool summa_regex_scm__is_cstr(const SummaSchemeValue* const v) {
    const SummaString s = v->value.string.value;
    return strlen(s->value) == s->length;
}

/* Checks `string_count` leading strings, reads the flags after them, and compiles the first string. */
static SummaSchemeError summa_regex_scm__compile(const char* const      fn,
                                                 const SummaList        args,
                                                 const size_t           string_count,
                                                 SummaRegex** const     out_re,
                                                 SummaRegexError* const out_err) {
    if (!args || args->length < string_count) {
        return summa_regex_scm__fail(fn, "too few arguments");
    }
    for (size_t i = 0u; i < string_count; ++i) {
        if (args->value[i].type != SummaSchemeStringType || !args->value[i].value.string.value) {
            return summa_regex_scm__fail(fn, "pattern, text and replacement must be strings");
        }
    }
    uint32_t flags = SUMMA_REGEX_NONE;
    for (size_t i = string_count; i < args->length; ++i) {
        const SummaSchemeValue* const v    = &args->value[i];
        const char* const             name = v->type == SummaSchemeSymbolType ? v->value.symbol.value->value : "";
        if (strcmp(name, "icase") == 0) {
            flags |= SUMMA_REGEX_ICASE;
        } else if (strcmp(name, "multiline") == 0) {
            flags |= SUMMA_REGEX_MULTILINE;
        } else if (strcmp(name, "dotall") == 0) {
            flags |= SUMMA_REGEX_DOTALL;
        } else {
            return summa_regex_scm__fail(fn, "flags must be 'icase, 'multiline or 'dotall");
        }
    }
    if (!summa_regex_scm__is_cstr(&args->value[0])) {
        return summa_regex_scm__fail(fn, "pattern must not contain a NUL character");
    }
    *out_re = summa_regex_compile(args->value[0].value.string.value->value, flags, out_err);
    return summa_success();
}

static SummaSchemeError summa_regex_scm__compile_valid(const char* const  fn,
                                                       const SummaList    args,
                                                       const size_t       string_count,
                                                       SummaRegex** const out_re) {
    SummaRegexError        rerr = {};
    const SummaSchemeError err  = summa_regex_scm__compile(fn, args, string_count, out_re, &rerr);
    if (err.had) {
        return err;
    }
    if (!*out_re) {
        char why[192];
        snprintf(why, sizeof(why), "invalid pattern at offset %zu: %s", rerr.offset, rerr.message);
        return summa_regex_scm__fail(fn, why);
    }
    return summa_success();
}

/* Group 0 is the whole match, so the list reads (whole group1 ...). */
static SummaSchemeValue summa_regex_scm__match_list(const SummaRegexMatch* const m, const char* const text) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = m->group_count; i > 0u; --i) {
        const SummaRegexCapture* const c    = &m->groups[i - 1u];
        SummaSchemeValue               item = summa_make_scheme_boolean(false);
        if (c->matched) {
            item = (SummaSchemeValue){
                .type         = SummaSchemeStringType,
                .value.string = {.value = summa_scheme_string_make_n(text + c->start, c->end - c->start)},
            };
        }
        list = summa_scheme_pair_make(item, list);
    }
    return list;
}

static SummaSchemeError summa_regex_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    SummaRegex*            re   = nullptr;
    SummaRegexError        rerr = {};
    const SummaSchemeError err  = summa_regex_scm__compile("regex-valid?", args, 1u, &re, &rerr);
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_boolean(re != nullptr);
    summa_regex_free(re);
    return summa_success();
}

static SummaSchemeError summa_regex_scm_match_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    SummaRegex*            re  = nullptr;
    const SummaSchemeError err = summa_regex_scm__compile_valid("regex-match?", args, 2u, &re);
    if (err.had) {
        return err;
    }
    const SummaString text = args->value[1].value.string.value;
    *out                   = summa_make_scheme_boolean(summa_regex_is_match(re, text->value, text->length));
    summa_regex_free(re);
    return summa_success();
}

static SummaSchemeError summa_regex_scm_find([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    SummaRegex*            re  = nullptr;
    const SummaSchemeError err = summa_regex_scm__compile_valid("regex-find", args, 2u, &re);
    if (err.had) {
        return err;
    }
    const SummaString text = args->value[1].value.string.value;
    SummaRegexMatch   m    = {};
    *out                   = summa_regex_find(re, text->value, text->length, nullptr, 0u, &m)
                                 ? summa_regex_scm__match_list(&m, text->value)
                                 : summa_make_scheme_boolean(false);
    summa_regex_free(re);
    return summa_success();
}

static SummaSchemeError summa_regex_scm_find_all([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    SummaRegex*            re  = nullptr;
    const SummaSchemeError err = summa_regex_scm__compile_valid("regex-find-all", args, 2u, &re);
    if (err.had) {
        return err;
    }
    const SummaString text  = args->value[1].value.string.value;
    const size_t      count = summa_regex_find_all(re, text->value, text->length, nullptr, 0u);
    SummaRegexMatch*  ms    = count > 0u ? calloc(count, sizeof(*ms)) : nullptr;
    if (count > 0u && !ms) {
        summa_regex_free(re);
        return summa_make_error("regex-find-all - out of memory");
    }
    const size_t     got  = ms ? summa_regex_find_all(re, text->value, text->length, ms, count) : 0u;
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = got < count ? got : count; i > 0u; --i) {
        list = summa_scheme_pair_make(summa_regex_scm__match_list(&ms[i - 1u], text->value), list);
    }
    free(ms);
    summa_regex_free(re);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_regex_scm_replace_all([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    SummaRegex*            re  = nullptr;
    const SummaSchemeError err = summa_regex_scm__compile_valid("regex-replace-all", args, 3u, &re);
    if (err.had) {
        return err;
    }
    const SummaString text = args->value[1].value.string.value;
    /* The engine hands back a C string, so a NUL on either side would lose the rest of the result. */
    if (!summa_regex_scm__is_cstr(&args->value[1]) || !summa_regex_scm__is_cstr(&args->value[2])) {
        summa_regex_free(re);
        return summa_make_error("regex-replace-all - text and replacement must not contain a NUL character");
    }
    bool  ok = false;
    char* replaced =
        summa_regex_replace_all(re, text->value, text->length, args->value[2].value.string.value->value, &ok);
    summa_regex_free(re);
    if (!ok || !replaced) {
        summa_regex_free_string(replaced);
        return summa_make_error("regex-replace-all - replacement failed");
    }
    *out = summa_make_scheme_string(replaced);
    summa_regex_free_string(replaced);
    return summa_success();
}

bool summa_regex_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"regex-valid?", summa_regex_scm_valid_p},
        {"regex-match?", summa_regex_scm_match_p},
        {"regex-find", summa_regex_scm_find},
        {"regex-find-all", summa_regex_scm_find_all},
        {"regex-replace-all", summa_regex_scm_replace_all},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        const SummaSchemeError err =
            summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_REGEX_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_REGEX_SCHEME_IMPLEMENTATION */
