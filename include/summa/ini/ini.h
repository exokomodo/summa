#ifndef SUMMA_INI_H
#define SUMMA_INI_H

/*
 * summa/ini/ini.h — Zero-dependency INI and .env parser, DOM, interpolator, and writer.
 *
 * Features:
 *   - Order-preserving DOM for INI sections (root section "") and .env entries
 *   - UTF-8 BOM stripping, LF/CRLF/CR newlines, # and ; comments, whitespace-guarded inline comments
 *   - Quoted section headers (e.g. [remote "origin"]), duplicate-key policies, case-insensitive lookup
 *   - Single-quoted literal, backtick literal (.env), double-quoted escapes (\n \r \t \\ \" \0 \xHH \uXXXX \$)
 *   - Backslash multiline continuations and quoted multiline values
 *   - Variable interpolation ($$, $VAR, ${VAR}, ${sec.key}, :-, -, :+, +, :?, ?) with cycle detection
 *   - Typed getters (i64, u64, finite double, bool), mutation, merge, and lossless writer
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_INI_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Status & Errors ──────────────────────────────────────────────────────── */

typedef enum SummaIniStatus {
    SUMMA_INI_OK = 0,
    SUMMA_INI_ERR_INVALID_ARG,
    SUMMA_INI_ERR_ALLOC,
    SUMMA_INI_ERR_SYNTAX,
    SUMMA_INI_ERR_UNTERMINATED_STRING,
    SUMMA_INI_ERR_UNTERMINATED_SECTION,
    SUMMA_INI_ERR_INTERP_CYCLE,
    SUMMA_INI_ERR_INTERP_MISSING,
    SUMMA_INI_ERR_DUPLICATE_KEY,
    SUMMA_INI_ERR_NOT_FOUND,
    SUMMA_INI_ERR_TYPE,
} SummaIniStatus;

const char* summa_ini_status_str(SummaIniStatus status);

typedef struct SummaIniError {
    SummaIniStatus status;
    size_t         line;
    size_t         column;
    char           message[160];
} SummaIniError;

/* ── Options ──────────────────────────────────────────────────────────────── */

typedef enum SummaIniDuplicatePolicy {
    SUMMA_INI_DUP_OVERWRITE = 0,
    SUMMA_INI_DUP_KEEP_FIRST,
    SUMMA_INI_DUP_APPEND,
    SUMMA_INI_DUP_ERROR,
} SummaIniDuplicatePolicy;

typedef const char* (*SummaIniEnvLookupFn)(const char* name, size_t name_len, void* userdata);

typedef struct SummaIniOptions {
    bool                    dotenv_mode;
    bool                    allow_colon_sep;
    bool                    allow_inline_comments;
    bool                    allow_multiline;
    bool                    allow_bare_keys;
    bool                    case_insensitive;
    bool                    interpolate;
    SummaIniDuplicatePolicy duplicate_policy;
    SummaIniEnvLookupFn     env_lookup;
    void*                   env_userdata;
} SummaIniOptions;

SummaIniOptions summa_ini_options_default(void);
SummaIniOptions summa_ini_options_dotenv(void);

/* ── DOM & Buffer ─────────────────────────────────────────────────────────── */

typedef struct SummaIniEntry {
    char*  key;
    size_t key_len;
    char*  value;
    size_t value_len;
    size_t line;
    bool   no_interp;
} SummaIniEntry;

typedef struct SummaIniSection {
    char*          name;
    size_t         name_len;
    SummaIniEntry* entries;
    size_t         count;
    size_t         cap;
} SummaIniSection;

typedef struct SummaIniDoc {
    SummaIniSection* sections;
    size_t           count;
    size_t           cap;
    bool             case_insensitive;
} SummaIniDoc;

typedef struct SummaIniBuffer {
    char*  data;
    size_t len;
    size_t cap;
} SummaIniBuffer;

/* ── Lifecycle ────────────────────────────────────────────────────────────── */

void summa_ini_init(SummaIniDoc* doc, bool case_insensitive);
void summa_ini_free(SummaIniDoc* doc);
void summa_ini_clear(SummaIniDoc* doc);
void summa_ini_buffer_free(SummaIniBuffer* buf);

/* ── Parsing ──────────────────────────────────────────────────────────────── */

SummaIniStatus summa_ini_parse(
    const char* input, size_t len, const SummaIniOptions* opts, SummaIniDoc* out_doc, SummaIniError* out_err);
SummaIniStatus
summa_ini_parse_cstr(const char* input, const SummaIniOptions* opts, SummaIniDoc* out_doc, SummaIniError* out_err);
SummaIniStatus summa_ini_parse_dotenv(const char*         input,
                                      size_t              len,
                                      SummaIniEnvLookupFn env_lookup,
                                      void*               env_userdata,
                                      SummaIniDoc*        out_doc,
                                      SummaIniError*      out_err);

/* ── Queries ──────────────────────────────────────────────────────────────── */

const SummaIniSection* summa_ini_find_section(const SummaIniDoc* doc, const char* section);
bool                   summa_ini_has_section(const SummaIniDoc* doc, const char* section);
bool                   summa_ini_has_key(const SummaIniDoc* doc, const char* section, const char* key);
const char* summa_ini_get(const SummaIniDoc* doc, const char* section, const char* key, const char* fallback);
bool        summa_ini_get_n(
    const SummaIniDoc* doc, const char* section, const char* key, const char** out_val, size_t* out_len);
size_t summa_ini_get_all(
    const SummaIniDoc* doc, const char* section, const char* key, const char** out_vals, size_t max_vals);

SummaIniStatus summa_ini_get_i64(const SummaIniDoc* doc, const char* section, const char* key, int64_t* out);
SummaIniStatus summa_ini_get_u64(const SummaIniDoc* doc, const char* section, const char* key, uint64_t* out);
SummaIniStatus summa_ini_get_double(const SummaIniDoc* doc, const char* section, const char* key, double* out);
SummaIniStatus summa_ini_get_bool(const SummaIniDoc* doc, const char* section, const char* key, bool* out);

/* ── Mutation, Merge, Write, Expand ───────────────────────────────────────── */

SummaIniStatus summa_ini_set(SummaIniDoc* doc, const char* section, const char* key, const char* value);
SummaIniStatus
summa_ini_set_n(SummaIniDoc* doc, const char* section, const char* key, const char* value, size_t value_len);
SummaIniStatus
summa_ini_append(SummaIniDoc* doc, const char* section, const char* key, const char* value, size_t value_len);
bool           summa_ini_remove_key(SummaIniDoc* doc, const char* section, const char* key);
bool           summa_ini_remove_section(SummaIniDoc* doc, const char* section);
SummaIniStatus summa_ini_merge(SummaIniDoc* dst, const SummaIniDoc* src, bool overwrite);
SummaIniStatus summa_ini_write(const SummaIniDoc* doc, bool dotenv_format, SummaIniBuffer* out);
SummaIniStatus summa_ini_expand(const SummaIniDoc*  doc,
                                const char*         section,
                                const char*         input,
                                size_t              len,
                                SummaIniEnvLookupFn env_lookup,
                                void*               env_userdata,
                                SummaIniBuffer*     out,
                                SummaIniError*      out_err);

#endif /* SUMMA_INI_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_INI_IMPLEMENTATION
#ifndef SUMMA_INI_IMPLEMENTATION_ONCE
#define SUMMA_INI_IMPLEMENTATION_ONCE

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_INI__MAX_INTERP_DEPTH 32u

/* ── Utility Helpers ──────────────────────────────────────────────────────── */

const char* summa_ini_status_str(SummaIniStatus status) {
    switch (status) {
    case SUMMA_INI_OK:
        return "ok";
    case SUMMA_INI_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_INI_ERR_ALLOC:
        return "out of memory";
    case SUMMA_INI_ERR_SYNTAX:
        return "syntax error";
    case SUMMA_INI_ERR_UNTERMINATED_STRING:
        return "unterminated quoted string";
    case SUMMA_INI_ERR_UNTERMINATED_SECTION:
        return "unterminated section header";
    case SUMMA_INI_ERR_INTERP_CYCLE:
        return "variable interpolation cycle";
    case SUMMA_INI_ERR_INTERP_MISSING:
        return "required variable missing or empty";
    case SUMMA_INI_ERR_DUPLICATE_KEY:
        return "duplicate key";
    case SUMMA_INI_ERR_NOT_FOUND:
        return "key not found";
    case SUMMA_INI_ERR_TYPE:
        return "type conversion error";
    }
    return "unknown error";
}

