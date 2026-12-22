#ifndef SUMMA_USFM_SCHEME_H
#define SUMMA_USFM_SCHEME_H

/*
 * summa/usfm/usfm_scheme.h — (summa usfm) R7RS Scheme bindings.
 *
 * A bible is an integer handle that holds parsed books until usfm-bible-free!.
 *
 *   (usfm-bible-make)                       → handle of an empty bible
 *   (usfm-bible-from-vpl text)              → handle, or #f when nothing parsed
 *   (usfm-bible-free! bible)                → #t, #f when already freed
 *   (usfm-bible-add-book! bible text)       → book code, or #f unless it is a scripture book with chapters
 *   (usfm-bible-sort! bible)                → #t; books in canonical order
 *   (usfm-bible-lxx? bible)                 → whether it uses Septuagint versification
 *   (usfm-bible-set-lxx! bible on?)         → #t
 *   (usfm-bible-books bible)                → (("GEN" 1 2 ...) ...), codes with their chapter numbers
 *   (usfm-book-name code)                   → English name, or #f
 *   (usfm-book-code name-or-alias)          → three-letter code, or #f
 *   (usfm-parse-ref text)                   → (code chapter verse-start verse-end), or #f
 *   (usfm-map-anchor bible code ch v lxx?)  → (code chapter verse) in that bible, or #f when absent
 *   (usfm-chapter bible code ch)            → (blocks footnotes), or #f
 *   (usfm-verse-text bible code ch v [end]) → plain text of the verses, or #f
 *   (usfm-search bible query [max])         → list of (code chapter verse snippet)
 *
 * A block is (kind level spans), kind one of section ref desc para poetry list blank. A span is
 * (text verse-start verse-end label styles footnote), styles a list of wj nd add qt sc italic bold, and footnote
 * the 1-based index of the note it marks or 0. A footnote is (crossref? verse ref text). Text may be a string
 * or a bytevector of UTF-8.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_USFM_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_USFM_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/usfm/usfm.h>

bool summa_usfm_scheme_register(SummaSchemeEnvironment env);
void summa_usfm_scheme_close_all(void);

#endif /* SUMMA_USFM_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_USFM_SCHEME_IMPLEMENTATION
#ifndef SUMMA_USFM_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_USFM_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_USFM_SCM__MAX_HANDLES 256u

static SummaUsfmBible* g_summa_usfm_scm_bibles[SUMMA_USFM_SCM__MAX_HANDLES] = {0};

void summa_usfm_scheme_close_all(void) {
    for (size_t i = 0u; i < SUMMA_USFM_SCM__MAX_HANDLES; ++i) {
        if (g_summa_usfm_scm_bibles[i]) {
            summa_usfm_bible_free(g_summa_usfm_scm_bibles[i]);
            free(g_summa_usfm_scm_bibles[i]);
            g_summa_usfm_scm_bibles[i] = nullptr;
        }
    }
}

/* summa_make_error keeps the pointer, so the message must outlive this call. */
static _Thread_local char SUMMA_USFM_SCM__ERR[192];

static SummaSchemeError summa_usfm_scm__err(const char* who, const char* what) {
    char* msg = SUMMA_USFM_SCM__ERR;
    snprintf(msg, sizeof(SUMMA_USFM_SCM__ERR), "%s - %s", who, what);
    return summa_make_error(msg);
}

/* Takes ownership of `bible`; frees it when the table is full. */
static SummaSchemeError summa_usfm_scm__new_handle(const char* who, SummaUsfmBible* bible, SummaSchemeValue* out) {
    for (size_t i = 0u; i < SUMMA_USFM_SCM__MAX_HANDLES; ++i) {
        if (!g_summa_usfm_scm_bibles[i]) {
            g_summa_usfm_scm_bibles[i] = bible;
            *out                       = summa_make_scheme_integer((int64_t)(i + 1u));
            return summa_success();
        }
    }
    summa_usfm_bible_free(bible);
    free(bible);
    return summa_usfm_scm__err(who, "too many bibles; free some with usfm-bible-free!");
}

