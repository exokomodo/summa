#ifndef SUMMA_TTF_H
#define SUMMA_TTF_H

/*
 * summa/ttf/ttf.h — Zero-dependency C23 TrueType (.ttf/.ttc) and OpenType CFF (.otf) parser,
 * outline extractor, analytical anti-aliased rasterizer, and atlas baker.
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ─────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_TTF_OK = 0,
    SUMMA_TTF_ERR_INVALID_ARG,
    SUMMA_TTF_ERR_TRUNCATED,
    SUMMA_TTF_ERR_BAD_MAGIC,
    SUMMA_TTF_ERR_MISSING_TABLE,
    SUMMA_TTF_ERR_UNSUPPORTED,
    SUMMA_TTF_ERR_OUT_OF_MEMORY,
    SUMMA_TTF_ERR_BUFFER_TOO_SMALL,
} SummaTtfError;

typedef enum {
    SUMMA_TTF_VMOVE  = 1,
    SUMMA_TTF_VLINE  = 2,
    SUMMA_TTF_VCURVE = 3,
    SUMMA_TTF_VCUBIC = 4,
} SummaTtfVertexType;

typedef struct {
    float   x;
    float   y;
    float   cx;
    float   cy;
    float   cx1;
    float   cy1;
    uint8_t type;
} SummaTtfVertex;

typedef struct {
    int32_t advance_width;
    int32_t left_side_bearing;
} SummaTtfHMetrics;

typedef struct {
    int32_t ascent;
    int32_t descent;
    int32_t line_gap;
} SummaTtfVMetrics;

typedef struct {
    int32_t x0;
    int32_t y0;
    int32_t x1;
    int32_t y1;
} SummaTtfBox;

typedef struct {
    float x0;
    float y0;
    float x1;
    float y1;
    float xoff;
    float yoff;
    float xadvance;
} SummaTtfBakedGlyph;

typedef struct {
    uint8_t*            pixels;
    uint32_t            width;
    uint32_t            height;
    uint32_t            channels;
    float               pixel_height;
    float               ascent;
    float               descent;
    float               line_gap;
    uint32_t            first_codepoint;
    uint32_t            glyph_count;
    SummaTtfBakedGlyph* glyphs;
    SummaTtfError       error;
} SummaTtfAtlas;

typedef struct {
    const uint8_t* data;
    size_t         size;
    uint32_t       font_offset;

    uint32_t head_off;
    uint32_t head_len;
    uint32_t hhea_off;
    uint32_t hhea_len;
    uint32_t maxp_off;
    uint32_t maxp_len;
    uint32_t hmtx_off;
    uint32_t hmtx_len;
    uint32_t loca_off;
    uint32_t loca_len;
    uint32_t glyf_off;
    uint32_t glyf_len;
    uint32_t cmap_off;
    uint32_t cmap_len;
    uint32_t kern_off;
    uint32_t kern_len;
    uint32_t cff_off;
    uint32_t cff_len;

    uint32_t cff_charstrings_off;
    uint32_t cff_gsubrs_off;
    uint32_t cff_lsubrs_off;
    uint32_t cff_fdarray_off;
    uint32_t cff_fdselect_off;
    uint16_t cff_charstring_count;
    uint16_t cff_gsubr_count;
    uint16_t cff_lsubr_count;
    bool     is_cff;
    bool     cff_is_cid;
    float    cff_scale_x;
    float    cff_scale_y;

    uint16_t num_glyphs;
    uint16_t units_per_em;
    uint16_t num_hmetrics;
    int16_t  index_to_loc_format;
    int16_t  ascent;
    int16_t  descent;
    int16_t  line_gap;

    uint32_t cmap_subtable_offset;
    uint16_t cmap_format;
} SummaTtfFont;

/* ── API ───────────────────────────────────────────────────────────────── */

const char*      summa_ttf_error_string(SummaTtfError err);
uint32_t         summa_ttf_font_count(const uint8_t* data, size_t size);
SummaTtfError    summa_ttf_init(SummaTtfFont* font, const uint8_t* data, size_t size, uint32_t font_index);
float            summa_ttf_scale_for_pixel_height(const SummaTtfFont* font, float pixel_height);
float            summa_ttf_scale_for_em(const SummaTtfFont* font, float pixel_em);
SummaTtfVMetrics summa_ttf_vmetrics(const SummaTtfFont* font);
uint32_t         summa_ttf_find_glyph(const SummaTtfFont* font, uint32_t codepoint);
SummaTtfHMetrics summa_ttf_glyph_hmetrics(const SummaTtfFont* font, uint32_t glyph_id);
int32_t          summa_ttf_kern_advance(const SummaTtfFont* font, uint32_t glyph_a, uint32_t glyph_b);
bool             summa_ttf_glyph_box(const SummaTtfFont* font, uint32_t glyph_id, SummaTtfBox* out_box);
bool             summa_ttf_glyph_bitmap_box(
    const SummaTtfFont* font, uint32_t glyph_id, float scale_x, float scale_y, SummaTtfBox* out_box);
bool          summa_ttf_glyph_shape(const SummaTtfFont* font,
                                    uint32_t            glyph_id,
                                    SummaTtfVertex**    out_vertices,
                                    size_t*             out_count);
bool          summa_ttf_rasterize_glyph(const SummaTtfFont* font,
                                        uint32_t            glyph_id,
                                        float               scale_x,
                                        float               scale_y,
                                        uint8_t*            out_alpha,
                                        int32_t             out_w,
                                        int32_t             out_h,
                                        int32_t             out_stride);
SummaTtfAtlas summa_ttf_bake_range(
    const SummaTtfFont* font, float pixel_height, uint32_t first_codepoint, uint32_t glyph_count, uint32_t channels);
void summa_ttf_atlas_free(SummaTtfAtlas* atlas);

#endif /* SUMMA_TTF_H */

/* ── Implementation ────────────────────────────────────────────────────── */
#ifdef SUMMA_TTF_IMPLEMENTATION
#ifndef SUMMA_TTF_IMPLEMENTATION_ONCE
#define SUMMA_TTF_IMPLEMENTATION_ONCE

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_TTF_TAG(a, b, c, d)                                                                         \
    (((uint32_t)(uint8_t)(a) << 24u) | ((uint32_t)(uint8_t)(b) << 16u) | ((uint32_t)(uint8_t)(c) << 8u) | \
     (uint32_t)(uint8_t)(d))

#define SUMMA_TTF_MAX_COMPOUND_DEPTH 16u
#define SUMMA_TTF_MAX_POINTS 65535u
#define SUMMA_TTF_MAX_RASTER_DIM 4096
#define SUMMA_TTF_MAX_ATLAS_DIM 4096u
#define SUMMA_TTF_FLATNESS_SQ (0.25f * 0.25f)
#define SUMMA_TTF_MAX_CURVE_DEPTH 10u

static bool summa_ttf__range_ok(size_t size, size_t off, size_t len) {
    return off <= size && len <= size - off;
}

static uint16_t summa_ttf__u16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | (uint16_t)p[1]);
}

static int16_t summa_ttf__i16(const uint8_t* p) {
    return (int16_t)summa_ttf__u16(p);
}

static uint32_t summa_ttf__u32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) | ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static bool summa_ttf__is_sfnt_magic(uint32_t tag) {
    return tag == 0x00010000u || tag == SUMMA_TTF_TAG('t', 'r', 'u', 'e') || tag == SUMMA_TTF_TAG('O', 'T', 'T', 'O');
}

const char* summa_ttf_error_string(SummaTtfError err) {
    switch (err) {
    case SUMMA_TTF_OK:
        return "ok";
    case SUMMA_TTF_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_TTF_ERR_TRUNCATED:
        return "truncated font data";
    case SUMMA_TTF_ERR_BAD_MAGIC:
        return "invalid SFNT/TTC signature";
    case SUMMA_TTF_ERR_MISSING_TABLE:
        return "missing required TrueType table";
    case SUMMA_TTF_ERR_UNSUPPORTED:
        return "unsupported TrueType format";
    case SUMMA_TTF_ERR_OUT_OF_MEMORY:
        return "out of memory";
    case SUMMA_TTF_ERR_BUFFER_TOO_SMALL:
        return "atlas buffer too small";
    }
    return "unknown error";
}

uint32_t summa_ttf_font_count(const uint8_t* data, size_t size) {
    if (data == nullptr || size < 12u) {
        return 0u;
    }
    uint32_t magic = summa_ttf__u32(data);
    if (magic == SUMMA_TTF_TAG('t', 't', 'c', 'f')) {
        uint32_t n = summa_ttf__u32(data + 8u);
        if (n == 0u || n > (uint32_t)((size - 12u) / 4u)) {
            return 0u;
        }
        return n;
    }
    if (summa_ttf__is_sfnt_magic(magic)) {
        return 1u;
    }
    return 0u;
}

static int summa_ttf__cmap_rank(uint16_t platform_id, uint16_t encoding_id) {
    if (platform_id == 3u && encoding_id == 10u) {
        return 70;
    }
    if (platform_id == 0u && encoding_id == 4u) {
        return 60;
    }
    if (platform_id == 3u && encoding_id == 1u) {
        return 50;
    }
    if (platform_id == 0u && encoding_id == 3u) {
        return 45;
    }
    if (platform_id == 0u) {
        return 40;
    }
    if (platform_id == 3u && encoding_id == 0u) {
        return 30;
    }
    if (platform_id == 1u && encoding_id == 0u) {
        return 20;
    }
    return 10;
}

static bool summa_ttf__select_cmap(SummaTtfFont* font) {
    const uint8_t* cmap = font->data + font->cmap_off;
    if (font->cmap_len < 4u) {
        return false;
    }
    uint16_t n_subtables = summa_ttf__u16(cmap + 2u);
    if (!summa_ttf__range_ok(font->cmap_len, 4u, (size_t)n_subtables * 8u)) {
        return false;
    }

    int      best_rank = -1;
    uint32_t best_off  = 0u;
    uint16_t best_fmt  = 0u;

    for (uint16_t i = 0u; i < n_subtables; i++) {
        const uint8_t* rec  = cmap + 4u + (size_t)i * 8u;
        uint16_t       pid  = summa_ttf__u16(rec);
        uint16_t       eid  = summa_ttf__u16(rec + 2u);
        uint32_t       soff = summa_ttf__u32(rec + 4u);
        if (!summa_ttf__range_ok(font->cmap_len, soff, 2u)) {
            continue;
        }
        uint16_t fmt = summa_ttf__u16(cmap + soff);
        if (fmt != 0u && fmt != 4u && fmt != 6u && fmt != 12u) {
            continue;
        }
        int rank = summa_ttf__cmap_rank(pid, eid);
        if (rank > best_rank) {
            best_rank = rank;
            best_off  = font->cmap_off + soff;
            best_fmt  = fmt;
        }
    }

    if (best_rank < 0) {
        return false;
    }
    font->cmap_subtable_offset = best_off;
    font->cmap_format          = best_fmt;
    return true;
}

static bool summa_ttf__cff_index_info(
    const uint8_t* cff, size_t cff_len, uint32_t idx_off, uint16_t* out_count, uint32_t* out_end_off) {
    if (!summa_ttf__range_ok(cff_len, idx_off, 2u)) {
        return false;
    }
    uint16_t count = summa_ttf__u16(cff + idx_off);
    if (count == 0u) {
        if (out_count != nullptr) {
            *out_count = 0u;
        }
        if (out_end_off != nullptr) {
            *out_end_off = idx_off + 2u;
        }
        return true;
    }
    if (!summa_ttf__range_ok(cff_len, idx_off, 3u)) {
        return false;
    }
    uint8_t off_size = cff[idx_off + 2u];
    if (off_size < 1u || off_size > 4u) {
        return false;
    }
    size_t offs_pos = (size_t)idx_off + 3u;
    size_t offs_len = ((size_t)count + 1u) * (size_t)off_size;
    if (!summa_ttf__range_ok(cff_len, offs_pos, offs_len)) {
        return false;
    }
    size_t   data_base = offs_pos + offs_len;
    uint32_t first_off = 0u;
    uint32_t last_off  = 0u;
    for (uint8_t b = 0u; b < off_size; b++) {
        first_off = (first_off << 8u) | (uint32_t)cff[offs_pos + b];
        last_off  = (last_off << 8u) | (uint32_t)cff[offs_pos + (size_t)count * (size_t)off_size + b];
    }
    if (first_off == 0u || last_off < first_off || !summa_ttf__range_ok(cff_len, data_base, (size_t)(last_off - 1u))) {
        return false;
    }
    if (out_count != nullptr) {
        *out_count = count;
    }
    if (out_end_off != nullptr) {
        *out_end_off = (uint32_t)(data_base + (size_t)(last_off - 1u));
    }
    return true;
}

