#define SUMMA_DEFLATE_IMPLEMENTATION
#include <summa/deflate/deflate.h>

#define SUMMA_PNG_IMPLEMENTATION
#include <summa/png/png.h>
#include <summa/png/png.h> /* verify include guard and single-impl guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ── Scoped Resource Helpers ──────────────────────────────────────────────── */

typedef uint8_t* PngTestBytes;
typedef char*    PngTestPath;

static void free_scoped_bytes(PngTestBytes p) {
    free(p);
}
#define SCOPED_BYTES(var, expr) SUMMA_TEST_SCOPED_VALUE(PngTestBytes, var, (expr), free_scoped_bytes)

static void free_scoped_enc(SummaPngEncodeResult r) {
    summa_png_encode_result_free(&r);
}
#define SCOPED_PNG_ENC(var, expr) SUMMA_TEST_SCOPED_VALUE(SummaPngEncodeResult, var, (expr), free_scoped_enc)

static void free_scoped_img(SummaPngImage img) {
    summa_png_image_free(&img);
}
#define SCOPED_PNG_IMG(var, expr) SUMMA_TEST_SCOPED_VALUE(SummaPngImage, var, (expr), free_scoped_img)

static void free_scoped_deflate(SummaDeflateResult r) {
    summa_deflate_result_free(&r);
}
#define SCOPED_DEFLATE(var, expr) SUMMA_TEST_SCOPED_VALUE(SummaDeflateResult, var, (expr), free_scoped_deflate)

static char* make_temp_png_path(void) {
    char* p = malloc(64u);
    if (p)
        snprintf(p, 64u, "/tmp/summa_png_test_%ld.png", (long)getpid());
    return p;
}

static void destroy_temp_png_path(PngTestPath p) {
    if (p) {
        (void)unlink(p);
        free(p);
    }
}
#define SCOPED_TMP_PATH(var) SUMMA_TEST_SCOPED_VALUE(PngTestPath, var, make_temp_png_path(), destroy_temp_png_path)

typedef struct PngBuf {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} PngBuf;

static void free_png_buf(PngBuf b) {
    free(b.data);
}
#define SCOPED_PNG_BUF(var) SUMMA_TEST_SCOPED_VALUE(PngBuf, var, ((PngBuf){0}), free_png_buf)

