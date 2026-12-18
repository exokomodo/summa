#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#define SUMMA_PNG_IMPLEMENTATION
#include <summa/png/png.h>

#define SUMMA_IMAGE_IMPLEMENTATION
#include <summa/image/image.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const uint32_t w = 32u;
    const uint32_t h = 32u;
    uint8_t        rgba[32u * 32u * 4u];
    for (uint32_t y = 0u; y < h; y++) {
        for (uint32_t x = 0u; x < w; x++) {
            size_t i    = ((size_t)y * w + x) * 4u;
            rgba[i + 0] = (uint8_t)(x * 8u);
            rgba[i + 1] = (uint8_t)(y * 8u);
            rgba[i + 2] = 180u;
            rgba[i + 3] = 255u;
        }
    }

    const SummaImageFormat fmts[5] = {
        SUMMA_IMAGE_FORMAT_PNG,
        SUMMA_IMAGE_FORMAT_QOI,
        SUMMA_IMAGE_FORMAT_BMP,
        SUMMA_IMAGE_FORMAT_TGA,
        SUMMA_IMAGE_FORMAT_PNM,
    };

    SummaImageDecodeOptions opts = summa_image_decode_options_default();
    opts.desired_channels        = 4u;

    for (size_t i = 0u; i < 5u; i++) {
        SummaImageEncodeResult enc = summa_image_encode(fmts[i], rgba, w, h, 4u);
        if (enc.error != SUMMA_IMAGE_OK) {
            fprintf(
                stderr, "encode %s failed: %s\n", summa_image_format_str(fmts[i]), summa_image_error_str(enc.error));
            summa_image_encode_result_free(&enc);
            return 1;
        }

        SummaImageFormat detected = summa_image_detect(enc.data, enc.len);
        SummaImage       dec      = summa_image_decode(enc.data, enc.len, &opts);
        if (dec.error != SUMMA_IMAGE_OK || detected != fmts[i] || memcmp(dec.pixels, rgba, sizeof(rgba)) != 0) {
            fprintf(
                stderr, "decode %s mismatch: %s\n", summa_image_format_str(fmts[i]), summa_image_error_str(dec.error));
            summa_image_free(&dec);
            summa_image_encode_result_free(&enc);
            return 1;
        }

        printf("%-4s encoded=%5zu bytes  detected=%-4s  %ux%ux%u OK\n",
               summa_image_format_str(fmts[i]),
               enc.len,
               summa_image_format_str(detected),
               dec.width,
               dec.height,
               dec.channels);

        summa_image_free(&dec);
        summa_image_encode_result_free(&enc);
    }

    return 0;
}
