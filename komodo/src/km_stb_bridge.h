#ifndef KOMODO_KM_STB_BRIDGE_H
#define KOMODO_KM_STB_BRIDGE_H

/*
 * komodo/src/km_stb_bridge.h — internal isolation boundary for @stb headers.
 * No header under komodo/include/ or include/summa/ ever includes stb_*.h.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint8_t* km_stbi_load_file_rgba(const char* path, int* out_w, int* out_h);
uint8_t* km_stbi_load_mem_rgba(const uint8_t* bytes, size_t len, int* out_w, int* out_h);
void     km_stbi_free_pixels(uint8_t* pixels);

#endif /* KOMODO_KM_STB_BRIDGE_H */
