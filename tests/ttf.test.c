#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_TTF_IMPLEMENTATION
#include <summa/ttf/ttf.h>
#include <summa/ttf/ttf.h> /* verify include guard */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t*        TtfBytes;
typedef SummaTtfVertex* TtfVerts;

static void free_ttf_atlas(SummaTtfAtlas a) {
    summa_ttf_atlas_free(&a);
}

#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(TtfBytes, var, init, free)
#define SCOPED_VERTS(var, init) SUMMA_TEST_SCOPED_VALUE(TtfVerts, var, init, free)
#define SCOPED_ATLAS(var, init) SUMMA_TEST_SCOPED_VALUE(SummaTtfAtlas, var, init, free_ttf_atlas)

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} TtfBuf;

static void buf_ensure(TtfBuf* b, size_t extra) {
    if (b->len + extra <= b->cap) {
        return;
    }
    size_t next = (b->cap == 0u) ? 256u : b->cap * 2u;
    while (next < b->len + extra) {
        next *= 2u;
    }
    uint8_t* p = (uint8_t*)realloc(b->data, next);
    SUMMA_TEST_ASSERT_NOT_NULL(p);
    b->data = p;
    b->cap  = next;
}

static void buf_u8(TtfBuf* b, uint8_t v) {
    buf_ensure(b, 1u);
    b->data[b->len++] = v;
}

static void buf_u16(TtfBuf* b, uint16_t v) {
    buf_u8(b, (uint8_t)(v >> 8u));
    buf_u8(b, (uint8_t)v);
}

static void buf_i16(TtfBuf* b, int16_t v) {
    buf_u16(b, (uint16_t)v);
}

static void buf_u32(TtfBuf* b, uint32_t v) {
    buf_u16(b, (uint16_t)(v >> 16u));
    buf_u16(b, (uint16_t)v);
}

static void buf_zeros(TtfBuf* b, size_t n) {
    buf_ensure(b, n);
    memset(b->data + b->len, 0, n);
    b->len += n;
}

static void buf_pad4(TtfBuf* b) {
    while ((b->len & 3u) != 0u) {
        buf_u8(b, 0u);
    }
}

typedef struct {
    uint32_t tag;
    TtfBuf   bytes;
} SynthTable;

static void emit_simple_points(TtfBuf*         g,
                               const int16_t*  xs,
                               const int16_t*  ys,
                               const uint8_t*  on,
                               uint16_t        npts,
                               const uint16_t* ends,
                               int16_t         ncontours,
                               int16_t         x0,
                               int16_t         y0,
                               int16_t         x1,
                               int16_t         y1) {
    buf_i16(g, ncontours);
    buf_i16(g, x0);
    buf_i16(g, y0);
    buf_i16(g, x1);
    buf_i16(g, y1);
    for (int16_t c = 0; c < ncontours; c++) {
        buf_u16(g, ends[c]);
    }
    buf_u16(g, 0u); /* instructionLength */
    for (uint16_t i = 0u; i < npts; i++) {
        buf_u8(g, on[i] ? 0x01u : 0x00u);
    }
    int16_t px = 0;
    for (uint16_t i = 0u; i < npts; i++) {
        buf_i16(g, (int16_t)(xs[i] - px));
        px = xs[i];
    }
    int16_t py = 0;
    for (uint16_t i = 0u; i < npts; i++) {
        buf_i16(g, (int16_t)(ys[i] - py));
        py = ys[i];
    }
    if ((g->len & 1u) != 0u) {
        buf_u8(g, 0u);
    }
}

static uint8_t* assemble_sfnt(SynthTable* tables, size_t ntables, uint32_t font_offset_bias, size_t* out_len) {
    TtfBuf sfnt = {0};
    buf_u32(&sfnt, 0x00010000u);
    buf_u16(&sfnt, (uint16_t)ntables);
    buf_u16(&sfnt, 16u);
    buf_u16(&sfnt, 0u);
    buf_u16(&sfnt, 0u);
    size_t dir_off = sfnt.len;
    buf_zeros(&sfnt, ntables * 16u);

    for (size_t i = 0u; i < ntables; i++) {
        buf_pad4(&sfnt);
        uint32_t off = (uint32_t)(font_offset_bias + sfnt.len);
        uint32_t len = (uint32_t)tables[i].bytes.len;
        buf_ensure(&sfnt, len);
        memcpy(sfnt.data + sfnt.len, tables[i].bytes.data, len);
        sfnt.len += len;

        size_t   rec         = dir_off + i * 16u;
        uint32_t tag         = tables[i].tag;
        sfnt.data[rec + 0u]  = (uint8_t)(tag >> 24u);
        sfnt.data[rec + 1u]  = (uint8_t)(tag >> 16u);
        sfnt.data[rec + 2u]  = (uint8_t)(tag >> 8u);
        sfnt.data[rec + 3u]  = (uint8_t)tag;
        sfnt.data[rec + 8u]  = (uint8_t)(off >> 24u);
        sfnt.data[rec + 9u]  = (uint8_t)(off >> 16u);
        sfnt.data[rec + 10u] = (uint8_t)(off >> 8u);
        sfnt.data[rec + 11u] = (uint8_t)off;
        sfnt.data[rec + 12u] = (uint8_t)(len >> 24u);
        sfnt.data[rec + 13u] = (uint8_t)(len >> 16u);
        sfnt.data[rec + 14u] = (uint8_t)(len >> 8u);
        sfnt.data[rec + 15u] = (uint8_t)len;
    }
    buf_pad4(&sfnt);
    *out_len = sfnt.len;
    return sfnt.data;
}

static uint32_t tag4(char a, char b, char c, char d) {
    return ((uint32_t)(uint8_t)a << 24u) | ((uint32_t)(uint8_t)b << 16u) | ((uint32_t)(uint8_t)c << 8u) |
           (uint32_t)(uint8_t)d;
}

