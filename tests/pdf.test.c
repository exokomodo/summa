#define SUMMA_PDF_IMPLEMENTATION
#include <summa/pdf/pdf.h>
#include <summa/pdf/pdf.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void destroy_doc(SummaPdfDoc doc) {
    summa_pdf_free(&doc);
}
#define SCOPED_DOC(var) SUMMA_TEST_SCOPED_VALUE(SummaPdfDoc, var, (SummaPdfDoc){0}, destroy_doc)

static void destroy_buf(SummaPdfBuffer buf) {
    summa_pdf_buffer_free(&buf);
}
#define SCOPED_BUF(var) SUMMA_TEST_SCOPED_VALUE(SummaPdfBuffer, var, (SummaPdfBuffer){0}, destroy_buf)

static const uint8_t* find_bytes(const uint8_t* hay, size_t hay_len, const char* needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0u || nlen > hay_len) {
        return nullptr;
    }
    for (size_t i = 0u; i + nlen <= hay_len; ++i) {
        if (memcmp(hay + i, needle, nlen) == 0) {
            return hay + i;
        }
    }
    return nullptr;
}

static bool verify_xref_offsets(const SummaPdfBuffer* pdf) {
    const uint8_t* base = pdf->data;
    const uint8_t* stxr = find_bytes(base, pdf->len, "\nstartxref\n");
    if (!stxr) {
        return false;
    }
    size_t xref_off = (size_t)strtoull((const char*)(stxr + 11), nullptr, 10);
    if (xref_off >= pdf->len || memcmp(base + xref_off, "xref\n0 ", 7u) != 0) {
        return false;
    }
    size_t count = (size_t)strtoull((const char*)(base + xref_off + 7), nullptr, 10);
    if (count < 4u) {
        return false;
    }
    const uint8_t* p = (const uint8_t*)memchr(base + xref_off + 7, '\n', pdf->len - (xref_off + 7));
    if (!p) {
        return false;
    }
    p += 1;
    if (p + 20 > base + pdf->len || memcmp(p, "0000000000 65535 f \n", 20u) != 0) {
        return false;
    }
    p += 20;
    for (size_t id = 1u; id < count; ++id) {
        char expected_hdr[32];
        snprintf(expected_hdr, sizeof(expected_hdr), "%zu 0 obj\n", id);
        if (p + 20 > base + pdf->len || p[10] != ' ' || memcmp(p + 11, "00000 n \n", 9u) != 0) {
            return false;
        }
        size_t off = (size_t)strtoull((const char*)p, nullptr, 10);
        if (off >= pdf->len || memcmp(base + off, expected_hdr, strlen(expected_hdr)) != 0) {
            return false;
        }
        p += 20;
    }
    return true;
}

void test_pdf_structure_and_xref(void) {
    SCOPED_DOC(doc) {
        summa_pdf_init(&doc);
        SUMMA_TEST_ASSERT(summa_pdf_set_info(&doc, "Demo (Title)", "Alice", "Testing", "summa") == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, SUMMA_PDF_A4_WIDTH, SUMMA_PDF_A4_HEIGHT, nullptr) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_text(&doc, SUMMA_PDF_FONT_HELVETICA_BOLD, 16.0, 72.0, 750.0, "Hello PDF") ==
                          SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, SUMMA_PDF_LETTER_WIDTH, SUMMA_PDF_LETTER_HEIGHT, nullptr) ==
                          SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_text(&doc, SUMMA_PDF_FONT_COURIER, 12.0, 72.0, 700.0, "Page 2") == SUMMA_PDF_OK);

        SCOPED_BUF(out) {
            SUMMA_TEST_ASSERT(summa_pdf_write(&doc, &out) == SUMMA_PDF_OK);
            SUMMA_TEST_ASSERT(out.len > 100u);
            SUMMA_TEST_ASSERT(memcmp(out.data, "%PDF-1.4\n", 9u) == 0);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, "/Count 2") != nullptr);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, "/Title (Demo \\(Title\\))") != nullptr);
            SUMMA_TEST_ASSERT(memcmp(out.data + out.len - 6u, "%%EOF\n", 6u) == 0);
            SUMMA_TEST_ASSERT(verify_xref_offsets(&out));
        }
    }
}

void test_pdf_vector_shapes_and_paths(void) {
    SCOPED_DOC(doc) {
        summa_pdf_init(&doc);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, 300.0, 300.0, nullptr) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_save(&doc) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_set_fill_rgb(&doc, 0.2, 0.5, 0.9) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_set_stroke_rgb(&doc, 0.0, 0.0, 0.0) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_set_line_width(&doc, 2.0) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_set_line_cap(&doc, 1) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_set_line_join(&doc, 1) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_set_dash(&doc, 4.0, 2.0, 0.0) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_line(&doc, 10.0, 10.0, 200.0, 10.0) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_rect(&doc, 20.0, 20.0, 60.0, 40.0, true, true) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_circle(&doc, 150.0, 150.0, 40.0, true, true) == SUMMA_PDF_OK);
        double xs[3] = {50.0, 90.0, 70.0};
        double ys[3] = {200.0, 200.0, 250.0};
        SUMMA_TEST_ASSERT(summa_pdf_polygon(&doc, xs, ys, 3u, true, false) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_restore(&doc) == SUMMA_PDF_OK);

        SCOPED_BUF(out) {
            SUMMA_TEST_ASSERT(summa_pdf_write(&doc, &out) == SUMMA_PDF_OK);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, " re\nB\n") != nullptr);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, " c\n") != nullptr);
            SUMMA_TEST_ASSERT(verify_xref_offsets(&out));
        }
    }
}

