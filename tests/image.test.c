#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#define SUMMA_PNG_IMPLEMENTATION
#include <summa/png/png.h>

#define SUMMA_IMAGE_IMPLEMENTATION
#include <summa/image/image.h>
#include <summa/image/image.h> /* verify single-impl and include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void free_img(SummaImage img) {
    summa_image_free(&img);
}

static void free_enc(SummaImageEncodeResult res) {
    summa_image_encode_result_free(&res);
}

#define SCOPED_IMG(var, init) SUMMA_TEST_SCOPED_VALUE(SummaImage, var, init, free_img)
#define SCOPED_ENC(var, init) SUMMA_TEST_SCOPED_VALUE(SummaImageEncodeResult, var, init, free_enc)

static void fill_pattern_rgba(uint8_t* dst, uint32_t w, uint32_t h) {
    for (uint32_t y = 0u; y < h; y++) {
        for (uint32_t x = 0u; x < w; x++) {
            size_t i = ((size_t)y * w + x) * 4u;
            /* Mix flat runs (y < 2) and varying pixels (diffs, luma, collisions) */
            if (y == 0u) {
                dst[i + 0u] = 40u;
                dst[i + 1u] = 120u;
                dst[i + 2u] = 200u;
                dst[i + 3u] = 255u;
            } else {
                dst[i + 0u] = (uint8_t)((x * 19u + y * 37u) & 0xFFu);
                dst[i + 1u] = (uint8_t)((x * 11u + y * 53u) & 0xFFu);
                dst[i + 2u] = (uint8_t)((x * 7u + y * 97u) & 0xFFu);
                dst[i + 3u] = (uint8_t)(((x + y) & 1u) ? 255u : 180u);
            }
        }
    }
}

