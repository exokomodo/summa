#include <komodo/km_dron_cli.h>
#include <string.h>
#include <summa/dron/dron.h>
#include <summa/dron/dron_scheme.h>

static const char* const USAGE = "Usage: komodo dron <in> [out]\n"
                                 "Converts a DRON file between text and binary. <in> can be either.\n"
                                 "  <out> ending in .dronb  is written as binary\n"
                                 "  any other <out>         is written as text, laid out for reading\n"
                                 "  no <out>                prints that text\n"
                                 "Comments in a text file are not carried over.\n"
                                 "Example: komodo dron world.dron world.dronb\n";

static int km_dron_cli_fail(FILE* err, const char* path, const SummaDronError* error, const char* hint) {
    char msg[1024];
    summa_dron_error_string(path, error, msg, sizeof(msg));
    fprintf(err, "komodo dron: %s\n%s\n", msg, hint);
    return 1;
}

static const char* km_dron_cli_read_hint(const SummaDronError* error) {
    if (error->code == SummaDronErrInvalidArg) {
        return "Check the path, and that the file can be read.";
    }
    if (error->line > 0u) {
        return "Fix the text there, then run this again.";
    }
    return "The file is damaged, or from a newer version of komodo. Use another copy, or convert it again from its "
           "text.";
}

int km_dron_cli(int argc, char* const* argv, FILE* out, FILE* err) {
    if (argc > 0 && (strcmp(argv[0], "--help") == 0 || strcmp(argv[0], "-h") == 0)) {
        fputs(USAGE, out);
        return 0;
    }
    if (argc < 1 || argc > 2) {
        fputs(USAGE, err);
        return 1;
    }
    for (int i = 0; i < argc; ++i) {
        if (argv[i][0] == '-') {
            fprintf(err, "komodo dron: unknown option %s\n%s", argv[i], USAGE);
            return 1;
        }
    }

    SummaDron      val   = summa_dron_make_nil();
    SummaDronError error = summa_dron_read_file(argv[0], &val);
    if (error.code != SummaDronOk) {
        return km_dron_cli_fail(err, argv[0], &error, km_dron_cli_read_hint(&error));
    }

    if (argc == 2) {
        const char* ext = strrchr(argv[1], '.');
        error           = summa_dron_write_file(
            argv[1], &val, ext && strcmp(ext, ".dronb") == 0 ? SUMMA_DRON_FILE_BINARY : SUMMA_DRON_FILE_PRETTY);
        summa_dron_free(&val);
        return error.code == SummaDronOk
                   ? 0
                   : km_dron_cli_fail(err, argv[1], &error, "Check that its folder exists and can be written to.");
    }

    SummaDronBytesResult text = summa_dron_format_text(&val, true);
    summa_dron_free(&val);
    if (!text.ok) {
        return km_dron_cli_fail(err, argv[0], &text.error, "Nothing was printed.");
    }
    const bool printed = fwrite(text.buffer.data, 1u, text.buffer.len, out) == text.buffer.len &&
                         fputc('\n', out) != EOF && fflush(out) == 0;
    summa_dron_buffer_free(&text.buffer);
    if (!printed) {
        fputs("komodo dron: the text could not be printed in full\nName an output file instead.\n", err);
        return 1;
    }
    return 0;
}
