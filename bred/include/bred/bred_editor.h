#ifndef BRED_BRED_EDITOR_H
#define BRED_BRED_EDITOR_H

/*
 * bred/bred_editor.h — multi-buffer, split-pane graphical mini-Emacs powered by Komodo + summa/scheme.
 */

#include <bred/bred_buffer.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>

enum {
    BRED_MAX_BUFFERS     = 16,
    BRED_MAX_PANES       = 4,
    BRED_ECHO_CAP        = 256,
    BRED_MAX_SCHEME_CMDS = 32,
};

typedef struct {
    char name[64];
    char expr[256];
} BredSchemeCmd;

typedef struct {
    int  key;
    char cmd_name[64];
} BredSchemeBind;

typedef enum {
    BRED_SPLIT_SINGLE = 0,
    BRED_SPLIT_HORIZONTAL, /* side-by-side (C-x 3) */
    BRED_SPLIT_VERTICAL,   /* stacked top/bottom (C-x 2) */
} BredSplitLayout;

typedef enum {
    BRED_MINI_NONE = 0,
    BRED_MINI_MX,
    BRED_MINI_SWITCH_BUFFER,
    BRED_MINI_FIND_FILE,
} BredMinibufferMode;

typedef struct {
    size_t buffer_idx;
    size_t scroll_line;
} BredPane;

typedef struct {
    BredBuffer      buffers[BRED_MAX_BUFFERS];
    size_t          buffer_count;
    BredPane        panes[BRED_MAX_PANES];
    size_t          pane_count;
    size_t          active_pane;
    BredSplitLayout split_layout;

    bool prefix_cx;
    bool quit_requested;
    bool dark_theme;

    BredMinibufferMode mini_mode;
    char               mini_input[128];
    char               echo[BRED_ECHO_CAP];
    char*              kill_ring;

    BredSchemeCmd  scheme_cmds[BRED_MAX_SCHEME_CMDS];
    size_t         scheme_cmd_count;
    BredSchemeBind scheme_cx_binds[BRED_MAX_SCHEME_CMDS];
    size_t         scheme_cx_count;

    KmCartridge* scheme;
    KmFontId     font_id;
    float        font_size;
} BredEditor;

bool bred_editor_init(BredEditor* ed, KmEngine* engine);
void bred_editor_free(BredEditor* ed);
bool bred_editor_load_font(BredEditor* ed, KmEngine* engine, const char* ttf_path, float pixel_height);

size_t      bred_editor_open_file(BredEditor* ed, const char* path);
size_t      bred_editor_find_or_create_buffer(BredEditor* ed, const char* name);
BredBuffer* bred_editor_active_buffer(BredEditor* ed);

void bred_editor_log(BredEditor* ed, const char* msg);
bool bred_editor_eval_cstr(BredEditor* ed, const char* expr, char* out_buf, size_t out_cap);
bool bred_editor_eval_before_point(BredEditor* ed);
bool bred_editor_eval_buffer(BredEditor* ed);
bool bred_editor_exec_command(BredEditor* ed, const char* cmd_name);

void bred_editor_update(BredEditor* ed, const KmInputState* input);
void bred_editor_render(BredEditor* ed, KmEngine* engine);

#endif /* BRED_BRED_EDITOR_H */