static void write_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24u) & 0xffu);
    p[1] = (uint8_t)((v >> 16u) & 0xffu);
    p[2] = (uint8_t)((v >> 8u) & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static bool buf_reserve(PngBuf* b, size_t add) {
    if (b->len + add <= b->cap)
        return true;
    size_t ncap = b->cap ? b->cap * 2u : 256u;
    while (ncap < b->len + add)
        ncap *= 2u;
    uint8_t* np = realloc(b->data, ncap);
    if (!np)
        return false;
    b->data = np;
    b->cap  = ncap;
    return true;
}

static bool buf_push_bytes(PngBuf* b, const uint8_t* ptr, size_t n) {
    if (!buf_reserve(b, n))
        return false;
    if (n > 0u && ptr)
        memcpy(b->data + b->len, ptr, n);
    b->len += n;
    return true;
}

static bool buf_push_sig(PngBuf* b) {
    static const uint8_t SIG[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    return buf_push_bytes(b, SIG, 8u);
}

static bool buf_push_chunk(PngBuf* b, const char tag[4], const uint8_t* payload, uint32_t len) {
    uint8_t len_be[4];
    write_be32(len_be, len);
    if (!buf_push_bytes(b, len_be, 4u))
        return false;
    size_t crc_start = b->len;
    if (!buf_push_bytes(b, (const uint8_t*)tag, 4u))
        return false;
    if (len > 0u && !buf_push_bytes(b, payload, len))
        return false;
    uint32_t crc = summa_deflate_crc32(0u, b->data + crc_start, 4u + (size_t)len);
    uint8_t  crc_be[4];
    write_be32(crc_be, crc);
    return buf_push_bytes(b, crc_be, 4u);
}

static bool
buf_push_ihdr(PngBuf* b, uint32_t w, uint32_t h, uint8_t bit_depth, uint8_t color_type, uint8_t interlace) {
    uint8_t ihdr[13];
    write_be32(ihdr + 0u, w);
    write_be32(ihdr + 4u, h);
    ihdr[8]  = bit_depth;
    ihdr[9]  = color_type;
    ihdr[10] = 0u;
    ihdr[11] = 0u;
    ihdr[12] = interlace;
    return buf_push_chunk(b, "IHDR", ihdr, 13u);
}

/* ── Tests ────────────────────────────────────────────────────────────────── */

void test_png_encode_decode_formats_and_filters(void) {
    const uint32_t W = 23u;
    const uint32_t H = 19u;

    /* Round-trip all 4 channel counts across all 6 filter modes (ADAPTIVE + NONE..PAETH) */
    for (uint8_t ch = 1u; ch <= 4u; ++ch) {
        size_t sz = (size_t)W * (size_t)H * (size_t)ch;
        SCOPED_BYTES(px, malloc(sz)) {
            SUMMA_TEST_ASSERT_NOT_NULL(px);
            for (uint32_t y = 0u; y < H; ++y) {
                for (uint32_t x = 0u; x < W; ++x) {
                    for (uint8_t c = 0u; c < ch; ++c)
                        px[((size_t)y * W + x) * ch + c] = (uint8_t)((x * 11u + y * 7u + c * 53u) & 0xffu);
                }
            }

            static const SummaPngFilter FILTERS[6] = {
                SUMMA_PNG_FILTER_ADAPTIVE,
                SUMMA_PNG_FILTER_NONE,
                SUMMA_PNG_FILTER_SUB,
                SUMMA_PNG_FILTER_UP,
                SUMMA_PNG_FILTER_AVG,
                SUMMA_PNG_FILTER_PAETH,
            };
            for (size_t fi = 0u; fi < 6u; ++fi) {
                SummaPngEncodeOptions opts = summa_png_encode_options_default();
                opts.filter                = FILTERS[fi];
                SCOPED_PNG_ENC(enc, summa_png_encode(px, W, H, ch, &opts)) {
                    SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, enc.error);
                    SUMMA_TEST_ASSERT_NOT_NULL(enc.data);

                    SummaPngInfo info = {0};
                    SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, summa_png_info(enc.data, enc.len, &info));
                    SUMMA_TEST_ASSERT_EQ(W, info.width);
                    SUMMA_TEST_ASSERT_EQ(H, info.height);
                    SUMMA_TEST_ASSERT_EQ(8u, info.bit_depth);
                    SUMMA_TEST_ASSERT_EQ(ch, info.native_channels);
                    SUMMA_TEST_ASSERT(!info.has_trns);

                    SCOPED_PNG_IMG(dec, summa_png_decode(enc.data, enc.len, nullptr)) {
                        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, dec.error);
                        SUMMA_TEST_ASSERT_EQ(W, dec.width);
                        SUMMA_TEST_ASSERT_EQ(H, dec.height);
                        SUMMA_TEST_ASSERT_EQ(ch, dec.channels);
                        SUMMA_TEST_ASSERT(memcmp(dec.pixels, px, sz) == 0);
                    }
                }
            }
        }
    }

    /* Smooth 64x64 RGBA gradient compresses smaller under ADAPTIVE filtering than NONE */
    SCOPED_BYTES(grad, malloc(64u * 64u * 4u)) {
        SUMMA_TEST_ASSERT_NOT_NULL(grad);
        for (uint32_t y = 0u; y < 64u; ++y) {
            for (uint32_t x = 0u; x < 64u; ++x) {
                size_t off    = ((size_t)y * 64u + x) * 4u;
                grad[off + 0] = (uint8_t)(x * 4u);
                grad[off + 1] = (uint8_t)(y * 4u);
                grad[off + 2] = (uint8_t)((x + y) * 2u);
                grad[off + 3] = 255u;
            }
        }
        SummaPngEncodeOptions o_none = {.level = 6, .filter = SUMMA_PNG_FILTER_NONE, .stride_bytes = 0u};
        SummaPngEncodeOptions o_adap = {.level = 6, .filter = SUMMA_PNG_FILTER_ADAPTIVE, .stride_bytes = 0u};
        SCOPED_PNG_ENC(e_none, summa_png_encode(grad, 64u, 64u, 4u, &o_none))
        SCOPED_PNG_ENC(e_adap, summa_png_encode(grad, 64u, 64u, 4u, &o_adap)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, e_none.error);
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, e_adap.error);
            SUMMA_TEST_ASSERT(e_adap.len < e_none.len);
        }
    }

    /* Non-tight stride_bytes + desired_channels conversion matrix */
    const size_t stride = 16u; /* row = 3 pixels * 3 bytes = 9 bytes, padded to 16 */
    SCOPED_BYTES(strided, malloc(2u * stride)) {
        SUMMA_TEST_ASSERT_NOT_NULL(strided);
        memset(strided, 0xee, 2u * stride);
        const uint8_t row0[9] = {10u, 20u, 30u, 40u, 50u, 60u, 70u, 80u, 90u};
        const uint8_t row1[9] = {200u, 100u, 50u, 255u, 255u, 255u, 0u, 0u, 0u};
        memcpy(strided + 0u, row0, 9u);
        memcpy(strided + stride, row1, 9u);

        SummaPngEncodeOptions sopts = {.level = 6, .filter = SUMMA_PNG_FILTER_PAETH, .stride_bytes = stride};
        SCOPED_PNG_ENC(enc, summa_png_encode(strided, 3u, 2u, 3u, &sopts)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, enc.error);

            /* Desired = 4 (adds opaque alpha 255) */
            SummaPngDecodeOptions d4 = summa_png_decode_options_default();
            d4.desired_channels      = 4u;
            SCOPED_PNG_IMG(img4, summa_png_decode(enc.data, enc.len, &d4)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img4.error);
                SUMMA_TEST_ASSERT_EQ(4u, img4.channels);
                SUMMA_TEST_ASSERT_EQ(10u, img4.pixels[0]);
                SUMMA_TEST_ASSERT_EQ(20u, img4.pixels[1]);
                SUMMA_TEST_ASSERT_EQ(30u, img4.pixels[2]);
                SUMMA_TEST_ASSERT_EQ(255u, img4.pixels[3]);
                SUMMA_TEST_ASSERT_EQ(255u, img4.pixels[(4u * 4u) + 0u]);
                SUMMA_TEST_ASSERT_EQ(255u, img4.pixels[(4u * 4u) + 3u]);
            }

            /* Desired = 1 (luminance) */
            SummaPngDecodeOptions d1 = summa_png_decode_options_default();
            d1.desired_channels      = 1u;
            SCOPED_PNG_IMG(img1, summa_png_decode(enc.data, enc.len, &d1)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img1.error);
                SUMMA_TEST_ASSERT_EQ(1u, img1.channels);
                SUMMA_TEST_ASSERT_EQ(255u, img1.pixels[4]);
                SUMMA_TEST_ASSERT_EQ(0u, img1.pixels[5]);
            }

            /* Desired = 2 (Gray+Alpha from RGB) */
            SummaPngDecodeOptions d2 = summa_png_decode_options_default();
            d2.desired_channels      = 2u;
            SCOPED_PNG_IMG(img2, summa_png_decode(enc.data, enc.len, &d2)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img2.error);
                SUMMA_TEST_ASSERT_EQ(2u, img2.channels);
                SUMMA_TEST_ASSERT_EQ(255u, img2.pixels[4u * 2u + 0u]);
                SUMMA_TEST_ASSERT_EQ(255u, img2.pixels[4u * 2u + 1u]);
            }
        }
    }
}

