#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#define SUMMA_PNG_IMPLEMENTATION
#include <summa/png/png.h>

#define SUMMA_IMAGE_IMPLEMENTATION
#include <summa/image/image.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(struct timespec a, struct timespec b) {
    return (double)(b.tv_sec - a.tv_sec) * 1000.0 + (double)(b.tv_nsec - a.tv_nsec) / 1.0e6;
}

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 100;
    for (int i = 1; i < argc; i++) {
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

    const uint32_t w   = 256u;
    const uint32_t h   = 256u;
    size_t         sz  = (size_t)w * (size_t)h * 4u;
    uint8_t*       buf = (uint8_t*)malloc(sz);
    if (!buf) {
        fprintf(stderr, "error: out of memory\n");
        return 1;
    }
    for (uint32_t y = 0u; y < h; y++) {
        for (uint32_t x = 0u; x < w; x++) {
            size_t idx    = ((size_t)y * w + x) * 4u;
            buf[idx + 0u] = (uint8_t)((x ^ y) & 0xF0u);
            buf[idx + 1u] = (uint8_t)(y);
            buf[idx + 2u] = (uint8_t)(x);
            buf[idx + 3u] = 255u;
        }
    }

    const SummaImageFormat fmts[5] = {
        SUMMA_IMAGE_FORMAT_PNG,
        SUMMA_IMAGE_FORMAT_QOI,
        SUMMA_IMAGE_FORMAT_BMP,
        SUMMA_IMAGE_FORMAT_TGA,
        SUMMA_IMAGE_FORMAT_PNM,
    };

    uint8_t sink = 0u;
    for (int f = 0; f < 5; f++) {
        SummaImageEncodeResult sample = summa_image_encode(fmts[f], buf, w, h, 4u);
        if (sample.error != SUMMA_IMAGE_OK) {
            summa_image_encode_result_free(&sample);
            free(buf);
            fprintf(stderr, "encode failed\n");
            return 1;
        }

        struct timespec t0, t1;
        timespec_get(&t0, TIME_UTC);
        for (int it = 0; it < iterations; it++) {
            SummaImageEncodeResult enc = summa_image_encode(fmts[f], buf, w, h, 4u);
            sink ^= enc.data ? enc.data[0] : 0u;
            summa_image_encode_result_free(&enc);
        }
        timespec_get(&t1, TIME_UTC);
        double enc_ms = elapsed_ms(t0, t1);

        timespec_get(&t0, TIME_UTC);
        for (int it = 0; it < iterations; it++) {
            SummaImage dec = summa_image_decode(sample.data, sample.len, nullptr);
            sink ^= dec.pixels ? dec.pixels[0] : 0u;
            summa_image_free(&dec);
        }
        timespec_get(&t1, TIME_UTC);
        double dec_ms = elapsed_ms(t0, t1);

        printf("%-6s %6d iters  enc %8.2f ms (%6zu B)  dec %8.2f ms\n",
               summa_image_format_str(fmts[f]),
               iterations,
               enc_ms,
               sample.len,
               dec_ms);
        summa_image_encode_result_free(&sample);
    }

    if (sink == 0xAAu) {
        fprintf(stderr, "sink\n");
    }
    free(buf);
    return 0;
}
