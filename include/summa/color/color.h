#ifndef SUMMA_COLOR_H
#define SUMMA_COLOR_H

/*
 * summa/color/color.h — Zero-dependency perceptual color space, CSS/hex, WCAG 2.1, and blending library.
 *
 * Includes:
 *   - Pure C23 math (no <math.h>, zero heap allocations in the core library)
 *   - sRGB, RGBA8, packed u32, linear RGB (IEC 61966-2-1), HSL, HSV, OKLab, OKLCH
 *   - CSS/hex parser (#RGB/#RGBA/#RRGGBB/#RRGGBBAA, rgb/rgba, hsl/hsla, ~35 named colors)
 *   - Hex, CSS rgb()/rgba(), and hsl()/hsla() formatters
 *   - WCAG 2.1 relative luminance, contrast ratio, AA/AAA checks
 *   - OKLab perceptual mixing & distance, lighten/darken/saturate/rotate_hue
 *   - Porter-Duff source-over compositing + W3C blend modes
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_COLOR_IMPLEMENTATION in exactly one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Status & Types ───────────────────────────────────────────────────────── */

typedef enum SummaColorStatus {
    SUMMA_COLOR_OK = 0,
    SUMMA_COLOR_ERR_INVALID_ARG,
    SUMMA_COLOR_ERR_SYNTAX,
    SUMMA_COLOR_ERR_RANGE,
    SUMMA_COLOR_ERR_CAPACITY,
} SummaColorStatus;

const char* summa_color_status_str(SummaColorStatus status);

typedef struct SummaColorRgba {
    double r;
    double g;
    double b;
    double a;
} SummaColorRgba;

typedef struct SummaColorRgba8 {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} SummaColorRgba8;

typedef struct SummaColorLinear {
    double r;
    double g;
    double b;
    double a;
} SummaColorLinear;

typedef struct SummaColorHsl {
    double h;
    double s;
    double l;
    double a;
} SummaColorHsl;

typedef struct SummaColorHsv {
    double h;
    double s;
    double v;
    double a;
} SummaColorHsv;

typedef struct SummaColorOklab {
    double L;
    double a;
    double b;
    double alpha;
} SummaColorOklab;

typedef struct SummaColorOklch {
    double L;
    double C;
    double h;
    double alpha;
} SummaColorOklch;

typedef enum SummaColorBlendMode {
    SUMMA_COLOR_BLEND_NORMAL = 0,
    SUMMA_COLOR_BLEND_MULTIPLY,
    SUMMA_COLOR_BLEND_SCREEN,
    SUMMA_COLOR_BLEND_OVERLAY,
    SUMMA_COLOR_BLEND_DARKEN,
    SUMMA_COLOR_BLEND_LIGHTEN,
} SummaColorBlendMode;

/* ── Constructors & Conversions ───────────────────────────────────────────── */

SummaColorRgba  summa_color_rgba(double r, double g, double b, double a);
SummaColorRgba  summa_color_from_rgba8(SummaColorRgba8 c);
SummaColorRgba8 summa_color_to_rgba8(SummaColorRgba c);
SummaColorRgba  summa_color_from_u32_rgba(uint32_t rgba);
uint32_t        summa_color_to_u32_rgba(SummaColorRgba c);
SummaColorRgba  summa_color_from_u32_rgb(uint32_t rgb);

SummaColorLinear summa_color_to_linear(SummaColorRgba c);
SummaColorRgba   summa_color_from_linear(SummaColorLinear c);
SummaColorHsl    summa_color_to_hsl(SummaColorRgba c);
SummaColorRgba   summa_color_from_hsl(SummaColorHsl c);
SummaColorHsv    summa_color_to_hsv(SummaColorRgba c);
SummaColorRgba   summa_color_from_hsv(SummaColorHsv c);
SummaColorOklab  summa_color_to_oklab(SummaColorRgba c);
SummaColorRgba   summa_color_from_oklab(SummaColorOklab c);
SummaColorOklch  summa_color_to_oklch(SummaColorRgba c);
SummaColorRgba   summa_color_from_oklch(SummaColorOklch c);

/* ── CSS / Hex Parsing & Formatting ───────────────────────────────────────── */

SummaColorStatus summa_color_parse(const char* str, size_t len, SummaColorRgba* out);
SummaColorStatus summa_color_format_hex(SummaColorRgba c, bool include_alpha, bool uppercase, char* out, size_t cap);
SummaColorStatus summa_color_format_css_rgb(SummaColorRgba c, char* out, size_t cap);
SummaColorStatus summa_color_format_css_hsl(SummaColorRgba c, char* out, size_t cap);

/* ── WCAG 2.1, Mixing, Adjustments & Blending ─────────────────────────────── */