static bool summa_ttf__cff_index_get(const uint8_t*  cff,
                                     size_t          cff_len,
                                     uint32_t        idx_off,
                                     uint32_t        item_idx,
                                     const uint8_t** out_ptr,
                                     uint32_t*       out_len) {
    if (!summa_ttf__range_ok(cff_len, idx_off, 3u)) {
        return false;
    }
    uint16_t count = summa_ttf__u16(cff + idx_off);
    if (item_idx >= (uint32_t)count) {
        return false;
    }
    uint8_t off_size = cff[idx_off + 2u];
    if (off_size < 1u || off_size > 4u) {
        return false;
    }
    size_t offs_pos = (size_t)idx_off + 3u;
    size_t offs_len = ((size_t)count + 1u) * (size_t)off_size;
    if (!summa_ttf__range_ok(cff_len, offs_pos, offs_len)) {
        return false;
    }
    size_t   data_base = offs_pos + offs_len;
    uint32_t o0        = 0u;
    uint32_t o1        = 0u;
    size_t   p0        = offs_pos + (size_t)item_idx * (size_t)off_size;
    size_t   p1        = p0 + (size_t)off_size;
    for (uint8_t b = 0u; b < off_size; b++) {
        o0 = (o0 << 8u) | (uint32_t)cff[p0 + b];
        o1 = (o1 << 8u) | (uint32_t)cff[p1 + b];
    }
    if (o0 == 0u || o1 < o0) {
        return false;
    }
    size_t item_off = data_base + (size_t)(o0 - 1u);
    size_t item_len = (size_t)(o1 - o0);
    if (!summa_ttf__range_ok(cff_len, item_off, item_len)) {
        return false;
    }
    *out_ptr = cff + item_off;
    *out_len = (uint32_t)item_len;
    return true;
}

static bool summa_ttf__cff_parse_real(const uint8_t* buf, size_t len, size_t* io_pos, float* out_val) {
    double sign      = 1.0;
    double mant      = 0.0;
    double frac_div  = 1.0;
    bool   in_frac   = false;
    bool   in_exp    = false;
    int    exp_sign  = 1;
    int    exp_val   = 0;
    bool   saw_digit = false;
    size_t pos       = *io_pos;

    while (pos < len) {
        uint8_t byte = buf[pos++];
        for (int shift = 4; shift >= 0; shift -= 4) {
            uint8_t nib = (uint8_t)((byte >> (unsigned)shift) & 0x0Fu);
            if (nib == 0x0Fu) {
                if (!saw_digit) {
                    *out_val = 0.0f;
                    *io_pos  = pos;
                    return true;
                }
                double val = mant / frac_div;
                if (exp_val != 0) {
                    int e = exp_sign * exp_val;
                    if (e > 38) {
                        e = 38;
                    } else if (e < -38) {
                        e = -38;
                    }
                    val *= pow(10.0, (double)e);
                }
                *out_val = (float)(sign * val);
                *io_pos  = pos;
                return true;
            }
            if (nib <= 9u) {
                saw_digit = true;
                if (in_exp) {
                    if (exp_val < 1000) {
                        exp_val = exp_val * 10 + (int)nib;
                    }
                } else if (in_frac) {
                    if (frac_div < 1e12) {
                        mant = mant * 10.0 + (double)nib;
                        frac_div *= 10.0;
                    }
                } else {
                    mant = mant * 10.0 + (double)nib;
                }
            } else if (nib == 0x0Au) {
                in_frac = true;
            } else if (nib == 0x0Bu) {
                in_exp   = true;
                exp_sign = 1;
            } else if (nib == 0x0Cu) {
                in_exp   = true;
                exp_sign = -1;
            } else if (nib == 0x0Eu) {
                sign = -1.0;
            } else if (nib != 0x0Du) {
                return false;
            }
        }
    }
    return false;
}

typedef struct {
    uint32_t charstrings_off;
    uint32_t private_off;
    uint32_t private_size;
    uint32_t fdarray_off;
    uint32_t fdselect_off;
    uint32_t subrs_rel_off;
    bool     has_charstrings;
    bool     has_private;
    bool     has_fdarray;
    bool     has_fdselect;
    bool     has_subrs;
    bool     is_cid;
    bool     has_font_matrix;
    float    font_matrix[6];
} SummaTtfCffDict;

static bool summa_ttf__cff_parse_dict(const uint8_t* dict, size_t len, SummaTtfCffDict* out) {
    memset(out, 0, sizeof(*out));
    float  stack[48];
    size_t sp  = 0u;
    size_t pos = 0u;

    while (pos < len) {
        uint8_t b0 = dict[pos++];
        if (b0 == 28u) {
            if (!summa_ttf__range_ok(len, pos, 2u)) {
                return false;
            }
            if (sp < 48u) {
                stack[sp++] = (float)summa_ttf__i16(dict + pos);
            }
            pos += 2u;
        } else if (b0 == 29u) {
            if (!summa_ttf__range_ok(len, pos, 4u)) {
                return false;
            }
            uint32_t uv = summa_ttf__u32(dict + pos);
            if (sp < 48u) {
                stack[sp++] = (float)(int32_t)uv;
            }
            pos += 4u;
        } else if (b0 == 30u) {
            float v = 0.0f;
            if (!summa_ttf__cff_parse_real(dict, len, &pos, &v)) {
                return false;
            }
            if (sp < 48u) {
                stack[sp++] = v;
            }
        } else if (b0 >= 32u && b0 <= 246u) {
            if (sp < 48u) {
                stack[sp++] = (float)((int32_t)b0 - 139);
            }
        } else if (b0 >= 247u && b0 <= 250u) {
            if (pos >= len) {
                return false;
            }
            uint8_t b1 = dict[pos++];
            if (sp < 48u) {
                stack[sp++] = (float)(((int32_t)b0 - 247) * 256 + (int32_t)b1 + 108);
            }
        } else if (b0 >= 251u && b0 <= 254u) {
            if (pos >= len) {
                return false;
            }
            uint8_t b1 = dict[pos++];
            if (sp < 48u) {
                stack[sp++] = (float)(-((int32_t)b0 - 251) * 256 - (int32_t)b1 - 108);
            }
        } else if (b0 == 12u) {
            if (pos >= len) {
                return false;
            }
            uint8_t b1 = dict[pos++];
            if (b1 == 7u && sp >= 6u) {
                for (int k = 0; k < 6; k++) {
                    out->font_matrix[k] = stack[k];
                }
                out->has_font_matrix = true;
            } else if (b1 == 30u) {
                out->is_cid = true;
            } else if (b1 == 36u && sp >= 1u && stack[sp - 1u] >= 0.0f) {
                out->fdarray_off = (uint32_t)stack[sp - 1u];
                out->has_fdarray = true;
            } else if (b1 == 37u && sp >= 1u && stack[sp - 1u] >= 0.0f) {
                out->fdselect_off = (uint32_t)stack[sp - 1u];
                out->has_fdselect = true;
            }
            sp = 0u;
        } else {
            if (b0 == 17u && sp >= 1u && stack[sp - 1u] >= 0.0f) {
                out->charstrings_off = (uint32_t)stack[sp - 1u];
                out->has_charstrings = true;
            } else if (b0 == 18u && sp >= 2u && stack[0] >= 0.0f && stack[1] >= 0.0f) {
                out->private_size = (uint32_t)stack[0];
                out->private_off  = (uint32_t)stack[1];
                out->has_private  = true;
            } else if (b0 == 19u && sp >= 1u && stack[sp - 1u] >= 0.0f) {
                out->subrs_rel_off = (uint32_t)stack[sp - 1u];
                out->has_subrs     = true;
            }
            sp = 0u;
        }
    }
    return true;
}

static SummaTtfError summa_ttf__cff_init(SummaTtfFont* font) {
    if (font->cff_len < 4u) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }
    const uint8_t* cff     = font->data + font->cff_off;
    size_t         cff_len = (size_t)font->cff_len;
    uint8_t        major   = cff[0];
    uint8_t        hdr_sz  = cff[2];
    if (major != 1u) {
        return SUMMA_TTF_ERR_UNSUPPORTED;
    }
    if (hdr_sz < 4u || hdr_sz > cff_len) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    uint16_t name_cnt = 0u;
    uint32_t pos      = 0u;
    if (!summa_ttf__cff_index_info(cff, cff_len, (uint32_t)hdr_sz, &name_cnt, &pos)) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    uint32_t td_idx_off = pos;
    uint16_t td_cnt     = 0u;
    if (!summa_ttf__cff_index_info(cff, cff_len, td_idx_off, &td_cnt, &pos) || td_cnt == 0u) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    const uint8_t* td_ptr = nullptr;
    uint32_t       td_len = 0u;
    if (!summa_ttf__cff_index_get(cff, cff_len, td_idx_off, 0u, &td_ptr, &td_len)) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    /* Skip String INDEX */
    uint16_t str_cnt = 0u;
    if (!summa_ttf__cff_index_info(cff, cff_len, pos, &str_cnt, &pos)) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    /* Record Global Subr INDEX */
    uint32_t gsubr_off = pos;
    uint16_t gsubr_cnt = 0u;
    if (!summa_ttf__cff_index_info(cff, cff_len, gsubr_off, &gsubr_cnt, &pos)) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }
    font->cff_gsubrs_off  = gsubr_off;
    font->cff_gsubr_count = gsubr_cnt;

    SummaTtfCffDict td = {0};
    if (!summa_ttf__cff_parse_dict(td_ptr, (size_t)td_len, &td) || !td.has_charstrings) {
        return SUMMA_TTF_ERR_UNSUPPORTED;
    }

    uint16_t cs_cnt = 0u;
    if (!summa_ttf__cff_index_info(cff, cff_len, td.charstrings_off, &cs_cnt, &pos) || cs_cnt == 0u) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }
    font->cff_charstrings_off  = td.charstrings_off;
    font->cff_charstring_count = cs_cnt;
    font->cff_is_cid           = td.is_cid;
    font->cff_scale_x          = 1.0f;
    font->cff_scale_y          = 1.0f;
    if (td.has_font_matrix && isfinite(td.font_matrix[0]) && isfinite(td.font_matrix[3]) && td.font_matrix[0] > 0.0f &&
        td.font_matrix[3] > 0.0f) {
        font->cff_scale_x = td.font_matrix[0] * (float)font->units_per_em;
        font->cff_scale_y = td.font_matrix[3] * (float)font->units_per_em;
    }

    if (td.has_fdarray && td.has_fdselect) {
        uint16_t fd_cnt = 0u;
        if (summa_ttf__cff_index_info(cff, cff_len, td.fdarray_off, &fd_cnt, &pos) && fd_cnt > 0u &&
            td.fdselect_off < cff_len) {
            font->cff_fdarray_off  = td.fdarray_off;
            font->cff_fdselect_off = td.fdselect_off;
        }
    }

    if (td.has_private && td.private_size > 0u &&
        summa_ttf__range_ok(cff_len, td.private_off, (size_t)td.private_size)) {
        SummaTtfCffDict pd = {0};
        if (summa_ttf__cff_parse_dict(cff + td.private_off, (size_t)td.private_size, &pd) && pd.has_subrs) {
            uint32_t lsubr_off = td.private_off + pd.subrs_rel_off;
            if (lsubr_off >= td.private_off && lsubr_off < cff_len) {
                uint16_t lsubr_cnt = 0u;
                if (summa_ttf__cff_index_info(cff, cff_len, lsubr_off, &lsubr_cnt, &pos)) {
                    font->cff_lsubrs_off  = lsubr_off;
                    font->cff_lsubr_count = lsubr_cnt;
                }
            }
        }
    }

    return SUMMA_TTF_OK;
}

