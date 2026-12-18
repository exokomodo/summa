#ifndef SUMMA_PNG_H
#define SUMMA_PNG_H

/*
 * summa/png/png.h — RFC 2083 / ISO 15948 PNG encoder and decoder
 * Single-file STB-style C23 library. Built on summa/deflate/deflate.h.
 *
 * Define SUMMA_PNG_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <summa/deflate/deflate.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_PNG_DEFAULT_MAX_WIDTH 16384u
#define SUMMA_PNG_DEFAULT_MAX_HEIGHT 16384u
#define SUMMA_PNG_DEFAULT_MAX_PIXELS (64u * 1024u * 1024u)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_PNG_OK = 0,
    SUMMA_PNG_ERR_INVALID_ARG,
    SUMMA_PNG_ERR_NOMEM,
    SUMMA_PNG_ERR_IO,
    SUMMA_PNG_ERR_BAD_SIGNATURE,
    SUMMA_PNG_ERR_CORRUPT,
    SUMMA_PNG_ERR_TRUNCATED,
    SUMMA_PNG_ERR_CRC,
    SUMMA_PNG_ERR_UNSUPPORTED,
    SUMMA_PNG_ERR_DEFLATE,
    SUMMA_PNG_ERR_LIMIT,
} SummaPngError;

typedef enum {
    SUMMA_PNG_COLOR_GRAY       = 0,
    SUMMA_PNG_COLOR_RGB        = 2,
    SUMMA_PNG_COLOR_INDEXED    = 3,
    SUMMA_PNG_COLOR_GRAY_ALPHA = 4,
    SUMMA_PNG_COLOR_RGBA       = 6,
} SummaPngColorType;

typedef enum {
    SUMMA_PNG_FILTER_ADAPTIVE = -1,
    SUMMA_PNG_FILTER_NONE     = 0,
    SUMMA_PNG_FILTER_SUB      = 1,
    SUMMA_PNG_FILTER_UP       = 2,
    SUMMA_PNG_FILTER_AVG      = 3,
    SUMMA_PNG_FILTER_PAETH    = 4,
} SummaPngFilter;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t  bit_depth;
    uint8_t  color_type;
    uint8_t  interlace;
    uint8_t  native_channels; /* 1..4 after PLTE/tRNS expansion */
    bool     has_trns;
} SummaPngInfo;

typedef struct {
    int            level;        /* <= 0 => default (6), 1..9 => compression level */
    SummaPngFilter filter;       /* -1 (ADAPTIVE) or 0..4 fixed scanline filter */
    size_t         stride_bytes; /* 0 => width * channels */
} SummaPngEncodeOptions;

typedef struct {
    uint8_t  desired_channels; /* 0 => native_channels, or 1..4 */
    uint32_t max_width;        /* 0 => SUMMA_PNG_DEFAULT_MAX_WIDTH */
    uint32_t max_height;       /* 0 => SUMMA_PNG_DEFAULT_MAX_HEIGHT */
    size_t   max_pixels;       /* 0 => SUMMA_PNG_DEFAULT_MAX_PIXELS */
    bool     skip_crc;         /* true => ignore chunk CRC-32 mismatches */
} SummaPngDecodeOptions;

typedef struct {
    uint8_t*      data;
    size_t        len;
    SummaPngError error;
} SummaPngEncodeResult;

typedef struct {
    uint32_t      width;
    uint32_t      height;
    uint8_t       channels; /* output channels (1..4) */
    uint8_t       bit_depth;
    uint8_t       color_type;
    uint8_t       interlace;
    uint8_t*      pixels; /* tightly packed width * height * channels, 8-bit per channel */
    SummaPngError error;
} SummaPngImage;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_png_error_str(SummaPngError err);

SummaPngEncodeOptions summa_png_encode_options_default(void);
SummaPngDecodeOptions summa_png_decode_options_default(void);
void                  summa_png_encode_result_free(SummaPngEncodeResult* res);
void                  summa_png_image_free(SummaPngImage* img);

/* Parses PNG signature, IHDR, and pre-IDAT metadata without decompressing IDAT. */
SummaPngError summa_png_info(const uint8_t* data, size_t len, SummaPngInfo* out_info);

/* Encodes tightly packed or strided 8-bit pixel data (channels 1..4: Gray, GA, RGB, RGBA). */
SummaPngEncodeResult summa_png_encode(
    const uint8_t* pixels, uint32_t width, uint32_t height, uint8_t channels, const SummaPngEncodeOptions* opts);

/* Decodes a PNG byte buffer into 8-bit interleaved pixels (top-down row-major). */
SummaPngImage summa_png_decode(const uint8_t* data, size_t len, const SummaPngDecodeOptions* opts);

/* Convenience file helpers. */
SummaPngError summa_png_write_file(const char*                  path,
                                   const uint8_t*               pixels,
                                   uint32_t                     width,
                                   uint32_t                     height,
                                   uint8_t                      channels,
                                   const SummaPngEncodeOptions* opts);
SummaPngImage summa_png_read_file(const char* path, const SummaPngDecodeOptions* opts);

#endif /* SUMMA_PNG_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_PNG_IMPLEMENTATION
#ifndef SUMMA_PNG_IMPLEMENTATION_ONCE
#define SUMMA_PNG_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

static const uint8_t SUMMA_PNG__SIG[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};

/* ── Public Utility Functions ─────────────────────────────────────────────── */

const char* summa_png_error_str(SummaPngError err) {
    switch (err) {
    case SUMMA_PNG_OK:
        return "ok";
    case SUMMA_PNG_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_PNG_ERR_NOMEM:
        return "out of memory";
    case SUMMA_PNG_ERR_IO:
        return "file I/O error";
    case SUMMA_PNG_ERR_BAD_SIGNATURE:
        return "invalid PNG signature";
    case SUMMA_PNG_ERR_CORRUPT:
        return "corrupt PNG data";
    case SUMMA_PNG_ERR_TRUNCATED:
        return "truncated PNG input";
    case SUMMA_PNG_ERR_CRC:
        return "PNG chunk CRC mismatch";
    case SUMMA_PNG_ERR_UNSUPPORTED:
        return "unsupported PNG feature or chunk";
    case SUMMA_PNG_ERR_DEFLATE:
        return "PNG zlib/DEFLATE error";
    case SUMMA_PNG_ERR_LIMIT:
        return "PNG dimensions or pixel count exceed limit";
    }
    return "unknown PNG error";
}

