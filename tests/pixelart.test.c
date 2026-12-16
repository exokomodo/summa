#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_PIXELART_IMPLEMENTATION
#define SUMMA_TEST_IMPLEMENTATION
#include <stdlib.h>
#include <string.h>
#include <summa/pixelart/pixelart.h>
#include <summa/test/test.h>

typedef SummaPixelSprite* PixelSpritePtr;
static PixelSpritePtr     make_sprite_val(uint32_t w, uint32_t h, bool idx) {
    PixelSpritePtr sp = calloc(1u, sizeof(*sp));
    if (sp && !summa_pixelart_init(sp, w, h, idx)) {
        free(sp);
        return nullptr;
    }
    return sp;
}
static void free_sprite_val(PixelSpritePtr sp) {
    if (!sp)
        return;
    summa_pixelart_free(sp);
    free(sp);
}
static PixelSpritePtr make_sprite_from_dron(const char* txt, char* err, size_t cap) {
    PixelSpritePtr sp = calloc(1u, sizeof(*sp));
    if (sp && !summa_pixelart_from_dron_text(txt, sp, err, cap)) {
        free(sp);
        return nullptr;
    }
    return sp;
}
#define SCOPED_SPRITE(var, w, h, idx) \
    SUMMA_TEST_SCOPED_VALUE(PixelSpritePtr, var, make_sprite_val((w), (h), (idx)), free_sprite_val)
#define SCOPED_SPRITE_DRON(var, txt, err, cap) \
    SUMMA_TEST_SCOPED_VALUE(PixelSpritePtr, var, make_sprite_from_dron((txt), (err), (cap)), free_sprite_val)

typedef SummaPixelAtlas* PixelAtlasPtr;
static PixelAtlasPtr     make_atlas_val(const SummaPixelSprite* sp, bool strip, uint32_t pad) {
    PixelAtlasPtr a = calloc(1u, sizeof(*a));
    if (a && !summa_pixelart_build_atlas(sp, strip, pad, a)) {
        free(a);
        return nullptr;
    }
    return a;
}
static void free_atlas_val(PixelAtlasPtr a) {
    if (!a)
        return;
    summa_pixelart_atlas_free(a);
    free(a);
}
#define SCOPED_ATLAS(var, sp, strip, pad) \
    SUMMA_TEST_SCOPED_VALUE(PixelAtlasPtr, var, make_atlas_val((sp), (strip), (pad)), free_atlas_val)

