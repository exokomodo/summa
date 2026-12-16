#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_PIXELART_IMPLEMENTATION
#include <stdio.h>
#include <stdlib.h>
#include <summa/pixelart/pixelart.h>

int main(void) {
    SummaPixelSprite sp = {0};
    if (!summa_pixelart_init(&sp, 16u, 16u, false))
        return 1;
    sp.symmetry = SUMMA_PIXEL_SYMMETRY_HORIZ;
    summa_pixelart_draw_ellipse(&sp, 8, 8, 5, 5, true, (SummaPixelColor){80u, 200u, 120u, 255u}, 11u);
    summa_pixelart_add_frame(&sp, 150u, 0);
    summa_pixelart_add_tag(&sp, "idle", 0u, 1u, SUMMA_PIXEL_CLIP_LOOP);

    SummaPixelAtlas atlas = {0};
    if (summa_pixelart_build_atlas(&sp, true, 1u, &atlas)) {
        char* json = nullptr;
        if (summa_pixelart_atlas_to_json_text(&atlas, &sp, false, &json, nullptr)) {
            printf("pixelart atlas %ux%u: %s\n", atlas.width, atlas.height, json);
            summa_pixelart_free_ptr(json);
        }
        summa_pixelart_atlas_free(&atlas);
    }
    summa_pixelart_free(&sp);
    return 0;
}
