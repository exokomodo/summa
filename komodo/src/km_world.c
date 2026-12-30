#include "km_world.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    KM_WORLD_MAX_SIDE = 32768,
    KM_ENTITY_FIELDS  = 7,
    KM_PALETTE_BYTES  = 256 * 4,
    KM_PATCH_BLOCK    = 64,
};

typedef SummaSchemeValue Value;

static bool km_num(const SummaList args, size_t i, double* out) {
    return i < args->length && summa_scheme_number_to_double(&args->value[i], out) && isfinite(*out);
}

static bool km_int(const SummaList args, size_t i, int64_t lo, int64_t hi, int64_t* out) {
    return i < args->length && summa_scheme_number_to_i64(&args->value[i], out) && *out >= lo && *out <= hi;
}

static SummaSchemeBytevectorData km_bytes(const SummaList args, size_t i, size_t length) {
    const Value* const v = i < args->length ? &args->value[i] : nullptr;
    return v && v->type == SummaSchemeBytevectorType && v->value.bytevector.value->length == length
               ? v->value.bytevector.value
               : nullptr;
}

/* A width and height at `i`. */
static bool km_size(const SummaList args, size_t i, int64_t* w, int64_t* h) {
    return km_int(args, i, 1, KM_WORLD_MAX_SIDE, w) && km_int(args, i + 1u, 1, KM_WORLD_MAX_SIDE, h);
}

/* ── Rows ─────────────────────────────────────────────────────────────────── */

/* summa_make_error keeps the pointer, so the message must outlive the call that made it. */
static _Thread_local char KM_WORLD_ERR[256];

/* One character of a row is one cell: byte n is the character U+00nn. */
static SummaSchemeError km_rows_to_layer(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    int64_t w = 0;
    int64_t h = 0;
    if (args->length != 3u || !km_size(args, 1u, &w, &h))
        return summa_make_error("a world's width and height must be integers from 1 to 32768");
    size_t count = 0u;
    if (!summa_scheme_is_proper_list(&args->value[0], &count) || count != (size_t)h) {
        snprintf(KM_WORLD_ERR, sizeof(KM_WORLD_ERR), "expected %lld rows, got %zu", (long long)h, count);
        return summa_make_error(KM_WORLD_ERR);
    }
    const SummaSchemeBytevectorData cells = summa_scheme_bytevector_make((size_t)w * (size_t)h, 0u);
    const Value*                    row   = &args->value[0];
    for (int64_t y = 0; y < h; ++y, row = &row->value.pair->cdr) {
        const Value* const text = &row->value.pair->car;
        const char*        why  = "is not a string";
        size_t             n    = 0u;
        if (text->type == SummaSchemeStringType) {
            const uint8_t* const s   = (const uint8_t*)text->value.string.value->value;
            const size_t         len = text->value.string.value->length;
            uint8_t* const       to  = cells->data + (size_t)y * (size_t)w;
            why                      = nullptr;
            for (size_t i = 0u; i < len && !why; ++n) {
                const bool two = (s[i] == 0xC2u || s[i] == 0xC3u) && i + 1u < len && (s[i + 1u] & 0xC0u) == 0x80u;
                if (s[i] >= 0x80u && !two)
                    why = "has a character above U+00FF";
                else if (n < (size_t)w)
                    to[n] = two ? (uint8_t)((s[i] & 3u) << 6u | (s[i + 1u] & 0x3Fu)) : s[i];
                i += two ? 2u : 1u;
            }
        }
        if (why || n != (size_t)w) {
            summa_scheme_bytevector_release(cells);
            if (why)
                snprintf(KM_WORLD_ERR, sizeof(KM_WORLD_ERR), "row %lld %s", (long long)y, why);
            else
                snprintf(KM_WORLD_ERR,
                         sizeof(KM_WORLD_ERR),
                         "row %lld has %zu cells, expected %lld",
                         (long long)y,
                         n,
                         (long long)w);
            return summa_make_error(KM_WORLD_ERR);
        }
    }
    *out = summa_make_scheme_bytevector(cells);
    return summa_success();
}