typedef char* PaStrPtr;
static void   free_pa_str(PaStrPtr p) {
    summa_pixelart_free_ptr(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(PaStrPtr, var, init, free_pa_str)

typedef uint8_t* PaU8Ptr;
static void      free_pa_u8(PaU8Ptr p) {
    free(p);
}
#define SCOPED_U8(var, init) SUMMA_TEST_SCOPED_VALUE(PaU8Ptr, var, init, free_pa_u8)

static void test_pixelart_drawing_symmetry_tile_undo_and_transform(void) {
    SCOPED_SPRITE(sp, 16u, 16u, false) {
        sp->symmetry         = SUMMA_PIXEL_SYMMETRY_QUAD;
        sp->tile_mode        = SUMMA_PIXEL_TILE_XY;
        SummaPixelColor red  = {240u, 40u, 50u, 255u};
        SummaPixelColor blue = {40u, 90u, 240u, 255u};
        sp->active_color     = red;

        /* Tile-wrap puts (-1, -1) at (15, 15) and Quad symmetry mirrors it to all 4 corners! */
        SUMMA_TEST_ASSERT(summa_pixelart_put_pixel(sp, -1, -1, red, 1u, true));
        SUMMA_TEST_ASSERT_EQ(240u, summa_pixelart_get_pixel(sp, 0u, 0u, 15, 15).r);
        SUMMA_TEST_ASSERT_EQ(240u, summa_pixelart_get_pixel(sp, 0u, 0u, 0, 15).r);
        SUMMA_TEST_ASSERT_EQ(240u, summa_pixelart_get_pixel(sp, 0u, 0u, 15, 0).r);
        SUMMA_TEST_ASSERT_EQ(240u, summa_pixelart_get_pixel(sp, 0u, 0u, 0, 0).r);

        SUMMA_TEST_ASSERT(summa_pixelart_undo(sp));
        SUMMA_TEST_ASSERT_EQ(0u, summa_pixelart_get_pixel(sp, 0u, 0u, 15, 15).a);
        SUMMA_TEST_ASSERT(summa_pixelart_redo(sp));
        SUMMA_TEST_ASSERT_EQ(240u, summa_pixelart_get_pixel(sp, 0u, 0u, 15, 15).r);

        sp->symmetry    = SUMMA_PIXEL_SYMMETRY_NONE;
        sp->tile_mode   = SUMMA_PIXEL_TILE_NONE;
        const int sx[3] = {2, 3, 3};
        const int sy[3] = {2, 2, 3};
        /* Pixel-perfect filter removes the L-corner at (3, 2) */
        SUMMA_TEST_ASSERT(summa_pixelart_draw_brush_stroke(sp, sx, sy, 3u, 1, true, false));
        SUMMA_TEST_ASSERT_EQ(255u, summa_pixelart_get_pixel(sp, 0u, 0u, 2, 2).a);
        SUMMA_TEST_ASSERT_EQ(0u, summa_pixelart_get_pixel(sp, 0u, 0u, 3, 2).a);
        SUMMA_TEST_ASSERT_EQ(255u, summa_pixelart_get_pixel(sp, 0u, 0u, 3, 3).a);

        SUMMA_TEST_ASSERT(summa_pixelart_bayer_dither_rect(sp, 6, 6, 4, 4, red, blue, 0.5f));
        SUMMA_TEST_ASSERT(summa_pixelart_select_marquee(sp, 6, 6, 4, 4, false));
        SUMMA_TEST_ASSERT(summa_pixelart_transform(sp, 2, 0, 1, false, false));
        summa_pixelart_clear_selection(sp);
        SUMMA_TEST_ASSERT(summa_pixelart_flood_fill(sp, 14, 14, blue, 2u, true));
    }
}

static void test_pixelart_layers_timeline_onion_palettes_and_export(void) {
    SCOPED_SPRITE(sp, 8u, 8u, true) {
        SUMMA_TEST_ASSERT(summa_pixelart_palette_load_preset(sp, "sweetie16"));
        SUMMA_TEST_ASSERT(summa_pixelart_palette_generate_ramp(
            sp, 16u, 8u, (SummaPixelColor){20u, 20u, 40u, 255u}, (SummaPixelColor){240u, 220u, 180u, 255u}));

        SUMMA_TEST_ASSERT(summa_pixelart_draw_rect(sp, 1, 1, 6, 6, true, sp->palette[2], 2u));
        int32_t l1 = summa_pixelart_add_layer(sp, "Highlight", SUMMA_PIXEL_BLEND_ADD, 0.5f);
        SUMMA_TEST_ASSERT(l1 == 1);
        SUMMA_TEST_ASSERT(summa_pixelart_draw_ellipse(sp, 4, 4, 2, 2, true, sp->palette[4], 4u));

        int32_t f1 = summa_pixelart_add_frame(sp, 90u, 0);
        SUMMA_TEST_ASSERT(f1 == 1);
        SUMMA_TEST_ASSERT(summa_pixelart_set_cel_link(sp, 0u, 1u, 0));
        int32_t f2 = summa_pixelart_add_frame(sp, 140u, 1);
        SUMMA_TEST_ASSERT(f2 == 2);
        SUMMA_TEST_ASSERT(summa_pixelart_add_tag(sp, "idle", 0u, 2u, SUMMA_PIXEL_CLIP_PINGPONG));

        int32_t  dir = 1;
        uint32_t nxt = summa_pixelart_step_frame(sp, 0, 2u, &dir);
        SUMMA_TEST_ASSERT_EQ(1u, nxt);
        SUMMA_TEST_ASSERT_EQ(-1, dir);

        SCOPED_U8(onion, malloc(8u * 8u * 4u)) {
            SUMMA_TEST_ASSERT(onion != nullptr);
            SUMMA_TEST_ASSERT(summa_pixelart_composite_with_onion(sp, 1u, 1u, 1u, onion));
        }

        /* Color swap + GPL/HEX roundtrip */
        summa_pixelart_palette_swap_color(sp, 2u, 5u, sp->palette[2], sp->palette[5], true);
        SCOPED_STR(gpl, nullptr) {
            SUMMA_TEST_ASSERT(summa_pixelart_palette_to_gpl(sp, "Hero", &gpl, nullptr));
            SUMMA_TEST_ASSERT(summa_pixelart_palette_from_gpl(sp, gpl));
        }
        SCOPED_STR(hex, nullptr) {
            SUMMA_TEST_ASSERT(summa_pixelart_palette_to_hex(sp, &hex, nullptr));
            SUMMA_TEST_ASSERT(summa_pixelart_palette_from_hex(sp, hex));
        }

        /* Merge down + flatten + .sprite.dron roundtrip + atlas JSON/DRON */
        SUMMA_TEST_ASSERT(summa_pixelart_merge_down(sp, 1u));
        SUMMA_TEST_ASSERT_EQ(1u, sp->layer_count);

        SCOPED_STR(dron_txt, nullptr) {
            SUMMA_TEST_ASSERT(summa_pixelart_to_dron_text(sp, true, &dron_txt, nullptr));
            SUMMA_TEST_ASSERT(strstr(dron_txt, "^PixelSprite") != nullptr);
            char err[128] = {0};
            SCOPED_SPRITE_DRON(loaded, dron_txt, err, sizeof(err)) {
                SUMMA_TEST_ASSERT(loaded != nullptr);
                SUMMA_TEST_ASSERT_EQ(8u, loaded->width);
                SUMMA_TEST_ASSERT_EQ(3u, loaded->frame_count);
                SUMMA_TEST_ASSERT_EQ(1u, loaded->tag_count);
                SCOPED_ATLAS(atlas, loaded, true, 1u) {
                    SUMMA_TEST_ASSERT_EQ(3u, atlas->frame_count);
                    SUMMA_TEST_ASSERT_EQ(30u, atlas->width);
                    SCOPED_STR(adron, nullptr) {
                        SUMMA_TEST_ASSERT(summa_pixelart_atlas_to_dron_text(atlas, loaded, true, &adron, nullptr));
                        SUMMA_TEST_ASSERT(strstr(adron, "^SpriteAtlas") != nullptr);
                    }
                    SCOPED_STR(ajson, nullptr) {
                        SUMMA_TEST_ASSERT(summa_pixelart_atlas_to_json_text(atlas, loaded, true, &ajson, nullptr));
                        SUMMA_TEST_ASSERT(strstr(ajson, "\"atlasWidth\"") != nullptr);
                    }
                }
            }
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("pixelart", argc, argv);
    SUMMA_TEST_RUN(test_pixelart_drawing_symmetry_tile_undo_and_transform);
    SUMMA_TEST_RUN(test_pixelart_layers_timeline_onion_palettes_and_export);
    return summa_test_end();
}
