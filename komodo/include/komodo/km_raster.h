#ifndef KOMODO_KM_RASTER_H
#define KOMODO_KM_RASTER_H

/*
 * komodo/km_raster.h — deterministic software rasterizer & zero-dep PNG codec.
 */

#include <komodo/km_draw.h>
#include <komodo/km_texture.h>
#include <komodo/km_ttf.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What a frame with a camera starts from when it has no clear, to match the window. */
#define KM_DEFAULT_CLEAR_COLOR ((KmColor){18, 20, 28, 255})

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t* pixels; /* RGBA8, width * height * 4 bytes */
} KmFramebuffer;

bool     km_fb_init(KmFramebuffer* fb, uint32_t width, uint32_t height);
void     km_fb_free(KmFramebuffer* fb);
bool     km_fb_resize(KmFramebuffer* fb, uint32_t width, uint32_t height);
KmColor  km_fb_get_pixel(const KmFramebuffer* fb, uint32_t x, uint32_t y);
uint64_t km_fb_checksum(const KmFramebuffer* fb);

void km_raster_draw_list(KmFramebuffer* fb, const KmDrawList* dl);
void km_raster_draw_list_ex(KmFramebuffer*        fb,
                            const KmDrawList*     dl,
                            const KmTextureStore* textures,
                            const KmFontStore*    fonts);
/* Also draws the list's 3D scene. A frame with a camera is composed as the window does it: the color of the last
 * clear, then the scene with a depth buffer, then every 2D command. */
void km_raster_frame(KmFramebuffer*        fb,
                     const KmDrawList*     dl,
                     const KmTextureStore* textures,
                     const KmFontStore*    fonts,
                     const KmMeshStore*    meshes);

bool km_png_encode(uint32_t width, uint32_t height, const uint8_t* rgba, uint8_t** out_bytes, size_t* out_len);
bool km_png_decode(const uint8_t* png_bytes, size_t png_len, KmFramebuffer* out_fb);
bool km_png_write_file(const KmFramebuffer* fb, const char* path);
bool km_png_read_file(const char* path, KmFramebuffer* out_fb);

#endif /* KOMODO_KM_RASTER_H */