SummaPngEncodeOptions summa_png_encode_options_default(void) {
    return (SummaPngEncodeOptions){
        .level        = SUMMA_DEFLATE_LEVEL_BALANCED,
        .filter       = SUMMA_PNG_FILTER_ADAPTIVE,
        .stride_bytes = 0u,
    };
}

SummaPngDecodeOptions summa_png_decode_options_default(void) {
    return (SummaPngDecodeOptions){
        .desired_channels = 0u,
        .max_width        = SUMMA_PNG_DEFAULT_MAX_WIDTH,
        .max_height       = SUMMA_PNG_DEFAULT_MAX_HEIGHT,
        .max_pixels       = SUMMA_PNG_DEFAULT_MAX_PIXELS,
        .skip_crc         = false,
    };
}

void summa_png_encode_result_free(SummaPngEncodeResult* res) {
    if (!res)
        return;
    free(res->data);
    *res = (SummaPngEncodeResult){0};
}

void summa_png_image_free(SummaPngImage* img) {
    if (!img)
        return;
    free(img->pixels);
    *img = (SummaPngImage){0};
}

/* ── Endian, CRC, Filter & Geometry Helpers ───────────────────────────────── */

static uint16_t summa_png__be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | (uint16_t)p[1]);
}

static uint32_t summa_png__be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) | ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static void summa_png__write_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24u) & 0xffu);
    p[1] = (uint8_t)((v >> 16u) & 0xffu);
    p[2] = (uint8_t)((v >> 8u) & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static bool
summa_png__append_chunk(uint8_t* buf, size_t* pos, const char tag[4], const uint8_t* payload, uint32_t len) {
    summa_png__write_be32(buf + *pos, len);
    *pos += 4u;
    size_t crc_start = *pos;
    memcpy(buf + *pos, tag, 4u);
    *pos += 4u;
    if (len > 0u && payload) {
        memcpy(buf + *pos, payload, len);
        *pos += len;
    }
    uint32_t crc = summa_deflate_crc32(0u, buf + crc_start, 4u + (size_t)len);
    summa_png__write_be32(buf + *pos, crc);
    *pos += 4u;
    return true;
}

static uint8_t summa_png__paeth(uint8_t a, uint8_t b, uint8_t c) {
    int p  = (int)a + (int)b - (int)c;
    int pa = p - (int)a;
    int pb = p - (int)b;
    int pc = p - (int)c;
    if (pa < 0)
        pa = -pa;
    if (pb < 0)
        pb = -pb;
    if (pc < 0)
        pc = -pc;
    if (pa <= pb && pa <= pc)
        return a;
    if (pb <= pc)
        return b;
    return c;
}

static uint8_t summa_png__samples_per_pixel(uint8_t color_type) {
    switch (color_type) {
    case SUMMA_PNG_COLOR_GRAY:
        return 1u;
    case SUMMA_PNG_COLOR_RGB:
        return 3u;
    case SUMMA_PNG_COLOR_INDEXED:
        return 1u;
    case SUMMA_PNG_COLOR_GRAY_ALPHA:
        return 2u;
    case SUMMA_PNG_COLOR_RGBA:
        return 4u;
    default:
        return 0u;
    }
}

static bool summa_png__valid_color_depth(uint8_t color_type, uint8_t bit_depth) {
    switch (color_type) {
    case SUMMA_PNG_COLOR_GRAY:
        return bit_depth == 1u || bit_depth == 2u || bit_depth == 4u || bit_depth == 8u || bit_depth == 16u;
    case SUMMA_PNG_COLOR_RGB:
        return bit_depth == 8u || bit_depth == 16u;
    case SUMMA_PNG_COLOR_INDEXED:
        return bit_depth == 1u || bit_depth == 2u || bit_depth == 4u || bit_depth == 8u;
    case SUMMA_PNG_COLOR_GRAY_ALPHA:
    case SUMMA_PNG_COLOR_RGBA:
        return bit_depth == 8u || bit_depth == 16u;
    default:
        return false;
    }
}

static uint8_t summa_png__native_channels(uint8_t color_type, bool has_trns) {
    switch (color_type) {
    case SUMMA_PNG_COLOR_GRAY:
        return has_trns ? 2u : 1u;
    case SUMMA_PNG_COLOR_RGB:
        return has_trns ? 4u : 3u;
    case SUMMA_PNG_COLOR_INDEXED:
        return has_trns ? 4u : 3u;
    case SUMMA_PNG_COLOR_GRAY_ALPHA:
        return 2u;
    case SUMMA_PNG_COLOR_RGBA:
        return 4u;
    default:
        return 0u;
    }
}

/* ── Shared Chunk Parser (supports info-only and full decode) ─────────────── */

typedef struct {
    const uint8_t* ptr;
    uint32_t       len;
} SummaPng__IdatSlice;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t  bit_depth;
    uint8_t  color_type;
    uint8_t  compression;
    uint8_t  filter_method;
    uint8_t  interlace;

    bool     has_ihdr;
    bool     has_plte;
    uint32_t plte_count;
    uint8_t  plte[256u * 3u];

    bool     has_trns;
    uint16_t trns_gray;
    uint16_t trns_rgb[3];
    uint8_t  trns_alpha[256];
    uint32_t trns_alpha_len;

    SummaPng__IdatSlice* idats;
    size_t               idat_count;
    size_t               idat_cap;
    size_t               idat_total_bytes;
} SummaPng__ParsedChunks;

