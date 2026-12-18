#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#define SUMMA_PNG_IMPLEMENTATION
#include <summa/png/png.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    enum {
        W  = 64u,
        H  = 64u,
        CH = 4u
    };
    uint8_t pixels[W * H * CH];

    for (uint32_t y = 0u; y < H; ++y) {
        for (uint32_t x = 0u; x < W; ++x) {
            size_t off      = ((size_t)y * W + x) * CH;
            bool   checker  = (((x / 8u) + (y / 8u)) & 1u) != 0u;
            pixels[off + 0] = (uint8_t)(x * 4u);
            pixels[off + 1] = (uint8_t)(y * 4u);
            pixels[off + 2] = checker ? 220u : 60u;
            pixels[off + 3] = 255u;
        }
    }

    SummaPngEncodeOptions eopts = summa_png_encode_options_default();
    SummaPngEncodeResult  enc   = summa_png_encode(pixels, W, H, CH, &eopts);
    if (enc.error != SUMMA_PNG_OK) {
        fprintf(stderr, "encode failed: %s\n", summa_png_error_str(enc.error));
        summa_png_encode_result_free(&enc);
        return 1;
    }

    SummaPngInfo  info = {0};
    SummaPngError ierr = summa_png_info(enc.data, enc.len, &info);
    if (ierr != SUMMA_PNG_OK) {
        fprintf(stderr, "info failed: %s\n", summa_png_error_str(ierr));
        summa_png_encode_result_free(&enc);
        return 1;
    }

    SummaPngImage dec = summa_png_decode(enc.data, enc.len, nullptr);
    bool exact = (dec.error == SUMMA_PNG_OK && dec.width == W && dec.height == H && dec.channels == CH && dec.pixels &&
                  memcmp(dec.pixels, pixels, sizeof(pixels)) == 0);

    printf("Encoded %ux%u RGBA PNG: %zu bytes (from %zu raw bytes, channels=%u, exact=%s)\n",
           info.width,
           info.height,
           enc.len,
           sizeof(pixels),
           info.native_channels,
           exact ? "true" : "false");

    summa_png_image_free(&dec);
    summa_png_encode_result_free(&enc);
    return exact ? 0 : 1;
}
