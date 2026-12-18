#ifndef SUMMA_IMAGE_H
#define SUMMA_IMAGE_H

/*
 * summa/image/image.h — Zero-dependency C23 multi-format image codec
 * (PNG via summa/png, QOI, BMP, TGA, and Netpbm P2/P3/P5/P6).
 * Single-file STB-style C23 library.
 *
 * Define SUMMA_IMAGE_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/png/png.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_IMAGE_DEFAULT_MAX_WIDTH 16384u
#define SUMMA_IMAGE_DEFAULT_MAX_HEIGHT 16384u
#define SUMMA_IMAGE_DEFAULT_MAX_PIXELS (64u * 1024u * 1024u)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_IMAGE_FORMAT_UNKNOWN = 0,
    SUMMA_IMAGE_FORMAT_PNG,
    SUMMA_IMAGE_FORMAT_QOI,
    SUMMA_IMAGE_FORMAT_BMP,
    SUMMA_IMAGE_FORMAT_TGA,
    SUMMA_IMAGE_FORMAT_PNM,
} SummaImageFormat;

typedef enum {
    SUMMA_IMAGE_OK = 0,
    SUMMA_IMAGE_ERR_INVALID_ARG,
    SUMMA_IMAGE_ERR_NOMEM,
    SUMMA_IMAGE_ERR_IO,
    SUMMA_IMAGE_ERR_UNSUPPORTED,
    SUMMA_IMAGE_ERR_CORRUPT,
    SUMMA_IMAGE_ERR_TRUNCATED,
    SUMMA_IMAGE_ERR_LIMIT,
} SummaImageError;

typedef struct {
    uint32_t         width;
    uint32_t         height;
    uint8_t          channels;
    SummaImageFormat format;
} SummaImageInfo;

typedef struct {
    uint8_t  desired_channels; /* 0 => native channels, or 1..4 */
    uint32_t max_width;        /* 0 => SUMMA_IMAGE_DEFAULT_MAX_WIDTH */
    uint32_t max_height;       /* 0 => SUMMA_IMAGE_DEFAULT_MAX_HEIGHT */
    size_t   max_pixels;       /* 0 => SUMMA_IMAGE_DEFAULT_MAX_PIXELS */
} SummaImageDecodeOptions;

typedef struct {
    uint32_t         width;
    uint32_t         height;
    uint8_t          channels;
    SummaImageFormat format;
    uint8_t*         pixels;
    SummaImageError  error;
} SummaImage;

typedef struct {
    uint8_t*         data;
    size_t           len;
    SummaImageFormat format;
    SummaImageError  error;
} SummaImageEncodeResult;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*             summa_image_error_str(SummaImageError err);
const char*             summa_image_format_str(SummaImageFormat fmt);
SummaImageDecodeOptions summa_image_decode_options_default(void);
SummaImageFormat        summa_image_detect(const uint8_t* data, size_t len);
SummaImageError         summa_image_info(const uint8_t* data, size_t len, SummaImageInfo* out_info);
SummaImage              summa_image_decode(const uint8_t* data, size_t len, const SummaImageDecodeOptions* opts);
SummaImage              summa_image_read_file(const char* path, const SummaImageDecodeOptions* opts);
SummaImageEncodeResult
summa_image_encode(SummaImageFormat fmt, const uint8_t* pixels, uint32_t width, uint32_t height, uint8_t channels);
SummaImageError summa_image_write_file(
    const char* path, SummaImageFormat fmt, const uint8_t* pixels, uint32_t width, uint32_t height, uint8_t channels);
void summa_image_free(SummaImage* img);
void summa_image_encode_result_free(SummaImageEncodeResult* res);

#endif /* SUMMA_IMAGE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_IMAGE_IMPLEMENTATION
#ifndef SUMMA_IMAGE_IMPLEMENTATION_ONCE
#define SUMMA_IMAGE_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_img__ok(size_t len, size_t off, size_t need) {
    return off <= len && need <= len - off;
}

static uint16_t summa_img__u16le(const uint8_t* p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t summa_img__u32le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static int32_t summa_img__i32le(const uint8_t* p) {
    return (int32_t)summa_img__u32le(p);
}

static uint16_t summa_img__u16be(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | (uint16_t)p[1]);
}

static uint32_t summa_img__u32be(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) | ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static void summa_img__put_u16le(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8u);
}

static void summa_img__put_u32le(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8u);
    p[2] = (uint8_t)(v >> 16u);
    p[3] = (uint8_t)(v >> 24u);
}

static void summa_img__put_u32be(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24u);
    p[1] = (uint8_t)(v >> 16u);
    p[2] = (uint8_t)(v >> 8u);
    p[3] = (uint8_t)v;
}

const char* summa_image_error_str(SummaImageError err) {
    switch (err) {
    case SUMMA_IMAGE_OK:
        return "ok";
    case SUMMA_IMAGE_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_IMAGE_ERR_NOMEM:
        return "out of memory";
    case SUMMA_IMAGE_ERR_IO:
        return "I/O error";
    case SUMMA_IMAGE_ERR_UNSUPPORTED:
        return "unsupported image format";
    case SUMMA_IMAGE_ERR_CORRUPT:
        return "corrupt image data";
    case SUMMA_IMAGE_ERR_TRUNCATED:
        return "truncated image data";
    case SUMMA_IMAGE_ERR_LIMIT:
        return "image exceeds dimension or pixel limit";
    }
    return "unknown error";
}

const char* summa_image_format_str(SummaImageFormat fmt) {
    switch (fmt) {
    case SUMMA_IMAGE_FORMAT_UNKNOWN:
        return "unknown";
    case SUMMA_IMAGE_FORMAT_PNG:
        return "png";
    case SUMMA_IMAGE_FORMAT_QOI:
        return "qoi";
    case SUMMA_IMAGE_FORMAT_BMP:
        return "bmp";
    case SUMMA_IMAGE_FORMAT_TGA:
        return "tga";
    case SUMMA_IMAGE_FORMAT_PNM:
        return "pnm";
    }
    return "unknown";
}

SummaImageDecodeOptions summa_image_decode_options_default(void) {
    return (SummaImageDecodeOptions){
        .desired_channels = 0u,
        .max_width        = SUMMA_IMAGE_DEFAULT_MAX_WIDTH,
        .max_height       = SUMMA_IMAGE_DEFAULT_MAX_HEIGHT,
        .max_pixels       = SUMMA_IMAGE_DEFAULT_MAX_PIXELS,
    };
}

static SummaImageDecodeOptions summa_img__resolve_opts(const SummaImageDecodeOptions* opts) {
    SummaImageDecodeOptions o = summa_image_decode_options_default();
    if (opts != nullptr) {
        if (opts->desired_channels != 0u) {
            o.desired_channels = opts->desired_channels;
        }
        if (opts->max_width != 0u) {
            o.max_width = opts->max_width;
        }
        if (opts->max_height != 0u) {
            o.max_height = opts->max_height;
        }
        if (opts->max_pixels != 0u) {
            o.max_pixels = opts->max_pixels;
        }
    }
    return o;
}

static bool
summa_img__check_dims(uint32_t w, uint32_t h, const SummaImageDecodeOptions* opts, SummaImageError* out_err) {
    if (w == 0u || h == 0u) {
        *out_err = SUMMA_IMAGE_ERR_CORRUPT;
        return false;
    }
    if (w > opts->max_width || h > opts->max_height || (size_t)w > opts->max_pixels / (size_t)h) {
        *out_err = SUMMA_IMAGE_ERR_LIMIT;
        return false;
    }
    if ((size_t)w * (size_t)h > SIZE_MAX / 4u) {
        *out_err = SUMMA_IMAGE_ERR_LIMIT;
        return false;
    }
    return true;
}

static uint8_t summa_img__luma(uint8_t r, uint8_t g, uint8_t b) {
    return (uint8_t)((77u * (uint32_t)r + 150u * (uint32_t)g + 29u * (uint32_t)b) >> 8u);
}