static void summa_png__chunks_free(SummaPng__ParsedChunks* pc) {
    free(pc->idats);
    memset(pc, 0, sizeof(*pc));
}

static bool summa_png__push_idat(SummaPng__ParsedChunks* pc, const uint8_t* ptr, uint32_t len) {
    if ((size_t)len > SIZE_MAX - pc->idat_total_bytes)
        return false;
    if (pc->idat_count == pc->idat_cap) {
        size_t               ncap = pc->idat_cap ? pc->idat_cap * 2u : 8u;
        SummaPng__IdatSlice* np   = realloc(pc->idats, ncap * sizeof(*np));
        if (!np)
            return false;
        pc->idats    = np;
        pc->idat_cap = ncap;
    }
    pc->idats[pc->idat_count++] = (SummaPng__IdatSlice){.ptr = ptr, .len = len};
    pc->idat_total_bytes += (size_t)len;
    return true;
}

static SummaPngError
summa_png__parse_chunks(const uint8_t* data, size_t len, bool skip_crc, bool info_only, SummaPng__ParsedChunks* out) {
    memset(out, 0, sizeof(*out));
    if (!data)
        return SUMMA_PNG_ERR_INVALID_ARG;
    if (len < 8u)
        return (len == 0u) ? SUMMA_PNG_ERR_TRUNCATED : SUMMA_PNG_ERR_BAD_SIGNATURE;
    if (memcmp(data, SUMMA_PNG__SIG, 8u) != 0)
        return SUMMA_PNG_ERR_BAD_SIGNATURE;

    size_t pos                   = 8u;
    bool   saw_idat              = false;
    bool   saw_non_idat_after_id = false;
    bool   saw_iend              = false;

    while (pos < len) {
        if (len - pos < 12u) {
            summa_png__chunks_free(out);
            return SUMMA_PNG_ERR_TRUNCATED;
        }
        uint32_t chunk_len = summa_png__be32(data + pos);
        if (chunk_len > UINT32_C(0x7FFFFFFF)) {
            summa_png__chunks_free(out);
            return SUMMA_PNG_ERR_CORRUPT;
        }
        if ((size_t)chunk_len > len - pos - 12u) {
            summa_png__chunks_free(out);
            return SUMMA_PNG_ERR_TRUNCATED;
        }
        const uint8_t* ctype   = data + pos + 4u;
        const uint8_t* payload = data + pos + 8u;

        if (!skip_crc) {
            uint32_t computed = summa_deflate_crc32(0u, ctype, 4u + (size_t)chunk_len);
            uint32_t expected = summa_png__be32(data + pos + 8u + (size_t)chunk_len);
            if (computed != expected) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CRC;
            }
        }

        if (!out->has_ihdr) {
            if (memcmp(ctype, "IHDR", 4u) != 0 || chunk_len != 13u) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            out->width         = summa_png__be32(payload + 0u);
            out->height        = summa_png__be32(payload + 4u);
            out->bit_depth     = payload[8];
            out->color_type    = payload[9];
            out->compression   = payload[10];
            out->filter_method = payload[11];
            out->interlace     = payload[12];
            out->has_ihdr      = true;

            if (out->width == 0u || out->width > UINT32_C(0x7FFFFFFF) || out->height == 0u ||
                out->height > UINT32_C(0x7FFFFFFF) || !summa_png__valid_color_depth(out->color_type, out->bit_depth)) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            if (out->compression != 0u || out->filter_method != 0u || out->interlace > 1u) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_UNSUPPORTED;
            }
        } else if (memcmp(ctype, "IHDR", 4u) == 0) {
            summa_png__chunks_free(out);
            return SUMMA_PNG_ERR_CORRUPT;
        } else if (memcmp(ctype, "PLTE", 4u) == 0) {
            if (out->has_plte || out->has_trns || saw_idat || out->color_type == SUMMA_PNG_COLOR_GRAY ||
                out->color_type == SUMMA_PNG_COLOR_GRAY_ALPHA || chunk_len == 0u || chunk_len > 768u ||
                (chunk_len % 3u) != 0u) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            out->has_plte   = true;
            out->plte_count = chunk_len / 3u;
            memcpy(out->plte, payload, chunk_len);
        } else if (memcmp(ctype, "tRNS", 4u) == 0) {
            if (out->has_trns || saw_idat) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            if (out->color_type == SUMMA_PNG_COLOR_GRAY) {
                if (chunk_len != 2u) {
                    summa_png__chunks_free(out);
                    return SUMMA_PNG_ERR_CORRUPT;
                }
                out->trns_gray = summa_png__be16(payload);
            } else if (out->color_type == SUMMA_PNG_COLOR_RGB) {
                if (chunk_len != 6u) {
                    summa_png__chunks_free(out);
                    return SUMMA_PNG_ERR_CORRUPT;
                }
                out->trns_rgb[0] = summa_png__be16(payload + 0u);
                out->trns_rgb[1] = summa_png__be16(payload + 2u);
                out->trns_rgb[2] = summa_png__be16(payload + 4u);
            } else if (out->color_type == SUMMA_PNG_COLOR_INDEXED) {
                if (!out->has_plte || chunk_len == 0u || chunk_len > out->plte_count) {
                    summa_png__chunks_free(out);
                    return SUMMA_PNG_ERR_CORRUPT;
                }
                memset(out->trns_alpha, 255u, sizeof(out->trns_alpha));
                memcpy(out->trns_alpha, payload, chunk_len);
                out->trns_alpha_len = chunk_len;
            } else {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            out->has_trns = true;
        } else if (memcmp(ctype, "IDAT", 4u) == 0) {
            if (saw_non_idat_after_id) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            if (out->color_type == SUMMA_PNG_COLOR_INDEXED && !out->has_plte) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            saw_idat = true;
            if (info_only)
                return SUMMA_PNG_OK;
            if (!summa_png__push_idat(out, payload, chunk_len)) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_NOMEM;
            }
        } else if (memcmp(ctype, "IEND", 4u) == 0) {
            if (chunk_len != 0u || !saw_idat) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            if (out->color_type == SUMMA_PNG_COLOR_INDEXED && !out->has_plte) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_CORRUPT;
            }
            saw_iend = true;
            pos += 12u + (size_t)chunk_len;
            break;
        } else {
            /* Ancillary bit is bit 5 of first chunk type byte (lowercase = ancillary). */
            if ((ctype[0] & 0x20u) == 0u) {
                summa_png__chunks_free(out);
                return SUMMA_PNG_ERR_UNSUPPORTED;
            }
            if (saw_idat)
                saw_non_idat_after_id = true;
        }

        pos += 12u + (size_t)chunk_len;
    }

    if (!out->has_ihdr || !saw_idat || !saw_iend) {
        summa_png__chunks_free(out);
        return (!saw_iend) ? SUMMA_PNG_ERR_TRUNCATED : SUMMA_PNG_ERR_CORRUPT;
    }
    return SUMMA_PNG_OK;
}

