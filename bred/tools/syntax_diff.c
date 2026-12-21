/* syntax_diff — compares a built-in C tokenizer with a Scheme highlighter, byte by byte.
 *
 * Temporary: it helps port the built-in tokenizers to bred/lisp/modes, and goes away with them (issue #371). */

#include <bred/bred_editor.h>
#include <bred/bred_highlight.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char LEGEND[] = ".ckbtsnopr"; /* indexed by BredTokKind */

static void usage(FILE* out) {
    fprintf(
        out,
        "usage: syntax_diff [--lisp-dir DIR] --load FILE.scm --mode NAME [--max N] [--quiet] [--time] SRC...\n"
        "\n"
        "Loads FILE.scm (bred/define-mode!, bred/define-highlighter! ...) into a headless editor, then highlights\n"
        "each SRC with both the built-in tokenizer of mode NAME and the highlighter NAME has in the registry.\n"
        "\n"
        "  --lisp-dir DIR  Scheme runtime directory (default: the editor's)\n"
        "  --load FILE     Scheme file to evaluate first; read at run time\n"
        "  --mode NAME     a built-in mode name, such as Rust\n"
        "  --max N         differing lines to print per file (default 20)\n"
        "  --quiet         print only the per-file summary\n"
        "  --time          print the milliseconds each engine took\n"
        "\n"
        "Legend: . default  c comment  k keyword  b builtin  t type  s string  n number  o constant  p preproc\n"
        "        r operator  ? any other face\n"
        "Exit: 0 no differences, 1 differences, 2 usage or load error.\n");
}

static char* read_file(const char* path, size_t* len) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    char*  buf = nullptr;
    size_t cap = 0, n = 0, got = 0;
    do {
        if (n + 4096u + 1u > cap) {
            cap        = (cap ? cap * 2u : 8192u) + 4096u;
            char* next = realloc(buf, cap);
            if (!next) {
                free(buf);
                fclose(f);
                return nullptr;
            }
            buf = next;
        }
        got = fread(buf + n, 1u, 4096u, f);
        n += got;
    } while (got > 0u);
    const bool ok = !ferror(f);
    fclose(f);
    if (!ok) {
        free(buf);
        return nullptr;
    }
    buf[n] = '\0';
    *len   = n;
    return buf;
}

static double now_ms(void) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

/* One char per byte of the line. */
static void render(const BredSpanList* spans, size_t len, char* out) {
    memset(out, '.', len);
    out[len] = '\0';
    for (size_t i = 0; i < spans->count; ++i) {
        const BredTokenSpan* s = &spans->items[i];
        const char           c = s->kind < sizeof(LEGEND) - 1u ? LEGEND[s->kind] : '?';
        for (size_t b = s->start; b < s->start + s->len && b < len; ++b)
            out[b] = c;
    }
}

typedef struct {
    BredMajorMode    builtin;
    BredHighlighter* hl;
    size_t           max;
    bool             quiet;
    double           tok_ms;
    double           hl_ms;
} Diff;

/* Returns whether the file had differences; -1 when it cannot be read. */
static int diff_file(Diff* d, const char* path) {
    size_t len  = 0;
    char*  text = read_file(path, &len);
    if (!text) {
        fprintf(stderr, "syntax_diff: cannot read %s\n", path);
        return -1;
    }
    BredSpanList tok_spans = {0}, hl_spans = {0};
    BredLexState tok_state = {0}, hl_state = {0};
    char*        a     = malloc(len + 1u);
    char*        b     = malloc(len + 1u);
    size_t       lines = 0, differ = 0, shown = 0;
    for (char* line = text; a && b && line <= text + len; ++lines) {
        char*        nl = memchr(line, '\n', (size_t)(text + len - line));
        const size_t n  = nl ? (size_t)(nl - line) : (size_t)(text + len - line);
        if (!nl && n == 0u && lines > 0u)
            break; /* the file ends with a newline */
        line[n]   = '\0';
        double t0 = now_ms();
        bred_syntax_tokenize_line(d->builtin, line, n, &tok_state, &tok_spans);
        double t1 = now_ms();
        bred_highlighter_line(d->hl, line, n, &hl_state, &hl_spans);
        double t2 = now_ms();
        d->tok_ms += t1 - t0;
        d->hl_ms += t2 - t1;
        render(&tok_spans, n, a);
        render(&hl_spans, n, b);
        if (memcmp(a, b, n) != 0) {
            differ++;
            if (!d->quiet && shown++ < d->max)
                printf("%s:%zu: %s\n  C:   %s\n  scm: %s\n", path, lines + 1u, line, a, b);
        }
        line += n + 1u;
    }
    printf("%s: %zu/%zu lines differ\n", path, differ, lines);
    bred_span_list_free(&tok_spans);
    bred_span_list_free(&hl_spans);
    free(a);
    free(b);
    free(text);
    return differ > 0u;
}

