#ifndef SUMMA_PDF_H
#define SUMMA_PDF_H

/*
 * summa/pdf/pdf.h — Zero-dependency PDF 1.4 document writer in pure ISO C23.
 *
 * Includes:
 *   - Multi-page documents with A4/Letter/Legal presets and /Info metadata
 *   - Graphics state (save/restore, RGB fill/stroke, line width/cap/join, dash)
 *   - Vector paths (move/line/cubic Bezier curve/close/stroke/fill/fill-stroke),
 *     line, rect, Bezier circle, polygon helpers
 *   - All 14 standard Type1 fonts with WinAnsi Latin-1 mapping, escaping & wrapping
 *   - RGB24 and Gray8 image XObjects (overflow-safe sizing)
 *   - URI link annotations and strict 20-byte xref table output
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_PDF_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUMMA_PDF_A4_WIDTH 595.28
#define SUMMA_PDF_A4_HEIGHT 841.89
#define SUMMA_PDF_LETTER_WIDTH 612.0
#define SUMMA_PDF_LETTER_HEIGHT 792.0
#define SUMMA_PDF_LEGAL_WIDTH 612.0
#define SUMMA_PDF_LEGAL_HEIGHT 1008.0

/* ── Status & Buffer ──────────────────────────────────────────────────────── */

typedef enum SummaPdfStatus {
    SUMMA_PDF_OK = 0,
    SUMMA_PDF_ERR_INVALID_ARG,
    SUMMA_PDF_ERR_ALLOC,
    SUMMA_PDF_ERR_NO_PAGE,
    SUMMA_PDF_ERR_STATE,
} SummaPdfStatus;

const char* summa_pdf_status_str(SummaPdfStatus status);

typedef struct SummaPdfBuffer {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaPdfBuffer;

void summa_pdf_buffer_free(SummaPdfBuffer* buf);

/* ── Standard 14 Type1 Fonts ──────────────────────────────────────────────── */

typedef enum SummaPdfFont {
    SUMMA_PDF_FONT_HELVETICA = 0,
    SUMMA_PDF_FONT_HELVETICA_BOLD,
    SUMMA_PDF_FONT_HELVETICA_OBLIQUE,
    SUMMA_PDF_FONT_HELVETICA_BOLD_OBLIQUE,
    SUMMA_PDF_FONT_TIMES_ROMAN,
    SUMMA_PDF_FONT_TIMES_BOLD,
    SUMMA_PDF_FONT_TIMES_ITALIC,
    SUMMA_PDF_FONT_TIMES_BOLD_ITALIC,
    SUMMA_PDF_FONT_COURIER,
    SUMMA_PDF_FONT_COURIER_BOLD,
    SUMMA_PDF_FONT_COURIER_OBLIQUE,
    SUMMA_PDF_FONT_COURIER_BOLD_OBLIQUE,
    SUMMA_PDF_FONT_SYMBOL,
    SUMMA_PDF_FONT_ZAPF_DINGBATS,
    SUMMA_PDF_FONT_COUNT,
} SummaPdfFont;

const char* summa_pdf_font_name(SummaPdfFont font);
bool        summa_pdf_font_from_name(const char* name, SummaPdfFont* out);

/* ── Document Model ───────────────────────────────────────────────────────── */

typedef struct SummaPdfLink {
    double x;
    double y;
    double w;
    double h;
    char*  uri;
} SummaPdfLink;

typedef struct SummaPdfImage {
    uint32_t width;
    uint32_t height;
    uint8_t  components;
    uint8_t* pixels;
    size_t   pixel_len;
} SummaPdfImage;

typedef struct SummaPdfPage {
    double         width;
    double         height;
    SummaPdfBuffer stream;
    uint32_t       used_fonts;
    size_t*        used_images;
    size_t         used_image_count;
    size_t         used_image_cap;
    SummaPdfLink*  links;
    size_t         link_count;
    size_t         link_cap;
} SummaPdfPage;

typedef struct SummaPdfDoc {
    SummaPdfPage*  pages;
    size_t         page_count;
    size_t         page_cap;
    size_t         cur_page;
    SummaPdfImage* images;
    size_t         image_count;
    size_t         image_cap;
    uint32_t       used_fonts;
    char*          title;
    char*          author;
    char*          subject;
    char*          creator;
} SummaPdfDoc;

/* ── Lifecycle & Pages ────────────────────────────────────────────────────── */

void summa_pdf_init(SummaPdfDoc* doc);
void summa_pdf_free(SummaPdfDoc* doc);
SummaPdfStatus
summa_pdf_set_info(SummaPdfDoc* doc, const char* title, const char* author, const char* subject, const char* creator);
SummaPdfStatus summa_pdf_add_page(SummaPdfDoc* doc, double width, double height, size_t* out_page_idx);
SummaPdfStatus summa_pdf_select_page(SummaPdfDoc* doc, size_t page_idx);

/* ── Graphics State & Paths ───────────────────────────────────────────────── */

SummaPdfStatus summa_pdf_save(SummaPdfDoc* doc);
SummaPdfStatus summa_pdf_restore(SummaPdfDoc* doc);
SummaPdfStatus summa_pdf_set_fill_rgb(SummaPdfDoc* doc, double r, double g, double b);
SummaPdfStatus summa_pdf_set_stroke_rgb(SummaPdfDoc* doc, double r, double g, double b);
SummaPdfStatus summa_pdf_set_line_width(SummaPdfDoc* doc, double w);
SummaPdfStatus summa_pdf_set_line_cap(SummaPdfDoc* doc, int cap);
SummaPdfStatus summa_pdf_set_line_join(SummaPdfDoc* doc, int join);
SummaPdfStatus summa_pdf_set_dash(SummaPdfDoc* doc, double dash_len, double gap_len, double phase);

SummaPdfStatus summa_pdf_move_to(SummaPdfDoc* doc, double x, double y);
SummaPdfStatus summa_pdf_line_to(SummaPdfDoc* doc, double x, double y);
SummaPdfStatus
summa_pdf_curve_to(SummaPdfDoc* doc, double cx1, double cy1, double cx2, double cy2, double x, double y);
SummaPdfStatus summa_pdf_close_path(SummaPdfDoc* doc);
SummaPdfStatus summa_pdf_stroke(SummaPdfDoc* doc);
SummaPdfStatus summa_pdf_fill(SummaPdfDoc* doc);
SummaPdfStatus summa_pdf_fill_stroke(SummaPdfDoc* doc);

SummaPdfStatus summa_pdf_line(SummaPdfDoc* doc, double x1, double y1, double x2, double y2);
SummaPdfStatus summa_pdf_rect(SummaPdfDoc* doc, double x, double y, double w, double h, bool fill, bool stroke);
SummaPdfStatus summa_pdf_circle(SummaPdfDoc* doc, double cx, double cy, double radius, bool fill, bool stroke);
SummaPdfStatus
summa_pdf_polygon(SummaPdfDoc* doc, const double* xs, const double* ys, size_t n, bool fill, bool stroke);

/* ── Text, Images & Links ─────────────────────────────────────────────────── */

SummaPdfStatus summa_pdf_text(SummaPdfDoc* doc, SummaPdfFont font, double size, double x, double y, const char* text);
SummaPdfStatus summa_pdf_text_wrapped(SummaPdfDoc* doc,
                                      SummaPdfFont font,
                                      double       size,
                                      double       x,
                                      double       y,
                                      double       max_width,
                                      double       line_height,
                                      const char*  text,
                                      size_t*      out_lines);

SummaPdfStatus
summa_pdf_add_image_rgb(SummaPdfDoc* doc, uint32_t width, uint32_t height, const uint8_t* rgb, size_t* out_image_id);
SummaPdfStatus
summa_pdf_add_image_gray(SummaPdfDoc* doc, uint32_t width, uint32_t height, const uint8_t* gray, size_t* out_image_id);
SummaPdfStatus summa_pdf_draw_image(SummaPdfDoc* doc, size_t image_id, double x, double y, double w, double h);
SummaPdfStatus summa_pdf_add_link(SummaPdfDoc* doc, double x, double y, double w, double h, const char* uri);

/* ── Serialization ────────────────────────────────────────────────────────── */

SummaPdfStatus summa_pdf_write(const SummaPdfDoc* doc, SummaPdfBuffer* out);

#endif /* SUMMA_PDF_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_PDF_IMPLEMENTATION
#ifndef SUMMA_PDF_IMPLEMENTATION_ONCE
#define SUMMA_PDF_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* const SUMMA_PDF__FONT_NAMES[SUMMA_PDF_FONT_COUNT] = {
    "Helvetica",
    "Helvetica-Bold",
    "Helvetica-Oblique",
    "Helvetica-BoldOblique",
    "Times-Roman",
    "Times-Bold",
    "Times-Italic",
    "Times-BoldItalic",
    "Courier",
    "Courier-Bold",
    "Courier-Oblique",
    "Courier-BoldOblique",
    "Symbol",
    "ZapfDingbats",
};