static uint8_t* build_synth_ttf(int16_t loca_fmt, uint16_t upem, int16_t ascent, bool drop_glyf, size_t* out_len) {
    /*
     * GID 0: empty .notdef
     * GID 1 ('A' 0x41): 0..1000 CW square
     * GID 2 ('O' 0x4F): outer 0..1000 CW square + inner 250..750 CCW hole
     * GID 3 ('C' 0x43): diamond made of 4 off-curve quadratic points
     * GID 4 ('B' 0x42): compound glyph (two scaled 0.5x copies of GID 1)
     * GID 5 (' ' 0x20): space (empty outline, advance 500)
     */
    TtfBuf   glyf     = {0};
    uint32_t g_off[7] = {0};

    /* GID 0 empty */
    g_off[0] = (uint32_t)glyf.len;

    /* GID 1 square */
    g_off[1] = (uint32_t)glyf.len;
    {
        const int16_t  xs[4]   = {0, 0, 1000, 1000};
        const int16_t  ys[4]   = {0, 1000, 1000, 0};
        const uint8_t  on[4]   = {1, 1, 1, 1};
        const uint16_t ends[1] = {3};
        emit_simple_points(&glyf, xs, ys, on, 4u, ends, 1, 0, 0, 1000, 1000);
    }

    /* GID 2 hollow square with opposite winding hole */
    g_off[2] = (uint32_t)glyf.len;
    {
        const int16_t  xs[8]   = {0, 0, 1000, 1000, 250, 750, 750, 250};
        const int16_t  ys[8]   = {0, 1000, 1000, 0, 250, 250, 750, 750};
        const uint8_t  on[8]   = {1, 1, 1, 1, 1, 1, 1, 1};
        const uint16_t ends[2] = {3, 7};
        emit_simple_points(&glyf, xs, ys, on, 8u, ends, 2, 0, 0, 1000, 1000);
    }

    /* GID 3 quadratic circle-like loop using 4 off-curve control points */
    g_off[3] = (uint32_t)glyf.len;
    {
        const int16_t  xs[4]   = {0, 0, 1000, 1000};
        const int16_t  ys[4]   = {0, 1000, 1000, 0};
        const uint8_t  on[4]   = {0, 0, 0, 0};
        const uint16_t ends[1] = {3};
        emit_simple_points(&glyf, xs, ys, on, 4u, ends, 1, 0, 0, 1000, 1000);
    }

    /* GID 4 compound: 2 copies of GID 1 at scale 0.5 -> [0..500]x[0..500] + [500..1000]x[500..1000] */
    g_off[4] = (uint32_t)glyf.len;
    {
        buf_i16(&glyf, -1);
        buf_i16(&glyf, 0);
        buf_i16(&glyf, 0);
        buf_i16(&glyf, 1000);
        buf_i16(&glyf, 1000);
        /* Component 0: flags = ARGS_ARE_XY_VALUES | WE_HAVE_A_SCALE | MORE_COMPONENTS = 0x002A */
        buf_u16(&glyf, 0x002Au);
        buf_u16(&glyf, 1u);
        buf_u8(&glyf, 0u);
        buf_u8(&glyf, 0u);
        buf_i16(&glyf, 8192); /* 0.5 in F2Dot14 */
        /* Component 1: flags = ARG_1_AND_2_ARE_WORDS | ARGS_ARE_XY_VALUES | WE_HAVE_A_SCALE = 0x000B */
        buf_u16(&glyf, 0x000Bu);
        buf_u16(&glyf, 1u);
        buf_i16(&glyf, 500);
        buf_i16(&glyf, 500);
        buf_i16(&glyf, 8192);
    }

    /* GID 5 space (empty) */
    g_off[5] = (uint32_t)glyf.len;
    g_off[6] = (uint32_t)glyf.len;

    TtfBuf head = {0};
    buf_u32(&head, 0x00010000u);
    buf_u32(&head, 0x00010000u);
    buf_u32(&head, 0u);          /* checkSumAdjustment */
    buf_u32(&head, 0x5F0F3CF5u); /* magic */
    buf_u16(&head, 0u);
    buf_u16(&head, upem);
    buf_zeros(&head, 16u);
    buf_i16(&head, 0);
    buf_i16(&head, 0);
    buf_i16(&head, 1000);
    buf_i16(&head, 1000);
    buf_u16(&head, 0u);
    buf_u16(&head, 8u);
    buf_i16(&head, 2);
    buf_i16(&head, loca_fmt);
    buf_i16(&head, 0);

    TtfBuf hhea = {0};
    buf_u32(&hhea, 0x00010000u);
    buf_i16(&hhea, ascent);
    buf_i16(&hhea, -200);
    buf_i16(&hhea, 100);
    buf_u16(&hhea, 1200u);
    buf_zeros(&hhea, 22u);
    buf_u16(&hhea, 4u); /* numOfHMetrics = 4 (tests trailing lsb-only glyphs 4 & 5!) */

    TtfBuf maxp = {0};
    buf_u32(&maxp, 0x00005000u);
    buf_u16(&maxp, 6u);

    TtfBuf hmtx = {0};
    /* GIDs 0..3: (advance, lsb) */
    buf_u16(&hmtx, 600u);
    buf_i16(&hmtx, 0);
    buf_u16(&hmtx, 1100u);
    buf_i16(&hmtx, 0);
    buf_u16(&hmtx, 1150u);
    buf_i16(&hmtx, 10);
    buf_u16(&hmtx, 1100u);
    buf_i16(&hmtx, 0);
    /* GIDs 4..5: trailing lsb-only entries sharing advance 1100 */
    buf_i16(&hmtx, 0);
    buf_i16(&hmtx, 25);

    TtfBuf loca = {0};
    for (int i = 0; i < 7; i++) {
        if (loca_fmt == 0) {
            buf_u16(&loca, (uint16_t)(g_off[i] / 2u));
        } else {
            buf_u32(&loca, g_off[i]);
        }
    }

    /* cmap format 4 mapping ' ', 'A', 'B', 'C', 'O' */
    TtfBuf cmap = {0};
    buf_u16(&cmap, 0u);
    buf_u16(&cmap, 1u);
    buf_u16(&cmap, 3u);
    buf_u16(&cmap, 1u);
    buf_u32(&cmap, 12u);
    /* format 4 with 5 segments: [' '], ['A'..'C' via glyphIdArray], ['O'], [0xFFFF] -> segCount = 4 */
    uint16_t segs = 4u;
    buf_u16(&cmap, 4u);
    buf_u16(&cmap, (uint16_t)(16u + (size_t)segs * 8u + 6u));
    buf_u16(&cmap, 0u);
    buf_u16(&cmap, (uint16_t)(segs * 2u));
    buf_u16(&cmap, 8u);
    buf_u16(&cmap, 2u);
    buf_u16(&cmap, 0u);
    /* endCode */
    buf_u16(&cmap, ' ');
    buf_u16(&cmap, 'C');
    buf_u16(&cmap, 'O');
    buf_u16(&cmap, 0xFFFFu);
    buf_u16(&cmap, 0u); /* reservedPad */
    /* startCode */
    buf_u16(&cmap, ' ');
    buf_u16(&cmap, 'A');
    buf_u16(&cmap, 'O');
    buf_u16(&cmap, 0xFFFFu);
    /* idDelta */
    buf_i16(&cmap, (int16_t)(5 - ' ')); /* ' ' -> 5 */
    buf_i16(&cmap, 0);                  /* 'A'..'C' via glyphIdArray */
    buf_i16(&cmap, (int16_t)(2 - 'O')); /* 'O' -> 2 */
    buf_i16(&cmap, 1);                  /* 0xFFFF -> 0 */
    /* idRangeOffset */
    buf_u16(&cmap, 0u);
    buf_u16(&cmap, 6u); /* skips entries [2],[3] + self = 6 bytes -> glyphIdArray */
    buf_u16(&cmap, 0u);
    buf_u16(&cmap, 0u);
    /* glyphIdArray for 'A'(1), 'B'(4), 'C'(3) */
    buf_u16(&cmap, 1u);
    buf_u16(&cmap, 4u);
    buf_u16(&cmap, 3u);

    /* kern format 0: pair (1='A', 2='O') -> -120 */
    TtfBuf kern = {0};
    buf_u16(&kern, 0u);
    buf_u16(&kern, 1u);
    buf_u16(&kern, 0u);
    buf_u16(&kern, 20u);
    buf_u16(&kern, 0x0001u);
    buf_u16(&kern, 1u);
    buf_u16(&kern, 6u);
    buf_u16(&kern, 0u);
    buf_u16(&kern, 0u);
    buf_u16(&kern, 1u);
    buf_u16(&kern, 2u);
    buf_i16(&kern, -120);

    SynthTable tabs[8] = {
        {tag4('c', 'm', 'a', 'p'), cmap},
        {tag4('g', 'l', 'y', 'f'), glyf},
        {tag4('h', 'e', 'a', 'd'), head},
        {tag4('h', 'h', 'e', 'a'), hhea},
        {tag4('h', 'm', 't', 'x'), hmtx},
        {tag4('k', 'e', 'r', 'n'), kern},
        {tag4('l', 'o', 'c', 'a'), loca},
        {tag4('m', 'a', 'x', 'p'), maxp},
    };
    size_t nt = 8u;
    if (drop_glyf) {
        free(tabs[1].bytes.data);
        tabs[1] = tabs[--nt];
    }

    uint8_t* raw = assemble_sfnt(tabs, nt, 0u, out_len);
    for (size_t i = 0u; i < nt; i++) {
        free(tabs[i].bytes.data);
    }
    return raw;
}