/* ── Header Inspection ────────────────────────────────────────────────────── */

SummaPngError summa_png_info(const uint8_t* data, size_t len, SummaPngInfo* out_info) {
    if (!data || !out_info)
        return SUMMA_PNG_ERR_INVALID_ARG;
    *out_info = (SummaPngInfo){0};

    SummaPng__ParsedChunks pc;
    SummaPngError          err = summa_png__parse_chunks(data, len, false, true, &pc);
    if (err != SUMMA_PNG_OK) {
        summa_png__chunks_free(&pc);
        return err;
    }

    out_info->width           = pc.width;
    out_info->height          = pc.height;
    out_info->bit_depth       = pc.bit_depth;
    out_info->color_type      = pc.color_type;
    out_info->interlace       = pc.interlace;
    out_info->native_channels = summa_png__native_channels(pc.color_type, pc.has_trns);
    out_info->has_trns        = pc.has_trns;

    summa_png__chunks_free(&pc);
    return SUMMA_PNG_OK;
}

/* ── Encoder ──────────────────────────────────────────────────────────────── */

static void summa_png__filter_row(
    int filter_type, const uint8_t* cur, const uint8_t* prev, size_t row_bytes, uint8_t bpp, uint8_t* dst) {
    switch (filter_type) {
    case SUMMA_PNG_FILTER_NONE:
        memcpy(dst, cur, row_bytes);
        break;
    case SUMMA_PNG_FILTER_SUB:
        for (size_t x = 0u; x < row_bytes; ++x) {
            uint8_t left = (x >= bpp) ? cur[x - bpp] : 0u;
            dst[x]       = (uint8_t)(cur[x] - left);
        }
        break;
    case SUMMA_PNG_FILTER_UP:
        for (size_t x = 0u; x < row_bytes; ++x) {
            uint8_t up = prev ? prev[x] : 0u;
            dst[x]     = (uint8_t)(cur[x] - up);
        }
        break;
    case SUMMA_PNG_FILTER_AVG:
        for (size_t x = 0u; x < row_bytes; ++x) {
            uint8_t left = (x >= bpp) ? cur[x - bpp] : 0u;
            uint8_t up   = prev ? prev[x] : 0u;
            uint8_t avg  = (uint8_t)(((unsigned)left + (unsigned)up) >> 1u);
            dst[x]       = (uint8_t)(cur[x] - avg);
        }
        break;
    case SUMMA_PNG_FILTER_PAETH:
    default:
        for (size_t x = 0u; x < row_bytes; ++x) {
            uint8_t left = (x >= bpp) ? cur[x - bpp] : 0u;
            uint8_t up   = prev ? prev[x] : 0u;
            uint8_t ul   = (prev && x >= bpp) ? prev[x - bpp] : 0u;
            dst[x]       = (uint8_t)(cur[x] - summa_png__paeth(left, up, ul));
        }
        break;
    }
}