const char* summa_pdf_status_str(SummaPdfStatus status) {
    switch (status) {
    case SUMMA_PDF_OK:
        return "ok";
    case SUMMA_PDF_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_PDF_ERR_ALLOC:
        return "out of memory";
    case SUMMA_PDF_ERR_NO_PAGE:
        return "document has no pages";
    case SUMMA_PDF_ERR_STATE:
        return "invalid document state";
    }
    return "unknown error";
}

const char* summa_pdf_font_name(SummaPdfFont font) {
    if ((int)font < 0 || font >= SUMMA_PDF_FONT_COUNT) {
        return "Helvetica";
    }
    return SUMMA_PDF__FONT_NAMES[font];
}

static unsigned char summa_pdf__lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool summa_pdf__ci_eq(const char* a, const char* b) {
    while (*a && *b) {
        if (summa_pdf__lower((unsigned char)*a) != summa_pdf__lower((unsigned char)*b)) {
            return false;
        }
        a += 1;
        b += 1;
    }
    return *a == '\0' && *b == '\0';
}

bool summa_pdf_font_from_name(const char* name, SummaPdfFont* out) {
    if (!name || !out) {
        return false;
    }
    for (int i = 0; i < (int)SUMMA_PDF_FONT_COUNT; ++i) {
        if (summa_pdf__ci_eq(name, SUMMA_PDF__FONT_NAMES[i])) {
            *out = (SummaPdfFont)i;
            return true;
        }
    }
    return false;
}

static bool summa_pdf__is_finite(double x) {
    return (x == x) && ((x - x) == 0.0);
}

static double summa_pdf__clamp01(double x) {
    if (x < 0.0) {
        return 0.0;
    }
    if (x > 1.0) {
        return 1.0;
    }
    return x;
}

static char* summa_pdf__dup_str(const char* s) {
    if (!s) {
        return nullptr;
    }
    size_t len  = strlen(s);
    char*  copy = (char*)malloc(len + 1u);
    if (!copy) {
        return nullptr;
    }
    memcpy(copy, s, len + 1u);
    return copy;
}