void test_png_bit_depths_palette_and_trns(void) {
    /* 1. Grayscale 1-bit with odd width (5x2), multi-IDAT, and tRNS */
    SCOPED_PNG_BUF(b1) {
        SUMMA_TEST_ASSERT(buf_push_sig(&b1));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&b1, 5u, 2u, 1u, SUMMA_PNG_COLOR_GRAY, 0u));
        const uint8_t trns[2] = {0u, 0u}; /* value 0 is transparent */
        SUMMA_TEST_ASSERT(buf_push_chunk(&b1, "tRNS", trns, 2u));

        /* Row bits: 1 0 1 0 1 (+ 000 padding) = 0xA8; row 1: 0 1 0 1 0 = 0x50 */
        const uint8_t raw[4] = {0u, 0xA8u, 0u, 0x50u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_DEFLATE_OK, zres.error);
            /* Split across 3 IDAT chunks (including an intermediate empty/tiny chunk) */
            size_t part1 = zres.len / 2u;
            SUMMA_TEST_ASSERT(buf_push_chunk(&b1, "IDAT", zres.data, (uint32_t)part1));
            SUMMA_TEST_ASSERT(buf_push_chunk(&b1, "IDAT", nullptr, 0u));
            SUMMA_TEST_ASSERT(buf_push_chunk(&b1, "IDAT", zres.data + part1, (uint32_t)(zres.len - part1)));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&b1, "IEND", nullptr, 0u));

        SummaPngInfo info = {0};
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, summa_png_info(b1.data, b1.len, &info));
        SUMMA_TEST_ASSERT_EQ(1u, info.bit_depth);
        SUMMA_TEST_ASSERT_EQ(2u, info.native_channels);
        SUMMA_TEST_ASSERT(info.has_trns);

        SCOPED_PNG_IMG(img, summa_png_decode(b1.data, b1.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(5u, img.width);
            SUMMA_TEST_ASSERT_EQ(2u, img.height);
            SUMMA_TEST_ASSERT_EQ(2u, img.channels);
            const uint8_t expect[10 * 2] = {
                255u, 255u, 0u, 0u, 255u, 255u, 0u, 0u, 255u, 255u, 0u, 0u, 255u, 255u, 0u, 0u, 255u, 255u, 0u, 0u,
            };
            SUMMA_TEST_ASSERT(memcmp(img.pixels, expect, sizeof(expect)) == 0);
        }
    }

    /* 2. Grayscale 2-bit and 4-bit odd widths */
    SCOPED_PNG_BUF(b2) {
        SUMMA_TEST_ASSERT(buf_push_sig(&b2));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&b2, 5u, 1u, 2u, SUMMA_PNG_COLOR_GRAY, 0u));
        /* 5 pixels * 2 bits = 10 bits -> 2 bytes: [0,1,2,3] = 0b00_01_10_11 = 0x1B, [2,pad...] = 0x80 */
        const uint8_t raw[3] = {0u, 0x1Bu, 0x80u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&b2, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&b2, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(b2.data, b2.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(1u, img.channels);
            const uint8_t expect[5] = {0u, 85u, 170u, 255u, 170u};
            SUMMA_TEST_ASSERT(memcmp(img.pixels, expect, sizeof(expect)) == 0);
        }
    }

    /* 2b. Grayscale 4-bit (odd width 3x1) & 16-bit Gray + tRNS */
    SCOPED_PNG_BUF(bg4) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bg4));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bg4, 3u, 1u, 4u, SUMMA_PNG_COLOR_GRAY, 0u));
        const uint8_t trns4[2] = {0u, 5u};
        SUMMA_TEST_ASSERT(buf_push_chunk(&bg4, "tRNS", trns4, 2u));
        const uint8_t raw[3] = {0u, 0x05u, 0xF0u}; /* [0, 5(trans), 15] */
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bg4, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bg4, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bg4.data, bg4.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(2u, img.channels);
            const uint8_t expect[6] = {0u, 255u, 85u, 0u, 255u, 255u};
            SUMMA_TEST_ASSERT(memcmp(img.pixels, expect, sizeof(expect)) == 0);
        }
    }

    /* 3. Indexed PLTE bit depths 1, 2, 4, 8 + partial tRNS */
    static const uint8_t PLTE4[12] = {255u, 0u, 0u, 0u, 255u, 0u, 0u, 0u, 255u, 255u, 255u, 0u};
    SCOPED_PNG_BUF(bi1) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bi1));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bi1, 2u, 1u, 1u, SUMMA_PNG_COLOR_INDEXED, 0u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&bi1, "PLTE", PLTE4, 6u));
        const uint8_t raw[2] = {0u, 0x40u}; /* [0, 1] */
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bi1, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bi1, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bi1.data, bi1.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(3u, img.channels);
            const uint8_t expect[6] = {255u, 0u, 0u, 0u, 255u, 0u};
            SUMMA_TEST_ASSERT(memcmp(img.pixels, expect, sizeof(expect)) == 0);
        }
    }
    SCOPED_PNG_BUF(bi2) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bi2));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bi2, 4u, 1u, 2u, SUMMA_PNG_COLOR_INDEXED, 0u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&bi2, "PLTE", PLTE4, 12u));
        const uint8_t raw[2] = {0u, 0x1Bu}; /* [0, 1, 2, 3] */
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bi2, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bi2, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bi2.data, bi2.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT(memcmp(img.pixels, PLTE4, 12u) == 0);
        }
    }
    SCOPED_PNG_BUF(bi8) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bi8));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bi8, 4u, 1u, 8u, SUMMA_PNG_COLOR_INDEXED, 0u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&bi8, "PLTE", PLTE4, 12u));
        const uint8_t raw[5] = {0u, 3u, 2u, 1u, 0u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bi8, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bi8, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bi8.data, bi8.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(255u, img.pixels[0]);
            SUMMA_TEST_ASSERT_EQ(255u, img.pixels[1]);
            SUMMA_TEST_ASSERT_EQ(0u, img.pixels[2]);
            SUMMA_TEST_ASSERT_EQ(255u, img.pixels[9]);
            SUMMA_TEST_ASSERT_EQ(0u, img.pixels[10]);
        }
    }

    SCOPED_PNG_BUF(b3) {
        SUMMA_TEST_ASSERT(buf_push_sig(&b3));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&b3, 3u, 1u, 4u, SUMMA_PNG_COLOR_INDEXED, 0u));
        const uint8_t plte[9] = {255u, 0u, 0u, 0u, 255u, 0u, 0u, 0u, 255u};
        const uint8_t trns[2] = {0u, 128u}; /* idx 0 => a=0, idx 1 => a=128, idx 2 => default a=255 */
        SUMMA_TEST_ASSERT(buf_push_chunk(&b3, "PLTE", plte, 9u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&b3, "tRNS", trns, 2u));
        const uint8_t raw[3] = {0u, 0x01u, 0x20u}; /* idx 0, 1, 2 */
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&b3, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&b3, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(b3.data, b3.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(4u, img.channels);
            const uint8_t expect[12] = {255u, 0u, 0u, 0u, 0u, 255u, 0u, 128u, 0u, 0u, 255u, 255u};
            SUMMA_TEST_ASSERT(memcmp(img.pixels, expect, sizeof(expect)) == 0);
        }
    }

    /* 4. 16-bit RGB where pixel 0 exact-matches tRNS low byte AND pixel 1 differs only in low byte! */
    SCOPED_PNG_BUF(b16) {
        SUMMA_TEST_ASSERT(buf_push_sig(&b16));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&b16, 2u, 1u, 16u, SUMMA_PNG_COLOR_RGB, 0u));
        const uint8_t trns16[6] = {0x12u, 0x34u, 0x56u, 0x78u, 0x9Au, 0xBCu};
        SUMMA_TEST_ASSERT(buf_push_chunk(&b16, "tRNS", trns16, 6u));
        const uint8_t raw[13] = {
            0u,
            0x12u,
            0x34u,
            0x56u,
            0x78u,
            0x9Au,
            0xBCu, /* exact 16-bit tRNS match -> a = 0 */
            0x12u,
            0x35u,
            0x56u,
            0x78u,
            0x9Au,
            0xBCu, /* high bytes match (0x12,0x56,0x9A) but low differs -> a = 255 */
        };
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&b16, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&b16, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(b16.data, b16.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(4u, img.channels);
            SUMMA_TEST_ASSERT_EQ(0x12u, img.pixels[0]);
            SUMMA_TEST_ASSERT_EQ(0u, img.pixels[3]);
            SUMMA_TEST_ASSERT_EQ(0x12u, img.pixels[4]);
            SUMMA_TEST_ASSERT_EQ(255u, img.pixels[7]);
        }
    }

    /* 5. 16-bit Gray+Alpha and 16-bit RGBA */
    SCOPED_PNG_BUF(bga16) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bga16));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bga16, 1u, 1u, 16u, SUMMA_PNG_COLOR_GRAY_ALPHA, 0u));
        const uint8_t raw[5] = {0u, 0xABu, 0xCDu, 0x40u, 0x01u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bga16, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bga16, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bga16.data, bga16.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(2u, img.channels);
            SUMMA_TEST_ASSERT_EQ(0xABu, img.pixels[0]);
            SUMMA_TEST_ASSERT_EQ(0x40u, img.pixels[1]);
        }
    }

    SCOPED_PNG_BUF(brgba16) {
        SUMMA_TEST_ASSERT(buf_push_sig(&brgba16));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&brgba16, 1u, 1u, 16u, SUMMA_PNG_COLOR_RGBA, 0u));
        const uint8_t raw[9] = {0u, 0x11u, 0xffu, 0x22u, 0xeeu, 0x33u, 0xddu, 0x44u, 0xccu};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, sizeof(raw), nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&brgba16, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&brgba16, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(brgba16.data, brgba16.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(4u, img.channels);
            SUMMA_TEST_ASSERT_EQ(0x11u, img.pixels[0]);
            SUMMA_TEST_ASSERT_EQ(0x22u, img.pixels[1]);
            SUMMA_TEST_ASSERT_EQ(0x33u, img.pixels[2]);
            SUMMA_TEST_ASSERT_EQ(0x44u, img.pixels[3]);
        }
    }
}

