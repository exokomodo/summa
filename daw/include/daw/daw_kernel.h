#ifndef SUMMA_DAW_KERNEL_H
#define SUMMA_DAW_KERNEL_H

/*
 * daw/daw_kernel.h — modular C23 multi-track DAW kernel, (summa daw kernel), and daw MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/daw/daw.h>

typedef struct DawKernelState DawKernelState;

const KmAppKernelVTable* daw_kernel_vtable(void);
SummaDawSong*            daw_kernel_song(DawKernelState* st);
bool                     daw_kernel_bounce_wav(const DawKernelState* st, const char* path, int32_t track_filter);
bool daw_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
void daw_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_DAW_KERNEL_H */
