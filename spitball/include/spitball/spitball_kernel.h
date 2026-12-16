#ifndef SUMMA_SPITBALL_KERNEL_H
#define SUMMA_SPITBALL_KERNEL_H

/*
 * spitball/spitball_kernel.h — parallel C23 3D rigid body sandbox kernel, .physics.dron, Scheme & MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/spitball/spitball.h>

typedef struct SpitballKernelState SpitballKernelState;

const KmAppKernelVTable* spitball_kernel_vtable(void);
SummaSpitballWorld*      spitball_kernel_world(SpitballKernelState* st);
int32_t                  spitball_kernel_spawn_sphere(SpitballKernelState* st, float x, float y, float z, float r);
int32_t spitball_kernel_spawn_box(SpitballKernelState* st, float x, float y, float z, float hx, float hy, float hz);
void    spitball_kernel_step(SpitballKernelState* st, float dt);
void    spitball_kernel_reset(SpitballKernelState* st);
void    spitball_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_SPITBALL_KERNEL_H */
