#define SUMMA_TTF_IMPLEMENTATION
#include <summa/ttf/ttf.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Minimal 1-glyph ('A') synthetic TrueType SFNT in memory when no file path is passed. */
static const uint8_t DEMO_TTF[] = {
    /* SFNT header (12 bytes): 7 tables */
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x07,
    0x00,
    0x40,
    0x00,
    0x02,
    0x00,
    0x30,
    /* cmap (off 124, len 28) */
    'c',
    'm',
    'a',
    'p',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x7C,
    0x00,
    0x00,
    0x00,
    0x1C,
    /* glyf (off 152, len 48) */
    'g',
    'l',
    'y',
    'f',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x98,
    0x00,
    0x00,
    0x00,
    0x30,
    /* head (off 200, len 54) */
    'h',
    'e',
    'a',
    'd',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0xC8,
    0x00,
    0x00,
    0x00,
    0x36,
    /* hhea (off 256, len 36) */
    'h',
    'h',
    'e',
    'a',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x00,
    0x24,
    /* hmtx (off 292, len 8) */
    'h',
    'm',
    't',
    'x',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x01,
    0x24,
    0x00,
    0x00,
    0x00,
    0x08,
    /* loca (off 300, len 6) */
    'l',
    'o',
    'c',
    'a',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x01,
    0x2C,
    0x00,
    0x00,
    0x00,
    0x06,
    /* maxp (off 308, len 6) */
    'm',
    'a',
    'x',
    'p',
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x01,
    0x34,
    0x00,
    0x00,
    0x00,
    0x06,

    /* 124: cmap format 6 mapping 'A' (0x41) -> GID 1 */
    0x00,
    0x00,
    0x00,
    0x01,
    0x00,
    0x03,
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x0C,
    0x00,
    0x06,
    0x00,
    0x10,
    0x00,
    0x00,
    0x00,
    0x41,
    0x00,
    0x01,
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x00,

    /* 152: glyf (GID 0 empty; GID 1 triangle-with-top 8 points total 48B) */
    /*Wait: diamond/triangle 'A': 5 points CW on-curve: (0,0)->(300,800)->(600,0)->(450,0)->(300,450)->(150,0) = 6
       pts*/
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x00,
    0x02,
    0x58,
    0x03,
    0x20, /* nC=1, 0,0,600,800 */
    0x00,
    0x05,
    0x00,
    0x00, /* endPts={5}, instrLen=0 */
    0x01,
    0x01,
    0x01,
    0x01,
    0x01,
    0x01, /* 6 on-curve flags */
    0x00,
    0x00,
    0x01,
    0x2C,
    0x01,
    0x2C,
    0xFF,
    0x6A,
    0xFF,
    0x6A,
    0xFF,
    0x6A, /* dx: 0, +300, +300, -150, -150, -150 */
    0x00,
    0x00,
    0x03,
    0x20,
    0xFC,
    0xE0,
    0x00,
    0x00,
    0x01,
    0xC2,
    0xFE,
    0x3E, /* dy: 0, +800, -800, 0, +450, -450 */
    0x00,
    0x00, /* pad to 48B (14+6+12+12=44 + 4? Wait: 10+4+6+12+12=44 -> pad 4B to 48!) */
    0x00,
    0x00,

    /* 200: head (54 bytes, pad 2 -> 256) */
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x01,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x5F,
    0x0F,
    0x3C,
    0xF5,
    0x00,
    0x00,
    0x03,
    0xE8, /* upem=1000 */
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0x00,
    0x00,
    0x00,
    0x00,
    0x02,
    0x58,
    0x03,
    0x20,
    0,
    0,
    0,
    0,
    0,
    0,
    0x00,
    0x00,

    /* 256: hhea (36 bytes -> 292) */
    0x00,
    0x01,
    0x00,
    0x00,
    0x03,
    0x20,
    0xFF,
    0x38,
    0x00,
    0x64,
    0x02,
    0xBC, /* asc=800 desc=-200 gap=100 */
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0x00,
    0x02,

    /* 292: hmtx (8 bytes -> 300) */
    0x02,
    0x58,
    0x00,
    0x00,
    0x02,
    0xBC,
    0x00,
    0x00,

    /* 300: loca (6 bytes, pad 2 -> 308): [0, 0, 24 (*2 = 48)] */
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x18,
    0x00,
    0x00,

    /* 308: maxp (6 bytes, pad 2 -> 316): numGlyphs=2 */
    0x00,
    0x00,
    0x50,
    0x00,
    0x00,
    0x02,
    0x00,
    0x00,
};

static uint8_t* read_entire_file(const char* path, size_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        return nullptr;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return nullptr;
    }
    if (fread(buf, 1u, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return nullptr;
    }
    fclose(f);
    *out_size = (size_t)sz;
    return buf;
}

int main(int argc, char** argv) {
    const uint8_t* data     = DEMO_TTF;
    size_t         data_len = sizeof(DEMO_TTF);
    uint8_t*       heap_ttf = nullptr;
    uint32_t       cp       = 'A';

    if (argc > 1) {
        heap_ttf = read_entire_file(argv[1], &data_len);
        if (!heap_ttf) {
            fprintf(stderr, "Failed to open font: %s\n", argv[1]);
            return 1;
        }
        data = heap_ttf;
        if (argc > 2) {
            cp = (uint32_t)(uint8_t)argv[2][0];
        }
    }

    SummaTtfFont  font = {0};
    SummaTtfError err  = summa_ttf_init(&font, data, data_len, 0u);
    if (err != SUMMA_TTF_OK) {
        fprintf(stderr, "summa_ttf_init failed: %s\n", summa_ttf_error_string(err));
        free(heap_ttf);
        return 1;
    }

    SummaTtfVMetrics vm    = summa_ttf_vmetrics(&font);
    float            scale = summa_ttf_scale_for_pixel_height(&font, 20.0f);
    uint32_t         gid   = summa_ttf_find_glyph(&font, cp);
    SummaTtfHMetrics hm    = summa_ttf_glyph_hmetrics(&font, gid);

    printf("upem=%u glyphs=%u vmetrics=(%d, %d, %d) '%c' gid=%u adv=%d\n",
           font.units_per_em,
           font.num_glyphs,
           vm.ascent,
           vm.descent,
           vm.line_gap,
           (char)cp,
           gid,
           hm.advance_width);

    SummaTtfBox box = {0};
    if (summa_ttf_glyph_bitmap_box(&font, gid, scale, scale, &box)) {
        int32_t  w     = box.x1 - box.x0;
        int32_t  h     = box.y1 - box.y0;
        uint8_t* alpha = (uint8_t*)calloc((size_t)w * (size_t)h, 1u);
        if (alpha && summa_ttf_rasterize_glyph(&font, gid, scale, scale, alpha, w, h, w)) {
            const char* ramp = " .:-=+*#%@";
            for (int32_t y = 0; y < h; y++) {
                for (int32_t x = 0; x < w; x++) {
                    putchar(ramp[(alpha[y * w + x] * 9u) / 255u]);
                }
                putchar('\n');
            }
        }
        free(alpha);
    }

    free(heap_ttf);
    return 0;
}