static bool summa_pdf__buf_reserve(SummaPdfBuffer* buf, size_t extra) {
    if (extra > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + extra + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 256u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* grown = (uint8_t*)realloc(buf->data, new_cap);
    if (!grown) {
        return false;
    }
    buf->data = grown;
    buf->cap  = new_cap;
    return true;
}

static bool summa_pdf__buf_push_b(SummaPdfBuffer* buf, uint8_t b) {
    if (!summa_pdf__buf_reserve(buf, 1u)) {
        return false;
    }
    buf->data[buf->len++] = b;
    buf->data[buf->len]   = 0u;
    return true;
}

static bool summa_pdf__buf_push_n(SummaPdfBuffer* buf, const void* data, size_t len) {
    if (!summa_pdf__buf_reserve(buf, len)) {
        return false;
    }
    if (len > 0u && data) {
        memcpy(buf->data + buf->len, data, len);
        buf->len += len;
    }
    buf->data[buf->len] = 0u;
    return true;
}

static bool summa_pdf__buf_push_s(SummaPdfBuffer* buf, const char* s) {
    return summa_pdf__buf_push_n(buf, s, strlen(s));
}

static bool summa_pdf__buf_push_num(SummaPdfBuffer* buf, double v) {
    if (v > -0.0005 && v < 0.0005) {
        v = 0.0;
    }
    char num[64];
    int  n = snprintf(num, sizeof(num), "%.3f", v);
    if (n <= 0 || (size_t)n >= sizeof(num)) {
        return false;
    }
    size_t len = (size_t)n;
    while (len > 0u && num[len - 1u] == '0') {
        len -= 1u;
    }
    if (len > 0u && num[len - 1u] == '.') {
        len -= 1u;
    }
    if (len == 0u) {
        num[0] = '0';
        len    = 1u;
    }
    return summa_pdf__buf_push_n(buf, num, len);
}

static bool summa_pdf__buf_push_escaped_str(SummaPdfBuffer* buf, const char* text, size_t len) {
    if (!summa_pdf__buf_push_b(buf, '(')) {
        return false;
    }
    const uint8_t* bytes = (const uint8_t*)text;
    size_t         i     = 0u;
    while (i < len) {
        uint8_t  b  = bytes[i];
        uint32_t cp = b;
        if (b < 0x80u) {
            i += 1u;
        } else if ((b & 0xe0u) == 0xc0u && i + 1u < len && (bytes[i + 1u] & 0xc0u) == 0x80u) {
            cp = (((uint32_t)(b & 0x1fu)) << 6u) | (uint32_t)(bytes[i + 1u] & 0x3fu);
            i += 2u;
        } else if ((b & 0xf0u) == 0xe0u && i + 2u < len && (bytes[i + 1u] & 0xc0u) == 0x80u &&
                   (bytes[i + 2u] & 0xc0u) == 0x80u) {
            cp = (((uint32_t)(b & 0x0fu)) << 12u) | (((uint32_t)(bytes[i + 1u] & 0x3fu)) << 6u) |
                 (uint32_t)(bytes[i + 2u] & 0x3fu);
            i += 3u;
        } else if ((b & 0xf8u) == 0xf0u && i + 3u < len && (bytes[i + 1u] & 0xc0u) == 0x80u &&
                   (bytes[i + 2u] & 0xc0u) == 0x80u && (bytes[i + 3u] & 0xc0u) == 0x80u) {
            cp = '?';
            i += 4u;
        } else {
            cp = '?';
            i += 1u;
        }

        uint8_t out_b = '?';
        if (cp <= 0xffu) {
            out_b = (uint8_t)cp;
        } else if (cp == 0x2013u) {
            out_b = 0x96u;
        } else if (cp == 0x2014u) {
            out_b = 0x97u;
        } else if (cp == 0x2018u) {
            out_b = 0x91u;
        } else if (cp == 0x2019u) {
            out_b = 0x92u;
        } else if (cp == 0x201cu) {
            out_b = 0x93u;
        } else if (cp == 0x201du) {
            out_b = 0x94u;
        } else if (cp == 0x2022u) {
            out_b = 0x95u;
        } else if (cp == 0x20acu) {
            out_b = 0x80u;
        }

        bool ok = true;
        if (out_b == '(' || out_b == ')' || out_b == '\\') {
            uint8_t seq[2] = {'\\', out_b};
            ok             = summa_pdf__buf_push_n(buf, seq, 2u);
        } else if (out_b == '\n') {
            ok = summa_pdf__buf_push_n(buf, "\\n", 2u);
        } else if (out_b == '\r') {
            ok = summa_pdf__buf_push_n(buf, "\\r", 2u);
        } else if (out_b == '\t') {
            ok = summa_pdf__buf_push_n(buf, "\\t", 2u);
        } else if (out_b == '\b') {
            ok = summa_pdf__buf_push_n(buf, "\\b", 2u);
        } else if (out_b == '\f') {
            ok = summa_pdf__buf_push_n(buf, "\\f", 2u);
        } else if (out_b < 0x20u || out_b >= 0x7fu) {
            char oct[8];
            snprintf(oct, sizeof(oct), "\\%03o", (unsigned)out_b);
            ok = summa_pdf__buf_push_n(buf, oct, 4u);
        } else {
            ok = summa_pdf__buf_push_b(buf, out_b);
        }
        if (!ok) {
            return false;
        }
    }
    return summa_pdf__buf_push_b(buf, ')');
}

void summa_pdf_buffer_free(SummaPdfBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaPdfBuffer){0};
}

static SummaPdfPage* summa_pdf__cur_page(SummaPdfDoc* doc) {
    if (!doc || doc->page_count == 0u || doc->cur_page >= doc->page_count) {
        return nullptr;
    }
    return &doc->pages[doc->cur_page];
}

/* ── Lifecycle & Pages ────────────────────────────────────────────────────── */

void summa_pdf_init(SummaPdfDoc* doc) {
    if (!doc) {
        return;
    }
    *doc = (SummaPdfDoc){0};
}

void summa_pdf_free(SummaPdfDoc* doc) {
    if (!doc) {
        return;
    }
    for (size_t i = 0u; i < doc->page_count; ++i) {
        SummaPdfPage* p = &doc->pages[i];
        summa_pdf_buffer_free(&p->stream);
        free(p->used_images);
        for (size_t l = 0u; l < p->link_count; ++l) {
            free(p->links[l].uri);
        }
        free(p->links);
    }
    free(doc->pages);
    for (size_t i = 0u; i < doc->image_count; ++i) {
        free(doc->images[i].pixels);
    }
    free(doc->images);
    free(doc->title);
    free(doc->author);
    free(doc->subject);
    free(doc->creator);
    *doc = (SummaPdfDoc){0};
}

SummaPdfStatus
summa_pdf_set_info(SummaPdfDoc* doc, const char* title, const char* author, const char* subject, const char* creator) {
    if (!doc) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    if (title) {
        char* c = summa_pdf__dup_str(title);
        if (!c) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        free(doc->title);
        doc->title = c;
    }
    if (author) {
        char* c = summa_pdf__dup_str(author);
        if (!c) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        free(doc->author);
        doc->author = c;
    }
    if (subject) {
        char* c = summa_pdf__dup_str(subject);
        if (!c) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        free(doc->subject);
        doc->subject = c;
    }
    if (creator) {
        char* c = summa_pdf__dup_str(creator);
        if (!c) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        free(doc->creator);
        doc->creator = c;
    }
    return SUMMA_PDF_OK;
}

