#ifndef SUMMA_COLOR_SCHEME_H
#define SUMMA_COLOR_SCHEME_H

/*
 * summa/color/color_scheme.h — (summa color) pure functional R7RS Scheme bindings.
 *
 * Exposes (colors accepted as CSS string or (r g b [a]) list):
 *   color-parse, color->hex, color->css-rgb, color->css-hsl,
 *   color->hsl, hsl->color, color->hsv, hsv->color,
 *   color->oklab, oklab->color, color->oklch, oklch->color,
 *   color-luminance, color-contrast, color-wcag-aa?, color-wcag-aaa?,
 *   color-mix, color-blend, color-rotate-hue
 *
 * Zero external dependencies. C23.
 * Define SUMMA_COLOR_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_COLOR_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/color/color.h>

bool summa_color_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_COLOR_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_COLOR_SCHEME_IMPLEMENTATION
#ifndef SUMMA_COLOR_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_COLOR_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

static bool summa_color_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_color_scm__as_num(const SummaSchemeValue* v, double* out) {
    if (!v || !out) {
        return false;
    }
    if (v->type == SummaSchemeFloatingType) {
        *out = v->value.floating.value;
        return true;
    }
    if (v->type == SummaSchemeIntegerType) {
        *out = (double)v->value.integer.value;
        return true;
    }
    return false;
}

static bool summa_color_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static size_t summa_color_scm__list_nums(const SummaSchemeValue* list, double out[4]) {
    size_t           n   = 0u;
    SummaSchemeValue cur = *list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (n >= 4u || !summa_color_scm__as_num(&cur.value.pair->car, &out[n])) {
            return SIZE_MAX;
        }
        n += 1u;
        cur = cur.value.pair->cdr;
    }
    return (cur.type == SummaSchemeNullType) ? n : SIZE_MAX;
}

static SummaSchemeValue summa_color_scm__list4(double a, double b, double c, double d) {
    SummaSchemeValue l = summa_make_scheme_null();
    l                  = summa_scheme_pair_make(summa_make_scheme_floating(d), l);
    l                  = summa_scheme_pair_make(summa_make_scheme_floating(c), l);
    l                  = summa_scheme_pair_make(summa_make_scheme_floating(b), l);
    return summa_scheme_pair_make(summa_make_scheme_floating(a), l);
}

static bool summa_color_scm__extract(const SummaSchemeValue* v, SummaColorRgba* out) {
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        SummaString s = v->value.string.value;
        return summa_color_parse(s->value, s->length, out) == SUMMA_COLOR_OK;
    }
    double nums[4] = {0.0, 0.0, 0.0, 1.0};
    size_t n       = summa_color_scm__list_nums(v, nums);
    if (n == 3u || n == 4u) {
        *out = summa_color_rgba(nums[0], nums[1], nums[2], n == 4u ? nums[3] : 1.0);
        return true;
    }
    return false;
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_color_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("color-parse - expects (css-str)");
    }
    SummaString      s  = args->value[0].value.string.value;
    SummaColorRgba   c  = {0};
    SummaColorStatus st = summa_color_parse(s->value, s->length, &c);
    if (st != SUMMA_COLOR_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "color-parse - %.128s", summa_color_status_str(st));
        return summa_make_error(msg);
    }
    *out = summa_color_scm__list4(c.r, c.g, c.b, c.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_to_hex([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length < 1u || args->length > 3u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->hex - expects (color [alpha? [upper?]])");
    }
    bool inc_a = (args->length >= 2u) && summa_scheme_truthy(&args->value[1]);
    bool upper = (args->length == 3u) && summa_scheme_truthy(&args->value[2]);
    char buf[32];
    (void)summa_color_format_hex(c, inc_a, upper, buf, sizeof(buf));
    return summa_color_scm__make_str(buf, strlen(buf), out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_color_scm_to_css_rgb([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->css-rgb - expects (color)");
    }
    char buf[64];
    (void)summa_color_format_css_rgb(c, buf, sizeof(buf));
    return summa_color_scm__make_str(buf, strlen(buf), out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_color_scm_to_css_hsl([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->css-hsl - expects (color)");
    }
    char buf[64];
    (void)summa_color_format_css_hsl(c, buf, sizeof(buf));
    return summa_color_scm__make_str(buf, strlen(buf), out) ? summa_success() : summa_make_error("out of memory");
}

static SummaSchemeError summa_color_scm_to_hsl([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->hsl - expects (color)");
    }
    SummaColorHsl h = summa_color_to_hsl(c);
    *out            = summa_color_scm__list4(h.h, h.s, h.l, h.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_from_hsl([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    double nums[4] = {0.0, 0.0, 0.0, 1.0};
    size_t n       = (args && args->length == 1u) ? summa_color_scm__list_nums(&args->value[0], nums) : SIZE_MAX;
    if (n != 3u && n != 4u) {
        return summa_make_error("hsl->color - expects ((h s l [a]))");
    }
    SummaColorRgba c = summa_color_from_hsl((SummaColorHsl){nums[0], nums[1], nums[2], n == 4u ? nums[3] : 1.0});
    *out             = summa_color_scm__list4(c.r, c.g, c.b, c.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_to_hsv([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->hsv - expects (color)");
    }
    SummaColorHsv h = summa_color_to_hsv(c);
    *out            = summa_color_scm__list4(h.h, h.s, h.v, h.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_from_hsv([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    double nums[4] = {0.0, 0.0, 0.0, 1.0};
    size_t n       = (args && args->length == 1u) ? summa_color_scm__list_nums(&args->value[0], nums) : SIZE_MAX;
    if (n != 3u && n != 4u) {
        return summa_make_error("hsv->color - expects ((h s v [a]))");
    }
    SummaColorRgba c = summa_color_from_hsv((SummaColorHsv){nums[0], nums[1], nums[2], n == 4u ? nums[3] : 1.0});
    *out             = summa_color_scm__list4(c.r, c.g, c.b, c.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_to_oklab([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->oklab - expects (color)");
    }
    SummaColorOklab l = summa_color_to_oklab(c);
    *out              = summa_color_scm__list4(l.L, l.a, l.b, l.alpha);
    return summa_success();
}

static SummaSchemeError summa_color_scm_from_oklab([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    double nums[4] = {0.0, 0.0, 0.0, 1.0};
    size_t n       = (args && args->length == 1u) ? summa_color_scm__list_nums(&args->value[0], nums) : SIZE_MAX;
    if (n != 3u && n != 4u) {
        return summa_make_error("oklab->color - expects ((L a b [alpha]))");
    }
    SummaColorRgba c = summa_color_from_oklab((SummaColorOklab){nums[0], nums[1], nums[2], n == 4u ? nums[3] : 1.0});
    *out             = summa_color_scm__list4(c.r, c.g, c.b, c.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_to_oklch([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color->oklch - expects (color)");
    }
    SummaColorOklch l = summa_color_to_oklch(c);
    *out              = summa_color_scm__list4(l.L, l.C, l.h, l.alpha);
    return summa_success();
}

static SummaSchemeError summa_color_scm_from_oklch([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    double nums[4] = {0.0, 0.0, 0.0, 1.0};
    size_t n       = (args && args->length == 1u) ? summa_color_scm__list_nums(&args->value[0], nums) : SIZE_MAX;
    if (n != 3u && n != 4u) {
        return summa_make_error("oklch->color - expects ((L C h [alpha]))");
    }
    SummaColorRgba c = summa_color_from_oklch((SummaColorOklch){nums[0], nums[1], nums[2], n == 4u ? nums[3] : 1.0});
    *out             = summa_color_scm__list4(c.r, c.g, c.b, c.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_lum([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    SummaColorRgba c = {0};
    if (!args || args->length != 1u || !summa_color_scm__extract(&args->value[0], &c)) {
        return summa_make_error("color-luminance - expects (color)");
    }
    *out = summa_make_scheme_floating(summa_color_relative_luminance(c));
    return summa_success();
}

static SummaSchemeError summa_color_scm_contrast([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    SummaColorRgba a = {0}, b = {0};
    if (!args || args->length != 2u || !summa_color_scm__extract(&args->value[0], &a) ||
        !summa_color_scm__extract(&args->value[1], &b)) {
        return summa_make_error("color-contrast - expects (fg bg)");
    }
    *out = summa_make_scheme_floating(summa_color_contrast_ratio(a, b));
    return summa_success();
}

static SummaSchemeError summa_color_scm_aa([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    SummaColorRgba fg = {0}, bg = {0};
    if (!args || (args->length != 2u && args->length != 3u) || !summa_color_scm__extract(&args->value[0], &fg) ||
        !summa_color_scm__extract(&args->value[1], &bg)) {
        return summa_make_error("color-wcag-aa? - expects (fg bg [large?])");
    }
    bool large = (args->length == 3u) && summa_scheme_truthy(&args->value[2]);
    *out       = summa_make_scheme_boolean(summa_color_wcag_aa(fg, bg, large));
    return summa_success();
}

static SummaSchemeError summa_color_scm_aaa([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    SummaColorRgba fg = {0}, bg = {0};
    if (!args || (args->length != 2u && args->length != 3u) || !summa_color_scm__extract(&args->value[0], &fg) ||
        !summa_color_scm__extract(&args->value[1], &bg)) {
        return summa_make_error("color-wcag-aaa? - expects (fg bg [large?])");
    }
    bool large = (args->length == 3u) && summa_scheme_truthy(&args->value[2]);
    *out       = summa_make_scheme_boolean(summa_color_wcag_aaa(fg, bg, large));
    return summa_success();
}

static SummaSchemeError summa_color_scm_mix([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    SummaColorRgba a = {0}, b = {0};
    double         t = 0.5;
    if (!args || args->length != 3u || !summa_color_scm__extract(&args->value[0], &a) ||
        !summa_color_scm__extract(&args->value[1], &b) || !summa_color_scm__as_num(&args->value[2], &t)) {
        return summa_make_error("color-mix - expects (c1 c2 t)");
    }
    SummaColorRgba m = summa_color_mix_oklab(a, b, t);
    *out             = summa_color_scm__list4(m.r, m.g, m.b, m.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_blend([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    SummaColorRgba src = {0}, dst = {0};
    if (!args || args->length != 3u || !summa_color_scm__extract(&args->value[0], &src) ||
        !summa_color_scm__extract(&args->value[1], &dst)) {
        return summa_make_error("color-blend - expects (src dst mode)");
    }
    SummaColorBlendMode mode;
    if (summa_color_scm__is_sym(&args->value[2], "normal")) {
        mode = SUMMA_COLOR_BLEND_NORMAL;
    } else if (summa_color_scm__is_sym(&args->value[2], "multiply")) {
        mode = SUMMA_COLOR_BLEND_MULTIPLY;
    } else if (summa_color_scm__is_sym(&args->value[2], "screen")) {
        mode = SUMMA_COLOR_BLEND_SCREEN;
    } else if (summa_color_scm__is_sym(&args->value[2], "overlay")) {
        mode = SUMMA_COLOR_BLEND_OVERLAY;
    } else if (summa_color_scm__is_sym(&args->value[2], "darken")) {
        mode = SUMMA_COLOR_BLEND_DARKEN;
    } else if (summa_color_scm__is_sym(&args->value[2], "lighten")) {
        mode = SUMMA_COLOR_BLEND_LIGHTEN;
    } else {
        return summa_make_error("color-blend - unknown mode");
    }
    SummaColorRgba res = summa_color_blend(src, dst, mode);
    *out               = summa_color_scm__list4(res.r, res.g, res.b, res.a);
    return summa_success();
}

static SummaSchemeError summa_color_scm_rotate([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    SummaColorRgba c   = {0};
    double         deg = 0.0;
    if (!args || args->length != 2u || !summa_color_scm__extract(&args->value[0], &c) ||
        !summa_color_scm__as_num(&args->value[1], &deg)) {
        return summa_make_error("color-rotate-hue - expects (color degrees)");
    }
    SummaColorRgba res = summa_color_rotate_hue(c, deg);
    *out               = summa_color_scm__list4(res.r, res.g, res.b, res.a);
    return summa_success();
}

bool summa_color_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"color-parse", summa_color_scm_parse},
        {"color->hex", summa_color_scm_to_hex},
        {"color->css-rgb", summa_color_scm_to_css_rgb},
        {"color->css-hsl", summa_color_scm_to_css_hsl},
        {"color->hsl", summa_color_scm_to_hsl},
        {"hsl->color", summa_color_scm_from_hsl},
        {"color->hsv", summa_color_scm_to_hsv},
        {"hsv->color", summa_color_scm_from_hsv},
        {"color->oklab", summa_color_scm_to_oklab},
        {"oklab->color", summa_color_scm_from_oklab},
        {"color->oklch", summa_color_scm_to_oklch},
        {"oklch->color", summa_color_scm_from_oklch},
        {"color-luminance", summa_color_scm_lum},
        {"color-contrast", summa_color_scm_contrast},
        {"color-wcag-aa?", summa_color_scm_aa},
        {"color-wcag-aaa?", summa_color_scm_aaa},
        {"color-mix", summa_color_scm_mix},
        {"color-blend", summa_color_scm_blend},
        {"color-rotate-hue", summa_color_scm_rotate},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_COLOR_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_COLOR_SCHEME_IMPLEMENTATION */
