#ifndef SUMMA_HTML_SCHEME_H
#define SUMMA_HTML_SCHEME_H

/*
 * summa/html/html_scheme.h — (summa html) Hiccup-style R7RS Scheme bindings for summa/html.
 * Single-file STB-style C23 header. Zero external dependencies.
 *
 * HTML is plain data, so pages are built with quasiquote, map and procedures:
 *
 *   (html-write
 *     `(html (@ (lang "en"))
 *        (body
 *          (h1.title#top "Hello, " ,name)
 *          (ul ,@(map (lambda (x) `(li ,x)) items))
 *          (input (@ (type "checkbox") (checked #t) (disabled #f)))))
 *     port)
 *
 * Procedures:
 *   (html-write tree [port])  -> unspecified; writes to `port` (default
 *                                (current-output-port)) while walking the tree
 *   (html->string tree)       -> string
 *   (html-escape string)      -> string with & < > escaped
 *   (html-escape-attr string) -> string with & < > " escaped
 *
 * Tree:
 *   (tag child ...)                       an element; `tag` is a symbol
 *   (tag (@ (name value) ...) child ...)  an element with attributes
 *   div.card.wide#main                    class="card wide" id="main". Classes add to an
 *                                         explicit class; an explicit id replaces the id
 *   string                                escaped text
 *   number, character                     written as text
 *   #f, ()                                skipped, so (and cond ...) works inline
 *   any other list                        spliced into the parent
 *   (raw "...")                           trusted markup, written unescaped
 *   (doctype)                             <!DOCTYPE html>
 *   (comment "...")                       <!--...-->
 *
 * Attribute values:
 *   string (escaped), number, #t (bare attribute), #f (attribute omitted)
 *   class may also be a list of strings; #f entries are skipped
 *   style may also be a list of (property . value) or (property value)
 *
 * Void elements (br, img, input, ...) have no closing tag and reject children.
 * The content of script and style is not escaped; it may hold text and raw only,
 * and fails if it contains the closing tag. Never put untrusted data there.
 * URLs and style values are escaped but not otherwise checked.
 *
 * Errors name the offending element and its path from the root. Output is not
 * buffered, so whatever precedes the error has already reached the port.
 *
 * Define SUMMA_HTML_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION and
 * SUMMA_HTML_SCHEME_IMPLEMENTATION in the same translation unit before
 * including; ports are internal to the scheme.h implementation.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/html/html.h>

/* Defines the procedures in `env` and registers them as the library (summa html). */
bool summa_html_scheme_register(SummaSchemeEnvironment env);

/* Writes `tree` to any destination, such as a socket. `who` prefixes error messages. */
SummaSchemeError
summa_html_scheme_write(const char* who, const SummaSchemeValue* tree, SummaHtmlWriteFn write, void* userdata);

#endif /* SUMMA_HTML_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTML_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTML_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTML_SCHEME_IMPLEMENTATION_ONCE

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bounds C recursion. Browsers stop nesting elements at 512 as well. */
#define SUMMA_HTML_SCM__MAX_DEPTH 512u

static _Thread_local char SUMMA_HTML_SCM__ERR[1024];

typedef struct {
    const char*      who;
    SummaHtmlWriteFn write;
    void*            userdata;
} SummaHtmlScm__Out;

/* One element on the way from the root to the current node. */
typedef struct SummaHtmlScm__Frame {
    const struct SummaHtmlScm__Frame* parent;
    const char*                       name;
    size_t                            name_length;
    SummaHtmlRawScan*                 raw; /* set inside script and style */
} SummaHtmlScm__Frame;

/* ── Errors ── */

static size_t summa_html_scm__append(size_t at, const char* text, size_t length) {
    const size_t room = sizeof(SUMMA_HTML_SCM__ERR) - 1u - at;
    const size_t n    = length < room ? length : room;
    memcpy(SUMMA_HTML_SCM__ERR + at, text, n);
    SUMMA_HTML_SCM__ERR[at + n] = '\0';
    return at + n;
}

static size_t summa_html_scm__append_path(size_t at, const SummaHtmlScm__Frame* frame) {
    if (frame->parent) {
        at = summa_html_scm__append_path(at, frame->parent);
        at = summa_html_scm__append(at, " > ", 3u);
    }
    return summa_html_scm__append(at, frame->name, frame->name_length);
}

