#ifndef SUMMA_TERMINAL_KERNEL_H
#define SUMMA_TERMINAL_KERNEL_H

/*
 * terminal/terminal_kernel.h — GPU-rendered VT100/xterm + PTY kernel, embedding API, Scheme & MCP.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_draw.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/terminal/terminal.h>

typedef struct TerminalKernelState TerminalKernelState;

const KmAppKernelVTable* terminal_kernel_vtable(void);

/* Direct embedding API used by bred and custom hosts */
TerminalKernelState*
terminal_kernel_create_embedded(uint32_t cols, uint32_t rows, const char* shell_or_null, const char* cwd_or_null);
void           terminal_kernel_destroy_embedded(TerminalKernelState* st);
void           terminal_kernel_pump(TerminalKernelState* st);
bool           terminal_kernel_handle_input(TerminalKernelState* st, const KmInputState* in);
bool           terminal_kernel_pump_and_render(TerminalKernelState* st,
                                               KmDrawList*          dl,
                                               const KmFontStore*   fonts,
                                               KmFontId             font_id,
                                               KmRect               rect,
                                               const KmInputState*  input,
                                               bool                 focused,
                                               float                dt);
bool           terminal_kernel_send_bytes(TerminalKernelState* st, const char* data, size_t len);
bool           terminal_kernel_resize(TerminalKernelState* st, uint32_t cols, uint32_t rows);
size_t         terminal_kernel_read_screen_text(const TerminalKernelState* st, char* out, size_t cap);
bool           terminal_kernel_set_clipboard_snapshot(TerminalKernelState* st, const char* text);
char*          terminal_kernel_take_clipboard_copy(TerminalKernelState* st);
SummaTerminal* terminal_kernel_state(TerminalKernelState* st);

bool terminal_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
void terminal_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix);

#endif /* SUMMA_TERMINAL_KERNEL_H */