void test_ttf_synthetic_simple_hole_curve_compound_kern(void) {
    for (int fmt_idx = 0; fmt_idx < 2; fmt_idx++) {
        size_t sz = 0u;
        SCOPED_BYTES(ttf, build_synth_ttf((int16_t)fmt_idx, 1000u, 800, false, &sz)) {
            SUMMA_TEST_ASSERT_NOT_NULL(ttf);
            SUMMA_TEST_ASSERT_EQ(1u, summa_ttf_font_count(ttf, sz));

            SummaTtfFont font = {0};
            SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&font, ttf, sz, 0u));

            SummaTtfVMetrics vm = summa_ttf_vmetrics(&font);
            SUMMA_TEST_ASSERT_EQ(800, vm.ascent);
            SUMMA_TEST_ASSERT_EQ(-200, vm.descent);
            SUMMA_TEST_ASSERT_EQ(100, vm.line_gap);

            float s_ph = summa_ttf_scale_for_pixel_height(&font, 20.0f);
            float s_em = summa_ttf_scale_for_em(&font, 20.0f);
            SUMMA_TEST_ASSERT(s_ph > 0.019f && s_ph < 0.021f);
            SUMMA_TEST_ASSERT(s_em > 0.019f && s_em < 0.021f);

            uint32_t g_a  = summa_ttf_find_glyph(&font, 'A');
            uint32_t g_b  = summa_ttf_find_glyph(&font, 'B');
            uint32_t g_c  = summa_ttf_find_glyph(&font, 'C');
            uint32_t g_o  = summa_ttf_find_glyph(&font, 'O');
            uint32_t g_sp = summa_ttf_find_glyph(&font, ' ');
            SUMMA_TEST_ASSERT_EQ(1u, g_a);
            SUMMA_TEST_ASSERT_EQ(4u, g_b);
            SUMMA_TEST_ASSERT_EQ(3u, g_c);
            SUMMA_TEST_ASSERT_EQ(2u, g_o);
            SUMMA_TEST_ASSERT_EQ(5u, g_sp);
            SUMMA_TEST_ASSERT_EQ(0u, summa_ttf_find_glyph(&font, 'Z'));

            SummaTtfHMetrics hm_a = summa_ttf_glyph_hmetrics(&font, g_a);
            SUMMA_TEST_ASSERT_EQ(1100, hm_a.advance_width);
            SummaTtfHMetrics hm_sp = summa_ttf_glyph_hmetrics(&font, g_sp);
            SUMMA_TEST_ASSERT_EQ(1100, hm_sp.advance_width);
            SUMMA_TEST_ASSERT_EQ(25, hm_sp.left_side_bearing);

            SUMMA_TEST_ASSERT_EQ(-120, summa_ttf_kern_advance(&font, g_a, g_o));
            SUMMA_TEST_ASSERT_EQ(0, summa_ttf_kern_advance(&font, g_o, g_a));

            /* Simple solid square 'A' at 20x20 */
            SummaTtfBox b = {0};
            SUMMA_TEST_ASSERT(summa_ttf_glyph_bitmap_box(&font, g_a, s_em, s_em, &b));
            SUMMA_TEST_ASSERT_EQ(20, b.x1 - b.x0);
            SUMMA_TEST_ASSERT_EQ(20, b.y1 - b.y0);
            uint8_t img_a[20 * 20];
            SUMMA_TEST_ASSERT(summa_ttf_rasterize_glyph(&font, g_a, s_em, s_em, img_a, 20, 20, 20));
            SUMMA_TEST_ASSERT_EQ(255u, img_a[10 * 20 + 10]);
            SUMMA_TEST_ASSERT_EQ(255u, img_a[2 * 20 + 2]);

            /* Empty space glyph */
            SUMMA_TEST_ASSERT(!summa_ttf_glyph_box(&font, g_sp, &b));

            /* Hollow 'O': wall is 255, interior hole center (10,10) is 0 */
            uint8_t img_o[20 * 20];
            SUMMA_TEST_ASSERT(summa_ttf_rasterize_glyph(&font, g_o, s_em, s_em, img_o, 20, 20, 20));
            SUMMA_TEST_ASSERT_EQ(255u, img_o[2 * 20 + 10]);
            SUMMA_TEST_ASSERT_EQ(0u, img_o[10 * 20 + 10]);

            /* Curved 'C' (all off-curve): emits SUMMA_TTF_VCURVE + anti-aliased edge + solid center */
            SummaTtfVertex* cv     = nullptr;
            size_t          cv_cnt = 0u;
            SUMMA_TEST_ASSERT(summa_ttf_glyph_shape(&font, g_c, &cv, &cv_cnt));
            SCOPED_VERTS(scoped_cv, cv) {
                bool saw_curve = false;
                for (size_t i = 0u; i < cv_cnt; i++) {
                    if (scoped_cv[i].type == SUMMA_TTF_VCURVE) {
                        saw_curve = true;
                    }
                }
                SUMMA_TEST_ASSERT(saw_curve);
            }
            uint8_t img_c[20 * 20];
            SUMMA_TEST_ASSERT(summa_ttf_rasterize_glyph(&font, g_c, s_em, s_em, img_c, 20, 20, 20));
            SUMMA_TEST_ASSERT_EQ(255u, img_c[10 * 20 + 10]);
            SUMMA_TEST_ASSERT_EQ(0u, img_c[0]);
            bool saw_aa = false;
            for (size_t i = 0u; i < sizeof(img_c); i++) {
                if (img_c[i] > 10u && img_c[i] < 245u) {
                    saw_aa = true;
                }
            }
            SUMMA_TEST_ASSERT(saw_aa);

            /* Compound 'B': two 0.5x squares at bottom-left and top-right in font coords */
            uint8_t img_b[20 * 20];
            SUMMA_TEST_ASSERT(summa_ttf_rasterize_glyph(&font, g_b, s_em, s_em, img_b, 20, 20, 20));
            SUMMA_TEST_ASSERT_EQ(255u, img_b[15 * 20 + 4]); /* bottom-left quadrant */
            SUMMA_TEST_ASSERT_EQ(255u, img_b[4 * 20 + 15]); /* top-right quadrant */
            SUMMA_TEST_ASSERT_EQ(0u, img_b[4 * 20 + 4]);    /* top-left empty */
            SUMMA_TEST_ASSERT_EQ(0u, img_b[15 * 20 + 15]);  /* bottom-right empty */
        }
    }
}