double         summa_color_relative_luminance(SummaColorRgba c);
double         summa_color_contrast_ratio(SummaColorRgba a, SummaColorRgba b);
bool           summa_color_wcag_aa(SummaColorRgba fg, SummaColorRgba bg, bool large_text);
bool           summa_color_wcag_aaa(SummaColorRgba fg, SummaColorRgba bg, bool large_text);
double         summa_color_oklab_distance(SummaColorRgba a, SummaColorRgba b);
SummaColorRgba summa_color_mix_srgb(SummaColorRgba a, SummaColorRgba b, double t);
SummaColorRgba summa_color_mix_oklab(SummaColorRgba a, SummaColorRgba b, double t);
SummaColorRgba summa_color_lighten(SummaColorRgba c, double amount);
SummaColorRgba summa_color_darken(SummaColorRgba c, double amount);
SummaColorRgba summa_color_saturate(SummaColorRgba c, double amount);
SummaColorRgba summa_color_rotate_hue(SummaColorRgba c, double degrees);
SummaColorRgba summa_color_blend(SummaColorRgba src, SummaColorRgba dst, SummaColorBlendMode mode);

#endif /* SUMMA_COLOR_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_COLOR_IMPLEMENTATION
#ifndef SUMMA_COLOR_IMPLEMENTATION_ONCE
#define SUMMA_COLOR_IMPLEMENTATION_ONCE

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr double SUMMA_COLOR__PI       = 3.14159265358979323846;
static constexpr double SUMMA_COLOR__TWO_PI   = 6.28318530717958647692;
static constexpr double SUMMA_COLOR__HALF_PI  = 1.57079632679489661923;
static constexpr double SUMMA_COLOR__LN2      = 0.69314718055994530942;
static constexpr double SUMMA_COLOR__SQRT2    = 1.41421356237309504880;
static constexpr double SUMMA_COLOR__INV_SQRT = 0.70710678118654752440;
static constexpr double SUMMA_COLOR__SQRT3    = 1.73205080756887729353;
static constexpr double SUMMA_COLOR__TAN_PI12 = 0.26794919243112270647;
static constexpr double SUMMA_COLOR__PI_6     = 0.52359877559829887308;

/* ── Pure C23 Math Helpers (no <math.h>) ──────────────────────────────────── */

static bool summa_color__is_finite(double x) {
    return (x == x) && ((x - x) == 0.0);
}

static double summa_color__fabs(double x) {
    return x < 0.0 ? -x : x;
}

static double summa_color__clamp01(double x) {
    if (!summa_color__is_finite(x) || x <= 0.0) {
        return 0.0;
    }
    if (x >= 1.0) {
        return 1.0;
    }
    return x;
}

static double summa_color__wrap_deg(double d) {
    if (!summa_color__is_finite(d)) {
        return 0.0;
    }
    int64_t q = (int64_t)(d / 360.0);
    double  r = d - (double)q * 360.0;
    while (r < 0.0) {
        r += 360.0;
    }
    while (r >= 360.0) {
        r -= 360.0;
    }
    return r;
}

static double summa_color__sqrt(double x) {
    if (!(x > 0.0)) {
        return 0.0;
    }
    double scale = 1.0;
    while (x > 2.0) {
        x *= 0.25;
        scale *= 2.0;
    }
    while (x < 0.5) {
        x *= 4.0;
        scale *= 0.5;
    }
    double g = 0.5 * (x + 1.0);
    for (int i = 0; i < 6; ++i) {
        g = 0.5 * (g + x / g);
    }
    return g * scale;
}

static double summa_color__cbrt(double x) {
    if (x == 0.0 || !summa_color__is_finite(x)) {
        return 0.0;
    }
    bool neg = x < 0.0;
    if (neg) {
        x = -x;
    }
    double scale = 1.0;
    while (x > 1.0) {
        x *= 0.125;
        scale *= 2.0;
    }
    while (x < 0.125) {
        x *= 8.0;
        scale *= 0.5;
    }
    double g = 0.5 + 0.5 * x;
    for (int i = 0; i < 7; ++i) {
        g = (2.0 * g + x / (g * g)) / 3.0;
    }
    double res = g * scale;
    return neg ? -res : res;
}

static double summa_color__ln(double x) {
    if (!(x > 0.0)) {
        return 0.0;
    }
    int64_t k = 0;
    while (x > SUMMA_COLOR__SQRT2) {
        x *= 0.5;
        k += 1;
    }
    while (x < SUMMA_COLOR__INV_SQRT) {
        x *= 2.0;
        k -= 1;
    }
    double t    = (x - 1.0) / (x + 1.0);
    double t2   = t * t;
    double term = t;
    double sum  = term;
    for (int i = 1; i <= 10; ++i) {
        term *= t2;
        sum += term / (double)(2 * i + 1);
    }
    return 2.0 * sum + (double)k * SUMMA_COLOR__LN2;
}

static double summa_color__exp(double x) {
    if (x > 700.0) {
        x = 700.0;
    } else if (x < -700.0) {
        x = -700.0;
    }
    int64_t k    = (int64_t)(x / SUMMA_COLOR__LN2 + (x >= 0.0 ? 0.5 : -0.5));
    double  r    = x - (double)k * SUMMA_COLOR__LN2;
    double  term = 1.0;
    double  poly = 1.0;
    for (int i = 1; i <= 12; ++i) {
        term *= r / (double)i;
        poly += term;
    }
    double   scale = 1.0;
    double   base  = (k >= 0) ? 2.0 : 0.5;
    uint64_t uk    = (k >= 0) ? (uint64_t)k : (uint64_t)(-k);
    while (uk > 0u) {
        if ((uk & 1u) != 0u) {
            scale *= base;
        }
        uk >>= 1u;
        if (uk > 0u) {
            base *= base;
        }
    }
    return poly * scale;
}

