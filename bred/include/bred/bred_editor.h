#ifndef BRED_BRED_EDITOR_H
#define BRED_BRED_EDITOR_H

/*
 * bred/bred_editor.h — multi-buffer, split-tree graphical mini-Emacs powered by Komodo + summa/scheme.
 */

#include <bred/bred_buffer.h>
#include <bred/bred_keymap.h>
#include <bred/bred_split.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>

enum {
    BRED_MAX_BUFFERS = 16,
    BRED_ECHO_CAP    = 256,
};

typedef enum {
    BRED_MINI_NONE = 0,
    BRED_MINI_MX,
    BRED_MINI_SWITCH_BUFFER,
    BRED_MINI_FIND_FILE,
    BRED_MINI_DESCRIBE_CMD,
    BRED_MINI_APROPOS,
} BredMinibufferMode;

typedef struct BredEditor {
    BredBuffer     buffers[BRED_MAX_BUFFERS];
    size_t         buffer_count;
    BredPane*      panes;
    size_t         pane_count;
    size_t         pane_cap;
    size_t         next_pane_id;
    size_t         active_pane;
    BredSplitNode* split_root;

    size_t synced_buf_idx;
    size_t synced_cursor_line;
    size_t synced_cursor_col;
    size_t help_prev_buffer_idx;

    bool          prefix_cx;
    bool          has_prefix;
    BredKeyStroke pending_prefix;
    bool          describe_key_mode;
    bool          describe_key_has_prefix;
    BredKeyStroke describe_key_prefix;
    bool          quit_requested;
    bool          dark_theme;

    BredMinibufferMode mini_mode;
    char               mini_input[128];
    char               echo[BRED_ECHO_CAP];
    char*              kill_ring;

    BredCommand*    cmds;
    size_t          cmd_count;
    size_t          cmd_cap;
    BredKeyBinding* binds;
    size_t          bind_count;
    size_t          bind_cap;

    KmEngine*    engine;
    KmCartridge* scheme;
} BredEditor;

bool bred_editor_init(BredEditor* ed, KmEngine* engine);
void bred_editor_free(BredEditor* ed);

size_t      bred_editor_open_file(BredEditor* ed, const char* path);
size_t      bred_editor_find_or_create_buffer(BredEditor* ed, const char* name);
BredBuffer* bred_editor_active_buffer(BredEditor* ed);
BredPane*   bred_editor_active_pane(BredEditor* ed);

void bred_editor_ensure_layout(BredEditor* ed);
bool bred_editor_split_window(BredEditor* ed, BredSplitDir dir);
bool bred_editor_delete_window(BredEditor* ed);
bool bred_editor_delete_other_windows(BredEditor* ed);
bool bred_editor_other_window(BredEditor* ed);

void bred_editor_log(BredEditor* ed, const char* msg);
bool bred_editor_eval_cstr(BredEditor* ed, const char* expr, char* out_buf, size_t out_cap);
bool bred_editor_eval_before_point(BredEditor* ed);
bool bred_editor_eval_buffer(BredEditor* ed);
bool bred_editor_exec_command(BredEditor* ed, const char* cmd_name);

void bred_editor_update(BredEditor* ed, const KmInputState* input);
void bred_editor_render(BredEditor* ed, KmEngine* engine);

#endif /* BRED_BRED_EDITOR_H */