SummaTtfError summa_ttf_init(SummaTtfFont* font, const uint8_t* data, size_t size, uint32_t font_index) {
    if (font == nullptr || data == nullptr) {
        return SUMMA_TTF_ERR_INVALID_ARG;
    }
    memset(font, 0, sizeof(*font));
    if (size < 12u) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    uint32_t font_offset = 0u;
    uint32_t top_magic   = summa_ttf__u32(data);
    if (top_magic == SUMMA_TTF_TAG('t', 't', 'c', 'f')) {
        uint32_t n_fonts = summa_ttf__u32(data + 8u);
        if (n_fonts == 0u || !summa_ttf__range_ok(size, 12u, (size_t)n_fonts * 4u)) {
            return SUMMA_TTF_ERR_TRUNCATED;
        }
        if (font_index >= n_fonts) {
            return SUMMA_TTF_ERR_INVALID_ARG;
        }
        font_offset = summa_ttf__u32(data + 12u + (size_t)font_index * 4u);
    } else if (summa_ttf__is_sfnt_magic(top_magic)) {
        if (font_index != 0u) {
            return SUMMA_TTF_ERR_INVALID_ARG;
        }
    } else {
        return SUMMA_TTF_ERR_BAD_MAGIC;
    }

    if (!summa_ttf__range_ok(size, font_offset, 12u)) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }
    uint32_t sfnt_magic = summa_ttf__u32(data + font_offset);
    if (!summa_ttf__is_sfnt_magic(sfnt_magic)) {
        return SUMMA_TTF_ERR_BAD_MAGIC;
    }

    uint16_t num_tables = summa_ttf__u16(data + font_offset + 4u);
    if (!summa_ttf__range_ok(size, (size_t)font_offset + 12u, (size_t)num_tables * 16u)) {
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    font->data        = data;
    font->size        = size;
    font->font_offset = font_offset;

    for (uint16_t i = 0u; i < num_tables; i++) {
        const uint8_t* rec = data + font_offset + 12u + (size_t)i * 16u;
        uint32_t       tag = summa_ttf__u32(rec);
        uint32_t       off = summa_ttf__u32(rec + 8u);
        uint32_t       len = summa_ttf__u32(rec + 12u);
        if (!summa_ttf__range_ok(size, off, len)) {
            memset(font, 0, sizeof(*font));
            return SUMMA_TTF_ERR_TRUNCATED;
        }
        if (tag == SUMMA_TTF_TAG('h', 'e', 'a', 'd')) {
            font->head_off = off;
            font->head_len = len;
        } else if (tag == SUMMA_TTF_TAG('h', 'h', 'e', 'a')) {
            font->hhea_off = off;
            font->hhea_len = len;
        } else if (tag == SUMMA_TTF_TAG('m', 'a', 'x', 'p')) {
            font->maxp_off = off;
            font->maxp_len = len;
        } else if (tag == SUMMA_TTF_TAG('h', 'm', 't', 'x')) {
            font->hmtx_off = off;
            font->hmtx_len = len;
        } else if (tag == SUMMA_TTF_TAG('l', 'o', 'c', 'a')) {
            font->loca_off = off;
            font->loca_len = len;
        } else if (tag == SUMMA_TTF_TAG('g', 'l', 'y', 'f')) {
            font->glyf_off = off;
            font->glyf_len = len;
        } else if (tag == SUMMA_TTF_TAG('c', 'm', 'a', 'p')) {
            font->cmap_off = off;
            font->cmap_len = len;
        } else if (tag == SUMMA_TTF_TAG('k', 'e', 'r', 'n')) {
            font->kern_off = off;
            font->kern_len = len;
        } else if (tag == SUMMA_TTF_TAG('C', 'F', 'F', ' ')) {
            font->cff_off = off;
            font->cff_len = len;
        }
    }

    if (font->head_off == 0u || font->hhea_off == 0u || font->maxp_off == 0u || font->hmtx_off == 0u ||
        font->cmap_off == 0u) {
        memset(font, 0, sizeof(*font));
        return SUMMA_TTF_ERR_MISSING_TABLE;
    }

    if (font->head_len < 54u || font->hhea_len < 36u || font->maxp_len < 6u || font->cmap_len < 4u) {
        memset(font, 0, sizeof(*font));
        return SUMMA_TTF_ERR_TRUNCATED;
    }

    const uint8_t* head = data + font->head_off;
    if (summa_ttf__u32(head + 12u) != 0x5F0F3CF5u) {
        memset(font, 0, sizeof(*font));
        return SUMMA_TTF_ERR_BAD_MAGIC;
    }
    font->units_per_em        = summa_ttf__u16(head + 18u);
    font->index_to_loc_format = summa_ttf__i16(head + 50u);
    if (font->units_per_em == 0u) {
        memset(font, 0, sizeof(*font));
        return SUMMA_TTF_ERR_BAD_MAGIC;
    }

    const uint8_t* hhea = data + font->hhea_off;
    font->ascent        = summa_ttf__i16(hhea + 4u);
    font->descent       = summa_ttf__i16(hhea + 6u);
    font->line_gap      = summa_ttf__i16(hhea + 8u);
    font->num_hmetrics  = summa_ttf__u16(hhea + 34u);

    const uint8_t* maxp = data + font->maxp_off;
    font->num_glyphs    = summa_ttf__u16(maxp + 4u);

    if (font->cff_off != 0u) {
        font->is_cff          = true;
        SummaTtfError cff_err = summa_ttf__cff_init(font);
        if (cff_err != SUMMA_TTF_OK) {
            memset(font, 0, sizeof(*font));
            return cff_err;
        }
    } else {
        if (font->loca_off == 0u || font->glyf_off == 0u) {
            memset(font, 0, sizeof(*font));
            return SUMMA_TTF_ERR_MISSING_TABLE;
        }
        if (font->index_to_loc_format != 0 && font->index_to_loc_format != 1) {
            memset(font, 0, sizeof(*font));
            return SUMMA_TTF_ERR_UNSUPPORTED;
        }
        size_t loca_entry_sz = (font->index_to_loc_format == 0) ? 2u : 4u;
        if (!summa_ttf__range_ok(font->loca_len, 0u, ((size_t)font->num_glyphs + 1u) * loca_entry_sz)) {
            memset(font, 0, sizeof(*font));
            return SUMMA_TTF_ERR_TRUNCATED;
        }
    }

    if (!summa_ttf__select_cmap(font)) {
        memset(font, 0, sizeof(*font));
        return SUMMA_TTF_ERR_UNSUPPORTED;
    }

    return SUMMA_TTF_OK;
}

float summa_ttf_scale_for_pixel_height(const SummaTtfFont* font, float pixel_height) {
    if (font == nullptr || !isfinite(pixel_height) || pixel_height <= 0.0f) {
        return 0.0f;
    }
    int32_t span = (int32_t)font->ascent - (int32_t)font->descent;
    if (span <= 0) {
        return 0.0f;
    }
    return pixel_height / (float)span;
}

float summa_ttf_scale_for_em(const SummaTtfFont* font, float pixel_em) {
    if (font == nullptr || font->units_per_em == 0u || !isfinite(pixel_em) || pixel_em <= 0.0f) {
        return 0.0f;
    }
    return pixel_em / (float)font->units_per_em;
}

SummaTtfVMetrics summa_ttf_vmetrics(const SummaTtfFont* font) {
    if (font == nullptr) {
        return (SummaTtfVMetrics){0};
    }
    return (SummaTtfVMetrics){
        .ascent   = (int32_t)font->ascent,
        .descent  = (int32_t)font->descent,
        .line_gap = (int32_t)font->line_gap,
    };
}