SummaPdfStatus summa_pdf_add_page(SummaPdfDoc* doc, double width, double height, size_t* out_page_idx) {
    if (!doc || !summa_pdf__is_finite(width) || !summa_pdf__is_finite(height) || width <= 0.0 || height <= 0.0) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    if (doc->page_count == doc->page_cap) {
        size_t        new_cap = doc->page_cap == 0u ? 4u : doc->page_cap * 2u;
        SummaPdfPage* grown   = (SummaPdfPage*)realloc(doc->pages, new_cap * sizeof(SummaPdfPage));
        if (!grown) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        doc->pages    = grown;
        doc->page_cap = new_cap;
    }
    size_t idx      = doc->page_count++;
    doc->pages[idx] = (SummaPdfPage){.width = width, .height = height};
    doc->cur_page   = idx;
    if (out_page_idx) {
        *out_page_idx = idx;
    }
    return SUMMA_PDF_OK;
}

SummaPdfStatus summa_pdf_select_page(SummaPdfDoc* doc, size_t page_idx) {
    if (!doc || page_idx >= doc->page_count) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    doc->cur_page = page_idx;
    return SUMMA_PDF_OK;
}

/* ── Graphics State & Paths ───────────────────────────────────────────────── */

SummaPdfStatus summa_pdf_save(SummaPdfDoc* doc) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    return summa_pdf__buf_push_s(&p->stream, "q\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_restore(SummaPdfDoc* doc) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    return summa_pdf__buf_push_s(&p->stream, "Q\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

static SummaPdfStatus summa_pdf__rgb_op(SummaPdfDoc* doc, double r, double g, double b, const char* op) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(r) || !summa_pdf__is_finite(g) || !summa_pdf__is_finite(b)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    bool ok = summa_pdf__buf_push_num(&p->stream, summa_pdf__clamp01(r)) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, summa_pdf__clamp01(g)) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, summa_pdf__clamp01(b)) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_s(&p->stream, op) && summa_pdf__buf_push_b(&p->stream, '\n');
    return ok ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_set_fill_rgb(SummaPdfDoc* doc, double r, double g, double b) {
    return summa_pdf__rgb_op(doc, r, g, b, "rg");
}

SummaPdfStatus summa_pdf_set_stroke_rgb(SummaPdfDoc* doc, double r, double g, double b) {
    return summa_pdf__rgb_op(doc, r, g, b, "RG");
}

SummaPdfStatus summa_pdf_set_line_width(SummaPdfDoc* doc, double w) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(w) || w < 0.0) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    return (summa_pdf__buf_push_num(&p->stream, w) && summa_pdf__buf_push_s(&p->stream, " w\n")) ? SUMMA_PDF_OK
                                                                                                 : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_set_line_cap(SummaPdfDoc* doc, int cap) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (cap < 0 || cap > 2) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "%d J\n", cap);
    return summa_pdf__buf_push_s(&p->stream, cmd) ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_set_line_join(SummaPdfDoc* doc, int join) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (join < 0 || join > 2) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "%d j\n", join);
    return summa_pdf__buf_push_s(&p->stream, cmd) ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_set_dash(SummaPdfDoc* doc, double dash_len, double gap_len, double phase) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(dash_len) || !summa_pdf__is_finite(gap_len) || !summa_pdf__is_finite(phase) ||
        dash_len < 0.0 || gap_len < 0.0) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    if (dash_len == 0.0 && gap_len == 0.0) {
        return summa_pdf__buf_push_s(&p->stream, "[] 0 d\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
    }
    bool ok = summa_pdf__buf_push_b(&p->stream, '[') && summa_pdf__buf_push_num(&p->stream, dash_len) &&
              summa_pdf__buf_push_b(&p->stream, ' ') && summa_pdf__buf_push_num(&p->stream, gap_len) &&
              summa_pdf__buf_push_s(&p->stream, "] ") && summa_pdf__buf_push_num(&p->stream, phase) &&
              summa_pdf__buf_push_s(&p->stream, " d\n");
    return ok ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

static SummaPdfStatus summa_pdf__xy_op(SummaPdfDoc* doc, double x, double y, const char* op) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(x) || !summa_pdf__is_finite(y)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    bool ok = summa_pdf__buf_push_num(&p->stream, x) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, y) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_s(&p->stream, op) && summa_pdf__buf_push_b(&p->stream, '\n');
    return ok ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_move_to(SummaPdfDoc* doc, double x, double y) {
    return summa_pdf__xy_op(doc, x, y, "m");
}

SummaPdfStatus summa_pdf_line_to(SummaPdfDoc* doc, double x, double y) {
    return summa_pdf__xy_op(doc, x, y, "l");
}

SummaPdfStatus
summa_pdf_curve_to(SummaPdfDoc* doc, double cx1, double cy1, double cx2, double cy2, double x, double y) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(cx1) || !summa_pdf__is_finite(cy1) || !summa_pdf__is_finite(cx2) ||
        !summa_pdf__is_finite(cy2) || !summa_pdf__is_finite(x) || !summa_pdf__is_finite(y)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    bool ok = summa_pdf__buf_push_num(&p->stream, cx1) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, cy1) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, cx2) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, cy2) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, x) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, y) && summa_pdf__buf_push_s(&p->stream, " c\n");
    return ok ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_close_path(SummaPdfDoc* doc) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    return summa_pdf__buf_push_s(&p->stream, "h\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_stroke(SummaPdfDoc* doc) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    return summa_pdf__buf_push_s(&p->stream, "S\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_fill(SummaPdfDoc* doc) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    return summa_pdf__buf_push_s(&p->stream, "f\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_fill_stroke(SummaPdfDoc* doc) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    return summa_pdf__buf_push_s(&p->stream, "B\n") ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

static SummaPdfStatus summa_pdf__paint(SummaPdfDoc* doc, bool fill, bool stroke) {
    if (fill && stroke) {
        return summa_pdf_fill_stroke(doc);
    }
    if (fill) {
        return summa_pdf_fill(doc);
    }
    if (stroke) {
        return summa_pdf_stroke(doc);
    }
    return SUMMA_PDF_OK;
}

SummaPdfStatus summa_pdf_line(SummaPdfDoc* doc, double x1, double y1, double x2, double y2) {
    SummaPdfStatus st = summa_pdf_move_to(doc, x1, y1);
    if (st != SUMMA_PDF_OK) {
        return st;
    }
    st = summa_pdf_line_to(doc, x2, y2);
    if (st != SUMMA_PDF_OK) {
        return st;
    }
    return summa_pdf_stroke(doc);
}

SummaPdfStatus summa_pdf_rect(SummaPdfDoc* doc, double x, double y, double w, double h, bool fill, bool stroke) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(x) || !summa_pdf__is_finite(y) || !summa_pdf__is_finite(w) || !summa_pdf__is_finite(h)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    bool ok = summa_pdf__buf_push_num(&p->stream, x) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, y) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, w) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, h) && summa_pdf__buf_push_s(&p->stream, " re\n");
    if (!ok) {
        return SUMMA_PDF_ERR_ALLOC;
    }
    return summa_pdf__paint(doc, fill, stroke);
}