static double summa_color__pow(double base, double expo) {
    if (base <= 0.0) {
        return 0.0;
    }
    return summa_color__exp(expo * summa_color__ln(base));
}

static void summa_color__sin_cos(double rad, double* out_s, double* out_c) {
    int64_t turns = (int64_t)(rad / SUMMA_COLOR__TWO_PI + (rad >= 0.0 ? 0.5 : -0.5));
    double  r     = rad - (double)turns * SUMMA_COLOR__TWO_PI;
    int64_t q     = (int64_t)(r / SUMMA_COLOR__HALF_PI + (r >= 0.0 ? 0.5 : -0.5));
    double  t     = r - (double)q * SUMMA_COLOR__HALF_PI;
    double  t2    = t * t;

    double s_term = t;
    double s      = s_term;
    for (int i = 1; i <= 7; ++i) {
        s_term *= -t2 / (double)((2 * i) * (2 * i + 1));
        s += s_term;
    }
    double c_term = 1.0;
    double c      = c_term;
    for (int i = 1; i <= 7; ++i) {
        c_term *= -t2 / (double)((2 * i - 1) * (2 * i));
        c += c_term;
    }

    int quad = (int)(q & 3);
    if (quad == 0) {
        *out_s = s;
        *out_c = c;
    } else if (quad == 1) {
        *out_s = c;
        *out_c = -s;
    } else if (quad == 2) {
        *out_s = -s;
        *out_c = -c;
    } else {
        *out_s = -c;
        *out_c = s;
    }
}

static double summa_color__atan_unit(double u) {
    bool shifted = false;
    if (u > SUMMA_COLOR__TAN_PI12) {
        u       = (u * SUMMA_COLOR__SQRT3 - 1.0) / (SUMMA_COLOR__SQRT3 + u);
        shifted = true;
    }
    double u2   = u * u;
    double term = u;
    double sum  = term;
    for (int i = 1; i <= 11; ++i) {
        term *= -u2;
        sum += term / (double)(2 * i + 1);
    }
    return shifted ? (SUMMA_COLOR__PI_6 + sum) : sum;
}

static double summa_color__atan2(double y, double x) {
    if (x == 0.0) {
        if (y > 0.0) {
            return SUMMA_COLOR__HALF_PI;
        }
        if (y < 0.0) {
            return -SUMMA_COLOR__HALF_PI;
        }
        return 0.0;
    }
    double ay = summa_color__fabs(y);
    double ax = summa_color__fabs(x);
    double ang;
    if (ay <= ax) {
        ang = summa_color__atan_unit(ay / ax);
    } else {
        ang = SUMMA_COLOR__HALF_PI - summa_color__atan_unit(ax / ay);
    }
    if (x < 0.0) {
        ang = SUMMA_COLOR__PI - ang;
    }
    return y < 0.0 ? -ang : ang;
}

static uint8_t summa_color__round_u8(double x) {
    double v = summa_color__clamp01(x) * 255.0 + 0.5;
    if (v >= 255.0) {
        return 255u;
    }
    return (uint8_t)v;
}

static double summa_color__round_i(double x) {
    return (double)(int64_t)(x + (x >= 0.0 ? 0.5 : -0.5));
}

/* ── Status & Constructors ────────────────────────────────────────────────── */

const char* summa_color_status_str(SummaColorStatus status) {
    switch (status) {
    case SUMMA_COLOR_OK:
        return "ok";
    case SUMMA_COLOR_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_COLOR_ERR_SYNTAX:
        return "syntax error";
    case SUMMA_COLOR_ERR_RANGE:
        return "value out of range";
    case SUMMA_COLOR_ERR_CAPACITY:
        return "buffer capacity too small";
    }
    return "unknown error";
}

SummaColorRgba summa_color_rgba(double r, double g, double b, double a) {
    return (SummaColorRgba){
        .r = summa_color__clamp01(r),
        .g = summa_color__clamp01(g),
        .b = summa_color__clamp01(b),
        .a = summa_color__clamp01(a),
    };
}

SummaColorRgba summa_color_from_rgba8(SummaColorRgba8 c) {
    return (SummaColorRgba){
        .r = (double)c.r / 255.0,
        .g = (double)c.g / 255.0,
        .b = (double)c.b / 255.0,
        .a = (double)c.a / 255.0,
    };
}

SummaColorRgba8 summa_color_to_rgba8(SummaColorRgba c) {
    return (SummaColorRgba8){
        .r = summa_color__round_u8(c.r),
        .g = summa_color__round_u8(c.g),
        .b = summa_color__round_u8(c.b),
        .a = summa_color__round_u8(c.a),
    };
}

SummaColorRgba summa_color_from_u32_rgba(uint32_t rgba) {
    return summa_color_from_rgba8((SummaColorRgba8){
        .r = (uint8_t)((rgba >> 24u) & 0xffu),
        .g = (uint8_t)((rgba >> 16u) & 0xffu),
        .b = (uint8_t)((rgba >> 8u) & 0xffu),
        .a = (uint8_t)(rgba & 0xffu),
    });
}