SummaPngEncodeResult summa_png_encode(
    const uint8_t* pixels, uint32_t width, uint32_t height, uint8_t channels, const SummaPngEncodeOptions* opts) {
    SummaPngEncodeResult res = {0};

    if (!pixels || width == 0u || height == 0u || width > UINT32_C(0x7FFFFFFF) || height > UINT32_C(0x7FFFFFFF) ||
        channels < 1u || channels > 4u) {
        res.error = SUMMA_PNG_ERR_INVALID_ARG;
        return res;
    }

    SummaPngEncodeOptions cfg = opts ? *opts : summa_png_encode_options_default();
    if (cfg.filter < SUMMA_PNG_FILTER_ADAPTIVE || cfg.filter > SUMMA_PNG_FILTER_PAETH) {
        res.error = SUMMA_PNG_ERR_INVALID_ARG;
        return res;
    }

    uint64_t row_bytes64 = (uint64_t)width * (uint64_t)channels;
    if (row_bytes64 > SIZE_MAX - 1u) {
        res.error = SUMMA_PNG_ERR_LIMIT;
        return res;
    }
    size_t row_bytes = (size_t)row_bytes64;
    size_t stride    = (cfg.stride_bytes > 0u) ? cfg.stride_bytes : row_bytes;
    if (stride < row_bytes) {
        res.error = SUMMA_PNG_ERR_INVALID_ARG;
        return res;
    }

    uint64_t filt_row64 = (uint64_t)row_bytes + 1u;
    if (filt_row64 > SIZE_MAX / (size_t)height) {
        res.error = SUMMA_PNG_ERR_LIMIT;
        return res;
    }
    size_t raw_len = (size_t)height * (size_t)filt_row64;

    uint8_t* raw = malloc(raw_len);
    if (!raw) {
        res.error = SUMMA_PNG_ERR_NOMEM;
        return res;
    }

    uint8_t* scratch = nullptr;
    if (cfg.filter == SUMMA_PNG_FILTER_ADAPTIVE) {
        scratch = malloc(row_bytes);
        if (!scratch) {
            free(raw);
            res.error = SUMMA_PNG_ERR_NOMEM;
            return res;
        }
    }

    for (uint32_t y = 0u; y < height; ++y) {
        const uint8_t* cur  = pixels + (size_t)y * stride;
        const uint8_t* prev = (y > 0u) ? (pixels + (size_t)(y - 1u) * stride) : nullptr;
        uint8_t*       out  = raw + (size_t)y * (row_bytes + 1u);

        if (cfg.filter != SUMMA_PNG_FILTER_ADAPTIVE) {
            out[0] = (uint8_t)cfg.filter;
            summa_png__filter_row(cfg.filter, cur, prev, row_bytes, channels, out + 1u);
        } else {
            int      best_filter = SUMMA_PNG_FILTER_NONE;
            uint64_t best_sad    = UINT64_MAX;
            for (int f = 0; f <= 4; ++f) {
                summa_png__filter_row(f, cur, prev, row_bytes, channels, scratch);
                uint64_t sad = 0u;
                for (size_t x = 0u; x < row_bytes; ++x) {
                    int sv = (int)(int8_t)scratch[x];
                    sad += (uint64_t)(sv < 0 ? -sv : sv);
                    if (sad >= best_sad)
                        break;
                }
                if (sad < best_sad) {
                    best_sad    = sad;
                    best_filter = f;
                    out[0]      = (uint8_t)f;
                    memcpy(out + 1u, scratch, row_bytes);
                }
            }
            (void)best_filter;
        }
    }
    free(scratch);

    int level = cfg.level;
    if (level <= 0)
        level = SUMMA_DEFLATE_LEVEL_BALANCED;
    else if (level > 9)
        level = 9;
    SummaDeflateCompressOptions zopts = {.level = level};
    SummaDeflateResult          zres  = summa_zlib_compress(raw, raw_len, &zopts);
    free(raw);

    if (zres.error != SUMMA_DEFLATE_OK || !zres.data) {
        res.error = (zres.error == SUMMA_DEFLATE_ERR_NOMEM) ? SUMMA_PNG_ERR_NOMEM : SUMMA_PNG_ERR_DEFLATE;
        summa_deflate_result_free(&zres);
        return res;
    }
    if (zres.len > UINT32_C(0x7FFFFFFF)) {
        summa_deflate_result_free(&zres);
        res.error = SUMMA_PNG_ERR_LIMIT;
        return res;
    }

    static const uint8_t CHANNELS_TO_COLOR_TYPE[5] = {
        0u,
        SUMMA_PNG_COLOR_GRAY,
        SUMMA_PNG_COLOR_GRAY_ALPHA,
        SUMMA_PNG_COLOR_RGB,
        SUMMA_PNG_COLOR_RGBA,
    };

    size_t   total = 8u + (12u + 13u) + (12u + zres.len) + 12u;
    uint8_t* png   = malloc(total);
    if (!png) {
        summa_deflate_result_free(&zres);
        res.error = SUMMA_PNG_ERR_NOMEM;
        return res;
    }

    memcpy(png, SUMMA_PNG__SIG, 8u);
    size_t pos = 8u;

    uint8_t ihdr[13];
    summa_png__write_be32(ihdr + 0u, width);
    summa_png__write_be32(ihdr + 4u, height);
    ihdr[8]  = 8u; /* bit depth */
    ihdr[9]  = CHANNELS_TO_COLOR_TYPE[channels];
    ihdr[10] = 0u; /* DEFLATE compression */
    ihdr[11] = 0u; /* adaptive filter method 0 */
    ihdr[12] = 0u; /* non-interlaced */
    summa_png__append_chunk(png, &pos, "IHDR", ihdr, 13u);
    summa_png__append_chunk(png, &pos, "IDAT", zres.data, (uint32_t)zres.len);
    summa_png__append_chunk(png, &pos, "IEND", nullptr, 0u);
    summa_deflate_result_free(&zres);

    res.data  = png;
    res.len   = pos;
    res.error = SUMMA_PNG_OK;
    return res;
}

/* ── Decoder ──────────────────────────────────────────────────────────────── */

static uint8_t summa_png__scale_to_u8(uint16_t raw, uint8_t bit_depth) {
    switch (bit_depth) {
    case 8u:
        return (uint8_t)raw;
    case 16u:
        return (uint8_t)(raw >> 8u);
    case 4u:
        return (uint8_t)((raw << 4u) | raw);
    case 2u:
        return (uint8_t)(raw * 85u);
    case 1u:
        return raw ? 255u : 0u;
    default:
        return (uint8_t)raw;
    }
}

static bool summa_png__unfilter_row(uint8_t filter, uint8_t* cur, const uint8_t* prev, size_t row_bytes, uint8_t bpp) {
    switch (filter) {
    case 0u: /* None */
        return true;
    case 1u: /* Sub */
        for (size_t x = bpp; x < row_bytes; ++x)
            cur[x] = (uint8_t)(cur[x] + cur[x - bpp]);
        return true;
    case 2u: /* Up */
        if (prev) {
            for (size_t x = 0u; x < row_bytes; ++x)
                cur[x] = (uint8_t)(cur[x] + prev[x]);
        }
        return true;
    case 3u: /* Average */
        for (size_t x = 0u; x < row_bytes; ++x) {
            uint8_t left = (x >= bpp) ? cur[x - bpp] : 0u;
            uint8_t up   = prev ? prev[x] : 0u;
            cur[x]       = (uint8_t)(cur[x] + (((unsigned)left + (unsigned)up) >> 1u));
        }
        return true;
    case 4u: /* Paeth */
        for (size_t x = 0u; x < row_bytes; ++x) {
            uint8_t left = (x >= bpp) ? cur[x - bpp] : 0u;
            uint8_t up   = prev ? prev[x] : 0u;
            uint8_t ul   = (prev && x >= bpp) ? prev[x - bpp] : 0u;
            cur[x]       = (uint8_t)(cur[x] + summa_png__paeth(left, up, ul));
        }
        return true;
    default:
        return false;
    }
}

