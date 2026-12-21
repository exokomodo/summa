#include <bred/bred_editor.h>
#include <bred/bred_extension.h>
#include <bred/bred_highlight.h>
#include <bred/bred_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <summa/regex/regex.h>

typedef struct {
    SummaRegex* match;
    SummaRegex* end;    /* set when the rule starts a construct that can span lines */
    SummaRegex* escape; /* text inside it that cannot end it */
    bool        nested;
    unsigned*   faces; /* one face, or one for each capture group when `grouped` */
    size_t      face_count;
    bool        grouped;
} BredHighlightRule;

/* Shared by the registry and the snapshots of it. */
struct BredHighlighter {
    size_t             refs;
    uint64_t           id;
    uint32_t           owner; /* extension that defined it, or 0 */
    BredMajorMode      mode;
    BredHighlightRule* rules;
    size_t             rule_count;
    SummaRegexMatch*   next; /* scratch: the next match of each rule */
    KmHostValue        proc; /* replaces the rules when it is a procedure */
    bool               failed;
    BredEditor*        ed;
};

static void bred_highlighter_release(BredHighlighter* hl) {
    if (!hl || --hl->refs > 0u)
        return;
    for (size_t i = 0; i < hl->rule_count; ++i) {
        summa_regex_free(hl->rules[i].match);
        summa_regex_free(hl->rules[i].end);
        summa_regex_free(hl->rules[i].escape);
        free(hl->rules[i].faces);
    }
    free(hl->rules);
    free(hl->next);
    km_host_value_free(&hl->proc);
    free(hl);
}

/* ── Registry ───────────────────────────────────────────────────────────────── */

BredHighlighter* bred_buffer_highlighter(const BredBuffer* buf) {
    const BredModeRegistry* reg = buf->modes;
    if (!reg || reg->highlighter_count == 0u)
        return nullptr;
    for (BredMajorMode mode = buf->mode; mode < reg->count; mode = bred_mode_parent(reg, mode)) {
        for (size_t i = reg->highlighter_count; i > 0; --i) {
            if (reg->highlighters[i - 1u]->mode == mode)
                return reg->highlighters[i - 1u];
        }
    }
    return nullptr;
}

uint64_t bred_highlighter_id(const BredHighlighter* hl) {
    return hl ? hl->id : 0u;
}

void bred_highlighters_free(BredModeRegistry* reg) {
    for (size_t i = 0; i < reg->highlighter_count; ++i)
        bred_highlighter_release(reg->highlighters[i]);
    free(reg->highlighters);
    reg->highlighters      = nullptr;
    reg->highlighter_count = 0u;
    reg->highlighter_cap   = 0u;
}

bool bred_highlighters_copy(const BredModeRegistry* reg, BredModeRegistry* out) {
    const size_t count = reg->highlighter_count;
    if (count == 0u)
        return true;
    out->highlighters = malloc(count * sizeof(*out->highlighters));
    if (!out->highlighters)
        return false;
    for (size_t i = 0; i < count; ++i) {
        out->highlighters[i] = reg->highlighters[i];
        out->highlighters[i]->refs++;
    }
    out->highlighter_count = out->highlighter_cap = count;
    return true;
}

static void bred_highlighters_drop(BredModeRegistry* reg, uint32_t owner, bool any_mode, BredMajorMode mode) {
    size_t kept = 0;
    for (size_t i = 0; i < reg->highlighter_count; ++i) {
        BredHighlighter* hl = reg->highlighters[i];
        if (hl->owner == owner && (any_mode || hl->mode == mode))
            bred_highlighter_release(hl);
        else
            reg->highlighters[kept++] = hl;
    }
    reg->highlighter_count = kept;
}

void bred_highlighters_drop_owner(BredModeRegistry* reg, uint32_t owner) {
    bred_highlighters_drop(reg, owner, true, BRED_MODE_NONE);
}