static SummaUsfmBible* summa_usfm_scm__bible(const SummaList args, size_t i) {
    if (!args || args->length <= i || args->value[i].type != SummaSchemeIntegerType)
        return nullptr;
    const int64_t h = args->value[i].value.integer.value;
    return (h >= 1 && h <= (int64_t)SUMMA_USFM_SCM__MAX_HANDLES) ? g_summa_usfm_scm_bibles[h - 1] : nullptr;
}

/* A string or bytevector argument, as bytes. */
static bool summa_usfm_scm__bytes(const SummaList args, size_t i, const char** data, size_t* len) {
    if (!args || args->length <= i)
        return false;
    const SummaSchemeValue* v = &args->value[i];
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *data = v->value.string.value->value ? v->value.string.value->value : "";
        *len  = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *data = (const char*)v->value.bytevector.value->data;
        *len  = v->value.bytevector.value->length;
        return true;
    }
    return false;
}

/* A NUL-terminated copy of a string argument, cut to `cap`. */
static bool summa_usfm_scm__cstr(const SummaList args, size_t i, char* out, size_t cap) {
    if (!args || args->length <= i || args->value[i].type != SummaSchemeStringType ||
        !args->value[i].value.string.value)
        return false;
    snprintf(
        out, cap, "%.*s", (int)args->value[i].value.string.value->length, args->value[i].value.string.value->value);
    return true;
}

static bool summa_usfm_scm__u16(const SummaList args, size_t i, uint16_t* out) {
    if (!args || args->length <= i || args->value[i].type != SummaSchemeIntegerType)
        return false;
    const int64_t n = args->value[i].value.integer.value;
    if (n < 0 || n > 65535)
        return false;
    *out = (uint16_t)n;
    return true;
}

static SummaSchemeValue summa_usfm_scm__str_n(const char* s, size_t n) {
    const SummaString str = summa_scheme_string_make_n(s ? s : "", s ? n : 0u);
    return str ? (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = str}}
               : summa_make_scheme_boolean(false);
}

static SummaSchemeValue summa_usfm_scm__str(const char* s) {
    return summa_usfm_scm__str_n(s, s ? strlen(s) : 0u);
}

static SummaSchemeValue summa_usfm_scm__int(int64_t n) {
    return summa_make_scheme_integer(n);
}

/* Builds a proper list from `n` values, taking ownership of them. */
static SummaSchemeValue summa_usfm_scm__list(const SummaSchemeValue* items, size_t n) {
    SummaSchemeValue out = summa_make_scheme_null();
    for (size_t i = n; i > 0u; --i)
        out = summa_scheme_pair_make(items[i - 1u], out);
    return out;
}