uint32_t summa_ttf_find_glyph(const SummaTtfFont* font, uint32_t codepoint) {
    if (font == nullptr || font->data == nullptr || font->cmap_subtable_offset == 0u) {
        return 0u;
    }

    const uint8_t* data = font->data;
    size_t         size = font->size;
    size_t         sub  = (size_t)font->cmap_subtable_offset;
    uint32_t       gid  = 0u;

    if (font->cmap_format == 0u) {
        if (codepoint >= 256u || !summa_ttf__range_ok(size, sub, 6u + (size_t)codepoint + 1u)) {
            return 0u;
        }
        gid = (uint32_t)data[sub + 6u + codepoint];
    } else if (font->cmap_format == 4u) {
        if (codepoint > 0xFFFFu || !summa_ttf__range_ok(size, sub, 16u)) {
            return 0u;
        }
        uint16_t seg_count_x2 = summa_ttf__u16(data + sub + 6u);
        if ((seg_count_x2 & 1u) != 0u || seg_count_x2 < 2u) {
            return 0u;
        }
        uint16_t seg_count = (uint16_t)(seg_count_x2 >> 1u);
        size_t   need      = 16u + 4u * (size_t)seg_count_x2;
        if (!summa_ttf__range_ok(size, sub, need)) {
            return 0u;
        }

        size_t end_base       = sub + 14u;
        size_t start_base     = sub + 16u + (size_t)seg_count_x2;
        size_t delta_base     = sub + 16u + 2u * (size_t)seg_count_x2;
        size_t range_off_base = sub + 16u + 3u * (size_t)seg_count_x2;

        uint32_t lo = 0u;
        uint32_t hi = (uint32_t)seg_count;
        while (lo < hi) {
            uint32_t mid      = lo + (hi - lo) / 2u;
            uint16_t end_code = summa_ttf__u16(data + end_base + (size_t)mid * 2u);
            if ((uint32_t)end_code < codepoint) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        if (lo >= (uint32_t)seg_count) {
            return 0u;
        }

        uint16_t end_code   = summa_ttf__u16(data + end_base + (size_t)lo * 2u);
        uint16_t start_code = summa_ttf__u16(data + start_base + (size_t)lo * 2u);
        if (codepoint < (uint32_t)start_code || codepoint > (uint32_t)end_code) {
            return 0u;
        }

        uint16_t delta     = summa_ttf__u16(data + delta_base + (size_t)lo * 2u);
        size_t   ro_pos    = range_off_base + (size_t)lo * 2u;
        uint16_t range_off = summa_ttf__u16(data + ro_pos);
        if (range_off == 0u) {
            gid = (codepoint + (uint32_t)delta) & 0xFFFFu;
        } else {
            size_t glyph_pos = ro_pos + (size_t)range_off + 2u * (size_t)(codepoint - (uint32_t)start_code);
            if (!summa_ttf__range_ok(size, glyph_pos, 2u)) {
                return 0u;
            }
            uint16_t raw = summa_ttf__u16(data + glyph_pos);
            gid          = (raw == 0u) ? 0u : (((uint32_t)raw + (uint32_t)delta) & 0xFFFFu);
        }
    } else if (font->cmap_format == 6u) {
        if (!summa_ttf__range_ok(size, sub, 10u)) {
            return 0u;
        }
        uint16_t first = summa_ttf__u16(data + sub + 6u);
        uint16_t count = summa_ttf__u16(data + sub + 8u);
        if (codepoint < (uint32_t)first || codepoint >= (uint32_t)first + (uint32_t)count) {
            return 0u;
        }
        size_t pos = sub + 10u + 2u * (size_t)(codepoint - (uint32_t)first);
        if (!summa_ttf__range_ok(size, pos, 2u)) {
            return 0u;
        }
        gid = (uint32_t)summa_ttf__u16(data + pos);
    } else if (font->cmap_format == 12u) {
        if (!summa_ttf__range_ok(size, sub, 16u)) {
            return 0u;
        }
        uint32_t n_groups = summa_ttf__u32(data + sub + 12u);
        if (n_groups > (uint32_t)((size - (sub + 16u)) / 12u)) {
            return 0u;
        }
        uint32_t lo = 0u;
        uint32_t hi = n_groups;
        while (lo < hi) {
            uint32_t       mid   = lo + (hi - lo) / 2u;
            const uint8_t* entry = data + sub + 16u + (size_t)mid * 12u;
            uint32_t       start = summa_ttf__u32(entry);
            uint32_t       end   = summa_ttf__u32(entry + 4u);
            if (codepoint < start) {
                hi = mid;
            } else if (codepoint > end) {
                lo = mid + 1u;
            } else {
                uint32_t start_gid = summa_ttf__u32(entry + 8u);
                gid                = start_gid + (codepoint - start);
                break;
            }
        }
    }

    return gid < (uint32_t)font->num_glyphs ? gid : 0u;
}

SummaTtfHMetrics summa_ttf_glyph_hmetrics(const SummaTtfFont* font, uint32_t glyph_id) {
    SummaTtfHMetrics out = {0};
    if (font == nullptr || font->data == nullptr || font->num_hmetrics == 0u ||
        glyph_id >= (uint32_t)font->num_glyphs) {
        return out;
    }

    const uint8_t* hmtx = font->data + font->hmtx_off;
    if (glyph_id < (uint32_t)font->num_hmetrics) {
        size_t pos = (size_t)glyph_id * 4u;
        if (summa_ttf__range_ok(font->hmtx_len, pos, 4u)) {
            out.advance_width     = (int32_t)summa_ttf__u16(hmtx + pos);
            out.left_side_bearing = (int32_t)summa_ttf__i16(hmtx + pos + 2u);
        }
    } else {
        size_t adv_pos = ((size_t)font->num_hmetrics - 1u) * 4u;
        size_t lsb_pos = (size_t)font->num_hmetrics * 4u + ((size_t)glyph_id - (size_t)font->num_hmetrics) * 2u;
        if (summa_ttf__range_ok(font->hmtx_len, adv_pos, 4u)) {
            out.advance_width = (int32_t)summa_ttf__u16(hmtx + adv_pos);
        }
        if (summa_ttf__range_ok(font->hmtx_len, lsb_pos, 2u)) {
            out.left_side_bearing = (int32_t)summa_ttf__i16(hmtx + lsb_pos);
        }
    }
    return out;
}

int32_t summa_ttf_kern_advance(const SummaTtfFont* font, uint32_t glyph_a, uint32_t glyph_b) {
    if (font == nullptr || font->data == nullptr || font->kern_off == 0u || font->kern_len < 4u || glyph_a > 0xFFFFu ||
        glyph_b > 0xFFFFu) {
        return 0;
    }

    const uint8_t* kern    = font->data + font->kern_off;
    uint16_t       version = summa_ttf__u16(kern);
    if (version != 0u) {
        return 0;
    }
    uint16_t n_tables = summa_ttf__u16(kern + 2u);
    size_t   pos      = 4u;
    uint32_t needle   = (glyph_a << 16u) | glyph_b;

    for (uint16_t t = 0u; t < n_tables; t++) {
        if (!summa_ttf__range_ok(font->kern_len, pos, 6u)) {
            break;
        }
        uint16_t length   = summa_ttf__u16(kern + pos + 2u);
        uint16_t coverage = summa_ttf__u16(kern + pos + 4u);
        if (length < 6u || !summa_ttf__range_ok(font->kern_len, pos, (size_t)length)) {
            break;
        }

        uint16_t format = (uint16_t)(coverage >> 8u);
        if (format == 0u && (coverage & 1u) != 0u && (coverage & 0x0Cu) == 0u && length >= 14u) {
            uint16_t n_pairs = summa_ttf__u16(kern + pos + 6u);
            if (summa_ttf__range_ok((size_t)length, 14u, (size_t)n_pairs * 6u)) {
                uint32_t lo = 0u;
                uint32_t hi = (uint32_t)n_pairs;
                while (lo < hi) {
                    uint32_t       mid   = lo + (hi - lo) / 2u;
                    const uint8_t* entry = kern + pos + 14u + (size_t)mid * 6u;
                    uint32_t       key   = summa_ttf__u32(entry);
                    if (needle < key) {
                        hi = mid;
                    } else if (needle > key) {
                        lo = mid + 1u;
                    } else {
                        return (int32_t)summa_ttf__i16(entry + 4u);
                    }
                }
            }
        }
        pos += (size_t)length;
    }

    return 0;
}

static bool summa_ttf__glyph_range(const SummaTtfFont* font, uint32_t glyph_id, uint32_t* out_off, uint32_t* out_len) {
    if (font == nullptr || font->data == nullptr || glyph_id >= (uint32_t)font->num_glyphs) {
        return false;
    }
    const uint8_t* loca = font->data + font->loca_off;
    uint32_t       o0   = 0u;
    uint32_t       o1   = 0u;
    if (font->index_to_loc_format == 0) {
        size_t pos = (size_t)glyph_id * 2u;
        if (!summa_ttf__range_ok(font->loca_len, pos, 4u)) {
            return false;
        }
        o0 = (uint32_t)summa_ttf__u16(loca + pos) * 2u;
        o1 = (uint32_t)summa_ttf__u16(loca + pos + 2u) * 2u;
    } else {
        size_t pos = (size_t)glyph_id * 4u;
        if (!summa_ttf__range_ok(font->loca_len, pos, 8u)) {
            return false;
        }
        o0 = summa_ttf__u32(loca + pos);
        o1 = summa_ttf__u32(loca + pos + 4u);
    }

    if (o1 <= o0) {
        *out_off = font->glyf_off;
        *out_len = 0u;
        return true;
    }
    uint32_t glen = o1 - o0;
    if (!summa_ttf__range_ok(font->glyf_len, o0, glen)) {
        return false;
    }
    *out_off = font->glyf_off + o0;
    *out_len = glen;
    return true;
}

static void
summa_ttf__expand_bbox_pt(float x, float y, float* min_x, float* min_y, float* max_x, float* max_y, bool* has) {
    if (!*has) {
        *min_x = x;
        *max_x = x;
        *min_y = y;
        *max_y = y;
        *has   = true;
    } else {
        if (x < *min_x) {
            *min_x = x;
        }
        if (x > *max_x) {
            *max_x = x;
        }
        if (y < *min_y) {
            *min_y = y;
        }
        if (y > *max_y) {
            *max_y = y;
        }
    }
}

static void summa_ttf__expand_cubic_1d(float p0, float p1, float p2, float p3, float* lo, float* hi) {
    if (p3 < *lo) {
        *lo = p3;
    }
    if (p3 > *hi) {
        *hi = p3;
    }
    float a = -p0 + 3.0f * p1 - 3.0f * p2 + p3;
    float b = 2.0f * (p0 - 2.0f * p1 + p2);
    float c = p1 - p0;
    float ts[2];
    int   nt = 0;
    if (fabsf(a) < 1e-6f) {
        if (fabsf(b) >= 1e-6f) {
            ts[nt++] = -c / b;
        }
    } else {
        float disc = b * b - 4.0f * a * c;
        if (disc >= 0.0f) {
            float sd = sqrtf(disc);
            ts[nt++] = (-b + sd) / (2.0f * a);
            ts[nt++] = (-b - sd) / (2.0f * a);
        }
    }
    for (int i = 0; i < nt; i++) {
        float t = ts[i];
        if (t > 0.0f && t < 1.0f) {
            float mt = 1.0f - t;
            float v  = mt * mt * mt * p0 + 3.0f * mt * mt * t * p1 + 3.0f * mt * t * t * p2 + t * t * t * p3;
            if (v < *lo) {
                *lo = v;
            }
            if (v > *hi) {
                *hi = v;
            }
        }
    }
}

bool summa_ttf_glyph_box(const SummaTtfFont* font, uint32_t glyph_id, SummaTtfBox* out_box) {
    if (font == nullptr || out_box == nullptr) {
        return false;
    }
    if (font->is_cff) {
        SummaTtfVertex* verts = nullptr;
        size_t          count = 0u;
        if (!summa_ttf_glyph_shape(font, glyph_id, &verts, &count) || count == 0u) {
            free(verts);
            return false;
        }
        float min_x = 0.0f, min_y = 0.0f, max_x = 0.0f, max_y = 0.0f;
        float cx = 0.0f, cy = 0.0f;
        bool  has = false;
        for (size_t i = 0u; i < count; i++) {
            SummaTtfVertex v = verts[i];
            if (v.type == SUMMA_TTF_VMOVE || v.type == SUMMA_TTF_VLINE) {
                summa_ttf__expand_bbox_pt(v.x, v.y, &min_x, &min_y, &max_x, &max_y, &has);
                cx = v.x;
                cy = v.y;
            } else if (v.type == SUMMA_TTF_VCUBIC) {
                if (!has) {
                    summa_ttf__expand_bbox_pt(cx, cy, &min_x, &min_y, &max_x, &max_y, &has);
                }
                summa_ttf__expand_cubic_1d(cx, v.cx, v.cx1, v.x, &min_x, &max_x);
                summa_ttf__expand_cubic_1d(cy, v.cy, v.cy1, v.y, &min_y, &max_y);
                cx = v.x;
                cy = v.y;
            } else if (v.type == SUMMA_TTF_VCURVE) {
                summa_ttf__expand_bbox_pt(v.cx, v.cy, &min_x, &min_y, &max_x, &max_y, &has);
                summa_ttf__expand_bbox_pt(v.x, v.y, &min_x, &min_y, &max_x, &max_y, &has);
                cx = v.x;
                cy = v.y;
            }
        }
        free(verts);
        if (!has) {
            return false;
        }
        out_box->x0 = (int32_t)floorf(min_x);
        out_box->y0 = (int32_t)floorf(min_y);
        out_box->x1 = (int32_t)ceilf(max_x);
        out_box->y1 = (int32_t)ceilf(max_y);
        return true;
    }
    uint32_t off = 0u;
    uint32_t len = 0u;
    if (!summa_ttf__glyph_range(font, glyph_id, &off, &len) || len < 10u) {
        return false;
    }
    const uint8_t* g = font->data + off;
    out_box->x0      = (int32_t)summa_ttf__i16(g + 2u);
    out_box->y0      = (int32_t)summa_ttf__i16(g + 4u);
    out_box->x1      = (int32_t)summa_ttf__i16(g + 6u);
    out_box->y1      = (int32_t)summa_ttf__i16(g + 8u);
    return true;
}

bool summa_ttf_glyph_bitmap_box(
    const SummaTtfFont* font, uint32_t glyph_id, float scale_x, float scale_y, SummaTtfBox* out_box) {
    if (out_box == nullptr || !isfinite(scale_x) || !isfinite(scale_y) || scale_x <= 0.0f || scale_y <= 0.0f) {
        return false;
    }
    SummaTtfBox box = {0};
    if (!summa_ttf_glyph_box(font, glyph_id, &box)) {
        *out_box = (SummaTtfBox){0, 0, 0, 0};
        return false;
    }
    out_box->x0 = (int32_t)floorf((float)box.x0 * scale_x);
    out_box->y0 = (int32_t)floorf(-(float)box.y1 * scale_y);
    out_box->x1 = (int32_t)ceilf((float)box.x1 * scale_x);
    out_box->y1 = (int32_t)ceilf(-(float)box.y0 * scale_y);
    return true;
}

typedef struct {
    SummaTtfVertex* data;
    size_t          count;
    size_t          cap;
} SummaTtfVec;

typedef struct {
    float   x;
    float   y;
    uint8_t on_curve;
} SummaTtfRawPt;

typedef struct {
    SummaTtfRawPt* data;
    size_t         count;
    size_t         cap;
} SummaTtfPtVec;

static bool summa_ttf__push_vtx_cubic(SummaTtfVec* vec, float x, float y, float cx0, float cy0, float cx1, float cy1) {
    if (vec->count == vec->cap) {
        size_t          next_cap = (vec->cap == 0u) ? 64u : vec->cap * 2u;
        SummaTtfVertex* next     = (SummaTtfVertex*)realloc(vec->data, next_cap * sizeof(*next));
        if (next == nullptr) {
            return false;
        }
        vec->data = next;
        vec->cap  = next_cap;
    }
    vec->data[vec->count++] = (SummaTtfVertex){
        .x    = x,
        .y    = y,
        .cx   = cx0,
        .cy   = cy0,
        .cx1  = cx1,
        .cy1  = cy1,
        .type = SUMMA_TTF_VCUBIC,
    };
    return true;
}

static bool summa_ttf__push_vtx(SummaTtfVec* vec, uint8_t type, float x, float y, float cx, float cy) {
    if (vec->count == vec->cap) {
        size_t          next_cap = (vec->cap == 0u) ? 64u : vec->cap * 2u;
        SummaTtfVertex* next     = (SummaTtfVertex*)realloc(vec->data, next_cap * sizeof(*next));
        if (next == nullptr) {
            return false;
        }
        vec->data = next;
        vec->cap  = next_cap;
    }
    vec->data[vec->count++] = (SummaTtfVertex){
        .x    = x,
        .y    = y,
        .cx   = cx,
        .cy   = cy,
        .cx1  = 0.0f,
        .cy1  = 0.0f,
        .type = type,
    };
    return true;
}

static bool summa_ttf__push_raw_pt(SummaTtfPtVec* vec, float x, float y, uint8_t on_curve) {
    if (vec->count == vec->cap) {
        size_t         next_cap = (vec->cap == 0u) ? 64u : vec->cap * 2u;
        SummaTtfRawPt* next     = (SummaTtfRawPt*)realloc(vec->data, next_cap * sizeof(*next));
        if (next == nullptr) {
            return false;
        }
        vec->data = next;
        vec->cap  = next_cap;
    }
    vec->data[vec->count++] = (SummaTtfRawPt){
        .x        = x,
        .y        = y,
        .on_curve = on_curve,
    };
    return true;
}

static float summa_ttf__f2dot14(const uint8_t* p) {
    return (float)summa_ttf__i16(p) / 16384.0f;
}

static bool summa_ttf__emit_simple_contour(SummaTtfVec* vec, const SummaTtfRawPt* pts, size_t n) {
    if (n < 2u) {
        return true;
    }

    float sx            = 0.0f;
    float sy            = 0.0f;
    float cx            = 0.0f;
    float cy            = 0.0f;
    bool  has_off       = false;
    bool  need_end_line = false;

    if (pts[0].on_curve) {
        sx            = pts[0].x;
        sy            = pts[0].y;
        need_end_line = true;
        if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VMOVE, sx, sy, 0.0f, 0.0f)) {
            return false;
        }
    } else if (pts[n - 1u].on_curve) {
        sx      = pts[n - 1u].x;
        sy      = pts[n - 1u].y;
        cx      = pts[0].x;
        cy      = pts[0].y;
        has_off = true;
        if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VMOVE, sx, sy, 0.0f, 0.0f)) {
            return false;
        }
    } else {
        sx      = 0.5f * (pts[n - 1u].x + pts[0].x);
        sy      = 0.5f * (pts[n - 1u].y + pts[0].y);
        cx      = pts[0].x;
        cy      = pts[0].y;
        has_off = true;
        if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VMOVE, sx, sy, 0.0f, 0.0f)) {
            return false;
        }
    }

    for (size_t j = 1u; j < n; j++) {
        float   px = pts[j].x;
        float   py = pts[j].y;
        uint8_t on = pts[j].on_curve;
        if (!has_off) {
            if (on) {
                if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VLINE, px, py, 0.0f, 0.0f)) {
                    return false;
                }
            } else {
                cx      = px;
                cy      = py;
                has_off = true;
            }
        } else {
            if (on) {
                if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VCURVE, px, py, cx, cy)) {
                    return false;
                }
                has_off = false;
            } else {
                float mx = 0.5f * (cx + px);
                float my = 0.5f * (cy + py);
                if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VCURVE, mx, my, cx, cy)) {
                    return false;
                }
                cx = px;
                cy = py;
            }
        }
    }

    if (has_off) {
        if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VCURVE, sx, sy, cx, cy)) {
            return false;
        }
    } else if (need_end_line) {
        if (!summa_ttf__push_vtx(vec, SUMMA_TTF_VLINE, sx, sy, 0.0f, 0.0f)) {
            return false;
        }
    }

    return true;
}