SummaPdfStatus summa_pdf_circle(SummaPdfDoc* doc, double cx, double cy, double radius, bool fill, bool stroke) {
    if (!summa_pdf__cur_page(doc)) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!summa_pdf__is_finite(cx) || !summa_pdf__is_finite(cy) || !summa_pdf__is_finite(radius) || radius < 0.0) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    static constexpr double KAPPA = 0.5522847498307936;
    double                  k     = radius * KAPPA;
    SummaPdfStatus          st;
    if ((st = summa_pdf_move_to(doc, cx + radius, cy)) != SUMMA_PDF_OK ||
        (st = summa_pdf_curve_to(doc, cx + radius, cy + k, cx + k, cy + radius, cx, cy + radius)) != SUMMA_PDF_OK ||
        (st = summa_pdf_curve_to(doc, cx - k, cy + radius, cx - radius, cy + k, cx - radius, cy)) != SUMMA_PDF_OK ||
        (st = summa_pdf_curve_to(doc, cx - radius, cy - k, cx - k, cy - radius, cx, cy - radius)) != SUMMA_PDF_OK ||
        (st = summa_pdf_curve_to(doc, cx + k, cy - radius, cx + radius, cy - k, cx + radius, cy)) != SUMMA_PDF_OK ||
        (st = summa_pdf_close_path(doc)) != SUMMA_PDF_OK) {
        return st;
    }
    return summa_pdf__paint(doc, fill, stroke);
}

SummaPdfStatus
summa_pdf_polygon(SummaPdfDoc* doc, const double* xs, const double* ys, size_t n, bool fill, bool stroke) {
    if (!summa_pdf__cur_page(doc)) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!xs || !ys || n < 2u) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    SummaPdfStatus st = summa_pdf_move_to(doc, xs[0], ys[0]);
    if (st != SUMMA_PDF_OK) {
        return st;
    }
    for (size_t i = 1u; i < n; ++i) {
        st = summa_pdf_line_to(doc, xs[i], ys[i]);
        if (st != SUMMA_PDF_OK) {
            return st;
        }
    }
    st = summa_pdf_close_path(doc);
    if (st != SUMMA_PDF_OK) {
        return st;
    }
    return summa_pdf__paint(doc, fill, stroke);
}

/* ── Text, Word Wrapping, Images & Links ──────────────────────────────────── */

static SummaPdfStatus
summa_pdf__text_n(SummaPdfDoc* doc, SummaPdfFont font, double size, double x, double y, const char* text, size_t len) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if ((int)font < 0 || font >= SUMMA_PDF_FONT_COUNT || !text || !summa_pdf__is_finite(size) || size <= 0.0 ||
        !summa_pdf__is_finite(x) || !summa_pdf__is_finite(y)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    uint32_t bit = 1u << (unsigned)font;
    p->used_fonts |= bit;
    doc->used_fonts |= bit;

    char ftag[32];
    snprintf(ftag, sizeof(ftag), "/F%d ", (int)font + 1);
    bool ok = summa_pdf__buf_push_s(&p->stream, "BT\n") && summa_pdf__buf_push_s(&p->stream, ftag) &&
              summa_pdf__buf_push_num(&p->stream, size) && summa_pdf__buf_push_s(&p->stream, " Tf\n1 0 0 1 ") &&
              summa_pdf__buf_push_num(&p->stream, x) && summa_pdf__buf_push_b(&p->stream, ' ') &&
              summa_pdf__buf_push_num(&p->stream, y) && summa_pdf__buf_push_s(&p->stream, " Tm\n") &&
              summa_pdf__buf_push_escaped_str(&p->stream, text, len) && summa_pdf__buf_push_s(&p->stream, " Tj\nET\n");
    return ok ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_text(SummaPdfDoc* doc, SummaPdfFont font, double size, double x, double y, const char* text) {
    if (!text) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    return summa_pdf__text_n(doc, font, size, x, y, text, strlen(text));
}

static double summa_pdf__char_width(SummaPdfFont font, double size, unsigned char c) {
    if (font >= SUMMA_PDF_FONT_COURIER && font <= SUMMA_PDF_FONT_COURIER_BOLD_OBLIQUE) {
        return 0.60 * size;
    }
    if (c == ' ') {
        return 0.28 * size;
    }
    if (c == 'i' || c == 'I' || c == 'l' || c == 'j' || c == '.' || c == ',' || c == ':' || c == ';' || c == '!' ||
        c == '\'' || c == '|') {
        return 0.30 * size;
    }
    if (c == 'm' || c == 'M' || c == 'w' || c == 'W' || c == '@' || c == '#' || c == '%') {
        return 0.80 * size;
    }
    if (c >= 'A' && c <= 'Z') {
        return 0.62 * size;
    }
    return 0.52 * size;
}

static double summa_pdf__measure_n(SummaPdfFont font, double size, const char* s, size_t len) {
    double w = 0.0;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if ((c & 0xc0u) == 0x80u) {
            continue;
        }
        w += summa_pdf__char_width(font, size, c);
    }
    return w;
}