static SummaSchemeError
summa_html_scm__fail(const SummaHtmlScm__Out* out, const SummaHtmlScm__Frame* frame, const char* format, ...) {
    char    message[512];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    size_t at = summa_html_scm__append(0u, out->who, strlen(out->who));
    at        = summa_html_scm__append(at, ": ", 2u);
    at        = summa_html_scm__append(at, message, strlen(message));
    at        = summa_html_scm__append(at, ", at ", 5u);
    if (frame) {
        summa_html_scm__append_path(at, frame);
    } else {
        summa_html_scm__append(at, "the root", 8u);
    }
    return summa_make_error(SUMMA_HTML_SCM__ERR);
}

/* ── Values ── */

static void summa_html_scm__puts(const SummaHtmlScm__Out* out, const char* text) {
    out->write(out->userdata, text, strlen(text));
}

static void summa_html_scm__put(const SummaHtmlScm__Out* out, const char* text, size_t length) {
    if (length > 0u) {
        out->write(out->userdata, text, length);
    }
}

static const SummaSchemeValue* summa_html_scm__car(const SummaSchemeValue* list) {
    return &list->value.pair->car;
}

static const SummaSchemeValue* summa_html_scm__cdr(const SummaSchemeValue* list) {
    return &list->value.pair->cdr;
}

static bool summa_html_scm__is_pair(const SummaSchemeValue* v) {
    return v->type == SummaSchemePairType;
}

static bool summa_html_scm__is_false(const SummaSchemeValue* v) {
    return v->type == SummaSchemeBooleanType && !v->value.boolean.value;
}

static bool summa_html_scm__is_skipped(const SummaSchemeValue* v) {
    return v->type == SummaSchemeNullType || summa_html_scm__is_false(v);
}

static bool summa_html_scm__is_symbol(const SummaSchemeValue* v, const char* name) {
    return v->type == SummaSchemeSymbolType && strcmp(v->value.symbol.value->value, name) == 0;
}

/* The text of a string, number or character. Numbers are formatted into
 * `*owned`, which the caller frees. */
static bool summa_html_scm__text(
    const SummaSchemeValue* v, char character[4], char** owned, const char** out_text, size_t* out_length) {
    *owned = nullptr;
    switch (v->type) {
    case SummaSchemeStringType:
        *out_text   = v->value.string.value->value;
        *out_length = v->value.string.value->length;
        return true;
    case SummaSchemeCharacterType:
        *out_text   = character;
        *out_length = summa_scheme_utf8_encode(v->value.character.value, character);
        return true;
    default:
        *owned = summa_scheme_number_to_cstr(v, 10); /* nullptr for anything but a number */
        if (!*owned) {
            return false;
        }
        *out_text   = *owned;
        *out_length = strlen(*owned);
        return true;
    }
}

/* ── Attributes ── */

/* Writes the text of a string or number, escaped. */
static bool summa_html_scm__attr_text(const SummaHtmlScm__Out* out, const SummaSchemeValue* v) {
    char        character[4];
    char*       owned  = nullptr;
    const char* text   = nullptr;
    size_t      length = 0u;
    if (v->type == SummaSchemeCharacterType || !summa_html_scm__text(v, character, &owned, &text, &length)) {
        return false;
    }
    summa_html_escape_attr(text, length, out->write, out->userdata);
    free(owned);
    return true;
}

static void summa_html_scm__class_separator(const SummaHtmlScm__Out* out, bool* open) {
    summa_html_scm__puts(out, *open ? " " : " class=\"");
    *open = true;
}

static bool summa_html_scm__class_value(const SummaHtmlScm__Out* out, const SummaSchemeValue* v, bool* open) {
    if (v->type != SummaSchemeStringType) {
        return summa_html_scm__is_false(v);
    }
    if (v->value.string.value->length > 0u) {
        summa_html_scm__class_separator(out, open);
        summa_html_scm__attr_text(out, v);
    }
    return true;
}

static bool summa_html_scm__is_attr(const SummaSchemeValue* attr, const char* name) {
    const SummaSchemeSymbolName symbol = summa_html_scm__car(attr)->value.symbol.value;
    return summa_html_name_equals(symbol->value, symbol->length, name);
}

/* The value in a checked (name value) entry. */
static const SummaSchemeValue* summa_html_scm__attr_value(const SummaSchemeValue* attr) {
    return summa_html_scm__car(summa_html_scm__cdr(attr));
}