static uint8_t* summa_img__convert_channels(uint8_t* src, uint32_t w, uint32_t h, uint8_t src_ch, uint8_t dst_ch) {
    if (dst_ch == 0u || src_ch == dst_ch) {
        return src;
    }
    size_t   npix = (size_t)w * (size_t)h;
    uint8_t* dst  = (uint8_t*)malloc(npix * (size_t)dst_ch);
    if (dst == nullptr) {
        free(src);
        return nullptr;
    }

    for (size_t i = 0u; i < npix; i++) {
        const uint8_t* sp = src + i * (size_t)src_ch;
        uint8_t*       dp = dst + i * (size_t)dst_ch;
        uint8_t        r  = 0u;
        uint8_t        g  = 0u;
        uint8_t        b  = 0u;
        uint8_t        a  = 255u;

        if (src_ch == 1u) {
            r = g = b = sp[0];
        } else if (src_ch == 2u) {
            r = g = b = sp[0];
            a         = sp[1];
        } else if (src_ch == 3u) {
            r = sp[0];
            g = sp[1];
            b = sp[2];
        } else {
            r = sp[0];
            g = sp[1];
            b = sp[2];
            a = sp[3];
        }

        if (dst_ch == 1u) {
            dp[0] = (src_ch <= 2u) ? r : summa_img__luma(r, g, b);
        } else if (dst_ch == 2u) {
            dp[0] = (src_ch <= 2u) ? r : summa_img__luma(r, g, b);
            dp[1] = a;
        } else if (dst_ch == 3u) {
            dp[0] = r;
            dp[1] = g;
            dp[2] = b;
        } else {
            dp[0] = r;
            dp[1] = g;
            dp[2] = b;
            dp[3] = a;
        }
    }

    free(src);
    return dst;
}

static uint8_t* summa_img__convert_copy(const uint8_t* src, uint32_t w, uint32_t h, uint8_t src_ch, uint8_t dst_ch) {
    size_t   npix = (size_t)w * (size_t)h;
    uint8_t* copy = (uint8_t*)malloc(npix * (size_t)src_ch);
    if (copy == nullptr) {
        return nullptr;
    }
    memcpy(copy, src, npix * (size_t)src_ch);
    return summa_img__convert_channels(copy, w, h, src_ch, dst_ch);
}

