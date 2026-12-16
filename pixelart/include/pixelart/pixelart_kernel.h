#ifndef SUMMA_PIXELART_KERNEL_H
#define SUMMA_PIXELART_KERNEL_H

/*
 * pixelart/pixelart_kernel.h — parallel C23 pixel art & sprite studio kernel, Scheme API & MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/pixelart/pixelart.h>

typedef struct PixelartKernelState PixelartKernelState;

const KmAppKernelVTable* pixelart_kernel_vtable(void);
SummaPixelSprite*        pixelart_kernel_sprite(PixelartKernelState* st);
bool                     pixelart_kernel_export_atlas_files(const PixelartKernelState* st,
                                                            const char*                png_path,
                                                            const char*                meta_path,
                                                            bool                       json_meta);
bool pixelart_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
void pixelart_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_PIXELART_KERNEL_H */