static SummaSchemeError km_layer_to_rows(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    int64_t w = 0;
    int64_t h = 0;
    if (args->length != 3u || !km_size(args, 1u, &w, &h) || !km_bytes(args, 0u, (size_t)w * (size_t)h))
        return summa_make_error("%layer->rows expects (cells w h)");
    const uint8_t* const cells = args->value[0].value.bytevector.value->data;
    char* const          text  = malloc((size_t)w * 2u);
    if (!text)
        return summa_make_error("out of memory");
    Value rows = summa_make_scheme_null();
    for (int64_t y = h - 1; y >= 0; --y) {
        const uint8_t* const row = cells + (size_t)y * (size_t)w;
        size_t               n   = 0u;
        for (int64_t x = 0; x < w; ++x) {
            if (row[x] >= 0x80u)
                text[n++] = (char)(0xC0u | row[x] >> 6u);
            text[n++] = (char)(row[x] >= 0x80u ? 0x80u | (row[x] & 0x3Fu) : row[x]);
        }
        const Value str = {.type         = SummaSchemeStringType,
                           .value.string = {.value = summa_scheme_string_make_n(text, n)}};
        rows            = summa_scheme_pair_make(str, rows);
    }
    free(text);
    *out = rows;
    return summa_success();
}

/* ── Terrain edits ────────────────────────────────────────────────────────── */

static void km_span_add(double span[2], double x) {
    span[0] = fmin(span[0], x);
    span[1] = fmax(span[1], x);
}

/* The part of the horizontal line at `y` within `r` of the segment from a to b. Empty when span[0] > span[1]. */
static void km_capsule_span(const double a[2], const double b[2], double r, double y, double span[2]) {
    span[0]                   = INFINITY;
    span[1]                   = -INFINITY;
    const double* const end[] = {a, b};
    for (size_t i = 0u; i < 2u; ++i) {
        const double dy = y - end[i][1];
        if (fabs(dy) <= r) {
            const double half = sqrt(r * r - dy * dy);
            km_span_add(span, end[i][0] - half);
            km_span_add(span, end[i][0] + half);
        }
    }
    const double len = hypot(b[0] - a[0], b[1] - a[1]);
    if (len == 0.0)
        return;
    const double nx           = (a[1] - b[1]) / len * r;
    const double ny           = (b[0] - a[0]) / len * r;
    const double corner[4][2] = {
        {a[0] + nx, a[1] + ny}, {b[0] + nx, b[1] + ny}, {b[0] - nx, b[1] - ny}, {a[0] - nx, a[1] - ny}};
    for (size_t i = 0u; i < 4u; ++i) {
        const double* const p = corner[i];
        const double* const q = corner[(i + 1u) % 4u];
        if (p[1] != q[1] && y >= fmin(p[1], q[1]) && y <= fmax(p[1], q[1]))
            km_span_add(span, p[0] + (q[0] - p[0]) * (y - p[1]) / (q[1] - p[1]));
    }
}

/* (%layer-brush! cells before w h x0 y0 x1 y1 radius step value lo hi)
 * Writes every cell within `radius` + 1/2 of the line from cell (x0 y0) to (x1 y1). With `step` 0 a cell becomes
 * `value`. Otherwise it becomes its byte in `before` plus `step`, kept in lo..hi, so going over a cell again in one
 * stroke does not raise it again. */
