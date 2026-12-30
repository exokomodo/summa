#ifndef KOMODO_KM_SDL3_H
#define KOMODO_KM_SDL3_H

/*
 * komodo/km_sdl3.h — SDL3 window, input polling, and SDL3 GPU shader renderer.
 */

#include <komodo/km_engine.h>
#include <komodo/km_kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct KmWindow KmWindow;

KmWindow* km_window_open(const char* title, uint32_t width, uint32_t height, char* err_buf, size_t err_cap);
void      km_window_set_title(KmWindow* win, const char* title);
void      km_window_unbind_cmd_w(KmWindow* win);
void      km_window_close(KmWindow* win);
bool km_window_set_shaders(KmWindow* win, const char* vert_scm, const char* frag_scm, char* err_buf, size_t err_cap);
void km_window_poll(KmWindow* win, KmEngine* eng);
/* On by default. Off shows frames as fast as they are made, where the platform allows it, to measure them. */
bool km_window_set_vsync(KmWindow* win, bool on);
bool km_window_present(KmWindow* win, const KmEngine* eng, char* err_buf, size_t err_cap);
void km_sdl3_attach_clipboard(KmEngine* eng);
int  km_kernel_run_standalone(const KmAppKernelVTable* vt, int argc, char** argv);

#endif /* KOMODO_KM_SDL3_H */