static bool build_adam7_rgba8_png(uint32_t w, uint32_t h, const uint8_t* rgba, PngBuf* out_buf) {
    static const uint32_t XO[7] = {0u, 4u, 0u, 2u, 0u, 1u, 0u};
    static const uint32_t XS[7] = {8u, 8u, 4u, 4u, 2u, 2u, 1u};
    static const uint32_t YO[7] = {0u, 0u, 4u, 0u, 2u, 0u, 1u};
    static const uint32_t YS[7] = {8u, 8u, 8u, 4u, 4u, 2u, 2u};

    if (!buf_push_sig(out_buf) || !buf_push_ihdr(out_buf, w, h, 8u, SUMMA_PNG_COLOR_RGBA, 1u))
        return false;

    PngBuf raw = {0};
    for (int p = 0; p < 7; ++p) {
        uint32_t pw = (w > XO[p]) ? ((w - XO[p] + XS[p] - 1u) / XS[p]) : 0u;
        uint32_t ph = (h > YO[p]) ? ((h - YO[p] + YS[p] - 1u) / YS[p]) : 0u;
        if (pw == 0u || ph == 0u)
            continue;
        size_t rb = (size_t)pw * 4u;
        for (uint32_t py = 0u; py < ph; ++py) {
            uint8_t fzero = 0u;
            if (!buf_push_bytes(&raw, &fzero, 1u)) {
                free(raw.data);
                return false;
            }
            for (uint32_t px = 0u; px < pw; ++px) {
                uint32_t sx = XO[p] + px * XS[p];
                uint32_t sy = YO[p] + py * YS[p];
                if (!buf_push_bytes(&raw, rgba + ((size_t)sy * w + sx) * 4u, 4u)) {
                    free(raw.data);
                    return false;
                }
            }
            (void)rb;
        }
    }

    SummaDeflateResult zres = summa_zlib_compress(raw.data, raw.len, nullptr);
    free(raw.data);
    if (zres.error != SUMMA_DEFLATE_OK) {
        summa_deflate_result_free(&zres);
        return false;
    }
    bool ok =
        buf_push_chunk(out_buf, "IDAT", zres.data, (uint32_t)zres.len) && buf_push_chunk(out_buf, "IEND", nullptr, 0u);
    summa_deflate_result_free(&zres);
    return ok;
}

