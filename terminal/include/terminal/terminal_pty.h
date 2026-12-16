#ifndef SUMMA_TERMINAL_PTY_H
#define SUMMA_TERMINAL_PTY_H

/*
 * terminal/terminal_pty.h — POSIX.1-2008 PTY child process wrapper for macOS and Linux.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct SummaTermPty SummaTermPty;

SummaTermPty* summa_term_pty_spawn(uint32_t cols, uint32_t rows, const char* shell_or_null, const char* cwd_or_null);
void          summa_term_pty_destroy(SummaTermPty* pty);
bool          summa_term_pty_resize(SummaTermPty* pty, uint32_t cols, uint32_t rows);
ssize_t       summa_term_pty_write(SummaTermPty* pty, const void* data, size_t len);
ssize_t       summa_term_pty_read(SummaTermPty* pty, void* out, size_t cap);
bool          summa_term_pty_is_alive(SummaTermPty* pty, int* out_exit_code);
int           summa_term_pty_pid(const SummaTermPty* pty);

#endif /* SUMMA_TERMINAL_PTY_H */