static bool summa_ttf__decode_simple_points(const uint8_t* g,
                                            uint32_t       glen,
                                            int16_t        num_contours,
                                            uint16_t**     out_ends,
                                            SummaTtfRawPt* out_pts,
                                            uint32_t*      out_npts) {
    size_t hdr_end = 10u + (size_t)num_contours * 2u;
    if (!summa_ttf__range_ok(glen, hdr_end, 2u)) {
        return false;
    }

    uint16_t* ends = (uint16_t*)malloc((size_t)num_contours * sizeof(uint16_t));
    if (ends == nullptr) {
        return false;
    }

    uint32_t prev_end = 0u;
    for (int16_t c = 0; c < num_contours; c++) {
        uint16_t e = summa_ttf__u16(g + 10u + (size_t)c * 2u);
        if (c > 0 && e < prev_end) {
            free(ends);
            return false;
        }
        prev_end = e;
        ends[c]  = e;
    }

    uint32_t num_points = prev_end + 1u;
    if (num_points > SUMMA_TTF_MAX_POINTS) {
        free(ends);
        return false;
    }

    uint16_t instr_len = summa_ttf__u16(g + hdr_end);
    size_t   pos       = hdr_end + 2u;
    if (!summa_ttf__range_ok(glen, pos, instr_len)) {
        free(ends);
        return false;
    }
    pos += instr_len;

    uint8_t* flags = (uint8_t*)malloc(num_points);
    if (flags == nullptr) {
        free(ends);
        return false;
    }

    uint32_t p = 0u;
    while (p < num_points) {
        if (pos >= glen) {
            free(flags);
            free(ends);
            return false;
        }
        uint8_t fl = g[pos++];
        flags[p++] = fl;
        if ((fl & 0x08u) != 0u) {
            if (pos >= glen) {
                free(flags);
                free(ends);
                return false;
            }
            uint8_t rep = g[pos++];
            if (p + (uint32_t)rep > num_points) {
                free(flags);
                free(ends);
                return false;
            }
            for (uint8_t r = 0u; r < rep; r++) {
                flags[p++] = fl;
            }
        }
    }

    int32_t cur_x = 0;
    for (uint32_t i = 0u; i < num_points; i++) {
        uint8_t fl = flags[i];
        int32_t dx = 0;
        if ((fl & 0x02u) != 0u) {
            if (pos >= glen) {
                free(flags);
                free(ends);
                return false;
            }
            int32_t v = (int32_t)g[pos++];
            dx        = ((fl & 0x10u) != 0u) ? v : -v;
        } else if ((fl & 0x10u) == 0u) {
            if (!summa_ttf__range_ok(glen, pos, 2u)) {
                free(flags);
                free(ends);
                return false;
            }
            dx = (int32_t)summa_ttf__i16(g + pos);
            pos += 2u;
        }
        cur_x += dx;
        out_pts[i].x        = (float)cur_x;
        out_pts[i].on_curve = (uint8_t)(fl & 0x01u);
    }

    int32_t cur_y = 0;
    for (uint32_t i = 0u; i < num_points; i++) {
        uint8_t fl = flags[i];
        int32_t dy = 0;
        if ((fl & 0x04u) != 0u) {
            if (pos >= glen) {
                free(flags);
                free(ends);
                return false;
            }
            int32_t v = (int32_t)g[pos++];
            dy        = ((fl & 0x20u) != 0u) ? v : -v;
        } else if ((fl & 0x20u) == 0u) {
            if (!summa_ttf__range_ok(glen, pos, 2u)) {
                free(flags);
                free(ends);
                return false;
            }
            dy = (int32_t)summa_ttf__i16(g + pos);
            pos += 2u;
        }
        cur_y += dy;
        out_pts[i].y = (float)cur_y;
    }

    free(flags);
    *out_ends = ends;
    *out_npts = num_points;
    return true;
}

static bool summa_ttf__shape_rec(
    const SummaTtfFont* font, uint32_t glyph_id, uint32_t depth, SummaTtfVec* out_vec, SummaTtfPtVec* out_raw_pts) {
    if (depth > SUMMA_TTF_MAX_COMPOUND_DEPTH) {
        return false;
    }

    uint32_t off = 0u;
    uint32_t len = 0u;
    if (!summa_ttf__glyph_range(font, glyph_id, &off, &len)) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    if (len < 10u) {
        return false;
    }

    const uint8_t* g            = font->data + off;
    int16_t        num_contours = summa_ttf__i16(g);
    if (num_contours == 0) {
        return true;
    }

    if (num_contours > 0) {
        size_t hdr_end = 10u + (size_t)num_contours * 2u;
        if (hdr_end > len) {
            return false;
        }
        uint16_t       last_end = summa_ttf__u16(g + hdr_end - 2u);
        uint32_t       max_pts  = (uint32_t)last_end + 1u;
        SummaTtfRawPt* pts      = (SummaTtfRawPt*)malloc((size_t)max_pts * sizeof(*pts));
        if (pts == nullptr) {
            return false;
        }
        uint16_t* ends = nullptr;
        uint32_t  npts = 0u;
        if (!summa_ttf__decode_simple_points(g, len, num_contours, &ends, pts, &npts)) {
            free(pts);
            return false;
        }

        if (out_raw_pts != nullptr) {
            for (uint32_t i = 0u; i < npts; i++) {
                if (!summa_ttf__push_raw_pt(out_raw_pts, pts[i].x, pts[i].y, pts[i].on_curve)) {
                    free(ends);
                    free(pts);
                    return false;
                }
            }
        }

        uint32_t start = 0u;
        for (int16_t c = 0; c < num_contours; c++) {
            uint32_t end = (uint32_t)ends[c];
            if (end >= start && end < npts) {
                size_t cnt = (size_t)(end - start + 1u);
                if (!summa_ttf__emit_simple_contour(out_vec, pts + start, cnt)) {
                    free(ends);
                    free(pts);
                    return false;
                }
            }
            start = end + 1u;
        }

        free(ends);
        free(pts);
        return true;
    }

    /* Compound glyph */
    size_t   pos   = 10u;
    uint16_t flags = 0x0020u;
    while ((flags & 0x0020u) != 0u) {
        if (!summa_ttf__range_ok(len, pos, 4u)) {
            return false;
        }
        flags             = summa_ttf__u16(g + pos);
        uint16_t comp_gid = summa_ttf__u16(g + pos + 2u);
        pos += 4u;

        int32_t arg1 = 0;
        int32_t arg2 = 0;
        if ((flags & 0x0001u) != 0u) {
            if (!summa_ttf__range_ok(len, pos, 4u)) {
                return false;
            }
            if ((flags & 0x0002u) != 0u) {
                arg1 = (int32_t)summa_ttf__i16(g + pos);
                arg2 = (int32_t)summa_ttf__i16(g + pos + 2u);
            } else {
                arg1 = (int32_t)summa_ttf__u16(g + pos);
                arg2 = (int32_t)summa_ttf__u16(g + pos + 2u);
            }
            pos += 4u;
        } else {
            if (!summa_ttf__range_ok(len, pos, 2u)) {
                return false;
            }
            if ((flags & 0x0002u) != 0u) {
                arg1 = (int32_t)(int8_t)g[pos];
                arg2 = (int32_t)(int8_t)g[pos + 1u];
            } else {
                arg1 = (int32_t)g[pos];
                arg2 = (int32_t)g[pos + 1u];
            }
            pos += 2u;
        }

        float m00 = 1.0f;
        float m01 = 0.0f;
        float m10 = 0.0f;
        float m11 = 1.0f;
        if ((flags & 0x0008u) != 0u) {
            if (!summa_ttf__range_ok(len, pos, 2u)) {
                return false;
            }
            m00 = summa_ttf__f2dot14(g + pos);
            m11 = m00;
            pos += 2u;
        } else if ((flags & 0x0040u) != 0u) {
            if (!summa_ttf__range_ok(len, pos, 4u)) {
                return false;
            }
            m00 = summa_ttf__f2dot14(g + pos);
            m11 = summa_ttf__f2dot14(g + pos + 2u);
            pos += 4u;
        } else if ((flags & 0x0080u) != 0u) {
            if (!summa_ttf__range_ok(len, pos, 8u)) {
                return false;
            }
            m00 = summa_ttf__f2dot14(g + pos);
            m10 = summa_ttf__f2dot14(g + pos + 2u);
            m01 = summa_ttf__f2dot14(g + pos + 4u);
            m11 = summa_ttf__f2dot14(g + pos + 6u);
            pos += 8u;
        }

        SummaTtfVec   comp_vec = {0};
        SummaTtfPtVec comp_pts = {0};
        if (!summa_ttf__shape_rec(font, comp_gid, depth + 1u, &comp_vec, &comp_pts)) {
            free(comp_vec.data);
            free(comp_pts.data);
            return false;
        }

        float tx = 0.0f;
        float ty = 0.0f;
        if ((flags & 0x0002u) != 0u) {
            float dx = (float)arg1;
            float dy = (float)arg2;
            if ((flags & 0x0800u) != 0u) {
                tx = m00 * dx + m01 * dy;
                ty = m10 * dx + m11 * dy;
            } else {
                tx = dx;
                ty = dy;
            }
        } else if (out_raw_pts != nullptr && (size_t)arg1 < out_raw_pts->count && (size_t)arg2 < comp_pts.count) {
            float cx = m00 * comp_pts.data[arg2].x + m01 * comp_pts.data[arg2].y;
            float cy = m10 * comp_pts.data[arg2].x + m11 * comp_pts.data[arg2].y;
            tx       = out_raw_pts->data[arg1].x - cx;
            ty       = out_raw_pts->data[arg1].y - cy;
        }

        for (size_t i = 0u; i < comp_vec.count; i++) {
            SummaTtfVertex v   = comp_vec.data[i];
            float          nx  = m00 * v.x + m01 * v.y + tx;
            float          ny  = m10 * v.x + m11 * v.y + ty;
            float          ncx = 0.0f;
            float          ncy = 0.0f;
            if (v.type == SUMMA_TTF_VCURVE) {
                ncx = m00 * v.cx + m01 * v.cy + tx;
                ncy = m10 * v.cx + m11 * v.cy + ty;
            }
            if (!summa_ttf__push_vtx(out_vec, v.type, nx, ny, ncx, ncy)) {
                free(comp_vec.data);
                free(comp_pts.data);
                return false;
            }
        }

        if (out_raw_pts != nullptr) {
            for (size_t i = 0u; i < comp_pts.count; i++) {
                float px = m00 * comp_pts.data[i].x + m01 * comp_pts.data[i].y + tx;
                float py = m10 * comp_pts.data[i].x + m11 * comp_pts.data[i].y + ty;
                if (!summa_ttf__push_raw_pt(out_raw_pts, px, py, comp_pts.data[i].on_curve)) {
                    free(comp_vec.data);
                    free(comp_pts.data);
                    return false;
                }
            }
        }

        free(comp_vec.data);
        free(comp_pts.data);
    }

    return true;
}

