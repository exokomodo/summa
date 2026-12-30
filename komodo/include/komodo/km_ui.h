#ifndef KOMODO_KM_UI_H
#define KOMODO_KM_UI_H

/*
 * komodo/km_ui.h — native C23 immediate-mode UI over KmDrawList + KmInputState.
 */

#include <komodo/km_draw.h>
#include <komodo/km_ttf.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    KM_UI_THEME_STACK_CAP  = 16,
    KM_UI_SCROLL_STACK_CAP = 8,
};

typedef char* (*KmUiClipboardGetFn)(void* userdata);
typedef bool (*KmUiClipboardSetFn)(const char* text, void* userdata);

typedef struct {
    uint64_t id;
    KmRect   viewport;
    KmRect   saved_panel_rect;
    float    saved_cursor_x;
    float    saved_cursor_y;
    float    saved_row_height;
    int      saved_row_cols;
    int      saved_row_col_idx;
    float    content_start_y;
    float    scroll_val;
    float*   scroll_y_ptr;
} KmUiScrollState;

typedef struct {
    KmColor  panel_bg;
    KmColor  panel_border;
    KmColor  header_bg;
    KmColor  widget_bg;
    KmColor  widget_hover;
    KmColor  widget_active;
    KmColor  accent;
    KmColor  text;
    KmColor  muted_text;
    float    font_scale;
    float    padding;
    float    spacing;
    KmColor  header_text;
    KmColor  widget_border;
    KmColor  widget_hover_border;
    KmColor  slider_fill;
    KmColor  input_bg;
    KmColor  swatch_selected_border;
    KmFontId font_id;
    float    header_height;
    float    border_width;
    float    widget_padding_x;
    bool     enable_ellipsis;
} KmUiTheme;

typedef struct {
    uint64_t id;
    float    max_scroll;
} KmUiScrollCache;

typedef struct {
    KmDrawList*         dl;
    const KmInputState* input;
    KmUiTheme           theme;
    uint64_t            hot_id;
    uint64_t            active_id;
    uint64_t            focus_id;
    bool                pointer_consumed;

    bool   in_panel;
    KmRect panel_rect;
    float  cursor_x;
    float  cursor_y;
    float  row_height;
    int    row_cols;
    int    row_col_idx;

    const KmFontStore* fonts;
    KmUiTheme          theme_stack[KM_UI_THEME_STACK_CAP];
    size_t             theme_stack_depth;

    KmUiScrollState scroll_stack[KM_UI_SCROLL_STACK_CAP];
    size_t          scroll_stack_depth;
    KmUiScrollCache scroll_cache[KM_UI_SCROLL_STACK_CAP];
    size_t          scroll_cache_cursor;
    float           scroll_grab_offset;

    uint64_t text_edit_id;
    size_t   text_caret;
    size_t   text_sel_anchor;
    bool     text_has_sel;
    float    text_scroll_x;

    float              pixel_scale;
    KmUiClipboardGetFn clipboard_get;
    KmUiClipboardSetFn clipboard_set;
    void*              clipboard_userdata;
} KmUiContext;

KmUiTheme   km_ui_default_theme(void);
bool        km_ui_theme_preset(const char* name, KmUiTheme* out);
size_t      km_ui_theme_preset_count(void);
const char* km_ui_theme_preset_name(size_t index);

void      km_ui_init(KmUiContext* ui);
void      km_ui_bind_fonts(KmUiContext* ui, const KmFontStore* fonts);
void      km_ui_set_pixel_scale(KmUiContext* ui, float pixel_scale);
void      km_ui_bind_clipboard(KmUiContext* ui, KmUiClipboardGetFn get_fn, KmUiClipboardSetFn set_fn, void* userdata);
void      km_ui_set_theme(KmUiContext* ui, KmUiTheme theme);
KmUiTheme km_ui_get_theme(const KmUiContext* ui);
bool      km_ui_set_theme_preset(KmUiContext* ui, const char* preset_name);
bool      km_ui_push_theme(KmUiContext* ui, KmUiTheme theme);
bool      km_ui_pop_theme(KmUiContext* ui);

KmVec2 km_ui_measure_text(const KmUiContext* ui, const char* text);
size_t km_ui_fit_text(const KmUiContext* ui, const char* text, float max_width, char* out, size_t out_cap);

void km_ui_begin(KmUiContext* ui, KmDrawList* dl, const KmInputState* input);
void km_ui_end(KmUiContext* ui);

bool km_ui_begin_panel(KmUiContext* ui, const char* title, KmRect rect);
void km_ui_end_panel(KmUiContext* ui);
bool km_ui_begin_scroll(KmUiContext* ui, const char* id, float height, float* scroll_y);
void km_ui_end_scroll(KmUiContext* ui);
void km_ui_row(KmUiContext* ui, float height, int cols);

void km_ui_label(KmUiContext* ui, const char* text);
bool km_ui_button(KmUiContext* ui, const char* id, const char* label);
bool km_ui_button_disabled(KmUiContext* ui, const char* id, const char* label, bool disabled);
bool km_ui_checkbox(KmUiContext* ui, const char* id, const char* label, bool* value);
bool km_ui_slider(KmUiContext* ui, const char* id, const char* label, float* value, float min_v, float max_v);
bool km_ui_swatch(KmUiContext* ui, const char* id, const char* label, KmColor color, bool selected);
bool km_ui_text_input(KmUiContext* ui, const char* id, char* buf, size_t cap);
bool km_ui_tabs(KmUiContext* ui, const char* id, const char* const* labels, size_t count, int* active_index);

/* Gives the text input `id` the keyboard, as clicking it would. */
void km_ui_focus(KmUiContext* ui, const char* id);
bool km_ui_is_pointer_over_ui(const KmUiContext* ui);

#endif /* KOMODO_KM_UI_H */