void test_png_adam7_interlaced(void) {
    /* 1x1, 2x3, 5x7, 13x11 exercise empty passes and partial edge passes across Adam7 */
    static const uint32_t DIMS[4][2] = {{1u, 1u}, {2u, 3u}, {5u, 7u}, {13u, 11u}};
    for (size_t i = 0u; i < 4u; ++i) {
        uint32_t w = DIMS[i][0];
        uint32_t h = DIMS[i][1];
        SCOPED_BYTES(px, malloc((size_t)w * h * 4u))
        SCOPED_PNG_BUF(pb) {
            SUMMA_TEST_ASSERT_NOT_NULL(px);
            for (uint32_t y = 0u; y < h; ++y) {
                for (uint32_t x = 0u; x < w; ++x) {
                    size_t o  = ((size_t)y * w + x) * 4u;
                    px[o + 0] = (uint8_t)(x * 19u + 3u);
                    px[o + 1] = (uint8_t)(y * 23u + 7u);
                    px[o + 2] = (uint8_t)((x ^ y) * 37u);
                    px[o + 3] = (uint8_t)(100u + x + y);
                }
            }
            SUMMA_TEST_ASSERT(build_adam7_rgba8_png(w, h, px, &pb));
            SummaPngInfo info = {0};
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, summa_png_info(pb.data, pb.len, &info));
            SUMMA_TEST_ASSERT_EQ(1u, info.interlace);

            SCOPED_PNG_IMG(img, summa_png_decode(pb.data, pb.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
                SUMMA_TEST_ASSERT_EQ(w, img.width);
                SUMMA_TEST_ASSERT_EQ(h, img.height);
                SUMMA_TEST_ASSERT_EQ(4u, img.channels);
                SUMMA_TEST_ASSERT_EQ(1u, img.interlace);
                SUMMA_TEST_ASSERT(memcmp(img.pixels, px, (size_t)w * h * 4u) == 0);
            }
        }
    }

    /* Sub-byte Gray 1-bit Adam7 over 3x3: exercises empty & 1-bit padded Adam7 passes */
    SCOPED_PNG_BUF(ag1) {
        SUMMA_TEST_ASSERT(buf_push_sig(&ag1));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&ag1, 3u, 3u, 1u, SUMMA_PNG_COLOR_GRAY, 1u));
        static const uint32_t XO[7]  = {0u, 4u, 0u, 2u, 0u, 1u, 0u};
        static const uint32_t XS[7]  = {8u, 8u, 4u, 4u, 2u, 2u, 1u};
        static const uint32_t YO[7]  = {0u, 0u, 4u, 0u, 2u, 0u, 1u};
        static const uint32_t YS[7]  = {8u, 8u, 8u, 4u, 4u, 2u, 2u};
        const uint8_t         ref[9] = {1u, 0u, 1u, 0u, 1u, 0u, 1u, 1u, 0u};
        SCOPED_PNG_BUF(graw) {
            for (int p = 0; p < 7; ++p) {
                uint32_t pw = (3u > XO[p]) ? ((3u - XO[p] + XS[p] - 1u) / XS[p]) : 0u;
                uint32_t ph = (3u > YO[p]) ? ((3u - YO[p] + YS[p] - 1u) / YS[p]) : 0u;
                if (pw == 0u || ph == 0u)
                    continue;
                size_t rb = (pw + 7u) / 8u;
                for (uint32_t py = 0u; py < ph; ++py) {
                    uint8_t row[8] = {0};
                    for (uint32_t px = 0u; px < pw; ++px) {
                        uint8_t bit = ref[(YO[p] + py * YS[p]) * 3u + (XO[p] + px * XS[p])];
                        if (bit)
                            row[1u + (px / 8u)] |= (uint8_t)(1u << (7u - (px & 7u)));
                    }
                    SUMMA_TEST_ASSERT(buf_push_bytes(&graw, row, 1u + rb));
                }
            }
            SCOPED_DEFLATE(zres, summa_zlib_compress(graw.data, graw.len, nullptr)) {
                SUMMA_TEST_ASSERT(buf_push_chunk(&ag1, "IDAT", zres.data, (uint32_t)zres.len));
            }
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&ag1, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(ag1.data, ag1.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            const uint8_t expect[9] = {255u, 0u, 255u, 0u, 255u, 0u, 255u, 255u, 0u};
            SUMMA_TEST_ASSERT(memcmp(img.pixels, expect, sizeof(expect)) == 0);
        }
    }
}