/* Merges the shorthand classes and every class attribute into one. */
static bool
summa_html_scm__classes(const SummaHtmlScm__Out* out, const SummaHtmlTag* tag, const SummaSchemeValue* attrs) {
    bool        open   = false;
    size_t      cursor = 0u;
    const char* name   = nullptr;
    size_t      length = 0u;
    while (summa_html_tag_next_class(tag, &cursor, &name, &length)) {
        summa_html_scm__class_separator(out, &open);
        summa_html_escape_attr(name, length, out->write, out->userdata);
    }
    for (; summa_html_scm__is_pair(attrs); attrs = summa_html_scm__cdr(attrs)) {
        const SummaSchemeValue* const attr = summa_html_scm__car(attrs);
        if (!summa_html_scm__is_attr(attr, "class")) {
            continue;
        }
        const SummaSchemeValue* v = summa_html_scm__attr_value(attr);
        if (!summa_scheme_is_proper_list(v, nullptr)) {
            if (!summa_html_scm__class_value(out, v, &open)) {
                return false;
            }
            continue;
        }
        for (; summa_html_scm__is_pair(v); v = summa_html_scm__cdr(v)) {
            if (!summa_html_scm__class_value(out, summa_html_scm__car(v), &open)) {
                return false;
            }
        }
    }
    if (open) {
        summa_html_scm__puts(out, "\"");
    }
    return true;
}

/* Writes a list of (property . value) or (property value). */
static bool summa_html_scm__style(const SummaHtmlScm__Out* out, const SummaSchemeValue* style) {
    bool open = false;
    for (; summa_html_scm__is_pair(style); style = summa_html_scm__cdr(style)) {
        const SummaSchemeValue* const entry = summa_html_scm__car(style);
        if (!summa_html_scm__is_pair(entry) || summa_html_scm__car(entry)->type != SummaSchemeSymbolType) {
            return false;
        }
        const SummaSchemeValue* v = summa_html_scm__cdr(entry);
        if (summa_html_scm__is_pair(v) && summa_html_scm__cdr(v)->type == SummaSchemeNullType) {
            v = summa_html_scm__car(v);
        }
        if (summa_html_scm__is_false(v)) {
            continue;
        }
        const SummaSchemeSymbolName property = summa_html_scm__car(entry)->value.symbol.value;
        summa_html_scm__puts(out, open ? "; " : " style=\"");
        summa_html_escape_attr(property->value, property->length, out->write, out->userdata);
        summa_html_scm__puts(out, ": ");
        if (!summa_html_scm__attr_text(out, v)) {
            return false;
        }
        open = true;
    }
    if (open) {
        summa_html_scm__puts(out, "\"");
    }
    return true;
}

static SummaSchemeError summa_html_scm__attributes(const SummaHtmlScm__Out*   out,
                                                   const SummaHtmlScm__Frame* frame,
                                                   const SummaHtmlTag*        tag,
                                                   const SummaSchemeValue*    attrs) {
    bool explicit_id = false;
    if (!summa_scheme_is_proper_list(attrs, nullptr)) {
        return summa_html_scm__fail(out, frame, "attributes must be (name value) lists");
    }
    for (const SummaSchemeValue* at = attrs; summa_html_scm__is_pair(at); at = summa_html_scm__cdr(at)) {
        const SummaSchemeValue* const attr   = summa_html_scm__car(at);
        size_t                        length = 0u;
        if (!summa_scheme_is_proper_list(attr, &length) || length != 2u ||
            summa_html_scm__car(attr)->type != SummaSchemeSymbolType) {
            return summa_html_scm__fail(out, frame, "attributes must be (name value) lists");
        }
        const SummaSchemeSymbolName name = summa_html_scm__car(attr)->value.symbol.value;
        if (!summa_html_is_attr_name(name->value, name->length)) {
            return summa_html_scm__fail(out, frame, "invalid attribute name %s", name->value);
        }
        explicit_id = explicit_id || (summa_html_scm__is_attr(attr, "id") &&
                                      !summa_html_scm__is_false(summa_html_scm__attr_value(attr)));
    }

    /* Shorthand comes first; otherwise class stays where it was written. */
    size_t      cursor       = 0u;
    const char* unused       = nullptr;
    size_t      unused_size  = 0u;
    bool        classes_done = summa_html_tag_next_class(tag, &cursor, &unused, &unused_size);
    if (classes_done && !summa_html_scm__classes(out, tag, attrs)) {
        return summa_html_scm__fail(out, frame, "invalid value for attribute class");
    }
    if (tag->id && !explicit_id) {
        summa_html_scm__puts(out, " id=\"");
        summa_html_escape_attr(tag->id, tag->id_length, out->write, out->userdata);
        summa_html_scm__puts(out, "\"");
    }

    for (; summa_html_scm__is_pair(attrs); attrs = summa_html_scm__cdr(attrs)) {
        const SummaSchemeValue* const attr = summa_html_scm__car(attrs);
        const SummaSchemeSymbolName   name = summa_html_scm__car(attr)->value.symbol.value;
        const SummaSchemeValue* const v    = summa_html_scm__attr_value(attr);
        bool                          ok   = true;
        if (summa_html_scm__is_attr(attr, "class")) {
            ok           = classes_done || summa_html_scm__classes(out, tag, attrs);
            classes_done = true;
        } else if (summa_html_scm__is_attr(attr, "style") && summa_scheme_is_proper_list(v, nullptr)) {
            ok = summa_html_scm__style(out, v);
        } else if (!summa_html_scm__is_false(v)) {
            summa_html_scm__puts(out, " ");
            summa_html_scm__put(out, name->value, name->length);
            if (v->type != SummaSchemeBooleanType) {
                summa_html_scm__puts(out, "=\"");
                ok = summa_html_scm__attr_text(out, v);
                summa_html_scm__puts(out, "\"");
            }
        }
        if (!ok) {
            return summa_html_scm__fail(out, frame, "invalid value for attribute %s", name->value);
        }
    }
    return summa_success();
}