void test_ttf_cmap_formats_and_ttc(void) {
    size_t sz0 = 0u;
    SCOPED_BYTES(base_ttf, build_synth_ttf(0, 1000u, 800, false, &sz0)) {
        /* Build a custom cmap subtable SFNT helper for format 0, 6, and 12 */
        const uint16_t cmap_fmts[3] = {0u, 6u, 12u};
        for (size_t k = 0u; k < 3u; k++) {
            /* Rebuild small minimal SFNT reusing tables from base_ttf structure */
            TtfBuf head = {0}, hhea = {0}, maxp = {0}, hmtx = {0}, loca = {0}, glyf = {0}, cmap = {0};
            buf_u32(&head, 0x00010000u);
            buf_u32(&head, 0x00010000u);
            buf_zeros(&head, 4u);
            buf_u32(&head, 0x5F0F3CF5u);
            buf_u16(&head, 0u);
            buf_u16(&head, 1000u);
            buf_zeros(&head, 30u);
            buf_i16(&head, 0);
            buf_i16(&head, 0);

            buf_u32(&hhea, 0x00010000u);
            buf_i16(&hhea, 800);
            buf_i16(&hhea, -200);
            buf_zeros(&hhea, 26u);
            buf_u16(&hhea, 2u);

            buf_u32(&maxp, 0x00005000u);
            buf_u16(&maxp, 2u);

            buf_u16(&hmtx, 500u);
            buf_i16(&hmtx, 0);
            buf_u16(&hmtx, 600u);
            buf_i16(&hmtx, 0);

            const int16_t  xs[4]   = {0, 0, 500, 500};
            const int16_t  ys[4]   = {0, 500, 500, 0};
            const uint8_t  on[4]   = {1, 1, 1, 1};
            const uint16_t ends[1] = {3};
            emit_simple_points(&glyf, xs, ys, on, 4u, ends, 1, 0, 0, 500, 500);
            buf_u16(&loca, 0u);
            buf_u16(&loca, 0u);
            buf_u16(&loca, (uint16_t)(glyf.len / 2u));

            buf_u16(&cmap, 0u);
            buf_u16(&cmap, 1u);
            if (cmap_fmts[k] == 0u) {
                buf_u16(&cmap, 1u);
                buf_u16(&cmap, 0u);
                buf_u32(&cmap, 12u);
                buf_u16(&cmap, 0u);
                buf_u16(&cmap, 262u);
                buf_u16(&cmap, 0u);
                buf_zeros(&cmap, 256u);
                cmap.data[12u + 6u + 'Z'] = 1u;
            } else if (cmap_fmts[k] == 6u) {
                buf_u16(&cmap, 3u);
                buf_u16(&cmap, 1u);
                buf_u32(&cmap, 12u);
                buf_u16(&cmap, 6u);
                buf_u16(&cmap, 14u);
                buf_u16(&cmap, 0u);
                buf_u16(&cmap, 'A');
                buf_u16(&cmap, 2u);
                buf_u16(&cmap, 0u);
                buf_u16(&cmap, 1u);
            } else {
                buf_u16(&cmap, 3u);
                buf_u16(&cmap, 10u);
                buf_u32(&cmap, 12u);
                buf_u16(&cmap, 12u);
                buf_u16(&cmap, 0u);
                buf_u32(&cmap, 28u);
                buf_u32(&cmap, 0u);
                buf_u32(&cmap, 1u);
                buf_u32(&cmap, 0x1F600u);
                buf_u32(&cmap, 0x1F601u);
                buf_u32(&cmap, 1u);
            }

            SynthTable tabs[7] = {
                {tag4('c', 'm', 'a', 'p'), cmap},
                {tag4('g', 'l', 'y', 'f'), glyf},
                {tag4('h', 'e', 'a', 'd'), head},
                {tag4('h', 'h', 'e', 'a'), hhea},
                {tag4('h', 'm', 't', 'x'), hmtx},
                {tag4('l', 'o', 'c', 'a'), loca},
                {tag4('m', 'a', 'x', 'p'), maxp},
            };
            size_t len = 0u;
            SCOPED_BYTES(sf, assemble_sfnt(tabs, 7u, 0u, &len)) {
                SummaTtfFont f = {0};
                SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&f, sf, len, 0u));
                SUMMA_TEST_ASSERT_EQ(cmap_fmts[k], f.cmap_format);
                if (cmap_fmts[k] == 0u) {
                    SUMMA_TEST_ASSERT_EQ(1u, summa_ttf_find_glyph(&f, 'Z'));
                    SUMMA_TEST_ASSERT_EQ(0u, summa_ttf_find_glyph(&f, 0x20ACu));
                } else if (cmap_fmts[k] == 6u) {
                    SUMMA_TEST_ASSERT_EQ(1u, summa_ttf_find_glyph(&f, 'B'));
                    SUMMA_TEST_ASSERT_EQ(0u, summa_ttf_find_glyph(&f, 'C'));
                } else {
                    SUMMA_TEST_ASSERT_EQ(1u, summa_ttf_find_glyph(&f, 0x1F600u));
                    SUMMA_TEST_ASSERT_EQ(0u, summa_ttf_find_glyph(&f, 0x1F601u)); /* out of num_glyphs=2 clamps to 0 */
                }
            }
            for (size_t i = 0u; i < 7u; i++) {
                free(tabs[i].bytes.data);
            }
        }

        /* TTC collection with 2 distinct SFNTs */
        size_t sz_f0 = 0u, sz_f1 = 0u;
        size_t hdr_sz = 20u; /* ttcf(4) + ver(4) + n(4) + 2*off(8) */
        SCOPED_BYTES(f0, build_synth_ttf(0, 1000u, 800, false, &sz_f0))
        SCOPED_BYTES(f1, build_synth_ttf(1, 2048u, 1600, false, &sz_f1)) {
            TtfBuf ttc = {0};
            buf_u32(&ttc, tag4('t', 't', 'c', 'f'));
            buf_u32(&ttc, 0x00010000u);
            buf_u32(&ttc, 2u);
            uint32_t off0 = (uint32_t)hdr_sz;
            uint32_t off1 = (uint32_t)(hdr_sz + sz_f0);
            buf_u32(&ttc, off0);
            buf_u32(&ttc, off1);

            /* Rewrite table offsets inside f0 and f1 by off0 / off1 */
            buf_ensure(&ttc, sz_f0 + sz_f1);
            memcpy(ttc.data + off0, f0, sz_f0);
            uint16_t nt0 = (uint16_t)(((uint16_t)ttc.data[off0 + 4u] << 8u) | ttc.data[off0 + 5u]);
            for (uint16_t i = 0u; i < nt0; i++) {
                size_t   rec = off0 + 12u + (size_t)i * 16u + 8u;
                uint32_t o   = ((uint32_t)ttc.data[rec] << 24u) | ((uint32_t)ttc.data[rec + 1u] << 16u) |
                               ((uint32_t)ttc.data[rec + 2u] << 8u) | ttc.data[rec + 3u];
                o += off0;
                ttc.data[rec]      = (uint8_t)(o >> 24u);
                ttc.data[rec + 1u] = (uint8_t)(o >> 16u);
                ttc.data[rec + 2u] = (uint8_t)(o >> 8u);
                ttc.data[rec + 3u] = (uint8_t)o;
            }
            memcpy(ttc.data + off1, f1, sz_f1);
            uint16_t nt1 = (uint16_t)(((uint16_t)ttc.data[off1 + 4u] << 8u) | ttc.data[off1 + 5u]);
            for (uint16_t i = 0u; i < nt1; i++) {
                size_t   rec = off1 + 12u + (size_t)i * 16u + 8u;
                uint32_t o   = ((uint32_t)ttc.data[rec] << 24u) | ((uint32_t)ttc.data[rec + 1u] << 16u) |
                               ((uint32_t)ttc.data[rec + 2u] << 8u) | ttc.data[rec + 3u];
                o += off1;
                ttc.data[rec]      = (uint8_t)(o >> 24u);
                ttc.data[rec + 1u] = (uint8_t)(o >> 16u);
                ttc.data[rec + 2u] = (uint8_t)(o >> 8u);
                ttc.data[rec + 3u] = (uint8_t)o;
            }
            ttc.len = off1 + sz_f1;

            SUMMA_TEST_ASSERT_EQ(2u, summa_ttf_font_count(ttc.data, ttc.len));
            SummaTtfFont sf0 = {0}, sf1 = {0}, sf2 = {0};
            SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&sf0, ttc.data, ttc.len, 0u));
            SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&sf1, ttc.data, ttc.len, 1u));
            SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_INVALID_ARG, summa_ttf_init(&sf2, ttc.data, ttc.len, 2u));
            SUMMA_TEST_ASSERT_EQ(1000u, sf0.units_per_em);
            SUMMA_TEST_ASSERT_EQ(2048u, sf1.units_per_em);
            SUMMA_TEST_ASSERT_EQ(1600, summa_ttf_vmetrics(&sf1).ascent);
            free(ttc.data);
        }
    }
}

