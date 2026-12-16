#ifndef SUMMA_SFX_KERNEL_H
#define SUMMA_SFX_KERNEL_H

/*
 * sfx/sfx_kernel.h — modular C23 SFX synth kernel, (summa sfx kernel), and sfx MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/sfx/sfx.h>

typedef struct SfxKernelState SfxKernelState;

const KmAppKernelVTable* sfx_kernel_vtable(void);
void                     sfx_kernel_audition(SfxKernelState* st, KmPaneSurface* surf);
void                     sfx_kernel_apply_preset(SfxKernelState* st, SummaSfxPresetKind kind, uint64_t seed);
void                     sfx_kernel_mutate(SfxKernelState* st, float amount, uint64_t seed);
const SummaSfxPatch*     sfx_kernel_active_patch(const SfxKernelState* st);
bool                     sfx_kernel_export_wav(const SfxKernelState* st, const char* path);
bool sfx_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
void sfx_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_SFX_KERNEL_H */
