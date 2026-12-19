#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_MARKDOWN_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/markdown/markdown.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 1000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    static const char DOC[] = "# Summa Markdown\n"
                              "\n"
                              "Fast *zero-dependency* **CommonMark** and ~~legacy~~ GFM parser with [links][ref].\n"
                              "\n"
                              "- [x] Headings & TOC\n"
                              "- [x] Tables & alignment\n"
                              "- [ ] More extensions\n"
                              "\n"
                              "| Column | Value | Align |\n"
                              "| :--- | :---: | ---: |\n"
                              "| alpha | 42 | `ok` |\n"
                              "| beta | 99 | `fast` |\n"
                              "\n"
                              "```c\n"
                              "SummaMdBuffer html = {0};\n"
                              "summa_md_to_html(src, len, nullptr, nullptr, &html);\n"
                              "```\n"
                              "\n"
                              "[ref]: https://github.com/exokomodo/summa \"Summa\"\n";

    size_t       dlen = strlen(DOC);
    SummaMdNode* base = nullptr;
    (void)summa_md_parse(DOC, dlen, nullptr, &base);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMdNode* doc = nullptr;
        if (summa_md_parse(DOC, dlen, nullptr, &doc) == SUMMA_MD_OK) {
            sink += doc->child_count;
            summa_md_node_free(doc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "md-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMdBuffer buf = {0};
        if (summa_md_render_html(base, nullptr, &buf) == SUMMA_MD_OK) {
            sink += buf.len;
            summa_md_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "md-render-html", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMdBuffer buf = {0};
        if (summa_md_render_ansi(base, nullptr, &buf) == SUMMA_MD_OK) {
            sink += buf.len;
            summa_md_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "md-render-ansi", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMdToc toc = {0};
        if (summa_md_extract_toc(base, &toc) == SUMMA_MD_OK) {
            sink += toc.count;
            summa_md_toc_free(&toc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "md-extract-toc", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_md_node_free(base);
    (void)sink;
    return 0;
}