/* ── Rules ──────────────────────────────────────────────────────────────────── */

/* The first match that is not empty and starts at `pos` or later; when there is none, `out->matched` is false. */
static void bred_next_match(const SummaRegex* re, const char* text, size_t len, size_t pos, SummaRegexMatch* out) {
    out->matched = false;
    while (re && pos < len && summa_regex_find_at(re, text, len, pos, nullptr, 0u, out) && out->end == out->start) {
        out->matched = false;
        pos          = bred_utf8_next(text, len, out->start);
    }
}

/* Colors the open construct from `from` on, looking for its end from `pos` on. Returns where it ends, or `len` with
 * the state still open. */
static size_t bred_region_line(const BredHighlightRule* rule,
                               const char*              text,
                               size_t                   len,
                               size_t                   from,
                               size_t                   pos,
                               BredLexState*            state,
                               BredSpanList*            out) {
    SummaRegexMatch end    = {0};
    SummaRegexMatch escape = {0};
    SummaRegexMatch nested = {0};
    bool            fresh  = true;
    while (state->highlighter_state != 0) {
        if (fresh || (escape.matched && escape.start < pos))
            bred_next_match(rule->escape, text, len, pos, &escape);
        if (fresh || (nested.matched && nested.start < pos))
            bred_next_match(rule->nested ? rule->match : nullptr, text, len, pos, &nested);
        if (fresh || (end.matched && end.start < pos))
            end.matched = summa_regex_find_at(rule->end, text, len, pos, nullptr, 0u, &end); /* may be empty */
        fresh = false;
        if (escape.matched && (!end.matched || escape.start <= end.start) &&
            (!nested.matched || escape.start <= nested.start)) {
            pos = escape.end;
        } else if (nested.matched && (!end.matched || nested.start < end.start)) {
            pos = nested.end;
            if (state->block_comment_depth < UINT16_MAX)
                state->block_comment_depth++;
        } else if (end.matched) {
            pos = end.end;
            if (state->block_comment_depth > 1u) {
                state->block_comment_depth--;
                if (end.end == end.start) /* an empty end closes one level per line */
                    break;
            } else {
                *state = (BredLexState){0};
            }
        } else {
            break;
        }
    }
    if (state->highlighter_state != 0)
        pos = len;
    bred_span_push(out, from, pos - from, rule->faces[0]);
    return pos;
}

static void
bred_rules_line(const BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out) {
    size_t pos = 0;
    if (state->highlighter_state > 0 && (size_t)state->highlighter_state <= hl->rule_count)
        pos = bred_region_line(&hl->rules[state->highlighter_state - 1], text, len, 0u, 0u, state, out);
    for (size_t i = 0; pos < len && i < hl->rule_count; ++i)
        bred_next_match(hl->rules[i].match, text, len, pos, &hl->next[i]);
    while (pos < len) {
        size_t best = hl->rule_count;
        for (size_t i = 0; i < hl->rule_count; ++i) {
            SummaRegexMatch* m = &hl->next[i];
            if (m->matched && m->start < pos)
                bred_next_match(hl->rules[i].match, text, len, pos, m);
            if (m->matched && (best == hl->rule_count || m->start < hl->next[best].start))
                best = i;
        }
        if (best == hl->rule_count)
            break;
        const BredHighlightRule* rule = &hl->rules[best];
        const SummaRegexMatch*   m    = &hl->next[best];
        bred_span_push(out, pos, m->start - pos, BRED_TOK_DEFAULT);
        pos = m->start;
        if (rule->end) {
            *state = (BredLexState){.highlighter_state = (int64_t)best + 1, .block_comment_depth = 1u};
            pos    = bred_region_line(rule, text, len, m->start, m->end, state, out);
            continue;
        }
        for (size_t g = 0; rule->grouped && g < rule->face_count; ++g) {
            const SummaRegexCapture* cap = &m->groups[g + 1u];
            if (!cap->matched || cap->start < pos || cap->end == cap->start)
                continue;
            bred_span_push(out, pos, cap->start - pos, BRED_TOK_DEFAULT);
            bred_span_push(out, cap->start, cap->end - cap->start, rule->faces[g]);
            pos = cap->end;
        }
        bred_span_push(out, pos, m->end - pos, rule->grouped ? BRED_TOK_DEFAULT : rule->faces[0]);
        pos = m->end;
    }
    bred_span_push(out, pos, len - pos, BRED_TOK_DEFAULT);
}