void test_ttf_bake_atlas_1ch_and_4ch(void) {
    size_t sz = 0u;
    SCOPED_BYTES(ttf, build_synth_ttf(0, 1000u, 800, false, &sz)) {
        SummaTtfFont font = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&font, ttf, sz, 0u));

        const uint32_t chs[2] = {1u, 4u};
        for (size_t c = 0u; c < 2u; c++) {
            SCOPED_ATLAS(atlas, summa_ttf_bake_range(&font, 24.0f, 32u, 48u, chs[c])) {
                SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, atlas.error);
                SUMMA_TEST_ASSERT_NOT_NULL(atlas.pixels);
                SUMMA_TEST_ASSERT_NOT_NULL(atlas.glyphs);
                SUMMA_TEST_ASSERT_EQ(512u, atlas.width);
                SUMMA_TEST_ASSERT_EQ(512u, atlas.height);
                SUMMA_TEST_ASSERT_EQ(chs[c], atlas.channels);

                /* ' ' (index 0) empty box */
                SUMMA_TEST_ASSERT_EQ(0.0f, atlas.glyphs[0].x1 - atlas.glyphs[0].x0);
                SUMMA_TEST_ASSERT(atlas.glyphs[0].xadvance > 0.0f);

                /* 'A' (65 - 32 = 33) packed with solid lit pixels */
                SummaTtfBakedGlyph ga = atlas.glyphs['A' - 32];
                SUMMA_TEST_ASSERT(ga.x1 > ga.x0 && ga.y1 > ga.y0);
                SUMMA_TEST_ASSERT(ga.x0 >= 1.0f && ga.x1 < (float)atlas.width);
                uint32_t mx = (uint32_t)(0.5f * (ga.x0 + ga.x1));
                uint32_t my = (uint32_t)(0.5f * (ga.y0 + ga.y1));
                if (chs[c] == 1u) {
                    SUMMA_TEST_ASSERT_EQ(255u, atlas.pixels[my * atlas.width + mx]);
                } else {
                    size_t idx = ((size_t)my * atlas.width + mx) * 4u;
                    SUMMA_TEST_ASSERT_EQ(255u, atlas.pixels[idx + 0u]);
                    SUMMA_TEST_ASSERT_EQ(255u, atlas.pixels[idx + 1u]);
                    SUMMA_TEST_ASSERT_EQ(255u, atlas.pixels[idx + 2u]);
                    SUMMA_TEST_ASSERT_EQ(255u, atlas.pixels[idx + 3u]);
                }

                /* 'O' (79 - 32 = 47) center hole should remain alpha=0 */
                SummaTtfBakedGlyph go = atlas.glyphs['O' - 32];
                uint32_t           ox = (uint32_t)(0.5f * (go.x0 + go.x1));
                uint32_t           oy = (uint32_t)(0.5f * (go.y0 + go.y1));
                if (chs[c] == 1u) {
                    SUMMA_TEST_ASSERT_EQ(0u, atlas.pixels[oy * atlas.width + ox]);
                } else {
                    SUMMA_TEST_ASSERT_EQ(0u, atlas.pixels[((size_t)oy * atlas.width + ox) * 4u + 3u]);
                }
            }
        }
    }
}

void test_ttf_error_and_adversarial(void) {
    SummaTtfFont font = {0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_INVALID_ARG, summa_ttf_init(&font, nullptr, 16u, 0u));
    const uint8_t tiny[4] = {0, 1, 0, 0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_TRUNCATED, summa_ttf_init(&font, tiny, sizeof(tiny), 0u));
    SUMMA_TEST_ASSERT_EQ(0u, summa_ttf_font_count(tiny, sizeof(tiny)));

    const uint8_t bad_magic[12] = {'N', 'O', 'P', 'E', 0, 0, 0, 0, 0, 0, 0, 0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_BAD_MAGIC, summa_ttf_init(&font, bad_magic, sizeof(bad_magic), 0u));
    const uint8_t otto[12] = {'O', 'T', 'T', 'O', 0, 0, 0, 0, 0, 0, 0, 0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_MISSING_TABLE, summa_ttf_init(&font, otto, sizeof(otto), 0u));
    SUMMA_TEST_ASSERT_NOT_NULL(summa_ttf_error_string(SUMMA_TTF_ERR_BAD_MAGIC));

    /* Missing required 'glyf' table */
    size_t missing_len = 0u;
    SCOPED_BYTES(no_glyf, build_synth_ttf(0, 1000u, 800, true, &missing_len)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_MISSING_TABLE, summa_ttf_init(&font, no_glyf, missing_len, 0u));
    }

    /* Truncated mid-table */
    size_t good_len = 0u;
    SCOPED_BYTES(good, build_synth_ttf(0, 1000u, 800, false, &good_len)) {
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_TRUNCATED, summa_ttf_init(&font, good, good_len - 8u, 0u));
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&font, good, good_len, 0u));

        /* Invalid atlas channel argument */
        SCOPED_ATLAS(bad_atlas, summa_ttf_bake_range(&font, 20.0f, 32u, 48u, 3u)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_INVALID_ARG, bad_atlas.error);
            SUMMA_TEST_ASSERT_NULL(bad_atlas.pixels);
        }
    }

    /* Self-referencing cyclic compound glyph must fail without recursion overflow or leaks */
    TtfBuf head = {0}, hhea = {0}, maxp = {0}, hmtx = {0}, loca = {0}, glyf = {0}, cmap = {0};
    buf_u32(&head, 0x00010000u);
    buf_u32(&head, 0x00010000u);
    buf_zeros(&head, 4u);
    buf_u32(&head, 0x5F0F3CF5u);
    buf_u16(&head, 0u);
    buf_u16(&head, 1000u);
    buf_zeros(&head, 30u);
    buf_i16(&head, 0);
    buf_i16(&head, 0);

    buf_u32(&hhea, 0x00010000u);
    buf_i16(&hhea, 800);
    buf_i16(&hhea, -200);
    buf_zeros(&hhea, 26u);
    buf_u16(&hhea, 2u);

    buf_u32(&maxp, 0x00005000u);
    buf_u16(&maxp, 2u);

    buf_u16(&hmtx, 500u);
    buf_i16(&hmtx, 0);
    buf_u16(&hmtx, 500u);
    buf_i16(&hmtx, 0);

    /* GID 1 is a compound referencing GID 1 forever */
    buf_i16(&glyf, -1);
    buf_i16(&glyf, 0);
    buf_i16(&glyf, 0);
    buf_i16(&glyf, 100);
    buf_i16(&glyf, 100);
    buf_u16(&glyf, 0x0002u);
    buf_u16(&glyf, 1u);
    buf_u8(&glyf, 0u);
    buf_u8(&glyf, 0u);
    buf_u16(&loca, 0u);
    buf_u16(&loca, 0u);
    buf_u16(&loca, (uint16_t)(glyf.len / 2u));

    buf_u16(&cmap, 0u);
    buf_u16(&cmap, 1u);
    buf_u16(&cmap, 3u);
    buf_u16(&cmap, 1u);
    buf_u32(&cmap, 12u);
    buf_u16(&cmap, 6u);
    buf_u16(&cmap, 12u);
    buf_u16(&cmap, 0u);
    buf_u16(&cmap, 'A');
    buf_u16(&cmap, 1u);
    buf_u16(&cmap, 1u);

    SynthTable ctabs[7] = {
        {tag4('c', 'm', 'a', 'p'), cmap},
        {tag4('g', 'l', 'y', 'f'), glyf},
        {tag4('h', 'e', 'a', 'd'), head},
        {tag4('h', 'h', 'e', 'a'), hhea},
        {tag4('h', 'm', 't', 'x'), hmtx},
        {tag4('l', 'o', 'c', 'a'), loca},
        {tag4('m', 'a', 'x', 'p'), maxp},
    };
    size_t cyc_len = 0u;
    SCOPED_BYTES(cyc, assemble_sfnt(ctabs, 7u, 0u, &cyc_len)) {
        SummaTtfFont cf = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&cf, cyc, cyc_len, 0u));
        SummaTtfVertex* v   = nullptr;
        size_t          cnt = 0u;
        SUMMA_TEST_ASSERT(!summa_ttf_glyph_shape(&cf, 1u, &v, &cnt));
        SUMMA_TEST_ASSERT_NULL(v);
        SUMMA_TEST_ASSERT_EQ(0u, cnt);
    }
    for (size_t i = 0u; i < 7u; i++) {
        free(ctabs[i].bytes.data);
    }
}

