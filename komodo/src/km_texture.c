#include <komodo/km_texture.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/image/image.h>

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

    SummaImageDecodeOptions opts = summa_image_decode_options_default();
    opts.desired_channels        = 4u;
    SummaImage img               = summa_image_read_file(path, &opts);
    if (img.error == SUMMA_IMAGE_OK && img.pixels && img.width > 0u && img.height > 0u) {
        KmTextureId id = km_texture_create_rgba(store, img.width, img.height, img.pixels, filter);
        summa_image_free(&img);
        return id;
    }
    summa_image_free(&img);
    return 0u;
}

KmTextureId km_texture_load_memory(KmTextureStore* store, const uint8_t* bytes, size_t len, KmTextureFilter filter) {
    if (!store || !bytes || len == 0u)
        return 0u;

    SummaImageDecodeOptions opts = summa_image_decode_options_default();
    opts.desired_channels        = 4u;
    SummaImage img               = summa_image_decode(bytes, len, &opts);
    if (img.error == SUMMA_IMAGE_OK && img.pixels && img.width > 0u && img.height > 0u) {
        KmTextureId id = km_texture_create_rgba(store, img.width, img.height, img.pixels, filter);
        summa_image_free(&img);
        return id;
    }
    summa_image_free(&img);
    return 0u;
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

bool km_texture_resize_preserve_rgba(KmTextureStore* store, KmTextureId id, uint32_t new_w, uint32_t new_h) {
    KmTexture* t = km_texture_get_mut(store, id);
    if (!t || !t->pixels || new_w == 0u || new_h == 0u)
        return false;
    if (new_w == t->width && new_h == t->height)
        return true;
    size_t   total = (size_t)new_w * (size_t)new_h * 4u;
    uint8_t* px    = calloc(1u, total);
    if (!px)
        return false;
    uint32_t copy_w = t->width < new_w ? t->width : new_w;
    uint32_t copy_h = t->height < new_h ? t->height : new_h;
    for (uint32_t row = 0u; row < copy_h; ++row) {
        size_t dst_off = (size_t)row * (size_t)new_w * 4u;
        size_t src_off = (size_t)row * (size_t)t->width * 4u;
        memcpy(px + dst_off, t->pixels + src_off, (size_t)copy_w * 4u);
    }
    free(t->pixels);
    t->pixels = px;
    t->width  = new_w;
    t->height = new_h;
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
