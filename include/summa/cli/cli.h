#ifndef SUMMA_CLI_H
#define SUMMA_CLI_H

/*
 * summa/cli/cli.h — Zero-dependency CLI option, positional, and subcommand parser.
 * Single-file STB-style C23 library. No external dependencies.
 * Define SUMMA_CLI_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ── Constants ──────────────────────────────────────────────────────────── */

#ifndef SUMMA_CLI_ERROR_CAPACITY
#define SUMMA_CLI_ERROR_CAPACITY 256u
#endif

#define SUMMA_CLI_UNBOUNDED SIZE_MAX

/* ── Types ──────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_CLI_BOOL = 0,
    SUMMA_CLI_INT64,
    SUMMA_CLI_DOUBLE,
    SUMMA_CLI_STRING,
    SUMMA_CLI_STRING_LIST,
} SummaCliValueKind;

typedef enum {
    SUMMA_CLI_OK = 0,
    SUMMA_CLI_HELP,
    SUMMA_CLI_VERSION,
    SUMMA_CLI_ERROR,
} SummaCliStatus;

typedef struct {
    const char** items;
    size_t       count;
} SummaCliStringList;

typedef union {
    bool        b;
    int64_t     i64;
    double      f64;
    const char* str;
} SummaCliDefaultValue;

typedef struct {
    char                 short_name; /* e.g. 'v', or '\0' */
    const char*          long_name;  /* e.g. "verbose" (no leading "--"), or nullptr */
    const char*          value_name; /* optional placeholder in --help, e.g. "FILE" */
    const char*          help;       /* description in --help */
    SummaCliValueKind    kind;
    bool                 required;
    SummaCliDefaultValue default_value;

    /* Direct output pointers (written only when parsing returns SUMMA_CLI_OK). */
    bool*               out_set;
    bool*               out_bool;
    int64_t*            out_i64;
    double*             out_f64;
    const char**        out_str;
    SummaCliStringList* out_list;
} SummaCliOptDef;

typedef struct SummaCliSubcommand SummaCliSubcommand;

struct SummaCliSubcommand {
    const char*               name;
    const char*               summary;
    const SummaCliOptDef*     options;
    size_t                    option_count;
    const SummaCliSubcommand* subcommands;      /* optional nested subcommands */
    size_t                    subcommand_count; /* 0 for leaf subcommand */
    size_t                    min_positionals;
    size_t                    max_positionals;
    const char*               positional_usage;
};

typedef struct {
    const char*               name;
    const char*               version; /* non-null enables built-in --version */
    const char*               summary;
    const SummaCliOptDef*     options;
    size_t                    option_count;
    const SummaCliSubcommand* subcommands;
    size_t                    subcommand_count;
    size_t                    min_positionals;
    size_t                    max_positionals;
    const char*               positional_usage;
} SummaCliApp;

typedef struct SummaCliParsedOption SummaCliParsedOption;

typedef struct {
    SummaCliStatus status;
    const char*    subcommand_name; /* leaf matched subcommand name, or nullptr */
    const char**   subcommand_path; /* matched subcommand names outer->inner */
    size_t         subcommand_depth;
    const char**   positionals;
    size_t         positional_count;
    char           error_message[SUMMA_CLI_ERROR_CAPACITY];
    char*          help_text; /* populated when status == SUMMA_CLI_HELP */

    /* Internal state — always release with summa_cli_result_free(). */
    SummaCliParsedOption* _options;
    size_t                _option_count;
    size_t                _option_cap;
    size_t                _positional_cap;
    size_t                _subcommand_cap;
} SummaCliResult;

/* ── API ────────────────────────────────────────────────────────────────── */

/* Parse from main(int argc, char** argv) with zero casts and no strict-aliasing UB. */
SummaCliResult summa_cli_parse(const SummaCliApp* app, int argc, char* const* argv);

/* Parse from an immutable argument vector (e.g. const char* argv[] in tests). */
SummaCliResult summa_cli_parse_args(const SummaCliApp* app, int argc, const char* const* argv);

void summa_cli_result_free(SummaCliResult* result);

/* Result value queries (valid when status == SUMMA_CLI_OK).
 * `name` matches long_name or single-char short_name (optional leading "-" / "--" stripped).
 * Innermost subcommand scope shadows outer/root scope on name collision.
 * `summa_cli_has` returns true only if explicitly supplied on the CLI.
 * `summa_cli_get_*` returns true if the option exists with matching kind, writing
 * either the parsed value or the option's default_value. */
bool summa_cli_has(const SummaCliResult* result, const char* name);
bool summa_cli_get_bool(const SummaCliResult* result, const char* name, bool* out);
bool summa_cli_get_i64(const SummaCliResult* result, const char* name, int64_t* out);
bool summa_cli_get_f64(const SummaCliResult* result, const char* name, double* out);
bool summa_cli_get_str(const SummaCliResult* result, const char* name, const char** out);
bool summa_cli_get_str_list(const SummaCliResult* result, const char* name, SummaCliStringList* out);

/* Help formatting & printing.
 * `subcommand_name` may be nullptr/"" for root, "build" for top-level subcommand,
 * or space-separated path like "config set" for nested subcommands.
 * Returns nullptr / false if app is null or subcommand path is not found. */
char* summa_cli_format_help(const SummaCliApp* app, const char* subcommand_name);
bool  summa_cli_print_help(const SummaCliApp* app, const char* subcommand_name, FILE* stream);
void  summa_cli_free_string(char* str);

#endif /* SUMMA_CLI_H */

/* ── Implementation ─────────────────────────────────────────────────────── */

#ifdef SUMMA_CLI_IMPLEMENTATION
#ifndef SUMMA_CLI_IMPLEMENTATION_ONCE
#define SUMMA_CLI_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct SummaCliParsedOption {
    const SummaCliOptDef* def;
    size_t                scope_depth;
    bool                  was_set;
    bool                  bool_val;
    int64_t               i64_val;
    double                f64_val;
    const char*           str_val;
    SummaCliStringList    list_val;
    size_t                list_cap;
};

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
    bool   oom;
} SummaCliStrBuf;

typedef struct {
    const char*           left;
    const SummaCliOptDef* def;
} SummaCliHelpOptRow;

typedef struct {
    const SummaCliSubcommand** items;
    size_t                     count;
    size_t                     cap;
} SummaCliCmdStack;

/* ── Checked Allocation & String Builder ────────────────────────────────── */

static bool summa_cli_checked_add(size_t a, size_t b, size_t* out) {
    if (a > SIZE_MAX - b) {
        return false;
    }
    *out = a + b;
    return true;
}

static bool summa_cli_checked_mul(size_t a, size_t b, size_t* out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return false;
    }
    *out = a * b;
    return true;
}

static void* summa_cli_realloc_array(void* ptr, size_t new_count, size_t elem_size) {
    size_t bytes = 0u;
    if (!summa_cli_checked_mul(new_count, elem_size, &bytes)) {
        return nullptr;
    }
    if (bytes == 0u) {
        bytes = 1u;
    }
    return realloc(ptr, bytes);
}

static void summa_cli_strbuf_free(SummaCliStrBuf* sb) {
    free(sb->data);
    *sb = (SummaCliStrBuf){};
}

static bool summa_cli_strbuf_reserve(SummaCliStrBuf* sb, size_t add_len) {
    if (sb->oom) {
        return false;
    }
    size_t needed = 0u;
    if (!summa_cli_checked_add(sb->len, add_len, &needed) || !summa_cli_checked_add(needed, 1u, &needed)) {
        sb->oom = true;
        return false;
    }
    if (needed <= sb->cap) {
        return true;
    }
    size_t new_cap = (sb->cap == 0u) ? 256u : sb->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* grown = (char*)realloc(sb->data, new_cap);
    if (grown == nullptr) {
        sb->oom = true;
        return false;
    }
    sb->data = grown;
    sb->cap  = new_cap;
    return true;
}