static void buf_cff_int(TtfBuf* b, int32_t v) {
    if (v >= -107 && v <= 107) {
        buf_u8(b, (uint8_t)(v + 139));
    } else if (v >= -32768 && v <= 32767) {
        buf_u8(b, 28u);
        buf_i16(b, (int16_t)v);
    } else {
        buf_u8(b, 29u);
        buf_u32(b, (uint32_t)v);
    }
}

static void emit_cff_index(TtfBuf* out, const TtfBuf* items, size_t count) {
    buf_u16(out, (uint16_t)count);
    if (count == 0u)
        return;
    buf_u8(out, 4u); /* offSize = 4 */
    uint32_t off = 1u;
    buf_u32(out, off);
    for (size_t i = 0u; i < count; i++) {
        off += (uint32_t)items[i].len;
        buf_u32(out, off);
    }
    for (size_t i = 0u; i < count; i++) {
        if (items[i].len > 0u) {
            buf_ensure(out, items[i].len);
            memcpy(out->data + out->len, items[i].data, items[i].len);
            out->len += items[i].len;
        }
    }
}

static uint8_t* assemble_sfnt_with_magic(uint32_t magic, SynthTable* tables, size_t ntables, size_t* out_len) {
    TtfBuf sfnt = {0};
    buf_u32(&sfnt, magic);
    buf_u16(&sfnt, (uint16_t)ntables);
    buf_u16(&sfnt, 16u);
    buf_u16(&sfnt, 0u);
    buf_u16(&sfnt, 0u);
    size_t dir_off = sfnt.len;
    buf_zeros(&sfnt, ntables * 16u);

    for (size_t i = 0u; i < ntables; i++) {
        buf_pad4(&sfnt);
        uint32_t off = (uint32_t)sfnt.len;
        uint32_t len = (uint32_t)tables[i].bytes.len;
        buf_ensure(&sfnt, len);
        memcpy(sfnt.data + sfnt.len, tables[i].bytes.data, len);
        sfnt.len += len;

        size_t   rec         = dir_off + i * 16u;
        uint32_t tag         = tables[i].tag;
        sfnt.data[rec + 0u]  = (uint8_t)(tag >> 24u);
        sfnt.data[rec + 1u]  = (uint8_t)(tag >> 16u);
        sfnt.data[rec + 2u]  = (uint8_t)(tag >> 8u);
        sfnt.data[rec + 3u]  = (uint8_t)tag;
        sfnt.data[rec + 8u]  = (uint8_t)(off >> 24u);
        sfnt.data[rec + 9u]  = (uint8_t)(off >> 16u);
        sfnt.data[rec + 10u] = (uint8_t)(off >> 8u);
        sfnt.data[rec + 11u] = (uint8_t)off;
        sfnt.data[rec + 12u] = (uint8_t)(len >> 24u);
        sfnt.data[rec + 13u] = (uint8_t)(len >> 16u);
        sfnt.data[rec + 14u] = (uint8_t)(len >> 8u);
        sfnt.data[rec + 15u] = (uint8_t)len;
    }
    buf_pad4(&sfnt);
    *out_len = sfnt.len;
    return sfnt.data;
}