static SummaSchemeError km_layer_brush(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    enum {
        FAR = 1 << 24
    };
    int64_t w = 0, h = 0, c[4] = {}, radius = 0, step = 0, value = 0, lo = 0, hi = 0;
    bool    ok = args->length == 13u && km_size(args, 2u, &w, &h);
    for (size_t i = 0u; i < 4u; ++i)
        ok = ok && km_int(args, 4u + i, -FAR, FAR, &c[i]);
    ok = ok && km_int(args, 8u, 0, KM_WORLD_MAX_SIDE, &radius) && km_int(args, 9u, -255, 255, &step) &&
         km_int(args, 10u, 0, 255, &value) && km_int(args, 11u, 0, 255, &lo) && km_int(args, 12u, lo, 255, &hi);
    const SummaSchemeBytevectorData cells  = ok ? km_bytes(args, 0u, (size_t)w * (size_t)h) : nullptr;
    const SummaSchemeBytevectorData before = ok ? km_bytes(args, 1u, (size_t)w * (size_t)h) : nullptr;
    if (!cells || !before)
        return summa_make_error("%layer-brush! expects (cells before w h x0 y0 x1 y1 radius step value lo hi)");
    const double  a[2] = {(double)c[0], (double)c[1]};
    const double  b[2] = {(double)c[2], (double)c[3]};
    const int64_t top  = (c[1] < c[3] ? c[1] : c[3]) - radius;
    const int64_t end  = (c[1] < c[3] ? c[3] : c[1]) + radius;
    for (int64_t y = top < 0 ? 0 : top; y <= end && y < h; ++y) {
        double span[2] = {};
        km_capsule_span(a, b, (double)radius + 0.5, (double)y, span);
        span[0] = fmax(ceil(span[0]), 0.0);
        span[1] = fmin(floor(span[1]), (double)(w - 1));
        if (span[0] > span[1])
            continue;
        const size_t row  = (size_t)y * (size_t)w;
        const size_t from = row + (size_t)span[0];
        const size_t to   = row + (size_t)span[1];
        if (step == 0) {
            memset(cells->data + from, (int)value, to - from + 1u);
            continue;
        }
        for (size_t i = from; i <= to; ++i) {
            const int64_t v = before->data[i] + step;
            cells->data[i]  = (uint8_t)(v < lo ? lo : (v > hi ? hi : v));
        }
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* (%layer-rect! cells w h x0 y0 x1 y1 value) fills between two corner cells, both included. */
static SummaSchemeError km_layer_rect(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    int64_t w = 0, h = 0, c[4] = {}, value = 0;
    bool    ok = args->length == 8u && km_size(args, 1u, &w, &h) && km_int(args, 7u, 0, 255, &value);
    for (size_t i = 0u; i < 4u; ++i)
        ok = ok && km_int(args, 3u + i, INT32_MIN, INT32_MAX, &c[i]);
    const SummaSchemeBytevectorData cells = ok ? km_bytes(args, 0u, (size_t)w * (size_t)h) : nullptr;
    if (!cells)
        return summa_make_error("%layer-rect! expects (cells w h x0 y0 x1 y1 value)");
    const int64_t x0 = c[0] < c[2] ? c[0] : c[2];
    const int64_t x1 = c[0] < c[2] ? c[2] : c[0];
    const int64_t y0 = c[1] < c[3] ? c[1] : c[3];
    const int64_t y1 = c[1] < c[3] ? c[3] : c[1];
    const int64_t l  = x0 < 0 ? 0 : x0;
    const int64_t r  = x1 >= w ? w - 1 : x1;
    for (int64_t y = y0 < 0 ? 0 : y0; l <= r && y <= y1 && y < h; ++y)
        memset(cells->data + (size_t)y * (size_t)w + (size_t)l, (int)value, (size_t)(r - l + 1));
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* A patch is a series of changed blocks: the block's u32 number, then the exclusive or of its old and new bytes.
 * Applying it turns either version into the other. The last block of a layer may be short. Patches stay in memory, so
 * the numbers are in native order. */
static size_t km_patch_block(size_t length, size_t block) {
    const size_t left = length - block * KM_PATCH_BLOCK;
    return left < KM_PATCH_BLOCK ? left : KM_PATCH_BLOCK;
}

static size_t km_patch_scan(const uint8_t* a, const uint8_t* b, size_t length, uint8_t* out) {
    size_t used = 0u;
    for (size_t at = 0u; at < length; at += KM_PATCH_BLOCK) {
        const uint32_t block = (uint32_t)(at / KM_PATCH_BLOCK);
        const size_t   n     = km_patch_block(length, block);
        if (memcmp(a + at, b + at, n) == 0)
            continue;
        if (out) {
            memcpy(out + used, &block, sizeof(block));
            for (size_t i = 0u; i < n; ++i)
                out[used + sizeof(block) + i] = a[at + i] ^ b[at + i];
        }
        used += sizeof(block) + n;
    }
    return used;
}

/* (%layer-diff before after) returns a patch, or #f when they are equal. */
static SummaSchemeError km_layer_diff(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    if (args->length != 2u || args->value[0].type != SummaSchemeBytevectorType ||
        !km_bytes(args, 1u, args->value[0].value.bytevector.value->length))
        return summa_make_error("%layer-diff expects two bytevectors of one length");
    const SummaSchemeBytevectorData a    = args->value[0].value.bytevector.value;
    const SummaSchemeBytevectorData b    = args->value[1].value.bytevector.value;
    const size_t                    size = km_patch_scan(a->data, b->data, a->length, nullptr);
    if (size == 0u) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    const SummaSchemeBytevectorData patch = summa_scheme_bytevector_make(size, 0u);
    km_patch_scan(a->data, b->data, a->length, patch->data);
    *out = summa_make_scheme_bytevector(patch);
    return summa_success();
}

static SummaSchemeError km_layer_patch(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    if (args->length != 2u || args->value[0].type != SummaSchemeBytevectorType ||
        args->value[1].type != SummaSchemeBytevectorType)
        return summa_make_error("%layer-patch! expects (cells patch)");
    const SummaSchemeBytevectorData cells = args->value[0].value.bytevector.value;
    const SummaSchemeBytevectorData patch = args->value[1].value.bytevector.value;
    for (size_t at = 0u; at < patch->length;) {
        uint32_t     block = 0u;
        const size_t left  = patch->length - at;
        if (left < sizeof(block))
            return summa_make_error("%layer-patch! - the patch is cut short");
        memcpy(&block, patch->data + at, sizeof(block));
        const size_t to = (size_t)block * KM_PATCH_BLOCK;
        if (to >= cells->length || left - sizeof(block) < km_patch_block(cells->length, block))
            return summa_make_error("%layer-patch! - the patch does not fit the layer");
        const size_t         n    = km_patch_block(cells->length, block);
        const uint8_t* const from = patch->data + at + sizeof(block);
        for (size_t i = 0u; i < n; ++i)
            cells->data[to + i] ^= from[i];
        at += sizeof(block) + n;
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* ── Entities ─────────────────────────────────────────────────────────────── */

static const Value* km_entity(const Value* v) {
    return v->type == SummaSchemeVectorType && v->value.vector.value &&
                   v->value.vector.value->length == KM_ENTITY_FIELDS
               ? v->value.vector.value->value
               : nullptr;
}

static bool km_entities(const SummaList args, size_t i, SummaList* out) {
    if (i >= args->length || args->value[i].type != SummaSchemeVectorType)
        return false;
    *out = args->value[i].value.vector.value;
    return *out != nullptr;
}

static bool km_entity_at(const Value* e, double* x, double* y) {
    return summa_scheme_number_to_double(&e[2], x) && summa_scheme_number_to_double(&e[3], y);
}

static SummaSchemeError km_entity_index(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    SummaList list = nullptr;
    if (args->length != 2u || !km_entities(args, 0u, &list))
        return summa_make_error("%entity-index expects (entities id)");
    *out             = summa_make_scheme_boolean(false);
    const Value* key = &args->value[1];
    for (size_t i = 0u; key->type == SummaSchemeIntegerType && i < list->length; ++i) {
        const Value* const e = km_entity(&list->value[i]);
        if (e && e[0].type == SummaSchemeIntegerType && e[0].value.integer.value == key->value.integer.value) {
            *out = summa_make_scheme_integer((int64_t)i);
            break;
        }
    }
    return summa_success();
}

static SummaSchemeError km_entity_next_id(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    SummaList list = nullptr;
    if (args->length != 1u || !km_entities(args, 0u, &list))
        return summa_make_error("%entity-next-id expects (entities)");
    int64_t max = 0;
    for (size_t i = 0u; i < list->length; ++i) {
        const Value* const e = km_entity(&list->value[i]);
        if (e && e[0].type == SummaSchemeIntegerType && e[0].value.integer.value > max)
            max = e[0].value.integer.value;
    }
    if (max == INT64_MAX)
        return summa_make_error("no entity ID is left above the highest one");
    *out = summa_make_scheme_integer(max + 1);
    return summa_success();
}

static int km_compare_ids(const void* a, const void* b) {
    const int64_t x = *(const int64_t*)a;
    const int64_t y = *(const int64_t*)b;
    return (x > y) - (x < y);
}

/* (%entity-repeated-id entities) returns an ID that two entities share, or #f. */
static SummaSchemeError km_entity_repeated(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    SummaList list = nullptr;
    if (args->length != 1u || !km_entities(args, 0u, &list))
        return summa_make_error("%entity-repeated-id expects (entities)");
    int64_t* const ids = malloc((list->length + 1u) * sizeof(*ids));
    if (!ids)
        return summa_make_error("out of memory");
    size_t n = 0u;
    for (size_t i = 0u; i < list->length; ++i) {
        const Value* const e = km_entity(&list->value[i]);
        if (e && e[0].type == SummaSchemeIntegerType)
            ids[n++] = e[0].value.integer.value;
    }
    qsort(ids, n, sizeof(*ids), km_compare_ids);
    *out = summa_make_scheme_boolean(false);
    for (size_t i = 1u; i < n; ++i) {
        if (ids[i] == ids[i - 1u])
            *out = summa_make_scheme_integer(ids[i]);
    }
    free(ids);
    return summa_success();
}

/* (%entity-pick entities x y reach) returns the ID of the nearest entity within `reach` cells, or #f. */
static SummaSchemeError km_entity_pick(const SummaSchemeEnvironment, const SummaList args, void*, Value* out) {
    SummaList list = nullptr;
    double    px = 0.0, py = 0.0, reach = 0.0;
    if (args->length != 4u || !km_entities(args, 0u, &list) || !km_num(args, 1u, &px) || !km_num(args, 2u, &py) ||
        !km_num(args, 3u, &reach))
        return summa_make_error("%entity-pick expects (entities x y reach)");
    *out        = summa_make_scheme_boolean(false);
    double best = reach * reach;
    for (size_t i = 0u; i < list->length; ++i) {
        const Value* const e = km_entity(&list->value[i]);
        double             x = 0.0;
        double             y = 0.0;
        if (!e || !km_entity_at(e, &x, &y))
            continue;
        const double d = (x - px) * (x - px) + (y - py) * (y - py);
        if (d <= best) { /* on a tie, the one drawn on top */
            best = d;
            *out = e[0];
        }
    }
    return summa_success();
}

/* ── Map view ─────────────────────────────────────────────────────────────── */

typedef struct {
    const uint8_t* cells;
    const uint8_t* palette;
} KmMapLayer;

/* (%map-render! texture layers w h x y scale columns rows)
 * Draws `columns` by `rows` texels of the world into a texture and returns the texture, which is made or enlarged when
 * needed; pass 0 the first time. Each layer is (cells . palette), bottom first, where a palette is 256 RGBA colors.
 * At a scale of 1 or more a texel is one cell, starting from the one at (x y). Below that a texel is one pixel. */
/* ponytail: zoomed out, a pixel shows one of its cells, so thin features can vanish; average them if that matters. */
static SummaSchemeError km_map_render(const SummaSchemeEnvironment, const SummaList args, void* ud, Value* out) {
    enum {
        MAX_LAYERS = 64
    };
    KmEngine* const eng                = ud;
    KmMapLayer      layers[MAX_LAYERS] = {};
    size_t          count              = 0u;
    int64_t         tex = 0, w = 0, h = 0, cols = 0, rows = 0;
    double          ox = 0.0, oy = 0.0, scale = 0.0;
    if (args->length != 9u || !km_int(args, 0u, 0, KM_MAX_TEXTURES, &tex) ||
        !summa_scheme_is_proper_list(&args->value[1], &count) || count > MAX_LAYERS || !km_size(args, 2u, &w, &h) ||
        !km_num(args, 4u, &ox) || !km_num(args, 5u, &oy) || !km_num(args, 6u, &scale) || scale <= 0.0 ||
        !km_int(args, 7u, 1, 16384, &cols) || !km_int(args, 8u, 1, 16384, &rows))
        return summa_make_error("%map-render! expects (texture layers w h x y scale columns rows)");
    const Value* cur = &args->value[1];
    for (size_t i = 0u; i < count; ++i, cur = &cur->value.pair->cdr) {
        const Value* const pair = &cur->value.pair->car;
        if (pair->type != SummaSchemePairType || pair->value.pair->car.type != SummaSchemeBytevectorType ||
            pair->value.pair->cdr.type != SummaSchemeBytevectorType)
            return summa_make_error("%map-render! - a layer must be (cells . palette)");
        const SummaSchemeBytevectorData cells   = pair->value.pair->car.value.bytevector.value;
        const SummaSchemeBytevectorData palette = pair->value.pair->cdr.value.bytevector.value;
        if (cells->length != (size_t)w * (size_t)h || palette->length != KM_PALETTE_BYTES)
            return summa_make_error("%map-render! - a layer or palette has the wrong size");
        layers[i] = (KmMapLayer){cells->data, palette->data};
    }

    const KmTexture* const old = km_texture_get(&eng->textures, (KmTextureId)tex);
    if (!old) {
        tex = km_texture_create_rgba(&eng->textures, (uint32_t)cols, (uint32_t)rows, nullptr, KM_FILTER_NEAREST);
    } else if (old->width < cols || old->height < rows) {
        const uint32_t nw = old->width < cols ? (uint32_t)cols : old->width;
        const uint32_t nh = old->height < rows ? (uint32_t)rows : old->height;
        if (!km_texture_resize_preserve_rgba(&eng->textures, (KmTextureId)tex, nw, nh))
            tex = 0;
    }
    int32_t* const xs = malloc((size_t)cols * sizeof(*xs));
    if (tex == 0 || !xs) {
        free(xs);
        return summa_make_error("%map-render! - out of memory");
    }
    /* The visible part of a row of cells is one range of texels, so the loops below need no bounds check. */
    const double step  = scale >= 1.0 ? 1.0 : 1.0 / scale;
    const double x0    = scale >= 1.0 ? floor(ox) : ox + 0.5 * step;
    const double y0    = scale >= 1.0 ? floor(oy) : oy + 0.5 * step;
    int64_t      first = cols;
    int64_t      last  = -1;
    for (int64_t i = 0; i < cols; ++i) {
        const double x = floor(x0 + (double)i * step);
        if (x < 0.0 || x >= (double)w)
            continue;
        first = first == cols ? i : first;
        last  = i;
        xs[i] = (int32_t)x;
    }
    static const uint8_t VOID[4] = {14u, 15u, 19u, 255u};
    KmTexture* const     to      = &eng->textures.slots[tex - 1];
    for (int64_t j = 0; j < rows; ++j) {
        uint8_t* const px     = to->pixels + (size_t)j * to->width * 4u;
        const double   y      = floor(y0 + (double)j * step);
        const bool     inside = y >= 0.0 && y < (double)h;
        for (int64_t i = 0; i < cols; ++i)
            memcpy(px + i * 4, VOID, 4u);
        for (size_t k = 0u; inside && k < count; ++k) {
            const uint8_t* const row = layers[k].cells + (size_t)y * (size_t)w;
            const uint8_t* const pal = layers[k].palette;
            for (int64_t i = first; i <= last; ++i) {
                const uint8_t* const c = pal + (size_t)row[xs[i]] * 4u;
                uint8_t* const       d = px + i * 4;
                if (c[3] == 255u) {
                    memcpy(d, c, 4u);
                } else if (c[3] > 0u) {
                    for (size_t b = 0u; b < 3u; ++b)
                        d[b] = (uint8_t)((c[b] * c[3] + d[b] * (255u - c[3]) + 127u) / 255u);
                }
            }
        }
    }
    to->version++;
    free(xs);
    *out = summa_make_scheme_integer(tex);
    return summa_success();
}

/* (%map-entities entities kinds x y scale vx vy vw vh)
 * Draws a square for each entity in the view, with a notch on the side it faces when there is room for one. `kinds` is
 * a list of (symbol r g b). World point (x y) is at the view's corner (vx vy). */
static SummaSchemeError km_map_entities(const SummaSchemeEnvironment, const SummaList args, void* ud, Value* out) {
    typedef struct {
        SummaSchemeSymbolName name;
        KmColor               color;
    } Kind;
    KmEngine* const eng   = ud;
    SummaList       list  = nullptr;
    size_t          count = 0u;
    double          n[7]  = {};
    bool            ok =
        args->length == 9u && km_entities(args, 0u, &list) && summa_scheme_is_proper_list(&args->value[1], &count);
    for (size_t i = 0u; i < 7u; ++i)
        ok = ok && km_num(args, 2u + i, &n[i]);
    if (!ok)
        return summa_make_error("%map-entities expects (entities kinds x y scale vx vy vw vh)");
    Kind* const kinds = malloc((count + 1u) * sizeof(*kinds));
    if (!kinds)
        return summa_make_error("out of memory");
    const Value* cur = &args->value[1];
    for (size_t i = 0u; i < count; ++i, cur = &cur->value.pair->cdr) {
        const Value* v      = &cur->value.pair->car;
        int64_t      rgb[3] = {};
        kinds[i]            = (Kind){.color = {.a = 255u}};
        if (v->type == SummaSchemePairType && v->value.pair->car.type == SummaSchemeSymbolType) {
            kinds[i].name = v->value.pair->car.value.symbol.value;
            v             = &v->value.pair->cdr;
            for (size_t k = 0u; k < 3u && v->type == SummaSchemePairType; ++k, v = &v->value.pair->cdr)
                (void)summa_scheme_number_to_i64(&v->value.pair->car, &rgb[k]);
            kinds[i].color = km_color_rgb((uint8_t)rgb[0], (uint8_t)rgb[1], (uint8_t)rgb[2]);
        }
    }
    const double scale = n[2];
    const double size  = fmax(4.0, 0.8 * scale);
    km_draw_instances_begin(&eng->draw, 0u, false);
    for (size_t i = 0u; i < list->length; ++i) {
        const Value* const e = km_entity(&list->value[i]);
        double             x = 0.0, y = 0.0, angle = 0.0;
        if (!e || !km_entity_at(e, &x, &y))
            continue;
        x = n[3] + (x - n[0]) * scale;
        y = n[4] + (y - n[1]) * scale;
        if (x < n[3] - size || y < n[4] - size || x > n[3] + n[5] + size || y > n[4] + n[6] + size)
            continue;
        KmColor color = {200u, 200u, 200u, 255u};
        for (size_t k = 0u; k < count; ++k) {
            if (e[1].type == SummaSchemeSymbolType && e[1].value.symbol.value == kinds[k].name) {
                color = kinds[k].color;
                break;
            }
        }
        const KmRect body = {(float)(x - size * 0.5), (float)(y - size * 0.5), (float)size, (float)size};
        km_draw_instances_push(&eng->draw, (KmDrawInstance){.dst = body, .color = color});
        if (size >= 12.0 && summa_scheme_number_to_double(&e[5], &angle)) {
            const double a     = angle * 3.14159265358979323846 / 180.0;
            const float  s     = (float)(size * 0.25);
            const float  nx    = (float)(x + cos(a) * size * 0.375) - s * 0.5f;
            const float  ny    = (float)(y + sin(a) * size * 0.375) - s * 0.5f;
            const KmRect notch = {nx, ny, s, s};
            km_draw_instances_push(&eng->draw, (KmDrawInstance){.dst = notch, .color = {255u, 255u, 255u, 230u}});
        }
    }
    km_draw_instances_end(&eng->draw);
    free(kinds);
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* ── UI focus ─────────────────────────────────────────────────────────────── */

static SummaSchemeError km_ui_typing(const SummaSchemeEnvironment, const SummaList, void* ud, Value* out) {
    const KmUiContext* const ui = &((const KmEngine*)ud)->ui;

    *out = summa_make_scheme_boolean(ui->focus_id != 0u && ui->focus_id == ui->text_edit_id);
    return summa_success();
}

static SummaSchemeError km_ui_blur(const SummaSchemeEnvironment, const SummaList, void* ud, Value* out) {
    ((KmEngine*)ud)->ui.focus_id = 0u;

    *out = summa_make_scheme_unspecified();
    return summa_success();
}

bool km_world_register(SummaSchemeEnvironment env, KmEngine* engine) {
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"%rows->layer", km_rows_to_layer},
        {"%layer->rows", km_layer_to_rows},
        {"%layer-brush!", km_layer_brush},
        {"%layer-rect!", km_layer_rect},
        {"%layer-diff", km_layer_diff},
        {"%layer-patch!", km_layer_patch},
        {"%entity-index", km_entity_index},
        {"%entity-next-id", km_entity_next_id},
        {"%entity-repeated-id", km_entity_repeated},
        {"%entity-pick", km_entity_pick},
        {"%map-render!", km_map_render},
        {"%map-entities", km_map_entities},
        {"%ui-typing?", km_ui_typing},
        {"%ui-blur!", km_ui_blur},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        if (summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, engine).had)
            return false;
    }
    return true;
}