void test_image_png_qoi_roundtrip(void) {
    uint8_t rgba[17u * 13u * 4u];
    fill_pattern_rgba(rgba, 17u, 13u);

    uint8_t rgb[17u * 13u * 3u];
    for (size_t p = 0u; p < 17u * 13u; p++) {
        rgb[p * 3u + 0u] = rgba[p * 4u + 0u];
        rgb[p * 3u + 1u] = rgba[p * 4u + 1u];
        rgb[p * 3u + 2u] = rgba[p * 4u + 2u];
    }

    const SummaImageFormat fmts[2] = {SUMMA_IMAGE_FORMAT_PNG, SUMMA_IMAGE_FORMAT_QOI};
    for (size_t f = 0u; f < 2u; f++) {
        SCOPED_ENC(enc4, summa_image_encode(fmts[f], rgba, 17u, 13u, 4u)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, enc4.error);
            SUMMA_TEST_ASSERT_EQ(fmts[f], summa_image_detect(enc4.data, enc4.len));

            SummaImageInfo info = {0};
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, summa_image_info(enc4.data, enc4.len, &info));
            SUMMA_TEST_ASSERT_EQ(17u, info.width);
            SUMMA_TEST_ASSERT_EQ(13u, info.height);
            SUMMA_TEST_ASSERT_EQ(4u, info.channels);
            SUMMA_TEST_ASSERT_EQ(fmts[f], info.format);

            SCOPED_IMG(dec4, summa_image_decode(enc4.data, enc4.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, dec4.error);
                SUMMA_TEST_ASSERT_EQ(17u, dec4.width);
                SUMMA_TEST_ASSERT_EQ(13u, dec4.height);
                SUMMA_TEST_ASSERT_EQ(4u, dec4.channels);
                SUMMA_TEST_ASSERT(memcmp(dec4.pixels, rgba, sizeof(rgba)) == 0);
            }

            /* Convert RGBA -> RGB during decode */
            SummaImageDecodeOptions o3 = summa_image_decode_options_default();
            o3.desired_channels        = 3u;
            SCOPED_IMG(dec3, summa_image_decode(enc4.data, enc4.len, &o3)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, dec3.error);
                SUMMA_TEST_ASSERT_EQ(3u, dec3.channels);
                SUMMA_TEST_ASSERT(memcmp(dec3.pixels, rgb, sizeof(rgb)) == 0);
            }

            /* Convert RGBA -> Gray + GrayAlpha */
            SummaImageDecodeOptions o1 = summa_image_decode_options_default();
            o1.desired_channels        = 1u;
            SCOPED_IMG(dec1, summa_image_decode(enc4.data, enc4.len, &o1)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, dec1.error);
                SUMMA_TEST_ASSERT_EQ(1u, dec1.channels);
                uint8_t exp0 = (uint8_t)((77u * rgba[0] + 150u * rgba[1] + 29u * rgba[2]) >> 8u);
                SUMMA_TEST_ASSERT_EQ(exp0, dec1.pixels[0]);
            }
        }

        /* Encode 1-channel & 2-channel inputs through QOI/PNG cleanly */
        uint8_t gray[8u * 4u];
        for (size_t i = 0u; i < sizeof(gray); i++) {
            gray[i] = (uint8_t)(i * 7u);
        }
        SCOPED_ENC(enc1, summa_image_encode(fmts[f], gray, 8u, 4u, 1u)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, enc1.error);
            SummaImageDecodeOptions o1 = summa_image_decode_options_default();
            o1.desired_channels        = 1u;
            SCOPED_IMG(dec_g, summa_image_decode(enc1.data, enc1.len, &o1)) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, dec_g.error);
                if (fmts[f] == SUMMA_IMAGE_FORMAT_PNG) {
                    SUMMA_TEST_ASSERT(memcmp(dec_g.pixels, gray, sizeof(gray)) == 0);
                } else {
                    /* Exact for identical R=G=B channels under (77+150+29)/256 == 1 */
                    SUMMA_TEST_ASSERT(memcmp(dec_g.pixels, gray, sizeof(gray)) == 0);
                }
            }
        }
    }

    /* Long run (> 62 pixels) in QOI */
    uint8_t flat[10u * 10u * 4u];
    for (size_t p = 0u; p < 100u; p++) {
        flat[p * 4u + 0u] = 12u;
        flat[p * 4u + 1u] = 34u;
        flat[p * 4u + 2u] = 56u;
        flat[p * 4u + 3u] = 255u;
    }
    SCOPED_ENC(qflat, summa_image_encode(SUMMA_IMAGE_FORMAT_QOI, flat, 10u, 10u, 4u)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, qflat.error);
        SUMMA_TEST_ASSERT(qflat.len < 64u);
        SCOPED_IMG(dflat, summa_image_decode(qflat.data, qflat.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, dflat.error);
            SUMMA_TEST_ASSERT(memcmp(dflat.pixels, flat, sizeof(flat)) == 0);
        }
    }
}