static bool summa_png__compute_row_bytes(uint32_t pass_w, uint8_t spp, uint8_t bit_depth, size_t* out_row_bytes) {
    uint64_t bpp_bits = (uint64_t)spp * (uint64_t)bit_depth;
    uint64_t row_bits = (uint64_t)pass_w * bpp_bits;
    uint64_t rb       = (row_bits + 7u) / 8u;
    if (rb > SIZE_MAX - 1u)
        return false;
    *out_row_bytes = (size_t)rb;
    return true;
}

static void summa_png__store_pixel(
    uint8_t* dst, uint8_t out_channels, uint8_t color_type, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    switch (out_channels) {
    case 1u:
        dst[0] = (color_type == SUMMA_PNG_COLOR_GRAY || color_type == SUMMA_PNG_COLOR_GRAY_ALPHA)
                     ? r
                     : (uint8_t)((77u * (unsigned)r + 150u * (unsigned)g + 29u * (unsigned)b) >> 8u);
        break;
    case 2u:
        dst[0] = (color_type == SUMMA_PNG_COLOR_GRAY || color_type == SUMMA_PNG_COLOR_GRAY_ALPHA)
                     ? r
                     : (uint8_t)((77u * (unsigned)r + 150u * (unsigned)g + 29u * (unsigned)b) >> 8u);
        dst[1] = a;
        break;
    case 3u:
        dst[0] = r;
        dst[1] = g;
        dst[2] = b;
        break;
    case 4u:
        dst[0] = r;
        dst[1] = g;
        dst[2] = b;
        dst[3] = a;
        break;
    default:
        break;
    }
}

static SummaPngError summa_png__decode_pass(const SummaPng__ParsedChunks* pc,
                                            uint8_t*                      raw_pass,
                                            uint32_t                      pass_w,
                                            uint32_t                      pass_h,
                                            uint32_t                      x_off,
                                            uint32_t                      y_off,
                                            uint32_t                      x_step,
                                            uint32_t                      y_step,
                                            size_t                        row_bytes,
                                            uint8_t                       spp,
                                            uint8_t                       out_channels,
                                            uint8_t*                      out_pixels) {
    uint8_t bpp        = (uint8_t)(((unsigned)spp * (unsigned)pc->bit_depth + 7u) / 8u);
    size_t  row_stride = row_bytes + 1u;

    for (uint32_t py = 0u; py < pass_h; ++py) {
        uint8_t*       scanline = raw_pass + (size_t)py * row_stride;
        uint8_t        ftype    = scanline[0];
        uint8_t*       cur      = scanline + 1u;
        const uint8_t* prev     = (py > 0u) ? (raw_pass + (size_t)(py - 1u) * row_stride + 1u) : nullptr;

        if (!summa_png__unfilter_row(ftype, cur, prev, row_bytes, bpp))
            return SUMMA_PNG_ERR_CORRUPT;

        uint32_t dst_y = y_off + py * y_step;
        for (uint32_t px = 0u; px < pass_w; ++px) {
            uint16_t raw_s[4] = {0};
            if (pc->bit_depth == 8u) {
                for (uint8_t c = 0u; c < spp; ++c)
                    raw_s[c] = cur[(size_t)px * spp + c];
            } else if (pc->bit_depth == 16u) {
                for (uint8_t c = 0u; c < spp; ++c)
                    raw_s[c] = summa_png__be16(cur + ((size_t)px * spp + c) * 2u);
            } else {
                uint8_t ppb   = (uint8_t)(8u / pc->bit_depth);
                uint8_t mask  = (uint8_t)((1u << pc->bit_depth) - 1u);
                uint8_t byte  = cur[px / ppb];
                uint8_t shift = (uint8_t)(8u - pc->bit_depth * ((px % ppb) + 1u));
                raw_s[0]      = (uint16_t)((byte >> shift) & mask);
            }

            uint8_t r = 0u, g = 0u, b = 0u, a = 255u;
            switch (pc->color_type) {
            case SUMMA_PNG_COLOR_GRAY: {
                uint8_t gray = summa_png__scale_to_u8(raw_s[0], pc->bit_depth);
                r = g = b = gray;
                if (pc->has_trns && raw_s[0] == pc->trns_gray)
                    a = 0u;
                break;
            }
            case SUMMA_PNG_COLOR_RGB: {
                r = summa_png__scale_to_u8(raw_s[0], pc->bit_depth);
                g = summa_png__scale_to_u8(raw_s[1], pc->bit_depth);
                b = summa_png__scale_to_u8(raw_s[2], pc->bit_depth);
                if (pc->has_trns && raw_s[0] == pc->trns_rgb[0] && raw_s[1] == pc->trns_rgb[1] &&
                    raw_s[2] == pc->trns_rgb[2]) {
                    a = 0u;
                }
                break;
            }
            case SUMMA_PNG_COLOR_INDEXED: {
                uint32_t idx = (uint32_t)raw_s[0];
                if (idx >= pc->plte_count)
                    return SUMMA_PNG_ERR_CORRUPT;
                r = pc->plte[idx * 3u + 0u];
                g = pc->plte[idx * 3u + 1u];
                b = pc->plte[idx * 3u + 2u];
                if (pc->has_trns && idx < pc->trns_alpha_len)
                    a = pc->trns_alpha[idx];
                break;
            }
            case SUMMA_PNG_COLOR_GRAY_ALPHA: {
                uint8_t gray = summa_png__scale_to_u8(raw_s[0], pc->bit_depth);
                r = g = b = gray;
                a         = summa_png__scale_to_u8(raw_s[1], pc->bit_depth);
                break;
            }
            case SUMMA_PNG_COLOR_RGBA: {
                r = summa_png__scale_to_u8(raw_s[0], pc->bit_depth);
                g = summa_png__scale_to_u8(raw_s[1], pc->bit_depth);
                b = summa_png__scale_to_u8(raw_s[2], pc->bit_depth);
                a = summa_png__scale_to_u8(raw_s[3], pc->bit_depth);
                break;
            }
            default:
                return SUMMA_PNG_ERR_CORRUPT;
            }

            uint32_t dst_x = x_off + px * x_step;
            uint8_t* dst   = out_pixels + ((size_t)dst_y * (size_t)pc->width + (size_t)dst_x) * (size_t)out_channels;
            summa_png__store_pixel(dst, out_channels, pc->color_type, r, g, b, a);
        }
    }
    return SUMMA_PNG_OK;
}