typedef struct {
    const SummaTtfFont* font;
    const uint8_t*      cff;
    size_t              cff_len;
    uint32_t            lsubrs_off;
    uint16_t            lsubr_count;
    SummaTtfVec*        out_vec;
    float               stack[64];
    size_t              sp;
    float               x;
    float               y;
    float               start_x;
    float               start_y;
    bool                subpath_open;
    bool                has_width;
    uint32_t            n_stems;
    bool                done;
} SummaTtfCffState;

static int32_t summa_ttf__cff_subr_bias(uint16_t count) {
    if (count < 1240u) {
        return 107;
    }
    if (count < 33900u) {
        return 1131;
    }
    return 32768;
}

static bool
summa_ttf__cff_fdselect(const uint8_t* cff, size_t cff_len, uint32_t fdselect_off, uint32_t gid, uint8_t* out_fd) {
    if (fdselect_off >= cff_len) {
        return false;
    }
    uint8_t fmt = cff[fdselect_off];
    if (fmt == 0u) {
        if (!summa_ttf__range_ok(cff_len, (size_t)fdselect_off + 1u, (size_t)gid + 1u)) {
            return false;
        }
        *out_fd = cff[fdselect_off + 1u + gid];
        return true;
    }
    if (fmt == 3u) {
        if (!summa_ttf__range_ok(cff_len, fdselect_off, 3u)) {
            return false;
        }
        uint16_t n_ranges = summa_ttf__u16(cff + fdselect_off + 1u);
        if (!summa_ttf__range_ok(cff_len, (size_t)fdselect_off + 3u, (size_t)n_ranges * 3u + 2u)) {
            return false;
        }
        for (uint16_t i = 0u; i < n_ranges; i++) {
            size_t   rec   = (size_t)fdselect_off + 3u + (size_t)i * 3u;
            uint16_t first = summa_ttf__u16(cff + rec);
            uint8_t  fd    = cff[rec + 2u];
            uint16_t next  = summa_ttf__u16(cff + rec + 3u);
            if (gid >= (uint32_t)first && gid < (uint32_t)next) {
                *out_fd = fd;
                return true;
            }
        }
    }
    return false;
}

static bool summa_ttf__cff_close_subpath(SummaTtfCffState* st) {
    if (!st->subpath_open) {
        return true;
    }
    st->subpath_open = false;
    if (fabsf(st->x - st->start_x) > 1e-4f || fabsf(st->y - st->start_y) > 1e-4f) {
        return summa_ttf__push_vtx(st->out_vec,
                                   SUMMA_TTF_VLINE,
                                   st->start_x * st->font->cff_scale_x,
                                   st->start_y * st->font->cff_scale_y,
                                   0.0f,
                                   0.0f);
    }
    return true;
}

static bool summa_ttf__cff_moveto_rel(SummaTtfCffState* st, float dx, float dy) {
    if (!summa_ttf__cff_close_subpath(st)) {
        return false;
    }
    st->x += dx;
    st->y += dy;
    st->start_x      = st->x;
    st->start_y      = st->y;
    st->subpath_open = true;
    return summa_ttf__push_vtx(
        st->out_vec, SUMMA_TTF_VMOVE, st->x * st->font->cff_scale_x, st->y * st->font->cff_scale_y, 0.0f, 0.0f);
}

static bool summa_ttf__cff_lineto_rel(SummaTtfCffState* st, float dx, float dy) {
    st->x += dx;
    st->y += dy;
    return summa_ttf__push_vtx(
        st->out_vec, SUMMA_TTF_VLINE, st->x * st->font->cff_scale_x, st->y * st->font->cff_scale_y, 0.0f, 0.0f);
}

static bool
summa_ttf__cff_curveto_rel(SummaTtfCffState* st, float dx1, float dy1, float dx2, float dy2, float dx3, float dy3) {
    float cx0 = st->x + dx1;
    float cy0 = st->y + dy1;
    float cx1 = cx0 + dx2;
    float cy1 = cy0 + dy2;
    float ex  = cx1 + dx3;
    float ey  = cy1 + dy3;
    st->x     = ex;
    st->y     = ey;
    return summa_ttf__push_vtx_cubic(st->out_vec,
                                     ex * st->font->cff_scale_x,
                                     ey * st->font->cff_scale_y,
                                     cx0 * st->font->cff_scale_x,
                                     cy0 * st->font->cff_scale_y,
                                     cx1 * st->font->cff_scale_x,
                                     cy1 * st->font->cff_scale_y);
}