/* ── Bibles ───────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_usfm_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (args && args->length != 0u)
        return summa_usfm_scm__err("usfm-bible-make", "expects no arguments");
    SummaUsfmBible* bible = calloc(1u, sizeof(*bible));
    if (!bible)
        return summa_usfm_scm__err("usfm-bible-make", "out of memory");
    summa_usfm_bible_init(bible);
    return summa_usfm_scm__new_handle("usfm-bible-make", bible, out);
}

static SummaSchemeError summa_usfm_scm_from_vpl([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    const char* data = nullptr;
    size_t      len  = 0u;
    if (!args || args->length != 1u || !summa_usfm_scm__bytes(args, 0u, &data, &len))
        return summa_usfm_scm__err("usfm-bible-from-vpl", "expects (text)");
    SummaUsfmBible* bible = calloc(1u, sizeof(*bible));
    if (!bible)
        return summa_usfm_scm__err("usfm-bible-from-vpl", "out of memory");
    if (!summa_usfm_from_vpl(data, len, bible) || bible->book_count == 0u) {
        summa_usfm_bible_free(bible);
        free(bible);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    return summa_usfm_scm__new_handle("usfm-bible-from-vpl", bible, out);
}

static SummaSchemeError summa_usfm_scm_free([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeIntegerType)
        return summa_usfm_scm__err("usfm-bible-free!", "expects (bible)");
    SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    if (bible) {
        g_summa_usfm_scm_bibles[args->value[0].value.integer.value - 1] = nullptr;
        summa_usfm_bible_free(bible);
        free(bible);
    }
    *out = summa_make_scheme_boolean(bible != nullptr);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_add_book([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    const char*     data  = nullptr;
    size_t          len   = 0u;
    if (!bible || args->length != 2u || !summa_usfm_scm__bytes(args, 1u, &data, &len))
        return summa_usfm_scm__err("usfm-bible-add-book!", "expects (bible text)");
    SummaUsfmBook book = {0};
    if (summa_usfm_parse_book(data, len, &book) && summa_usfm_book_is_scripture(book.code) &&
        book.chapter_count > 0u) {
        char code[4];
        memcpy(code, book.code, sizeof(code));
        if (summa_usfm_bible_add_book(bible, &book)) {
            *out = summa_usfm_scm__str(code);
            return summa_success();
        }
    }
    summa_usfm_book_free(&book);
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_sort([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    if (!bible || args->length != 1u)
        return summa_usfm_scm__err("usfm-bible-sort!", "expects (bible)");
    summa_usfm_bible_sort_canonical(bible);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_lxx_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    const SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    if (!bible || args->length != 1u)
        return summa_usfm_scm__err("usfm-bible-lxx?", "expects (bible)");
    *out = summa_make_scheme_boolean(bible->is_lxx);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_set_lxx([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    if (!bible || args->length != 2u)
        return summa_usfm_scm__err("usfm-bible-set-lxx!", "expects (bible on?)");
    bible->is_lxx = summa_scheme_truthy(&args->value[1]);
    *out          = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_books([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    const SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    if (!bible || args->length != 1u)
        return summa_usfm_scm__err("usfm-bible-books", "expects (bible)");
    SummaSchemeValue result = summa_make_scheme_null();
    for (size_t b = bible->book_count; b > 0u; --b) {
        const SummaUsfmBook* book     = &bible->books[b - 1u];
        SummaSchemeValue     chapters = summa_make_scheme_null();
        for (size_t c = book->chapter_count; c > 0u; --c)
            chapters = summa_scheme_pair_make(summa_usfm_scm__int(book->chapters[c - 1u].number), chapters);
        result = summa_scheme_pair_make(summa_scheme_pair_make(summa_usfm_scm__str(book->code), chapters), result);
    }
    *out = result;
    return summa_success();
}

/* ── Books and references ─────────────────────────────────────────────────── */

