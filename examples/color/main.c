#define SUMMA_COLOR_IMPLEMENTATION
#include <summa/color/color.h>

#include <stdio.h>

int main(void) {
    SummaColorRgba fg = {0}, bg = {0};
    if (summa_color_parse("rebeccapurple", 13u, &fg) != SUMMA_COLOR_OK ||
        summa_color_parse("#ffffff", 7u, &bg) != SUMMA_COLOR_OK) {
        return 1;
    }
    SummaColorOklch lch = summa_color_to_oklch(fg);
    SummaColorRgba  mix = summa_color_mix_oklab(fg, summa_color_from_u32_rgb(0xffa500u), 0.5);
    SummaColorRgba  mul = summa_color_blend(fg, summa_color_from_u32_rgb(0x87ceebu), SUMMA_COLOR_BLEND_MULTIPLY);

    char hex_mix[16], hex_mul[16], css_hsl[64];
    (void)summa_color_format_hex(mix, false, false, hex_mix, sizeof(hex_mix));
    (void)summa_color_format_hex(mul, false, false, hex_mul, sizeof(hex_mul));
    (void)summa_color_format_css_hsl(fg, css_hsl, sizeof(css_hsl));

    printf("fg=%s oklch=(%.3f, %.3f, %.1f)\n", css_hsl, lch.L, lch.C, lch.h);
    printf("contrast=%.2f AA=%d AAA=%d\n",
           summa_color_contrast_ratio(fg, bg),
           summa_color_wcag_aa(fg, bg, false),
           summa_color_wcag_aaa(fg, bg, false));
    printf("mix=%s multiply=%s\n", hex_mix, hex_mul);
    return 0;
}
