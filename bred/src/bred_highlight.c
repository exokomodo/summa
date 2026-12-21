#include <bred/bred_editor.h>
#include <bred/bred_extension.h>
#include <bred/bred_highlight.h>
#include <bred/bred_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <summa/regex/regex.h>

typedef struct {
    const char* text; /* not terminated */
    size_t      len;
    unsigned    face;
} BredHighlightWord;

typedef struct {
    SummaRegex* match;
    SummaRegex* end;    /* set when the rule starts a construct that can span lines */
    SummaRegex* escape; /* text inside it that cannot end it */
    bool        nested;
    unsigned*   faces; /* one face, or one for each capture group when `grouped` */
    size_t      face_count;
    bool        grouped;
    bool        first_line; /* takes part on the first line of the buffer only */
    /* #:words: sorted, so a match that is one of them takes its face */
    BredHighlightWord* words;
    size_t             word_count;
    char*              word_text; /* owns the text of all words */
    /* #:inner: what highlights the body of the region; a mode by name, or rules of its own */
    char*                   inner_mode;
    struct BredHighlighter* inner;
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
    BredSpanList       scratch; /* the spans of an #:inner highlighter */
};

static void bred_highlighter_release(BredHighlighter* hl) {
    if (!hl || --hl->refs > 0u)
        return;
    for (size_t i = 0; i < hl->rule_count; ++i) {
        summa_regex_free(hl->rules[i].match);
        summa_regex_free(hl->rules[i].end);
        summa_regex_free(hl->rules[i].escape);
        free(hl->rules[i].faces);
        free(hl->rules[i].words);
        free(hl->rules[i].word_text);
        free(hl->rules[i].inner_mode);
        bred_highlighter_release(hl->rules[i].inner);
    }
    free(hl->scratch.items);
    free(hl->rules);
    free(hl->next);
    km_host_value_free(&hl->proc);
    free(hl);
}

/* ── Registry ───────────────────────────────────────────────────────────────── */

BredHighlighter* bred_buffer_highlighter(const BredBuffer* buf) {
    return bred_mode_highlighter(buf->modes, buf->mode);
}