void test_png_errors_and_security_limits(void) {
    const uint8_t px[4] = {10u, 20u, 30u, 255u};
    SCOPED_PNG_ENC(valid, summa_png_encode(px, 1u, 1u, 4u, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, valid.error);

        /* Bad signature & empty/truncated */
        uint8_t bad_sig[16];
        memcpy(bad_sig, valid.data, 16u);
        bad_sig[0] ^= 0x01u;
        SCOPED_PNG_IMG(e1, summa_png_decode(bad_sig, sizeof(bad_sig), nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_BAD_SIGNATURE, e1.error);
        }
        SCOPED_PNG_IMG(e2, summa_png_decode(valid.data, valid.len - 5u, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_TRUNCATED, e2.error);
        }

        /* Corrupt CRC fails by default, succeeds with skip_crc = true */
        SCOPED_BYTES(corrupt_crc, malloc(valid.len)) {
            SUMMA_TEST_ASSERT_NOT_NULL(corrupt_crc);
            memcpy(corrupt_crc, valid.data, valid.len);
            corrupt_crc[8u + 8u + 13u] ^= 0xffu; /* flip byte in IHDR CRC */

            SCOPED_PNG_IMG(ecrc, summa_png_decode(corrupt_crc, valid.len, nullptr)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_CRC, ecrc.error);
            }
            SummaPngDecodeOptions skip = summa_png_decode_options_default();
            skip.skip_crc              = true;
            SCOPED_PNG_IMG(eok, summa_png_decode(corrupt_crc, valid.len, &skip)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, eok.error);
                SUMMA_TEST_ASSERT(eok.pixels && memcmp(eok.pixels, px, 4u) == 0);
            }
        }

        /* Dimension & pixel limits */
        SummaPngDecodeOptions lim_w       = summa_png_decode_options_default();
        lim_w.max_width                   = 0u; /* wait: 0 selects default; test small explicit limit against 4x4 */
        const uint8_t px4x4[4u * 4u * 4u] = {0};
        SCOPED_PNG_ENC(enc4, summa_png_encode(px4x4, 4u, 4u, 4u, nullptr)) {
            lim_w.max_width = 3u;
            SCOPED_PNG_IMG(ew, summa_png_decode(enc4.data, enc4.len, &lim_w)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_LIMIT, ew.error);
            }
            SummaPngDecodeOptions lim_px = summa_png_decode_options_default();
            lim_px.max_pixels            = 10u;
            SCOPED_PNG_IMG(ep, summa_png_decode(enc4.data, enc4.len, &lim_px)) {
                SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_LIMIT, ep.error);
            }
        }
    }

    /* Unknown critical chunk ("FOOD") vs ignored ancillary chunk ("tEXt") */
    SCOPED_PNG_BUF(crit) {
        SUMMA_TEST_ASSERT(buf_push_sig(&crit));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&crit, 1u, 1u, 8u, SUMMA_PNG_COLOR_GRAY, 0u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&crit, "FOOD", (const uint8_t*)"hi", 2u));
        const uint8_t raw[2] = {0u, 99u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, 2u, nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&crit, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&crit, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(crit.data, crit.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_UNSUPPORTED, img.error);
        }
    }

    SCOPED_PNG_BUF(anc) {
        SUMMA_TEST_ASSERT(buf_push_sig(&anc));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&anc, 1u, 1u, 8u, SUMMA_PNG_COLOR_GRAY, 0u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&anc, "tEXt", (const uint8_t*)"Author\0Summa", 12u));
        const uint8_t raw[2] = {0u, 77u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, 2u, nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&anc, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&anc, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(anc.data, anc.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(77u, img.pixels[0]);
        }
    }

    /* Missing PLTE on indexed, out-of-range palette index, non-contiguous IDAT, invalid filter 5 */
    SCOPED_PNG_BUF(no_plte) {
        SUMMA_TEST_ASSERT(buf_push_sig(&no_plte));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&no_plte, 1u, 1u, 8u, SUMMA_PNG_COLOR_INDEXED, 0u));
        const uint8_t raw[2] = {0u, 0u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, 2u, nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&no_plte, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&no_plte, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(no_plte.data, no_plte.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_CORRUPT, img.error);
        }
    }

    SCOPED_PNG_BUF(bad_idx) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bad_idx));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bad_idx, 1u, 1u, 8u, SUMMA_PNG_COLOR_INDEXED, 0u));
        const uint8_t plte[3] = {1u, 2u, 3u};
        SUMMA_TEST_ASSERT(buf_push_chunk(&bad_idx, "PLTE", plte, 3u));
        const uint8_t raw[2] = {0u, 5u}; /* index 5 >= plte_count (1) */
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, 2u, nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bad_idx, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bad_idx, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bad_idx.data, bad_idx.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_CORRUPT, img.error);
        }
    }

    SCOPED_PNG_BUF(bad_filt) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bad_filt));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bad_filt, 1u, 1u, 8u, SUMMA_PNG_COLOR_GRAY, 0u));
        const uint8_t raw[2] = {5u, 42u}; /* invalid filter type 5 */
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, 2u, nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&bad_filt, "IDAT", zres.data, (uint32_t)zres.len));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&bad_filt, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bad_filt.data, bad_filt.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_CORRUPT, img.error);
        }
    }

    SCOPED_PNG_BUF(non_contig) {
        SUMMA_TEST_ASSERT(buf_push_sig(&non_contig));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&non_contig, 1u, 1u, 8u, SUMMA_PNG_COLOR_GRAY, 0u));
        const uint8_t raw[2] = {0u, 1u};
        SCOPED_DEFLATE(zres, summa_zlib_compress(raw, 2u, nullptr)) {
            SUMMA_TEST_ASSERT(buf_push_chunk(&non_contig, "IDAT", zres.data, (uint32_t)zres.len));
            SUMMA_TEST_ASSERT(buf_push_chunk(&non_contig, "tEXt", (const uint8_t*)"a\0b", 3u));
            SUMMA_TEST_ASSERT(buf_push_chunk(&non_contig, "IDAT", nullptr, 0u));
        }
        SUMMA_TEST_ASSERT(buf_push_chunk(&non_contig, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(non_contig.data, non_contig.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_CORRUPT, img.error);
        }
    }

    /* Corrupt zlib payload in IDAT + duplicate PLTE rejection */
    SCOPED_PNG_BUF(bad_zlib) {
        SUMMA_TEST_ASSERT(buf_push_sig(&bad_zlib));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&bad_zlib, 1u, 1u, 8u, SUMMA_PNG_COLOR_GRAY, 0u));
        const uint8_t junk[6] = {0x78u, 0x9cu, 0xffu, 0xffu, 0x00u, 0x00u};
        SUMMA_TEST_ASSERT(buf_push_chunk(&bad_zlib, "IDAT", junk, sizeof(junk)));
        SUMMA_TEST_ASSERT(buf_push_chunk(&bad_zlib, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(bad_zlib.data, bad_zlib.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_DEFLATE, img.error);
        }
    }

    SCOPED_PNG_BUF(dup_plte) {
        SUMMA_TEST_ASSERT(buf_push_sig(&dup_plte));
        SUMMA_TEST_ASSERT(buf_push_ihdr(&dup_plte, 1u, 1u, 8u, SUMMA_PNG_COLOR_INDEXED, 0u));
        const uint8_t plte[3] = {1u, 2u, 3u};
        SUMMA_TEST_ASSERT(buf_push_chunk(&dup_plte, "PLTE", plte, 3u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&dup_plte, "PLTE", plte, 3u));
        SUMMA_TEST_ASSERT(buf_push_chunk(&dup_plte, "IEND", nullptr, 0u));
        SCOPED_PNG_IMG(img, summa_png_decode(dup_plte.data, dup_plte.len, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_CORRUPT, img.error);
        }
    }
}