/* ── Tree walk ── */

static SummaSchemeError summa_html_scm__node(const SummaHtmlScm__Out*   out,
                                             const SummaHtmlScm__Frame* frame,
                                             const SummaSchemeValue*    node,
                                             size_t                     depth);

/* `list` must be proper. */
static SummaSchemeError summa_html_scm__children(const SummaHtmlScm__Out*   out,
                                                 const SummaHtmlScm__Frame* frame,
                                                 const SummaSchemeValue*    list,
                                                 size_t                     depth) {
    for (; summa_html_scm__is_pair(list); list = summa_html_scm__cdr(list)) {
        const SummaSchemeError err = summa_html_scm__node(out, frame, summa_html_scm__car(list), depth);
        if (err.had) {
            return err;
        }
    }
    return summa_success();
}

/* Writes content unescaped; `frame` is the element that holds it. */
static SummaSchemeError
summa_html_scm__raw(const SummaHtmlScm__Out* out, const SummaHtmlScm__Frame* frame, const char* text, size_t length) {
    if (frame && frame->raw && !summa_html_raw_scan(frame->raw, text, length)) {
        return summa_html_scm__fail(
            out, frame, "content of %.*s contains its closing tag", (int)frame->name_length, frame->name);
    }
    summa_html_scm__put(out, text, length);
    return summa_success();
}