static uint8_t* build_synth_otf(uint8_t cff_major, bool cyclic_subr, size_t* out_len) {
    /*
     * GID 0: empty .notdef
     * GID 1 ('A' U+0041): 0..1000 square via rmoveto/hlineto/vlineto + hstem/hintmask
     * GID 2 (U+E0B0 Powerline triangle): (0,0)->(0,1000)->(600,500)
     * GID 3 (U+F07B Font Awesome folder): hollow square with hole
     * GID 4 (U+F024B Material Design v3 non-BMP): curved diamond via rrcurveto/vhcurveto/hvcurveto + callsubr
     */
    TtfBuf cs[5] = {0};
    /* GID 0 empty */
    buf_u8(&cs[0], 14u);

    /* GID 1: hstem(0, 100), hintmask(0x80), rmoveto(0,0), vlineto(1000), hlineto(1000), vlineto(-1000), endchar */
    buf_cff_int(&cs[1], 0);
    buf_cff_int(&cs[1], 100);
    buf_u8(&cs[1], 1u);
    buf_u8(&cs[1], 19u);
    buf_u8(&cs[1], 0x80u);
    buf_cff_int(&cs[1], 0);
    buf_cff_int(&cs[1], 0);
    buf_u8(&cs[1], 21u);
    buf_cff_int(&cs[1], 1000);
    buf_u8(&cs[1], 7u);
    buf_cff_int(&cs[1], 1000);
    buf_u8(&cs[1], 6u);
    buf_cff_int(&cs[1], -1000);
    buf_u8(&cs[1], 7u);
    buf_u8(&cs[1], 14u);

    /* GID 2: Powerline right-pointing triangle */
    buf_cff_int(&cs[2], 0);
    buf_cff_int(&cs[2], 0);
    buf_u8(&cs[2], 21u);
    buf_cff_int(&cs[2], 0);
    buf_cff_int(&cs[2], 1000);
    buf_cff_int(&cs[2], 600);
    buf_cff_int(&cs[2], -500);
    buf_u8(&cs[2], 5u);
    buf_u8(&cs[2], 14u);

    /* GID 3: hollow square (outer CW 0..1000 ending at (1000,0), inner CCW 250..750) */
    buf_cff_int(&cs[3], 0);
    buf_cff_int(&cs[3], 0);
    buf_u8(&cs[3], 21u);
    buf_cff_int(&cs[3], 1000);
    buf_cff_int(&cs[3], 1000);
    buf_cff_int(&cs[3], -1000);
    buf_u8(&cs[3], 7u);
    buf_cff_int(&cs[3], -750);
    buf_cff_int(&cs[3], 250);
    buf_u8(&cs[3], 21u);
    buf_cff_int(&cs[3], 500);
    buf_cff_int(&cs[3], 500);
    buf_cff_int(&cs[3], -500);
    buf_u8(&cs[3], 6u);
    buf_u8(&cs[3], 14u);

    /* Local subr 0 (bias 107 -> operand -107): curved top-right quarter or cyclic call */
    TtfBuf lsubr = {0};
    if (cyclic_subr) {
        buf_cff_int(&lsubr, -107);
        buf_u8(&lsubr, 10u);
        buf_u8(&lsubr, 11u);
    } else {
        /* hvcurveto: dx1=250, dx2=250, dy2=250, dy3=250 -> from (500,0) to (1000,500) */
        buf_cff_int(&lsubr, 250);
        buf_cff_int(&lsubr, 250);
        buf_cff_int(&lsubr, 250);
        buf_cff_int(&lsubr, 250);
        buf_u8(&lsubr, 31u);
        buf_u8(&lsubr, 11u);
    }

    /* GID 4: rounded shape using callsubr, vhcurveto, and rrcurveto */
    buf_cff_int(&cs[4], 500);
    buf_cff_int(&cs[4], 0);
    buf_u8(&cs[4], 21u);
    buf_cff_int(&cs[4], -107);
    buf_u8(&cs[4], 10u);
    /* vhcurveto: (1000,500) -> (500,1000) */
    buf_cff_int(&cs[4], 250);
    buf_cff_int(&cs[4], -250);
    buf_cff_int(&cs[4], 250);
    buf_cff_int(&cs[4], -250);
    buf_u8(&cs[4], 30u);
    /* rrcurveto: (500,1000) -> (0,500) */
    buf_cff_int(&cs[4], -250);
    buf_cff_int(&cs[4], 0);
    buf_cff_int(&cs[4], -250);
    buf_cff_int(&cs[4], -250);
    buf_cff_int(&cs[4], 0);
    buf_cff_int(&cs[4], -250);
    buf_u8(&cs[4], 8u);
    /* rrcurveto: (0,500) -> (500,0) */
    buf_cff_int(&cs[4], 0);
    buf_cff_int(&cs[4], -250);
    buf_cff_int(&cs[4], 250);
    buf_cff_int(&cs[4], -250);
    buf_cff_int(&cs[4], 250);
    buf_cff_int(&cs[4], 0);
    buf_u8(&cs[4], 8u);
    buf_u8(&cs[4], 14u);

    TtfBuf cs_idx = {0};
    emit_cff_index(&cs_idx, cs, 5u);
    TtfBuf lsubr_idx = {0};
    emit_cff_index(&lsubr_idx, &lsubr, 1u);

    /* Build CFF with fixed 4-byte offsets inside Top DICT and Private DICT */
    TtfBuf      name_idx  = {0};
    TtfBuf      font_name = {0};
    const char* fn        = "SynthNF";
    buf_ensure(&font_name, strlen(fn));
    memcpy(font_name.data, fn, strlen(fn));
    font_name.len = strlen(fn);
    emit_cff_index(&name_idx, &font_name, 1u);

    TtfBuf str_idx = {0};
    emit_cff_index(&str_idx, nullptr, 0u);
    TtfBuf gsubr_idx = {0};
    emit_cff_index(&gsubr_idx, nullptr, 0u);

    /* Private DICT: op 19 (Subrs) with 4-byte int placeholder (5 bytes + 1 op = 6 bytes) */
    TtfBuf priv = {0};
    buf_u8(&priv, 29u);
    buf_u32(&priv, 6u); /* Subrs immediately follow Private DICT */
    buf_u8(&priv, 19u);

    /* Top DICT size: op 17 (6 bytes) + op 18 (11 bytes) = 17 bytes */
    uint32_t td_len     = 17u;
    uint32_t td_idx_len = 2u + 1u + 2u * 4u + td_len;
    uint32_t cs_off     = 4u + (uint32_t)name_idx.len + td_idx_len + (uint32_t)str_idx.len + (uint32_t)gsubr_idx.len;
    uint32_t priv_off   = cs_off + (uint32_t)cs_idx.len;

    TtfBuf td = {0};
    buf_u8(&td, 29u);
    buf_u32(&td, cs_off);
    buf_u8(&td, 17u);
    buf_u8(&td, 29u);
    buf_u32(&td, (uint32_t)priv.len);
    buf_u8(&td, 29u);
    buf_u32(&td, priv_off);
    buf_u8(&td, 18u);

    TtfBuf td_idx = {0};
    emit_cff_index(&td_idx, &td, 1u);

    TtfBuf cff = {0};
    buf_u8(&cff, cff_major);
    buf_u8(&cff, 0u);
    buf_u8(&cff, 4u);
    buf_u8(&cff, 4u);
    buf_ensure(&cff, name_idx.len + td_idx.len + str_idx.len + gsubr_idx.len + cs_idx.len + priv.len + lsubr_idx.len);
    memcpy(cff.data + cff.len, name_idx.data, name_idx.len);
    cff.len += name_idx.len;
    memcpy(cff.data + cff.len, td_idx.data, td_idx.len);
    cff.len += td_idx.len;
    memcpy(cff.data + cff.len, str_idx.data, str_idx.len);
    cff.len += str_idx.len;
    memcpy(cff.data + cff.len, gsubr_idx.data, gsubr_idx.len);
    cff.len += gsubr_idx.len;
    memcpy(cff.data + cff.len, cs_idx.data, cs_idx.len);
    cff.len += cs_idx.len;
    memcpy(cff.data + cff.len, priv.data, priv.len);
    cff.len += priv.len;
    memcpy(cff.data + cff.len, lsubr_idx.data, lsubr_idx.len);
    cff.len += lsubr_idx.len;

    TtfBuf head = {0}, hhea = {0}, maxp = {0}, hmtx = {0}, cmap = {0};
    buf_u32(&head, 0x00010000u);
    buf_u32(&head, 0x00010000u);
    buf_zeros(&head, 4u);
    buf_u32(&head, 0x5F0F3CF5u);
    buf_u16(&head, 0u);
    buf_u16(&head, 1000u);
    buf_zeros(&head, 30u);
    buf_i16(&head, 0);
    buf_i16(&head, 0);

    buf_u32(&hhea, 0x00010000u);
    buf_i16(&hhea, 800);
    buf_i16(&hhea, -200);
    buf_i16(&hhea, 0);
    buf_zeros(&hhea, 24u);
    buf_u16(&hhea, 5u);

    buf_u32(&maxp, 0x00005000u);
    buf_u16(&maxp, 5u);

    for (int i = 0; i < 5; i++) {
        buf_u16(&hmtx, 600u);
        buf_i16(&hmtx, 0);
    }

    /* cmap format 12: 'A'->1, U+E0B0->2, U+F07B->3, U+F024B->4 */
    buf_u16(&cmap, 0u);
    buf_u16(&cmap, 1u);
    buf_u16(&cmap, 3u);
    buf_u16(&cmap, 10u);
    buf_u32(&cmap, 12u);
    buf_u16(&cmap, 12u);
    buf_u16(&cmap, 0u);
    buf_u32(&cmap, 16u + 4u * 12u);
    buf_u32(&cmap, 0u);
    buf_u32(&cmap, 4u);
    buf_u32(&cmap, 'A');
    buf_u32(&cmap, 'A');
    buf_u32(&cmap, 1u);
    buf_u32(&cmap, 0xE0B0u);
    buf_u32(&cmap, 0xE0B0u);
    buf_u32(&cmap, 2u);
    buf_u32(&cmap, 0xF07Bu);
    buf_u32(&cmap, 0xF07Bu);
    buf_u32(&cmap, 3u);
    buf_u32(&cmap, 0xF024Bu);
    buf_u32(&cmap, 0xF024Bu);
    buf_u32(&cmap, 4u);

    SynthTable tabs[6] = {
        {tag4('C', 'F', 'F', ' '), cff},
        {tag4('c', 'm', 'a', 'p'), cmap},
        {tag4('h', 'e', 'a', 'd'), head},
        {tag4('h', 'h', 'e', 'a'), hhea},
        {tag4('h', 'm', 't', 'x'), hmtx},
        {tag4('m', 'a', 'x', 'p'), maxp},
    };
    uint8_t* raw = assemble_sfnt_with_magic(tag4('O', 'T', 'T', 'O'), tabs, 6u, out_len);
    for (size_t i = 0u; i < 6u; i++)
        free(tabs[i].bytes.data);
    for (size_t i = 0u; i < 5u; i++)
        free(cs[i].data);
    free(lsubr.data);
    free(cs_idx.data);
    free(lsubr_idx.data);
    free(name_idx.data);
    free(font_name.data);
    free(str_idx.data);
    free(gsubr_idx.data);
    free(priv.data);
    free(td.data);
    free(td_idx.data);
    return raw;
}