SummaIniOptions summa_ini_options_default(void) {
    return (SummaIniOptions){
        .dotenv_mode           = false,
        .allow_colon_sep       = false,
        .allow_inline_comments = true,
        .allow_multiline       = true,
        .allow_bare_keys       = false,
        .case_insensitive      = false,
        .interpolate           = false,
        .duplicate_policy      = SUMMA_INI_DUP_OVERWRITE,
        .env_lookup            = nullptr,
        .env_userdata          = nullptr,
    };
}

SummaIniOptions summa_ini_options_dotenv(void) {
    return (SummaIniOptions){
        .dotenv_mode           = true,
        .allow_colon_sep       = false,
        .allow_inline_comments = true,
        .allow_multiline       = true,
        .allow_bare_keys       = false,
        .case_insensitive      = false,
        .interpolate           = true,
        .duplicate_policy      = SUMMA_INI_DUP_OVERWRITE,
        .env_lookup            = nullptr,
        .env_userdata          = nullptr,
    };
}

static void summa_ini__set_err(SummaIniError* err, SummaIniStatus st, size_t line, size_t col, const char* msg) {
    if (!err) {
        return;
    }
    err->status = st;
    err->line   = line;
    err->column = col;
    snprintf(err->message, sizeof(err->message), "%.140s", msg ? msg : summa_ini_status_str(st));
}

static bool summa_ini__is_hspace(char c) {
    return c == ' ' || c == '\t';
}