static SummaSchemeError summa_html_scm__element(const SummaHtmlScm__Out*   out,
                                                const SummaHtmlScm__Frame* parent,
                                                const SummaSchemeValue*    node,
                                                size_t                     depth) {
    const SummaSchemeValue* const head   = summa_html_scm__car(node);
    const SummaSchemeSymbolName   symbol = head->value.symbol.value;
    if (strcmp(symbol->value, "@") == 0) {
        return summa_html_scm__fail(out, parent, "attributes must directly follow the tag");
    }

    SummaHtmlScm__Frame frame  = {.parent = parent, .name = symbol->value, .name_length = symbol->length};
    size_t              length = 0u;
    SummaHtmlTag        tag    = {0};
    if (!summa_html_tag_parse(symbol->value, symbol->length, &tag)) {
        return summa_html_scm__fail(out, &frame, "invalid tag %s", symbol->value);
    }
    frame.name_length = tag.name_length;
    if (!summa_scheme_is_proper_list(node, &length)) {
        return summa_html_scm__fail(out, &frame, "expected a proper list");
    }

    const SummaSchemeValue* rest   = summa_html_scm__cdr(node);
    const bool              is_raw = summa_html_scm__is_symbol(head, "raw");
    if (is_raw || summa_html_scm__is_symbol(head, "comment")) {
        if (length != 2u || summa_html_scm__car(rest)->type != SummaSchemeStringType) {
            return summa_html_scm__fail(out, &frame, "%s expects one string", symbol->value);
        }
        const SummaString text = summa_html_scm__car(rest)->value.string.value;
        if (is_raw) {
            return summa_html_scm__raw(out, parent, text->value, text->length);
        }
        if (!summa_html_is_comment_text(text->value, text->length)) {
            return summa_html_scm__fail(out, &frame, "comment text would end the comment early");
        }
    }
    if (parent && parent->raw) {
        return summa_html_scm__fail(
            out, &frame, "raw-text element %.*s cannot contain elements", (int)parent->name_length, parent->name);
    }
    if (summa_html_scm__is_symbol(head, "comment")) {
        const SummaString text = summa_html_scm__car(rest)->value.string.value;
        summa_html_scm__puts(out, "<!--");
        summa_html_scm__put(out, text->value, text->length);
        summa_html_scm__puts(out, "-->");
        return summa_success();
    }
    if (summa_html_scm__is_symbol(head, "doctype")) {
        if (length != 1u) {
            return summa_html_scm__fail(out, &frame, "doctype takes no arguments");
        }
        summa_html_scm__puts(out, "<!DOCTYPE html>");
        return summa_success();
    }

    const SummaSchemeValue        none  = summa_make_scheme_null();
    const SummaSchemeValue*       attrs = &none;
    const SummaSchemeValue* const first = summa_html_scm__is_pair(rest) ? summa_html_scm__car(rest) : &none;
    if (summa_html_scm__is_pair(first) && summa_html_scm__is_symbol(summa_html_scm__car(first), "@")) {
        attrs = summa_html_scm__cdr(first);
        rest  = summa_html_scm__cdr(rest);
    }

    const bool is_void = summa_html_is_void_element(tag.name, tag.name_length);
    if (is_void) {
        for (const SummaSchemeValue* at = rest; summa_html_scm__is_pair(at); at = summa_html_scm__cdr(at)) {
            if (!summa_html_scm__is_skipped(summa_html_scm__car(at))) {
                return summa_html_scm__fail(
                    out, &frame, "void element %.*s cannot have children", (int)tag.name_length, tag.name);
            }
        }
    }

    summa_html_scm__puts(out, "<");
    summa_html_scm__put(out, tag.name, tag.name_length);
    SummaSchemeError err = summa_html_scm__attributes(out, &frame, &tag, attrs);
    if (err.had) {
        return err;
    }
    summa_html_scm__puts(out, ">");
    if (is_void) {
        return summa_success();
    }

    SummaHtmlRawScan scan = {.name = tag.name, .name_length = tag.name_length};
    if (summa_html_is_raw_text_element(tag.name, tag.name_length)) {
        frame.raw = &scan;
    }
    err = summa_html_scm__children(out, &frame, rest, depth + 1u);
    if (err.had) {
        return err;
    }
    summa_html_scm__puts(out, "</");
    summa_html_scm__put(out, tag.name, tag.name_length);
    summa_html_scm__puts(out, ">");
    return summa_success();
}

static SummaSchemeError summa_html_scm__node(const SummaHtmlScm__Out*   out,
                                             const SummaHtmlScm__Frame* frame,
                                             const SummaSchemeValue*    node,
                                             size_t                     depth) {
    if (summa_html_scm__is_skipped(node)) {
        return summa_success();
    }
    if (node->type == SummaSchemePairType) {
        if (depth >= SUMMA_HTML_SCM__MAX_DEPTH) {
            return summa_html_scm__fail(out, frame, "tree is nested too deeply");
        }
        if (summa_html_scm__car(node)->type == SummaSchemeSymbolType) {
            return summa_html_scm__element(out, frame, node, depth);
        }
        if (!summa_scheme_is_proper_list(node, nullptr)) {
            return summa_html_scm__fail(out, frame, "expected a proper list");
        }
        return summa_html_scm__children(out, frame, node, depth + 1u);
    }

    char        character[4];
    char*       owned  = nullptr;
    const char* text   = nullptr;
    size_t      length = 0u;
    if (!summa_html_scm__text(node, character, &owned, &text, &length)) {
        const bool is_symbol = node->type == SummaSchemeSymbolType;
        return summa_html_scm__fail(out,
                                    frame,
                                    "%s%s is not a valid child",
                                    is_symbol ? "symbol " : summa_scheme_value_type_name(node),
                                    is_symbol ? node->value.symbol.value->value : "");
    }
    SummaSchemeError err = summa_success();
    if (frame && frame->raw) {
        err = summa_html_scm__raw(out, frame, text, length);
    } else {
        summa_html_escape(text, length, out->write, out->userdata);
    }
    free(owned);
    return err;
}

SummaSchemeError
summa_html_scheme_write(const char* who, const SummaSchemeValue* tree, SummaHtmlWriteFn write, void* userdata) {
    const SummaHtmlScm__Out out = {.who = who, .write = write, .userdata = userdata};
    return summa_html_scm__node(&out, nullptr, tree, 0u);
}