void test_image_bmp_variants(void) {
    /* Odd width (5x3) exercises 4-byte row padding in 24-bit BMP and 32-bit BMP */
    uint8_t pat4[5u * 3u * 4u];
    fill_pattern_rgba(pat4, 5u, 3u);
    uint8_t pat3[5u * 3u * 3u];
    for (size_t p = 0u; p < 15u; p++) {
        pat3[p * 3u + 0u] = pat4[p * 4u + 0u];
        pat3[p * 3u + 1u] = pat4[p * 4u + 1u];
        pat3[p * 3u + 2u] = pat4[p * 4u + 2u];
    }

    SCOPED_ENC(b24, summa_image_encode(SUMMA_IMAGE_FORMAT_BMP, pat3, 5u, 3u, 3u)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, b24.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_FORMAT_BMP, summa_image_detect(b24.data, b24.len));
        SCOPED_IMG(d24, summa_image_decode(b24.data, b24.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d24.error);
            SUMMA_TEST_ASSERT_EQ(3u, d24.channels);
            SUMMA_TEST_ASSERT(memcmp(d24.pixels, pat3, sizeof(pat3)) == 0);
        }
    }

    SCOPED_ENC(b32, summa_image_encode(SUMMA_IMAGE_FORMAT_BMP, pat4, 5u, 3u, 4u)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, b32.error);
        SCOPED_IMG(d32, summa_image_decode(b32.data, b32.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d32.error);
            SUMMA_TEST_ASSERT_EQ(4u, d32.channels);
            SUMMA_TEST_ASSERT(memcmp(d32.pixels, pat4, sizeof(pat4)) == 0);
        }
    }

    /* Top-down (height = -2) 32-bit BI_RGB BMP with all-zero alpha -> promoted to 255 */
    uint8_t td_bmp[54u + 2u * 2u * 4u] = {0};
    td_bmp[0]                          = 'B';
    td_bmp[1]                          = 'M';
    td_bmp[2]                          = sizeof(td_bmp);
    td_bmp[10]                         = 54u;
    td_bmp[14]                         = 40u;
    td_bmp[18]                         = 2u; /* width */
    td_bmp[22]                         = 0xFEu;
    td_bmp[23]                         = 0xFFu;
    td_bmp[24]                         = 0xFFu;
    td_bmp[25]                         = 0xFFu; /* height = -2 */
    td_bmp[26]                         = 1u;
    td_bmp[28]                         = 32u;
    /* Top-left pixel BGRX = (10, 20, 30, 0) */
    td_bmp[54] = 10u;
    td_bmp[55] = 20u;
    td_bmp[56] = 30u;
    td_bmp[57] = 0u;
    SCOPED_IMG(d_td, summa_image_decode(td_bmp, sizeof(td_bmp), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d_td.error);
        SUMMA_TEST_ASSERT_EQ(2u, d_td.width);
        SUMMA_TEST_ASSERT_EQ(2u, d_td.height);
        SUMMA_TEST_ASSERT_EQ(30u, d_td.pixels[0]);
        SUMMA_TEST_ASSERT_EQ(20u, d_td.pixels[1]);
        SUMMA_TEST_ASSERT_EQ(10u, d_td.pixels[2]);
        SUMMA_TEST_ASSERT_EQ(255u, d_td.pixels[3]);
    }

    /* 16-bit BI_BITFIELDS 5-6-5 top-down 2x1 BMP (row 4 bytes) */
    uint8_t bf_bmp[66u + 4u] = {0};
    bf_bmp[0]                = 'B';
    bf_bmp[1]                = 'M';
    bf_bmp[2]                = sizeof(bf_bmp);
    bf_bmp[10]               = 66u;
    bf_bmp[14]               = 40u;
    bf_bmp[18]               = 2u;
    bf_bmp[22]               = 0xFFu;
    bf_bmp[23]               = 0xFFu;
    bf_bmp[24]               = 0xFFu;
    bf_bmp[25]               = 0xFFu; /* -1 */
    bf_bmp[26]               = 1u;
    bf_bmp[28]               = 16u;
    bf_bmp[30]               = 3u; /* BI_BITFIELDS */
    /* R=0xF800, G=0x07E0, B=0x001F */
    bf_bmp[54] = 0x00u;
    bf_bmp[55] = 0xF8u;
    bf_bmp[59] = 0x07u;
    bf_bmp[58] = 0xE0u;
    bf_bmp[62] = 0x1Fu;
    /* Pixel 0 pure red (0xF800), pixel 1 pure green (0x07E0) */
    bf_bmp[66] = 0x00u;
    bf_bmp[67] = 0xF8u;
    bf_bmp[68] = 0xE0u;
    bf_bmp[69] = 0x07u;
    SCOPED_IMG(d_bf, summa_image_decode(bf_bmp, sizeof(bf_bmp), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d_bf.error);
        SUMMA_TEST_ASSERT_EQ(255u, d_bf.pixels[0]);
        SUMMA_TEST_ASSERT_EQ(0u, d_bf.pixels[1]);
        SUMMA_TEST_ASSERT_EQ(0u, d_bf.pixels[2]);
        SUMMA_TEST_ASSERT_EQ(0u, d_bf.pixels[3]);
        SUMMA_TEST_ASSERT_EQ(255u, d_bf.pixels[4]);
        SUMMA_TEST_ASSERT_EQ(0u, d_bf.pixels[5]);
    }

    /* 8-bit paletted 2x1 BMP (bottom-up) */
    uint8_t pal_bmp[54u + 8u + 4u] = {0};
    pal_bmp[0]                     = 'B';
    pal_bmp[1]                     = 'M';
    pal_bmp[2]                     = sizeof(pal_bmp);
    pal_bmp[10]                    = 62u;
    pal_bmp[14]                    = 40u;
    pal_bmp[18]                    = 2u;
    pal_bmp[22]                    = 1u;
    pal_bmp[26]                    = 1u;
    pal_bmp[28]                    = 8u;
    pal_bmp[46]                    = 2u; /* clrUsed = 2 */
    /* Palette: [0] BGR(1,2,3), [1] BGR(10,20,30) */
    pal_bmp[54] = 1u;
    pal_bmp[55] = 2u;
    pal_bmp[56] = 3u;
    pal_bmp[58] = 10u;
    pal_bmp[59] = 20u;
    pal_bmp[60] = 30u;
    pal_bmp[62] = 1u;
    pal_bmp[63] = 0u;
    SCOPED_IMG(d_pal, summa_image_decode(pal_bmp, sizeof(pal_bmp), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d_pal.error);
        SUMMA_TEST_ASSERT_EQ(30u, d_pal.pixels[0]);
        SUMMA_TEST_ASSERT_EQ(20u, d_pal.pixels[1]);
        SUMMA_TEST_ASSERT_EQ(10u, d_pal.pixels[2]);
        SUMMA_TEST_ASSERT_EQ(3u, d_pal.pixels[3]);
    }
}