SummaPngImage summa_png_decode(const uint8_t* data, size_t len, const SummaPngDecodeOptions* opts) {
    SummaPngImage img = {0};

    SummaPngDecodeOptions cfg = opts ? *opts : summa_png_decode_options_default();
    if (!data || cfg.desired_channels > 4u) {
        img.error = SUMMA_PNG_ERR_INVALID_ARG;
        return img;
    }
    uint32_t max_w  = (cfg.max_width > 0u) ? cfg.max_width : SUMMA_PNG_DEFAULT_MAX_WIDTH;
    uint32_t max_h  = (cfg.max_height > 0u) ? cfg.max_height : SUMMA_PNG_DEFAULT_MAX_HEIGHT;
    size_t   max_px = (cfg.max_pixels > 0u) ? cfg.max_pixels : SUMMA_PNG_DEFAULT_MAX_PIXELS;

    SummaPng__ParsedChunks pc;
    SummaPngError          err = summa_png__parse_chunks(data, len, cfg.skip_crc, false, &pc);
    if (err != SUMMA_PNG_OK) {
        img.error = err;
        return img;
    }

    uint64_t total_px = (uint64_t)pc.width * (uint64_t)pc.height;
    if (pc.width > max_w || pc.height > max_h || total_px > (uint64_t)max_px) {
        summa_png__chunks_free(&pc);
        img.error = SUMMA_PNG_ERR_LIMIT;
        return img;
    }

    uint8_t native_ch    = summa_png__native_channels(pc.color_type, pc.has_trns);
    uint8_t out_channels = (cfg.desired_channels > 0u) ? cfg.desired_channels : native_ch;
    if (total_px > SIZE_MAX / (size_t)out_channels) {
        summa_png__chunks_free(&pc);
        img.error = SUMMA_PNG_ERR_LIMIT;
        return img;
    }
    size_t out_bytes = (size_t)total_px * (size_t)out_channels;

    static const uint32_t ADAM7_X_OFF[7]  = {0u, 4u, 0u, 2u, 0u, 1u, 0u};
    static const uint32_t ADAM7_X_STEP[7] = {8u, 8u, 4u, 4u, 2u, 2u, 1u};
    static const uint32_t ADAM7_Y_OFF[7]  = {0u, 0u, 4u, 0u, 2u, 0u, 1u};
    static const uint32_t ADAM7_Y_STEP[7] = {8u, 8u, 8u, 4u, 4u, 2u, 2u};

    uint8_t spp               = summa_png__samples_per_pixel(pc.color_type);
    int     num_passes        = (pc.interlace == 1u) ? 7 : 1;
    size_t  expected_raw_size = 0u;

    for (int p = 0; p < num_passes; ++p) {
        uint32_t pw =
            (pc.interlace == 0u)
                ? pc.width
                : ((pc.width > ADAM7_X_OFF[p]) ? ((pc.width - ADAM7_X_OFF[p] + ADAM7_X_STEP[p] - 1u) / ADAM7_X_STEP[p])
                                               : 0u);
        uint32_t ph = (pc.interlace == 0u)
                          ? pc.height
                          : ((pc.height > ADAM7_Y_OFF[p])
                                 ? ((pc.height - ADAM7_Y_OFF[p] + ADAM7_Y_STEP[p] - 1u) / ADAM7_Y_STEP[p])
                                 : 0u);
        if (pw == 0u || ph == 0u)
            continue;
        size_t rb = 0u;
        if (!summa_png__compute_row_bytes(pw, spp, pc.bit_depth, &rb)) {
            summa_png__chunks_free(&pc);
            img.error = SUMMA_PNG_ERR_LIMIT;
            return img;
        }
        size_t stride = rb + 1u;
        if (stride > (SIZE_MAX - expected_raw_size) / (size_t)ph) {
            summa_png__chunks_free(&pc);
            img.error = SUMMA_PNG_ERR_LIMIT;
            return img;
        }
        expected_raw_size += (size_t)ph * stride;
    }

    const uint8_t* idat_ptr  = nullptr;
    uint8_t*       idat_join = nullptr;
    if (pc.idat_count == 1u) {
        idat_ptr = pc.idats[0].ptr;
    } else {
        idat_join = malloc(pc.idat_total_bytes > 0u ? pc.idat_total_bytes : 1u);
        if (!idat_join) {
            summa_png__chunks_free(&pc);
            img.error = SUMMA_PNG_ERR_NOMEM;
            return img;
        }
        size_t off = 0u;
        for (size_t i = 0u; i < pc.idat_count; ++i) {
            if (pc.idats[i].len > 0u) {
                memcpy(idat_join + off, pc.idats[i].ptr, pc.idats[i].len);
                off += pc.idats[i].len;
            }
        }
        idat_ptr = idat_join;
    }

    SummaDeflateDecompressOptions zopts = {
        .max_output_bytes = expected_raw_size,
        .reject_trailing  = false,
    };
    SummaDeflateResult zres = summa_zlib_decompress(idat_ptr, pc.idat_total_bytes, &zopts);
    free(idat_join);

    if (zres.error != SUMMA_DEFLATE_OK) {
        SummaPngError mapped = SUMMA_PNG_ERR_DEFLATE;
        if (zres.error == SUMMA_DEFLATE_ERR_NOMEM)
            mapped = SUMMA_PNG_ERR_NOMEM;
        else if (zres.error == SUMMA_DEFLATE_ERR_OUTPUT_LIMIT)
            mapped = SUMMA_PNG_ERR_CORRUPT;
        summa_deflate_result_free(&zres);
        summa_png__chunks_free(&pc);
        img.error = mapped;
        return img;
    }
    if (zres.len != expected_raw_size || !zres.data) {
        summa_deflate_result_free(&zres);
        summa_png__chunks_free(&pc);
        img.error = (zres.len < expected_raw_size) ? SUMMA_PNG_ERR_TRUNCATED : SUMMA_PNG_ERR_CORRUPT;
        return img;
    }

    uint8_t* pixels = malloc(out_bytes);
    if (!pixels) {
        summa_deflate_result_free(&zres);
        summa_png__chunks_free(&pc);
        img.error = SUMMA_PNG_ERR_NOMEM;
        return img;
    }

    size_t        raw_pos = 0u;
    SummaPngError dec_err = SUMMA_PNG_OK;
    for (int p = 0; p < num_passes; ++p) {
        uint32_t x_off  = (pc.interlace == 0u) ? 0u : ADAM7_X_OFF[p];
        uint32_t x_step = (pc.interlace == 0u) ? 1u : ADAM7_X_STEP[p];
        uint32_t y_off  = (pc.interlace == 0u) ? 0u : ADAM7_Y_OFF[p];
        uint32_t y_step = (pc.interlace == 0u) ? 1u : ADAM7_Y_STEP[p];
        uint32_t pw     = (pc.width > x_off) ? ((pc.width - x_off + x_step - 1u) / x_step) : 0u;
        uint32_t ph     = (pc.height > y_off) ? ((pc.height - y_off + y_step - 1u) / y_step) : 0u;
        if (pw == 0u || ph == 0u)
            continue;

        size_t rb = 0u;
        (void)summa_png__compute_row_bytes(pw, spp, pc.bit_depth, &rb);
        dec_err = summa_png__decode_pass(
            &pc, zres.data + raw_pos, pw, ph, x_off, y_off, x_step, y_step, rb, spp, out_channels, pixels);
        if (dec_err != SUMMA_PNG_OK)
            break;
        raw_pos += (size_t)ph * (rb + 1u);
    }

    summa_deflate_result_free(&zres);
    if (dec_err != SUMMA_PNG_OK) {
        free(pixels);
        summa_png__chunks_free(&pc);
        img.error = dec_err;
        return img;
    }

    img.width      = pc.width;
    img.height     = pc.height;
    img.channels   = out_channels;
    img.bit_depth  = pc.bit_depth;
    img.color_type = pc.color_type;
    img.interlace  = pc.interlace;
    img.pixels     = pixels;
    img.error      = SUMMA_PNG_OK;

    summa_png__chunks_free(&pc);
    return img;
}

