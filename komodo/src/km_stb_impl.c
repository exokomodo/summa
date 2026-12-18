#include "km_stb_bridge.h"

#ifndef STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#endif
#include <stb_image.h>

#include <stddef.h>
#include <stdint.h>

uint8_t* km_stbi_load_file_rgba(const char* path, int* out_w, int* out_h) {
    if (!path || !out_w || !out_h)
        return nullptr;
    int ch = 0;
    return stbi_load(path, out_w, out_h, &ch, 4);
}

uint8_t* km_stbi_load_mem_rgba(const uint8_t* bytes, size_t len, int* out_w, int* out_h) {
    if (!bytes || len == 0 || !out_w || !out_h)
        return nullptr;
    int ch = 0;
    return stbi_load_from_memory(bytes, (int)len, out_w, out_h, &ch, 4);
}

void km_stbi_free_pixels(uint8_t* pixels) {
    if (pixels)
        stbi_image_free(pixels);
}
