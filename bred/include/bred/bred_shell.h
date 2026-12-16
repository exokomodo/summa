#ifndef BRED_BRED_SHELL_H
#define BRED_BRED_SHELL_H

/*
 * bred/bred_shell.h — non-blocking *shell* and async command subprocess streaming.
 */

#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>

struct BredEditor;

bool bred_shell_open(struct BredEditor* ed, const char* dir_override);
bool bred_shell_exec_async(struct BredEditor* ed, const char* cmd, const char* buf_name, const char* dir_override);
bool bred_shell_poll(struct BredEditor* ed);
bool bred_shell_interrupt(struct BredEditor* ed);
bool bred_shell_handle_key(struct BredEditor* ed, const KmInputState* input);
bool bred_shell_is_running_for_buffer(const struct BredEditor* ed, size_t buf_idx);
void bred_shell_on_buffer_killed(struct BredEditor* ed, size_t killed_idx);
void bred_shell_free(struct BredEditor* ed);

#endif /* BRED_BRED_SHELL_H */
