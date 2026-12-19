#define SUMMA_COLOR_IMPLEMENTATION
#include <summa/color/color.h>
#include <summa/color/color.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static bool near(double a, double b, double eps) {
    double d = a - b;
    return (d < 0.0 ? -d : d) <= eps;
}

void test_color_parse_and_format(void) {
    SummaColorRgba c = {0};
    char           buf[64];

    SUMMA_TEST_ASSERT(summa_color_parse("#f0a", 4u, &c) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT(summa_color_format_hex(c, false, false, buf, sizeof(buf)) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("#ff00aa", buf);

    SUMMA_TEST_ASSERT(summa_color_parse("#33669980", 9u, &c) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT(summa_color_format_hex(c, true, true, buf, sizeof(buf)) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("#33669980", buf);

    SUMMA_TEST_ASSERT(summa_color_parse("rgb(255 128 0 / 50%)", 20u, &c) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT(near(c.r, 1.0, 1e-3) && near(c.g, 128.0 / 255.0, 1e-3) && near(c.a, 0.5, 1e-3));

    SUMMA_TEST_ASSERT(summa_color_parse("hsl(0.5turn 100% 50%)", 21u, &c) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT(summa_color_format_hex(c, false, false, buf, sizeof(buf)) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("#00ffff", buf);

    SUMMA_TEST_ASSERT(summa_color_parse("RebeccaPurple", 13u, &c) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT(summa_color_format_hex(c, false, false, buf, sizeof(buf)) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("#663399", buf);

    SUMMA_TEST_ASSERT(summa_color_format_css_rgb(c, buf, sizeof(buf)) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("rgb(102, 51, 153)", buf);
    SUMMA_TEST_ASSERT(summa_color_format_css_hsl(c, buf, sizeof(buf)) == SUMMA_COLOR_OK);
    SUMMA_TEST_ASSERT_EQ_STR("hsl(270, 50%, 40%)", buf);

    SUMMA_TEST_ASSERT(summa_color_parse("#12", 3u, &c) == SUMMA_COLOR_ERR_SYNTAX);
    SUMMA_TEST_ASSERT(summa_color_parse("notacolor", 9u, &c) == SUMMA_COLOR_ERR_SYNTAX);
    SUMMA_TEST_ASSERT(strcmp(summa_color_status_str(SUMMA_COLOR_OK), "ok") == 0);
}

void test_color_spaces_roundtrip(void) {
    SummaColorRgba  red = summa_color_rgba(1.0, 0.0, 0.0, 1.0);
    SummaColorOklab lab = summa_color_to_oklab(red);
    /* Björn Ottosson reference OKLab for sRGB (1, 0, 0). */
    SUMMA_TEST_ASSERT(near(lab.L, 0.627955, 1e-4));
    SUMMA_TEST_ASSERT(near(lab.a, 0.224863, 1e-4));
    SUMMA_TEST_ASSERT(near(lab.b, 0.125846, 1e-4));

    SummaColorRgba samples[4] = {
        summa_color_from_u32_rgb(0x663399u),
        summa_color_from_u32_rgb(0x1f77b4u),
        summa_color_from_u32_rgb(0xff7f0eu),
        summa_color_from_u32_rgb(0x2ca02cu),
    };
    for (size_t i = 0u; i < 4u; ++i) {
        SummaColorRgba c  = samples[i];
        SummaColorRgba r1 = summa_color_from_linear(summa_color_to_linear(c));
        SummaColorRgba r2 = summa_color_from_hsl(summa_color_to_hsl(c));
        SummaColorRgba r3 = summa_color_from_hsv(summa_color_to_hsv(c));
        SummaColorRgba r4 = summa_color_from_oklab(summa_color_to_oklab(c));
        SummaColorRgba r5 = summa_color_from_oklch(summa_color_to_oklch(c));
        SUMMA_TEST_ASSERT(near(c.r, r1.r, 1e-4) && near(c.g, r1.g, 1e-4) && near(c.b, r1.b, 1e-4));
        SUMMA_TEST_ASSERT(near(c.r, r2.r, 1e-4) && near(c.g, r2.g, 1e-4) && near(c.b, r2.b, 1e-4));
        SUMMA_TEST_ASSERT(near(c.r, r3.r, 1e-4) && near(c.g, r3.g, 1e-4) && near(c.b, r3.b, 1e-4));
        SUMMA_TEST_ASSERT(near(c.r, r4.r, 1e-4) && near(c.g, r4.g, 1e-4) && near(c.b, r4.b, 1e-4));
        SUMMA_TEST_ASSERT(near(c.r, r5.r, 1e-4) && near(c.g, r5.g, 1e-4) && near(c.b, r5.b, 1e-4));
        SUMMA_TEST_ASSERT(summa_color_to_u32_rgba(summa_color_from_u32_rgba(summa_color_to_u32_rgba(c))) ==
                          summa_color_to_u32_rgba(c));
    }
}

void test_color_wcag_and_luminance(void) {
    SummaColorRgba black = summa_color_rgba(0.0, 0.0, 0.0, 1.0);
    SummaColorRgba white = summa_color_rgba(1.0, 1.0, 1.0, 1.0);
    SummaColorRgba gray  = summa_color_from_u32_rgb(0x767676u);

    SUMMA_TEST_ASSERT(near(summa_color_relative_luminance(black), 0.0, 1e-6));
    SUMMA_TEST_ASSERT(near(summa_color_relative_luminance(white), 1.0, 1e-6));
    SUMMA_TEST_ASSERT(near(summa_color_contrast_ratio(black, white), 21.0, 1e-4));
    SUMMA_TEST_ASSERT(summa_color_wcag_aa(black, white, false));
    SUMMA_TEST_ASSERT(summa_color_wcag_aaa(black, white, false));
    SUMMA_TEST_ASSERT(summa_color_wcag_aa(gray, white, false));
    SUMMA_TEST_ASSERT(!summa_color_wcag_aaa(gray, white, false));
}

void test_color_mix_blend_and_adjust(void) {
    SummaColorRgba red   = summa_color_rgba(1.0, 0.0, 0.0, 1.0);
    SummaColorRgba blue  = summa_color_rgba(0.0, 0.0, 1.0, 1.0);
    SummaColorRgba white = summa_color_rgba(1.0, 1.0, 1.0, 1.0);

    SUMMA_TEST_ASSERT(near(summa_color_oklab_distance(red, red), 0.0, 1e-6));
    SUMMA_TEST_ASSERT(summa_color_oklab_distance(red, blue) > 0.3);

    SummaColorRgba mid = summa_color_mix_oklab(red, blue, 0.5);
    SUMMA_TEST_ASSERT(mid.r > 0.0 && mid.b > 0.0);
    SummaColorRgba smid = summa_color_mix_srgb(red, blue, 0.5);
    SUMMA_TEST_ASSERT(near(smid.r, 0.5, 1e-6) && near(smid.b, 0.5, 1e-6));

    SummaColorRgba rot = summa_color_rotate_hue(red, 120.0);
    SUMMA_TEST_ASSERT(rot.g > 0.99 && rot.r < 0.01);
    SUMMA_TEST_ASSERT(summa_color_darken(white, 0.5).r < 0.51);
    SUMMA_TEST_ASSERT(summa_color_lighten(red, 0.2).g > 0.1);
    SUMMA_TEST_ASSERT(summa_color_saturate(summa_color_rgba(0.5, 0.4, 0.4, 1.0), 0.2).r > 0.5);

    SummaColorRgba mul = summa_color_blend(red, blue, SUMMA_COLOR_BLEND_MULTIPLY);
    SUMMA_TEST_ASSERT(near(mul.r, 0.0, 1e-6) && near(mul.g, 0.0, 1e-6) && near(mul.b, 0.0, 1e-6));
    SummaColorRgba scr = summa_color_blend(red, blue, SUMMA_COLOR_BLEND_SCREEN);
    SUMMA_TEST_ASSERT(near(scr.r, 1.0, 1e-6) && near(scr.b, 1.0, 1e-6));
}

int main(int argc, char** argv) {
    summa_test_begin("color", argc, argv);
    SUMMA_TEST_RUN(test_color_parse_and_format);
    SUMMA_TEST_RUN(test_color_spaces_roundtrip);
    SUMMA_TEST_RUN(test_color_wcag_and_luminance);
    SUMMA_TEST_RUN(test_color_mix_blend_and_adjust);
    return summa_test_end();
}
