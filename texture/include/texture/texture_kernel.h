#ifndef SUMMA_TEXTURE_KERNEL_H
#define SUMMA_TEXTURE_KERNEL_H

/*
 * texture/texture_kernel.h — parallel C23 procedural PBR node-graph kernel, Scheme API & MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/texture/texture.h>

typedef struct TextureKernelState TextureKernelState;

const KmAppKernelVTable* texture_kernel_vtable(void);
SummaTexGraph*           texture_kernel_graph(TextureKernelState* st);
bool texture_kernel_bake_async(TextureKernelState* st, uint32_t res, KmJobFence* out_fence_or_null);
bool texture_kernel_export_png(TextureKernelState* st, SummaTexChannel ch, uint32_t res, const char* path);
bool texture_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
void texture_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_TEXTURE_KERNEL_H */
