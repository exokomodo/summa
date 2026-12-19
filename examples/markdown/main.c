#define SUMMA_MARKDOWN_IMPLEMENTATION
#include <summa/markdown/markdown.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char* doc = "# summa/markdown\n"
                      "\n"
                      "Zero-dep **CommonMark** + *GFM* parser with ~~unsafe~~ safe HTML5 & ANSI output.\n"
                      "\n"
                      "- [x] Two-pass reference links\n"
                      "- [x] Pipe tables with alignment\n"
                      "\n"
                      "| Feature | Status |\n"
                      "| :--- | ---: |\n"
                      "| HTML5 | ready |\n"
                      "| ANSI | ready |\n";

    SummaMdBuffer html = {0};
    SummaMdBuffer ansi = {0};
    if (summa_md_to_html(doc, strlen(doc), nullptr, nullptr, &html) != SUMMA_MD_OK ||
        summa_md_to_ansi(doc, strlen(doc), nullptr, nullptr, &ansi) != SUMMA_MD_OK) {
        summa_md_buffer_free(&html);
        summa_md_buffer_free(&ansi);
        fprintf(stderr, "markdown render failed\n");
        return 1;
    }

    printf("=== HTML ===\n%s\n=== ANSI ===\n%s", html.data, ansi.data);
    summa_md_buffer_free(&html);
    summa_md_buffer_free(&ansi);
    return 0;
}
