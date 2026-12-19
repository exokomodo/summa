#define SUMMA_PDF_IMPLEMENTATION
#include <summa/pdf/pdf.h>

#include <stdio.h>

int main(void) {
    SummaPdfDoc doc;
    summa_pdf_init(&doc);
    (void)summa_pdf_set_info(&doc, "Summa PDF Demo", "summa", "Example", "summa/pdf");

    (void)summa_pdf_add_page(&doc, SUMMA_PDF_LETTER_WIDTH, SUMMA_PDF_LETTER_HEIGHT, nullptr);
    (void)summa_pdf_set_fill_rgb(&doc, 0.12, 0.36, 0.68);
    (void)summa_pdf_rect(&doc, 72.0, 700.0, 468.0, 36.0, true, false);
    (void)summa_pdf_set_fill_rgb(&doc, 1.0, 1.0, 1.0);
    (void)summa_pdf_text(&doc, SUMMA_PDF_FONT_HELVETICA_BOLD, 16.0, 84.0, 713.0, "Summa PDF 1.4 Writer");

    (void)summa_pdf_set_fill_rgb(&doc, 0.90, 0.35, 0.25);
    (void)summa_pdf_set_stroke_rgb(&doc, 0.1, 0.1, 0.1);
    (void)summa_pdf_circle(&doc, 120.0, 620.0, 36.0, true, true);
    (void)summa_pdf_add_link(&doc, 72.0, 540.0, 220.0, 16.0, "https://github.com/exokomodo/summa");

    static const uint8_t SWATCH[12] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 220, 0};
    size_t               img_id     = 0u;
    if (summa_pdf_add_image_rgb(&doc, 2u, 2u, SWATCH, &img_id) == SUMMA_PDF_OK) {
        (void)summa_pdf_draw_image(&doc, img_id, 200.0, 584.0, 72.0, 72.0);
    }

    (void)summa_pdf_add_page(&doc, SUMMA_PDF_A4_WIDTH, SUMMA_PDF_A4_HEIGHT, nullptr);
    (void)summa_pdf_set_fill_rgb(&doc, 0.0, 0.0, 0.0);
    (void)summa_pdf_text(&doc, SUMMA_PDF_FONT_COURIER, 12.0, 72.0, 760.0, "Page 2 (A4)");

    SummaPdfBuffer out = {0};
    if (summa_pdf_write(&doc, &out) != SUMMA_PDF_OK) {
        summa_pdf_free(&doc);
        return 1;
    }
    printf("pdf pages=%zu bytes=%zu\n", doc.page_count, out.len);
    summa_pdf_buffer_free(&out);
    summa_pdf_free(&doc);
    return 0;
}
