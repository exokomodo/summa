#ifndef SUMMA_HTML_H
#define SUMMA_HTML_H

/*
 * summa/html/html.h — HTML writing primitives: escaping, element tables, tag shorthand.
 * Single-file STB-style C23 header. Zero external dependencies.
 *
 * Nothing here allocates. Escaped output goes to a caller-supplied callback.
 * The Hiccup-style tree writer built on this is in summa/html/html_scheme.h.
 *
 * Define SUMMA_HTML_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

/* Receives output in order. `data` is not NUL-terminated; `length` is never 0. */
typedef void (*SummaHtmlWriteFn)(void* userdata, const char* data, size_t length);

/* A parsed `div.card.wide#main`. Every pointer borrows from the parsed text. */
typedef struct {
    const char* name;
    size_t      name_length;
    const char* id; /* nullptr when the shorthand has no id */
    size_t      id_length;
    const char* suffix; /* everything after the name: ".card.wide#main" */
    size_t      suffix_length;
} SummaHtmlTag;

/* Finds the closing tag of a raw-text element in content that arrives in pieces. */
typedef struct {
    const char* name;
    size_t      name_length;
    size_t      matched;
} SummaHtmlRawScan;

/* ── API ──────────────────────────────────────────────────────────────────── */

/* Escapes & < > for element content. */
void summa_html_escape(const char* text, size_t length, SummaHtmlWriteFn write, void* userdata);
/* Escapes & < > " for a double-quoted attribute value. */
void summa_html_escape_attr(const char* text, size_t length, SummaHtmlWriteFn write, void* userdata);

/* ASCII case-insensitive comparison, as HTML names compare. */
bool summa_html_name_equals(const char* name, size_t length, const char* expected);
/* Elements with no content and no closing tag, such as br and img. */
bool summa_html_is_void_element(const char* name, size_t length);
/* script and style, whose content is written unescaped. */
bool summa_html_is_raw_text_element(const char* name, size_t length);
bool summa_html_is_attr_name(const char* name, size_t length);
/* Whether `text` can sit between <!-- and --> without ending the comment early. */
bool summa_html_is_comment_text(const char* text, size_t length);

/* Splits `name(.class | #id)*`. Fails on a missing or invalid name, an empty
 * class or id, or a second id. */
bool summa_html_tag_parse(const char* text, size_t length, SummaHtmlTag* out);
/* Steps through the shorthand classes. Start with `*cursor` at 0. */
bool summa_html_tag_next_class(const SummaHtmlTag* tag, size_t* cursor, const char** out, size_t* out_length);

/* Feeds the next piece of content. Returns false once `</name` has been seen,
 * even when it is split across pieces. */
bool summa_html_raw_scan(SummaHtmlRawScan* scan, const char* text, size_t length);

#endif /* SUMMA_HTML_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTML_IMPLEMENTATION
#ifndef SUMMA_HTML_IMPLEMENTATION_ONCE
#define SUMMA_HTML_IMPLEMENTATION_ONCE

#include <string.h>

static char summa_html__lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static bool summa_html__is_alpha(char c) {
    const char lower = summa_html__lower(c);
    return lower >= 'a' && lower <= 'z';
}

static void summa_html__escape(const char* text, size_t length, bool quotes, SummaHtmlWriteFn write, void* userdata) {
    size_t start = 0u;
    for (size_t i = 0u; i < length; ++i) {
        const char* entity = nullptr;
        switch (text[i]) {
        case '&':
            entity = "&amp;";
            break;
        case '<':
            entity = "&lt;";
            break;
        case '>':
            entity = "&gt;";
            break;
        case '"':
            entity = quotes ? "&quot;" : nullptr;
            break;
        default:
            break;
        }
        if (entity) {
            if (i > start) {
                write(userdata, text + start, i - start);
            }
            write(userdata, entity, strlen(entity));
            start = i + 1u;
        }
    }
    if (length > start) {
        write(userdata, text + start, length - start);
    }
}

void summa_html_escape(const char* text, size_t length, SummaHtmlWriteFn write, void* userdata) {
    summa_html__escape(text, length, false, write, userdata);
}

void summa_html_escape_attr(const char* text, size_t length, SummaHtmlWriteFn write, void* userdata) {
    summa_html__escape(text, length, true, write, userdata);
}