/* ── Procedures ─────────────────────────────────────────────────────────────── */

static size_t bred_byte_offset(const char* text, size_t len, int64_t chars) {
    size_t off = 0;
    while (chars-- > 0 && off < len)
        off = bred_utf8_next(text, len, off);
    return off;
}

/* Turns ([state] (start end face) ...) into spans. */
static bool bred_proc_result(const BredHighlighter* hl,
                             const KmHostValue*     result,
                             const char*            text,
                             size_t                 len,
                             int64_t*               state,
                             BredSpanList*          out,
                             char*                  err,
                             size_t                 err_cap) {
    static const char* const WHO = "highlighter";
    if (result->kind != KM_HOST_LIST) {
        snprintf(err, err_cap, "expected a list of (start end face)");
        return false;
    }
    const KmHostValue* items = result->as.list.items;
    const size_t       count = result->as.list.count;
    const size_t       first = count > 0u && items[0].kind == KM_HOST_INT ? 1u : 0u;
    size_t             pos   = 0;
    *state                   = first ? items[0].as.integer : 0;
    for (size_t i = first; i < count; ++i) {
        const KmHostValue* span = items[i].kind == KM_HOST_LIST ? items[i].as.list.items : nullptr;
        unsigned           face = BRED_FACE_NONE;
        if (!span || items[i].as.list.count != 3u || span[0].kind != KM_HOST_INT || span[1].kind != KM_HOST_INT) {
            snprintf(err, err_cap, "expected a list of (start end face)");
            return false;
        }
        if (!bred_face_arg(&hl->ed->faces, WHO, &span[2], &face, err, err_cap))
            return false;
        size_t       start = bred_byte_offset(text, len, span[0].as.integer);
        const size_t end   = bred_byte_offset(text, len, span[1].as.integer);
        start              = start > pos ? start : pos;
        if (end <= start)
            continue;
        bred_span_push(out, pos, start - pos, BRED_TOK_DEFAULT);
        bred_span_push(out, start, end - start, face);
        pos = end;
    }
    bred_span_push(out, pos, len - pos, BRED_TOK_DEFAULT);
    return true;
}

static void bred_proc_line(BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out) {
    KmHostValue         result    = km_host_nil();
    char                err[256]  = {0};
    KmHostValue         line      = km_host_string_dup(text);
    const KmHostBinding binds[]   = {{.name = "__bred_highlighter__", .value = hl->proc},
                                     {.name = "__bred_line__", .value = line},
                                     {.name = "__bred_state__", .value = km_host_int(state->highlighter_state)}};
    KmCartridge*        scheme    = hl->ed->scheme;
    const bool          was       = km_cartridge_lock_host(scheme, true);
    int64_t             new_state = 0;
    const bool ok = km_cartridge_eval_with_bindings_value(scheme,
                                                          binds,
                                                          3u,
                                                          "(__bred_highlighter__ __bred_line__ __bred_state__)",
                                                          &result,
                                                          nullptr,
                                                          0u,
                                                          err,
                                                          sizeof(err)) &&
                    bred_proc_result(hl, &result, text, len, &new_state, out, err, sizeof(err));
    km_cartridge_lock_host(scheme, was);
    km_host_value_free(&line);
    km_host_value_free(&result);
    *state = (BredLexState){.highlighter_state = new_state};
    if (ok)
        return;
    hl->failed = true;
    out->count = 0u;
    bred_span_push(out, 0u, len, BRED_TOK_DEFAULT);
    char msg[400];
    snprintf(msg,
             sizeof(msg),
             "Highlighter of %s turned off: %s",
             bred_mode_get(&hl->ed->modes, hl->mode)->name,
             err[0] ? err : "it failed");
    bred_editor_log(hl->ed, msg);
    snprintf(hl->ed->echo, sizeof(hl->ed->echo), "%.240s", msg);
}

