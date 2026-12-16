#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_TEXTURE_IMPLEMENTATION
#include <stdio.h>
#include <summa/texture/texture.h>

int main(void) {
    SummaTexGraph g = {0};
    summa_texture_graph_init(&g);
    summa_texture_load_preset_metal_plates(&g);
    SummaTexBakeResult bake = {0};
    if (summa_texture_bake(&g, 64u, 64u, &bake, nullptr, nullptr)) {
        const uint8_t* p = bake.channels[SUMMA_TEX_CH_ALBEDO];
        printf("texture baked %ux%u sample0=(%u,%u,%u)\n", bake.width, bake.height, p[0], p[1], p[2]);
        summa_texture_bake_free(&bake);
    }
    summa_texture_graph_free(&g);
    return 0;
}