void test_ttf_cff_otf_outlines_subrs_and_nerd_cmap12(void) {
    /* CFF v2 header must return SUMMA_TTF_ERR_UNSUPPORTED */
    size_t v2_len = 0u;
    SCOPED_BYTES(otf_v2, build_synth_otf(2u, false, &v2_len)) {
        SummaTtfFont f = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_ERR_UNSUPPORTED, summa_ttf_init(&f, otf_v2, v2_len, 0u));
    }

    /* Cyclic local subroutine must fail cleanly without overflow or leaks */
    size_t cyc_len = 0u;
    SCOPED_BYTES(otf_cyc, build_synth_otf(1u, true, &cyc_len)) {
        SummaTtfFont f = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&f, otf_cyc, cyc_len, 0u));
        SummaTtfVertex* v   = nullptr;
        size_t          cnt = 0u;
        SUMMA_TEST_ASSERT(!summa_ttf_glyph_shape(&f, 4u, &v, &cnt));
        SUMMA_TEST_ASSERT_NULL(v);
        SUMMA_TEST_ASSERT_EQ(0u, cnt);
    }

    size_t len = 0u;
    SCOPED_BYTES(otf, build_synth_otf(1u, false, &len)) {
        SummaTtfFont f = {0};
        SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, summa_ttf_init(&f, otf, len, 0u));
        SUMMA_TEST_ASSERT(f.is_cff);
        SUMMA_TEST_ASSERT_EQ(12u, f.cmap_format);
        SUMMA_TEST_ASSERT_EQ(1u, summa_ttf_find_glyph(&f, 'A'));
        SUMMA_TEST_ASSERT_EQ(2u, summa_ttf_find_glyph(&f, 0xE0B0u));
        SUMMA_TEST_ASSERT_EQ(3u, summa_ttf_find_glyph(&f, 0xF07Bu));
        SUMMA_TEST_ASSERT_EQ(4u, summa_ttf_find_glyph(&f, 0xF024Bu));

        float       s   = summa_ttf_scale_for_em(&f, 20.0f);
        SummaTtfBox box = {0};
        SUMMA_TEST_ASSERT(summa_ttf_glyph_bitmap_box(&f, 1u, s, s, &box));
        SUMMA_TEST_ASSERT_EQ(20, box.x1 - box.x0);
        SUMMA_TEST_ASSERT_EQ(20, box.y1 - box.y0);

        /* Hollow icon U+F07B: wall lit, hole center empty */
        uint8_t img_hole[20 * 20];
        SUMMA_TEST_ASSERT(summa_ttf_rasterize_glyph(&f, 3u, s, s, img_hole, 20, 20, 20));
        SUMMA_TEST_ASSERT_EQ(255u, img_hole[2 * 20 + 10]);
        SUMMA_TEST_ASSERT_EQ(0u, img_hole[10 * 20 + 10]);

        /* Non-BMP U+F024B with callsubr + cubic Beziers */
        SummaTtfVertex* verts = nullptr;
        size_t          v_cnt = 0u;
        SUMMA_TEST_ASSERT(summa_ttf_glyph_shape(&f, 4u, &verts, &v_cnt));
        SCOPED_VERTS(sv, verts) {
            bool saw_cubic = false;
            for (size_t i = 0u; i < v_cnt; i++) {
                if (sv[i].type == SUMMA_TTF_VCUBIC)
                    saw_cubic = true;
            }
            SUMMA_TEST_ASSERT(saw_cubic);
        }
        SUMMA_TEST_ASSERT(summa_ttf_glyph_bitmap_box(&f, 4u, s, s, &box));
        int32_t gw = box.x1 - box.x0;
        int32_t gh = box.y1 - box.y0;
        SUMMA_TEST_ASSERT(gw > 0 && gh > 0);
        SCOPED_BYTES(img_c, calloc((size_t)gw * (size_t)gh, 1u)) {
            SUMMA_TEST_ASSERT(summa_ttf_rasterize_glyph(&f, 4u, s, s, img_c, gw, gh, gw));
            SUMMA_TEST_ASSERT_EQ(255u, img_c[(gh / 2) * gw + (gw / 2)]);
            SUMMA_TEST_ASSERT_EQ(0u, img_c[0]);
            bool saw_aa = false;
            for (int32_t i = 0; i < gw * gh; i++) {
                if (img_c[i] > 10u && img_c[i] < 245u)
                    saw_aa = true;
            }
            SUMMA_TEST_ASSERT(saw_aa);
        }

        /* Atlas bake works on CFF/OTF too */
        SCOPED_ATLAS(atlas, summa_ttf_bake_range(&f, 20.0f, 'A', 1u, 4u)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_TTF_OK, atlas.error);
            SUMMA_TEST_ASSERT(atlas.glyphs[0].x1 > atlas.glyphs[0].x0);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("ttf", argc, argv);
    SUMMA_TEST_RUN(test_ttf_synthetic_simple_hole_curve_compound_kern);
    SUMMA_TEST_RUN(test_ttf_cmap_formats_and_ttc);
    SUMMA_TEST_RUN(test_ttf_bake_atlas_1ch_and_4ch);
    SUMMA_TEST_RUN(test_ttf_error_and_adversarial);
    SUMMA_TEST_RUN(test_ttf_cff_otf_outlines_subrs_and_nerd_cmap12);
    return summa_test_end();
}
