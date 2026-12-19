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
#define SUMMA_TEMPLATE_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/template/template.h>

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

    static const char TPL_SRC[] = "<html><body><h1>{{title}}</h1><ul>\n"
                                  "{{#items}}\n"
                                  "  <li>{{@index}}: {{name | upper}} ({{desc}})</li>\n"
                                  "{{/items}}\n"
                                  "</ul></body></html>\n";

    size_t        tlen = strlen(TPL_SRC);
    SummaTplValue root = summa_tpl_map();
    (void)summa_tpl_map_set_cstr(&root, "title", summa_tpl_cstr("Summa <Template>"));
    SummaTplValue items = summa_tpl_list();
    for (int k = 0; k < 5; ++k) {
        SummaTplValue row = summa_tpl_map();
        char          nbuf[16];
        snprintf(nbuf, sizeof(nbuf), "item-%d", k);
        (void)summa_tpl_map_set_cstr(&row, "name", summa_tpl_cstr(nbuf));
        (void)summa_tpl_map_set_cstr(&row, "desc", summa_tpl_cstr("fast & safe"));
        (void)summa_tpl_list_push(&items, row);
    }
    (void)summa_tpl_map_set_cstr(&root, "items", items);

    SummaTpl* compiled = nullptr;
    (void)summa_tpl_compile(TPL_SRC, tlen, nullptr, &compiled, nullptr);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTpl* t = nullptr;
        if (summa_tpl_compile(TPL_SRC, tlen, nullptr, &t, nullptr) == SUMMA_TPL_OK) {
            sink += (t != nullptr);
            summa_tpl_free(t);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tpl-compile", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTplBuffer buf = {0};
        if (summa_tpl_render(compiled, &root, nullptr, &buf, nullptr) == SUMMA_TPL_OK) {
            sink += buf.len;
            summa_tpl_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tpl-render", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTplBuffer buf = {0};
        if (summa_tpl_render_str(TPL_SRC, tlen, &root, nullptr, nullptr, &buf, nullptr) == SUMMA_TPL_OK) {
            sink += buf.len;
            summa_tpl_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tpl-render-str", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_tpl_free(compiled);
    summa_tpl_value_free(&root);
    (void)sink;
    return 0;
}