bool summa_html_name_equals(const char* name, size_t length, const char* expected) {
    if (strlen(expected) != length) {
        return false;
    }
    for (size_t i = 0u; i < length; ++i) {
        if (summa_html__lower(name[i]) != summa_html__lower(expected[i])) {
            return false;
        }
    }
    return true;
}

bool summa_html_is_void_element(const char* name, size_t length) {
    static const char* const NAMES[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"};
    for (size_t i = 0u; i < sizeof(NAMES) / sizeof(NAMES[0]); ++i) {
        if (summa_html_name_equals(name, length, NAMES[i])) {
            return true;
        }
    }
    return false;
}

bool summa_html_is_raw_text_element(const char* name, size_t length) {
    return summa_html_name_equals(name, length, "script") || summa_html_name_equals(name, length, "style");
}

/* No whitespace, controls, or characters that would end the name in a parser. */
static bool summa_html__is_name(const char* name, size_t length) {
    for (size_t i = 0u; i < length; ++i) {
        const unsigned char c = (unsigned char)name[i];
        if (c <= 0x20u || c == 0x7Fu || strchr("\"'<>/=", c)) {
            return false;
        }
    }
    return length > 0u;
}

bool summa_html_is_attr_name(const char* name, size_t length) {
    return summa_html__is_name(name, length);
}

static bool summa_html__starts_with(const char* text, size_t length, const char* prefix) {
    const size_t prefix_length = strlen(prefix);
    return length >= prefix_length && memcmp(text, prefix, prefix_length) == 0;
}

bool summa_html_is_comment_text(const char* text, size_t length) {
    if (summa_html__starts_with(text, length, ">") || summa_html__starts_with(text, length, "->")) {
        return false;
    }
    for (size_t i = 0u; i < length; ++i) {
        const char* const rest = text + i;
        const size_t      left = length - i;
        if (summa_html__starts_with(rest, left, "<!--") || summa_html__starts_with(rest, left, "-->") ||
            summa_html__starts_with(rest, left, "--!>") || (left == 3u && memcmp(rest, "<!-", 3u) == 0)) {
            return false;
        }
    }
    return true;
}

/* Length of the run up to the next '.' or '#'. */
static size_t summa_html__segment(const char* text, size_t length) {
    size_t n = 0u;
    while (n < length && text[n] != '.' && text[n] != '#') {
        ++n;
    }
    return n;
}

bool summa_html_tag_parse(const char* text, size_t length, SummaHtmlTag* out) {
    const size_t name_length = summa_html__segment(text, length);
    if (!summa_html__is_name(text, name_length) || !summa_html__is_alpha(text[0])) {
        return false;
    }
    SummaHtmlTag tag = {
        .name          = text,
        .name_length   = name_length,
        .suffix        = text + name_length,
        .suffix_length = length - name_length,
    };
    for (size_t i = 0u; i < tag.suffix_length;) {
        const char* const segment        = tag.suffix + i + 1u;
        const size_t      segment_length = summa_html__segment(segment, tag.suffix_length - i - 1u);
        if (segment_length == 0u) {
            return false;
        }
        if (tag.suffix[i] == '#') {
            if (tag.id) {
                return false;
            }
            tag.id        = segment;
            tag.id_length = segment_length;
        }
        i += 1u + segment_length;
    }
    *out = tag;
    return true;
}

bool summa_html_tag_next_class(const SummaHtmlTag* tag, size_t* cursor, const char** out, size_t* out_length) {
    while (*cursor < tag->suffix_length) {
        const bool        is_class = tag->suffix[*cursor] == '.';
        const char* const segment  = tag->suffix + *cursor + 1u;
        const size_t      length   = summa_html__segment(segment, tag->suffix_length - *cursor - 1u);
        *cursor += 1u + length;
        if (is_class) {
            *out        = segment;
            *out_length = length;
            return true;
        }
    }
    return false;
}

bool summa_html_raw_scan(SummaHtmlRawScan* scan, const char* text, size_t length) {
    const size_t total = scan->name_length + 2u;
    for (size_t i = 0u; i < length && scan->matched < total; ++i) {
        const size_t at   = scan->matched;
        const char   want = at == 0u ? '<' : (at == 1u ? '/' : summa_html__lower(scan->name[at - 2u]));
        /* '<' occurs only at the start of the pattern, so a mismatch can only restart there. */
        scan->matched = summa_html__lower(text[i]) == want ? at + 1u : (text[i] == '<' ? 1u : 0u);
    }
    return scan->matched < total;
}

#endif /* SUMMA_HTML_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTML_IMPLEMENTATION */
