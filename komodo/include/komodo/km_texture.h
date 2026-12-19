#ifndef KOMODO_KM_TEXTURE_H
#define KOMODO_KM_TEXTURE_H

/*
 * komodo/km_texture.h — RGBA8 texture store and sprite-sheet atlas helpers.
 */

#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t KmTextureId; /* 0 = none / built-in white pixel */

typedef enum {
    KM_FILTER_NEAREST = 0,
    KM_FILTER_LINEAR,
} KmTextureFilter;

typedef struct {
    uint32_t        width;
    uint32_t        height;
    uint8_t*        pixels; /* RGBA8, width * height * 4 bytes */
    KmTextureFilter filter;
    uint64_t        version;
    bool            in_use;
} KmTexture;

enum {
    KM_MAX_TEXTURES = 256,
};

typedef struct {
    KmTexture slots[KM_MAX_TEXTURES];
} KmTextureStore;

void km_texture_store_init(KmTextureStore* store);
void km_texture_store_free(KmTextureStore* store);

KmTextureId km_texture_create_rgba(
    KmTextureStore* store, uint32_t width, uint32_t height, const uint8_t* rgba, KmTextureFilter filter);
KmTextureId km_texture_load_file(KmTextureStore* store, const char* path, KmTextureFilter filter);
KmTextureId km_texture_load_memory(KmTextureStore* store, const uint8_t* bytes, size_t len, KmTextureFilter filter);

bool km_texture_set_pixel(KmTextureStore* store, KmTextureId id, uint32_t x, uint32_t y, KmColor color);
bool km_texture_update_rgba(
    KmTextureStore* store, KmTextureId id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t* rgba);
bool km_texture_resize_preserve_rgba(KmTextureStore* store, KmTextureId id, uint32_t new_w, uint32_t new_h);
void km_texture_destroy(KmTextureStore* store, KmTextureId id);
const KmTexture* km_texture_get(const KmTextureStore* store, KmTextureId id);

inline static KmRect km_atlas_tile(float tile_w, float tile_h, int col, int row) {
    return (KmRect){(float)col * tile_w, (float)row * tile_h, tile_w, tile_h};
}

#endif /* KOMODO_KM_TEXTURE_H */
