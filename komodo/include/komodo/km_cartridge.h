#ifndef KOMODO_KM_CARTRIDGE_H
#define KOMODO_KM_CARTRIDGE_H

/*
 * komodo/km_cartridge.h — summa/scheme cartridge host FFI for Komodo.
 * Intentionally opaque so callers avoid including summa/scheme/scheme.h directly.
 */

#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct KmCartridge KmCartridge;

typedef bool (*KmHostDispatchFn)(const char* cmd, const char* arg, char* out, size_t out_cap, void* userdata);

KmCartridge* km_cartridge_create(KmEngine* engine);
void         km_cartridge_destroy(KmCartridge* cart);
void         km_cartridge_set_host_dispatch(KmCartridge* cart, KmHostDispatchFn fn, void* userdata);

KmEngine* km_cartridge_engine(KmCartridge* cart);
bool      km_cartridge_load_cstr(KmCartridge* cart, const char* source, char* err_buf, size_t err_cap);
bool      km_cartridge_load_file(KmCartridge* cart, const char* path, char* err_buf, size_t err_cap);
bool      km_cartridge_eval(
    KmCartridge* cart, const char* expr, char* out_buf, size_t out_cap, char* err_buf, size_t err_cap);
bool km_cartridge_step(KmCartridge* cart, float dt, bool rasterize, char* err_buf, size_t err_cap);
bool km_cartridge_has_custom_shader(const KmCartridge* cart, const char** out_vert_src, const char** out_frag_src);

#endif /* KOMODO_KM_CARTRIDGE_H */
