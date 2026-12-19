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
#define SUMMA_MIME_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/mime/mime.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 5000;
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

    static const char CT[] = "text/html; charset=\"utf-8\"; boundary=abc123";
    static const char TXT[] =
        "Caf\xc3\xa9 = delicious! Line with enough characters to exercise quoted-printable encoding.";
    static const uint8_t BIN[] = {0x89u, 'P', 'N', 'G', 0x0du, 0x0au, 0x1au, 0x0au, 0x00u, 0x01u};

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        sink += strlen(summa_mime_from_extension("static/assets/bundle.woff2"));
    }
    printf("%-18s %8d iters  %8.2f ms\n", "mime-from-ext", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMimeMediaType mt = {0};
        if (summa_mime_parse_media_type(CT, sizeof(CT) - 1u, &mt) == SUMMA_MIME_OK) {
            sink += mt.param_count;
            summa_mime_media_type_free(&mt);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "mime-media-type", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMimeBuffer enc = {0};
        SummaMimeBuffer dec = {0};
        if (summa_mime_qp_encode((const uint8_t*)TXT, sizeof(TXT) - 1u, false, &enc) == SUMMA_MIME_OK &&
            summa_mime_qp_decode(enc.data, enc.len, false, &dec) == SUMMA_MIME_OK) {
            sink += dec.len;
        }
        summa_mime_buffer_free(&dec);
        summa_mime_buffer_free(&enc);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "mime-qp-codec", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaMimeMultipart mp;
    summa_mime_multipart_init(&mp);
    (void)summa_mime_multipart_add_field(&mp, "name", "summa", 5u);
    (void)summa_mime_multipart_add_file(&mp, "file", "a.png", "image/png", BIN, sizeof(BIN));
    SummaMimeBuffer wire = {0};
    (void)summa_mime_multipart_write(&mp, "bnd999", &wire);
    summa_mime_multipart_free(&mp);

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMimeMultipart parsed;
        if (summa_mime_multipart_parse(wire.data, wire.len, "bnd999", &parsed) == SUMMA_MIME_OK) {
            sink += parsed.count;
            summa_mime_multipart_free(&parsed);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "mime-multipart", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_mime_buffer_free(&wire);
    (void)sink;
    return 0;
}