void bred_highlighter_line(BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out) {
    out->count = 0u;
    if (hl->proc.kind != KM_HOST_PROC)
        bred_rules_line(hl, text, len, state, out);
    else if (!hl->failed)
        bred_proc_line(hl, text, len, state, out);
    else
        bred_span_push(out, 0u, len, BRED_TOK_DEFAULT);
}

/* ── Definition ─────────────────────────────────────────────────────────────── */

static const char* bred_rule_str(const KmHostValue* v) {
    return v->kind == KM_HOST_STRING ? v->as.string : nullptr;
}

static bool bred_rule_regex(const char* what, const KmHostValue* v, SummaRegex** out, char* err, size_t err_cap) {
    const char*     pattern = bred_rule_str(v);
    SummaRegexError problem = {0};
    if (!pattern) {
        snprintf(err, err_cap, "%s must be a string", what);
        return false;
    }
    *out = summa_regex_compile(pattern, SUMMA_REGEX_NONE, &problem);
    if (!*out)
        snprintf(err, err_cap, "%s: %.100s at %zu", what, problem.message, problem.offset);
    return *out != nullptr;
}

/* The reader turns #:name into (quote #:name), which a quoted table of rules keeps. */
static KmHostValue bred_rule_item(const KmHostValue* v) {
    const bool quoted = v->kind == KM_HOST_LIST && v->as.list.count == 2u && bred_rule_str(&v->as.list.items[0]) &&
                        strcmp(v->as.list.items[0].as.string, "quote") == 0;
    return quoted ? v->as.list.items[1] : *v;
}

/* (regex face-or-list-of-faces [#:end regex] [#:escape regex] [#:nested #t]) */
static bool
bred_rule_read(const BredFaces* faces, const KmHostValue* spec, BredHighlightRule* rule, char* err, size_t err_cap) {
    static const char* const WHO      = "rule";
    KmHostValue              items[8] = {0}; /* borrowed */
    const size_t             count    = spec->kind == KM_HOST_LIST ? spec->as.list.count : 0u;
    if (count < 2u || count > sizeof(items) / sizeof(items[0])) {
        snprintf(err, err_cap, "expected (regex face [#:end regex] [#:escape regex] [#:nested #t])");
        return false;
    }
    for (size_t i = 0; i < count; ++i)
        items[i] = bred_rule_item(&spec->as.list.items[i]);
    BredScmOption opts[] = {{.name = "#:end"}, {.name = "#:escape"}, {.name = "#:nested"}};
    if (!bred_scm_options(WHO, 2u, count, items, opts, 3u, err, err_cap) ||
        !bred_rule_regex("the regex", &items[0], &rule->match, err, err_cap) ||
        (opts[0].value && !bred_rule_regex("#:end", opts[0].value, &rule->end, err, err_cap)) ||
        (opts[1].value && !bred_rule_regex("#:escape", opts[1].value, &rule->escape, err, err_cap)))
        return false;
    rule->nested  = opts[2].value && !(opts[2].value->kind == KM_HOST_BOOL && !opts[2].value->as.boolean);
    rule->grouped = items[1].kind == KM_HOST_LIST;
    if (!rule->end && (rule->escape || rule->nested)) {
        snprintf(err, err_cap, "#:escape and #:nested need #:end");
        return false;
    }
    const KmHostValue* names = rule->grouped ? items[1].as.list.items : &items[1];
    rule->face_count         = rule->grouped ? items[1].as.list.count : 1u;
    /* Group 0 is the whole match. */
    if (rule->grouped && (rule->end || rule->face_count >= summa_regex_group_count(rule->match))) {
        snprintf(err, err_cap, "a list of faces needs a capture group for each, and no #:end");
        return false;
    }
    rule->faces = calloc(rule->face_count + 1u, sizeof(*rule->faces));
    if (!rule->faces) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    for (size_t i = 0; i < rule->face_count; ++i) {
        const bool skip = rule->grouped && names[i].kind == KM_HOST_BOOL && !names[i].as.boolean;
        if (skip)
            rule->faces[i] = BRED_TOK_DEFAULT;
        else if (!bred_face_arg(faces, WHO, &names[i], &rule->faces[i], err, err_cap))
            return false;
    }
    return true;
}