uint32_t summa_color_to_u32_rgba(SummaColorRgba c) {
    SummaColorRgba8 q = summa_color_to_rgba8(c);
    return ((uint32_t)q.r << 24u) | ((uint32_t)q.g << 16u) | ((uint32_t)q.b << 8u) | (uint32_t)q.a;
}

SummaColorRgba summa_color_from_u32_rgb(uint32_t rgb) {
    return summa_color_from_u32_rgba((rgb << 8u) | 0xffu);
}

/* ── Color Space Conversions ──────────────────────────────────────────────── */

static double summa_color__srgb_to_lin(double c) {
    c = summa_color__clamp01(c);
    return (c <= 0.04045) ? (c / 12.92) : summa_color__pow((c + 0.055) / 1.055, 2.4);
}

static double summa_color__lin_to_srgb(double c) {
    c = summa_color__clamp01(c);
    return (c <= 0.0031308) ? (12.92 * c) : (1.055 * summa_color__pow(c, 1.0 / 2.4) - 0.055);
}

SummaColorLinear summa_color_to_linear(SummaColorRgba c) {
    return (SummaColorLinear){
        .r = summa_color__srgb_to_lin(c.r),
        .g = summa_color__srgb_to_lin(c.g),
        .b = summa_color__srgb_to_lin(c.b),
        .a = summa_color__clamp01(c.a),
    };
}

SummaColorRgba summa_color_from_linear(SummaColorLinear c) {
    return (SummaColorRgba){
        .r = summa_color__lin_to_srgb(c.r),
        .g = summa_color__lin_to_srgb(c.g),
        .b = summa_color__lin_to_srgb(c.b),
        .a = summa_color__clamp01(c.a),
    };
}

SummaColorHsl summa_color_to_hsl(SummaColorRgba c) {
    double r = summa_color__clamp01(c.r);
    double g = summa_color__clamp01(c.g);
    double b = summa_color__clamp01(c.b);

    double mx = r > g ? r : g;
    if (b > mx) {
        mx = b;
    }
    double mn = r < g ? r : g;
    if (b < mn) {
        mn = b;
    }
    double d = mx - mn;
    double l = 0.5 * (mx + mn);
    double h = 0.0;
    double s = 0.0;
    if (d > 0.0) {
        s = d / (1.0 - summa_color__fabs(2.0 * l - 1.0));
        if (mx == r) {
            h = 60.0 * ((g - b) / d);
        } else if (mx == g) {
            h = 60.0 * ((b - r) / d + 2.0);
        } else {
            h = 60.0 * ((r - g) / d + 4.0);
        }
        h = summa_color__wrap_deg(h);
    }
    return (SummaColorHsl){
        .h = h, .s = summa_color__clamp01(s), .l = summa_color__clamp01(l), .a = summa_color__clamp01(c.a)};
}

static double summa_color__hue_chan(double h_deg, double l, double a) {
    double k = summa_color__wrap_deg(h_deg) / 30.0;
    double x = k - 3.0;
    if (x > 9.0 - k) {
        x = 9.0 - k;
    }
    if (x > 1.0) {
        x = 1.0;
    }
    if (x < -1.0) {
        x = -1.0;
    }
    return l - a * x;
}

SummaColorRgba summa_color_from_hsl(SummaColorHsl c) {
    double h = summa_color__wrap_deg(c.h);
    double s = summa_color__clamp01(c.s);
    double l = summa_color__clamp01(c.l);
    double a = s * (l < 0.5 ? l : (1.0 - l));
    return summa_color_rgba(summa_color__hue_chan(h, l, a),
                            summa_color__hue_chan(h + 240.0, l, a),
                            summa_color__hue_chan(h + 120.0, l, a),
                            c.a);
}

SummaColorHsv summa_color_to_hsv(SummaColorRgba c) {
    double r = summa_color__clamp01(c.r);
    double g = summa_color__clamp01(c.g);
    double b = summa_color__clamp01(c.b);

    double mx = r > g ? r : g;
    if (b > mx) {
        mx = b;
    }
    double mn = r < g ? r : g;
    if (b < mn) {
        mn = b;
    }
    double d = mx - mn;
    double h = 0.0;
    double s = mx > 0.0 ? (d / mx) : 0.0;
    if (d > 0.0) {
        if (mx == r) {
            h = 60.0 * ((g - b) / d);
        } else if (mx == g) {
            h = 60.0 * ((b - r) / d + 2.0);
        } else {
            h = 60.0 * ((r - g) / d + 4.0);
        }
        h = summa_color__wrap_deg(h);
    }
    return (SummaColorHsv){.h = h, .s = s, .v = mx, .a = summa_color__clamp01(c.a)};
}

SummaColorRgba summa_color_from_hsv(SummaColorHsv c) {
    double h = summa_color__wrap_deg(c.h) / 60.0;
    double s = summa_color__clamp01(c.s);
    double v = summa_color__clamp01(c.v);
    int    i = (int)h;
    double f = h - (double)i;
    double p = v * (1.0 - s);
    double q = v * (1.0 - s * f);
    double t = v * (1.0 - s * (1.0 - f));
    switch (i % 6) {
    case 0:
        return summa_color_rgba(v, t, p, c.a);
    case 1:
        return summa_color_rgba(q, v, p, c.a);
    case 2:
        return summa_color_rgba(p, v, t, c.a);
    case 3:
        return summa_color_rgba(p, q, v, c.a);
    case 4:
        return summa_color_rgba(t, p, v, c.a);
    default:
        return summa_color_rgba(v, p, q, c.a);
    }
}