void test_image_tga_variants(void) {
    /* RLE encode + decode round-trip on 1ch gray, 3ch RGB, and 4ch RGBA */
    uint8_t rgba[9u * 7u * 4u];
    fill_pattern_rgba(rgba, 9u, 7u);
    uint8_t gray[9u * 7u];
    for (size_t i = 0u; i < 63u; i++) {
        gray[i] = (uint8_t)((i < 20u) ? 99u : i * 3u);
    }

    SCOPED_ENC(tga4, summa_image_encode(SUMMA_IMAGE_FORMAT_TGA, rgba, 9u, 7u, 4u)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, tga4.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_FORMAT_TGA, summa_image_detect(tga4.data, tga4.len));
        SCOPED_IMG(d4, summa_image_decode(tga4.data, tga4.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d4.error);
            SUMMA_TEST_ASSERT_EQ(4u, d4.channels);
            SUMMA_TEST_ASSERT(memcmp(d4.pixels, rgba, sizeof(rgba)) == 0);
        }
    }

    SCOPED_ENC(tga1, summa_image_encode(SUMMA_IMAGE_FORMAT_TGA, gray, 9u, 7u, 1u)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, tga1.error);
        SCOPED_IMG(d1, summa_image_decode(tga1.data, tga1.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, d1.error);
            SUMMA_TEST_ASSERT_EQ(1u, d1.channels);
            SUMMA_TEST_ASSERT(memcmp(d1.pixels, gray, sizeof(gray)) == 0);
        }
    }

    /* Synthetic colormapped TGA (type 1, bottom-up + right-to-left origin 0x10) */
    uint8_t ctga[18u + 6u + 4u] = {0};
    ctga[1]                     = 1u;    /* cmap_type */
    ctga[2]                     = 1u;    /* uncompressed cmap */
    ctga[5]                     = 2u;    /* cmap_len */
    ctga[7]                     = 24u;   /* cmap_bpp */
    ctga[12]                    = 2u;    /* w=2 */
    ctga[14]                    = 2u;    /* h=2 */
    ctga[16]                    = 8u;    /* 8-bit indices */
    ctga[17]                    = 0x10u; /* bottom-up, right-to-left */
    /* cmap [0]=(10,20,30) BGR -> RGB(30,20,10); [1]=(1,2,3) -> RGB(3,2,1) */
    ctga[18] = 10u;
    ctga[19] = 20u;
    ctga[20] = 30u;
    ctga[21] = 1u;
    ctga[22] = 2u;
    ctga[23] = 3u;
    /* Pixel indices bottom-row R-to-L then top-row R-to-L: [0]=0 goes bottom-right, [2]=1 goes top-right, [3]=0 goes
     * top-left */
    ctga[24] = 0u;
    ctga[25] = 0u;
    ctga[26] = 1u;
    ctga[27] = 0u;
    SCOPED_IMG(dc, summa_image_decode(ctga, sizeof(ctga), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, dc.error);
        SUMMA_TEST_ASSERT_EQ(30u, dc.pixels[0]); /* top-left is idx 0 */
        SUMMA_TEST_ASSERT_EQ(3u, dc.pixels[3]);  /* top-right is idx 1 */
    }
}

