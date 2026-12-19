#ifndef SUMMA_PDF_SCHEME_H
#define SUMMA_PDF_SCHEME_H

/*
 * summa/pdf/pdf_scheme.h — (summa pdf) declarative pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   pdf-fonts, pdf-page-size, pdf-render
 *
 * Page spec: ((width height) op ...) where op is one of:
 *   (save), (restore),
 *   (fill-rgb r g b), (stroke-rgb r g b),
 *   (line-width w), (dash len gap [phase]),
 *   (line x1 y1 x2 y2),
 *   (rect x y w h fill? stroke?),
 *   (circle cx cy r fill? stroke?),
 *   (text font size x y str),
 *   (text-wrapped font size x y max-w line-h str),
 *   (link x y w h uri),
 *   (image-rgb w h bytevec x y dw dh),
 *   (image-gray w h bytevec x y dw dh)
 *
 * Zero external dependencies. C23.
 * Define SUMMA_PDF_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_PDF_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/pdf/pdf.h>

bool summa_pdf_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_PDF_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_PDF_SCHEME_IMPLEMENTATION
#ifndef SUMMA_PDF_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_PDF_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_pdf_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_pdf_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_pdf_scm__as_num(const SummaSchemeValue* v, double* out) {
    if (!v || !out) {
        return false;
    }
    if (v->type == SummaSchemeFloatingType) {
        *out = v->value.floating.value;
        return true;
    }
    if (v->type == SummaSchemeIntegerType) {
        *out = (double)v->value.integer.value;
        return true;
    }
    return false;
}

static size_t summa_pdf_scm__list_items(const SummaSchemeValue* list, const SummaSchemeValue** out, size_t max_items) {
    size_t           n   = 0u;
    SummaSchemeValue cur = *list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (n < max_items) {
            out[n] = &cur.value.pair->car;
        }
        n += 1u;
        cur = cur.value.pair->cdr;
    }
    return (cur.type == SummaSchemeNullType) ? n : SIZE_MAX;
}

static SummaSchemeError summa_pdf_scm__err(const char* fn, SummaPdfStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%s - %.128s", fn, summa_pdf_status_str(st));
    return summa_make_error(msg);
}

static SummaSchemeError summa_pdf_scm_fonts([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (args && args->length != 0u) {
        return summa_make_error("pdf-fonts - expects no arguments");
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (int i = (int)SUMMA_PDF_FONT_COUNT - 1; i >= 0; --i) {
        const char*      fn = summa_pdf_font_name((SummaPdfFont)i);
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_pdf_scm__make_str(fn, strlen(fn), &sv)) {
            summa_scheme_value_free(&list);
            return summa_make_error("pdf-fonts - out of memory");
        }
        list = summa_scheme_pair_make(sv, list);
    }
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_pdf_scm_page_size([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("pdf-page-size - expects (name)");
    }
    const char* name = nullptr;
    if (args->value[0].type == SummaSchemeSymbolType && args->value[0].value.symbol.value) {
        name = args->value[0].value.symbol.value->value;
    } else if (args->value[0].type == SummaSchemeStringType && args->value[0].value.string.value) {
        name = args->value[0].value.string.value->value;
    } else {
        return summa_make_error("pdf-page-size - name must be a symbol or string");
    }
    double w = 0.0, h = 0.0;
    if (summa_pdf__ci_eq(name, "a4")) {
        w = SUMMA_PDF_A4_WIDTH;
        h = SUMMA_PDF_A4_HEIGHT;
    } else if (summa_pdf__ci_eq(name, "letter")) {
        w = SUMMA_PDF_LETTER_WIDTH;
        h = SUMMA_PDF_LETTER_HEIGHT;
    } else if (summa_pdf__ci_eq(name, "legal")) {
        w = SUMMA_PDF_LEGAL_WIDTH;
        h = SUMMA_PDF_LEGAL_HEIGHT;
    } else {
        return summa_make_error("pdf-page-size - unknown size (expected a4, letter, or legal)");
    }
    *out = summa_scheme_pair_make(summa_make_scheme_floating(w), summa_make_scheme_floating(h));
    return summa_success();
}

static SummaSchemeError summa_pdf_scm__apply_op(SummaPdfDoc* doc, const SummaSchemeValue* op) {
    const SummaSchemeValue* items[12] = {0};
    size_t                  n         = summa_pdf_scm__list_items(op, items, 12u);
    if (n == SIZE_MAX || n == 0u || n > 12u || items[0]->type != SummaSchemeSymbolType ||
        !items[0]->value.symbol.value) {
        return summa_make_error("pdf-render - invalid draw operation");
    }
    const char*    tag = items[0]->value.symbol.value->value;
    SummaPdfStatus st  = SUMMA_PDF_OK;

    if (strcmp(tag, "save") == 0 && n == 1u) {
        st = summa_pdf_save(doc);
    } else if (strcmp(tag, "restore") == 0 && n == 1u) {
        st = summa_pdf_restore(doc);
    } else if (strcmp(tag, "fill-rgb") == 0 && n == 4u) {
        double r, g, b;
        if (!summa_pdf_scm__as_num(items[1], &r) || !summa_pdf_scm__as_num(items[2], &g) ||
            !summa_pdf_scm__as_num(items[3], &b)) {
            return summa_make_error("pdf-render - fill-rgb expects numbers");
        }
        st = summa_pdf_set_fill_rgb(doc, r, g, b);
    } else if (strcmp(tag, "stroke-rgb") == 0 && n == 4u) {
        double r, g, b;
        if (!summa_pdf_scm__as_num(items[1], &r) || !summa_pdf_scm__as_num(items[2], &g) ||
            !summa_pdf_scm__as_num(items[3], &b)) {
            return summa_make_error("pdf-render - stroke-rgb expects numbers");
        }
        st = summa_pdf_set_stroke_rgb(doc, r, g, b);
    } else if (strcmp(tag, "line-width") == 0 && n == 2u) {
        double w;
        if (!summa_pdf_scm__as_num(items[1], &w)) {
            return summa_make_error("pdf-render - line-width expects number");
        }
        st = summa_pdf_set_line_width(doc, w);
    } else if (strcmp(tag, "dash") == 0 && (n == 3u || n == 4u)) {
        double d, g, ph = 0.0;
        if (!summa_pdf_scm__as_num(items[1], &d) || !summa_pdf_scm__as_num(items[2], &g) ||
            (n == 4u && !summa_pdf_scm__as_num(items[3], &ph))) {
            return summa_make_error("pdf-render - dash expects numbers");
        }
        st = summa_pdf_set_dash(doc, d, g, ph);
    } else if (strcmp(tag, "line") == 0 && n == 5u) {
        double x1, y1, x2, y2;
        if (!summa_pdf_scm__as_num(items[1], &x1) || !summa_pdf_scm__as_num(items[2], &y1) ||
            !summa_pdf_scm__as_num(items[3], &x2) || !summa_pdf_scm__as_num(items[4], &y2)) {
            return summa_make_error("pdf-render - line expects numbers");
        }
        st = summa_pdf_line(doc, x1, y1, x2, y2);
    } else if (strcmp(tag, "rect") == 0 && n == 7u) {
        double x, y, w, h;
        if (!summa_pdf_scm__as_num(items[1], &x) || !summa_pdf_scm__as_num(items[2], &y) ||
            !summa_pdf_scm__as_num(items[3], &w) || !summa_pdf_scm__as_num(items[4], &h)) {
            return summa_make_error("pdf-render - rect expects numbers");
        }
        st = summa_pdf_rect(doc, x, y, w, h, summa_scheme_truthy(items[5]), summa_scheme_truthy(items[6]));
    } else if (strcmp(tag, "circle") == 0 && n == 6u) {
        double cx, cy, r;
        if (!summa_pdf_scm__as_num(items[1], &cx) || !summa_pdf_scm__as_num(items[2], &cy) ||
            !summa_pdf_scm__as_num(items[3], &r)) {
            return summa_make_error("pdf-render - circle expects numbers");
        }
        st = summa_pdf_circle(doc, cx, cy, r, summa_scheme_truthy(items[4]), summa_scheme_truthy(items[5]));
    } else if (strcmp(tag, "text") == 0 && n == 6u) {
        SummaPdfFont font = SUMMA_PDF_FONT_HELVETICA;
        double       sz, x, y;
        if (items[1]->type != SummaSchemeStringType || !items[1]->value.string.value ||
            !summa_pdf_font_from_name(items[1]->value.string.value->value, &font) ||
            !summa_pdf_scm__as_num(items[2], &sz) || !summa_pdf_scm__as_num(items[3], &x) ||
            !summa_pdf_scm__as_num(items[4], &y) || items[5]->type != SummaSchemeStringType ||
            !items[5]->value.string.value) {
            return summa_make_error("pdf-render - text expects (text font size x y str)");
        }
        st = summa_pdf_text(doc, font, sz, x, y, items[5]->value.string.value->value);
    } else if (strcmp(tag, "text-wrapped") == 0 && n == 8u) {
        SummaPdfFont font = SUMMA_PDF_FONT_HELVETICA;
        double       sz, x, y, mw, lh;
        if (items[1]->type != SummaSchemeStringType || !items[1]->value.string.value ||
            !summa_pdf_font_from_name(items[1]->value.string.value->value, &font) ||
            !summa_pdf_scm__as_num(items[2], &sz) || !summa_pdf_scm__as_num(items[3], &x) ||
            !summa_pdf_scm__as_num(items[4], &y) || !summa_pdf_scm__as_num(items[5], &mw) ||
            !summa_pdf_scm__as_num(items[6], &lh) || items[7]->type != SummaSchemeStringType ||
            !items[7]->value.string.value) {
            return summa_make_error("pdf-render - text-wrapped expects valid args");
        }
        st = summa_pdf_text_wrapped(doc, font, sz, x, y, mw, lh, items[7]->value.string.value->value, nullptr);
    } else if (strcmp(tag, "link") == 0 && n == 6u) {
        double x, y, w, h;
        if (!summa_pdf_scm__as_num(items[1], &x) || !summa_pdf_scm__as_num(items[2], &y) ||
            !summa_pdf_scm__as_num(items[3], &w) || !summa_pdf_scm__as_num(items[4], &h) ||
            items[5]->type != SummaSchemeStringType || !items[5]->value.string.value) {
            return summa_make_error("pdf-render - link expects (link x y w h uri)");
        }
        st = summa_pdf_add_link(doc, x, y, w, h, items[5]->value.string.value->value);
    } else if ((strcmp(tag, "image-rgb") == 0 || strcmp(tag, "image-gray") == 0) && n == 8u) {
        bool   is_rgb = (strcmp(tag, "image-rgb") == 0);
        double dx, dy, dw, dh;
        if (items[1]->type != SummaSchemeIntegerType || items[2]->type != SummaSchemeIntegerType ||
            items[1]->value.integer.value <= 0 || items[2]->value.integer.value <= 0 ||
            items[3]->type != SummaSchemeBytevectorType || !items[3]->value.bytevector.value ||
            !summa_pdf_scm__as_num(items[4], &dx) || !summa_pdf_scm__as_num(items[5], &dy) ||
            !summa_pdf_scm__as_num(items[6], &dw) || !summa_pdf_scm__as_num(items[7], &dh)) {
            return summa_make_error("pdf-render - image op expects (w h bv x y dw dh)");
        }
        uint32_t                  iw   = (uint32_t)items[1]->value.integer.value;
        uint32_t                  ih   = (uint32_t)items[2]->value.integer.value;
        SummaSchemeBytevectorData bv   = items[3]->value.bytevector.value;
        size_t                    comp = is_rgb ? 3u : 1u;
        if (bv->length != (size_t)iw * (size_t)ih * comp) {
            return summa_make_error("pdf-render - image bytevector length mismatch");
        }
        size_t img_id = 0u;
        st            = is_rgb ? summa_pdf_add_image_rgb(doc, iw, ih, bv->data, &img_id)
                               : summa_pdf_add_image_gray(doc, iw, ih, bv->data, &img_id);
        if (st == SUMMA_PDF_OK) {
            st = summa_pdf_draw_image(doc, img_id, dx, dy, dw, dh);
        }
    } else {
        return summa_make_error("pdf-render - unknown operation or wrong arity");
    }
    return (st == SUMMA_PDF_OK) ? summa_success() : summa_pdf_scm__err("pdf-render", st);
}

static SummaSchemeError summa_pdf_scm_render([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("pdf-render - expects (pages-list [info-alist])");
    }
    SummaPdfDoc doc;
    summa_pdf_init(&doc);

    if (args->length == 2u) {
        SummaSchemeValue cur = args->value[1];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* kv = &cur.value.pair->car;
            if (kv->type != SummaSchemePairType || !kv->value.pair ||
                kv->value.pair->cdr.type != SummaSchemeStringType || !kv->value.pair->cdr.value.string.value) {
                summa_pdf_free(&doc);
                return summa_make_error("pdf-render - info must be alist of (symbol . string)");
            }
            const char* val = kv->value.pair->cdr.value.string.value->value;
            if (summa_pdf_scm__is_sym(&kv->value.pair->car, "title")) {
                (void)summa_pdf_set_info(&doc, val, nullptr, nullptr, nullptr);
            } else if (summa_pdf_scm__is_sym(&kv->value.pair->car, "author")) {
                (void)summa_pdf_set_info(&doc, nullptr, val, nullptr, nullptr);
            } else if (summa_pdf_scm__is_sym(&kv->value.pair->car, "subject")) {
                (void)summa_pdf_set_info(&doc, nullptr, nullptr, val, nullptr);
            } else if (summa_pdf_scm__is_sym(&kv->value.pair->car, "creator")) {
                (void)summa_pdf_set_info(&doc, nullptr, nullptr, nullptr, val);
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            summa_pdf_free(&doc);
            return summa_make_error("pdf-render - info must be a proper alist");
        }
    }

    SummaSchemeValue pcur = args->value[0];
    while (pcur.type == SummaSchemePairType && pcur.value.pair) {
        const SummaSchemeValue* pspec = &pcur.value.pair->car;
        if (pspec->type != SummaSchemePairType || !pspec->value.pair) {
            summa_pdf_free(&doc);
            return summa_make_error("pdf-render - page must be ((w h) op ...)");
        }
        const SummaSchemeValue* sz_items[2] = {0};
        if (summa_pdf_scm__list_items(&pspec->value.pair->car, sz_items, 2u) != 2u) {
            summa_pdf_free(&doc);
            return summa_make_error("pdf-render - page size must be (width height)");
        }
        double pw = 0.0, ph = 0.0;
        if (!summa_pdf_scm__as_num(sz_items[0], &pw) || !summa_pdf_scm__as_num(sz_items[1], &ph)) {
            summa_pdf_free(&doc);
            return summa_make_error("pdf-render - page dimensions must be numbers");
        }
        SummaPdfStatus st = summa_pdf_add_page(&doc, pw, ph, nullptr);
        if (st != SUMMA_PDF_OK) {
            summa_pdf_free(&doc);
            return summa_pdf_scm__err("pdf-render", st);
        }
        SummaSchemeValue ocur = pspec->value.pair->cdr;
        while (ocur.type == SummaSchemePairType && ocur.value.pair) {
            SummaSchemeError err = summa_pdf_scm__apply_op(&doc, &ocur.value.pair->car);
            if (err.had) {
                summa_pdf_free(&doc);
                return err;
            }
            ocur = ocur.value.pair->cdr;
        }
        if (ocur.type != SummaSchemeNullType) {
            summa_pdf_free(&doc);
            return summa_make_error("pdf-render - ops must be a proper list");
        }
        pcur = pcur.value.pair->cdr;
    }
    if (pcur.type != SummaSchemeNullType) {
        summa_pdf_free(&doc);
        return summa_make_error("pdf-render - pages must be a proper list");
    }

    SummaPdfBuffer buf = {0};
    SummaPdfStatus st  = summa_pdf_write(&doc, &buf);
    summa_pdf_free(&doc);
    if (st != SUMMA_PDF_OK) {
        return summa_pdf_scm__err("pdf-render", st);
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(buf.data, buf.len);
    summa_pdf_buffer_free(&buf);
    if (!bv) {
        return summa_make_error("pdf-render - out of memory");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

bool summa_pdf_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"pdf-fonts", summa_pdf_scm_fonts},
        {"pdf-page-size", summa_pdf_scm_page_size},
        {"pdf-render", summa_pdf_scm_render},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_PDF_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_PDF_SCHEME_IMPLEMENTATION */