SummaColorOklab summa_color_to_oklab(SummaColorRgba c) {
    SummaColorLinear lin = summa_color_to_linear(c);
    double           l   = 0.4122214708 * lin.r + 0.5363325363 * lin.g + 0.0514459929 * lin.b;
    double           m   = 0.2119034982 * lin.r + 0.6806995451 * lin.g + 0.1073969566 * lin.b;
    double           s   = 0.0883024619 * lin.r + 0.2817188376 * lin.g + 0.6299787005 * lin.b;

    double l_ = summa_color__cbrt(l);
    double m_ = summa_color__cbrt(m);
    double s_ = summa_color__cbrt(s);
    return (SummaColorOklab){
        .L     = 0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_,
        .a     = 1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_,
        .b     = 0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_,
        .alpha = lin.a,
    };
}

SummaColorRgba summa_color_from_oklab(SummaColorOklab c) {
    double l_ = c.L + 0.3963377774 * c.a + 0.2158037573 * c.b;
    double m_ = c.L - 0.1055613458 * c.a - 0.0638541728 * c.b;
    double s_ = c.L - 0.0894841775 * c.a - 1.2914855480 * c.b;
    double l  = l_ * l_ * l_;
    double m  = m_ * m_ * m_;
    double s  = s_ * s_ * s_;
    return summa_color_from_linear((SummaColorLinear){
        .r = +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
        .g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
        .b = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
        .a = c.alpha,
    });
}

SummaColorOklch summa_color_to_oklch(SummaColorRgba c) {
    SummaColorOklab lab = summa_color_to_oklab(c);
    double          ch  = summa_color__sqrt(lab.a * lab.a + lab.b * lab.b);
    double h = (ch < 1e-7) ? 0.0 : summa_color__wrap_deg(summa_color__atan2(lab.b, lab.a) * (180.0 / SUMMA_COLOR__PI));
    return (SummaColorOklch){.L = lab.L, .C = ch, .h = h, .alpha = lab.alpha};
}

SummaColorRgba summa_color_from_oklch(SummaColorOklch c) {
    double rad = summa_color__wrap_deg(c.h) * (SUMMA_COLOR__PI / 180.0);
    double s = 0.0, co = 0.0;
    summa_color__sin_cos(rad, &s, &co);
    return summa_color_from_oklab((SummaColorOklab){.L = c.L, .a = c.C * co, .b = c.C * s, .alpha = c.alpha});
}

/* ── CSS / Hex Parser & Formatters ────────────────────────────────────────── */

static int summa_color__hex_val(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return (int)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (int)(c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (int)(c - 'A');
    }
    return -1;
}