/* ── Procedures ── */

static void summa_html_scm__port_write(void* userdata, const char* data, size_t length) {
    SummaSchemeOutSink sink = {.port = userdata};
    summa_scheme_sink_write(&sink, data, length);
}

static SummaSchemeError summa_html_scm_write(const SummaSchemeEnvironment env,
                                             const SummaList              args,
                                             [[maybe_unused]] void*       userdata,
                                             SummaSchemeValue*            out) {
    SummaSchemePort  port = nullptr;
    SummaSchemeError err  = summa_scheme_require_arity_range("html-write", args, 1, 2);
    if (!err.had) {
        err = summa_scheme_port_arg("html-write", env, args, 1, 1, false, true, true, false, &port);
    }
    if (!err.had) {
        err = summa_html_scheme_write("html-write", &args->value[0], summa_html_scm__port_write, port);
    }
    if (!err.had) {
        *out = summa_make_scheme_unspecified();
    }
    return err;
}

/* Moves what a string port collected into `*out` and releases the port. */
static void summa_html_scm__take_string(SummaSchemePort port, SummaSchemeValue* out) {
    const char* const text  = port->buf ? (const char*)port->buf : "";
    *out                    = (SummaSchemeValue){.type               = SummaSchemeStringType,
                                                 .value.string.value = summa_scheme_string_make_n(text, port->len)};
    SummaSchemeValue holder = summa_make_scheme_port(port);
    summa_scheme_value_free(&holder);
}

static SummaSchemeError summa_html_scm_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    SummaSchemeError err = summa_scheme_require_arity("html->string", args, 1);
    if (err.had) {
        return err;
    }
    const SummaSchemePort port = summa_scheme_port_make_mem(false, true, true, nullptr, 0u);
    err = summa_html_scheme_write("html->string", &args->value[0], summa_html_scm__port_write, port);
    if (err.had) {
        SummaSchemeValue holder = summa_make_scheme_port(port);
        summa_scheme_value_free(&holder);
        return err;
    }
    summa_html_scm__take_string(port, out);
    return summa_success();
}

static SummaSchemeError summa_html_scm__escape_with(const char* name,
                                                    void (*escape)(const char*, size_t, SummaHtmlWriteFn, void*),
                                                    const SummaList   args,
                                                    SummaSchemeValue* out) {
    const SummaSchemeError err = summa_scheme_require_arity_of_type(name, args, 1, SummaSchemeStringType);
    if (err.had) {
        return err;
    }
    const SummaString     text = args->value[0].value.string.value;
    const SummaSchemePort port = summa_scheme_port_make_mem(false, true, true, nullptr, 0u);
    escape(text->value, text->length, summa_html_scm__port_write, port);
    summa_html_scm__take_string(port, out);
    return summa_success();
}

static SummaSchemeError summa_html_scm_escape([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    return summa_html_scm__escape_with("html-escape", summa_html_escape, args, out);
}

static SummaSchemeError summa_html_scm_escape_attr([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    return summa_html_scm__escape_with("html-escape-attr", summa_html_escape_attr, args, out);
}

static bool summa_html_scm__define_all(SummaSchemeEnvironment env) {
    return !summa_scheme_environment_define_native(env, "html-write", summa_html_scm_write, nullptr).had &&
           !summa_scheme_environment_define_native(env, "html->string", summa_html_scm_to_string, nullptr).had &&
           !summa_scheme_environment_define_native(env, "html-escape", summa_html_scm_escape, nullptr).had &&
           !summa_scheme_environment_define_native(env, "html-escape-attr", summa_html_scm_escape_attr, nullptr).had;
}

bool summa_html_scheme_register(SummaSchemeEnvironment env) {
    if (!env || !summa_html_scm__define_all(env)) {
        return false;
    }
    const SummaSchemeEnvironment exports = summa_scheme_environment_make_with_capacity(nullptr, 4u);
    const bool                   ok      = summa_html_scm__define_all(exports);
    if (ok) {
        SummaSchemeValue name = summa_scheme_list_from_array(
            (SummaSchemeValue[2]){summa_make_scheme_symbol("summa"), summa_make_scheme_symbol("html")}, 2u);
        exports->immutable = true;
        summa_scheme_lib_registry_put(summa_scheme_env_get_registry(env), &name, exports, nullptr);
        summa_scheme_value_free(&name);
    }
    summa_scheme_environment_release(exports);
    return ok;
}

#endif /* SUMMA_HTML_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTML_SCHEME_IMPLEMENTATION */