static SummaSchemeError summa_usfm_scm_book_name([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    char code[8];
    if (!args || args->length != 1u || !summa_usfm_scm__cstr(args, 0u, code, sizeof(code)))
        return summa_usfm_scm__err("usfm-book-name", "expects (code)");
    const SummaUsfmBookMeta* meta = summa_usfm_book_meta(code);
    *out                          = meta ? summa_usfm_scm__str(meta->name) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_book_code([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    char name[96];
    if (!args || args->length != 1u || !summa_usfm_scm__cstr(args, 0u, name, sizeof(name)))
        return summa_usfm_scm__err("usfm-book-code", "expects (name)");
    const char* code = summa_usfm_resolve_book_code(name);
    *out             = code ? summa_usfm_scm__str(code) : summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_parse_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    char text[160];
    if (!args || args->length != 1u || !summa_usfm_scm__cstr(args, 0u, text, sizeof(text)))
        return summa_usfm_scm__err("usfm-parse-ref", "expects (text)");
    SummaUsfmRef ref = {0};
    if (!summa_usfm_parse_ref(text, &ref)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const SummaSchemeValue items[] = {summa_usfm_scm__str(ref.book_code),
                                      summa_usfm_scm__int(ref.chapter),
                                      summa_usfm_scm__int(ref.verse_start),
                                      summa_usfm_scm__int(ref.verse_end)};
    *out                           = summa_usfm_scm__list(items, 4u);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_map_anchor([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    const SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    char                  code[8];
    uint16_t              ch = 0u, v = 0u;
    if (!bible || args->length != 5u || !summa_usfm_scm__cstr(args, 1u, code, sizeof(code)) ||
        !summa_usfm_scm__u16(args, 2u, &ch) || !summa_usfm_scm__u16(args, 3u, &v))
        return summa_usfm_scm__err("usfm-map-anchor", "expects (bible code chapter verse source-lxx?)");
    char     dst[4] = {0};
    uint16_t dch = 1u, dv = 1u;
    if (!summa_usfm_map_anchor(bible, code, ch, v, summa_scheme_truthy(&args->value[4]), dst, &dch, &dv)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const SummaSchemeValue items[] = {summa_usfm_scm__str(dst), summa_usfm_scm__int(dch), summa_usfm_scm__int(dv)};
    *out                           = summa_usfm_scm__list(items, 3u);
    return summa_success();
}

/* ── Chapters ─────────────────────────────────────────────────────────────── */

static const SummaUsfmChapter*
summa_usfm_scm__chapter(const char* who, const SummaList args, SummaSchemeError* err, size_t extra_max) {
    const SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    char                  code[8];
    uint16_t              ch = 0u;
    if (!bible || args->length < 3u || args->length > 3u + extra_max ||
        !summa_usfm_scm__cstr(args, 1u, code, sizeof(code)) || !summa_usfm_scm__u16(args, 2u, &ch)) {
        *err = summa_usfm_scm__err(who, "expects (bible code chapter ...)");
        return nullptr;
    }
    *err                      = summa_success();
    const SummaUsfmBook* book = summa_usfm_bible_find_book(bible, code);
    return book ? summa_usfm_book_find_chapter(book, ch) : nullptr;
}

static SummaSchemeValue summa_usfm_scm__styles(uint16_t style) {
    static const struct {
        uint16_t    bit;
        const char* name;
    } STYLES[] = {
        {SUMMA_USFM_STYLE_WJ, "wj"},
        {SUMMA_USFM_STYLE_ND, "nd"},
        {SUMMA_USFM_STYLE_ADD, "add"},
        {SUMMA_USFM_STYLE_QT, "qt"},
        {SUMMA_USFM_STYLE_SC, "sc"},
        {SUMMA_USFM_STYLE_ITALIC, "italic"},
        {SUMMA_USFM_STYLE_BOLD, "bold"},
    };
    SummaSchemeValue out = summa_make_scheme_null();
    for (size_t i = sizeof(STYLES) / sizeof(STYLES[0]); i > 0u; --i) {
        if (style & STYLES[i - 1u].bit)
            out = summa_scheme_pair_make(summa_make_scheme_symbol(STYLES[i - 1u].name), out);
    }
    return out;
}

static SummaSchemeValue summa_usfm_scm__block(const SummaUsfmBlock* blk) {
    static const char* const KINDS[] = {
        [SUMMA_USFM_BLK_SECTION] = "section",
        [SUMMA_USFM_BLK_REF]     = "ref",
        [SUMMA_USFM_BLK_DESC]    = "desc",
        [SUMMA_USFM_BLK_PARA]    = "para",
        [SUMMA_USFM_BLK_POETRY]  = "poetry",
        [SUMMA_USFM_BLK_LIST]    = "list",
        [SUMMA_USFM_BLK_BLANK]   = "blank",
    };
    SummaSchemeValue spans = summa_make_scheme_null();
    for (size_t i = blk->span_count; i > 0u; --i) {
        const SummaUsfmSpan*   sp     = &blk->spans[i - 1u];
        const SummaSchemeValue span[] = {summa_usfm_scm__str_n(sp->text, sp->len),
                                         summa_usfm_scm__int(sp->verse_start),
                                         summa_usfm_scm__int(sp->verse_end),
                                         summa_usfm_scm__str(sp->verse_label),
                                         summa_usfm_scm__styles(sp->style),
                                         summa_usfm_scm__int(sp->footnote_idx)};
        spans                         = summa_scheme_pair_make(summa_usfm_scm__list(span, 6u), spans);
    }
    const bool             known   = (size_t)blk->kind < sizeof(KINDS) / sizeof(KINDS[0]) && KINDS[blk->kind];
    const SummaSchemeValue items[] = {
        summa_make_scheme_symbol(known ? KINDS[blk->kind] : "para"), summa_usfm_scm__int(blk->level), spans};
    return summa_usfm_scm__list(items, 3u);
}

static SummaSchemeError summa_usfm_scm_chapter([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    SummaSchemeError        err = summa_success();
    const SummaUsfmChapter* ch  = summa_usfm_scm__chapter("usfm-chapter", args, &err, 0u);
    if (err.had)
        return err;
    if (!ch) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaSchemeValue blocks = summa_make_scheme_null();
    for (size_t i = ch->block_count; i > 0u; --i)
        blocks = summa_scheme_pair_make(summa_usfm_scm__block(&ch->blocks[i - 1u]), blocks);
    SummaSchemeValue notes = summa_make_scheme_null();
    for (size_t i = ch->footnote_count; i > 0u; --i) {
        const SummaUsfmFootnote* fn     = &ch->footnotes[i - 1u];
        const SummaSchemeValue   note[] = {summa_make_scheme_boolean(fn->is_crossref),
                                           summa_usfm_scm__int(fn->verse_num),
                                           summa_usfm_scm__str(fn->ref),
                                           summa_usfm_scm__str_n(fn->text, fn->len)};
        notes                           = summa_scheme_pair_make(summa_usfm_scm__list(note, 4u), notes);
    }
    const SummaSchemeValue items[] = {blocks, notes};
    *out                           = summa_usfm_scm__list(items, 2u);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_verse_text([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    SummaSchemeError        err = summa_success();
    const SummaUsfmChapter* ch  = summa_usfm_scm__chapter("usfm-verse-text", args, &err, 2u);
    uint16_t                v0 = 0u, v1 = 0u;
    if (!err.had &&
        (!summa_usfm_scm__u16(args, 3u, &v0) || (args->length == 5u && !summa_usfm_scm__u16(args, 4u, &v1))))
        err = summa_usfm_scm__err("usfm-verse-text", "expects (bible code chapter verse [end])");
    if (err.had)
        return err;
    char*  text = nullptr;
    size_t len  = 0u;
    if (!ch || !summa_usfm_format_verse_text(ch, v0, v1 ? v1 : v0, false, &text, &len) || len == 0u) {
        free(text);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_usfm_scm__str_n(text, len);
    free(text);
    return summa_success();
}

static SummaSchemeError summa_usfm_scm_search([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    const SummaUsfmBible* bible = summa_usfm_scm__bible(args, 0u);
    char                  query[256];
    uint16_t              max = 500u;
    if (!bible || args->length < 2u || args->length > 3u || !summa_usfm_scm__cstr(args, 1u, query, sizeof(query)) ||
        (args->length == 3u && (!summa_usfm_scm__u16(args, 2u, &max) || max == 0u)))
        return summa_usfm_scm__err("usfm-search", "expects (bible query [max])");
    SummaUsfmSearchHit* hits  = nullptr;
    size_t              count = 0u;
    if (!query[0] || !summa_usfm_bible_search(bible, query, max, &hits, &count))
        count = 0u;
    SummaSchemeValue result = summa_make_scheme_null();
    for (size_t i = count; i > 0u; --i) {
        const SummaUsfmSearchHit* h      = &hits[i - 1u];
        const SummaSchemeValue    item[] = {summa_usfm_scm__str(h->book_code),
                                            summa_usfm_scm__int(h->chapter),
                                            summa_usfm_scm__int(h->verse),
                                            summa_usfm_scm__str(h->snippet)};
        result                           = summa_scheme_pair_make(summa_usfm_scm__list(item, 4u), result);
    }
    free(hits);
    *out = result;
    return summa_success();
}

bool summa_usfm_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"usfm-bible-make", summa_usfm_scm_make},
        {"usfm-bible-from-vpl", summa_usfm_scm_from_vpl},
        {"usfm-bible-free!", summa_usfm_scm_free},
        {"usfm-bible-add-book!", summa_usfm_scm_add_book},
        {"usfm-bible-sort!", summa_usfm_scm_sort},
        {"usfm-bible-lxx?", summa_usfm_scm_lxx_p},
        {"usfm-bible-set-lxx!", summa_usfm_scm_set_lxx},
        {"usfm-bible-books", summa_usfm_scm_books},
        {"usfm-book-name", summa_usfm_scm_book_name},
        {"usfm-book-code", summa_usfm_scm_book_code},
        {"usfm-parse-ref", summa_usfm_scm_parse_ref},
        {"usfm-map-anchor", summa_usfm_scm_map_anchor},
        {"usfm-chapter", summa_usfm_scm_chapter},
        {"usfm-verse-text", summa_usfm_scm_verse_text},
        {"usfm-search", summa_usfm_scm_search},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        if (summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr).had)
            return false;
    }
    return true;
}

#endif /* SUMMA_USFM_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_USFM_SCHEME_IMPLEMENTATION */