bool bred_scm_define_highlighter(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t err_cap, void* ud) {
    static const char* const WHO     = "bred/define-highlighter!";
    static uint64_t          last_id = 0u;
    BredEditor*              ed      = ud;
    BredModeRegistry*        reg     = &ed->modes;
    const char*              name    = argc == 2u ? bred_rule_str(&argv[0]) : nullptr;
    const bool               remove  = argc == 2u && argv[1].kind == KM_HOST_BOOL && !argv[1].as.boolean;
    BredMajorMode            mode    = BRED_MODE_NONE;
    if (!name || (!remove && argv[1].kind != KM_HOST_LIST && argv[1].kind != KM_HOST_PROC)) {
        snprintf(err, err_cap, "%s expects (mode rules), with a list of rules, a procedure, or #f to remove it", WHO);
        return false;
    }
    if (!bred_mode_find(reg, name, &mode) || reg->items[mode].minor) {
        snprintf(err, err_cap, "%s: no major mode named %.64s", WHO, name);
        return false;
    }
    const uint32_t owner = bred_ext_current(ed);
    *out                 = km_host_bool(true);
    if (remove) {
        bred_highlighters_drop(reg, owner, false, mode);
        return true;
    }
    if (reg->highlighter_count == reg->highlighter_cap) {
        const size_t      next  = reg->highlighter_cap ? reg->highlighter_cap * 2u : 8u;
        BredHighlighter** grown = realloc(reg->highlighters, next * sizeof(*grown));
        if (!grown) {
            snprintf(err, err_cap, "out of memory");
            return false;
        }
        reg->highlighters    = grown;
        reg->highlighter_cap = next;
    }
    const size_t     count = argv[1].kind == KM_HOST_LIST ? argv[1].as.list.count : 0u;
    BredHighlighter* hl    = calloc(1u, sizeof(*hl));
    if (hl) {
        *hl = (BredHighlighter){.refs  = 1u,
                                .id    = ++last_id,
                                .owner = owner,
                                .mode  = mode,
                                .rules = calloc(count + 1u, sizeof(*hl->rules)),
                                .next  = calloc(count + 1u, sizeof(*hl->next)),
                                .ed    = ed};
        if (argv[1].kind == KM_HOST_PROC)
            hl->proc = km_host_value_clone(&argv[1]);
    }
    if (!hl || !hl->rules || !hl->next) {
        bred_highlighter_release(hl);
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    while (hl->rule_count < count) {
        char       why[200] = {0};
        const bool ok       = bred_rule_read(
            &ed->faces, &argv[1].as.list.items[hl->rule_count], &hl->rules[hl->rule_count], why, sizeof(why));
        hl->rule_count++;
        if (!ok) {
            snprintf(err, err_cap, "%s: rule %zu: %s", WHO, hl->rule_count, why);
            bred_highlighter_release(hl);
            return false;
        }
    }
    bred_highlighters_drop(reg, owner, false, mode);
    reg->highlighters[reg->highlighter_count++] = hl;
    return true;
}