SummaPdfStatus summa_pdf_text_wrapped(SummaPdfDoc* doc,
                                      SummaPdfFont font,
                                      double       size,
                                      double       x,
                                      double       y,
                                      double       max_width,
                                      double       line_height,
                                      const char*  text,
                                      size_t*      out_lines) {
    if (!summa_pdf__cur_page(doc)) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!text || !summa_pdf__is_finite(max_width) || max_width <= 0.0 || !summa_pdf__is_finite(line_height) ||
        line_height <= 0.0) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    size_t lines   = 0u;
    size_t total   = strlen(text);
    size_t pos     = 0u;
    double space_w = summa_pdf__char_width(font, size, ' ');

    while (pos <= total) {
        size_t para_end = pos;
        while (para_end < total && text[para_end] != '\n') {
            para_end += 1u;
        }
        size_t p = pos;
        if (p == para_end) {
            lines += 1u;
        }
        while (p < para_end) {
            while (p < para_end && text[p] == ' ') {
                p += 1u;
            }
            if (p >= para_end) {
                break;
            }
            size_t line_start = p;
            size_t line_end   = p;
            double cur_w      = 0.0;
            while (p < para_end) {
                size_t wstart = p;
                while (p < para_end && text[p] != ' ') {
                    p += 1u;
                }
                double ww = summa_pdf__measure_n(font, size, text + wstart, p - wstart);
                if (line_end == line_start) {
                    line_end = p;
                    cur_w    = ww;
                } else if (cur_w + space_w + ww <= max_width) {
                    line_end = p;
                    cur_w += space_w + ww;
                } else {
                    p = wstart;
                    break;
                }
                while (p < para_end && text[p] == ' ') {
                    p += 1u;
                }
            }
            SummaPdfStatus st = summa_pdf__text_n(
                doc, font, size, x, y - (double)lines * line_height, text + line_start, line_end - line_start);
            if (st != SUMMA_PDF_OK) {
                return st;
            }
            lines += 1u;
        }
        if (para_end == total) {
            break;
        }
        pos = para_end + 1u;
    }
    if (out_lines) {
        *out_lines = lines;
    }
    return SUMMA_PDF_OK;
}

static SummaPdfStatus summa_pdf__add_image_raw(
    SummaPdfDoc* doc, uint32_t width, uint32_t height, uint8_t components, const uint8_t* data, size_t* out_image_id) {
    if (!doc || !data || width == 0u || height == 0u || (components != 1u && components != 3u)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    size_t w = (size_t)width;
    size_t h = (size_t)height;
    if (h > SIZE_MAX / w || (size_t)components > SIZE_MAX / (w * h)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    size_t len = w * h * (size_t)components;
    if (doc->image_count == doc->image_cap) {
        size_t         new_cap = doc->image_cap == 0u ? 4u : doc->image_cap * 2u;
        SummaPdfImage* grown   = (SummaPdfImage*)realloc(doc->images, new_cap * sizeof(SummaPdfImage));
        if (!grown) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        doc->images    = grown;
        doc->image_cap = new_cap;
    }
    uint8_t* copy = (uint8_t*)malloc(len);
    if (!copy) {
        return SUMMA_PDF_ERR_ALLOC;
    }
    memcpy(copy, data, len);
    size_t id       = doc->image_count++;
    doc->images[id] = (SummaPdfImage){
        .width      = width,
        .height     = height,
        .components = components,
        .pixels     = copy,
        .pixel_len  = len,
    };
    if (out_image_id) {
        *out_image_id = id;
    }
    return SUMMA_PDF_OK;
}

SummaPdfStatus
summa_pdf_add_image_rgb(SummaPdfDoc* doc, uint32_t width, uint32_t height, const uint8_t* rgb, size_t* out_image_id) {
    return summa_pdf__add_image_raw(doc, width, height, 3u, rgb, out_image_id);
}

SummaPdfStatus summa_pdf_add_image_gray(
    SummaPdfDoc* doc, uint32_t width, uint32_t height, const uint8_t* gray, size_t* out_image_id) {
    return summa_pdf__add_image_raw(doc, width, height, 1u, gray, out_image_id);
}

SummaPdfStatus summa_pdf_draw_image(SummaPdfDoc* doc, size_t image_id, double x, double y, double w, double h) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (image_id >= doc->image_count || !summa_pdf__is_finite(x) || !summa_pdf__is_finite(y) ||
        !summa_pdf__is_finite(w) || !summa_pdf__is_finite(h) || w <= 0.0 || h <= 0.0) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    bool seen = false;
    for (size_t i = 0u; i < p->used_image_count; ++i) {
        if (p->used_images[i] == image_id) {
            seen = true;
            break;
        }
    }
    if (!seen) {
        if (p->used_image_count == p->used_image_cap) {
            size_t  new_cap = p->used_image_cap == 0u ? 4u : p->used_image_cap * 2u;
            size_t* grown   = (size_t*)realloc(p->used_images, new_cap * sizeof(size_t));
            if (!grown) {
                return SUMMA_PDF_ERR_ALLOC;
            }
            p->used_images    = grown;
            p->used_image_cap = new_cap;
        }
        p->used_images[p->used_image_count++] = image_id;
    }
    char tag[40];
    snprintf(tag, sizeof(tag), "/Im%zu Do\nQ\n", image_id);
    bool ok = summa_pdf__buf_push_s(&p->stream, "q\n") && summa_pdf__buf_push_num(&p->stream, w) &&
              summa_pdf__buf_push_s(&p->stream, " 0 0 ") && summa_pdf__buf_push_num(&p->stream, h) &&
              summa_pdf__buf_push_b(&p->stream, ' ') && summa_pdf__buf_push_num(&p->stream, x) &&
              summa_pdf__buf_push_b(&p->stream, ' ') && summa_pdf__buf_push_num(&p->stream, y) &&
              summa_pdf__buf_push_s(&p->stream, " cm\n") && summa_pdf__buf_push_s(&p->stream, tag);
    return ok ? SUMMA_PDF_OK : SUMMA_PDF_ERR_ALLOC;
}

SummaPdfStatus summa_pdf_add_link(SummaPdfDoc* doc, double x, double y, double w, double h, const char* uri) {
    SummaPdfPage* p = summa_pdf__cur_page(doc);
    if (!p) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    if (!uri || uri[0] == '\0' || !summa_pdf__is_finite(x) || !summa_pdf__is_finite(y) || !summa_pdf__is_finite(w) ||
        !summa_pdf__is_finite(h)) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    if (p->link_count == p->link_cap) {
        size_t        new_cap = p->link_cap == 0u ? 4u : p->link_cap * 2u;
        SummaPdfLink* grown   = (SummaPdfLink*)realloc(p->links, new_cap * sizeof(SummaPdfLink));
        if (!grown) {
            return SUMMA_PDF_ERR_ALLOC;
        }
        p->links    = grown;
        p->link_cap = new_cap;
    }
    char* copy = summa_pdf__dup_str(uri);
    if (!copy) {
        return SUMMA_PDF_ERR_ALLOC;
    }
    p->links[p->link_count++] = (SummaPdfLink){.x = x, .y = y, .w = w, .h = h, .uri = copy};
    return SUMMA_PDF_OK;
}

/* ── PDF 1.4 Writer ───────────────────────────────────────────────────────── */

static bool summa_pdf__begin_obj(SummaPdfBuffer* out, size_t* offsets, size_t obj_id) {
    offsets[obj_id] = out->len;
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "%zu 0 obj\n", obj_id);
    return summa_pdf__buf_push_s(out, hdr);
}

