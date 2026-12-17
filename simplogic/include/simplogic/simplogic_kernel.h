#ifndef SUMMA_SIMPLOGIC_KERNEL_H
#define SUMMA_SIMPLOGIC_KERNEL_H

/*
 * simplogic/simplogic_kernel.h — digital logic netlist kernel, .circuit.dron, Scheme & MCP tools.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <simplogic/simplogic_waveform.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct SimplogicKernelState SimplogicKernelState;

const KmAppKernelVTable* simplogic_kernel_vtable(void);
void                     simplogic_kernel_step(SimplogicKernelState* st);
int32_t                  simplogic_kernel_add_gate(SimplogicKernelState* st, const char* kind_name, float x, float y);
bool   simplogic_kernel_connect(SimplogicKernelState* st, int32_t from_gate, int32_t to_gate, uint32_t slot);
bool   simplogic_kernel_set_input(SimplogicKernelState* st, int32_t gate_idx, bool value);
bool   simplogic_kernel_gate_output(const SimplogicKernelState* st, int32_t gate_idx);
size_t simplogic_kernel_gate_count(const SimplogicKernelState* st);
SimplogicWaveform* simplogic_kernel_waveform(SimplogicKernelState* st);
void               simplogic_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_SIMPLOGIC_KERNEL_H */
