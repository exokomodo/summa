#define SUMMA_TTF_IMPLEMENTATION
#include <summa/ttf/ttf.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Synthetic self-contained TrueType SFNT with 3 glyphs (space, square, curve) mapped across ASCII. */
static void b_u8(uint8_t** p, size_t* n, size_t* c, uint8_t v) {
    if (*n + 1u > *c) {
        *c = (*c == 0u) ? 512u : (*c * 2u);
        *p = (uint8_t*)realloc(*p, *c);
    }
    (*p)[(*n)++] = v;
}

static void b_u16(uint8_t** p, size_t* n, size_t* c, uint16_t v) {
    b_u8(p, n, c, (uint8_t)(v >> 8u));
    b_u8(p, n, c, (uint8_t)v);
}

static void b_i16(uint8_t** p, size_t* n, size_t* c, int16_t v) {
    b_u16(p, n, c, (uint16_t)v);
}

static void b_u32(uint8_t** p, size_t* n, size_t* c, uint32_t v) {
    b_u16(p, n, c, (uint16_t)(v >> 16u));
    b_u16(p, n, c, (uint16_t)v);
}

static uint8_t* build_bench_font(size_t* out_len) {
    typedef struct {
        uint32_t tag;
        uint8_t* buf;
        size_t   len;
        size_t   cap;
    } Tab;

    Tab tabs[7] = {
        {0x636D6170u, nullptr, 0u, 0u}, /* cmap */
        {0x676C7966u, nullptr, 0u, 0u}, /* glyf */
        {0x68656164u, nullptr, 0u, 0u}, /* head */
        {0x68686561u, nullptr, 0u, 0u}, /* hhea */
        {0x686D7478u, nullptr, 0u, 0u}, /* hmtx */
        {0x6C6F6361u, nullptr, 0u, 0u}, /* loca */
        {0x6D617870u, nullptr, 0u, 0u}, /* maxp */
    };

    /* cmap format 6 mapping ASCII 32..126 cleanly to GID 0..2 */
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 0u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 1u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 3u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 1u);
    b_u32(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 12u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 6u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, (uint16_t)(10u + 95u * 2u));
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 0u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 32u);
    b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, 95u);
    for (uint32_t i = 0u; i < 95u; i++) {
        uint16_t gid = (i == 0u) ? 0u : (uint16_t)(1u + (i & 1u));
        b_u16(&tabs[0].buf, &tabs[0].len, &tabs[0].cap, gid);
    }

    /* glyf: GID 0 empty, GID 1 square, GID 2 curved diamond */
    uint32_t go[4] = {0u, 0u, 0u, 0u};
    for (int g = 1; g <= 2; g++) {
        go[g] = (uint32_t)tabs[1].len;
        b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 1);
        b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 0);
        b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 0);
        b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 800);
        b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 800);
        b_u16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 3u);
        b_u16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, 0u);
        uint8_t fl = (g == 1) ? 0x01u : 0x00u;
        for (int p = 0; p < 4; p++) {
            b_u8(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, fl);
        }
        const int16_t dxs[4] = {0, 0, 800, 0};
        const int16_t dys[4] = {0, 800, 0, -800};
        for (int p = 0; p < 4; p++) {
            b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, dxs[p]);
        }
        for (int p = 0; p < 4; p++) {
            b_i16(&tabs[1].buf, &tabs[1].len, &tabs[1].cap, dys[p]);
        }
    }
    go[3] = (uint32_t)tabs[1].len;

    /* head */
    b_u32(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0x00010000u);
    b_u32(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0x00010000u);
    b_u32(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0u);
    b_u32(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0x5F0F3CF5u);
    b_u16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0u);
    b_u16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 1000u);
    for (int i = 0; i < 10; i++) {
        b_u16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0u);
    }
    b_i16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 800);
    b_i16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 800);
    b_u16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0u);
    b_u16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 8u);
    b_i16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 2);
    b_i16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0);
    b_i16(&tabs[2].buf, &tabs[2].len, &tabs[2].cap, 0);

    /* hhea */
    b_u32(&tabs[3].buf, &tabs[3].len, &tabs[3].cap, 0x00010000u);
    b_i16(&tabs[3].buf, &tabs[3].len, &tabs[3].cap, 800);
    b_i16(&tabs[3].buf, &tabs[3].len, &tabs[3].cap, -200);
    b_i16(&tabs[3].buf, &tabs[3].len, &tabs[3].cap, 100);
    for (int i = 0; i < 12; i++) {
        b_u16(&tabs[3].buf, &tabs[3].len, &tabs[3].cap, 0u);
    }
    b_u16(&tabs[3].buf, &tabs[3].len, &tabs[3].cap, 3u);

    /* hmtx */
    for (int g = 0; g < 3; g++) {
        b_u16(&tabs[4].buf, &tabs[4].len, &tabs[4].cap, 600u);
        b_i16(&tabs[4].buf, &tabs[4].len, &tabs[4].cap, 0);
    }

    /* loca */
    for (int g = 0; g < 4; g++) {
        b_u16(&tabs[5].buf, &tabs[5].len, &tabs[5].cap, (uint16_t)(go[g] / 2u));
    }

    /* maxp */
    b_u32(&tabs[6].buf, &tabs[6].len, &tabs[6].cap, 0x00005000u);
    b_u16(&tabs[6].buf, &tabs[6].len, &tabs[6].cap, 3u);

    uint8_t* out = nullptr;
    size_t   oln = 0u;
    size_t   ocp = 0u;
    b_u32(&out, &oln, &ocp, 0x00010000u);
    b_u16(&out, &oln, &ocp, 7u);
    b_u16(&out, &oln, &ocp, 64u);
    b_u16(&out, &oln, &ocp, 2u);
    b_u16(&out, &oln, &ocp, 48u);
    size_t dir_off = oln;
    for (size_t i = 0u; i < 7u * 16u; i++) {
        b_u8(&out, &oln, &ocp, 0u);
    }

    for (size_t i = 0u; i < 7u; i++) {
        while ((oln & 3u) != 0u) {
            b_u8(&out, &oln, &ocp, 0u);
        }
        uint32_t off = (uint32_t)oln;
        uint32_t len = (uint32_t)tabs[i].len;
        for (size_t j = 0u; j < len; j++) {
            b_u8(&out, &oln, &ocp, tabs[i].buf[j]);
        }
        size_t   rec   = dir_off + i * 16u;
        uint32_t tag   = tabs[i].tag;
        out[rec + 0u]  = (uint8_t)(tag >> 24u);
        out[rec + 1u]  = (uint8_t)(tag >> 16u);
        out[rec + 2u]  = (uint8_t)(tag >> 8u);
        out[rec + 3u]  = (uint8_t)tag;
        out[rec + 8u]  = (uint8_t)(off >> 24u);
        out[rec + 9u]  = (uint8_t)(off >> 16u);
        out[rec + 10u] = (uint8_t)(off >> 8u);
        out[rec + 11u] = (uint8_t)off;
        out[rec + 12u] = (uint8_t)(len >> 24u);
        out[rec + 13u] = (uint8_t)(len >> 16u);
        out[rec + 14u] = (uint8_t)(len >> 8u);
        out[rec + 15u] = (uint8_t)len;
        free(tabs[i].buf);
    }
    while ((oln & 3u) != 0u) {
        b_u8(&out, &oln, &ocp, 0u);
    }
    *out_len = oln;
    return out;
}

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

    size_t   font_len   = 0u;
    uint8_t* font_bytes = build_bench_font(&font_len);
    if (!font_bytes) {
        fprintf(stderr, "error: failed to construct benchmark font\n");
        return 1;
    }

    SummaTtfFont font = {0};
    if (summa_ttf_init(&font, font_bytes, font_len, 0u) != SUMMA_TTF_OK) {
        free(font_bytes);
        fprintf(stderr, "error: summa_ttf_init failed\n");
        return 1;
    }

    const float heights[3] = {16.0f, 32.0f, 64.0f};
    const char* labels[3]  = {"bake-ascii-16px", "bake-ascii-32px", "bake-ascii-64px"};
    uint8_t     sink       = 0u;

    for (int c = 0; c < 3; c++) {
        struct timespec t0, t1;
        timespec_get(&t0, TIME_UTC);
        for (int it = 0; it < iterations; it++) {
            SummaTtfAtlas atlas = summa_ttf_bake_range(&font, heights[c], 32u, 95u, 4u);
            if (atlas.pixels) {
                sink ^= atlas.pixels[0];
            }
            summa_ttf_atlas_free(&atlas);
        }
        timespec_get(&t1, TIME_UTC);
        double ms = elapsed_ms(t0, t1);
        printf("%-18s %6d iters  %8.2f ms  %8.1f atlases/s\n",
               labels[c],
               iterations,
               ms,
               ms > 0.0 ? (double)iterations / (ms / 1000.0) : 0.0);
    }

    if (sink == 0xAAu) {
        fprintf(stderr, "sink\n");
    }
    free(font_bytes);
    return 0;
}