static bool summa_ttf__cff_run_cs(SummaTtfCffState* st, const uint8_t* code, uint32_t len, uint32_t depth) {
    if (depth > SUMMA_TTF_MAX_COMPOUND_DEPTH) {
        return false;
    }
    uint32_t pos = 0u;
    while (pos < len && !st->done) {
        uint8_t b = code[pos++];
        if (b == 28u) {
            if (!summa_ttf__range_ok(len, pos, 2u)) {
                return false;
            }
            if (st->sp < 64u) {
                st->stack[st->sp++] = (float)summa_ttf__i16(code + pos);
            }
            pos += 2u;
        } else if (b >= 32u && b <= 246u) {
            if (st->sp < 64u) {
                st->stack[st->sp++] = (float)((int32_t)b - 139);
            }
        } else if (b >= 247u && b <= 250u) {
            if (pos >= len) {
                return false;
            }
            uint8_t b1 = code[pos++];
            if (st->sp < 64u) {
                st->stack[st->sp++] = (float)(((int32_t)b - 247) * 256 + (int32_t)b1 + 108);
            }
        } else if (b >= 251u && b <= 254u) {
            if (pos >= len) {
                return false;
            }
            uint8_t b1 = code[pos++];
            if (st->sp < 64u) {
                st->stack[st->sp++] = (float)(-((int32_t)b - 251) * 256 - (int32_t)b1 - 108);
            }
        } else if (b == 255u) {
            if (!summa_ttf__range_ok(len, pos, 4u)) {
                return false;
            }
            int32_t fx = (int32_t)summa_ttf__u32(code + pos);
            if (st->sp < 64u) {
                st->stack[st->sp++] = (float)fx / 65536.0f;
            }
            pos += 4u;
        } else if (b == 10u || b == 29u) {
            if (st->sp == 0u) {
                return false;
            }
            int32_t        raw_idx  = (int32_t)st->stack[--st->sp];
            bool           is_glob  = (b == 29u);
            uint32_t       subr_off = is_glob ? st->font->cff_gsubrs_off : st->lsubrs_off;
            uint16_t       subr_cnt = is_glob ? st->font->cff_gsubr_count : st->lsubr_count;
            int32_t        idx      = raw_idx + summa_ttf__cff_subr_bias(subr_cnt);
            const uint8_t* sp_ptr   = nullptr;
            uint32_t       sp_len   = 0u;
            if (idx < 0 || (uint32_t)idx >= (uint32_t)subr_cnt ||
                !summa_ttf__cff_index_get(st->cff, st->cff_len, subr_off, (uint32_t)idx, &sp_ptr, &sp_len)) {
                return false;
            }
            if (!summa_ttf__cff_run_cs(st, sp_ptr, sp_len, depth + 1u)) {
                return false;
            }
        } else if (b == 11u) {
            return true;
        } else if (b == 14u) {
            st->has_width = true;
            if (!summa_ttf__cff_close_subpath(st)) {
                return false;
            }
            st->sp   = 0u;
            st->done = true;
            return true;
        } else if (b == 1u || b == 3u || b == 18u || b == 23u || b == 19u || b == 20u) {
            size_t base = 0u;
            if (!st->has_width && (st->sp & 1u) != 0u) {
                base          = 1u;
                st->has_width = true;
            } else if (st->sp > 0u) {
                st->has_width = true;
            }
            if (st->sp > base) {
                st->n_stems += (uint32_t)((st->sp - base) / 2u);
            }
            st->sp = 0u;
            if (b == 19u || b == 20u) {
                uint32_t mask_bytes = (st->n_stems + 7u) / 8u;
                if (!summa_ttf__range_ok(len, pos, mask_bytes)) {
                    return false;
                }
                pos += mask_bytes;
            }
        } else if (b == 21u) {
            size_t base   = (!st->has_width && st->sp > 2u) ? 1u : 0u;
            st->has_width = true;
            if (st->sp >= base + 2u) {
                if (!summa_ttf__cff_moveto_rel(st, st->stack[base], st->stack[base + 1u])) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 22u) {
            size_t base   = (!st->has_width && st->sp > 1u) ? 1u : 0u;
            st->has_width = true;
            if (st->sp >= base + 1u) {
                if (!summa_ttf__cff_moveto_rel(st, st->stack[base], 0.0f)) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 4u) {
            size_t base   = (!st->has_width && st->sp > 1u) ? 1u : 0u;
            st->has_width = true;
            if (st->sp >= base + 1u) {
                if (!summa_ttf__cff_moveto_rel(st, 0.0f, st->stack[base])) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 5u) {
            for (size_t j = 0u; j + 2u <= st->sp; j += 2u) {
                if (!summa_ttf__cff_lineto_rel(st, st->stack[j], st->stack[j + 1u])) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 6u || b == 7u) {
            bool horiz = (b == 6u);
            for (size_t j = 0u; j < st->sp; j++) {
                float dx = horiz ? st->stack[j] : 0.0f;
                float dy = horiz ? 0.0f : st->stack[j];
                if (!summa_ttf__cff_lineto_rel(st, dx, dy)) {
                    return false;
                }
                horiz = !horiz;
            }
            st->sp = 0u;
        } else if (b == 8u) {
            for (size_t j = 0u; j + 6u <= st->sp; j += 6u) {
                if (!summa_ttf__cff_curveto_rel(st,
                                                st->stack[j],
                                                st->stack[j + 1u],
                                                st->stack[j + 2u],
                                                st->stack[j + 3u],
                                                st->stack[j + 4u],
                                                st->stack[j + 5u])) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 24u) {
            size_t j = 0u;
            while (j + 8u <= st->sp) {
                if (!summa_ttf__cff_curveto_rel(st,
                                                st->stack[j],
                                                st->stack[j + 1u],
                                                st->stack[j + 2u],
                                                st->stack[j + 3u],
                                                st->stack[j + 4u],
                                                st->stack[j + 5u])) {
                    return false;
                }
                j += 6u;
            }
            if (j + 2u <= st->sp) {
                if (!summa_ttf__cff_lineto_rel(st, st->stack[j], st->stack[j + 1u])) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 25u) {
            size_t j = 0u;
            while (j + 8u <= st->sp) {
                if (!summa_ttf__cff_lineto_rel(st, st->stack[j], st->stack[j + 1u])) {
                    return false;
                }
                j += 2u;
            }
            if (j + 6u <= st->sp) {
                if (!summa_ttf__cff_curveto_rel(st,
                                                st->stack[j],
                                                st->stack[j + 1u],
                                                st->stack[j + 2u],
                                                st->stack[j + 3u],
                                                st->stack[j + 4u],
                                                st->stack[j + 5u])) {
                    return false;
                }
            }
            st->sp = 0u;
        } else if (b == 26u) {
            size_t j   = 0u;
            float  dx1 = 0.0f;
            if ((st->sp & 3u) == 1u && st->sp >= 5u) {
                dx1 = st->stack[j++];
            }
            while (j + 4u <= st->sp) {
                if (!summa_ttf__cff_curveto_rel(
                        st, dx1, st->stack[j], st->stack[j + 1u], st->stack[j + 2u], 0.0f, st->stack[j + 3u])) {
                    return false;
                }
                dx1 = 0.0f;
                j += 4u;
            }
            st->sp = 0u;
        } else if (b == 27u) {
            size_t j   = 0u;
            float  dy1 = 0.0f;
            if ((st->sp & 3u) == 1u && st->sp >= 5u) {
                dy1 = st->stack[j++];
            }
            while (j + 4u <= st->sp) {
                if (!summa_ttf__cff_curveto_rel(
                        st, st->stack[j], dy1, st->stack[j + 1u], st->stack[j + 2u], st->stack[j + 3u], 0.0f)) {
                    return false;
                }
                dy1 = 0.0f;
                j += 4u;
            }
            st->sp = 0u;
        } else if (b == 30u || b == 31u) {
            size_t j     = 0u;
            bool   horiz = (b == 31u);
            while (j + 4u <= st->sp) {
                size_t rem = st->sp - j;
                if (horiz) {
                    float dx1 = st->stack[j];
                    float dx2 = st->stack[j + 1u];
                    float dy2 = st->stack[j + 2u];
                    float dy3 = st->stack[j + 3u];
                    float dx3 = (rem == 5u) ? st->stack[j + 4u] : 0.0f;
                    j += (rem == 5u) ? 5u : 4u;
                    if (!summa_ttf__cff_curveto_rel(st, dx1, 0.0f, dx2, dy2, dx3, dy3)) {
                        return false;
                    }
                } else {
                    float dy1 = st->stack[j];
                    float dx2 = st->stack[j + 1u];
                    float dy2 = st->stack[j + 2u];
                    float dx3 = st->stack[j + 3u];
                    float dy3 = (rem == 5u) ? st->stack[j + 4u] : 0.0f;
                    j += (rem == 5u) ? 5u : 4u;
                    if (!summa_ttf__cff_curveto_rel(st, 0.0f, dy1, dx2, dy2, dx3, dy3)) {
                        return false;
                    }
                }
                horiz = !horiz;
            }
            st->sp = 0u;
        } else if (b == 12u) {
            if (pos >= len) {
                return false;
            }
            uint8_t op2 = code[pos++];
            if (op2 == 34u && st->sp >= 7u) {
                float dx1 = st->stack[0], dx2 = st->stack[1], dy2 = st->stack[2], dx3 = st->stack[3];
                float dx4 = st->stack[4], dx5 = st->stack[5], dx6 = st->stack[6];
                if (!summa_ttf__cff_curveto_rel(st, dx1, 0.0f, dx2, dy2, dx3, 0.0f) ||
                    !summa_ttf__cff_curveto_rel(st, dx4, 0.0f, dx5, -dy2, dx6, 0.0f)) {
                    return false;
                }
            } else if (op2 == 35u && st->sp >= 12u) {
                if (!summa_ttf__cff_curveto_rel(
                        st, st->stack[0], st->stack[1], st->stack[2], st->stack[3], st->stack[4], st->stack[5]) ||
                    !summa_ttf__cff_curveto_rel(
                        st, st->stack[6], st->stack[7], st->stack[8], st->stack[9], st->stack[10], st->stack[11])) {
                    return false;
                }
            } else if (op2 == 36u && st->sp >= 9u) {
                float dx1 = st->stack[0], dy1 = st->stack[1], dx2 = st->stack[2], dy2 = st->stack[3];
                float dx3 = st->stack[4], dx4 = st->stack[5], dx5 = st->stack[6], dy5 = st->stack[7];
                float dx6 = st->stack[8];
                if (!summa_ttf__cff_curveto_rel(st, dx1, dy1, dx2, dy2, dx3, 0.0f) ||
                    !summa_ttf__cff_curveto_rel(st, dx4, 0.0f, dx5, dy5, dx6, -(dy1 + dy2 + dy5))) {
                    return false;
                }
            } else if (op2 == 37u && st->sp >= 11u) {
                float dx1 = st->stack[0], dy1 = st->stack[1], dx2 = st->stack[2], dy2 = st->stack[3];
                float dx3 = st->stack[4], dy3 = st->stack[5], dx4 = st->stack[6], dy4 = st->stack[7];
                float dx5 = st->stack[8], dy5 = st->stack[9], d6 = st->stack[10];
                float sx  = dx1 + dx2 + dx3 + dx4 + dx5;
                float sy  = dy1 + dy2 + dy3 + dy4 + dy5;
                float dx6 = (fabsf(sx) > fabsf(sy)) ? d6 : -sx;
                float dy6 = (fabsf(sx) > fabsf(sy)) ? -sy : d6;
                if (!summa_ttf__cff_curveto_rel(st, dx1, dy1, dx2, dy2, dx3, dy3) ||
                    !summa_ttf__cff_curveto_rel(st, dx4, dy4, dx5, dy5, dx6, dy6)) {
                    return false;
                }
            }
            st->sp = 0u;
        } else {
            st->sp = 0u;
        }
    }
    return true;
}

static bool summa_ttf__cff_glyph_shape(const SummaTtfFont* font, uint32_t glyph_id, SummaTtfVec* out_vec) {
    if (glyph_id >= (uint32_t)font->cff_charstring_count) {
        return false;
    }
    const uint8_t* cff     = font->data + font->cff_off;
    size_t         cff_len = (size_t)font->cff_len;
    const uint8_t* cs_ptr  = nullptr;
    uint32_t       cs_len  = 0u;
    if (!summa_ttf__cff_index_get(cff, cff_len, font->cff_charstrings_off, glyph_id, &cs_ptr, &cs_len)) {
        return false;
    }

    SummaTtfCffState st = {
        .font        = font,
        .cff         = cff,
        .cff_len     = cff_len,
        .lsubrs_off  = font->cff_lsubrs_off,
        .lsubr_count = font->cff_lsubr_count,
        .out_vec     = out_vec,
    };

    if (font->cff_is_cid && font->cff_fdarray_off != 0u && font->cff_fdselect_off != 0u) {
        uint8_t fd = 0u;
        if (summa_ttf__cff_fdselect(cff, cff_len, font->cff_fdselect_off, glyph_id, &fd)) {
            const uint8_t* fdd_ptr = nullptr;
            uint32_t       fdd_len = 0u;
            if (summa_ttf__cff_index_get(cff, cff_len, font->cff_fdarray_off, (uint32_t)fd, &fdd_ptr, &fdd_len)) {
                SummaTtfCffDict fdd = {0};
                if (summa_ttf__cff_parse_dict(fdd_ptr, (size_t)fdd_len, &fdd) && fdd.has_private &&
                    fdd.private_size > 0u && summa_ttf__range_ok(cff_len, fdd.private_off, (size_t)fdd.private_size)) {
                    SummaTtfCffDict pd = {0};
                    if (summa_ttf__cff_parse_dict(cff + fdd.private_off, (size_t)fdd.private_size, &pd) &&
                        pd.has_subrs) {
                        uint32_t lsubr_off = fdd.private_off + pd.subrs_rel_off;
                        uint16_t lcnt      = 0u;
                        uint32_t end_off   = 0u;
                        if (lsubr_off >= fdd.private_off &&
                            summa_ttf__cff_index_info(cff, cff_len, lsubr_off, &lcnt, &end_off)) {
                            st.lsubrs_off  = lsubr_off;
                            st.lsubr_count = lcnt;
                        }
                    }
                }
            }
        }
    }

    if (!summa_ttf__cff_run_cs(&st, cs_ptr, cs_len, 0u)) {
        return false;
    }
    return summa_ttf__cff_close_subpath(&st);
}

bool summa_ttf_glyph_shape(const SummaTtfFont* font,
                           uint32_t            glyph_id,
                           SummaTtfVertex**    out_vertices,
                           size_t*             out_count) {
    if (font == nullptr || font->data == nullptr || out_vertices == nullptr || out_count == nullptr) {
        return false;
    }
    *out_vertices = nullptr;
    *out_count    = 0u;

    SummaTtfVec vec = {0};
    if (font->is_cff) {
        if (!summa_ttf__cff_glyph_shape(font, glyph_id, &vec)) {
            free(vec.data);
            return false;
        }
        *out_vertices = vec.data;
        *out_count    = vec.count;
        return true;
    }

    SummaTtfPtVec pts = {0};
    if (!summa_ttf__shape_rec(font, glyph_id, 0u, &vec, &pts)) {
        free(vec.data);
        free(pts.data);
        return false;
    }
    free(pts.data);
    *out_vertices = vec.data;
    *out_count    = vec.count;
    return true;
}

typedef struct {
    float*  deltas;
    int32_t width;
    int32_t height;
} SummaTtfRaster;

static void summa_ttf__accum_edge(SummaTtfRaster* r, float x0, float y0, float x1, float y1) {
    float total_dy = y1 - y0;
    if (fabsf(total_dy) <= 1e-6f) {
        return;
    }

    float dir = (total_dy > 0.0f) ? 1.0f : -1.0f;
    float sy0 = (total_dy > 0.0f) ? y0 : y1;
    float sy1 = (total_dy > 0.0f) ? y1 : y0;
    float sx0 = (total_dy > 0.0f) ? x0 : x1;
    float sx1 = (total_dy > 0.0f) ? x1 : x0;

    if (sy1 <= 0.0f || sy0 >= (float)r->height) {
        return;
    }

    float slope_x_per_y = (sx1 - sx0) / (sy1 - sy0);

    int32_t y_start = (int32_t)floorf(fmaxf(sy0, 0.0f));
    int32_t y_end   = (int32_t)ceilf(fminf(sy1, (float)r->height));
    if (y_start < 0) {
        y_start = 0;
    }
    if (y_end > r->height) {
        y_end = r->height;
    }

    size_t stride = (size_t)r->width + 1u;

    for (int32_t y = y_start; y < y_end; y++) {
        float ya = fmaxf(sy0, (float)y);
        float yb = fminf(sy1, (float)(y + 1));
        float dy = yb - ya;
        if (dy <= 1e-6f) {
            continue;
        }

        float  xa  = sx0 + (ya - sy0) * slope_x_per_y;
        float  xb  = sx0 + (yb - sy0) * slope_x_per_y;
        float  xlo = fminf(xa, xb);
        float  xhi = fmaxf(xa, xb);
        float* row = r->deltas + (size_t)y * stride;

        if (xhi <= 0.0f) {
            row[0] += dir * dy;
            continue;
        }
        if (xlo >= (float)r->width) {
            continue;
        }

        if (xhi - xlo <= 1e-6f) {
            int32_t ix = (int32_t)floorf(xlo);
            if (ix < 0) {
                ix = 0;
            }
            if (ix >= r->width) {
                continue;
            }
            float frac = xlo - (float)ix;
            float area = dir * dy * (1.0f - frac);
            row[ix] += area;
            row[ix + 1] += dir * dy - area;
            continue;
        }

        float dy_dx = dy / (xhi - xlo);
        float xc    = xlo;
        if (xc < 0.0f) {
            float sub_dy = (0.0f - xc) * dy_dx;
            row[0] += dir * sub_dy;
            xc = 0.0f;
        }

        float x_end = fminf(xhi, (float)r->width);
        while (xc < x_end) {
            int32_t ix = (int32_t)floorf(xc);
            if (ix < 0) {
                ix = 0;
            }
            if (ix >= r->width) {
                break;
            }
            float xn     = fminf(x_end, (float)(ix + 1));
            float sub_dy = (xn - xc) * dy_dx;
            float mid    = 0.5f * (xc + xn) - (float)ix;
            float area   = dir * sub_dy * (1.0f - mid);
            row[ix] += area;
            row[ix + 1] += dir * sub_dy - area;
            xc = xn;
        }
    }
}

static void summa_ttf__flatten_quad(
    SummaTtfRaster* r, float x0, float y0, float cx, float cy, float x1, float y1, uint32_t depth) {
    float mx   = 0.5f * (x0 + x1);
    float my   = 0.5f * (y0 + y1);
    float dx   = mx - cx;
    float dy   = my - cy;
    float d_sq = dx * dx + dy * dy;

    if (depth >= SUMMA_TTF_MAX_CURVE_DEPTH || d_sq <= SUMMA_TTF_FLATNESS_SQ) {
        summa_ttf__accum_edge(r, x0, y0, x1, y1);
        return;
    }

    float q0x = 0.5f * (x0 + cx);
    float q0y = 0.5f * (y0 + cy);
    float q1x = 0.5f * (cx + x1);
    float q1y = 0.5f * (cy + y1);
    float rx  = 0.5f * (q0x + q1x);
    float ry  = 0.5f * (q0y + q1y);

    summa_ttf__flatten_quad(r, x0, y0, q0x, q0y, rx, ry, depth + 1u);
    summa_ttf__flatten_quad(r, rx, ry, q1x, q1y, x1, y1, depth + 1u);
}

static void summa_ttf__flatten_cubic(SummaTtfRaster* r,
                                     float           x0,
                                     float           y0,
                                     float           cx0,
                                     float           cy0,
                                     float           cx1,
                                     float           cy1,
                                     float           x1,
                                     float           y1,
                                     uint32_t        depth) {
    float ux = 3.0f * cx0 - 2.0f * x0 - x1;
    float uy = 3.0f * cy0 - 2.0f * y0 - y1;
    float vx = 3.0f * cx1 - x0 - 2.0f * x1;
    float vy = 3.0f * cy1 - y0 - 2.0f * y1;
    if (depth >= SUMMA_TTF_MAX_CURVE_DEPTH ||
        (fmaxf(ux * ux, vx * vx) + fmaxf(uy * uy, vy * vy)) <= 16.0f * SUMMA_TTF_FLATNESS_SQ) {
        summa_ttf__accum_edge(r, x0, y0, x1, y1);
        return;
    }
    float x01   = 0.5f * (x0 + cx0);
    float y01   = 0.5f * (y0 + cy0);
    float x12   = 0.5f * (cx0 + cx1);
    float y12   = 0.5f * (cy0 + cy1);
    float x23   = 0.5f * (cx1 + x1);
    float y23   = 0.5f * (cy1 + y1);
    float x012  = 0.5f * (x01 + x12);
    float y012  = 0.5f * (y01 + y12);
    float x123  = 0.5f * (x12 + x23);
    float y123  = 0.5f * (y12 + y23);
    float x0123 = 0.5f * (x012 + x123);
    float y0123 = 0.5f * (y012 + y123);
    summa_ttf__flatten_cubic(r, x0, y0, x01, y01, x012, y012, x0123, y0123, depth + 1u);
    summa_ttf__flatten_cubic(r, x0123, y0123, x123, y123, x23, y23, x1, y1, depth + 1u);
}

bool summa_ttf_rasterize_glyph(const SummaTtfFont* font,
                               uint32_t            glyph_id,
                               float               scale_x,
                               float               scale_y,
                               uint8_t*            out_alpha,
                               int32_t             out_w,
                               int32_t             out_h,
                               int32_t             out_stride) {
    if (font == nullptr || out_alpha == nullptr || !isfinite(scale_x) || !isfinite(scale_y) || scale_x <= 0.0f ||
        scale_y <= 0.0f || out_w <= 0 || out_h <= 0 || out_w > SUMMA_TTF_MAX_RASTER_DIM ||
        out_h > SUMMA_TTF_MAX_RASTER_DIM || out_stride < out_w) {
        return false;
    }

    SummaTtfBox b = {0};
    if (!summa_ttf_glyph_bitmap_box(font, glyph_id, scale_x, scale_y, &b)) {
        for (int32_t y = 0; y < out_h; y++) {
            memset(out_alpha + (size_t)y * (size_t)out_stride, 0, (size_t)out_w);
        }
        return true;
    }

    SummaTtfVertex* verts = nullptr;
    size_t          count = 0u;
    if (!summa_ttf_glyph_shape(font, glyph_id, &verts, &count)) {
        return false;
    }
    if (count == 0u) {
        free(verts);
        for (int32_t y = 0; y < out_h; y++) {
            memset(out_alpha + (size_t)y * (size_t)out_stride, 0, (size_t)out_w);
        }
        return true;
    }

    size_t stride = (size_t)out_w + 1u;
    float* deltas = (float*)calloc((size_t)out_h * stride, sizeof(float));
    if (deltas == nullptr) {
        free(verts);
        return false;
    }

    SummaTtfRaster raster = {.deltas = deltas, .width = out_w, .height = out_h};
    float          ox     = (float)b.x0;
    float          oy     = (float)b.y0;
    float          cur_x  = 0.0f;
    float          cur_y  = 0.0f;
    float          sub_x  = 0.0f;
    float          sub_y  = 0.0f;
    bool           active = false;

    for (size_t i = 0u; i < count; i++) {
        SummaTtfVertex v  = verts[i];
        float          px = v.x * scale_x - ox;
        float          py = -v.y * scale_y - oy;
        if (v.type == SUMMA_TTF_VMOVE) {
            if (active && (fabsf(cur_x - sub_x) > 1e-4f || fabsf(cur_y - sub_y) > 1e-4f)) {
                summa_ttf__accum_edge(&raster, cur_x, cur_y, sub_x, sub_y);
            }
            cur_x  = px;
            cur_y  = py;
            sub_x  = px;
            sub_y  = py;
            active = true;
        } else if (v.type == SUMMA_TTF_VLINE) {
            summa_ttf__accum_edge(&raster, cur_x, cur_y, px, py);
            cur_x = px;
            cur_y = py;
        } else if (v.type == SUMMA_TTF_VCURVE) {
            float pcx = v.cx * scale_x - ox;
            float pcy = -v.cy * scale_y - oy;
            summa_ttf__flatten_quad(&raster, cur_x, cur_y, pcx, pcy, px, py, 0u);
            cur_x = px;
            cur_y = py;
        } else if (v.type == SUMMA_TTF_VCUBIC) {
            float pcx0 = v.cx * scale_x - ox;
            float pcy0 = -v.cy * scale_y - oy;
            float pcx1 = v.cx1 * scale_x - ox;
            float pcy1 = -v.cy1 * scale_y - oy;
            summa_ttf__flatten_cubic(&raster, cur_x, cur_y, pcx0, pcy0, pcx1, pcy1, px, py, 0u);
            cur_x = px;
            cur_y = py;
        }
    }
    if (active && (fabsf(cur_x - sub_x) > 1e-4f || fabsf(cur_y - sub_y) > 1e-4f)) {
        summa_ttf__accum_edge(&raster, cur_x, cur_y, sub_x, sub_y);
    }

    for (int32_t y = 0; y < out_h; y++) {
        const float* row = deltas + (size_t)y * stride;
        uint8_t*     dst = out_alpha + (size_t)y * (size_t)out_stride;
        float        acc = 0.0f;
        for (int32_t x = 0; x < out_w; x++) {
            acc += row[x];
            float cov = fabsf(acc);
            if (cov > 1.0f) {
                cov = 1.0f;
            }
            dst[x] = (uint8_t)(cov * 255.0f + 0.5f);
        }
    }

    free(deltas);
    free(verts);
    return true;
}

SummaTtfAtlas summa_ttf_bake_range(
    const SummaTtfFont* font, float pixel_height, uint32_t first_codepoint, uint32_t glyph_count, uint32_t channels) {
    SummaTtfAtlas out = {0};
    if (font == nullptr || font->data == nullptr || !isfinite(pixel_height) || pixel_height <= 0.0f ||
        glyph_count == 0u || (channels != 1u && channels != 4u)) {
        out.error = SUMMA_TTF_ERR_INVALID_ARG;
        return out;
    }

    float scale = summa_ttf_scale_for_pixel_height(font, pixel_height);
    if (scale <= 0.0f) {
        out.error = SUMMA_TTF_ERR_BAD_MAGIC;
        return out;
    }

    SummaTtfBakedGlyph* glyphs = (SummaTtfBakedGlyph*)calloc(glyph_count, sizeof(*glyphs));
    if (glyphs == nullptr) {
        out.error = SUMMA_TTF_ERR_OUT_OF_MEMORY;
        return out;
    }

    uint32_t dim = (pixel_height <= 22.0f) ? 256u : ((pixel_height <= 48.0f) ? 512u : 1024u);
    while (dim <= SUMMA_TTF_MAX_ATLAS_DIM) {
        uint8_t* alpha = (uint8_t*)calloc((size_t)dim * (size_t)dim, 1u);
        if (alpha == nullptr) {
            free(glyphs);
            out.error = SUMMA_TTF_ERR_OUT_OF_MEMORY;
            return out;
        }

        uint32_t pen_x = 1u;
        uint32_t pen_y = 1u;
        uint32_t row_h = 0u;
        bool     fit   = true;
        bool     oom   = false;

        for (uint32_t i = 0u; i < glyph_count; i++) {
            uint32_t         cp  = first_codepoint + i;
            uint32_t         gid = summa_ttf_find_glyph(font, cp);
            SummaTtfHMetrics hm  = summa_ttf_glyph_hmetrics(font, gid);
            SummaTtfBox      box = {0};
            bool             has = summa_ttf_glyph_bitmap_box(font, gid, scale, scale, &box);
            int32_t          gw  = has ? (box.x1 - box.x0) : 0;
            int32_t          gh  = has ? (box.y1 - box.y0) : 0;
            if (gw < 0) {
                gw = 0;
            }
            if (gh < 0) {
                gh = 0;
            }

            if (gw > 0 && gh > 0) {
                if ((uint32_t)gw + 2u > dim || (uint32_t)gh + 2u > dim) {
                    fit = false;
                    break;
                }
                if (pen_x + (uint32_t)gw + 1u > dim) {
                    pen_x = 1u;
                    pen_y += row_h + 1u;
                    row_h = 0u;
                }
                if (pen_y + (uint32_t)gh + 1u > dim) {
                    fit = false;
                    break;
                }
                if (!summa_ttf_rasterize_glyph(
                        font, gid, scale, scale, alpha + (size_t)pen_y * dim + pen_x, gw, gh, (int32_t)dim)) {
                    oom = true;
                    fit = false;
                    break;
                }
                glyphs[i] = (SummaTtfBakedGlyph){
                    .x0       = (float)pen_x,
                    .y0       = (float)pen_y,
                    .x1       = (float)(pen_x + (uint32_t)gw),
                    .y1       = (float)(pen_y + (uint32_t)gh),
                    .xoff     = (float)box.x0,
                    .yoff     = (float)box.y0,
                    .xadvance = (float)hm.advance_width * scale,
                };
                pen_x += (uint32_t)gw + 1u;
                if ((uint32_t)gh > row_h) {
                    row_h = (uint32_t)gh;
                }
            } else {
                glyphs[i] = (SummaTtfBakedGlyph){
                    .x0       = 0.0f,
                    .y0       = 0.0f,
                    .x1       = 0.0f,
                    .y1       = 0.0f,
                    .xoff     = (float)box.x0,
                    .yoff     = (float)box.y0,
                    .xadvance = (float)hm.advance_width * scale,
                };
            }
        }

        if (oom) {
            free(alpha);
            free(glyphs);
            out.error = SUMMA_TTF_ERR_OUT_OF_MEMORY;
            return out;
        }

        if (fit) {
            uint8_t* final_pixels = alpha;
            if (channels == 4u) {
                size_t texels = (size_t)dim * (size_t)dim;
                final_pixels  = (uint8_t*)malloc(texels * 4u);
                if (final_pixels == nullptr) {
                    free(alpha);
                    free(glyphs);
                    out.error = SUMMA_TTF_ERR_OUT_OF_MEMORY;
                    return out;
                }
                for (size_t p = 0u; p < texels; p++) {
                    final_pixels[p * 4u + 0u] = 255u;
                    final_pixels[p * 4u + 1u] = 255u;
                    final_pixels[p * 4u + 2u] = 255u;
                    final_pixels[p * 4u + 3u] = alpha[p];
                }
                free(alpha);
            }

            out.pixels          = final_pixels;
            out.width           = dim;
            out.height          = dim;
            out.channels        = channels;
            out.pixel_height    = pixel_height;
            out.ascent          = (float)font->ascent * scale;
            out.descent         = (float)font->descent * scale;
            out.line_gap        = (float)font->line_gap * scale;
            out.first_codepoint = first_codepoint;
            out.glyph_count     = glyph_count;
            out.glyphs          = glyphs;
            out.error           = SUMMA_TTF_OK;
            return out;
        }

        free(alpha);
        if (dim == SUMMA_TTF_MAX_ATLAS_DIM) {
            break;
        }
        dim *= 2u;
    }

    free(glyphs);
    out.error = SUMMA_TTF_ERR_BUFFER_TOO_SMALL;
    return out;
}

void summa_ttf_atlas_free(SummaTtfAtlas* atlas) {
    if (atlas == nullptr) {
        return;
    }
    free(atlas->pixels);
    free(atlas->glyphs);
    memset(atlas, 0, sizeof(*atlas));
}

#endif /* SUMMA_TTF_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TTF_IMPLEMENTATION */