void test_image_pnm_and_file_io(void) {
    /* Binary P6 with first pixel byte == 0x20 (space) and 0x0A (\n) to verify strict 1-whitespace header handling */
    const uint8_t p6_raw[2u * 3u] = {0x20u, 0x0Au, 0x0Du, 255u, 128u, 0u};
    SCOPED_ENC(p6_enc, summa_image_encode(SUMMA_IMAGE_FORMAT_PNM, p6_raw, 2u, 1u, 3u)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, p6_enc.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_FORMAT_PNM, summa_image_detect(p6_enc.data, p6_enc.len));
        SCOPED_IMG(p6_dec, summa_image_decode(p6_enc.data, p6_enc.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, p6_dec.error);
            SUMMA_TEST_ASSERT(memcmp(p6_dec.pixels, p6_raw, sizeof(p6_raw)) == 0);
        }
    }

    const char* p2_txt = "P2\n# comment\n2 2\n# maxval\n15\n0 5 10 15\n";
    SCOPED_IMG(p2_dec, summa_image_decode((const uint8_t*)p2_txt, strlen(p2_txt), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, p2_dec.error);
        SUMMA_TEST_ASSERT_EQ(2u, p2_dec.width);
        SUMMA_TEST_ASSERT_EQ(2u, p2_dec.height);
        SUMMA_TEST_ASSERT_EQ(1u, p2_dec.channels);
        SUMMA_TEST_ASSERT_EQ(0u, p2_dec.pixels[0]);
        SUMMA_TEST_ASSERT_EQ(85u, p2_dec.pixels[1]);
        SUMMA_TEST_ASSERT_EQ(170u, p2_dec.pixels[2]);
        SUMMA_TEST_ASSERT_EQ(255u, p2_dec.pixels[3]);
    }

    /* Binary P6 16-bit maxval=65535 */
    const uint8_t p6_16[] = {
        'P', '6', ' ', '1', ' ', '1', ' ', '6', '5', '5', '3', '5', '\n', 0xFFu, 0xFFu, 0x00u, 0x00u, 0x80u, 0x00u};
    SCOPED_IMG(p6_16d, summa_image_decode(p6_16, sizeof(p6_16), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, p6_16d.error);
        SUMMA_TEST_ASSERT_EQ(255u, p6_16d.pixels[0]);
        SUMMA_TEST_ASSERT_EQ(0u, p6_16d.pixels[1]);
        SUMMA_TEST_ASSERT(p6_16d.pixels[2] >= 127u && p6_16d.pixels[2] <= 129u);
    }

    /* File write / read round-trip */
    char path[128];
    snprintf(path, sizeof(path), "/tmp/summa_image_test_%ld.qoi", (long)getpid());
    const uint8_t px[4u * 4u * 4u] = {
        255, 0,   0,  255, 0,   255, 0,   255, 0,   0,   255, 255, 255, 255, 255, 128, 10,  20,  30,  255, 40, 50,
        60,  255, 70, 80,  90,  255, 100, 110, 120, 255, 1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11, 12,
        13,  14,  15, 16,  200, 210, 220, 255, 250, 240, 230, 255, 0,   0,   0,   0,   255, 255, 255, 255,
    };
    SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, summa_image_write_file(path, SUMMA_IMAGE_FORMAT_QOI, px, 4u, 4u, 4u));
    SCOPED_IMG(fimg, summa_image_read_file(path, nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_OK, fimg.error);
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_FORMAT_QOI, fimg.format);
        SUMMA_TEST_ASSERT(memcmp(fimg.pixels, px, sizeof(px)) == 0);
    }
    remove(path);
}

