#include <komodo/km_dron.h>
#include <string.h>
#include <summa/dron/dron.h>

static void print_usage(FILE* f) {
    fprintf(f,
            "Usage: komodo dron <in> [out]\n"
            "Converts DRON between text and binary. The input's content decides how it is read.\n"
            "  out ending in .dron    Write text\n"
            "  out ending in .dronb   Write binary\n"
            "  no out                 Print text\n"
            "Text output is reformatted, and comments are dropped.\n");
}

static int fail(FILE* err, const char* path, const SummaDronError* e) {
    char text[192];
    summa_dron_error_describe(e, text, sizeof(text));
    fprintf(err, "komodo dron: %s: %s\n", path, text);
    return 1;
}

static int print_text(const char* path, const SummaDron* val, FILE* out, FILE* err) {
    const SummaDronError names = summa_dron_check_names(val);
    if (names.code != SummaDronOk)
        return fail(err, path, &names);
    SummaDronBytesResult text = summa_dron_format_text(val, true);
    if (!text.ok)
        return fail(err, path, &text.error);
    const bool ok = fwrite(text.buffer.data, 1, text.buffer.len, out) == text.buffer.len && fputc('\n', out) != EOF &&
                    fflush(out) == 0;
    summa_dron_buffer_free(&text.buffer);
    if (!ok)
        fprintf(err, "komodo dron: cannot write the output\n");
    return ok ? 0 : 1;
}

int km_dron_command(int argc, const char* const* argv, FILE* out, FILE* err) {
    for (int i = 0; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(out);
            return 0;
        }
    }
    if (argc < 1 || argc > 2) {
        print_usage(err);
        return 1;
    }
    SummaDronResult in = summa_dron_read_file(argv[0]);
    if (!in.ok)
        return fail(err, argv[0], &in.error);
    int code = 0;
    if (argc == 1) {
        code = print_text(argv[0], &in.value, out, err);
    } else {
        SummaDronError e = {};
        if (!summa_dron_write_file(argv[1], &in.value, &e))
            code = fail(err, argv[1], &e);
    }
    summa_dron_free(&in.value);
    return code;
}