static void summa_cli_strbuf_append_n(SummaCliStrBuf* sb, const char* s, size_t n) {
    if (n == 0u) {
        if (summa_cli_strbuf_reserve(sb, 0u)) {
            sb->data[sb->len] = '\0';
        }
        return;
    }
    if (s == nullptr || !summa_cli_strbuf_reserve(sb, n)) {
        return;
    }
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static void summa_cli_strbuf_append_cstr(SummaCliStrBuf* sb, const char* s) {
    if (s == nullptr) {
        return;
    }
    summa_cli_strbuf_append_n(sb, s, strlen(s));
}

static void summa_cli_strbuf_append_char(SummaCliStrBuf* sb, char c) {
    summa_cli_strbuf_append_n(sb, &c, 1u);
}

static void summa_cli_strbuf_append_spaces(SummaCliStrBuf* sb, size_t count) {
    if (count == 0u || !summa_cli_strbuf_reserve(sb, count)) {
        return;
    }
    memset(sb->data + sb->len, ' ', count);
    sb->len += count;
    sb->data[sb->len] = '\0';
}

static void summa_cli_strbuf_append_i64(SummaCliStrBuf* sb, int64_t val) {
    char      buf[32] = {};
    const int n       = snprintf(buf, sizeof(buf), "%lld", (long long)val);
    if (n > 0) {
        summa_cli_strbuf_append_n(sb, buf, (size_t)n);
    }
}

static void summa_cli_strbuf_append_f64(SummaCliStrBuf* sb, double val) {
    char      buf[64] = {};
    const int n       = snprintf(buf, sizeof(buf), "%.15g", val);
    if (n > 0) {
        summa_cli_strbuf_append_n(sb, buf, (size_t)n);
    }
}

static char* summa_cli_strbuf_take(SummaCliStrBuf* sb) {
    if (sb->oom) {
        summa_cli_strbuf_free(sb);
        return nullptr;
    }
    if (sb->data == nullptr) {
        char* empty = (char*)malloc(1u);
        if (empty != nullptr) {
            empty[0] = '\0';
        }
        return empty;
    }
    char* out = sb->data;
    *sb       = (SummaCliStrBuf){};
    return out;
}

/* ── Error & Memory Cleanup Helpers ─────────────────────────────────────── */

static void summa_cli_free_transient(SummaCliResult* result) {
    if (result->_options != nullptr) {
        for (size_t i = 0u; i < result->_option_count; i++) {
            free((void*)result->_options[i].list_val.items);
            result->_options[i].list_val.items = nullptr;
            result->_options[i].list_val.count = 0u;
        }
        free(result->_options);
        result->_options = nullptr;
    }
    result->_option_count = 0u;
    result->_option_cap   = 0u;

    free((void*)result->positionals);
    result->positionals      = nullptr;
    result->positional_count = 0u;
    result->_positional_cap  = 0u;
}

static SummaCliResult summa_cli_fail_result(SummaCliResult* result, SummaCliCmdStack* cmd_stack) {
    result->status = SUMMA_CLI_ERROR;
    summa_cli_free_transient(result);
    free((void*)result->subcommand_path);
    result->subcommand_path  = nullptr;
    result->subcommand_name  = nullptr;
    result->subcommand_depth = 0u;
    result->_subcommand_cap  = 0u;
    free(result->help_text);
    result->help_text = nullptr;
    if (cmd_stack != nullptr) {
        free((void*)cmd_stack->items);
        *cmd_stack = (SummaCliCmdStack){};
    }
    return *result;
}

static void summa_cli_err_plain(SummaCliResult* result, const char* msg) {
    snprintf(result->error_message, sizeof(result->error_message), "%.240s", msg);
}

static void summa_cli_err_str(SummaCliResult* result, const char* prefix, const char* s, const char* suffix) {
    snprintf(result->error_message, sizeof(result->error_message), "%s%.80s%s", prefix, s, suffix);
}

static void summa_cli_err_char(SummaCliResult* result, const char* prefix, char c, const char* suffix) {
    snprintf(result->error_message, sizeof(result->error_message), "%s%c%s", prefix, c, suffix);
}

static void
summa_cli_err_nstr(SummaCliResult* result, const char* prefix, const char* s, size_t len, const char* suffix) {
    const int capped = (len > 80u) ? 80 : (int)len;
    snprintf(result->error_message, sizeof(result->error_message), "%s%.*s%s", prefix, capped, s, suffix);
}

static void summa_cli_err_opt_val_long(
    SummaCliResult* result, const char* msg_prefix, const char* val, const char* opt_name, size_t opt_len) {
    const int capped_opt = (opt_len > 64u) ? 64 : (int)opt_len;
    snprintf(result->error_message,
             sizeof(result->error_message),
             "%s '%.64s' for option '--%.*s'",
             msg_prefix,
             val,
             capped_opt,
             opt_name);
}

static void
summa_cli_err_opt_val_short(SummaCliResult* result, const char* msg_prefix, const char* val, char short_name) {
    snprintf(result->error_message,
             sizeof(result->error_message),
             "%s '%.64s' for option '-%c'",
             msg_prefix,
             val,
             short_name);
}

/* ── Option Validation & Parsing Helpers ────────────────────────────────── */

static bool summa_cli_valid_short_char(char c) {
    return isgraph((unsigned char)c) && c != '-' && c != '=';
}

static bool summa_cli_valid_long_name(const char* name) {
    if (name == nullptr || name[0] == '\0' || name[0] == '-') {
        return false;
    }
    for (size_t i = 0u; name[i] != '\0'; i++) {
        const unsigned char ch = (unsigned char)name[i];
        if (!isgraph(ch) || ch == '=') {
            return false;
        }
    }
    return true;
}

static bool summa_cli_valid_kind(SummaCliValueKind kind) {
    return kind >= SUMMA_CLI_BOOL && kind <= SUMMA_CLI_STRING_LIST;
}

static bool summa_cli_validate_subcommand_array(const SummaCliSubcommand* subcommands,
                                                size_t                    subcommand_count,
                                                SummaCliResult*           err_out) {
    if (subcommand_count > 0u && subcommands == nullptr) {
        if (err_out != nullptr) {
            summa_cli_err_plain(err_out, "invalid subcommands array");
        }
        return false;
    }
    for (size_t i = 0u; i < subcommand_count; i++) {
        const char* name = subcommands[i].name;
        if (name == nullptr || name[0] == '\0' || name[0] == '-') {
            if (err_out != nullptr) {
                summa_cli_err_plain(err_out, "invalid subcommand name");
            }
            return false;
        }
        for (size_t k = 0u; name[k] != '\0'; k++) {
            if (isspace((unsigned char)name[k])) {
                if (err_out != nullptr) {
                    summa_cli_err_str(err_out, "invalid whitespace in subcommand '", name, "'");
                }
                return false;
            }
        }
        for (size_t j = 0u; j < i; j++) {
            if (strcmp(subcommands[j].name, name) == 0) {
                if (err_out != nullptr) {
                    summa_cli_err_str(err_out, "duplicate subcommand '", name, "'");
                }
                return false;
            }
        }
    }
    return true;
}

static bool
summa_cli_validate_options_array(const SummaCliOptDef* options, size_t option_count, SummaCliResult* err_out) {
    if (option_count > 0u && options == nullptr) {
        if (err_out != nullptr) {
            summa_cli_err_plain(err_out, "invalid options array");
        }
        return false;
    }
    for (size_t i = 0u; i < option_count; i++) {
        const SummaCliOptDef* def = &options[i];
        if (!summa_cli_valid_kind(def->kind)) {
            if (err_out != nullptr) {
                summa_cli_err_plain(err_out, "invalid option value kind");
            }
            return false;
        }
        if (def->short_name == '\0' && def->long_name == nullptr) {
            if (err_out != nullptr) {
                summa_cli_err_plain(err_out, "option must define short_name or long_name");
            }
            return false;
        }
        if (def->short_name != '\0' && !summa_cli_valid_short_char(def->short_name)) {
            if (err_out != nullptr) {
                summa_cli_err_plain(err_out, "invalid short option character");
            }
            return false;
        }
        if (def->long_name != nullptr && !summa_cli_valid_long_name(def->long_name)) {
            if (err_out != nullptr) {
                summa_cli_err_str(err_out, "invalid long option name '", def->long_name, "'");
            }
            return false;
        }
        for (size_t j = 0u; j < i; j++) {
            const SummaCliOptDef* prev = &options[j];
            if (def->short_name != '\0' && prev->short_name == def->short_name) {
                if (err_out != nullptr) {
                    summa_cli_err_char(err_out, "duplicate short option '-", def->short_name, "'");
                }
                return false;
            }
            if (def->long_name != nullptr && prev->long_name != nullptr &&
                strcmp(prev->long_name, def->long_name) == 0) {
                if (err_out != nullptr) {
                    summa_cli_err_str(err_out, "duplicate long option '--", def->long_name, "'");
                }
                return false;
            }
        }
    }
    return true;
}

static bool summa_cli_register_scope_options(SummaCliResult*       result,
                                             const SummaCliOptDef* options,
                                             size_t                option_count,
                                             size_t                scope_depth) {
    if (!summa_cli_validate_options_array(options, option_count, result)) {
        return false;
    }
    if (option_count == 0u) {
        return true;
    }
    size_t needed = 0u;
    if (!summa_cli_checked_add(result->_option_count, option_count, &needed)) {
        summa_cli_err_plain(result, "option count overflow");
        return false;
    }
    if (needed > result->_option_cap) {
        size_t new_cap = (result->_option_cap == 0u) ? 16u : result->_option_cap;
        while (new_cap < needed) {
            if (new_cap > SIZE_MAX / 2u) {
                new_cap = needed;
                break;
            }
            new_cap *= 2u;
        }
        SummaCliParsedOption* grown =
            (SummaCliParsedOption*)summa_cli_realloc_array(result->_options, new_cap, sizeof(SummaCliParsedOption));
        if (grown == nullptr) {
            summa_cli_err_plain(result, "out of memory");
            return false;
        }
        result->_options    = grown;
        result->_option_cap = new_cap;
    }
    for (size_t i = 0u; i < option_count; i++) {
        const SummaCliOptDef* def = &options[i];
        SummaCliParsedOption  opt = {
            .def         = def,
            .scope_depth = scope_depth,
            .was_set     = false,
        };
        switch (def->kind) {
        case SUMMA_CLI_BOOL:
            opt.bool_val = def->default_value.b;
            break;
        case SUMMA_CLI_INT64:
            opt.i64_val = def->default_value.i64;
            break;
        case SUMMA_CLI_DOUBLE:
            opt.f64_val = def->default_value.f64;
            break;
        case SUMMA_CLI_STRING:
            opt.str_val = def->default_value.str;
            break;
        case SUMMA_CLI_STRING_LIST:
            break;
        }
        result->_options[result->_option_count++] = opt;
    }
    return true;
}

static bool summa_cli_push_positional(SummaCliResult* result, const char* arg) {
    if (result->positional_count >= result->_positional_cap) {
        size_t new_cap = (result->_positional_cap == 0u) ? 8u : result->_positional_cap * 2u;
        if (result->_positional_cap > SIZE_MAX / 2u) {
            summa_cli_err_plain(result, "positional argument count overflow");
            return false;
        }
        const char** grown =
            (const char**)summa_cli_realloc_array((void*)result->positionals, new_cap, sizeof(const char*));
        if (grown == nullptr) {
            summa_cli_err_plain(result, "out of memory");
            return false;
        }
        result->positionals     = grown;
        result->_positional_cap = new_cap;
    }
    result->positionals[result->positional_count++] = arg;
    return true;
}

static bool
summa_cli_push_subcommand(SummaCliResult* result, SummaCliCmdStack* cmd_stack, const SummaCliSubcommand* sub) {
    if (result->subcommand_depth >= result->_subcommand_cap) {
        if (result->_subcommand_cap > SIZE_MAX / 2u) {
            summa_cli_err_plain(result, "subcommand depth overflow");
            return false;
        }
        const size_t new_cap = (result->_subcommand_cap == 0u) ? 4u : result->_subcommand_cap * 2u;
        const char** grown_path =
            (const char**)summa_cli_realloc_array((void*)result->subcommand_path, new_cap, sizeof(const char*));
        if (grown_path == nullptr) {
            summa_cli_err_plain(result, "out of memory");
            return false;
        }
        result->subcommand_path = grown_path;
        result->_subcommand_cap = new_cap;

        const SummaCliSubcommand** grown_stack = (const SummaCliSubcommand**)summa_cli_realloc_array(
            (void*)cmd_stack->items, new_cap, sizeof(const SummaCliSubcommand*));
        if (grown_stack == nullptr) {
            summa_cli_err_plain(result, "out of memory");
            return false;
        }
        cmd_stack->items = grown_stack;
        cmd_stack->cap   = new_cap;
    }
    result->subcommand_path[result->subcommand_depth++] = sub->name;
    result->subcommand_name                             = sub->name;
    cmd_stack->items[cmd_stack->count++]                = sub;
    return true;
}

static size_t summa_cli_find_long_index(const SummaCliResult* result, const char* name, size_t len) {
    for (size_t i = result->_option_count; i > 0u; i--) {
        const size_t          idx = i - 1u;
        const SummaCliOptDef* def = result->_options[idx].def;
        if (def->long_name != nullptr && strlen(def->long_name) == len && memcmp(def->long_name, name, len) == 0) {
            return idx;
        }
    }
    return SIZE_MAX;
}

static size_t summa_cli_find_short_index(const SummaCliResult* result, char short_name) {
    for (size_t i = result->_option_count; i > 0u; i--) {
        const size_t          idx = i - 1u;
        const SummaCliOptDef* def = result->_options[idx].def;
        if (def->short_name == short_name) {
            return idx;
        }
    }
    return SIZE_MAX;
}

static bool summa_cli_ci_eq(const char* a, const char* b) {
    for (size_t i = 0u;; i++) {
        const unsigned char ca = (unsigned char)a[i];
        const unsigned char cb = (unsigned char)b[i];
        if (tolower(ca) != tolower(cb)) {
            return false;
        }
        if (ca == '\0') {
            return true;
        }
    }
}

static bool summa_cli_parse_bool_str(const char* val, bool* out) {
    if (summa_cli_ci_eq(val, "true") || strcmp(val, "1") == 0) {
        *out = true;
        return true;
    }
    if (summa_cli_ci_eq(val, "false") || strcmp(val, "0") == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool summa_cli_parse_i64_str(const char* val, int64_t* out) {
    if (val == nullptr || val[0] == '\0' || isspace((unsigned char)val[0])) {
        return false;
    }
    errno            = 0;
    char*     end    = nullptr;
    long long parsed = strtoll(val, &end, 10);
    if (errno == ERANGE || end == val || *end != '\0') {
        return false;
    }
#if LLONG_MIN < INT64_MIN || LLONG_MAX > INT64_MAX
    if (parsed < (long long)INT64_MIN || parsed > (long long)INT64_MAX) {
        return false;
    }
#endif
    *out = (int64_t)parsed;
    return true;
}

static bool summa_cli_parse_f64_str(const char* val, double* out) {
    if (val == nullptr || val[0] == '\0' || isspace((unsigned char)val[0])) {
        return false;
    }
    errno         = 0;
    char*  end    = nullptr;
    double parsed = strtod(val, &end);
    if (errno == ERANGE || end == val || *end != '\0' || !isfinite(parsed)) {
        return false;
    }
    *out = parsed;
    return true;
}

static bool summa_cli_append_opt_str_list(SummaCliResult* result, size_t opt_idx, const char* val) {
    SummaCliParsedOption* opt = &result->_options[opt_idx];
    if (opt->list_val.count >= opt->list_cap) {
        if (opt->list_cap > SIZE_MAX / 2u) {
            summa_cli_err_plain(result, "string list capacity overflow");
            return false;
        }
        const size_t new_cap = (opt->list_cap == 0u) ? 4u : opt->list_cap * 2u;
        const char** grown =
            (const char**)summa_cli_realloc_array((void*)opt->list_val.items, new_cap, sizeof(const char*));
        if (grown == nullptr) {
            summa_cli_err_plain(result, "out of memory");
            return false;
        }
        opt->list_val.items = grown;
        opt->list_cap       = new_cap;
    }
    opt->list_val.items[opt->list_val.count++] = val;
    opt->was_set                               = true;
    return true;
}

static bool summa_cli_assign_value(SummaCliResult* result,
                                   size_t          opt_idx,
                                   const char*     val,
                                   bool            is_long,
                                   const char*     long_name,
                                   size_t          long_len,
                                   char            short_name) {
    SummaCliParsedOption* opt = &result->_options[opt_idx];
    switch (opt->def->kind) {
    case SUMMA_CLI_BOOL: {
        bool b = false;
        if (!summa_cli_parse_bool_str(val, &b)) {
            if (is_long) {
                summa_cli_err_opt_val_long(result, "invalid boolean value", val, long_name, long_len);
            } else {
                summa_cli_err_opt_val_short(result, "invalid boolean value", val, short_name);
            }
            return false;
        }
        opt->bool_val = b;
        opt->was_set  = true;
        return true;
    }
    case SUMMA_CLI_INT64: {
        int64_t v = 0;
        if (!summa_cli_parse_i64_str(val, &v)) {
            if (is_long) {
                summa_cli_err_opt_val_long(result, "invalid integer value", val, long_name, long_len);
            } else {
                summa_cli_err_opt_val_short(result, "invalid integer value", val, short_name);
            }
            return false;
        }
        opt->i64_val = v;
        opt->was_set = true;
        return true;
    }
    case SUMMA_CLI_DOUBLE: {
        double d = 0.0;
        if (!summa_cli_parse_f64_str(val, &d)) {
            if (is_long) {
                summa_cli_err_opt_val_long(result, "invalid floating-point value", val, long_name, long_len);
            } else {
                summa_cli_err_opt_val_short(result, "invalid floating-point value", val, short_name);
            }
            return false;
        }
        opt->f64_val = d;
        opt->was_set = true;
        return true;
    }
    case SUMMA_CLI_STRING:
        opt->str_val = val;
        opt->was_set = true;
        return true;
    case SUMMA_CLI_STRING_LIST:
        return summa_cli_append_opt_str_list(result, opt_idx, val);
    }
    summa_cli_err_plain(result, "invalid option value kind");
    return false;
}

/* ── Help Formatting Internals ──────────────────────────────────────────── */

static const char* summa_cli_default_value_placeholder(SummaCliValueKind kind) {
    switch (kind) {
    case SUMMA_CLI_BOOL:
        return "";
    case SUMMA_CLI_INT64:
        return "INT";
    case SUMMA_CLI_DOUBLE:
        return "NUM";
    case SUMMA_CLI_STRING:
    case SUMMA_CLI_STRING_LIST:
        return "STR";
    }
    return "VAL";
}

static char* summa_cli_format_opt_left(const SummaCliOptDef* def) {
    SummaCliStrBuf sb = {};
    if (def->short_name != '\0') {
        summa_cli_strbuf_append_char(&sb, '-');
        summa_cli_strbuf_append_char(&sb, def->short_name);
        if (def->long_name != nullptr) {
            summa_cli_strbuf_append_cstr(&sb, ", --");
            summa_cli_strbuf_append_cstr(&sb, def->long_name);
        }
    } else if (def->long_name != nullptr) {
        summa_cli_strbuf_append_cstr(&sb, "    --");
        summa_cli_strbuf_append_cstr(&sb, def->long_name);
    }
    if (def->kind != SUMMA_CLI_BOOL) {
        const char* val_name = (def->value_name != nullptr && def->value_name[0] != '\0')
                                   ? def->value_name
                                   : summa_cli_default_value_placeholder(def->kind);
        summa_cli_strbuf_append_cstr(&sb, " <");
        summa_cli_strbuf_append_cstr(&sb, val_name);
        summa_cli_strbuf_append_char(&sb, '>');
    }
    return summa_cli_strbuf_take(&sb);
}

static bool summa_cli_append_option_rows(SummaCliStrBuf*           sb,
                                         const char*               heading,
                                         const SummaCliHelpOptRow* rows,
                                         size_t                    row_count) {
    if (row_count == 0u) {
        return true;
    }
    summa_cli_strbuf_append_char(sb, '\n');
    summa_cli_strbuf_append_cstr(sb, heading);
    summa_cli_strbuf_append_cstr(sb, ":\n");

    size_t max_left = 0u;
    for (size_t i = 0u; i < row_count; i++) {
        const size_t len = strlen(rows[i].left);
        if (len > max_left) {
            max_left = len;
        }
    }
    if (max_left < 16u) {
        max_left = 16u;
    }

    for (size_t i = 0u; i < row_count; i++) {
        const SummaCliOptDef* def      = rows[i].def;
        const size_t          left_len = strlen(rows[i].left);
        summa_cli_strbuf_append_cstr(sb, "  ");
        summa_cli_strbuf_append_cstr(sb, rows[i].left);

        const bool has_help = (def->help != nullptr && def->help[0] != '\0');
        const bool has_meta = def->required || def->kind == SUMMA_CLI_STRING_LIST ||
                              (def->kind == SUMMA_CLI_BOOL && def->default_value.b) || def->kind == SUMMA_CLI_INT64 ||
                              def->kind == SUMMA_CLI_DOUBLE ||
                              (def->kind == SUMMA_CLI_STRING && def->default_value.str != nullptr);

        if (has_help || has_meta) {
            summa_cli_strbuf_append_spaces(sb, (max_left - left_len) + 2u);
            if (has_help) {
                summa_cli_strbuf_append_cstr(sb, def->help);
            }
            if (def->required) {
                if (has_help) {
                    summa_cli_strbuf_append_char(sb, ' ');
                }
                summa_cli_strbuf_append_cstr(sb, "(required)");
            } else {
                const bool wrote_before_repeat = has_help;
                if (def->kind == SUMMA_CLI_STRING_LIST) {
                    if (wrote_before_repeat) {
                        summa_cli_strbuf_append_char(sb, ' ');
                    }
                    summa_cli_strbuf_append_cstr(sb, "(repeatable)");
                } else if (def->kind == SUMMA_CLI_BOOL && def->default_value.b) {
                    if (has_help) {
                        summa_cli_strbuf_append_char(sb, ' ');
                    }
                    summa_cli_strbuf_append_cstr(sb, "[default: true]");
                } else if (def->kind == SUMMA_CLI_INT64) {
                    if (has_help) {
                        summa_cli_strbuf_append_char(sb, ' ');
                    }
                    summa_cli_strbuf_append_cstr(sb, "[default: ");
                    summa_cli_strbuf_append_i64(sb, def->default_value.i64);
                    summa_cli_strbuf_append_char(sb, ']');
                } else if (def->kind == SUMMA_CLI_DOUBLE) {
                    if (has_help) {
                        summa_cli_strbuf_append_char(sb, ' ');
                    }
                    summa_cli_strbuf_append_cstr(sb, "[default: ");
                    summa_cli_strbuf_append_f64(sb, def->default_value.f64);
                    summa_cli_strbuf_append_char(sb, ']');
                } else if (def->kind == SUMMA_CLI_STRING && def->default_value.str != nullptr) {
                    if (has_help) {
                        summa_cli_strbuf_append_char(sb, ' ');
                    }
                    summa_cli_strbuf_append_cstr(sb, "[default: ");
                    summa_cli_strbuf_append_cstr(sb, def->default_value.str);
                    summa_cli_strbuf_append_char(sb, ']');
                }
            }
        }
        summa_cli_strbuf_append_char(sb, '\n');
    }
    return !sb->oom;
}

static bool summa_cli_scope_has_long(const SummaCliOptDef* options, size_t option_count, const char* long_name) {
    for (size_t i = 0u; i < option_count; i++) {
        if (options[i].long_name != nullptr && strcmp(options[i].long_name, long_name) == 0) {
            return true;
        }
    }
    return false;
}

static bool summa_cli_scope_has_short(const SummaCliOptDef* options, size_t option_count, char short_name) {
    for (size_t i = 0u; i < option_count; i++) {
        if (options[i].short_name == short_name) {
            return true;
        }
    }
    return false;
}

static bool summa_cli_is_shadowed_below(const SummaCliOptDef* const* scope_opts,
                                        const size_t*                scope_counts,
                                        size_t                       from_scope,
                                        size_t                       depth,
                                        const SummaCliOptDef*        def) {
    bool has_long     = (def->long_name != nullptr);
    bool has_short    = (def->short_name != '\0');
    bool long_shadow  = !has_long;
    bool short_shadow = !has_short;

    for (size_t s = from_scope + 1u; s <= depth; s++) {
        if (has_long && summa_cli_scope_has_long(scope_opts[s], scope_counts[s], def->long_name)) {
            long_shadow = true;
        }
        if (has_short && summa_cli_scope_has_short(scope_opts[s], scope_counts[s], def->short_name)) {
            short_shadow = true;
        }
    }
    return long_shadow && short_shadow;
}

static char*
summa_cli_format_help_path(const SummaCliApp* app, const SummaCliSubcommand* const* cmd_stack, size_t depth) {
    if (app == nullptr) {
        return nullptr;
    }
    if (!summa_cli_validate_options_array(app->options, app->option_count, nullptr) ||
        !summa_cli_validate_subcommand_array(app->subcommands, app->subcommand_count, nullptr)) {
        return nullptr;
    }
    for (size_t d = 0u; d < depth; d++) {
        const SummaCliSubcommand* sc = cmd_stack[d];
        if (sc == nullptr || !summa_cli_validate_options_array(sc->options, sc->option_count, nullptr) ||
            !summa_cli_validate_subcommand_array(sc->subcommands, sc->subcommand_count, nullptr)) {
            return nullptr;
        }
    }

    const char*               app_name     = (app->name != nullptr && app->name[0] != '\0') ? app->name : "app";
    const char*               summary      = app->summary;
    const SummaCliSubcommand* subcommands  = app->subcommands;
    size_t                    subcmd_count = app->subcommand_count;
    size_t                    min_pos      = app->min_positionals;
    size_t                    max_pos      = app->max_positionals;
    const char*               pos_usage    = app->positional_usage;

    if (depth > 0u) {
        const SummaCliSubcommand* leaf = cmd_stack[depth - 1u];
        summary                        = leaf->summary;
        subcommands                    = leaf->subcommands;
        subcmd_count                   = leaf->subcommand_count;
        min_pos                        = leaf->min_positionals;
        max_pos                        = leaf->max_positionals;
        pos_usage                      = leaf->positional_usage;
    }

    SummaCliStrBuf sb = {};

    /* Header line */
    summa_cli_strbuf_append_cstr(&sb, app_name);
    if (depth == 0u) {
        if (app->version != nullptr && app->version[0] != '\0') {
            summa_cli_strbuf_append_char(&sb, ' ');
            summa_cli_strbuf_append_cstr(&sb, app->version);
        }
    } else {
        for (size_t d = 0u; d < depth; d++) {
            summa_cli_strbuf_append_char(&sb, ' ');
            summa_cli_strbuf_append_cstr(&sb, cmd_stack[d]->name);
        }
    }
    summa_cli_strbuf_append_char(&sb, '\n');

    if (summary != nullptr && summary[0] != '\0') {
        summa_cli_strbuf_append_cstr(&sb, summary);
        summa_cli_strbuf_append_char(&sb, '\n');
    }

    /* Usage line */
    summa_cli_strbuf_append_cstr(&sb, "\nUsage: ");
    summa_cli_strbuf_append_cstr(&sb, app_name);
    for (size_t d = 0u; d < depth; d++) {
        summa_cli_strbuf_append_char(&sb, ' ');
        summa_cli_strbuf_append_cstr(&sb, cmd_stack[d]->name);
    }
    summa_cli_strbuf_append_cstr(&sb, " [OPTIONS]");
    if (subcmd_count > 0u) {
        summa_cli_strbuf_append_cstr(&sb, (max_pos == 0u) ? " <COMMAND>" : " [COMMAND]");
    }
    if (pos_usage != nullptr && pos_usage[0] != '\0') {
        summa_cli_strbuf_append_char(&sb, ' ');
        summa_cli_strbuf_append_cstr(&sb, pos_usage);
    } else if (max_pos > 0u) {
        if (min_pos == 0u && max_pos == SUMMA_CLI_UNBOUNDED) {
            summa_cli_strbuf_append_cstr(&sb, " [ARGS...]");
        } else if (min_pos > 0u && max_pos == SUMMA_CLI_UNBOUNDED) {
            summa_cli_strbuf_append_cstr(&sb, " <ARGS...>");
        } else if (min_pos == 0u && max_pos == 1u) {
            summa_cli_strbuf_append_cstr(&sb, " [ARG]");
        } else if (min_pos == 1u && max_pos == 1u) {
            summa_cli_strbuf_append_cstr(&sb, " <ARG>");
        } else if (min_pos == 0u) {
            summa_cli_strbuf_append_cstr(&sb, " [ARGS]");
        } else {
            summa_cli_strbuf_append_cstr(&sb, " <ARGS>");
        }
    }
    summa_cli_strbuf_append_char(&sb, '\n');

    /* Commands section */
    if (subcmd_count > 0u) {
        summa_cli_strbuf_append_cstr(&sb, "\nCommands:\n");
        size_t max_cmd_w = 0u;
        for (size_t i = 0u; i < subcmd_count; i++) {
            const size_t nlen = strlen(subcommands[i].name);
            if (nlen > max_cmd_w) {
                max_cmd_w = nlen;
            }
        }
        if (max_cmd_w < 12u) {
            max_cmd_w = 12u;
        }
        for (size_t i = 0u; i < subcmd_count; i++) {
            const size_t nlen = strlen(subcommands[i].name);
            summa_cli_strbuf_append_cstr(&sb, "  ");
            summa_cli_strbuf_append_cstr(&sb, subcommands[i].name);
            if (subcommands[i].summary != nullptr && subcommands[i].summary[0] != '\0') {
                summa_cli_strbuf_append_spaces(&sb, (max_cmd_w - nlen) + 2u);
                summa_cli_strbuf_append_cstr(&sb, subcommands[i].summary);
            }
            summa_cli_strbuf_append_char(&sb, '\n');
        }
    }

    /* Build scope arrays outer (0) -> leaf (depth) */
    const size_t           scope_total = depth + 1u;
    const SummaCliOptDef** scope_opts  = (const SummaCliOptDef**)calloc(scope_total, sizeof(const SummaCliOptDef*));
    size_t*                scope_cnts  = (size_t*)calloc(scope_total, sizeof(size_t));
    if (scope_opts == nullptr || scope_cnts == nullptr) {
        free((void*)scope_opts);
        free(scope_cnts);
        summa_cli_strbuf_free(&sb);
        return nullptr;
    }
    scope_opts[0] = app->options;
    scope_cnts[0] = app->option_count;
    for (size_t d = 0u; d < depth; d++) {
        scope_opts[d + 1u] = cmd_stack[d]->options;
        scope_cnts[d + 1u] = cmd_stack[d]->option_count;
    }

    bool has_h    = false;
    bool has_help = false;
    bool has_ver  = false;
    for (size_t s = 0u; s < scope_total; s++) {
        if (summa_cli_scope_has_short(scope_opts[s], scope_cnts[s], 'h')) {
            has_h = true;
        }
        if (summa_cli_scope_has_long(scope_opts[s], scope_cnts[s], "help")) {
            has_help = true;
        }
        if (summa_cli_scope_has_long(scope_opts[s], scope_cnts[s], "version")) {
            has_ver = true;
        }
    }

    const SummaCliOptDef builtin_help_def = {
        .short_name = has_h ? '\0' : 'h',
        .long_name  = has_help ? nullptr : "help",
        .help       = "Print help information",
        .kind       = SUMMA_CLI_BOOL,
    };
    const SummaCliOptDef builtin_ver_def = {
        .long_name = "version",
        .help      = "Print version information",
        .kind      = SUMMA_CLI_BOOL,
    };

    const bool show_help_row    = !(has_h && has_help);
    const bool show_version_row = (depth == 0u && app->version != nullptr && app->version[0] != '\0' && !has_ver);

    /* Local options (+ built-ins) */
    const size_t        leaf_cnt   = scope_cnts[depth];
    const size_t        local_cap  = leaf_cnt + (show_help_row ? 1u : 0u) + (show_version_row ? 1u : 0u);
    SummaCliHelpOptRow* local_rows = nullptr;
    size_t              local_cnt  = 0u;
    if (local_cap > 0u) {
        local_rows = (SummaCliHelpOptRow*)calloc(local_cap, sizeof(SummaCliHelpOptRow));
        if (local_rows == nullptr) {
            free((void*)scope_opts);
            free(scope_cnts);
            summa_cli_strbuf_free(&sb);
            return nullptr;
        }
        for (size_t i = 0u; i < leaf_cnt; i++) {
            char* left = summa_cli_format_opt_left(&scope_opts[depth][i]);
            if (left == nullptr) {
                sb.oom = true;
                break;
            }
            local_rows[local_cnt++] = (SummaCliHelpOptRow){
                .left = left,
                .def  = &scope_opts[depth][i],
            };
        }
        if (!sb.oom && show_help_row) {
            char* left = summa_cli_format_opt_left(&builtin_help_def);
            if (left == nullptr) {
                sb.oom = true;
            } else {
                local_rows[local_cnt++] = (SummaCliHelpOptRow){
                    .left = left,
                    .def  = &builtin_help_def,
                };
            }
        }
        if (!sb.oom && show_version_row) {
            char* left = summa_cli_format_opt_left(&builtin_ver_def);
            if (left == nullptr) {
                sb.oom = true;
            } else {
                local_rows[local_cnt++] = (SummaCliHelpOptRow){
                    .left = left,
                    .def  = &builtin_ver_def,
                };
            }
        }
    }

    if (!sb.oom) {
        summa_cli_append_option_rows(&sb, "Options", local_rows, local_cnt);
    }

    for (size_t i = 0u; i < local_cnt; i++) {
        free((void*)local_rows[i].left);
    }
    free(local_rows);

    /* Global / inherited ancestor options when in a subcommand */
    if (!sb.oom && depth > 0u) {
        size_t global_cap = 0u;
        for (size_t s = 0u; s < depth; s++) {
            global_cap += scope_cnts[s];
        }
        if (global_cap > 0u) {
            SummaCliHelpOptRow* global_rows = (SummaCliHelpOptRow*)calloc(global_cap, sizeof(SummaCliHelpOptRow));
            size_t              global_cnt  = 0u;
            if (global_rows == nullptr) {
                sb.oom = true;
            } else {
                for (size_t s = 0u; s < depth && !sb.oom; s++) {
                    for (size_t i = 0u; i < scope_cnts[s]; i++) {
                        const SummaCliOptDef* def = &scope_opts[s][i];
                        if (summa_cli_is_shadowed_below(scope_opts, scope_cnts, s, depth, def)) {
                            continue;
                        }
                        char* left = summa_cli_format_opt_left(def);
                        if (left == nullptr) {
                            sb.oom = true;
                            break;
                        }
                        global_rows[global_cnt++] = (SummaCliHelpOptRow){
                            .left = left,
                            .def  = def,
                        };
                    }
                }
                if (!sb.oom && global_cnt > 0u) {
                    summa_cli_append_option_rows(&sb, "Global Options", global_rows, global_cnt);
                }
                for (size_t i = 0u; i < global_cnt; i++) {
                    free((void*)global_rows[i].left);
                }
                free(global_rows);
            }
        }
    }

    free((void*)scope_opts);
    free(scope_cnts);
    return summa_cli_strbuf_take(&sb);
}

/* ── Public API Implementation ──────────────────────────────────────────── */

SummaCliResult summa_cli_parse_args(const SummaCliApp* app, int argc, const char* const* argv) {
    SummaCliResult result = {};
    if (app == nullptr) {
        summa_cli_err_plain(&result, "app specification must not be null");
        result.status = SUMMA_CLI_ERROR;
        return result;
    }
    if (argc < 0 || (argc > 0 && argv == nullptr)) {
        summa_cli_err_plain(&result, "invalid argument vector");
        result.status = SUMMA_CLI_ERROR;
        return result;
    }
    for (int i = 1; i < argc; i++) {
        if (argv[i] == nullptr) {
            summa_cli_err_plain(&result, "argument vector contains null entry");
            result.status = SUMMA_CLI_ERROR;
            return result;
        }
    }

    SummaCliCmdStack cmd_stack = {};
    if (!summa_cli_register_scope_options(&result, app->options, app->option_count, 0u) ||
        !summa_cli_validate_subcommand_array(app->subcommands, app->subcommand_count, &result)) {
        return summa_cli_fail_result(&result, &cmd_stack);
    }

    const SummaCliSubcommand* active_subs      = app->subcommands;
    size_t                    active_sub_count = app->subcommand_count;
    size_t                    active_min_pos   = app->min_positionals;
    size_t                    active_max_pos   = app->max_positionals;
    bool                      end_of_options   = false;

    for (int i = 1; i < argc; i++) {
        const char* arg = argv[i];

        if (end_of_options) {
            if (!summa_cli_push_positional(&result, arg)) {
                return summa_cli_fail_result(&result, &cmd_stack);
            }
            continue;
        }

        if (strcmp(arg, "--") == 0) {
            end_of_options = true;
            continue;
        }

        if (strcmp(arg, "-") == 0 || arg[0] != '-') {
            if (arg[0] != '-' && active_sub_count > 0u && result.positional_count == 0u) {
                const SummaCliSubcommand* matched = nullptr;
                for (size_t s = 0u; s < active_sub_count; s++) {
                    if (strcmp(active_subs[s].name, arg) == 0) {
                        matched = &active_subs[s];
                        break;
                    }
                }
                if (matched != nullptr) {
                    if (!summa_cli_push_subcommand(&result, &cmd_stack, matched) ||
                        !summa_cli_register_scope_options(
                            &result, matched->options, matched->option_count, result.subcommand_depth) ||
                        !summa_cli_validate_subcommand_array(
                            matched->subcommands, matched->subcommand_count, &result)) {
                        return summa_cli_fail_result(&result, &cmd_stack);
                    }
                    active_subs      = matched->subcommands;
                    active_sub_count = matched->subcommand_count;
                    active_min_pos   = matched->min_positionals;
                    active_max_pos   = matched->max_positionals;
                    continue;
                }
                if (active_max_pos == 0u) {
                    summa_cli_err_str(&result, "unknown subcommand '", arg, "'");
                    return summa_cli_fail_result(&result, &cmd_stack);
                }
            }
            if (!summa_cli_push_positional(&result, arg)) {
                return summa_cli_fail_result(&result, &cmd_stack);
            }
            continue;
        }

        if (arg[0] == '-' && arg[1] == '-') {
            const char*  name_start = arg + 2;
            const char*  eq         = strchr(name_start, '=');
            const size_t name_len   = (eq != nullptr) ? (size_t)(eq - name_start) : strlen(name_start);

            if (name_len == 0u) {
                summa_cli_err_plain(&result, "invalid empty option name");
                return summa_cli_fail_result(&result, &cmd_stack);
            }

            const size_t opt_idx = summa_cli_find_long_index(&result, name_start, name_len);
            if (opt_idx == SIZE_MAX) {
                if (name_len == 4u && memcmp(name_start, "help", 4u) == 0) {
                    if (eq != nullptr) {
                        summa_cli_err_plain(&result, "option '--help' does not take a value");
                        return summa_cli_fail_result(&result, &cmd_stack);
                    }
                    result.help_text = summa_cli_format_help_path(app, cmd_stack.items, cmd_stack.count);
                    free((void*)cmd_stack.items);
                    cmd_stack = (SummaCliCmdStack){};
                    summa_cli_free_transient(&result);
                    if (result.help_text == nullptr) {
                        summa_cli_err_plain(&result, "out of memory");
                        return summa_cli_fail_result(&result, nullptr);
                    }
                    result.status = SUMMA_CLI_HELP;
                    return result;
                }
                if (app->version != nullptr && name_len == 7u && memcmp(name_start, "version", 7u) == 0) {
                    if (eq != nullptr) {
                        summa_cli_err_plain(&result, "option '--version' does not take a value");
                        return summa_cli_fail_result(&result, &cmd_stack);
                    }
                    free((void*)cmd_stack.items);
                    cmd_stack = (SummaCliCmdStack){};
                    summa_cli_free_transient(&result);
                    result.status = SUMMA_CLI_VERSION;
                    return result;
                }
                summa_cli_err_nstr(&result, "unknown option '--", name_start, name_len, "'");
                return summa_cli_fail_result(&result, &cmd_stack);
            }

            if (result._options[opt_idx].def->kind == SUMMA_CLI_BOOL) {
                if (eq == nullptr) {
                    result._options[opt_idx].bool_val = true;
                    result._options[opt_idx].was_set  = true;
                } else if (!summa_cli_assign_value(&result, opt_idx, eq + 1, true, name_start, name_len, '\0')) {
                    return summa_cli_fail_result(&result, &cmd_stack);
                }
            } else {
                const char* val_str = nullptr;
                if (eq != nullptr) {
                    val_str = eq + 1;
                } else if (i + 1 < argc) {
                    val_str = argv[++i];
                } else {
                    summa_cli_err_nstr(&result, "option '--", name_start, name_len, "' requires a value");
                    return summa_cli_fail_result(&result, &cmd_stack);
                }
                if (!summa_cli_assign_value(&result, opt_idx, val_str, true, name_start, name_len, '\0')) {
                    return summa_cli_fail_result(&result, &cmd_stack);
                }
            }
            continue;
        }

        /* Short option or short option bundle */
        bool saw_help = false;
        for (size_t pos = 1u; arg[pos] != '\0';) {
            const char   ch      = arg[pos];
            const size_t opt_idx = summa_cli_find_short_index(&result, ch);
            if (opt_idx == SIZE_MAX) {
                if (ch == 'h') {
                    saw_help = true;
                    pos++;
                    continue;
                }
                summa_cli_err_char(&result, "unknown option '-", ch, "'");
                return summa_cli_fail_result(&result, &cmd_stack);
            }

            if (result._options[opt_idx].def->kind == SUMMA_CLI_BOOL) {
                result._options[opt_idx].bool_val = true;
                result._options[opt_idx].was_set  = true;
                pos++;
            } else {
                const char* val_str = nullptr;
                if (arg[pos + 1u] != '\0') {
                    val_str = &arg[pos + 1u];
                } else if (i + 1 < argc) {
                    val_str = argv[++i];
                } else {
                    summa_cli_err_char(&result, "option '-", ch, "' requires a value");
                    return summa_cli_fail_result(&result, &cmd_stack);
                }
                if (!summa_cli_assign_value(&result, opt_idx, val_str, false, nullptr, 0u, ch)) {
                    return summa_cli_fail_result(&result, &cmd_stack);
                }
                break;
            }
        }

        if (saw_help) {
            result.help_text = summa_cli_format_help_path(app, cmd_stack.items, cmd_stack.count);
            free((void*)cmd_stack.items);
            cmd_stack = (SummaCliCmdStack){};
            summa_cli_free_transient(&result);
            if (result.help_text == nullptr) {
                summa_cli_err_plain(&result, "out of memory");
                return summa_cli_fail_result(&result, nullptr);
            }
            result.status = SUMMA_CLI_HELP;
            return result;
        }
    }

    free((void*)cmd_stack.items);
    cmd_stack = (SummaCliCmdStack){};

    /* Check required options across active scopes */
    for (size_t i = 0u; i < result._option_count; i++) {
        const SummaCliParsedOption* opt = &result._options[i];
        if (opt->def->required && !opt->was_set) {
            if (opt->def->long_name != nullptr) {
                summa_cli_err_str(&result, "missing required option '--", opt->def->long_name, "'");
            } else {
                summa_cli_err_char(&result, "missing required option '-", opt->def->short_name, "'");
            }
            return summa_cli_fail_result(&result, nullptr);
        }
    }

    if (active_min_pos > active_max_pos) {
        summa_cli_err_plain(&result, "invalid positional argument bounds");
        return summa_cli_fail_result(&result, nullptr);
    }
    if (result.positional_count < active_min_pos) {
        snprintf(result.error_message,
                 sizeof(result.error_message),
                 "expected at least %zu positional argument(s), got %zu",
                 active_min_pos,
                 result.positional_count);
        return summa_cli_fail_result(&result, nullptr);
    }
    if (result.positional_count > active_max_pos) {
        snprintf(result.error_message,
                 sizeof(result.error_message),
                 "expected at most %zu positional argument(s), got %zu",
                 active_max_pos,
                 result.positional_count);
        return summa_cli_fail_result(&result, nullptr);
    }

    /* Commit outputs only after full validation passes */
    for (size_t i = 0u; i < result._option_count; i++) {
        const SummaCliParsedOption* opt = &result._options[i];
        const SummaCliOptDef*       def = opt->def;
        if (def->out_set != nullptr) {
            *def->out_set = opt->was_set;
        }
        switch (def->kind) {
        case SUMMA_CLI_BOOL:
            if (def->out_bool != nullptr) {
                *def->out_bool = opt->bool_val;
            }
            break;
        case SUMMA_CLI_INT64:
            if (def->out_i64 != nullptr) {
                *def->out_i64 = opt->i64_val;
            }
            break;
        case SUMMA_CLI_DOUBLE:
            if (def->out_f64 != nullptr) {
                *def->out_f64 = opt->f64_val;
            }
            break;
        case SUMMA_CLI_STRING:
            if (def->out_str != nullptr) {
                *def->out_str = opt->str_val;
            }
            break;
        case SUMMA_CLI_STRING_LIST:
            if (def->out_list != nullptr) {
                *def->out_list = opt->list_val;
            }
            break;
        }
    }

    result.status = SUMMA_CLI_OK;
    return result;
}

SummaCliResult summa_cli_parse(const SummaCliApp* app, int argc, char* const* argv) {
    if (argc < 0 || (argc > 0 && argv == nullptr)) {
        SummaCliResult err = {};
        summa_cli_err_plain(&err, "invalid argument vector");
        err.status = SUMMA_CLI_ERROR;
        return err;
    }
    if (argc == 0) {
        return summa_cli_parse_args(app, 0, nullptr);
    }

    const char*  stack_argv[64] = {};
    const char** copy           = stack_argv;
    bool         heap_allocated = false;
    if ((size_t)argc > (sizeof(stack_argv) / sizeof(stack_argv[0]))) {
        copy = (const char**)calloc((size_t)argc, sizeof(const char*));
        if (copy == nullptr) {
            SummaCliResult err = {};
            summa_cli_err_plain(&err, "out of memory");
            err.status = SUMMA_CLI_ERROR;
            return err;
        }
        heap_allocated = true;
    }
    for (int i = 0; i < argc; i++) {
        copy[i] = argv[i];
    }

    SummaCliResult res = summa_cli_parse_args(app, argc, copy);
    if (heap_allocated) {
        free((void*)copy);
    }
    return res;
}

void summa_cli_result_free(SummaCliResult* result) {
    if (result == nullptr) {
        return;
    }
    summa_cli_free_transient(result);
    free((void*)result->subcommand_path);
    free(result->help_text);
    *result = (SummaCliResult){};
}

static const SummaCliParsedOption* summa_cli_lookup_result_opt(const SummaCliResult* result, const char* name) {
    if (result == nullptr || result->status != SUMMA_CLI_OK || name == nullptr) {
        return nullptr;
    }
    const char* key = name;
    if (key[0] == '-' && key[1] == '-') {
        key += 2;
    } else if (key[0] == '-') {
        key += 1;
    }
    if (key[0] == '\0') {
        return nullptr;
    }
    const bool single_char = (key[1] == '\0');
    for (size_t i = result->_option_count; i > 0u; i--) {
        const SummaCliParsedOption* opt = &result->_options[i - 1u];
        const SummaCliOptDef*       def = opt->def;
        if (def->long_name != nullptr && strcmp(def->long_name, key) == 0) {
            return opt;
        }
        if (single_char && def->short_name != '\0' && def->short_name == key[0]) {
            return opt;
        }
    }
    return nullptr;
}

bool summa_cli_has(const SummaCliResult* result, const char* name) {
    const SummaCliParsedOption* opt = summa_cli_lookup_result_opt(result, name);
    return (opt != nullptr) ? opt->was_set : false;
}

bool summa_cli_get_bool(const SummaCliResult* result, const char* name, bool* out) {
    const SummaCliParsedOption* opt = summa_cli_lookup_result_opt(result, name);
    if (opt == nullptr || out == nullptr || opt->def->kind != SUMMA_CLI_BOOL) {
        return false;
    }
    *out = opt->bool_val;
    return true;
}

bool summa_cli_get_i64(const SummaCliResult* result, const char* name, int64_t* out) {
    const SummaCliParsedOption* opt = summa_cli_lookup_result_opt(result, name);
    if (opt == nullptr || out == nullptr || opt->def->kind != SUMMA_CLI_INT64) {
        return false;
    }
    *out = opt->i64_val;
    return true;
}

bool summa_cli_get_f64(const SummaCliResult* result, const char* name, double* out) {
    const SummaCliParsedOption* opt = summa_cli_lookup_result_opt(result, name);
    if (opt == nullptr || out == nullptr || opt->def->kind != SUMMA_CLI_DOUBLE) {
        return false;
    }
    *out = opt->f64_val;
    return true;
}

bool summa_cli_get_str(const SummaCliResult* result, const char* name, const char** out) {
    const SummaCliParsedOption* opt = summa_cli_lookup_result_opt(result, name);
    if (opt == nullptr || out == nullptr || opt->def->kind != SUMMA_CLI_STRING) {
        return false;
    }
    *out = opt->str_val;
    return true;
}

bool summa_cli_get_str_list(const SummaCliResult* result, const char* name, SummaCliStringList* out) {
    const SummaCliParsedOption* opt = summa_cli_lookup_result_opt(result, name);
    if (opt == nullptr || out == nullptr || opt->def->kind != SUMMA_CLI_STRING_LIST) {
        return false;
    }
    *out = opt->list_val;
    return true;
}

char* summa_cli_format_help(const SummaCliApp* app, const char* subcommand_name) {
    if (app == nullptr) {
        return nullptr;
    }
    if (subcommand_name == nullptr || subcommand_name[0] == '\0') {
        return summa_cli_format_help_path(app, nullptr, 0u);
    }

    SummaCliCmdStack          cmd_stack = {};
    const SummaCliSubcommand* subs      = app->subcommands;
    size_t                    sub_count = app->subcommand_count;
    const char*               p         = subcommand_name;

    while (*p != '\0') {
        while (*p != '\0' && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char* tok_start = p;
        while (*p != '\0' && !isspace((unsigned char)*p)) {
            p++;
        }
        const size_t tok_len = (size_t)(p - tok_start);

        if (subs == nullptr && sub_count > 0u) {
            free((void*)cmd_stack.items);
            return nullptr;
        }
        const SummaCliSubcommand* found = nullptr;
        for (size_t i = 0u; i < sub_count; i++) {
            if (subs[i].name != nullptr && strlen(subs[i].name) == tok_len &&
                memcmp(subs[i].name, tok_start, tok_len) == 0) {
                found = &subs[i];
                break;
            }
        }
        if (found == nullptr) {
            free((void*)cmd_stack.items);
            return nullptr;
        }
        if (cmd_stack.count >= cmd_stack.cap) {
            const size_t               new_cap = (cmd_stack.cap == 0u) ? 4u : cmd_stack.cap * 2u;
            const SummaCliSubcommand** grown   = (const SummaCliSubcommand**)summa_cli_realloc_array(
                (void*)cmd_stack.items, new_cap, sizeof(const SummaCliSubcommand*));
            if (grown == nullptr) {
                free((void*)cmd_stack.items);
                return nullptr;
            }
            cmd_stack.items = grown;
            cmd_stack.cap   = new_cap;
        }
        cmd_stack.items[cmd_stack.count++] = found;
        subs                               = found->subcommands;
        sub_count                          = found->subcommand_count;
    }

    if (cmd_stack.count == 0u) {
        free((void*)cmd_stack.items);
        return nullptr;
    }

    char* text = summa_cli_format_help_path(app, cmd_stack.items, cmd_stack.count);
    free((void*)cmd_stack.items);
    return text;
}

bool summa_cli_print_help(const SummaCliApp* app, const char* subcommand_name, FILE* stream) {
    if (app == nullptr || stream == nullptr) {
        return false;
    }
    char* text = summa_cli_format_help(app, subcommand_name);
    if (text == nullptr) {
        return false;
    }
    const int ok = fputs(text, stream);
    free(text);
    return ok != EOF;
}

void summa_cli_free_string(char* str) {
    free(str);
}

#endif /* SUMMA_CLI_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CLI_IMPLEMENTATION */