void test_png_file_roundtrip(void) {
    const uint8_t px[2u * 3u * 3u] = {
        255u,
        0u,
        0u,
        0u,
        255u,
        0u,
        0u,
        0u,
        255u,
        1u,
        2u,
        3u,
        40u,
        50u,
        60u,
        70u,
        80u,
        90u,
    };
    SCOPED_TMP_PATH(path) {
        SUMMA_TEST_ASSERT_NOT_NULL(path);
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, summa_png_write_file(path, px, 2u, 3u, 3u, nullptr));
        SCOPED_PNG_IMG(img, summa_png_read_file(path, nullptr)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_OK, img.error);
            SUMMA_TEST_ASSERT_EQ(2u, img.width);
            SUMMA_TEST_ASSERT_EQ(3u, img.height);
            SUMMA_TEST_ASSERT_EQ(3u, img.channels);
            SUMMA_TEST_ASSERT(memcmp(img.pixels, px, sizeof(px)) == 0);
        }
    }

    SCOPED_PNG_IMG(missing, summa_png_read_file("/tmp/summa_png_definitely_does_not_exist.png", nullptr)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_PNG_ERR_IO, missing.error);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("png", argc, argv);
    SUMMA_TEST_RUN(test_png_encode_decode_formats_and_filters);
    SUMMA_TEST_RUN(test_png_bit_depths_palette_and_trns);
    SUMMA_TEST_RUN(test_png_adam7_interlaced);
    SUMMA_TEST_RUN(test_png_errors_and_security_limits);
    SUMMA_TEST_RUN(test_png_file_roundtrip);
    return summa_test_end();
}