/* ── File I/O Helpers ─────────────────────────────────────────────────────── */

SummaPngError summa_png_write_file(const char*                  path,
                                   const uint8_t*               pixels,
                                   uint32_t                     width,
                                   uint32_t                     height,
                                   uint8_t                      channels,
                                   const SummaPngEncodeOptions* opts) {
    if (!path || !*path)
        return SUMMA_PNG_ERR_INVALID_ARG;

    SummaPngEncodeResult enc = summa_png_encode(pixels, width, height, channels, opts);
    if (enc.error != SUMMA_PNG_OK) {
        SummaPngError err = enc.error;
        summa_png_encode_result_free(&enc);
        return err;
    }

    FILE* f = fopen(path, "wb");
    if (!f) {
        summa_png_encode_result_free(&enc);
        return SUMMA_PNG_ERR_IO;
    }
    size_t written = fwrite(enc.data, 1u, enc.len, f);
    int    rc      = fclose(f);
    size_t expect  = enc.len;
    summa_png_encode_result_free(&enc);
    return (written == expect && rc == 0) ? SUMMA_PNG_OK : SUMMA_PNG_ERR_IO;
}

SummaPngImage summa_png_read_file(const char* path, const SummaPngDecodeOptions* opts) {
    SummaPngImage img = {0};
    if (!path || !*path) {
        img.error = SUMMA_PNG_ERR_INVALID_ARG;
        return img;
    }

    FILE* f = fopen(path, "rb");
    if (!f) {
        img.error = SUMMA_PNG_ERR_IO;
        return img;
    }

    const size_t max_file_bytes = (size_t)256u * 1024u * 1024u;
    size_t       cap            = 4096u;
    size_t       len            = 0u;
    uint8_t*     buf            = malloc(cap);
    if (!buf) {
        fclose(f);
        img.error = SUMMA_PNG_ERR_NOMEM;
        return img;
    }

    for (;;) {
        if (len == cap) {
            if (cap >= max_file_bytes) {
                free(buf);
                fclose(f);
                img.error = SUMMA_PNG_ERR_LIMIT;
                return img;
            }
            size_t   ncap = (cap <= max_file_bytes / 2u) ? (cap * 2u) : max_file_bytes;
            uint8_t* np   = realloc(buf, ncap);
            if (!np) {
                free(buf);
                fclose(f);
                img.error = SUMMA_PNG_ERR_NOMEM;
                return img;
            }
            buf = np;
            cap = ncap;
        }
        size_t got = fread(buf + len, 1u, cap - len, f);
        len += got;
        if (got == 0u) {
            if (ferror(f)) {
                free(buf);
                fclose(f);
                img.error = SUMMA_PNG_ERR_IO;
                return img;
            }
            break;
        }
    }
    fclose(f);

    img = summa_png_decode(buf, len, opts);
    free(buf);
    return img;
}

#endif /* SUMMA_PNG_IMPLEMENTATION_ONCE */
#endif /* SUMMA_PNG_IMPLEMENTATION */