int main(int argc, char** argv) {
    const char* lisp_dir = nullptr;
    const char* load     = nullptr;
    const char* mode     = nullptr;
    Diff        d        = {.max = 20u};
    bool        timed    = false;
    int         first    = argc;
    for (int i = 1; i < argc; ++i) {
        const char* arg  = argv[i];
        const bool  more = i + 1 < argc;
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(arg, "--lisp-dir") == 0 && more) {
            lisp_dir = argv[++i];
        } else if (strcmp(arg, "--load") == 0 && more) {
            load = argv[++i];
        } else if (strcmp(arg, "--mode") == 0 && more) {
            mode = argv[++i];
        } else if (strcmp(arg, "--max") == 0 && more) {
            d.max = (size_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(arg, "--quiet") == 0) {
            d.quiet = true;
        } else if (strcmp(arg, "--time") == 0) {
            timed = true;
        } else if (arg[0] == '-' && arg[1] == '-') {
            fprintf(stderr, "syntax_diff: unknown option or missing value: %s\n\n", arg);
            usage(stderr);
            return 2;
        } else {
            first = i;
            break;
        }
    }
    if (!load || !mode || first >= argc) {
        usage(stderr);
        return 2;
    }
    if (!bred_mode_from_name(mode, &d.builtin) || d.builtin >= BRED_MODE_BUILTIN_COUNT) {
        fprintf(stderr, "syntax_diff: %s is not a built-in mode; see --help for how modes are named\n", mode);
        return 2;
    }
    size_t src_len = 0;
    char*  src     = read_file(load, &src_len);
    if (!src) {
        fprintf(stderr, "syntax_diff: cannot read %s\n", load);
        return 2;
    }
    char* expr = malloc(src_len + 16u);
    if (!expr) {
        free(src);
        return 2;
    }
    snprintf(expr, src_len + 16u, "(begin\n%s\n)", src);
    free(src);

    static KmEngine       eng;
    static BredEditor     ed;
    static char           out[8192];
    const BredInitOptions opts = {.no_init = true, .lisp_dir = lisp_dir};
    if (!km_engine_init(&eng, 800u, 600u, 1u) || !bred_editor_init_with_options(&ed, &eng, &opts)) {
        fprintf(stderr, "syntax_diff: cannot set up an editor\n");
        free(expr);
        return 2;
    }
    int           status = 2;
    BredMajorMode index  = BRED_MODE_NONE;
    if (!bred_editor_eval_cstr(&ed, expr, out, sizeof(out))) {
        fprintf(stderr, "syntax_diff: %s: %s\n", load, out);
    } else if (!bred_mode_find(&ed.modes, mode, &index) || !(d.hl = bred_mode_highlighter(&ed.modes, index))) {
        fprintf(stderr,
                "syntax_diff: %s defines no highlighter for %s; add (bred/define-highlighter! \"%s\" ...)\n",
                load,
                mode,
                mode);
    } else {
        status = 0;
        for (int i = first; i < argc; ++i) {
            const int r = diff_file(&d, argv[i]);
            status      = r < 0 ? 2 : (r > 0 && status == 0 ? 1 : status);
        }
        if (timed)
            printf("time: C %.2f ms, scm %.2f ms\n", d.tok_ms, d.hl_ms);
    }
    free(expr);
    bred_editor_free(&ed);
    km_engine_free(&eng);
    return status;
}
