/* Benchmark for bred's highlighting: the built-in C mode, as bred/lisp/modes/c.scm defines it, on generated C. */

#include <bred/bred_editor.h>
#include <bred/bred_highlight.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char* const SOURCE[] = {
    "#include <stdio.h>",
    "",
    "/* Copies at most `cap` bytes, counting what it",
    " * leaves out. The caller owns both buffers. */",
    "static size_t copy_some(char* dest, const char* src, size_t cap) {",
    "    size_t       done = 0u;",
    "    const size_t len  = strlen(src);",
    "    for (size_t i = 0u; i < len && i + 1u < cap; i++) {",
    "        dest[i] = src[i] == '\\t' ? ' ' : src[i]; // tabs become spaces",
    "        done++;",
    "    }",
    "    if (done < len) {",
    "        fprintf(stderr, \"left out %zu of \\\"%s\\\"\\n\", len - done, src);",
    "        return 0x10u + (len - done) * 3;",
    "    }",
    "    dest[done] = 0;",
    "    return done;",
    "}",
};

static double now_ms(void) {
    struct timespec t = {0};
    (void)timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1000000.0;
}

static char* make_source(size_t lines) {
    enum {
        KINDS = sizeof(SOURCE) / sizeof(SOURCE[0])
    };
    size_t size = 1u;
    for (size_t i = 0u; i < lines; i++)
        size += strlen(SOURCE[i % KINDS]) + 1u;
    char* const text = malloc(size);
    size_t      at   = 0u;
    for (size_t i = 0u; text && i < lines; i++) {
        const size_t len = strlen(SOURCE[i % KINDS]);
        memcpy(text + at, SOURCE[i % KINDS], len);
        at += len;
        text[at++] = '\n';
    }
    if (text)
        text[at] = '\0';
    return text;
}

typedef struct {
    double full_ms;
    double edit_ms;    /* one character typed in the middle */
    double comment_ms; /* a comment opened near the top; comments nest, so it swallows the rest */
} Times;

/* The best of `runs`. */
static Times measure(BredBuffer* buf, int runs) {
    const size_t last = buf->line_count - 1u;
    const size_t mid  = buf->line_count / 2u;
    Times        best = {1e18, 1e18, 1e18};
    for (int i = 0; i < runs; i++) {
        bred_syntax_cache_free(&buf->syntax_cache);
        double start = now_ms();
        bred_syntax_cache_prepare(buf, last);
        double ms    = now_ms() - start;
        best.full_ms = ms < best.full_ms ? ms : best.full_ms;

        (void)bred_buffer_replace_range(buf, mid, 0u, mid, 0u, " ", 1u, false);
        start = now_ms();
        bred_syntax_cache_prepare(buf, last);
        ms           = now_ms() - start;
        best.edit_ms = ms < best.edit_ms ? ms : best.edit_ms;
        (void)bred_buffer_delete_range(buf, mid, 0u, mid, 1u, false);

        (void)bred_buffer_replace_range(buf, 4u, 0u, 4u, 0u, "/*", 2u, false);
        start = now_ms();
        bred_syntax_cache_prepare(buf, last);
        ms              = now_ms() - start;
        best.comment_ms = ms < best.comment_ms ? ms : best.comment_ms;
        (void)bred_buffer_delete_range(buf, 4u, 0u, 4u, 2u, false);
        bred_syntax_cache_prepare(buf, last);
    }
    return best;
}

static void report(const char* name, Times t, size_t bytes) {
    printf("%-10s full %8.1f ms %7.1f MB/s   edit %7.4f ms   open comment %7.4f ms\n",
           name,
           t.full_ms,
           (double)bytes / 1000.0 / t.full_ms,
           t.edit_ms,
           t.comment_ms);
}

static int run(BredEditor* ed, size_t lines, int runs) {
    if (!bred_mode_highlighter(&ed->modes, BRED_MODE_C)) {
        fprintf(stderr,
                "the C mode has no highlighter: bred/lisp/modes/c.scm did not load (%s); run it with bazel run, or "
                "from the repository root\n",
                ed->echo);
        return 1;
    }
    char*      text = make_source(lines);
    BredBuffer buf  = {0};
    if (!text || !bred_buffer_init(&buf, "bench.c") || !bred_buffer_set_text(&buf, text)) {
        fprintf(stderr, "setup failed: out of memory\n");
        free(text);
        bred_buffer_free(&buf);
        return 1;
    }
    const size_t bytes = strlen(text);
    free(text);
    buf.modes = &ed->modes;
    buf.mode  = BRED_MODE_C;
    printf("%zu lines, %zu bytes, best of %d\n", lines, bytes, runs);
    report("C mode", measure(&buf, runs), bytes);
    bred_buffer_free(&buf);
    return 0;
}

int main(int argc, char** argv) {
    size_t lines = 100000u;
    int    runs  = 5;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--lines") == 0 && i + 1 < argc) {
            lines = (size_t)strtoull(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--runs") == 0 && i + 1 < argc) {
            runs = atoi(argv[++i]);
        } else {
            const bool help = strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0;
            fprintf(
                help ? stdout : stderr,
                "Usage: %s [--lines N] [--runs N] [--help]\n"
                "Highlights N lines of C (default 100000) with bred's built-in C mode from bred/lisp/modes/c.scm.\n",
                argv[0]);
            return help ? 0 : 2;
        }
    }
    if (lines < 20u || runs < 1) {
        fprintf(stderr, "--lines must be at least 20 and --runs at least 1\n");
        return 2;
    }
    KmEngine* const       eng    = calloc(1u, sizeof(*eng));
    BredEditor* const     ed     = calloc(1u, sizeof(*ed));
    const BredInitOptions opts   = {.no_init = true};
    int                   status = 1;
    if (eng && ed && km_engine_init(eng, 800u, 600u, 1u)) {
        if (bred_editor_init_with_options(ed, eng, &opts)) {
            status = run(ed, lines, runs);
            bred_editor_free(ed);
        }
        km_engine_free(eng);
    }
    free(ed);
    free(eng);
    return status;
}
