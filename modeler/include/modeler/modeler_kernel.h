#ifndef SUMMA_MODELER_KERNEL_H
#define SUMMA_MODELER_KERNEL_H

/*
 * modeler/modeler_kernel.h — parallel C23 3D mesh/half-edge kernel, Scheme API & MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/modeler/modeler.h>

typedef struct ModelerKernelState ModelerKernelState;

const KmAppKernelVTable* modeler_kernel_vtable(void);
SummaModelerMesh*        modeler_kernel_mesh(ModelerKernelState* st);
SummaSpitballShape       modeler_kernel_collision_hull(const ModelerKernelState* st);
bool                     modeler_kernel_export_obj_file(const ModelerKernelState* st, const char* path);
bool                     modeler_kernel_export_gltf_file(const ModelerKernelState* st, const char* path);
bool modeler_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
void modeler_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_MODELER_KERNEL_H */