BredHighlighter* bred_mode_highlighter(const BredModeRegistry* reg, BredMajorMode mode) {
    if (!reg || reg->highlighter_count == 0u)
        return nullptr;
    for (; mode < reg->count; mode = bred_mode_parent(reg, mode)) {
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
                *state = (BredLexState){.past_first_line = state->past_first_line};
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

static void bred_highlight_line(
    BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out, bool embedded);

static int bred_word_cmp(const void* a, const void* b) {
    const BredHighlightWord* x = a;
    const BredHighlightWord* y = b;
    const int                c = memcmp(x->text, y->text, x->len < y->len ? x->len : y->len);
    return c != 0 ? c : (x->len > y->len) - (x->len < y->len);
}

/* The face of a plain rule's match: the face of the word it is, if any. */
static unsigned bred_rule_face(const BredHighlightRule* rule, const char* text, const SummaRegexMatch* m) {
    if (rule->word_count == 0u)
        return rule->faces[0];
    const BredHighlightWord  key = {.text = text + m->start, .len = m->end - m->start};
    const BredHighlightWord* hit = bsearch(&key, rule->words, rule->word_count, sizeof(key), bred_word_cmp);
    return hit ? hit->face : rule->faces[0];
}

static bool bred_rule_has_inner(const BredHighlightRule* rule) {
    return rule->inner || rule->inner_mode;
}

/* The body of an #:inner region from `pos` on, highlighted by its inner highlighter, then its end. Returns where it
 * ends, or `len` with the state still open. */
static size_t bred_inner_line(BredHighlighter*         hl,
                              const BredHighlightRule* rule,
                              const char*              text,
                              size_t                   len,
                              size_t                   pos,
                              BredLexState*            state,
                              BredSpanList*            out) {
    BredHighlighter* inner = rule->inner;
    BredMajorMode    mode  = BRED_MODE_NONE;
    if (!inner && bred_mode_find(&hl->ed->modes, rule->inner_mode, &mode))
        inner = bred_mode_highlighter(&hl->ed->modes, mode);
    SummaRegexMatch end    = {0};
    SummaRegexMatch escape = {0};
    size_t          at     = pos;
    /* With #:escape, a region of the inner highlighter still open from the line before (a quoted string, say) counts
     * as an escape match up to its end. */
    if (rule->escape && inner && inner->proc.kind != KM_HOST_PROC && state->inner_state > 0 &&
        (size_t)state->inner_state <= inner->rule_count) {
        const SummaRegex* open = inner->rules[state->inner_state - 1].end;
        at = open && summa_regex_find_at(open, text, len, pos, nullptr, 0u, &escape) ? escape.end : len;
    }
    /* An #:escape match cannot end the region: it is skipped over. */
    for (;;) {
        end.matched = summa_regex_find_at(rule->end, text, len, at, nullptr, 0u, &end); /* may be empty */
        bred_next_match(rule->escape, text, len, at, &escape);
        if (!escape.matched || (end.matched && end.start < escape.start))
            break;
        at = escape.end;
    }
    const size_t body = end.matched ? end.start : len;
    /* A procedure gets a string of its own, so the slice needs its terminator. */
    char*       copy  = inner && inner->proc.kind == KM_HOST_PROC ? malloc(body - pos + 1u) : nullptr;
    const char* slice = copy ? copy : text + pos;
    if (copy) {
        memcpy(copy, text + pos, body - pos);
        copy[body - pos] = '\0';
    }
    if (inner && (inner->proc.kind != KM_HOST_PROC || copy) && (body > pos || !end.matched)) {
        BredLexState st = {.highlighter_state   = state->inner_state,
                           .block_comment_depth = state->inner_depth,
                           .past_first_line     = state->past_first_line};
        bred_highlight_line(inner, slice, body - pos, &st, &hl->scratch, true);
        for (size_t i = 0; i < hl->scratch.count; ++i)
            bred_span_push(out, pos + hl->scratch.items[i].start, hl->scratch.items[i].len, hl->scratch.items[i].kind);
        state->inner_state = st.highlighter_state;
        state->inner_depth = st.block_comment_depth;
    } else {
        bred_span_push(out, pos, body - pos, BRED_TOK_DEFAULT);
    }
    free(copy);
    if (!end.matched)
        return len;
    bred_span_push(out, end.start, end.end - end.start, rule->faces[0]);
    *state = (BredLexState){.past_first_line = state->past_first_line};
    return end.end;
}

static const SummaRegex* bred_rule_start(const BredHighlightRule* rule, bool past_first_line) {
    return rule->first_line && past_first_line ? nullptr : rule->match;
}

static void bred_rules_scan(BredHighlighter* hl, const char* text, size_t len, size_t pos, bool past) {
    for (size_t i = 0; pos < len && i < hl->rule_count; ++i)
        bred_next_match(bred_rule_start(&hl->rules[i], past), text, len, pos, &hl->next[i]);
}

/* `embedded` when it highlights the body of an #:inner region: its own #:inner regions are then plain ones.
 * ponytail: one level of embedding, since BredLexState has room for one inner state; a stack of them if a language
 * ever needs a region inside a region inside a region. */
static void bred_rules_line(
    BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out, bool embedded) {
    const bool past = state->past_first_line;
    size_t     pos  = 0;
    if (state->highlighter_state > 0 && (size_t)state->highlighter_state <= hl->rule_count) {
        const BredHighlightRule* rule = &hl->rules[state->highlighter_state - 1];
        pos = !embedded && bred_rule_has_inner(rule) ? bred_inner_line(hl, rule, text, len, 0u, state, out)
                                                     : bred_region_line(rule, text, len, 0u, 0u, state, out);
    }
    bred_rules_scan(hl, text, len, pos, past);
    while (pos < len) {
        size_t best = hl->rule_count;
        for (size_t i = 0; i < hl->rule_count; ++i) {
            SummaRegexMatch* m = &hl->next[i];
            if (m->matched && m->start < pos)
                bred_next_match(bred_rule_start(&hl->rules[i], past), text, len, pos, m);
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
            *state = (BredLexState){.highlighter_state   = (int64_t)best + 1,
                                    .block_comment_depth = 1u,
                                    .past_first_line     = state->past_first_line};
            if (!embedded && bred_rule_has_inner(rule)) {
                const size_t body = m->end;
                bred_span_push(out, pos, body - pos, rule->faces[0]);
                pos = bred_inner_line(hl, rule, text, len, body, state, out);
                bred_rules_scan(hl, text, len, pos, past); /* the inner highlighter may be this one */
            } else {
                pos = bred_region_line(rule, text, len, m->start, m->end, state, out);
            }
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
        bred_span_push(out, pos, m->end - pos, rule->grouped ? BRED_TOK_DEFAULT : bred_rule_face(rule, text, m));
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
    *state = (BredLexState){.highlighter_state = new_state, .past_first_line = state->past_first_line};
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

static void bred_highlight_line(
    BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out, bool embedded) {
    out->count = 0u;
    if (hl->proc.kind != KM_HOST_PROC)
        bred_rules_line(hl, text, len, state, out, embedded);
    else if (!hl->failed)
        bred_proc_line(hl, text, len, state, out);
    else
        bred_span_push(out, 0u, len, BRED_TOK_DEFAULT);
    state->past_first_line = true;
}

void bred_highlighter_line(BredHighlighter* hl, const char* text, size_t len, BredLexState* state, BredSpanList* out) {
    bred_highlight_line(hl, text, len, state, out, false);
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

static bool
bred_rule_words(const BredFaces* faces, const KmHostValue* v, BredHighlightRule* rule, char* err, size_t err_cap) {
    size_t count = 0;
    size_t bytes = 0;
    bool   ok    = v->kind == KM_HOST_LIST;
    for (size_t g = 0; ok && g < v->as.list.count; ++g) {
        const KmHostValue* group = &v->as.list.items[g];
        ok                       = group->kind == KM_HOST_LIST && group->as.list.count >= 1u;
        for (size_t w = 1; ok && w < group->as.list.count; ++w) {
            ok = bred_rule_str(&group->as.list.items[w]) != nullptr;
            if (ok) {
                bytes += strlen(group->as.list.items[w].as.string);
                count++;
            }
        }
    }
    if (!ok) {
        snprintf(err, err_cap, "#:words must be a list of (face \"word\" ...)");
        return false;
    }
    rule->words     = calloc(count + 1u, sizeof(*rule->words));
    rule->word_text = malloc(bytes + 1u);
    if (!rule->words || !rule->word_text) {
        snprintf(err, err_cap, "out of memory");
        return false;
    }
    char* at = rule->word_text;
    for (size_t g = 0; g < v->as.list.count; ++g) {
        const KmHostValue* group = &v->as.list.items[g];
        unsigned           face  = BRED_TOK_DEFAULT;
        if (!bred_face_arg(faces, "#:words", &group->as.list.items[0], &face, err, err_cap))
            return false;
        for (size_t w = 1; w < group->as.list.count; ++w) {
            const char*  word = group->as.list.items[w].as.string;
            const size_t n    = strlen(word);
            memcpy(at, word, n);
            rule->words[rule->word_count++] = (BredHighlightWord){.text = at, .len = n, .face = face};
            at += n;
        }
    }
    qsort(rule->words, rule->word_count, sizeof(*rule->words), bred_word_cmp);
    return true;
}

static BredHighlighter*
bred_highlighter_make(BredEditor* ed, const KmHostValue* def, bool allow_inner, char* err, size_t err_cap);

static bool bred_truthy(const KmHostValue* v) {
    return v && !(v->kind == KM_HOST_BOOL && !v->as.boolean);
}

/* (regex face-or-list-of-faces [#:end regex] [#:escape regex] [#:nested #t] [#:words groups] [#:inner what]
 *  [#:first-line #t]) */
static bool bred_rule_read(
    BredEditor* ed, const KmHostValue* spec, BredHighlightRule* rule, bool allow_inner, char* err, size_t err_cap) {
    static const char* const WHO       = "rule";
    KmHostValue              items[16] = {0}; /* borrowed */
    const size_t             count     = spec->kind == KM_HOST_LIST ? spec->as.list.count : 0u;
    if (count < 2u || count > sizeof(items) / sizeof(items[0])) {
        snprintf(err, err_cap, "expected (regex face [#:end regex] [option value] ...)");
        return false;
    }
    for (size_t i = 0; i < count; ++i)
        items[i] = bred_rule_item(&spec->as.list.items[i]);
    enum {
        END,
        ESCAPE,
        NESTED,
        WORDS,
        INNER,
        FIRST_LINE,
        OPTIONS
    };
    BredScmOption opts[OPTIONS] = {
        [END]        = {.name = "#:end"},
        [ESCAPE]     = {.name = "#:escape"},
        [NESTED]     = {.name = "#:nested"},
        [WORDS]      = {.name = "#:words"},
        [INNER]      = {.name = "#:inner"},
        [FIRST_LINE] = {.name = "#:first-line"},
    };
    if (!bred_scm_options(WHO, 2u, count, items, opts, OPTIONS, err, err_cap) ||
        !bred_rule_regex("the regex", &items[0], &rule->match, err, err_cap) ||
        (opts[END].value && !bred_rule_regex("#:end", opts[END].value, &rule->end, err, err_cap)) ||
        (opts[ESCAPE].value && !bred_rule_regex("#:escape", opts[ESCAPE].value, &rule->escape, err, err_cap)))
        return false;
    rule->nested     = bred_truthy(opts[NESTED].value);
    rule->first_line = bred_truthy(opts[FIRST_LINE].value);
    rule->grouped    = items[1].kind == KM_HOST_LIST;
    if (!rule->end && (rule->escape || rule->nested)) {
        snprintf(err, err_cap, "#:escape and #:nested need #:end");
        return false;
    }
    if (opts[WORDS].value && (rule->end || rule->grouped)) {
        snprintf(err, err_cap, "#:words needs a rule of one face and no #:end");
        return false;
    }
    if (opts[INNER].value && (!rule->end || rule->nested || rule->grouped)) {
        snprintf(err, err_cap, "#:inner needs #:end and one face, and no #:nested");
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
        else if (!bred_face_arg(&ed->faces, WHO, &names[i], &rule->faces[i], err, err_cap))
            return false;
    }
    if (opts[WORDS].value && !bred_rule_words(&ed->faces, opts[WORDS].value, rule, err, err_cap))
        return false;
    const KmHostValue* inner = opts[INNER].value;
    if (!inner)
        return true;
    if (inner->kind == KM_HOST_STRING) {
        const size_t n   = strlen(inner->as.string) + 1u;
        rule->inner_mode = malloc(n);
        if (!rule->inner_mode) {
            snprintf(err, err_cap, "out of memory");
            return false;
        }
        memcpy(rule->inner_mode, inner->as.string, n);
        return true;
    }
    if (inner->kind != KM_HOST_LIST || !allow_inner) {
        snprintf(err,
                 err_cap,
                 "%s",
                 allow_inner ? "#:inner must be the name of a major mode or a list of rules"
                             : "a rule inside #:inner cannot have #:inner itself");
        return false;
    }
    char why[200] = {0};
    rule->inner   = bred_highlighter_make(ed, inner, false, why, sizeof(why));
    if (!rule->inner)
        snprintf(err, err_cap, "#:inner: %.150s", why);
    return rule->inner != nullptr;
}

/* Compiles a list of rules, or holds a procedure. */
static BredHighlighter*
bred_highlighter_make(BredEditor* ed, const KmHostValue* def, bool allow_inner, char* err, size_t err_cap) {
    const size_t     count = def->kind == KM_HOST_LIST ? def->as.list.count : 0u;
    BredHighlighter* hl    = calloc(1u, sizeof(*hl));
    if (hl) {
        *hl = (BredHighlighter){.refs  = 1u,
                                .rules = calloc(count + 1u, sizeof(*hl->rules)),
                                .next  = calloc(count + 1u, sizeof(*hl->next)),
                                .ed    = ed};
        if (def->kind == KM_HOST_PROC)
            hl->proc = km_host_value_clone(def);
    }
    if (!hl || !hl->rules || !hl->next) {
        bred_highlighter_release(hl);
        snprintf(err, err_cap, "out of memory");
        return nullptr;
    }
    while (hl->rule_count < count) {
        char       why[200] = {0};
        const bool ok       = bred_rule_read(
            ed, &def->as.list.items[hl->rule_count], &hl->rules[hl->rule_count], allow_inner, why, sizeof(why));
        hl->rule_count++;
        if (!ok) {
            snprintf(err, err_cap, "rule %zu: %s", hl->rule_count, why);
            bred_highlighter_release(hl);
            return nullptr;
        }
    }
    return hl;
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
    char             why[400] = {0};
    BredHighlighter* hl       = bred_highlighter_make(ed, &argv[1], true, why, sizeof(why));
    if (!hl) {
        snprintf(err, err_cap, "%s: %s", WHO, why);
        return false;
    }
    hl->id    = ++last_id;
    hl->owner = owner;
    hl->mode  = mode;
    bred_highlighters_drop(reg, owner, false, mode);
    reg->highlighters[reg->highlighter_count++] = hl;
    return true;
}
