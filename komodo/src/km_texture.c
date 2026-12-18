#include "km_stb_bridge.h"

#include <komodo/km_texture.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/png/png.h>

static bool km_has_png_sig(const uint8_t* bytes, size_t len) {
    static const uint8_t PNG_SIG[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    return bytes && len >= 8u && memcmp(bytes, PNG_SIG, 8u) == 0;
}

static KmTexture* km_texture_get_mut(KmTextureStore* store, KmTextureId id) {
    if (!store || id == 0u || id > KM_MAX_TEXTURES)
        return nullptr;
    KmTexture* t = &store->slots[id - 1u];
    return t->in_use ? t : nullptr;
}

void km_texture_store_init(KmTextureStore* store) {
    if (!store)
        return;
    memset(store, 0, sizeof(*store));
}

void km_texture_store_free(KmTextureStore* store) {
    if (!store)
        return;
    for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
        if (store->slots[i].in_use) {
            free(store->slots[i].pixels);
        }
    }
    memset(store, 0, sizeof(*store));
}

KmTextureId km_texture_create_rgba(
    KmTextureStore* store, uint32_t width, uint32_t height, const uint8_t* rgba, KmTextureFilter filter) {
    if (!store || width == 0u || height == 0u)
        return 0u;
    for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
        if (!store->slots[i].in_use) {
            size_t   total = (size_t)width * (size_t)height * 4u;
            uint8_t* px    = calloc(1u, total);
            if (!px)
                return 0u;
            if (rgba)
                memcpy(px, rgba, total);
            store->slots[i] = (KmTexture){
                .width   = width,
                .height  = height,
                .pixels  = px,
                .filter  = filter,
                .version = store->slots[i].version + 1u,
                .in_use  = true,
            };
            return i + 1u;
        }
    }
    return 0u;
}

KmTextureId km_texture_load_file(KmTextureStore* store, const char* path, KmTextureFilter filter) {
    if (!store || !path)
        return 0u;

    uint8_t head[8]  = {0};
    size_t  head_len = 0u;
    FILE*   f        = fopen(path, "rb");
    if (f) {
        head_len = fread(head, 1u, sizeof(head), f);
        fclose(f);
    }
    if (km_has_png_sig(head, head_len)) {
        SummaPngDecodeOptions opts = summa_png_decode_options_default();
        opts.desired_channels      = 4u;
        SummaPngImage img          = summa_png_read_file(path, &opts);
        if (img.error == SUMMA_PNG_OK && img.pixels && img.width > 0u && img.height > 0u) {
            KmTextureId id = km_texture_create_rgba(store, img.width, img.height, img.pixels, filter);
            summa_png_image_free(&img);
            return id;
        }
        summa_png_image_free(&img);
        return 0u;
    }

    int      w  = 0;
    int      h  = 0;
    uint8_t* px = km_stbi_load_file_rgba(path, &w, &h);
    if (!px || w <= 0 || h <= 0) {
        km_stbi_free_pixels(px);
        return 0u;
    }
    KmTextureId id = km_texture_create_rgba(store, (uint32_t)w, (uint32_t)h, px, filter);
    km_stbi_free_pixels(px);
    return id;
}

KmTextureId km_texture_load_memory(KmTextureStore* store, const uint8_t* bytes, size_t len, KmTextureFilter filter) {
    if (!store || !bytes || len == 0u)
        return 0u;

    if (km_has_png_sig(bytes, len)) {
        SummaPngDecodeOptions opts = summa_png_decode_options_default();
        opts.desired_channels      = 4u;
        SummaPngImage img          = summa_png_decode(bytes, len, &opts);
        if (img.error == SUMMA_PNG_OK && img.pixels && img.width > 0u && img.height > 0u) {
            KmTextureId id = km_texture_create_rgba(store, img.width, img.height, img.pixels, filter);
            summa_png_image_free(&img);
            return id;
        }
        summa_png_image_free(&img);
        return 0u;
    }

    int      w  = 0;
    int      h  = 0;
    uint8_t* px = km_stbi_load_mem_rgba(bytes, len, &w, &h);
    if (!px || w <= 0 || h <= 0) {
        km_stbi_free_pixels(px);
        return 0u;
    }
    KmTextureId id = km_texture_create_rgba(store, (uint32_t)w, (uint32_t)h, px, filter);
    km_stbi_free_pixels(px);
    return id;
}

bool km_texture_set_pixel(KmTextureStore* store, KmTextureId id, uint32_t x, uint32_t y, KmColor color) {
    KmTexture* t = km_texture_get_mut(store, id);
    if (!t || !t->pixels || x >= t->width || y >= t->height)
        return false;
    size_t idx         = ((size_t)y * (size_t)t->width + (size_t)x) * 4u;
    t->pixels[idx + 0] = color.r;
    t->pixels[idx + 1] = color.g;
    t->pixels[idx + 2] = color.b;
    t->pixels[idx + 3] = color.a;
    t->version++;
    return true;
}

bool km_texture_update_rgba(
    KmTextureStore* store, KmTextureId id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t* rgba) {
    KmTexture* t = km_texture_get_mut(store, id);
    if (!t || !t->pixels || !rgba || w == 0u || h == 0u)
        return false;
    if (x >= t->width || y >= t->height || x + w > t->width || y + h > t->height)
        return false;
    for (uint32_t row = 0; row < h; ++row) {
        size_t dst_off = ((size_t)(y + row) * (size_t)t->width + (size_t)x) * 4u;
        size_t src_off = (size_t)row * (size_t)w * 4u;
        memcpy(t->pixels + dst_off, rgba + src_off, (size_t)w * 4u);
    }
    t->version++;
    return true;
}

void km_texture_destroy(KmTextureStore* store, KmTextureId id) {
    KmTexture* t = km_texture_get_mut(store, id);
    if (!t)
        return;
    uint64_t prev_version = t->version;
    free(t->pixels);
    memset(t, 0, sizeof(*t));
    t->version = prev_version;
}

const KmTexture* km_texture_get(const KmTextureStore* store, KmTextureId id) {
    if (!store || id == 0u || id > KM_MAX_TEXTURES)
        return nullptr;
    const KmTexture* t = &store->slots[id - 1u];
    return t->in_use ? t : nullptr;
}
