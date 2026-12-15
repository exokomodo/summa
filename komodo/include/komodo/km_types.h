#ifndef KOMODO_KM_TYPES_H
#define KOMODO_KM_TYPES_H

/*
 * komodo/km_types.h — core value types, deterministic RNG, and input state.
 */

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    float x;
    float y;
} KmVec2;

typedef struct {
    float x;
    float y;
    float z;
} KmVec3;

typedef struct {
    float x;
    float y;
    float z;
    float w;
} KmVec4;

typedef struct {
    float x;
    float y;
    float w;
    float h;
} KmRect;

typedef struct {
    int x;
    int y;
    int w;
    int h;
} KmIntRect;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} KmColor;

enum {
    KM_MOUSE_LEFT         = 0,
    KM_MOUSE_MIDDLE       = 1,
    KM_MOUSE_RIGHT        = 2,
    KM_MOUSE_BUTTON_COUNT = 5,

    KM_MOD_SHIFT = 1u << 0,
    KM_MOD_CTRL  = 1u << 1,
    KM_MOD_ALT   = 1u << 2,
    KM_MOD_GUI   = 1u << 3,

    KM_KEY_BACKSPACE = 8,
    KM_KEY_TAB       = 9,
    KM_KEY_ENTER     = 13,
    KM_KEY_ESCAPE    = 27,
    KM_KEY_DELETE    = 127,

    KM_KEY_LEFT  = 128,
    KM_KEY_RIGHT = 129,
    KM_KEY_UP    = 130,
    KM_KEY_DOWN  = 131,
    KM_KEY_HOME  = 132,
    KM_KEY_END   = 133,
    KM_KEY_PGUP  = 134,
    KM_KEY_PGDN  = 135,
    KM_KEY_F1    = 136,
    KM_KEY_F2    = 137,
    KM_KEY_F3    = 138,
    KM_KEY_F4    = 139,
    KM_KEY_F5    = 140,
    KM_KEY_F6    = 141,
    KM_KEY_F7    = 142,
    KM_KEY_F8    = 143,
    KM_KEY_F9    = 144,
    KM_KEY_F10   = 145,
    KM_KEY_F11   = 146,
    KM_KEY_F12   = 147,
    KM_KEY_COUNT = 256,

    KM_INPUT_TEXT_CAP = 64,
};

typedef struct {
    uint64_t state;
} KmRng;

typedef struct {
    float    mouse_x;
    float    mouse_y;
    float    mouse_dx;
    float    mouse_dy;
    float    scroll_y;
    bool     mouse_down[KM_MOUSE_BUTTON_COUNT];
    bool     mouse_pressed[KM_MOUSE_BUTTON_COUNT];
    bool     mouse_released[KM_MOUSE_BUTTON_COUNT];
    uint8_t  mouse_clicks[KM_MOUSE_BUTTON_COUNT];
    uint32_t mods;
    bool     keys_down[KM_KEY_COUNT];
    bool     keys_pressed[KM_KEY_COUNT];
    bool     keys_released[KM_KEY_COUNT];
    char     text_input[KM_INPUT_TEXT_CAP];
    size_t   text_len;
} KmInputState;

inline static KmColor km_color_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (KmColor){r, g, b, a};
}

inline static KmColor km_color_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (KmColor){r, g, b, 255};
}

inline static uint8_t km_clamp_u8_float(float v) {
    if (v <= 0.0f)
        return 0;
    if (v >= 255.0f)
        return 255;
    return (uint8_t)(v + 0.5f);
}

inline static KmColor km_color_lerp(KmColor a, KmColor b, float t) {
    if (t < 0.0f)
        t = 0.0f;
    if (t > 1.0f)
        t = 1.0f;
    return (KmColor){
        km_clamp_u8_float((float)a.r + ((float)b.r - (float)a.r) * t),
        km_clamp_u8_float((float)a.g + ((float)b.g - (float)a.g) * t),
        km_clamp_u8_float((float)a.b + ((float)b.b - (float)a.b) * t),
        km_clamp_u8_float((float)a.a + ((float)b.a - (float)a.a) * t),
    };
}

inline static bool km_rect_contains(KmRect r, float x, float y) {
    return x >= r.x && x < (r.x + r.w) && y >= r.y && y < (r.y + r.h);
}

inline static KmRect km_rect_intersect(KmRect a, KmRect b) {
    float x0 = a.x > b.x ? a.x : b.x;
    float y0 = a.y > b.y ? a.y : b.y;
    float x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    float y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    if (x1 <= x0 || y1 <= y0)
        return (KmRect){x0, y0, 0.0f, 0.0f};
    return (KmRect){x0, y0, x1 - x0, y1 - y0};
}

inline static KmRng km_rng_seed(uint64_t seed) {
    uint64_t z = seed + 0x9e3779b97f4a7c15ULL;
    z          = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z          = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z ^= (z >> 31);
    if (z == 0)
        z = 0x9e3779b97f4a7c15ULL;
    return (KmRng){.state = z};
}

inline static uint32_t km_rng_u32(KmRng* rng) {
    uint64_t x = rng->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng->state = x;
    return (uint32_t)((x * 0x2545f4914f6cdd1dULL) >> 32);
}

inline static float km_rng_f32(KmRng* rng) {
    return (float)(km_rng_u32(rng) >> 8) * (1.0f / 16777216.0f);
}

inline static float km_rng_range(KmRng* rng, float lo, float hi) {
    return lo + (hi - lo) * km_rng_f32(rng);
}

inline static void km_input_begin_frame(KmInputState* in) {
    in->mouse_dx = 0.0f;
    in->mouse_dy = 0.0f;
    in->scroll_y = 0.0f;
    memset(in->mouse_pressed, 0, sizeof(in->mouse_pressed));
    memset(in->mouse_released, 0, sizeof(in->mouse_released));
    memset(in->mouse_clicks, 0, sizeof(in->mouse_clicks));
    memset(in->keys_pressed, 0, sizeof(in->keys_pressed));
    memset(in->keys_released, 0, sizeof(in->keys_released));
    in->text_len      = 0;
    in->text_input[0] = '\0';
}

inline static void km_input_push_text(KmInputState* in, const char* s) {
    if (!s)
        return;
    while (*s && in->text_len + 1 < KM_INPUT_TEXT_CAP) {
        in->text_input[in->text_len++] = *s++;
    }
    in->text_input[in->text_len] = '\0';
}

#endif /* KOMODO_KM_TYPES_H */
