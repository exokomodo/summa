#ifndef BRED_KERNEL_H
#define BRED_KERNEL_H

/*
 * bred/bred_kernel.h — reusable Bred code editor + REPL + embedded terminal kernel & MCP tools.
 */

#include <bred/bred_editor.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct BredKernelState BredKernelState;

const KmAppKernelVTable* bred_kernel_vtable(void);
BredEditor*              bred_kernel_editor(BredKernelState* st);
void                     bred_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* BRED_KERNEL_H */