static SummaImageError summa_img__map_png_err(SummaPngError perr) {
    switch (perr) {
    case SUMMA_PNG_OK:
        return SUMMA_IMAGE_OK;
    case SUMMA_PNG_ERR_INVALID_ARG:
        return SUMMA_IMAGE_ERR_INVALID_ARG;
    case SUMMA_PNG_ERR_NOMEM:
        return SUMMA_IMAGE_ERR_NOMEM;
    case SUMMA_PNG_ERR_IO:
        return SUMMA_IMAGE_ERR_IO;
    case SUMMA_PNG_ERR_UNSUPPORTED:
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    case SUMMA_PNG_ERR_TRUNCATED:
        return SUMMA_IMAGE_ERR_TRUNCATED;
    case SUMMA_PNG_ERR_LIMIT:
        return SUMMA_IMAGE_ERR_LIMIT;
    case SUMMA_PNG_ERR_BAD_SIGNATURE:
    case SUMMA_PNG_ERR_CORRUPT:
    case SUMMA_PNG_ERR_CRC:
    case SUMMA_PNG_ERR_DEFLATE:
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    return SUMMA_IMAGE_ERR_CORRUPT;
}

static bool summa_img__is_ws(uint8_t c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

static bool summa_img__is_png(const uint8_t* data, size_t len) {
    static const uint8_t SIG[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    return len >= 8u && memcmp(data, SIG, 8u) == 0;
}

static bool summa_img__is_qoi(const uint8_t* data, size_t len) {
    return len >= 14u && data[0] == 'q' && data[1] == 'o' && data[2] == 'i' && data[3] == 'f' &&
           (data[12] == 3u || data[12] == 4u) && data[13] <= 1u;
}

static bool summa_img__is_bmp(const uint8_t* data, size_t len) {
    if (len < 26u || data[0] != 'B' || data[1] != 'M') {
        return false;
    }
    uint32_t dib = summa_img__u32le(data + 14u);
    return dib == 12u || dib >= 40u;
}

static bool summa_img__is_pnm(const uint8_t* data, size_t len) {
    if (len < 3u || data[0] != 'P') {
        return false;
    }
    uint8_t k = data[1];
    if (k != '2' && k != '3' && k != '5' && k != '6') {
        return false;
    }
    return summa_img__is_ws(data[2]) || data[2] == '#';
}

static bool summa_img__is_tga(const uint8_t* data, size_t len) {
    if (len < 18u) {
        return false;
    }
    uint8_t  cmap_type = data[1];
    uint8_t  img_type  = data[2];
    uint8_t  cmap_bpp  = data[7];
    uint16_t w         = summa_img__u16le(data + 12u);
    uint16_t h         = summa_img__u16le(data + 14u);
    uint8_t  bpp       = data[16];
    if (cmap_type > 1u || w == 0u || h == 0u) {
        return false;
    }
    if (img_type != 1u && img_type != 2u && img_type != 3u && img_type != 9u && img_type != 10u && img_type != 11u) {
        return false;
    }
    if (bpp != 8u && bpp != 15u && bpp != 16u && bpp != 24u && bpp != 32u) {
        return false;
    }
    if (cmap_type == 1u && cmap_bpp != 15u && cmap_bpp != 16u && cmap_bpp != 24u && cmap_bpp != 32u) {
        return false;
    }
    if ((img_type == 1u || img_type == 9u) && (cmap_type != 1u || (bpp != 8u && bpp != 16u))) {
        return false;
    }
    return true;
}

SummaImageFormat summa_image_detect(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0u) {
        return SUMMA_IMAGE_FORMAT_UNKNOWN;
    }
    if (summa_img__is_png(data, len)) {
        return SUMMA_IMAGE_FORMAT_PNG;
    }
    if (summa_img__is_qoi(data, len)) {
        return SUMMA_IMAGE_FORMAT_QOI;
    }
    if (summa_img__is_bmp(data, len)) {
        return SUMMA_IMAGE_FORMAT_BMP;
    }
    if (summa_img__is_pnm(data, len)) {
        return SUMMA_IMAGE_FORMAT_PNM;
    }
    if (summa_img__is_tga(data, len)) {
        return SUMMA_IMAGE_FORMAT_TGA;
    }
    return SUMMA_IMAGE_FORMAT_UNKNOWN;
}

/* ── QOI ──────────────────────────────────────────────────────────────────── */

typedef struct {
    uint8_t r, g, b, a;
} SummaImgRgba;

static uint32_t summa_img__qoi_hash(SummaImgRgba p) {
    return ((uint32_t)p.r * 3u + (uint32_t)p.g * 5u + (uint32_t)p.b * 7u + (uint32_t)p.a * 11u) & 63u;
}

static SummaImageError summa_img__qoi_info(const uint8_t* data, size_t len, SummaImageInfo* out) {
    if (len < 14u) {
        return SUMMA_IMAGE_ERR_TRUNCATED;
    }
    if (data[0] != 'q' || data[1] != 'o' || data[2] != 'i' || data[3] != 'f') {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    uint8_t ch = data[12];
    if ((ch != 3u && ch != 4u) || data[13] > 1u) {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }
    out->width    = summa_img__u32be(data + 4u);
    out->height   = summa_img__u32be(data + 8u);
    out->channels = ch;
    out->format   = SUMMA_IMAGE_FORMAT_QOI;
    if (out->width == 0u || out->height == 0u) {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    return SUMMA_IMAGE_OK;
}

static SummaImage summa_img__qoi_decode(const uint8_t* data, size_t len, const SummaImageDecodeOptions* opts) {
    static const uint8_t QOI_END[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u};
    SummaImage           img        = {.format = SUMMA_IMAGE_FORMAT_QOI};
    SummaImageInfo       info       = {0};
    SummaImageError      err        = summa_img__qoi_info(data, len, &info);
    if (err != SUMMA_IMAGE_OK) {
        img.error = err;
        return img;
    }
    if (!summa_img__check_dims(info.width, info.height, opts, &err)) {
        img.error = err;
        return img;
    }
    if (len < 22u) {
        img.error = SUMMA_IMAGE_ERR_TRUNCATED;
        return img;
    }
    if (memcmp(data + len - 8u, QOI_END, 8u) != 0) {
        img.error = SUMMA_IMAGE_ERR_TRUNCATED;
        return img;
    }

    size_t   npix   = (size_t)info.width * (size_t)info.height;
    uint8_t* pixels = (uint8_t*)malloc(npix * (size_t)info.channels);
    if (pixels == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    SummaImgRgba index[64]  = {0};
    SummaImgRgba px         = {0u, 0u, 0u, 255u};
    size_t       pos        = 14u;
    size_t       stream_end = len - 8u;
    uint8_t      run        = 0u;

    for (size_t i = 0u; i < npix; i++) {
        if (run > 0u) {
            run--;
        } else {
            if (pos >= stream_end) {
                free(pixels);
                img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                return img;
            }
            uint8_t b1 = data[pos++];
            if (b1 == 0xFEu) {
                if (!summa_img__ok(stream_end, pos, 3u)) {
                    free(pixels);
                    img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                    return img;
                }
                px.r = data[pos++];
                px.g = data[pos++];
                px.b = data[pos++];
            } else if (b1 == 0xFFu) {
                if (!summa_img__ok(stream_end, pos, 4u)) {
                    free(pixels);
                    img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                    return img;
                }
                px.r = data[pos++];
                px.g = data[pos++];
                px.b = data[pos++];
                px.a = data[pos++];
            } else if ((b1 & 0xC0u) == 0x00u) {
                px = index[b1];
            } else if ((b1 & 0xC0u) == 0x40u) {
                px.r = (uint8_t)(px.r + ((b1 >> 4u) & 3u) - 2u);
                px.g = (uint8_t)(px.g + ((b1 >> 2u) & 3u) - 2u);
                px.b = (uint8_t)(px.b + (b1 & 3u) - 2u);
            } else if ((b1 & 0xC0u) == 0x80u) {
                if (!summa_img__ok(stream_end, pos, 1u)) {
                    free(pixels);
                    img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                    return img;
                }
                uint8_t b2 = data[pos++];
                int     vg = (int)(b1 & 0x3Fu) - 32;
                px.r       = (uint8_t)(((int)px.r + vg - 8 + (int)((b2 >> 4u) & 0x0Fu)) & 0xFF);
                px.g       = (uint8_t)(((int)px.g + vg) & 0xFF);
                px.b       = (uint8_t)(((int)px.b + vg - 8 + (int)(b2 & 0x0Fu)) & 0xFF);
            } else {
                run = (uint8_t)(b1 & 0x3Fu);
            }
            index[summa_img__qoi_hash(px)] = px;
        }

        uint8_t* dp = pixels + i * (size_t)info.channels;
        dp[0]       = px.r;
        dp[1]       = px.g;
        dp[2]       = px.b;
        if (info.channels == 4u) {
            dp[3] = px.a;
        }
    }

    uint8_t  out_ch   = (opts->desired_channels != 0u) ? opts->desired_channels : info.channels;
    uint8_t* final_px = summa_img__convert_channels(pixels, info.width, info.height, info.channels, out_ch);
    if (final_px == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    img.width    = info.width;
    img.height   = info.height;
    img.channels = out_ch;
    img.pixels   = final_px;
    img.error    = SUMMA_IMAGE_OK;
    return img;
}

static SummaImageEncodeResult summa_img__qoi_encode(const uint8_t* pixels, uint32_t w, uint32_t h, uint8_t channels) {
    SummaImageEncodeResult res    = {.format = SUMMA_IMAGE_FORMAT_QOI};
    uint8_t                qoi_ch = (channels == 1u || channels == 3u) ? 3u : 4u;
    size_t                 npix   = (size_t)w * (size_t)h;
    if (npix > (SIZE_MAX - 22u) / (size_t)(qoi_ch + 1u)) {
        res.error = SUMMA_IMAGE_ERR_LIMIT;
        return res;
    }

    uint8_t*       src_owned = nullptr;
    const uint8_t* src       = pixels;
    if (channels != qoi_ch) {
        src_owned = summa_img__convert_copy(pixels, w, h, channels, qoi_ch);
        if (src_owned == nullptr) {
            res.error = SUMMA_IMAGE_ERR_NOMEM;
            return res;
        }
        src = src_owned;
    }

    size_t   cap = 14u + npix * ((size_t)qoi_ch + 1u) + 8u;
    uint8_t* out = (uint8_t*)malloc(cap);
    if (out == nullptr) {
        free(src_owned);
        res.error = SUMMA_IMAGE_ERR_NOMEM;
        return res;
    }

    out[0] = 'q';
    out[1] = 'o';
    out[2] = 'i';
    out[3] = 'f';
    summa_img__put_u32be(out + 4u, w);
    summa_img__put_u32be(out + 8u, h);
    out[12] = qoi_ch;
    out[13] = 0u;

    size_t       pos       = 14u;
    SummaImgRgba index[64] = {0};
    SummaImgRgba prev      = {0u, 0u, 0u, 255u};
    uint8_t      run       = 0u;

    for (size_t i = 0u; i < npix; i++) {
        const uint8_t* sp = src + i * (size_t)qoi_ch;
        SummaImgRgba   px = {sp[0], sp[1], sp[2], (qoi_ch == 4u) ? sp[3] : 255u};

        if (px.r == prev.r && px.g == prev.g && px.b == prev.b && px.a == prev.a) {
            run++;
            if (run == 62u || i + 1u == npix) {
                out[pos++] = (uint8_t)(0xC0u | (run - 1u));
                run        = 0u;
            }
        } else {
            if (run > 0u) {
                out[pos++] = (uint8_t)(0xC0u | (run - 1u));
                run        = 0u;
            }
            uint32_t     hidx   = summa_img__qoi_hash(px);
            SummaImgRgba idx_px = index[hidx];
            if (idx_px.r == px.r && idx_px.g == px.g && idx_px.b == px.b && idx_px.a == px.a) {
                out[pos++] = (uint8_t)hidx;
            } else {
                index[hidx] = px;
                if (px.a == prev.a) {
                    int dr    = (int)(int8_t)(px.r - prev.r);
                    int dg    = (int)(int8_t)(px.g - prev.g);
                    int db    = (int)(int8_t)(px.b - prev.b);
                    int dr_dg = dr - dg;
                    int db_dg = db - dg;
                    if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
                        out[pos++] = (uint8_t)(0x40u | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2));
                    } else if (dg >= -32 && dg <= 31 && dr_dg >= -8 && dr_dg <= 7 && db_dg >= -8 && db_dg <= 7) {
                        out[pos++] = (uint8_t)(0x80u | (dg + 32));
                        out[pos++] = (uint8_t)(((dr_dg + 8) << 4) | (db_dg + 8));
                    } else {
                        out[pos++] = 0xFEu;
                        out[pos++] = px.r;
                        out[pos++] = px.g;
                        out[pos++] = px.b;
                    }
                } else {
                    out[pos++] = 0xFFu;
                    out[pos++] = px.r;
                    out[pos++] = px.g;
                    out[pos++] = px.b;
                    out[pos++] = px.a;
                }
            }
            prev = px;
        }
    }

    static const uint8_t QOI_END[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 1u};
    memcpy(out + pos, QOI_END, 8u);
    pos += 8u;

    free(src_owned);
    res.data  = out;
    res.len   = pos;
    res.error = SUMMA_IMAGE_OK;
    return res;
}

/* ── BMP ──────────────────────────────────────────────────────────────────── */

typedef struct {
    uint32_t width;
    uint32_t height;
    uint16_t bpp;
    uint32_t compression;
    uint32_t dib_size;
    uint32_t pixel_offset;
    uint32_t palette_off;
    uint32_t palette_entries;
    uint32_t palette_entry_sz;
    bool     top_down;
    uint32_t rmask;
    uint32_t gmask;
    uint32_t bmask;
    uint32_t amask;
} SummaImgBmpHdr;

static uint8_t summa_img__extract_mask(uint32_t v, uint32_t mask) {
    if (mask == 0u) {
        return 0u;
    }
    uint32_t m = mask;
    while ((m & 1u) == 0u) {
        m >>= 1u;
        v >>= 1u;
    }
    uint32_t max_val  = m;
    uint32_t isolated = (v & m);
    if (max_val == 255u) {
        return (uint8_t)isolated;
    }
    return (uint8_t)((isolated * 255u + max_val / 2u) / max_val);
}

static SummaImageError summa_img__bmp_parse_hdr(const uint8_t* data, size_t len, SummaImgBmpHdr* hdr) {
    memset(hdr, 0, sizeof(*hdr));
    if (len < 26u) {
        return SUMMA_IMAGE_ERR_TRUNCATED;
    }
    if (data[0] != 'B' || data[1] != 'M') {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }

    hdr->pixel_offset = summa_img__u32le(data + 10u);
    hdr->dib_size     = summa_img__u32le(data + 14u);
    if (hdr->dib_size != 12u && hdr->dib_size < 40u) {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }
    if (!summa_img__ok(len, 14u, hdr->dib_size)) {
        return SUMMA_IMAGE_ERR_TRUNCATED;
    }

    uint32_t clr_used = 0u;
    if (hdr->dib_size == 12u) {
        hdr->width            = summa_img__u16le(data + 18u);
        hdr->height           = summa_img__u16le(data + 20u);
        hdr->bpp              = summa_img__u16le(data + 24u);
        hdr->compression      = 0u;
        hdr->top_down         = false;
        hdr->palette_off      = 26u;
        hdr->palette_entry_sz = 3u;
    } else {
        int32_t ws = summa_img__i32le(data + 18u);
        int32_t hs = summa_img__i32le(data + 22u);
        if (ws <= 0 || hs == 0 || hs == INT32_MIN) {
            return SUMMA_IMAGE_ERR_CORRUPT;
        }
        hdr->width            = (uint32_t)ws;
        hdr->top_down         = (hs < 0);
        hdr->height           = (uint32_t)(hs < 0 ? -hs : hs);
        hdr->bpp              = summa_img__u16le(data + 28u);
        hdr->compression      = summa_img__u32le(data + 30u);
        clr_used              = summa_img__u32le(data + 46u);
        hdr->palette_off      = 14u + hdr->dib_size;
        hdr->palette_entry_sz = 4u;
    }

    if (hdr->width == 0u || hdr->height == 0u) {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }

    if (hdr->compression == 0u) {
        if (hdr->bpp != 1u && hdr->bpp != 4u && hdr->bpp != 8u && hdr->bpp != 16u && hdr->bpp != 24u &&
            hdr->bpp != 32u) {
            return SUMMA_IMAGE_ERR_UNSUPPORTED;
        }
        if (hdr->bpp == 16u) {
            hdr->rmask = 0x7C00u;
            hdr->gmask = 0x03E0u;
            hdr->bmask = 0x001Fu;
        }
    } else if (hdr->compression == 3u) {
        if (hdr->bpp != 16u && hdr->bpp != 32u) {
            return SUMMA_IMAGE_ERR_UNSUPPORTED;
        }
        if (!summa_img__ok(len, 54u, 12u)) {
            return SUMMA_IMAGE_ERR_TRUNCATED;
        }
        hdr->rmask = summa_img__u32le(data + 54u);
        hdr->gmask = summa_img__u32le(data + 58u);
        hdr->bmask = summa_img__u32le(data + 62u);
        if (hdr->dib_size >= 56u && summa_img__ok(len, 66u, 4u)) {
            hdr->amask = summa_img__u32le(data + 66u);
        }
        if (hdr->dib_size == 40u) {
            hdr->palette_off = 54u + 12u;
        }
    } else {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }

    if (hdr->bpp <= 8u) {
        uint32_t max_entries = 1u << hdr->bpp;
        hdr->palette_entries = (clr_used != 0u && clr_used < max_entries) ? clr_used : max_entries;
        if (!summa_img__ok(len, hdr->palette_off, (size_t)hdr->palette_entries * hdr->palette_entry_sz)) {
            return SUMMA_IMAGE_ERR_TRUNCATED;
        }
    }

    return SUMMA_IMAGE_OK;
}

static SummaImage summa_img__bmp_decode(const uint8_t* data, size_t len, const SummaImageDecodeOptions* opts) {
    SummaImage      img = {.format = SUMMA_IMAGE_FORMAT_BMP};
    SummaImgBmpHdr  hdr = {0};
    SummaImageError err = summa_img__bmp_parse_hdr(data, len, &hdr);
    if (err != SUMMA_IMAGE_OK) {
        img.error = err;
        return img;
    }
    if (!summa_img__check_dims(hdr.width, hdr.height, opts, &err)) {
        img.error = err;
        return img;
    }

    size_t row_bits  = (size_t)hdr.width * (size_t)hdr.bpp;
    size_t row_bytes = ((row_bits + 31u) / 32u) * 4u;
    if (!summa_img__ok(len, hdr.pixel_offset, row_bytes * (size_t)hdr.height)) {
        img.error = SUMMA_IMAGE_ERR_TRUNCATED;
        return img;
    }

    bool has_alpha =
        (hdr.bpp == 32u && (hdr.compression == 0u || hdr.amask != 0u)) || (hdr.bpp == 16u && hdr.amask != 0u);
    uint8_t  src_ch = has_alpha ? 4u : 3u;
    size_t   npix   = (size_t)hdr.width * (size_t)hdr.height;
    uint8_t* pixels = (uint8_t*)malloc(npix * (size_t)src_ch);
    if (pixels == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    bool any_nonzero_alpha = false;

    for (uint32_t y = 0u; y < hdr.height; y++) {
        uint32_t       src_y = hdr.top_down ? y : (hdr.height - 1u - y);
        const uint8_t* row   = data + hdr.pixel_offset + (size_t)src_y * row_bytes;
        uint8_t*       dst   = pixels + (size_t)y * (size_t)hdr.width * (size_t)src_ch;

        for (uint32_t x = 0u; x < hdr.width; x++) {
            uint8_t r = 0u, g = 0u, b = 0u, a = 255u;
            if (hdr.bpp <= 8u) {
                uint32_t idx = 0u;
                if (hdr.bpp == 8u) {
                    idx = row[x];
                } else if (hdr.bpp == 4u) {
                    idx = (x & 1u) ? (row[x / 2u] & 0x0Fu) : (row[x / 2u] >> 4u);
                } else {
                    idx = (row[x / 8u] >> (7u - (x & 7u))) & 1u;
                }
                if (idx < hdr.palette_entries) {
                    const uint8_t* pal = data + hdr.palette_off + (size_t)idx * hdr.palette_entry_sz;
                    b                  = pal[0];
                    g                  = pal[1];
                    r                  = pal[2];
                }
            } else if (hdr.bpp == 16u) {
                uint16_t v = summa_img__u16le(row + (size_t)x * 2u);
                r          = summa_img__extract_mask(v, hdr.rmask);
                g          = summa_img__extract_mask(v, hdr.gmask);
                b          = summa_img__extract_mask(v, hdr.bmask);
                if (hdr.amask != 0u) {
                    a = summa_img__extract_mask(v, hdr.amask);
                    if (a != 0u) {
                        any_nonzero_alpha = true;
                    }
                }
            } else if (hdr.bpp == 24u) {
                const uint8_t* sp = row + (size_t)x * 3u;
                b                 = sp[0];
                g                 = sp[1];
                r                 = sp[2];
            } else {
                uint32_t v = summa_img__u32le(row + (size_t)x * 4u);
                if (hdr.compression == 0u) {
                    b = (uint8_t)v;
                    g = (uint8_t)(v >> 8u);
                    r = (uint8_t)(v >> 16u);
                    a = (uint8_t)(v >> 24u);
                } else {
                    r = summa_img__extract_mask(v, hdr.rmask);
                    g = summa_img__extract_mask(v, hdr.gmask);
                    b = summa_img__extract_mask(v, hdr.bmask);
                    a = (hdr.amask != 0u) ? summa_img__extract_mask(v, hdr.amask) : 255u;
                }
                if (a != 0u) {
                    any_nonzero_alpha = true;
                }
            }

            uint8_t* dp = dst + (size_t)x * (size_t)src_ch;
            dp[0]       = r;
            dp[1]       = g;
            dp[2]       = b;
            if (src_ch == 4u) {
                dp[3] = a;
            }
        }
    }

    if (src_ch == 4u && hdr.compression == 0u && !any_nonzero_alpha) {
        for (size_t i = 0u; i < npix; i++) {
            pixels[i * 4u + 3u] = 255u;
        }
    }

    uint8_t  out_ch   = (opts->desired_channels != 0u) ? opts->desired_channels : src_ch;
    uint8_t* final_px = summa_img__convert_channels(pixels, hdr.width, hdr.height, src_ch, out_ch);
    if (final_px == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    img.width    = hdr.width;
    img.height   = hdr.height;
    img.channels = out_ch;
    img.pixels   = final_px;
    img.error    = SUMMA_IMAGE_OK;
    return img;
}

static SummaImageEncodeResult summa_img__bmp_encode(const uint8_t* pixels, uint32_t w, uint32_t h, uint8_t channels) {
    SummaImageEncodeResult res    = {.format = SUMMA_IMAGE_FORMAT_BMP};
    uint8_t                bmp_ch = (channels == 2u || channels == 4u) ? 4u : 3u;
    size_t                 row_sz = (((size_t)w * (size_t)bmp_ch + 3u) & ~(size_t)3u);
    if (row_sz > (SIZE_MAX - 54u) / (size_t)h || row_sz * (size_t)h > UINT32_MAX - 54u) {
        res.error = SUMMA_IMAGE_ERR_LIMIT;
        return res;
    }

    size_t   img_bytes = row_sz * (size_t)h;
    size_t   total     = 54u + img_bytes;
    uint8_t* out       = (uint8_t*)calloc(1u, total);
    if (out == nullptr) {
        res.error = SUMMA_IMAGE_ERR_NOMEM;
        return res;
    }

    out[0] = 'B';
    out[1] = 'M';
    summa_img__put_u32le(out + 2u, (uint32_t)total);
    summa_img__put_u32le(out + 10u, 54u);
    summa_img__put_u32le(out + 14u, 40u);
    summa_img__put_u32le(out + 18u, w);
    summa_img__put_u32le(out + 22u, h);
    summa_img__put_u16le(out + 26u, 1u);
    summa_img__put_u16le(out + 28u, (uint16_t)(bmp_ch * 8u));
    summa_img__put_u32le(out + 34u, (uint32_t)img_bytes);

    for (uint32_t y = 0u; y < h; y++) {
        const uint8_t* src_row = pixels + (size_t)(h - 1u - y) * (size_t)w * (size_t)channels;
        uint8_t*       dst_row = out + 54u + (size_t)y * row_sz;
        for (uint32_t x = 0u; x < w; x++) {
            const uint8_t* sp = src_row + (size_t)x * (size_t)channels;
            uint8_t        r  = sp[0];
            uint8_t        g  = (channels >= 3u) ? sp[1] : sp[0];
            uint8_t        b  = (channels >= 3u) ? sp[2] : sp[0];
            uint8_t        a  = (channels == 4u) ? sp[3] : ((channels == 2u) ? sp[1] : 255u);
            uint8_t*       dp = dst_row + (size_t)x * (size_t)bmp_ch;
            dp[0]             = b;
            dp[1]             = g;
            dp[2]             = r;
            if (bmp_ch == 4u) {
                dp[3] = a;
            }
        }
    }

    res.data  = out;
    res.len   = total;
    res.error = SUMMA_IMAGE_OK;
    return res;
}

/* ── TGA ──────────────────────────────────────────────────────────────────── */

typedef struct {
    uint8_t  id_len;
    uint8_t  cmap_type;
    uint8_t  img_type;
    uint16_t cmap_first;
    uint16_t cmap_len;
    uint8_t  cmap_bpp;
    uint16_t width;
    uint16_t height;
    uint8_t  bpp;
    uint8_t  desc;
    size_t   cmap_off;
    size_t   data_off;
} SummaImgTgaHdr;

static SummaImageError summa_img__tga_parse_hdr(const uint8_t* data, size_t len, SummaImgTgaHdr* hdr) {
    memset(hdr, 0, sizeof(*hdr));
    if (len < 18u) {
        return SUMMA_IMAGE_ERR_TRUNCATED;
    }
    hdr->id_len     = data[0];
    hdr->cmap_type  = data[1];
    hdr->img_type   = data[2];
    hdr->cmap_first = summa_img__u16le(data + 3u);
    hdr->cmap_len   = summa_img__u16le(data + 5u);
    hdr->cmap_bpp   = data[7];
    hdr->width      = summa_img__u16le(data + 12u);
    hdr->height     = summa_img__u16le(data + 14u);
    hdr->bpp        = data[16];
    hdr->desc       = data[17];

    if (hdr->width == 0u || hdr->height == 0u || hdr->cmap_type > 1u) {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    if (hdr->img_type != 1u && hdr->img_type != 2u && hdr->img_type != 3u && hdr->img_type != 9u &&
        hdr->img_type != 10u && hdr->img_type != 11u) {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }
    if (hdr->bpp != 8u && hdr->bpp != 15u && hdr->bpp != 16u && hdr->bpp != 24u && hdr->bpp != 32u) {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }

    size_t pos = 18u;
    if (!summa_img__ok(len, pos, hdr->id_len)) {
        return SUMMA_IMAGE_ERR_TRUNCATED;
    }
    pos += hdr->id_len;
    hdr->cmap_off = pos;

    if (hdr->cmap_type == 1u) {
        if (hdr->cmap_bpp != 15u && hdr->cmap_bpp != 16u && hdr->cmap_bpp != 24u && hdr->cmap_bpp != 32u) {
            return SUMMA_IMAGE_ERR_UNSUPPORTED;
        }
        size_t entry_sz = (hdr->cmap_bpp + 7u) / 8u;
        size_t cmap_sz  = (size_t)hdr->cmap_len * entry_sz;
        if (!summa_img__ok(len, pos, cmap_sz)) {
            return SUMMA_IMAGE_ERR_TRUNCATED;
        }
        pos += cmap_sz;
    } else if (hdr->img_type == 1u || hdr->img_type == 9u) {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    if ((hdr->img_type == 1u || hdr->img_type == 9u) && hdr->bpp != 8u && hdr->bpp != 16u) {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }

    hdr->data_off = pos;
    return SUMMA_IMAGE_OK;
}

static void summa_img__tga_unpack(const uint8_t* p, uint8_t bpp, bool is_gray, SummaImgRgba* out) {
    if (bpp == 8u) {
        out->r = out->g = out->b = p[0];
        out->a                   = 255u;
        (void)is_gray;
    } else if (bpp == 15u || bpp == 16u) {
        uint16_t v = summa_img__u16le(p);
        out->b     = (uint8_t)(((v & 0x001Fu) * 255u + 15u) / 31u);
        out->g     = (uint8_t)((((v >> 5u) & 0x001Fu) * 255u + 15u) / 31u);
        out->r     = (uint8_t)((((v >> 10u) & 0x001Fu) * 255u + 15u) / 31u);
        out->a     = (bpp == 16u && (v & 0x8000u) == 0u) ? 0u : 255u;
    } else if (bpp == 24u) {
        out->b = p[0];
        out->g = p[1];
        out->r = p[2];
        out->a = 255u;
    } else {
        out->b = p[0];
        out->g = p[1];
        out->r = p[2];
        out->a = p[3];
    }
}

static bool
summa_img__tga_read_px(const uint8_t* data, size_t len, size_t* pos, const SummaImgTgaHdr* hdr, SummaImgRgba* out) {
    size_t px_bytes = ((size_t)hdr->bpp + 7u) / 8u;
    if (!summa_img__ok(len, *pos, px_bytes)) {
        return false;
    }
    const uint8_t* p = data + *pos;
    *pos += px_bytes;

    if (hdr->img_type == 1u || hdr->img_type == 9u) {
        uint32_t idx = (hdr->bpp == 8u) ? (uint32_t)p[0] : (uint32_t)summa_img__u16le(p);
        if (idx < hdr->cmap_first || idx >= (uint32_t)hdr->cmap_first + (uint32_t)hdr->cmap_len) {
            *out = (SummaImgRgba){0u, 0u, 0u, 255u};
            return true;
        }
        size_t         entry_sz = ((size_t)hdr->cmap_bpp + 7u) / 8u;
        const uint8_t* cp       = data + hdr->cmap_off + (size_t)(idx - hdr->cmap_first) * entry_sz;
        summa_img__tga_unpack(cp, hdr->cmap_bpp, false, out);
        return true;
    }

    summa_img__tga_unpack(p, hdr->bpp, hdr->img_type == 3u || hdr->img_type == 11u, out);
    return true;
}

static SummaImage summa_img__tga_decode(const uint8_t* data, size_t len, const SummaImageDecodeOptions* opts) {
    SummaImage      img = {.format = SUMMA_IMAGE_FORMAT_TGA};
    SummaImgTgaHdr  hdr = {0};
    SummaImageError err = summa_img__tga_parse_hdr(data, len, &hdr);
    if (err != SUMMA_IMAGE_OK) {
        img.error = err;
        return img;
    }
    if (!summa_img__check_dims(hdr.width, hdr.height, opts, &err)) {
        img.error = err;
        return img;
    }

    bool    is_gray  = (hdr.img_type == 3u || hdr.img_type == 11u) && hdr.bpp == 8u;
    bool    is_cmap  = (hdr.img_type == 1u || hdr.img_type == 9u);
    uint8_t eff_bpp  = is_cmap ? hdr.cmap_bpp : hdr.bpp;
    bool    has_alph = (!is_gray) && (eff_bpp == 32u || (eff_bpp == 16u && (hdr.desc & 0x0Fu) != 0u));
    uint8_t src_ch   = is_gray ? 1u : (has_alph ? 4u : 3u);
    size_t  npix     = (size_t)hdr.width * (size_t)hdr.height;

    uint8_t* pixels = (uint8_t*)malloc(npix * (size_t)src_ch);
    if (pixels == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    bool   top_down  = (hdr.desc & 0x20u) != 0u;
    bool   rtl       = (hdr.desc & 0x10u) != 0u;
    bool   is_rle    = (hdr.img_type >= 9u);
    size_t pos       = hdr.data_off;
    size_t written   = 0u;
    bool   any_alpha = false;

    while (written < npix) {
        uint32_t     pkt_count = 1u;
        bool         rle_run   = false;
        SummaImgRgba rle_px    = {0};

        if (is_rle) {
            if (!summa_img__ok(len, pos, 1u)) {
                free(pixels);
                img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                return img;
            }
            uint8_t pkt = data[pos++];
            pkt_count   = (uint32_t)(pkt & 0x7Fu) + 1u;
            if (written + (size_t)pkt_count > npix) {
                free(pixels);
                img.error = SUMMA_IMAGE_ERR_CORRUPT;
                return img;
            }
            rle_run = (pkt & 0x80u) != 0u;
            if (rle_run && !summa_img__tga_read_px(data, len, &pos, &hdr, &rle_px)) {
                free(pixels);
                img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                return img;
            }
        } else {
            pkt_count = (uint32_t)(npix - written);
        }

        for (uint32_t k = 0u; k < pkt_count; k++) {
            SummaImgRgba px = rle_px;
            if (!rle_run && !summa_img__tga_read_px(data, len, &pos, &hdr, &px)) {
                free(pixels);
                img.error = SUMMA_IMAGE_ERR_TRUNCATED;
                return img;
            }
            if (has_alph && px.a != 0u) {
                any_alpha = true;
            }

            uint32_t lx    = (uint32_t)(written % hdr.width);
            uint32_t ly    = (uint32_t)(written / hdr.width);
            uint32_t dst_x = rtl ? (hdr.width - 1u - lx) : lx;
            uint32_t dst_y = top_down ? ly : (hdr.height - 1u - ly);
            uint8_t* dp    = pixels + ((size_t)dst_y * (size_t)hdr.width + (size_t)dst_x) * (size_t)src_ch;
            dp[0]          = px.r;
            if (src_ch >= 3u) {
                dp[1] = px.g;
                dp[2] = px.b;
            }
            if (src_ch == 4u) {
                dp[3] = (eff_bpp == 16u && (hdr.desc & 0x0Fu) == 0u) ? 255u : px.a;
            }
            written++;
        }
    }

    if (src_ch == 4u && (hdr.desc & 0x0Fu) == 0u && !any_alpha) {
        for (size_t i = 0u; i < npix; i++) {
            pixels[i * 4u + 3u] = 255u;
        }
    }

    uint8_t  out_ch   = (opts->desired_channels != 0u) ? opts->desired_channels : src_ch;
    uint8_t* final_px = summa_img__convert_channels(pixels, hdr.width, hdr.height, src_ch, out_ch);
    if (final_px == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    img.width    = hdr.width;
    img.height   = hdr.height;
    img.channels = out_ch;
    img.pixels   = final_px;
    img.error    = SUMMA_IMAGE_OK;
    return img;
}

static SummaImageEncodeResult summa_img__tga_encode(const uint8_t* pixels, uint32_t w, uint32_t h, uint8_t channels) {
    SummaImageEncodeResult res = {.format = SUMMA_IMAGE_FORMAT_TGA};
    if (w > 65535u || h > 65535u) {
        res.error = SUMMA_IMAGE_ERR_LIMIT;
        return res;
    }

    uint8_t tga_ch   = (channels == 1u) ? 1u : ((channels == 2u || channels == 4u) ? 4u : 3u);
    uint8_t img_type = (tga_ch == 1u) ? 11u : 10u; /* top-down RLE */
    size_t  npix     = (size_t)w * (size_t)h;
    if (npix > (SIZE_MAX - 18u) / ((size_t)tga_ch + 1u)) {
        res.error = SUMMA_IMAGE_ERR_LIMIT;
        return res;
    }

    size_t   cap = 18u + npix * ((size_t)tga_ch + 1u);
    uint8_t* out = (uint8_t*)calloc(1u, cap);
    if (out == nullptr) {
        res.error = SUMMA_IMAGE_ERR_NOMEM;
        return res;
    }

    out[2] = img_type;
    summa_img__put_u16le(out + 12u, (uint16_t)w);
    summa_img__put_u16le(out + 14u, (uint16_t)h);
    out[16] = (uint8_t)(tga_ch * 8u);
    out[17] = (tga_ch == 4u) ? 0x28u : 0x20u;

    size_t pos = 18u;
    size_t i   = 0u;
    while (i < npix) {
        const uint8_t* p0 = pixels + i * (size_t)channels;
        /* Count identical run length */
        size_t run = 1u;
        while (run < 128u && i + run < npix &&
               memcmp(p0, pixels + (i + run) * (size_t)channels, (size_t)channels) == 0) {
            run++;
        }

        if (run > 1u) {
            out[pos++] = (uint8_t)(0x80u | (run - 1u));
            if (tga_ch == 1u) {
                out[pos++] = p0[0];
            } else {
                out[pos++] = (channels >= 3u) ? p0[2] : p0[0];
                out[pos++] = (channels >= 3u) ? p0[1] : p0[0];
                out[pos++] = p0[0];
                if (tga_ch == 4u) {
                    out[pos++] = (channels == 4u) ? p0[3] : p0[1];
                }
            }
            i += run;
        } else {
            size_t raw = 1u;
            while (raw < 128u && i + raw < npix) {
                const uint8_t* pa = pixels + (i + raw) * (size_t)channels;
                if (i + raw + 1u < npix &&
                    memcmp(pa, pixels + (i + raw + 1u) * (size_t)channels, (size_t)channels) == 0) {
                    break;
                }
                raw++;
            }
            out[pos++] = (uint8_t)(raw - 1u);
            for (size_t k = 0u; k < raw; k++) {
                const uint8_t* pk = pixels + (i + k) * (size_t)channels;
                if (tga_ch == 1u) {
                    out[pos++] = pk[0];
                } else {
                    out[pos++] = (channels >= 3u) ? pk[2] : pk[0];
                    out[pos++] = (channels >= 3u) ? pk[1] : pk[0];
                    out[pos++] = pk[0];
                    if (tga_ch == 4u) {
                        out[pos++] = (channels == 4u) ? pk[3] : pk[1];
                    }
                }
            }
            i += raw;
        }
    }

    res.data  = out;
    res.len   = pos;
    res.error = SUMMA_IMAGE_OK;
    return res;
}

/* ── Netpbm (P2 / P3 / P5 / P6) ───────────────────────────────────────────── */

static bool summa_img__pnm_skip_ws_comments(const uint8_t* data, size_t len, size_t* pos) {
    while (*pos < len) {
        uint8_t c = data[*pos];
        if (summa_img__is_ws(c)) {
            (*pos)++;
        } else if (c == '#') {
            while (*pos < len && data[*pos] != '\n') {
                (*pos)++;
            }
        } else {
            return true;
        }
    }
    return false;
}

static bool summa_img__pnm_next_u32(const uint8_t* data, size_t len, size_t* pos, uint32_t* out) {
    if (!summa_img__pnm_skip_ws_comments(data, len, pos)) {
        return false;
    }
    if (*pos >= len || data[*pos] < '0' || data[*pos] > '9') {
        return false;
    }
    uint64_t val = 0u;
    while (*pos < len && data[*pos] >= '0' && data[*pos] <= '9') {
        val = val * 10u + (uint64_t)(data[*pos] - '0');
        if (val > 0xFFFFFFFFu) {
            return false;
        }
        (*pos)++;
    }
    *out = (uint32_t)val;
    return true;
}

typedef struct {
    uint8_t  kind; /* '2', '3', '5', '6' */
    uint32_t width;
    uint32_t height;
    uint32_t maxval;
    size_t   data_off;
} SummaImgPnmHdr;

static SummaImageError summa_img__pnm_parse_hdr(const uint8_t* data, size_t len, SummaImgPnmHdr* hdr) {
    memset(hdr, 0, sizeof(*hdr));
    if (len < 3u || data[0] != 'P') {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    hdr->kind = data[1];
    if (hdr->kind != '2' && hdr->kind != '3' && hdr->kind != '5' && hdr->kind != '6') {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }
    size_t pos = 2u;
    if (!summa_img__pnm_next_u32(data, len, &pos, &hdr->width) ||
        !summa_img__pnm_next_u32(data, len, &pos, &hdr->height) ||
        !summa_img__pnm_next_u32(data, len, &pos, &hdr->maxval)) {
        return (pos >= len) ? SUMMA_IMAGE_ERR_TRUNCATED : SUMMA_IMAGE_ERR_CORRUPT;
    }
    if (hdr->width == 0u || hdr->height == 0u || hdr->maxval == 0u || hdr->maxval > 65535u) {
        return SUMMA_IMAGE_ERR_CORRUPT;
    }
    if (hdr->kind == '5' || hdr->kind == '6') {
        /* Binary Netpbm consumes strictly one whitespace byte after maxval. */
        if (pos >= len) {
            return SUMMA_IMAGE_ERR_TRUNCATED;
        }
        if (!summa_img__is_ws(data[pos])) {
            return SUMMA_IMAGE_ERR_CORRUPT;
        }
        pos++;
    }
    hdr->data_off = pos;
    return SUMMA_IMAGE_OK;
}

static uint8_t summa_img__pnm_scale(uint32_t v, uint32_t maxval) {
    if (maxval == 255u) {
        return (uint8_t)v;
    }
    return (uint8_t)((v * 255u + maxval / 2u) / maxval);
}

static SummaImage summa_img__pnm_decode(const uint8_t* data, size_t len, const SummaImageDecodeOptions* opts) {
    SummaImage      img = {.format = SUMMA_IMAGE_FORMAT_PNM};
    SummaImgPnmHdr  hdr = {0};
    SummaImageError err = summa_img__pnm_parse_hdr(data, len, &hdr);
    if (err != SUMMA_IMAGE_OK) {
        img.error = err;
        return img;
    }
    if (!summa_img__check_dims(hdr.width, hdr.height, opts, &err)) {
        img.error = err;
        return img;
    }

    uint8_t  src_ch   = (hdr.kind == '2' || hdr.kind == '5') ? 1u : 3u;
    size_t   nsamples = (size_t)hdr.width * (size_t)hdr.height * (size_t)src_ch;
    uint8_t* pixels   = (uint8_t*)malloc(nsamples);
    if (pixels == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    if (hdr.kind == '5' || hdr.kind == '6') {
        size_t bps = (hdr.maxval <= 255u) ? 1u : 2u;
        if (!summa_img__ok(len, hdr.data_off, nsamples * bps)) {
            free(pixels);
            img.error = SUMMA_IMAGE_ERR_TRUNCATED;
            return img;
        }
        const uint8_t* sp = data + hdr.data_off;
        for (size_t i = 0u; i < nsamples; i++) {
            uint32_t v = (bps == 1u) ? (uint32_t)sp[i] : (uint32_t)summa_img__u16be(sp + i * 2u);
            if (v > hdr.maxval) {
                v = hdr.maxval;
            }
            pixels[i] = summa_img__pnm_scale(v, hdr.maxval);
        }
    } else {
        size_t pos = hdr.data_off;
        for (size_t i = 0u; i < nsamples; i++) {
            uint32_t v = 0u;
            if (!summa_img__pnm_next_u32(data, len, &pos, &v)) {
                free(pixels);
                img.error = (pos >= len) ? SUMMA_IMAGE_ERR_TRUNCATED : SUMMA_IMAGE_ERR_CORRUPT;
                return img;
            }
            if (v > hdr.maxval) {
                free(pixels);
                img.error = SUMMA_IMAGE_ERR_CORRUPT;
                return img;
            }
            pixels[i] = summa_img__pnm_scale(v, hdr.maxval);
        }
    }

    uint8_t  out_ch   = (opts->desired_channels != 0u) ? opts->desired_channels : src_ch;
    uint8_t* final_px = summa_img__convert_channels(pixels, hdr.width, hdr.height, src_ch, out_ch);
    if (final_px == nullptr) {
        img.error = SUMMA_IMAGE_ERR_NOMEM;
        return img;
    }

    img.width    = hdr.width;
    img.height   = hdr.height;
    img.channels = out_ch;
    img.pixels   = final_px;
    img.error    = SUMMA_IMAGE_OK;
    return img;
}

static SummaImageEncodeResult summa_img__pnm_encode(const uint8_t* pixels, uint32_t w, uint32_t h, uint8_t channels) {
    SummaImageEncodeResult res    = {.format = SUMMA_IMAGE_FORMAT_PNM};
    uint8_t                pnm_ch = (channels == 1u) ? 1u : 3u;
    size_t                 npix   = (size_t)w * (size_t)h;
    if (npix > (SIZE_MAX - 64u) / (size_t)pnm_ch) {
        res.error = SUMMA_IMAGE_ERR_LIMIT;
        return res;
    }

    char hdr[64];
    int  hlen = snprintf(hdr, sizeof(hdr), "P%c\n%u %u\n255\n", (pnm_ch == 1u) ? '5' : '6', w, h);
    if (hlen <= 0) {
        res.error = SUMMA_IMAGE_ERR_INVALID_ARG;
        return res;
    }

    size_t   payload = npix * (size_t)pnm_ch;
    uint8_t* out     = (uint8_t*)malloc((size_t)hlen + payload);
    if (out == nullptr) {
        res.error = SUMMA_IMAGE_ERR_NOMEM;
        return res;
    }
    memcpy(out, hdr, (size_t)hlen);

    if (channels == pnm_ch) {
        memcpy(out + hlen, pixels, payload);
    } else {
        uint8_t* converted = summa_img__convert_copy(pixels, w, h, channels, pnm_ch);
        if (converted == nullptr) {
            free(out);
            res.error = SUMMA_IMAGE_ERR_NOMEM;
            return res;
        }
        memcpy(out + hlen, converted, payload);
        free(converted);
    }

    res.data  = out;
    res.len   = (size_t)hlen + payload;
    res.error = SUMMA_IMAGE_OK;
    return res;
}

/* ── Unified API ──────────────────────────────────────────────────────────── */

SummaImageError summa_image_info(const uint8_t* data, size_t len, SummaImageInfo* out_info) {
    if (data == nullptr || out_info == nullptr) {
        return SUMMA_IMAGE_ERR_INVALID_ARG;
    }
    memset(out_info, 0, sizeof(*out_info));

    SummaImageFormat fmt = summa_image_detect(data, len);
    if (fmt == SUMMA_IMAGE_FORMAT_UNKNOWN) {
        return SUMMA_IMAGE_ERR_UNSUPPORTED;
    }

    if (fmt == SUMMA_IMAGE_FORMAT_PNG) {
        SummaPngInfo  pi  = {0};
        SummaPngError err = summa_png_info(data, len, &pi);
        if (err != SUMMA_PNG_OK) {
            return summa_img__map_png_err(err);
        }
        out_info->width    = pi.width;
        out_info->height   = pi.height;
        out_info->channels = pi.native_channels;
        out_info->format   = SUMMA_IMAGE_FORMAT_PNG;
        return SUMMA_IMAGE_OK;
    }

    if (fmt == SUMMA_IMAGE_FORMAT_QOI) {
        return summa_img__qoi_info(data, len, out_info);
    }

    if (fmt == SUMMA_IMAGE_FORMAT_BMP) {
        SummaImgBmpHdr  hdr = {0};
        SummaImageError err = summa_img__bmp_parse_hdr(data, len, &hdr);
        if (err != SUMMA_IMAGE_OK) {
            return err;
        }
        out_info->width    = hdr.width;
        out_info->height   = hdr.height;
        out_info->channels = (hdr.bpp == 32u && (hdr.compression == 0u || hdr.amask != 0u)) ? 4u : 3u;
        out_info->format   = SUMMA_IMAGE_FORMAT_BMP;
        return SUMMA_IMAGE_OK;
    }

    if (fmt == SUMMA_IMAGE_FORMAT_TGA) {
        SummaImgTgaHdr  hdr = {0};
        SummaImageError err = summa_img__tga_parse_hdr(data, len, &hdr);
        if (err != SUMMA_IMAGE_OK) {
            return err;
        }
        bool    is_gray    = (hdr.img_type == 3u || hdr.img_type == 11u) && hdr.bpp == 8u;
        bool    is_cmap    = (hdr.img_type == 1u || hdr.img_type == 9u);
        uint8_t ebpp       = is_cmap ? hdr.cmap_bpp : hdr.bpp;
        out_info->width    = hdr.width;
        out_info->height   = hdr.height;
        out_info->channels = is_gray ? 1u : ((ebpp == 32u || (ebpp == 16u && (hdr.desc & 0x0Fu) != 0u)) ? 4u : 3u);
        out_info->format   = SUMMA_IMAGE_FORMAT_TGA;
        return SUMMA_IMAGE_OK;
    }

    SummaImgPnmHdr  hdr = {0};
    SummaImageError err = summa_img__pnm_parse_hdr(data, len, &hdr);
    if (err != SUMMA_IMAGE_OK) {
        return err;
    }
    out_info->width    = hdr.width;
    out_info->height   = hdr.height;
    out_info->channels = (hdr.kind == '2' || hdr.kind == '5') ? 1u : 3u;
    out_info->format   = SUMMA_IMAGE_FORMAT_PNM;
    return SUMMA_IMAGE_OK;
}

SummaImage summa_image_decode(const uint8_t* data, size_t len, const SummaImageDecodeOptions* opts) {
    SummaImageDecodeOptions o = summa_img__resolve_opts(opts);
    if (data == nullptr || len == 0u || o.desired_channels > 4u) {
        return (SummaImage){.error = SUMMA_IMAGE_ERR_INVALID_ARG};
    }

    SummaImageFormat fmt = summa_image_detect(data, len);
    if (fmt == SUMMA_IMAGE_FORMAT_UNKNOWN) {
        return (SummaImage){.error = SUMMA_IMAGE_ERR_UNSUPPORTED};
    }

    if (fmt == SUMMA_IMAGE_FORMAT_PNG) {
        SummaPngDecodeOptions po = summa_png_decode_options_default();
        po.desired_channels      = o.desired_channels;
        po.max_width             = o.max_width;
        po.max_height            = o.max_height;
        po.max_pixels            = o.max_pixels;
        SummaPngImage pi         = summa_png_decode(data, len, &po);
        if (pi.error != SUMMA_PNG_OK) {
            SummaImageError mapped = summa_img__map_png_err(pi.error);
            summa_png_image_free(&pi);
            return (SummaImage){.format = SUMMA_IMAGE_FORMAT_PNG, .error = mapped};
        }
        return (SummaImage){
            .width    = pi.width,
            .height   = pi.height,
            .channels = pi.channels,
            .format   = SUMMA_IMAGE_FORMAT_PNG,
            .pixels   = pi.pixels,
            .error    = SUMMA_IMAGE_OK,
        };
    }

    if (fmt == SUMMA_IMAGE_FORMAT_QOI) {
        return summa_img__qoi_decode(data, len, &o);
    }
    if (fmt == SUMMA_IMAGE_FORMAT_BMP) {
        return summa_img__bmp_decode(data, len, &o);
    }
    if (fmt == SUMMA_IMAGE_FORMAT_TGA) {
        return summa_img__tga_decode(data, len, &o);
    }
    return summa_img__pnm_decode(data, len, &o);
}

SummaImage summa_image_read_file(const char* path, const SummaImageDecodeOptions* opts) {
    if (path == nullptr) {
        return (SummaImage){.error = SUMMA_IMAGE_ERR_INVALID_ARG};
    }
    FILE* f = fopen(path, "rb");
    if (f == nullptr) {
        return (SummaImage){.error = SUMMA_IMAGE_ERR_IO};
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return (SummaImage){.error = SUMMA_IMAGE_ERR_IO};
    }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return (SummaImage){.error = SUMMA_IMAGE_ERR_IO};
    }
    uint8_t* bytes = (uint8_t*)malloc((size_t)sz);
    if (bytes == nullptr) {
        fclose(f);
        return (SummaImage){.error = SUMMA_IMAGE_ERR_NOMEM};
    }
    size_t n = fread(bytes, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(bytes);
        return (SummaImage){.error = SUMMA_IMAGE_ERR_IO};
    }
    SummaImage res = summa_image_decode(bytes, n, opts);
    free(bytes);
    return res;
}

SummaImageEncodeResult
summa_image_encode(SummaImageFormat fmt, const uint8_t* pixels, uint32_t width, uint32_t height, uint8_t channels) {
    if (pixels == nullptr || width == 0u || height == 0u || channels < 1u || channels > 4u) {
        return (SummaImageEncodeResult){.format = fmt, .error = SUMMA_IMAGE_ERR_INVALID_ARG};
    }
    if ((size_t)width > SIZE_MAX / (size_t)height || (size_t)width * (size_t)height > SIZE_MAX / 4u) {
        return (SummaImageEncodeResult){.format = fmt, .error = SUMMA_IMAGE_ERR_LIMIT};
    }

    if (fmt == SUMMA_IMAGE_FORMAT_PNG) {
        SummaPngEncodeOptions po = summa_png_encode_options_default();
        SummaPngEncodeResult  pr = summa_png_encode(pixels, width, height, channels, &po);
        if (pr.error != SUMMA_PNG_OK) {
            SummaImageError mapped = summa_img__map_png_err(pr.error);
            summa_png_encode_result_free(&pr);
            return (SummaImageEncodeResult){.format = SUMMA_IMAGE_FORMAT_PNG, .error = mapped};
        }
        return (SummaImageEncodeResult){
            .data   = pr.data,
            .len    = pr.len,
            .format = SUMMA_IMAGE_FORMAT_PNG,
            .error  = SUMMA_IMAGE_OK,
        };
    }

    if (fmt == SUMMA_IMAGE_FORMAT_QOI) {
        return summa_img__qoi_encode(pixels, width, height, channels);
    }
    if (fmt == SUMMA_IMAGE_FORMAT_BMP) {
        return summa_img__bmp_encode(pixels, width, height, channels);
    }
    if (fmt == SUMMA_IMAGE_FORMAT_TGA) {
        return summa_img__tga_encode(pixels, width, height, channels);
    }
    if (fmt == SUMMA_IMAGE_FORMAT_PNM) {
        return summa_img__pnm_encode(pixels, width, height, channels);
    }
    return (SummaImageEncodeResult){.format = fmt, .error = SUMMA_IMAGE_ERR_UNSUPPORTED};
}

SummaImageError summa_image_write_file(
    const char* path, SummaImageFormat fmt, const uint8_t* pixels, uint32_t width, uint32_t height, uint8_t channels) {
    if (path == nullptr) {
        return SUMMA_IMAGE_ERR_INVALID_ARG;
    }
    SummaImageEncodeResult res = summa_image_encode(fmt, pixels, width, height, channels);
    if (res.error != SUMMA_IMAGE_OK) {
        summa_image_encode_result_free(&res);
        return res.error;
    }
    FILE* f = fopen(path, "wb");
    if (f == nullptr) {
        summa_image_encode_result_free(&res);
        return SUMMA_IMAGE_ERR_IO;
    }
    size_t          written = fwrite(res.data, 1u, res.len, f);
    int             rc      = fclose(f);
    SummaImageError err     = (written == res.len && rc == 0) ? SUMMA_IMAGE_OK : SUMMA_IMAGE_ERR_IO;
    summa_image_encode_result_free(&res);
    return err;
}

void summa_image_free(SummaImage* img) {
    if (img == nullptr) {
        return;
    }
    free(img->pixels);
    memset(img, 0, sizeof(*img));
}

void summa_image_encode_result_free(SummaImageEncodeResult* res) {
    if (res == nullptr) {
        return;
    }
    free(res->data);
    memset(res, 0, sizeof(*res));
}

#endif /* SUMMA_IMAGE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_IMAGE_IMPLEMENTATION */