SummaPdfStatus summa_pdf_write(const SummaPdfDoc* doc, SummaPdfBuffer* out) {
    if (!doc || !out) {
        return SUMMA_PDF_ERR_INVALID_ARG;
    }
    if (doc->page_count == 0u) {
        return SUMMA_PDF_ERR_NO_PAGE;
    }
    *out = (SummaPdfBuffer){0};

    size_t font_obj_ids[SUMMA_PDF_FONT_COUNT] = {0};
    size_t next_id                            = 3u;
    for (int f = 0; f < (int)SUMMA_PDF_FONT_COUNT; ++f) {
        if ((doc->used_fonts & (1u << (unsigned)f)) != 0u) {
            font_obj_ids[f] = next_id++;
        }
    }
    size_t* img_obj_ids     = doc->image_count > 0u ? (size_t*)calloc(doc->image_count, sizeof(size_t)) : nullptr;
    size_t* content_obj_ids = (size_t*)calloc(doc->page_count, sizeof(size_t));
    size_t* page_obj_ids    = (size_t*)calloc(doc->page_count, sizeof(size_t));
    size_t* annot_base_ids  = (size_t*)calloc(doc->page_count, sizeof(size_t));
    if ((doc->image_count > 0u && !img_obj_ids) || !content_obj_ids || !page_obj_ids || !annot_base_ids) {
        free(img_obj_ids);
        free(content_obj_ids);
        free(page_obj_ids);
        free(annot_base_ids);
        return SUMMA_PDF_ERR_ALLOC;
    }
    for (size_t i = 0u; i < doc->image_count; ++i) {
        img_obj_ids[i] = next_id++;
    }
    for (size_t p = 0u; p < doc->page_count; ++p) {
        content_obj_ids[p] = next_id++;
        annot_base_ids[p]  = next_id;
        next_id += doc->pages[p].link_count;
        page_obj_ids[p] = next_id++;
    }
    bool   has_info    = (doc->title || doc->author || doc->subject || doc->creator);
    size_t info_obj_id = has_info ? next_id++ : 0u;
    size_t num_objs    = next_id - 1u;

    size_t* offsets = (size_t*)calloc(num_objs + 1u, sizeof(size_t));
    if (!offsets) {
        free(img_obj_ids);
        free(content_obj_ids);
        free(page_obj_ids);
        free(annot_base_ids);
        return SUMMA_PDF_ERR_ALLOC;
    }

    static const uint8_t HDR_BIN[] = "%PDF-1.4\n%\xe2\xe3\xcf\xd3\n";
    bool                 ok        = summa_pdf__buf_push_n(out, HDR_BIN, sizeof(HDR_BIN) - 1u);

    /* Object 1: Catalog */
    ok = ok && summa_pdf__begin_obj(out, offsets, 1u) &&
         summa_pdf__buf_push_s(out, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    /* Object 2: Pages */
    ok = ok && summa_pdf__begin_obj(out, offsets, 2u) && summa_pdf__buf_push_s(out, "<< /Type /Pages /Kids [");
    for (size_t p = 0u; p < doc->page_count && ok; ++p) {
        char ref[48];
        snprintf(ref, sizeof(ref), "%s%zu 0 R", p > 0u ? " " : "", page_obj_ids[p]);
        ok = summa_pdf__buf_push_s(out, ref);
    }
    char cnt[48];
    snprintf(cnt, sizeof(cnt), "] /Count %zu >>\nendobj\n", doc->page_count);
    ok = ok && summa_pdf__buf_push_s(out, cnt);

    /* Font objects */
    for (int f = 0; f < (int)SUMMA_PDF_FONT_COUNT && ok; ++f) {
        if (font_obj_ids[f] == 0u) {
            continue;
        }
        bool symbolic = (f == (int)SUMMA_PDF_FONT_SYMBOL || f == (int)SUMMA_PDF_FONT_ZAPF_DINGBATS);
        char fdict[160];
        snprintf(fdict,
                 sizeof(fdict),
                 "<< /Type /Font /Subtype /Type1 /BaseFont /%s%s >>\nendobj\n",
                 SUMMA_PDF__FONT_NAMES[f],
                 symbolic ? "" : " /Encoding /WinAnsiEncoding");
        ok = summa_pdf__begin_obj(out, offsets, font_obj_ids[f]) && summa_pdf__buf_push_s(out, fdict);
    }

    /* Image XObjects */
    for (size_t i = 0u; i < doc->image_count && ok; ++i) {
        const SummaPdfImage* img = &doc->images[i];
        char                 idict[200];
        snprintf(idict,
                 sizeof(idict),
                 "<< /Type /XObject /Subtype /Image /Width %u /Height %u /ColorSpace %s "
                 "/BitsPerComponent 8 /Length %zu >>\nstream\n",
                 (unsigned)img->width,
                 (unsigned)img->height,
                 img->components == 3u ? "/DeviceRGB" : "/DeviceGray",
                 img->pixel_len);
        ok = summa_pdf__begin_obj(out, offsets, img_obj_ids[i]) && summa_pdf__buf_push_s(out, idict) &&
             summa_pdf__buf_push_n(out, img->pixels, img->pixel_len) &&
             summa_pdf__buf_push_s(out, "\nendstream\nendobj\n");
    }

    /* Per-page content streams, link annotations, and page dictionaries */
    for (size_t p = 0u; p < doc->page_count && ok; ++p) {
        const SummaPdfPage* page = &doc->pages[p];
        char                clen[64];
        snprintf(clen, sizeof(clen), "<< /Length %zu >>\nstream\n", page->stream.len);
        ok = summa_pdf__begin_obj(out, offsets, content_obj_ids[p]) && summa_pdf__buf_push_s(out, clen) &&
             summa_pdf__buf_push_n(out, page->stream.data, page->stream.len) &&
             summa_pdf__buf_push_s(out, "endstream\nendobj\n");

        for (size_t l = 0u; l < page->link_count && ok; ++l) {
            const SummaPdfLink* lnk = &page->links[l];
            ok = summa_pdf__begin_obj(out, offsets, annot_base_ids[p] + l) &&
                 summa_pdf__buf_push_s(out, "<< /Type /Annot /Subtype /Link /Rect [") &&
                 summa_pdf__buf_push_num(out, lnk->x) && summa_pdf__buf_push_b(out, ' ') &&
                 summa_pdf__buf_push_num(out, lnk->y) && summa_pdf__buf_push_b(out, ' ') &&
                 summa_pdf__buf_push_num(out, lnk->x + lnk->w) && summa_pdf__buf_push_b(out, ' ') &&
                 summa_pdf__buf_push_num(out, lnk->y + lnk->h) &&
                 summa_pdf__buf_push_s(out, "] /Border [0 0 0] /A << /Type /Action /S /URI /URI ") &&
                 summa_pdf__buf_push_escaped_str(out, lnk->uri, strlen(lnk->uri)) &&
                 summa_pdf__buf_push_s(out, " >> >>\nendobj\n");
        }

        ok = ok && summa_pdf__begin_obj(out, offsets, page_obj_ids[p]) &&
             summa_pdf__buf_push_s(out, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ") &&
             summa_pdf__buf_push_num(out, page->width) && summa_pdf__buf_push_b(out, ' ') &&
             summa_pdf__buf_push_num(out, page->height) && summa_pdf__buf_push_s(out, "] /Resources <<");
        if (page->used_fonts != 0u) {
            ok = ok && summa_pdf__buf_push_s(out, " /Font <<");
            for (int f = 0; f < (int)SUMMA_PDF_FONT_COUNT && ok; ++f) {
                if ((page->used_fonts & (1u << (unsigned)f)) != 0u) {
                    char fref[48];
                    snprintf(fref, sizeof(fref), " /F%d %zu 0 R", f + 1, font_obj_ids[f]);
                    ok = summa_pdf__buf_push_s(out, fref);
                }
            }
            ok = ok && summa_pdf__buf_push_s(out, " >>");
        }
        if (page->used_image_count > 0u) {
            ok = ok && summa_pdf__buf_push_s(out, " /XObject <<");
            for (size_t i = 0u; i < page->used_image_count && ok; ++i) {
                size_t id = page->used_images[i];
                char   iref[48];
                snprintf(iref, sizeof(iref), " /Im%zu %zu 0 R", id, img_obj_ids[id]);
                ok = summa_pdf__buf_push_s(out, iref);
            }
            ok = ok && summa_pdf__buf_push_s(out, " >>");
        }
        char crefs[64];
        snprintf(crefs, sizeof(crefs), " >> /Contents %zu 0 R", content_obj_ids[p]);
        ok = ok && summa_pdf__buf_push_s(out, crefs);
        if (page->link_count > 0u) {
            ok = ok && summa_pdf__buf_push_s(out, " /Annots [");
            for (size_t l = 0u; l < page->link_count && ok; ++l) {
                char aref[48];
                snprintf(aref, sizeof(aref), "%s%zu 0 R", l > 0u ? " " : "", annot_base_ids[p] + l);
                ok = summa_pdf__buf_push_s(out, aref);
            }
            ok = ok && summa_pdf__buf_push_b(out, ']');
        }
        ok = ok && summa_pdf__buf_push_s(out, " >>\nendobj\n");
    }

    /* Optional /Info dictionary */
    if (has_info && ok) {
        ok = summa_pdf__begin_obj(out, offsets, info_obj_id) && summa_pdf__buf_push_s(out, "<<");
        if (doc->title) {
            ok = ok && summa_pdf__buf_push_s(out, " /Title ") &&
                 summa_pdf__buf_push_escaped_str(out, doc->title, strlen(doc->title));
        }
        if (doc->author) {
            ok = ok && summa_pdf__buf_push_s(out, " /Author ") &&
                 summa_pdf__buf_push_escaped_str(out, doc->author, strlen(doc->author));
        }
        if (doc->subject) {
            ok = ok && summa_pdf__buf_push_s(out, " /Subject ") &&
                 summa_pdf__buf_push_escaped_str(out, doc->subject, strlen(doc->subject));
        }
        if (doc->creator) {
            ok = ok && summa_pdf__buf_push_s(out, " /Creator ") &&
                 summa_pdf__buf_push_escaped_str(out, doc->creator, strlen(doc->creator));
        }
        ok = ok && summa_pdf__buf_push_s(out, " >>\nendobj\n");
    }

    /* Cross-reference table & trailer */
    size_t xref_offset = out->len;
    char   xhdr[64];
    snprintf(xhdr, sizeof(xhdr), "xref\n0 %zu\n0000000000 65535 f \n", num_objs + 1u);
    ok = ok && summa_pdf__buf_push_s(out, xhdr);
    for (size_t id = 1u; id <= num_objs && ok; ++id) {
        char entry[64];
        snprintf(entry, sizeof(entry), "%010zu 00000 n \n", offsets[id]);
        ok = summa_pdf__buf_push_n(out, entry, 20u);
    }
    char trailer[160];
    if (has_info) {
        snprintf(trailer,
                 sizeof(trailer),
                 "trailer\n<< /Size %zu /Root 1 0 R /Info %zu 0 R >>\nstartxref\n%zu\n%%%%EOF\n",
                 num_objs + 1u,
                 info_obj_id,
                 xref_offset);
    } else {
        snprintf(trailer,
                 sizeof(trailer),
                 "trailer\n<< /Size %zu /Root 1 0 R >>\nstartxref\n%zu\n%%%%EOF\n",
                 num_objs + 1u,
                 xref_offset);
    }
    ok = ok && summa_pdf__buf_push_s(out, trailer);

    free(offsets);
    free(img_obj_ids);
    free(content_obj_ids);
    free(page_obj_ids);
    free(annot_base_ids);
    if (!ok) {
        summa_pdf_buffer_free(out);
        return SUMMA_PDF_ERR_ALLOC;
    }
    return SUMMA_PDF_OK;
}

#endif /* SUMMA_PDF_IMPLEMENTATION_ONCE */
#endif /* SUMMA_PDF_IMPLEMENTATION */