void test_image_errors_and_limits(void) {
    SUMMA_TEST_ASSERT_NOT_NULL(summa_image_error_str(SUMMA_IMAGE_ERR_CORRUPT));
    SUMMA_TEST_ASSERT_NOT_NULL(summa_image_format_str(SUMMA_IMAGE_FORMAT_QOI));

    SCOPED_IMG(null_img, summa_image_decode(nullptr, 10u, nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_INVALID_ARG, null_img.error);
    }

    const uint8_t junk[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_FORMAT_UNKNOWN, summa_image_detect(junk, sizeof(junk)));
    SCOPED_IMG(unk_img, summa_image_decode(junk, sizeof(junk), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_UNSUPPORTED, unk_img.error);
    }

    /* Truncated QOI & limit checks */
    uint8_t px[4u * 4u * 4u] = {0};
    SCOPED_ENC(qoi_ok, summa_image_encode(SUMMA_IMAGE_FORMAT_QOI, px, 4u, 4u, 4u)) {
        SCOPED_IMG(trunc_qoi, summa_image_decode(qoi_ok.data, qoi_ok.len - 1u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_TRUNCATED, trunc_qoi.error);
        }

        SummaImageDecodeOptions tight = summa_image_decode_options_default();
        tight.max_width               = 3u;
        SCOPED_IMG(over_lim, summa_image_decode(qoi_ok.data, qoi_ok.len, &tight)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_LIMIT, over_lim.error);
        }
    }

    /* INT32_MIN height in BMP rejected cleanly */
    uint8_t bad_bmp[54] = {0};
    bad_bmp[0]          = 'B';
    bad_bmp[1]          = 'M';
    bad_bmp[10]         = 54u;
    bad_bmp[14]         = 40u;
    bad_bmp[18]         = 1u;
    bad_bmp[25]         = 0x80u; /* height = INT32_MIN */
    bad_bmp[28]         = 24u;
    SCOPED_IMG(dbad_bmp, summa_image_decode(bad_bmp, sizeof(bad_bmp), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_CORRUPT, dbad_bmp.error);
    }

    /* TGA RLE count overrun */
    uint8_t bad_tga[20] = {0};
    bad_tga[2]          = 10u; /* RLE truecolor */
    bad_tga[12]         = 2u;
    bad_tga[14]         = 1u; /* 2 pixels */
    bad_tga[16]         = 24u;
    bad_tga[18]         = 0x85u; /* RLE run of 6 > 2 */
    SCOPED_IMG(dbad_tga, summa_image_decode(bad_tga, sizeof(bad_tga), nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_CORRUPT, dbad_tga.error);
    }

    SCOPED_IMG(missing_file, summa_image_read_file("/nonexistent/summa_image_missing.png", nullptr)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_IMAGE_ERR_IO, missing_file.error);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("image", argc, argv);
    SUMMA_TEST_RUN(test_image_png_qoi_roundtrip);
    SUMMA_TEST_RUN(test_image_bmp_variants);
    SUMMA_TEST_RUN(test_image_tga_variants);
    SUMMA_TEST_RUN(test_image_pnm_and_file_io);
    SUMMA_TEST_RUN(test_image_errors_and_limits);
    return summa_test_end();
}