void test_pdf_fonts_wrapping_and_links(void) {
    SummaPdfFont f = SUMMA_PDF_FONT_HELVETICA;
    SUMMA_TEST_ASSERT(summa_pdf_font_from_name("times-bolditalic", &f) && f == SUMMA_PDF_FONT_TIMES_BOLD_ITALIC);
    SUMMA_TEST_ASSERT(!summa_pdf_font_from_name("Comic-Sans", &f));

    SCOPED_DOC(doc) {
        summa_pdf_init(&doc);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, SUMMA_PDF_LETTER_WIDTH, SUMMA_PDF_LETTER_HEIGHT, nullptr) ==
                          SUMMA_PDF_OK);
        size_t lines = 0u;
        SUMMA_TEST_ASSERT(
            summa_pdf_text_wrapped(&doc,
                                   SUMMA_PDF_FONT_HELVETICA,
                                   12.0,
                                   72.0,
                                   700.0,
                                   120.0,
                                   14.0,
                                   "Caf\xc3\xa9 menu with words that should wrap across lines\nNext line",
                                   &lines) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(lines >= 3u);
        SUMMA_TEST_ASSERT(summa_pdf_text(&doc, SUMMA_PDF_FONT_SYMBOL, 12.0, 72.0, 600.0, "abc") == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_add_link(&doc, 72.0, 580.0, 100.0, 16.0, "https://example.com") == SUMMA_PDF_OK);

        SCOPED_BUF(out) {
            SUMMA_TEST_ASSERT(summa_pdf_write(&doc, &out) == SUMMA_PDF_OK);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, "/Subtype /Link") != nullptr);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, "(https://example.com)") != nullptr);
            SUMMA_TEST_ASSERT(strstr((const char*)out.data, "\\351") != nullptr); /* Latin-1 é = 0xE9 = octal 351 */
            SUMMA_TEST_ASSERT(verify_xref_offsets(&out));
        }
    }
}

void test_pdf_images_rgb_and_gray(void) {
    static const uint8_t RGB[12] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 0};
    static const uint8_t GRAY[4] = {0, 85, 170, 255};
    SCOPED_DOC(doc) {
        summa_pdf_init(&doc);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, 400.0, 400.0, nullptr) == SUMMA_PDF_OK);
        size_t id1 = 0u, id2 = 0u;
        SUMMA_TEST_ASSERT(summa_pdf_add_image_rgb(&doc, 2u, 2u, RGB, &id1) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_add_image_gray(&doc, 2u, 2u, GRAY, &id2) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_draw_image(&doc, id1, 20.0, 20.0, 100.0, 100.0) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_draw_image(&doc, id1, 140.0, 20.0, 50.0, 50.0) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_draw_image(&doc, id2, 20.0, 140.0, 80.0, 80.0) == SUMMA_PDF_OK);

        SCOPED_BUF(out) {
            SUMMA_TEST_ASSERT(summa_pdf_write(&doc, &out) == SUMMA_PDF_OK);
            SUMMA_TEST_ASSERT(find_bytes(out.data, out.len, "/ColorSpace /DeviceRGB") != nullptr);
            SUMMA_TEST_ASSERT(find_bytes(out.data, out.len, "/ColorSpace /DeviceGray") != nullptr);
            SUMMA_TEST_ASSERT(verify_xref_offsets(&out));
        }
    }
}

void test_pdf_errors_and_edge_cases(void) {
    SCOPED_DOC(doc) {
        summa_pdf_init(&doc);
        SCOPED_BUF(out) {
            SUMMA_TEST_ASSERT(summa_pdf_write(&doc, &out) == SUMMA_PDF_ERR_NO_PAGE);
        }
        SUMMA_TEST_ASSERT(summa_pdf_text(&doc, SUMMA_PDF_FONT_HELVETICA, 12.0, 0.0, 0.0, "x") ==
                          SUMMA_PDF_ERR_NO_PAGE);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, 0.0, 100.0, nullptr) == SUMMA_PDF_ERR_INVALID_ARG);
        SUMMA_TEST_ASSERT(summa_pdf_add_page(&doc, 100.0, 100.0, nullptr) == SUMMA_PDF_OK);
        SUMMA_TEST_ASSERT(summa_pdf_select_page(&doc, 5u) == SUMMA_PDF_ERR_INVALID_ARG);
        size_t img = 0u;
        SUMMA_TEST_ASSERT(summa_pdf_add_image_rgb(&doc, 0u, 2u, (const uint8_t*)"x", &img) ==
                          SUMMA_PDF_ERR_INVALID_ARG);
        SUMMA_TEST_ASSERT(summa_pdf_draw_image(&doc, 99u, 0.0, 0.0, 10.0, 10.0) == SUMMA_PDF_ERR_INVALID_ARG);
        SUMMA_TEST_ASSERT(strcmp(summa_pdf_status_str(SUMMA_PDF_OK), "ok") == 0);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("pdf", argc, argv);
    SUMMA_TEST_RUN(test_pdf_structure_and_xref);
    SUMMA_TEST_RUN(test_pdf_vector_shapes_and_paths);
    SUMMA_TEST_RUN(test_pdf_fonts_wrapping_and_links);
    SUMMA_TEST_RUN(test_pdf_images_rgb_and_gray);
    SUMMA_TEST_RUN(test_pdf_errors_and_edge_cases);
    return summa_test_end();
}