static bool summa_ini__is_ident_start(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool summa_ini__is_ident_char(char c) {
    return summa_ini__is_ident_start(c) || (c >= '0' && c <= '9');
}

static unsigned char summa_ini__tolower_ascii(unsigned char c) {
    if (c >= 'A' && c <= 'Z') {
        return (unsigned char)(c + ('a' - 'A'));
    }
    return c;
}

static bool summa_ini__eq_n(const char* a, size_t alen, const char* b, size_t blen, bool ci) {
    if (alen != blen) {
        return false;
    }
    if (!ci) {
        return alen == 0u || memcmp(a, b, alen) == 0;
    }
    for (size_t i = 0u; i < alen; ++i) {
        if (summa_ini__tolower_ascii((unsigned char)a[i]) != summa_ini__tolower_ascii((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static int summa_ini__hex_val(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

static char* summa_ini__dup_n(const char* s, size_t len) {
    char* copy = (char*)malloc(len + 1u);
    if (!copy) {
        return nullptr;
    }
    if (len > 0u && s) {
        memcpy(copy, s, len);
    }
    copy[len] = '\0';
    return copy;
}

static bool summa_ini__buf_reserve(SummaIniBuffer* buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + extra + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 64u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* grown = (char*)realloc(buf->data, new_cap);
    if (!grown) {
        return false;
    }
    buf->data = grown;
    buf->cap  = new_cap;
    return true;
}

static bool summa_ini__buf_push_c(SummaIniBuffer* buf, char c) {
    if (!summa_ini__buf_reserve(buf, 1u)) {
        return false;
    }
    buf->data[buf->len++] = c;
    buf->data[buf->len]   = '\0';
    return true;
}

static bool summa_ini__buf_push_n(SummaIniBuffer* buf, const char* s, size_t len) {
    if (!summa_ini__buf_reserve(buf, len)) {
        return false;
    }
    if (len > 0u && s) {
        memcpy(buf->data + buf->len, s, len);
        buf->len += len;
    }
    buf->data[buf->len] = '\0';
    return true;
}

static bool summa_ini__buf_push_utf8(SummaIniBuffer* buf, uint32_t cp) {
    if (cp <= 0x7fu) {
        return summa_ini__buf_push_c(buf, (char)cp);
    }
    if (cp <= 0x7ffu) {
        char seq[2] = {(char)(0xc0u | (cp >> 6u)), (char)(0x80u | (cp & 0x3fu))};
        return summa_ini__buf_push_n(buf, seq, 2u);
    }
    if (cp <= 0xffffu) {
        char seq[3] = {
            (char)(0xe0u | (cp >> 12u)),
            (char)(0x80u | ((cp >> 6u) & 0x3fu)),
            (char)(0x80u | (cp & 0x3fu)),
        };
        return summa_ini__buf_push_n(buf, seq, 3u);
    }
    return false;
}

/* ── Lifecycle & DOM Internals ────────────────────────────────────────────── */

void summa_ini_init(SummaIniDoc* doc, bool case_insensitive) {
    if (!doc) {
        return;
    }
    *doc = (SummaIniDoc){.case_insensitive = case_insensitive};
}

void summa_ini_free(SummaIniDoc* doc) {
    if (!doc) {
        return;
    }
    for (size_t i = 0u; i < doc->count; ++i) {
        SummaIniSection* sec = &doc->sections[i];
        for (size_t j = 0u; j < sec->count; ++j) {
            free(sec->entries[j].key);
            free(sec->entries[j].value);
        }
        free(sec->entries);
        free(sec->name);
    }
    free(doc->sections);
    *doc = (SummaIniDoc){0};
}

void summa_ini_clear(SummaIniDoc* doc) {
    if (!doc) {
        return;
    }
    bool ci = doc->case_insensitive;
    summa_ini_free(doc);
    doc->case_insensitive = ci;
}

void summa_ini_buffer_free(SummaIniBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaIniBuffer){0};
}

static size_t summa_ini__find_section_idx(const SummaIniDoc* doc, const char* name, size_t len) {
    for (size_t i = 0u; i < doc->count; ++i) {
        if (summa_ini__eq_n(doc->sections[i].name, doc->sections[i].name_len, name, len, doc->case_insensitive)) {
            return i;
        }
    }
    return SIZE_MAX;
}

static SummaIniStatus summa_ini__get_or_add_section(SummaIniDoc* doc, const char* name, size_t len, size_t* out_idx) {
    size_t idx = summa_ini__find_section_idx(doc, name, len);
    if (idx != SIZE_MAX) {
        *out_idx = idx;
        return SUMMA_INI_OK;
    }
    if (doc->count == doc->cap) {
        size_t           new_cap = doc->cap == 0u ? 4u : doc->cap * 2u;
        SummaIniSection* grown   = (SummaIniSection*)realloc(doc->sections, new_cap * sizeof(SummaIniSection));
        if (!grown) {
            return SUMMA_INI_ERR_ALLOC;
        }
        doc->sections = grown;
        doc->cap      = new_cap;
    }
    char* name_copy = summa_ini__dup_n(name, len);
    if (!name_copy) {
        return SUMMA_INI_ERR_ALLOC;
    }
    doc->sections[doc->count] = (SummaIniSection){
        .name     = name_copy,
        .name_len = len,
    };
    *out_idx = doc->count++;
    return SUMMA_INI_OK;
}

static size_t summa_ini__find_entry_last(const SummaIniSection* sec, const char* key, size_t key_len, bool ci) {
    for (size_t i = sec->count; i > 0u; --i) {
        const SummaIniEntry* e = &sec->entries[i - 1u];
        if (summa_ini__eq_n(e->key, e->key_len, key, key_len, ci)) {
            return i - 1u;
        }
    }
    return SIZE_MAX;
}

static SummaIniStatus summa_ini__add_entry(SummaIniDoc*            doc,
                                           size_t                  sec_idx,
                                           const char*             key,
                                           size_t                  key_len,
                                           const char*             val,
                                           size_t                  val_len,
                                           size_t                  line,
                                           bool                    no_interp,
                                           SummaIniDuplicatePolicy policy) {
    SummaIniSection* sec      = &doc->sections[sec_idx];
    size_t           existing = summa_ini__find_entry_last(sec, key, key_len, doc->case_insensitive);
    if (existing != SIZE_MAX) {
        if (policy == SUMMA_INI_DUP_KEEP_FIRST) {
            return SUMMA_INI_OK;
        }
        if (policy == SUMMA_INI_DUP_ERROR) {
            return SUMMA_INI_ERR_DUPLICATE_KEY;
        }
        if (policy == SUMMA_INI_DUP_OVERWRITE) {
            char* new_val = summa_ini__dup_n(val, val_len);
            if (!new_val) {
                return SUMMA_INI_ERR_ALLOC;
            }
            free(sec->entries[existing].value);
            sec->entries[existing].value     = new_val;
            sec->entries[existing].value_len = val_len;
            sec->entries[existing].line      = line;
            sec->entries[existing].no_interp = no_interp;
            return SUMMA_INI_OK;
        }
    }

    if (sec->count == sec->cap) {
        size_t         new_cap = sec->cap == 0u ? 8u : sec->cap * 2u;
        SummaIniEntry* grown   = (SummaIniEntry*)realloc(sec->entries, new_cap * sizeof(SummaIniEntry));
        if (!grown) {
            return SUMMA_INI_ERR_ALLOC;
        }
        sec->entries = grown;
        sec->cap     = new_cap;
    }
    char* key_copy = summa_ini__dup_n(key, key_len);
    char* val_copy = summa_ini__dup_n(val, val_len);
    if (!key_copy || !val_copy) {
        free(key_copy);
        free(val_copy);
        return SUMMA_INI_ERR_ALLOC;
    }
    sec->entries[sec->count++] = (SummaIniEntry){
        .key       = key_copy,
        .key_len   = key_len,
        .value     = val_copy,
        .value_len = val_len,
        .line      = line,
        .no_interp = no_interp,
    };
    return SUMMA_INI_OK;
}

/* ── Interpolation Engine ─────────────────────────────────────────────────── */

typedef struct SummaIniInterpCtx {
    SummaIniDoc*        doc;
    bool                allow_mutate;
    uint8_t*            state;
    size_t*             sec_offsets;
    size_t              total_entries;
    SummaIniEnvLookupFn env_lookup;
    void*               env_userdata;
    SummaIniError*      err;
} SummaIniInterpCtx;

static SummaIniStatus summa_ini__expand_entry(SummaIniInterpCtx* ctx, size_t sec_idx, size_t ent_idx, unsigned depth);
static SummaIniStatus summa_ini__expand_slice(SummaIniInterpCtx* ctx,
                                              size_t             cur_sec_idx,
                                              const char*        src,
                                              size_t             len,
                                              size_t             line,
                                              unsigned           depth,
                                              SummaIniBuffer*    out);

static bool summa_ini__lookup_var(SummaIniInterpCtx* ctx,
                                  size_t             cur_sec_idx,
                                  const char*        name,
                                  size_t             name_len,
                                  size_t             line,
                                  unsigned           depth,
                                  const char**       out_val,
                                  size_t*            out_len,
                                  SummaIniStatus*    out_err) {
    *out_val = "";
    *out_len = 0u;
    *out_err = SUMMA_INI_OK;

    SummaIniDoc* doc = ctx->doc;
    if (cur_sec_idx < doc->count) {
        size_t eidx = summa_ini__find_entry_last(&doc->sections[cur_sec_idx], name, name_len, doc->case_insensitive);
        if (eidx != SIZE_MAX) {
            if (ctx->allow_mutate) {
                SummaIniStatus st = summa_ini__expand_entry(ctx, cur_sec_idx, eidx, depth + 1u);
                if (st != SUMMA_INI_OK) {
                    *out_err = st;
                    return false;
                }
            }
            const SummaIniEntry* e = &doc->sections[cur_sec_idx].entries[eidx];
            *out_val               = e->value;
            *out_len               = e->value_len;
            return true;
        }
    }

    const char* dot = (const char*)memchr(name, '.', name_len);
    if (dot && dot > name && (size_t)(dot - name) + 1u < name_len) {
        size_t s_len = (size_t)(dot - name);
        size_t k_len = name_len - s_len - 1u;
        size_t s_idx = summa_ini__find_section_idx(doc, name, s_len);
        if (s_idx != SIZE_MAX) {
            size_t eidx = summa_ini__find_entry_last(&doc->sections[s_idx], dot + 1, k_len, doc->case_insensitive);
            if (eidx != SIZE_MAX) {
                if (ctx->allow_mutate) {
                    SummaIniStatus st = summa_ini__expand_entry(ctx, s_idx, eidx, depth + 1u);
                    if (st != SUMMA_INI_OK) {
                        *out_err = st;
                        return false;
                    }
                }
                const SummaIniEntry* e = &doc->sections[s_idx].entries[eidx];
                *out_val               = e->value;
                *out_len               = e->value_len;
                return true;
            }
        }
    }

    size_t root_idx = summa_ini__find_section_idx(doc, "", 0u);
    if (root_idx != SIZE_MAX && root_idx != cur_sec_idx) {
        size_t eidx = summa_ini__find_entry_last(&doc->sections[root_idx], name, name_len, doc->case_insensitive);
        if (eidx != SIZE_MAX) {
            if (ctx->allow_mutate) {
                SummaIniStatus st = summa_ini__expand_entry(ctx, root_idx, eidx, depth + 1u);
                if (st != SUMMA_INI_OK) {
                    *out_err = st;
                    return false;
                }
            }
            const SummaIniEntry* e = &doc->sections[root_idx].entries[eidx];
            *out_val               = e->value;
            *out_len               = e->value_len;
            return true;
        }
    }

    if (ctx->env_lookup) {
        const char* ev = ctx->env_lookup(name, name_len, ctx->env_userdata);
        if (ev) {
            *out_val = ev;
            *out_len = strlen(ev);
            return true;
        }
    }
    (void)line;
    return false;
}

static SummaIniStatus summa_ini__expand_slice(SummaIniInterpCtx* ctx,
                                              size_t             cur_sec_idx,
                                              const char*        src,
                                              size_t             len,
                                              size_t             line,
                                              unsigned           depth,
                                              SummaIniBuffer*    out) {
    if (depth > SUMMA_INI__MAX_INTERP_DEPTH) {
        summa_ini__set_err(ctx->err, SUMMA_INI_ERR_INTERP_CYCLE, line, 1u, "interpolation depth exceeded");
        return SUMMA_INI_ERR_INTERP_CYCLE;
    }

    size_t i = 0u;
    while (i < len) {
        if (src[i] != '$') {
            if (!summa_ini__buf_push_c(out, src[i++])) {
                return SUMMA_INI_ERR_ALLOC;
            }
            continue;
        }
        if (i + 1u >= len) {
            if (!summa_ini__buf_push_c(out, '$')) {
                return SUMMA_INI_ERR_ALLOC;
            }
            break;
        }
        if (src[i + 1u] == '$') {
            if (!summa_ini__buf_push_c(out, '$')) {
                return SUMMA_INI_ERR_ALLOC;
            }
            i += 2u;
            continue;
        }
        if (src[i + 1u] == '{') {
            size_t expr_start = i + 2u;
            size_t p          = expr_start;
            int    brace_dep  = 1;
            while (p < len && brace_dep > 0) {
                if (src[p] == '$' && p + 1u < len && src[p + 1u] == '{') {
                    brace_dep += 1;
                    p += 2u;
                    continue;
                }
                if (src[p] == '}') {
                    brace_dep -= 1;
                    if (brace_dep == 0) {
                        break;
                    }
                }
                p += 1u;
            }
            if (brace_dep != 0) {
                summa_ini__set_err(ctx->err, SUMMA_INI_ERR_SYNTAX, line, i + 1u, "unterminated ${...} expression");
                return SUMMA_INI_ERR_SYNTAX;
            }
            size_t      expr_len = p - expr_start;
            const char* expr     = src + expr_start;
            i                    = p + 1u;

            size_t name_end = 0u;
            while (name_end < expr_len && expr[name_end] != ':' && expr[name_end] != '-' && expr[name_end] != '+' &&
                   expr[name_end] != '?') {
                name_end += 1u;
            }
            if (name_end == 0u) {
                summa_ini__set_err(ctx->err, SUMMA_INI_ERR_SYNTAX, line, expr_start, "empty variable name in ${...}");
                return SUMMA_INI_ERR_SYNTAX;
            }
            const char* name     = expr;
            size_t      name_len = name_end;

            bool        colon_mod = false;
            char        op        = '\0';
            const char* arg       = "";
            size_t      arg_len   = 0u;
            if (name_end < expr_len) {
                size_t op_pos = name_end;
                if (expr[op_pos] == ':') {
                    colon_mod = true;
                    op_pos += 1u;
                }
                if (op_pos >= expr_len || (expr[op_pos] != '-' && expr[op_pos] != '+' && expr[op_pos] != '?')) {
                    summa_ini__set_err(
                        ctx->err, SUMMA_INI_ERR_SYNTAX, line, expr_start + name_end, "invalid ${...} operator");
                    return SUMMA_INI_ERR_SYNTAX;
                }
                op      = expr[op_pos];
                arg     = expr + op_pos + 1u;
                arg_len = expr_len - (op_pos + 1u);
            }

            const char*    val    = "";
            size_t         vlen   = 0u;
            SummaIniStatus err_st = SUMMA_INI_OK;
            bool found = summa_ini__lookup_var(ctx, cur_sec_idx, name, name_len, line, depth, &val, &vlen, &err_st);
            if (err_st != SUMMA_INI_OK) {
                return err_st;
            }
            bool treat_unset = !found || (colon_mod && vlen == 0u);
            if (op == '\0') {
                if (found && !summa_ini__buf_push_n(out, val, vlen)) {
                    return SUMMA_INI_ERR_ALLOC;
                }
            } else if (op == '-') {
                if (treat_unset) {
                    SummaIniStatus st = summa_ini__expand_slice(ctx, cur_sec_idx, arg, arg_len, line, depth + 1u, out);
                    if (st != SUMMA_INI_OK) {
                        return st;
                    }
                } else if (!summa_ini__buf_push_n(out, val, vlen)) {
                    return SUMMA_INI_ERR_ALLOC;
                }
            } else if (op == '+') {
                if (!treat_unset) {
                    SummaIniStatus st = summa_ini__expand_slice(ctx, cur_sec_idx, arg, arg_len, line, depth + 1u, out);
                    if (st != SUMMA_INI_OK) {
                        return st;
                    }
                }
            } else if (op == '?') {
                if (treat_unset) {
                    if (arg_len > 0u) {
                        SummaIniBuffer msgbuf = {0};
                        SummaIniStatus st =
                            summa_ini__expand_slice(ctx, cur_sec_idx, arg, arg_len, line, depth + 1u, &msgbuf);
                        if (st != SUMMA_INI_OK) {
                            summa_ini_buffer_free(&msgbuf);
                            return st;
                        }
                        if (ctx->err) {
                            char   nbuf[64];
                            size_t cn = name_len < 48u ? name_len : 48u;
                            memcpy(nbuf, name, cn);
                            nbuf[cn]         = '\0';
                            ctx->err->status = SUMMA_INI_ERR_INTERP_MISSING;
                            ctx->err->line   = line;
                            ctx->err->column = 1u;
                            snprintf(ctx->err->message,
                                     sizeof(ctx->err->message),
                                     "missing variable '%.48s': %.80s",
                                     nbuf,
                                     msgbuf.data ? msgbuf.data : "");
                        }
                        summa_ini_buffer_free(&msgbuf);
                    } else if (ctx->err) {
                        char   nbuf[64];
                        size_t cn = name_len < 48u ? name_len : 48u;
                        memcpy(nbuf, name, cn);
                        nbuf[cn]         = '\0';
                        ctx->err->status = SUMMA_INI_ERR_INTERP_MISSING;
                        ctx->err->line   = line;
                        ctx->err->column = 1u;
                        snprintf(
                            ctx->err->message, sizeof(ctx->err->message), "required variable '%.48s' is unset", nbuf);
                    }
                    return SUMMA_INI_ERR_INTERP_MISSING;
                }
                if (!summa_ini__buf_push_n(out, val, vlen)) {
                    return SUMMA_INI_ERR_ALLOC;
                }
            }
            continue;
        }
        if (summa_ini__is_ident_start(src[i + 1u])) {
            size_t start = i + 1u;
            size_t p     = start + 1u;
            while (p < len && summa_ini__is_ident_char(src[p])) {
                p += 1u;
            }
            const char*    val    = "";
            size_t         vlen   = 0u;
            SummaIniStatus err_st = SUMMA_INI_OK;
            bool           found =
                summa_ini__lookup_var(ctx, cur_sec_idx, src + start, p - start, line, depth, &val, &vlen, &err_st);
            if (err_st != SUMMA_INI_OK) {
                return err_st;
            }
            if (found && !summa_ini__buf_push_n(out, val, vlen)) {
                return SUMMA_INI_ERR_ALLOC;
            }
            i = p;
            continue;
        }
        if (!summa_ini__buf_push_c(out, '$')) {
            return SUMMA_INI_ERR_ALLOC;
        }
        i += 1u;
    }
    return SUMMA_INI_OK;
}

static SummaIniStatus summa_ini__expand_entry(SummaIniInterpCtx* ctx, size_t sec_idx, size_t ent_idx, unsigned depth) {
    SummaIniEntry* e = &ctx->doc->sections[sec_idx].entries[ent_idx];
    if (e->no_interp) {
        return SUMMA_INI_OK;
    }
    size_t gid = ctx->sec_offsets[sec_idx] + ent_idx;
    if (ctx->state[gid] == 2u) {
        return SUMMA_INI_OK;
    }
    if (ctx->state[gid] == 1u) {
        summa_ini__set_err(ctx->err, SUMMA_INI_ERR_INTERP_CYCLE, e->line, 1u, "circular variable reference detected");
        return SUMMA_INI_ERR_INTERP_CYCLE;
    }
    ctx->state[gid]    = 1u;
    SummaIniBuffer buf = {0};
    SummaIniStatus st  = summa_ini__expand_slice(ctx, sec_idx, e->value, e->value_len, e->line, depth, &buf);
    if (st != SUMMA_INI_OK) {
        summa_ini_buffer_free(&buf);
        ctx->state[gid] = 0u;
        return st;
    }
    if (buf.data) {
        free(e->value);
        e->value     = buf.data;
        e->value_len = buf.len;
    } else {
        e->value[0]  = '\0';
        e->value_len = 0u;
    }
    ctx->state[gid] = 2u;
    return SUMMA_INI_OK;
}

static SummaIniStatus
summa_ini__interpolate_doc(SummaIniDoc* doc, const SummaIniOptions* opts, SummaIniError* out_err) {
    if (doc->count == 0u) {
        return SUMMA_INI_OK;
    }
    size_t* offsets = (size_t*)calloc(doc->count, sizeof(size_t));
    if (!offsets) {
        return SUMMA_INI_ERR_ALLOC;
    }
    size_t total = 0u;
    for (size_t s = 0u; s < doc->count; ++s) {
        offsets[s] = total;
        total += doc->sections[s].count;
    }
    if (total == 0u) {
        free(offsets);
        return SUMMA_INI_OK;
    }
    uint8_t* state = (uint8_t*)calloc(total, sizeof(uint8_t));
    if (!state) {
        free(offsets);
        return SUMMA_INI_ERR_ALLOC;
    }
    SummaIniInterpCtx ctx = {
        .doc           = doc,
        .allow_mutate  = true,
        .state         = state,
        .sec_offsets   = offsets,
        .total_entries = total,
        .env_lookup    = opts->env_lookup,
        .env_userdata  = opts->env_userdata,
        .err           = out_err,
    };
    SummaIniStatus st = SUMMA_INI_OK;
    for (size_t s = 0u; s < doc->count && st == SUMMA_INI_OK; ++s) {
        for (size_t e = 0u; e < doc->sections[s].count && st == SUMMA_INI_OK; ++e) {
            st = summa_ini__expand_entry(&ctx, s, e, 0u);
        }
    }
    free(state);
    free(offsets);
    return st;
}

/* ── Parser ───────────────────────────────────────────────────────────────── */

static void summa_ini__skip_to_eol(const char* input, size_t len, size_t* pos) {
    while (*pos < len && input[*pos] != '\n' && input[*pos] != '\r') {
        *pos += 1u;
    }
}

static void summa_ini__consume_eol(const char* input, size_t len, size_t* pos, size_t* line, size_t* line_start) {
    if (*pos >= len) {
        return;
    }
    if (input[*pos] == '\r') {
        *pos += 1u;
        if (*pos < len && input[*pos] == '\n') {
            *pos += 1u;
        }
    } else if (input[*pos] == '\n') {
        *pos += 1u;
    }
    *line += 1u;
    *line_start = *pos;
}

static bool summa_ini__is_comment_char(char c, bool dotenv_mode) {
    return c == '#' || (!dotenv_mode && c == ';');
}

static bool
summa_ini__check_trailing(const char* input, size_t len, size_t* pos, bool dotenv_mode, bool allow_inline) {
    while (*pos < len && summa_ini__is_hspace(input[*pos])) {
        *pos += 1u;
    }
    if (*pos >= len || input[*pos] == '\n' || input[*pos] == '\r') {
        return true;
    }
    if (allow_inline && summa_ini__is_comment_char(input[*pos], dotenv_mode)) {
        summa_ini__skip_to_eol(input, len, pos);
        return true;
    }
    return false;
}

SummaIniStatus summa_ini_parse(
    const char* input, size_t len, const SummaIniOptions* opts_in, SummaIniDoc* out_doc, SummaIniError* out_err) {
    if (out_err) {
        *out_err = (SummaIniError){0};
    }
    if (!out_doc || (!input && len > 0u)) {
        summa_ini__set_err(out_err, SUMMA_INI_ERR_INVALID_ARG, 1u, 1u, "null argument");
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    SummaIniOptions opts = opts_in ? *opts_in : summa_ini_options_default();
    summa_ini_init(out_doc, opts.case_insensitive);

    size_t pos        = 0u;
    size_t line       = 1u;
    size_t line_start = 0u;
    if (len >= 3u && (unsigned char)input[0] == 0xefu && (unsigned char)input[1] == 0xbbu &&
        (unsigned char)input[2] == 0xbfu) {
        pos = 3u;
    }

    size_t cur_sec_idx = SIZE_MAX;
    if (summa_ini__get_or_add_section(out_doc, "", 0u, &cur_sec_idx) != SUMMA_INI_OK) {
        summa_ini_free(out_doc);
        summa_ini__set_err(out_err, SUMMA_INI_ERR_ALLOC, line, 1u, "out of memory");
        return SUMMA_INI_ERR_ALLOC;
    }

    while (pos < len) {
        while (pos < len && summa_ini__is_hspace(input[pos])) {
            pos += 1u;
        }
        if (pos >= len) {
            break;
        }
        if (input[pos] == '\n' || input[pos] == '\r') {
            summa_ini__consume_eol(input, len, &pos, &line, &line_start);
            continue;
        }
        if (summa_ini__is_comment_char(input[pos], opts.dotenv_mode)) {
            summa_ini__skip_to_eol(input, len, &pos);
            summa_ini__consume_eol(input, len, &pos, &line, &line_start);
            continue;
        }

        size_t entry_line = line;
        size_t col        = pos - line_start + 1u;

        /* Section header */
        if (input[pos] == '[') {
            if (opts.dotenv_mode) {
                summa_ini_free(out_doc);
                summa_ini__set_err(out_err, SUMMA_INI_ERR_SYNTAX, line, col, "sections are not allowed in .env mode");
                return SUMMA_INI_ERR_SYNTAX;
            }
            pos += 1u;
            size_t sec_start = pos;
            bool   in_q      = false;
            bool   closed    = false;
            while (pos < len && input[pos] != '\n' && input[pos] != '\r') {
                char c = input[pos];
                if (in_q) {
                    if (c == '\\' && pos + 1u < len && input[pos + 1u] != '\n' && input[pos + 1u] != '\r') {
                        pos += 2u;
                        continue;
                    }
                    if (c == '"') {
                        in_q = false;
                    }
                } else {
                    if (c == '"') {
                        in_q = true;
                    } else if (c == ']') {
                        closed = true;
                        break;
                    }
                }
                pos += 1u;
            }
            if (!closed || in_q) {
                summa_ini_free(out_doc);
                summa_ini__set_err(
                    out_err, SUMMA_INI_ERR_UNTERMINATED_SECTION, line, col, "unterminated section header");
                return SUMMA_INI_ERR_UNTERMINATED_SECTION;
            }
            size_t sec_end = pos;
            pos += 1u;
            while (sec_start < sec_end && summa_ini__is_hspace(input[sec_start])) {
                sec_start += 1u;
            }
            while (sec_end > sec_start && summa_ini__is_hspace(input[sec_end - 1u])) {
                sec_end -= 1u;
            }
            if (sec_start == sec_end) {
                summa_ini_free(out_doc);
                summa_ini__set_err(out_err, SUMMA_INI_ERR_SYNTAX, line, col, "empty section header");
                return SUMMA_INI_ERR_SYNTAX;
            }
            if (!summa_ini__check_trailing(input, len, &pos, opts.dotenv_mode, opts.allow_inline_comments)) {
                summa_ini_free(out_doc);
                summa_ini__set_err(
                    out_err, SUMMA_INI_ERR_SYNTAX, line, pos - line_start + 1u, "unexpected text after ']'");
                return SUMMA_INI_ERR_SYNTAX;
            }
            if (summa_ini__get_or_add_section(out_doc, input + sec_start, sec_end - sec_start, &cur_sec_idx) !=
                SUMMA_INI_OK) {
                summa_ini_free(out_doc);
                summa_ini__set_err(out_err, SUMMA_INI_ERR_ALLOC, line, col, "out of memory");
                return SUMMA_INI_ERR_ALLOC;
            }
            summa_ini__consume_eol(input, len, &pos, &line, &line_start);
            continue;
        }

        /* Optional dotenv `export ` prefix */
        if (opts.dotenv_mode && len - pos >= 7u && memcmp(input + pos, "export", 6u) == 0 &&
            summa_ini__is_hspace(input[pos + 6u])) {
            pos += 6u;
            while (pos < len && summa_ini__is_hspace(input[pos])) {
                pos += 1u;
            }
        }

        size_t key_start = pos;
        size_t sep_pos   = SIZE_MAX;
        while (pos < len && input[pos] != '\n' && input[pos] != '\r') {
            char c = input[pos];
            if (c == '=' || (opts.allow_colon_sep && c == ':')) {
                sep_pos = pos;
                break;
            }
            pos += 1u;
        }
        size_t key_end = (sep_pos != SIZE_MAX) ? sep_pos : pos;
        while (key_end > key_start && summa_ini__is_hspace(input[key_end - 1u])) {
            key_end -= 1u;
        }
        if (key_start == key_end) {
            summa_ini_free(out_doc);
            summa_ini__set_err(out_err, SUMMA_INI_ERR_SYNTAX, line, col, "empty key");
            return SUMMA_INI_ERR_SYNTAX;
        }

        SummaIniBuffer val_buf   = {0};
        bool           no_interp = false;
        if (sep_pos == SIZE_MAX) {
            if (!opts.allow_bare_keys) {
                summa_ini_free(out_doc);
                summa_ini__set_err(out_err, SUMMA_INI_ERR_SYNTAX, line, col, "missing '=' separator");
                return SUMMA_INI_ERR_SYNTAX;
            }
            if (!summa_ini__buf_push_n(&val_buf, "", 0u)) {
                summa_ini_free(out_doc);
                return SUMMA_INI_ERR_ALLOC;
            }
        } else {
            pos = sep_pos + 1u;
            while (pos < len && summa_ini__is_hspace(input[pos])) {
                pos += 1u;
            }
            if (pos < len && (input[pos] == '\'' || (opts.dotenv_mode && input[pos] == '`'))) {
                char   quote  = input[pos++];
                size_t q_line = line;
                size_t q_col  = pos - line_start;
                bool   closed = false;
                no_interp     = true;
                while (pos < len) {
                    char c = input[pos];
                    if (c == quote) {
                        pos += 1u;
                        closed = true;
                        break;
                    }
                    if (c == '\n' || c == '\r') {
                        if (!opts.allow_multiline) {
                            break;
                        }
                        if (c == '\r') {
                            pos += 1u;
                            if (pos < len && input[pos] == '\n') {
                                pos += 1u;
                            }
                            line += 1u;
                            line_start = pos;
                            if (!summa_ini__buf_push_c(&val_buf, '\n')) {
                                summa_ini_buffer_free(&val_buf);
                                summa_ini_free(out_doc);
                                return SUMMA_INI_ERR_ALLOC;
                            }
                            continue;
                        }
                        line += 1u;
                        pos += 1u;
                        line_start = pos;
                        if (!summa_ini__buf_push_c(&val_buf, '\n')) {
                            summa_ini_buffer_free(&val_buf);
                            summa_ini_free(out_doc);
                            return SUMMA_INI_ERR_ALLOC;
                        }
                        continue;
                    }
                    if (!summa_ini__buf_push_c(&val_buf, c)) {
                        summa_ini_buffer_free(&val_buf);
                        summa_ini_free(out_doc);
                        return SUMMA_INI_ERR_ALLOC;
                    }
                    pos += 1u;
                }
                if (!closed) {
                    summa_ini_buffer_free(&val_buf);
                    summa_ini_free(out_doc);
                    summa_ini__set_err(
                        out_err, SUMMA_INI_ERR_UNTERMINATED_STRING, q_line, q_col, "unterminated literal string");
                    return SUMMA_INI_ERR_UNTERMINATED_STRING;
                }
                if (!summa_ini__check_trailing(input, len, &pos, opts.dotenv_mode, opts.allow_inline_comments)) {
                    summa_ini_buffer_free(&val_buf);
                    summa_ini_free(out_doc);
                    summa_ini__set_err(out_err,
                                       SUMMA_INI_ERR_SYNTAX,
                                       line,
                                       pos - line_start + 1u,
                                       "unexpected text after closing quote");
                    return SUMMA_INI_ERR_SYNTAX;
                }
            } else if (pos < len && input[pos] == '"') {
                pos += 1u;
                size_t q_line = line;
                size_t q_col  = pos - line_start;
                bool   closed = false;
                while (pos < len) {
                    char c = input[pos];
                    if (c == '"') {
                        pos += 1u;
                        closed = true;
                        break;
                    }
                    if (c == '\n' || c == '\r') {
                        if (!opts.allow_multiline) {
                            break;
                        }
                        summa_ini__consume_eol(input, len, &pos, &line, &line_start);
                        if (!summa_ini__buf_push_c(&val_buf, '\n')) {
                            summa_ini_buffer_free(&val_buf);
                            summa_ini_free(out_doc);
                            return SUMMA_INI_ERR_ALLOC;
                        }
                        continue;
                    }
                    if (c == '\\') {
                        if (pos + 1u >= len) {
                            break;
                        }
                        char esc = input[pos + 1u];
                        pos += 2u;
                        bool ok = true;
                        if (esc == '\\') {
                            ok = summa_ini__buf_push_c(&val_buf, '\\');
                        } else if (esc == '"') {
                            ok = summa_ini__buf_push_c(&val_buf, '"');
                        } else if (esc == 'n') {
                            ok = summa_ini__buf_push_c(&val_buf, '\n');
                        } else if (esc == 'r') {
                            ok = summa_ini__buf_push_c(&val_buf, '\r');
                        } else if (esc == 't') {
                            ok = summa_ini__buf_push_c(&val_buf, '\t');
                        } else if (esc == '0') {
                            ok = summa_ini__buf_push_c(&val_buf, '\0');
                        } else if (esc == '$') {
                            ok = opts.interpolate ? summa_ini__buf_push_n(&val_buf, "$$", 2u)
                                                  : summa_ini__buf_push_c(&val_buf, '$');
                        } else if (esc == 'x') {
                            if (pos + 2u > len) {
                                summa_ini_buffer_free(&val_buf);
                                summa_ini_free(out_doc);
                                summa_ini__set_err(out_err,
                                                   SUMMA_INI_ERR_SYNTAX,
                                                   line,
                                                   pos - line_start + 1u,
                                                   "truncated \\xHH escape");
                                return SUMMA_INI_ERR_SYNTAX;
                            }
                            int h1 = summa_ini__hex_val(input[pos]);
                            int h2 = summa_ini__hex_val(input[pos + 1u]);
                            if (h1 < 0 || h2 < 0) {
                                summa_ini_buffer_free(&val_buf);
                                summa_ini_free(out_doc);
                                summa_ini__set_err(out_err,
                                                   SUMMA_INI_ERR_SYNTAX,
                                                   line,
                                                   pos - line_start + 1u,
                                                   "invalid \\xHH escape");
                                return SUMMA_INI_ERR_SYNTAX;
                            }
                            ok = summa_ini__buf_push_c(&val_buf, (char)((h1 << 4) | h2));
                            pos += 2u;
                        } else if (esc == 'u') {
                            if (pos + 4u > len) {
                                summa_ini_buffer_free(&val_buf);
                                summa_ini_free(out_doc);
                                summa_ini__set_err(out_err,
                                                   SUMMA_INI_ERR_SYNTAX,
                                                   line,
                                                   pos - line_start + 1u,
                                                   "truncated \\uXXXX escape");
                                return SUMMA_INI_ERR_SYNTAX;
                            }
                            uint32_t cp = 0u;
                            for (size_t k = 0u; k < 4u; ++k) {
                                int hv = summa_ini__hex_val(input[pos + k]);
                                if (hv < 0) {
                                    summa_ini_buffer_free(&val_buf);
                                    summa_ini_free(out_doc);
                                    summa_ini__set_err(out_err,
                                                       SUMMA_INI_ERR_SYNTAX,
                                                       line,
                                                       pos - line_start + 1u,
                                                       "invalid \\uXXXX escape");
                                    return SUMMA_INI_ERR_SYNTAX;
                                }
                                cp = (cp << 4u) | (uint32_t)hv;
                            }
                            pos += 4u;
                            ok = summa_ini__buf_push_utf8(&val_buf, cp);
                        } else {
                            summa_ini_buffer_free(&val_buf);
                            summa_ini_free(out_doc);
                            summa_ini__set_err(
                                out_err, SUMMA_INI_ERR_SYNTAX, line, pos - line_start, "unknown escape sequence");
                            return SUMMA_INI_ERR_SYNTAX;
                        }
                        if (!ok) {
                            summa_ini_buffer_free(&val_buf);
                            summa_ini_free(out_doc);
                            return SUMMA_INI_ERR_ALLOC;
                        }
                        continue;
                    }
                    if (!summa_ini__buf_push_c(&val_buf, c)) {
                        summa_ini_buffer_free(&val_buf);
                        summa_ini_free(out_doc);
                        return SUMMA_INI_ERR_ALLOC;
                    }
                    pos += 1u;
                }
                if (!closed) {
                    summa_ini_buffer_free(&val_buf);
                    summa_ini_free(out_doc);
                    summa_ini__set_err(out_err,
                                       SUMMA_INI_ERR_UNTERMINATED_STRING,
                                       q_line,
                                       q_col,
                                       "unterminated double-quoted string");
                    return SUMMA_INI_ERR_UNTERMINATED_STRING;
                }
                if (!summa_ini__check_trailing(input, len, &pos, opts.dotenv_mode, opts.allow_inline_comments)) {
                    summa_ini_buffer_free(&val_buf);
                    summa_ini_free(out_doc);
                    summa_ini__set_err(out_err,
                                       SUMMA_INI_ERR_SYNTAX,
                                       line,
                                       pos - line_start + 1u,
                                       "unexpected text after closing quote");
                    return SUMMA_INI_ERR_SYNTAX;
                }
            } else {
                for (;;) {
                    size_t seg_start = pos;
                    while (pos < len && input[pos] != '\n' && input[pos] != '\r') {
                        if (opts.allow_inline_comments && summa_ini__is_comment_char(input[pos], opts.dotenv_mode) &&
                            pos > seg_start && summa_ini__is_hspace(input[pos - 1u])) {
                            break;
                        }
                        pos += 1u;
                    }
                    size_t seg_end     = pos;
                    bool   hit_comment = (pos < len && input[pos] != '\n' && input[pos] != '\r');
                    bool   continued   = false;
                    if (!hit_comment && opts.allow_multiline && seg_end > seg_start && input[seg_end - 1u] == '\\') {
                        size_t bs = 0u;
                        for (size_t k = seg_end; k > seg_start && input[k - 1u] == '\\'; --k) {
                            bs += 1u;
                        }
                        if ((bs & 1u) == 1u && pos < len) {
                            seg_end -= 1u;
                            continued = true;
                        }
                    }
                    if (!continued) {
                        while (seg_end > seg_start && summa_ini__is_hspace(input[seg_end - 1u])) {
                            seg_end -= 1u;
                        }
                    }
                    if (!summa_ini__buf_push_n(&val_buf, input + seg_start, seg_end - seg_start)) {
                        summa_ini_buffer_free(&val_buf);
                        summa_ini_free(out_doc);
                        return SUMMA_INI_ERR_ALLOC;
                    }
                    if (hit_comment) {
                        summa_ini__skip_to_eol(input, len, &pos);
                        break;
                    }
                    if (!continued) {
                        break;
                    }
                    summa_ini__consume_eol(input, len, &pos, &line, &line_start);
                    while (pos < len && summa_ini__is_hspace(input[pos])) {
                        pos += 1u;
                    }
                }
            }
        }

        SummaIniStatus add_st = summa_ini__add_entry(out_doc,
                                                     cur_sec_idx,
                                                     input + key_start,
                                                     key_end - key_start,
                                                     val_buf.data ? val_buf.data : "",
                                                     val_buf.len,
                                                     entry_line,
                                                     no_interp,
                                                     opts.duplicate_policy);
        summa_ini_buffer_free(&val_buf);
        if (add_st != SUMMA_INI_OK) {
            summa_ini_free(out_doc);
            summa_ini__set_err(out_err, add_st, entry_line, col, summa_ini_status_str(add_st));
            return add_st;
        }
        summa_ini__consume_eol(input, len, &pos, &line, &line_start);
    }

    if (opts.interpolate) {
        SummaIniStatus st = summa_ini__interpolate_doc(out_doc, &opts, out_err);
        if (st != SUMMA_INI_OK) {
            summa_ini_free(out_doc);
            return st;
        }
    }
    return SUMMA_INI_OK;
}

SummaIniStatus
summa_ini_parse_cstr(const char* input, const SummaIniOptions* opts, SummaIniDoc* out_doc, SummaIniError* out_err) {
    if (!input) {
        summa_ini__set_err(out_err, SUMMA_INI_ERR_INVALID_ARG, 1u, 1u, "null input");
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    return summa_ini_parse(input, strlen(input), opts, out_doc, out_err);
}

SummaIniStatus summa_ini_parse_dotenv(const char*         input,
                                      size_t              len,
                                      SummaIniEnvLookupFn env_lookup,
                                      void*               env_userdata,
                                      SummaIniDoc*        out_doc,
                                      SummaIniError*      out_err) {
    SummaIniOptions opts = summa_ini_options_dotenv();
    opts.env_lookup      = env_lookup;
    opts.env_userdata    = env_userdata;
    return summa_ini_parse(input, len, &opts, out_doc, out_err);
}

/* ── Queries ──────────────────────────────────────────────────────────────── */

const SummaIniSection* summa_ini_find_section(const SummaIniDoc* doc, const char* section) {
    if (!doc) {
        return nullptr;
    }
    const char* s   = section ? section : "";
    size_t      idx = summa_ini__find_section_idx(doc, s, strlen(s));
    return (idx == SIZE_MAX) ? nullptr : &doc->sections[idx];
}

bool summa_ini_has_section(const SummaIniDoc* doc, const char* section) {
    return summa_ini_find_section(doc, section) != nullptr;
}

bool summa_ini_get_n(
    const SummaIniDoc* doc, const char* section, const char* key, const char** out_val, size_t* out_len) {
    if (!doc || !key) {
        return false;
    }
    const SummaIniSection* sec = summa_ini_find_section(doc, section);
    if (!sec) {
        return false;
    }
    size_t idx = summa_ini__find_entry_last(sec, key, strlen(key), doc->case_insensitive);
    if (idx == SIZE_MAX) {
        return false;
    }
    if (out_val) {
        *out_val = sec->entries[idx].value;
    }
    if (out_len) {
        *out_len = sec->entries[idx].value_len;
    }
    return true;
}

bool summa_ini_has_key(const SummaIniDoc* doc, const char* section, const char* key) {
    return summa_ini_get_n(doc, section, key, nullptr, nullptr);
}

const char* summa_ini_get(const SummaIniDoc* doc, const char* section, const char* key, const char* fallback) {
    const char* val = nullptr;
    if (summa_ini_get_n(doc, section, key, &val, nullptr)) {
        return val;
    }
    return fallback;
}

size_t summa_ini_get_all(
    const SummaIniDoc* doc, const char* section, const char* key, const char** out_vals, size_t max_vals) {
    if (!doc || !key) {
        return 0u;
    }
    const SummaIniSection* sec = summa_ini_find_section(doc, section);
    if (!sec) {
        return 0u;
    }
    size_t key_len = strlen(key);
    size_t count   = 0u;
    for (size_t i = 0u; i < sec->count; ++i) {
        if (summa_ini__eq_n(sec->entries[i].key, sec->entries[i].key_len, key, key_len, doc->case_insensitive)) {
            if (out_vals && count < max_vals) {
                out_vals[count] = sec->entries[i].value;
            }
            count += 1u;
        }
    }
    return count;
}

SummaIniStatus summa_ini_get_i64(const SummaIniDoc* doc, const char* section, const char* key, int64_t* out) {
    if (!doc || !key || !out) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    const char* val = nullptr;
    size_t      len = 0u;
    if (!summa_ini_get_n(doc, section, key, &val, &len)) {
        return SUMMA_INI_ERR_NOT_FOUND;
    }
    if (len == 0u || strlen(val) != len) {
        return SUMMA_INI_ERR_TYPE;
    }
    errno          = 0;
    char*     endp = nullptr;
    long long v    = strtoll(val, &endp, 0);
    if (errno == ERANGE || endp == val) {
        return SUMMA_INI_ERR_TYPE;
    }
    while (*endp && summa_ini__is_hspace(*endp)) {
        endp += 1;
    }
    if (*endp != '\0') {
        return SUMMA_INI_ERR_TYPE;
    }
    *out = (int64_t)v;
    return SUMMA_INI_OK;
}

SummaIniStatus summa_ini_get_u64(const SummaIniDoc* doc, const char* section, const char* key, uint64_t* out) {
    if (!doc || !key || !out) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    const char* val = nullptr;
    size_t      len = 0u;
    if (!summa_ini_get_n(doc, section, key, &val, &len)) {
        return SUMMA_INI_ERR_NOT_FOUND;
    }
    if (len == 0u || strlen(val) != len) {
        return SUMMA_INI_ERR_TYPE;
    }
    const char* p = val;
    while (*p && summa_ini__is_hspace(*p)) {
        p += 1;
    }
    if (*p == '\0' || *p == '-') {
        return SUMMA_INI_ERR_TYPE;
    }
    errno                   = 0;
    char*              endp = nullptr;
    unsigned long long v    = strtoull(p, &endp, 0);
    if (errno == ERANGE || endp == p) {
        return SUMMA_INI_ERR_TYPE;
    }
    while (*endp && summa_ini__is_hspace(*endp)) {
        endp += 1;
    }
    if (*endp != '\0') {
        return SUMMA_INI_ERR_TYPE;
    }
    *out = (uint64_t)v;
    return SUMMA_INI_OK;
}

SummaIniStatus summa_ini_get_double(const SummaIniDoc* doc, const char* section, const char* key, double* out) {
    if (!doc || !key || !out) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    const char* val = nullptr;
    size_t      len = 0u;
    if (!summa_ini_get_n(doc, section, key, &val, &len)) {
        return SUMMA_INI_ERR_NOT_FOUND;
    }
    if (len == 0u || strlen(val) != len) {
        return SUMMA_INI_ERR_TYPE;
    }
    errno       = 0;
    char*  endp = nullptr;
    double v    = strtod(val, &endp);
    if (errno == ERANGE || endp == val || !(v == v) || (v - v) != 0.0) {
        return SUMMA_INI_ERR_TYPE;
    }
    while (*endp && summa_ini__is_hspace(*endp)) {
        endp += 1;
    }
    if (*endp != '\0') {
        return SUMMA_INI_ERR_TYPE;
    }
    *out = v;
    return SUMMA_INI_OK;
}

SummaIniStatus summa_ini_get_bool(const SummaIniDoc* doc, const char* section, const char* key, bool* out) {
    if (!doc || !key || !out) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    const char* val = nullptr;
    size_t      len = 0u;
    if (!summa_ini_get_n(doc, section, key, &val, &len)) {
        return SUMMA_INI_ERR_NOT_FOUND;
    }
    if (summa_ini__eq_n(val, len, "true", 4u, true) || summa_ini__eq_n(val, len, "1", 1u, true) ||
        summa_ini__eq_n(val, len, "yes", 3u, true) || summa_ini__eq_n(val, len, "on", 2u, true)) {
        *out = true;
        return SUMMA_INI_OK;
    }
    if (summa_ini__eq_n(val, len, "false", 5u, true) || summa_ini__eq_n(val, len, "0", 1u, true) ||
        summa_ini__eq_n(val, len, "no", 2u, true) || summa_ini__eq_n(val, len, "off", 3u, true)) {
        *out = false;
        return SUMMA_INI_OK;
    }
    return SUMMA_INI_ERR_TYPE;
}

/* ── Mutation, Merge, Write, Expand ───────────────────────────────────────── */

SummaIniStatus
summa_ini_set_n(SummaIniDoc* doc, const char* section, const char* key, const char* value, size_t value_len) {
    if (!doc || !key || (!value && value_len > 0u)) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    const char*    s       = section ? section : "";
    size_t         sec_idx = 0u;
    SummaIniStatus st      = summa_ini__get_or_add_section(doc, s, strlen(s), &sec_idx);
    if (st != SUMMA_INI_OK) {
        return st;
    }
    return summa_ini__add_entry(
        doc, sec_idx, key, strlen(key), value ? value : "", value_len, 0u, false, SUMMA_INI_DUP_OVERWRITE);
}

SummaIniStatus summa_ini_set(SummaIniDoc* doc, const char* section, const char* key, const char* value) {
    if (!value) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    return summa_ini_set_n(doc, section, key, value, strlen(value));
}

SummaIniStatus
summa_ini_append(SummaIniDoc* doc, const char* section, const char* key, const char* value, size_t value_len) {
    if (!doc || !key || (!value && value_len > 0u)) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    const char*    s       = section ? section : "";
    size_t         sec_idx = 0u;
    SummaIniStatus st      = summa_ini__get_or_add_section(doc, s, strlen(s), &sec_idx);
    if (st != SUMMA_INI_OK) {
        return st;
    }
    return summa_ini__add_entry(
        doc, sec_idx, key, strlen(key), value ? value : "", value_len, 0u, false, SUMMA_INI_DUP_APPEND);
}

bool summa_ini_remove_key(SummaIniDoc* doc, const char* section, const char* key) {
    if (!doc || !key) {
        return false;
    }
    const char* s       = section ? section : "";
    size_t      sec_idx = summa_ini__find_section_idx(doc, s, strlen(s));
    if (sec_idx == SIZE_MAX) {
        return false;
    }
    SummaIniSection* sec     = &doc->sections[sec_idx];
    size_t           key_len = strlen(key);
    bool             removed = false;
    size_t           out_i   = 0u;
    for (size_t i = 0u; i < sec->count; ++i) {
        if (summa_ini__eq_n(sec->entries[i].key, sec->entries[i].key_len, key, key_len, doc->case_insensitive)) {
            free(sec->entries[i].key);
            free(sec->entries[i].value);
            removed = true;
        } else {
            sec->entries[out_i++] = sec->entries[i];
        }
    }
    sec->count = out_i;
    return removed;
}

bool summa_ini_remove_section(SummaIniDoc* doc, const char* section) {
    if (!doc) {
        return false;
    }
    const char* s   = section ? section : "";
    size_t      idx = summa_ini__find_section_idx(doc, s, strlen(s));
    if (idx == SIZE_MAX) {
        return false;
    }
    SummaIniSection* sec = &doc->sections[idx];
    for (size_t j = 0u; j < sec->count; ++j) {
        free(sec->entries[j].key);
        free(sec->entries[j].value);
    }
    free(sec->entries);
    free(sec->name);
    for (size_t i = idx + 1u; i < doc->count; ++i) {
        doc->sections[i - 1u] = doc->sections[i];
    }
    doc->count -= 1u;
    return true;
}

SummaIniStatus summa_ini_merge(SummaIniDoc* dst, const SummaIniDoc* src, bool overwrite) {
    if (!dst || !src) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    SummaIniDuplicatePolicy pol = overwrite ? SUMMA_INI_DUP_OVERWRITE : SUMMA_INI_DUP_KEEP_FIRST;
    for (size_t s = 0u; s < src->count; ++s) {
        const SummaIniSection* sec     = &src->sections[s];
        size_t                 dst_sec = 0u;
        SummaIniStatus         st      = summa_ini__get_or_add_section(dst, sec->name, sec->name_len, &dst_sec);
        if (st != SUMMA_INI_OK) {
            return st;
        }
        for (size_t e = 0u; e < sec->count; ++e) {
            const SummaIniEntry* ent = &sec->entries[e];
            st                       = summa_ini__add_entry(
                dst, dst_sec, ent->key, ent->key_len, ent->value, ent->value_len, ent->line, ent->no_interp, pol);
            if (st != SUMMA_INI_OK) {
                return st;
            }
        }
    }
    return SUMMA_INI_OK;
}

static bool summa_ini__needs_quote(const char* val, size_t len, bool dotenv_format) {
    if (len == 0u) {
        return dotenv_format;
    }
    if (summa_ini__is_hspace(val[0]) || summa_ini__is_hspace(val[len - 1u])) {
        return true;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)val[i];
        if (c < 0x20u || c == 0x7fu || c == '#' || c == ';' || c == '"' || c == '\'' || c == '\\' || c == '$' ||
            (dotenv_format && c == '`')) {
            return true;
        }
    }
    return false;
}

static bool summa_ini__write_value(SummaIniBuffer* out, const char* val, size_t len, bool dotenv_format) {
    if (!summa_ini__needs_quote(val, len, dotenv_format)) {
        return summa_ini__buf_push_n(out, val, len);
    }
    if (!summa_ini__buf_push_c(out, '"')) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)val[i];
        bool          ok;
        if (c == '\\') {
            ok = summa_ini__buf_push_n(out, "\\\\", 2u);
        } else if (c == '"') {
            ok = summa_ini__buf_push_n(out, "\\\"", 2u);
        } else if (c == '\n') {
            ok = summa_ini__buf_push_n(out, "\\n", 2u);
        } else if (c == '\r') {
            ok = summa_ini__buf_push_n(out, "\\r", 2u);
        } else if (c == '\t') {
            ok = summa_ini__buf_push_n(out, "\\t", 2u);
        } else if (c == '\0') {
            ok = summa_ini__buf_push_n(out, "\\0", 2u);
        } else if (c == '$') {
            ok = summa_ini__buf_push_n(out, "\\$", 2u);
        } else if (c < 0x20u || c == 0x7fu) {
            char hex[5];
            snprintf(hex, sizeof(hex), "\\x%02x", c);
            ok = summa_ini__buf_push_n(out, hex, 4u);
        } else {
            ok = summa_ini__buf_push_c(out, (char)c);
        }
        if (!ok) {
            return false;
        }
    }
    return summa_ini__buf_push_c(out, '"');
}

SummaIniStatus summa_ini_write(const SummaIniDoc* doc, bool dotenv_format, SummaIniBuffer* out) {
    if (!doc || !out) {
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    *out = (SummaIniBuffer){0};
    if (!summa_ini__buf_reserve(out, 0u)) {
        return SUMMA_INI_ERR_ALLOC;
    }
    bool emitted_any = false;
    if (dotenv_format) {
        for (size_t s = 0u; s < doc->count; ++s) {
            const SummaIniSection* sec = &doc->sections[s];
            for (size_t e = 0u; e < sec->count; ++e) {
                const SummaIniEntry* ent = &sec->entries[e];
                if (!summa_ini__buf_push_n(out, ent->key, ent->key_len) || !summa_ini__buf_push_c(out, '=') ||
                    !summa_ini__write_value(out, ent->value, ent->value_len, true) ||
                    !summa_ini__buf_push_c(out, '\n')) {
                    summa_ini_buffer_free(out);
                    return SUMMA_INI_ERR_ALLOC;
                }
            }
        }
        return SUMMA_INI_OK;
    }

    /* Emit root section entries first. */
    const SummaIniSection* root = summa_ini_find_section(doc, "");
    if (root && root->count > 0u) {
        for (size_t e = 0u; e < root->count; ++e) {
            const SummaIniEntry* ent = &root->entries[e];
            if (!summa_ini__buf_push_n(out, ent->key, ent->key_len) || !summa_ini__buf_push_n(out, " = ", 3u) ||
                !summa_ini__write_value(out, ent->value, ent->value_len, false) || !summa_ini__buf_push_c(out, '\n')) {
                summa_ini_buffer_free(out);
                return SUMMA_INI_ERR_ALLOC;
            }
        }
        emitted_any = true;
    }

    for (size_t s = 0u; s < doc->count; ++s) {
        const SummaIniSection* sec = &doc->sections[s];
        if (sec->name_len == 0u) {
            continue;
        }
        if (emitted_any && !summa_ini__buf_push_c(out, '\n')) {
            summa_ini_buffer_free(out);
            return SUMMA_INI_ERR_ALLOC;
        }
        if (!summa_ini__buf_push_c(out, '[') || !summa_ini__buf_push_n(out, sec->name, sec->name_len) ||
            !summa_ini__buf_push_n(out, "]\n", 2u)) {
            summa_ini_buffer_free(out);
            return SUMMA_INI_ERR_ALLOC;
        }
        for (size_t e = 0u; e < sec->count; ++e) {
            const SummaIniEntry* ent = &sec->entries[e];
            if (!summa_ini__buf_push_n(out, ent->key, ent->key_len) || !summa_ini__buf_push_n(out, " = ", 3u) ||
                !summa_ini__write_value(out, ent->value, ent->value_len, false) || !summa_ini__buf_push_c(out, '\n')) {
                summa_ini_buffer_free(out);
                return SUMMA_INI_ERR_ALLOC;
            }
        }
        emitted_any = true;
    }
    return SUMMA_INI_OK;
}

SummaIniStatus summa_ini_expand(const SummaIniDoc*  doc,
                                const char*         section,
                                const char*         input,
                                size_t              len,
                                SummaIniEnvLookupFn env_lookup,
                                void*               env_userdata,
                                SummaIniBuffer*     out,
                                SummaIniError*      out_err) {
    if (out_err) {
        *out_err = (SummaIniError){0};
    }
    if (!doc || !out || (!input && len > 0u)) {
        summa_ini__set_err(out_err, SUMMA_INI_ERR_INVALID_ARG, 1u, 1u, "null argument");
        return SUMMA_INI_ERR_INVALID_ARG;
    }
    *out = (SummaIniBuffer){0};
    if (!summa_ini__buf_reserve(out, len)) {
        return SUMMA_INI_ERR_ALLOC;
    }
    const char* s           = section ? section : "";
    size_t      cur_sec_idx = summa_ini__find_section_idx(doc, s, strlen(s));
    if (cur_sec_idx == SIZE_MAX) {
        cur_sec_idx = doc->count;
    }
    SummaIniDoc       tmp_doc = *doc;
    SummaIniInterpCtx ctx     = {
        .doc          = &tmp_doc,
        .allow_mutate = false,
        .env_lookup   = env_lookup,
        .env_userdata = env_userdata,
        .err          = out_err,
    };
    SummaIniStatus st = summa_ini__expand_slice(&ctx, cur_sec_idx, input ? input : "", len, 1u, 0u, out);
    if (st != SUMMA_INI_OK) {
        summa_ini_buffer_free(out);
    }
    return st;
}

#endif /* SUMMA_INI_IMPLEMENTATION_ONCE */
#endif /* SUMMA_INI_IMPLEMENTATION */