static unsigned char summa_color__lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool summa_color__ci_eq_n(const char* a, size_t alen, const char* b) {
    size_t blen = strlen(b);
    if (alen != blen) {
        return false;
    }
    for (size_t i = 0u; i < alen; ++i) {
        if (summa_color__lower((unsigned char)a[i]) != summa_color__lower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_color__is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool summa_color__parse_num(const char** pp, const char* end, double* out, bool* out_pct) {
    const char* p = *pp;
    while (p < end && summa_color__is_ws(*p)) {
        p += 1;
    }
    if (p >= end) {
        return false;
    }
    size_t rem = (size_t)(end - p);
    char   tmp[64];
    if (rem >= sizeof(tmp)) {
        rem = sizeof(tmp) - 1u;
    }
    memcpy(tmp, p, rem);
    tmp[rem]    = '\0';
    errno       = 0;
    char*  endp = nullptr;
    double v    = strtod(tmp, &endp);
    if (errno == ERANGE || endp == tmp || !summa_color__is_finite(v)) {
        return false;
    }
    p += (size_t)(endp - tmp);
    bool pct = false;
    if (p < end && *p == '%') {
        pct = true;
        p += 1;
    }
    *pp  = p;
    *out = v;
    if (out_pct) {
        *out_pct = pct;
    }
    return true;
}

static bool summa_color__skip_sep(const char** pp, const char* end, bool* out_slash) {
    const char* p = *pp;
    while (p < end && summa_color__is_ws(*p)) {
        p += 1;
    }
    if (out_slash) {
        *out_slash = false;
    }
    if (p < end && *p == ',') {
        p += 1;
    } else if (p < end && *p == '/') {
        if (out_slash) {
            *out_slash = true;
        }
        p += 1;
    }
    *pp = p;
    return true;
}

typedef struct SummaColorNamed {
    const char* name;
    uint32_t    rgba;
} SummaColorNamed;

static const SummaColorNamed SUMMA_COLOR__NAMED[] = {
    {"black", 0x000000ffu},     {"white", 0xffffffffu},         {"red", 0xff0000ffu},
    {"green", 0x008000ffu},     {"lime", 0x00ff00ffu},          {"blue", 0x0000ffffu},
    {"yellow", 0xffff00ffu},    {"cyan", 0x00ffffffu},          {"aqua", 0x00ffffffu},
    {"magenta", 0xff00ffffu},   {"fuchsia", 0xff00ffffu},       {"silver", 0xc0c0c0ffu},
    {"gray", 0x808080ffu},      {"grey", 0x808080ffu},          {"maroon", 0x800000ffu},
    {"olive", 0x808000ffu},     {"purple", 0x800080ffu},        {"teal", 0x008080ffu},
    {"navy", 0x000080ffu},      {"orange", 0xffa500ffu},        {"coral", 0xff7f50ffu},
    {"salmon", 0xfa8072ffu},    {"gold", 0xffd700ffu},          {"indigo", 0x4b0082ffu},
    {"violet", 0xee82eeffu},    {"pink", 0xffc0cbffu},          {"brown", 0xa52a2affu},
    {"crimson", 0xdc143cffu},   {"skyblue", 0x87ceebffu},       {"royalblue", 0x4169e1ffu},
    {"slategray", 0x708090ffu}, {"rebeccapurple", 0x663399ffu}, {"transparent", 0x00000000u},
};

SummaColorStatus summa_color_parse(const char* str, size_t len, SummaColorRgba* out) {
    if (!out || (!str && len > 0u)) {
        return SUMMA_COLOR_ERR_INVALID_ARG;
    }
    const char* s   = str ? str : "";
    const char* end = s + len;
    while (s < end && summa_color__is_ws(*s)) {
        s += 1;
    }
    while (end > s && summa_color__is_ws(*(end - 1))) {
        end -= 1;
    }
    size_t tlen = (size_t)(end - s);
    if (tlen == 0u) {
        return SUMMA_COLOR_ERR_SYNTAX;
    }

    if (s[0] == '#') {
        const char* h  = s + 1;
        size_t      hl = tlen - 1u;
        if (hl != 3u && hl != 4u && hl != 6u && hl != 8u) {
            return SUMMA_COLOR_ERR_SYNTAX;
        }
        int d[8] = {0};
        for (size_t i = 0u; i < hl; ++i) {
            d[i] = summa_color__hex_val((unsigned char)h[i]);
            if (d[i] < 0) {
                return SUMMA_COLOR_ERR_SYNTAX;
            }
        }
        if (hl == 3u || hl == 4u) {
            *out = summa_color_from_rgba8((SummaColorRgba8){
                .r = (uint8_t)(d[0] * 17),
                .g = (uint8_t)(d[1] * 17),
                .b = (uint8_t)(d[2] * 17),
                .a = (hl == 4u) ? (uint8_t)(d[3] * 17) : 255u,
            });
        } else {
            *out = summa_color_from_rgba8((SummaColorRgba8){
                .r = (uint8_t)((d[0] << 4) | d[1]),
                .g = (uint8_t)((d[2] << 4) | d[3]),
                .b = (uint8_t)((d[4] << 4) | d[5]),
                .a = (hl == 8u) ? (uint8_t)((d[6] << 4) | d[7]) : 255u,
            });
        }
        return SUMMA_COLOR_OK;
    }

    const char* lp = (const char*)memchr(s, '(', tlen);
    if (lp && *(end - 1) == ')') {
        size_t      fnlen  = (size_t)(lp - s);
        const char* p      = lp + 1;
        const char* pend   = end - 1;
        bool        is_rgb = summa_color__ci_eq_n(s, fnlen, "rgb") || summa_color__ci_eq_n(s, fnlen, "rgba");
        bool        is_hsl = summa_color__ci_eq_n(s, fnlen, "hsl") || summa_color__ci_eq_n(s, fnlen, "hsla");
        if (!is_rgb && !is_hsl) {
            return SUMMA_COLOR_ERR_SYNTAX;
        }
        if (is_rgb) {
            double r, g, b, a = 1.0;
            bool   rp = false, gp = false, bp = false, ap = false;
            if (!summa_color__parse_num(&p, pend, &r, &rp) || !summa_color__skip_sep(&p, pend, nullptr) ||
                !summa_color__parse_num(&p, pend, &g, &gp) || !summa_color__skip_sep(&p, pend, nullptr) ||
                !summa_color__parse_num(&p, pend, &b, &bp)) {
                return SUMMA_COLOR_ERR_SYNTAX;
            }
            while (p < pend && summa_color__is_ws(*p)) {
                p += 1;
            }
            if (p < pend) {
                summa_color__skip_sep(&p, pend, nullptr);
                if (!summa_color__parse_num(&p, pend, &a, &ap)) {
                    return SUMMA_COLOR_ERR_SYNTAX;
                }
                if (ap) {
                    a /= 100.0;
                }
            }
            while (p < pend && summa_color__is_ws(*p)) {
                p += 1;
            }
            if (p != pend) {
                return SUMMA_COLOR_ERR_SYNTAX;
            }
            *out = summa_color_rgba(
                rp ? r / 100.0 : r / 255.0, gp ? g / 100.0 : g / 255.0, bp ? b / 100.0 : b / 255.0, a);
            return SUMMA_COLOR_OK;
        }
        double h, sat, lit, a = 1.0;
        bool   hp = false, sp = false, lp_pct = false, ap = false;
        if (!summa_color__parse_num(&p, pend, &h, &hp)) {
            return SUMMA_COLOR_ERR_SYNTAX;
        }
        if (p + 3 <= pend && summa_color__ci_eq_n(p, 3u, "deg")) {
            p += 3;
        } else if (p + 3 <= pend && summa_color__ci_eq_n(p, 3u, "rad")) {
            h *= (180.0 / SUMMA_COLOR__PI);
            p += 3;
        } else if (p + 4 <= pend && summa_color__ci_eq_n(p, 4u, "turn")) {
            h *= 360.0;
            p += 4;
        } else if (p + 4 <= pend && summa_color__ci_eq_n(p, 4u, "grad")) {
            h *= 0.9;
            p += 4;
        }
        if (!summa_color__skip_sep(&p, pend, nullptr) || !summa_color__parse_num(&p, pend, &sat, &sp) ||
            !summa_color__skip_sep(&p, pend, nullptr) || !summa_color__parse_num(&p, pend, &lit, &lp_pct) || !sp ||
            !lp_pct) {
            return SUMMA_COLOR_ERR_SYNTAX;
        }
        while (p < pend && summa_color__is_ws(*p)) {
            p += 1;
        }
        if (p < pend) {
            summa_color__skip_sep(&p, pend, nullptr);
            if (!summa_color__parse_num(&p, pend, &a, &ap)) {
                return SUMMA_COLOR_ERR_SYNTAX;
            }
            if (ap) {
                a /= 100.0;
            }
        }
        while (p < pend && summa_color__is_ws(*p)) {
            p += 1;
        }
        if (p != pend) {
            return SUMMA_COLOR_ERR_SYNTAX;
        }
        *out = summa_color_from_hsl((SummaColorHsl){.h = h, .s = sat / 100.0, .l = lit / 100.0, .a = a});
        return SUMMA_COLOR_OK;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_COLOR__NAMED) / sizeof(SUMMA_COLOR__NAMED[0]); ++i) {
        if (summa_color__ci_eq_n(s, tlen, SUMMA_COLOR__NAMED[i].name)) {
            *out = summa_color_from_u32_rgba(SUMMA_COLOR__NAMED[i].rgba);
            return SUMMA_COLOR_OK;
        }
    }
    return SUMMA_COLOR_ERR_SYNTAX;
}

SummaColorStatus summa_color_format_hex(SummaColorRgba c, bool include_alpha, bool uppercase, char* out, size_t cap) {
    if (!out) {
        return SUMMA_COLOR_ERR_INVALID_ARG;
    }
    SummaColorRgba8 q   = summa_color_to_rgba8(c);
    int             n   = 0;
    const char*     fmt = include_alpha ? (uppercase ? "#%02X%02X%02X%02X" : "#%02x%02x%02x%02x")
                                        : (uppercase ? "#%02X%02X%02X" : "#%02x%02x%02x");
    if (include_alpha) {
        n = snprintf(out, cap, fmt, (unsigned)q.r, (unsigned)q.g, (unsigned)q.b, (unsigned)q.a);
    } else {
        n = snprintf(out, cap, fmt, (unsigned)q.r, (unsigned)q.g, (unsigned)q.b);
    }
    return (n > 0 && (size_t)n < cap) ? SUMMA_COLOR_OK : SUMMA_COLOR_ERR_CAPACITY;
}

SummaColorStatus summa_color_format_css_rgb(SummaColorRgba c, char* out, size_t cap) {
    if (!out) {
        return SUMMA_COLOR_ERR_INVALID_ARG;
    }
    SummaColorRgba8 q = summa_color_to_rgba8(c);
    int n = (q.a == 255u) ? snprintf(out, cap, "rgb(%u, %u, %u)", (unsigned)q.r, (unsigned)q.g, (unsigned)q.b)
                          : snprintf(out,
                                     cap,
                                     "rgba(%u, %u, %u, %.3f)",
                                     (unsigned)q.r,
                                     (unsigned)q.g,
                                     (unsigned)q.b,
                                     summa_color__clamp01(c.a));
    return (n > 0 && (size_t)n < cap) ? SUMMA_COLOR_OK : SUMMA_COLOR_ERR_CAPACITY;
}

SummaColorStatus summa_color_format_css_hsl(SummaColorRgba c, char* out, size_t cap) {
    if (!out) {
        return SUMMA_COLOR_ERR_INVALID_ARG;
    }
    SummaColorHsl h = summa_color_to_hsl(c);
    int           n = (summa_color__clamp01(c.a) >= 0.9995) ? snprintf(out,
                                                                       cap,
                                                                       "hsl(%.0f, %.0f%%, %.0f%%)",
                                                                       summa_color__round_i(h.h),
                                                                       summa_color__round_i(h.s * 100.0),
                                                                       summa_color__round_i(h.l * 100.0))
                                                            : snprintf(out,
                                                                       cap,
                                                                       "hsla(%.0f, %.0f%%, %.0f%%, %.3f)",
                                                                       summa_color__round_i(h.h),
                                                                       summa_color__round_i(h.s * 100.0),
                                                                       summa_color__round_i(h.l * 100.0),
                                                                       summa_color__clamp01(c.a));
    return (n > 0 && (size_t)n < cap) ? SUMMA_COLOR_OK : SUMMA_COLOR_ERR_CAPACITY;
}

/* ── WCAG 2.1, Mixing, Adjustments & Blending ─────────────────────────────── */

double summa_color_relative_luminance(SummaColorRgba c) {
    SummaColorLinear lin = summa_color_to_linear(c);
    return 0.2126 * lin.r + 0.7152 * lin.g + 0.0722 * lin.b;
}

double summa_color_contrast_ratio(SummaColorRgba a, SummaColorRgba b) {
    double la = summa_color_relative_luminance(a);
    double lb = summa_color_relative_luminance(b);
    double hi = la > lb ? la : lb;
    double lo = la < lb ? la : lb;
    return (hi + 0.05) / (lo + 0.05);
}

bool summa_color_wcag_aa(SummaColorRgba fg, SummaColorRgba bg, bool large_text) {
    return summa_color_contrast_ratio(fg, bg) >= (large_text ? 3.0 : 4.5);
}

bool summa_color_wcag_aaa(SummaColorRgba fg, SummaColorRgba bg, bool large_text) {
    return summa_color_contrast_ratio(fg, bg) >= (large_text ? 4.5 : 7.0);
}

double summa_color_oklab_distance(SummaColorRgba a, SummaColorRgba b) {
    SummaColorOklab la = summa_color_to_oklab(a);
    SummaColorOklab lb = summa_color_to_oklab(b);
    double          dL = la.L - lb.L;
    double          da = la.a - lb.a;
    double          db = la.b - lb.b;
    return summa_color__sqrt(dL * dL + da * da + db * db);
}

SummaColorRgba summa_color_mix_srgb(SummaColorRgba a, SummaColorRgba b, double t) {
    t = summa_color__clamp01(t);
    return summa_color_rgba(
        a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

SummaColorRgba summa_color_mix_oklab(SummaColorRgba a, SummaColorRgba b, double t) {
    t                  = summa_color__clamp01(t);
    SummaColorOklab la = summa_color_to_oklab(a);
    SummaColorOklab lb = summa_color_to_oklab(b);
    return summa_color_from_oklab((SummaColorOklab){
        .L     = la.L + (lb.L - la.L) * t,
        .a     = la.a + (lb.a - la.a) * t,
        .b     = la.b + (lb.b - la.b) * t,
        .alpha = la.alpha + (lb.alpha - la.alpha) * t,
    });
}

SummaColorRgba summa_color_lighten(SummaColorRgba c, double amount) {
    SummaColorHsl h = summa_color_to_hsl(c);
    h.l             = summa_color__clamp01(h.l + amount);
    return summa_color_from_hsl(h);
}

SummaColorRgba summa_color_darken(SummaColorRgba c, double amount) {
    return summa_color_lighten(c, -amount);
}

SummaColorRgba summa_color_saturate(SummaColorRgba c, double amount) {
    SummaColorHsl h = summa_color_to_hsl(c);
    h.s             = summa_color__clamp01(h.s + amount);
    return summa_color_from_hsl(h);
}

SummaColorRgba summa_color_rotate_hue(SummaColorRgba c, double degrees) {
    SummaColorHsl h = summa_color_to_hsl(c);
    h.h             = summa_color__wrap_deg(h.h + degrees);
    return summa_color_from_hsl(h);
}

static double summa_color__blend_chan(double cb, double cs, SummaColorBlendMode mode) {
    switch (mode) {
    case SUMMA_COLOR_BLEND_NORMAL:
        return cs;
    case SUMMA_COLOR_BLEND_MULTIPLY:
        return cb * cs;
    case SUMMA_COLOR_BLEND_SCREEN:
        return cb + cs - cb * cs;
    case SUMMA_COLOR_BLEND_OVERLAY:
        return (cb <= 0.5) ? (2.0 * cb * cs) : (1.0 - 2.0 * (1.0 - cb) * (1.0 - cs));
    case SUMMA_COLOR_BLEND_DARKEN:
        return cb < cs ? cb : cs;
    case SUMMA_COLOR_BLEND_LIGHTEN:
        return cb > cs ? cb : cs;
    }
    return cs;
}

SummaColorRgba summa_color_blend(SummaColorRgba src, SummaColorRgba dst, SummaColorBlendMode mode) {
    double as = summa_color__clamp01(src.a);
    double ab = summa_color__clamp01(dst.a);
    double ao = as + ab * (1.0 - as);
    if (ao <= 0.0) {
        return (SummaColorRgba){0};
    }
    double sr = summa_color__clamp01(src.r), sg = summa_color__clamp01(src.g), sb = summa_color__clamp01(src.b);
    double dr = summa_color__clamp01(dst.r), dg = summa_color__clamp01(dst.g), db = summa_color__clamp01(dst.b);
    double r = ((1.0 - ab) * as * sr + (1.0 - as) * ab * dr + as * ab * summa_color__blend_chan(dr, sr, mode)) / ao;
    double g = ((1.0 - ab) * as * sg + (1.0 - as) * ab * dg + as * ab * summa_color__blend_chan(dg, sg, mode)) / ao;
    double b = ((1.0 - ab) * as * sb + (1.0 - as) * ab * db + as * ab * summa_color__blend_chan(db, sb, mode)) / ao;
    return summa_color_rgba(r, g, b, ao);
}

#endif /* SUMMA_COLOR_IMPLEMENTATION_ONCE */
#endif /* SUMMA_COLOR_IMPLEMENTATION */
