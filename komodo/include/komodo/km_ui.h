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
    KM_UI_THEME_STACK_CAP = 16,
};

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
} KmUiContext;

KmUiTheme   km_ui_default_theme(void);
bool        km_ui_theme_preset(const char* name, KmUiTheme* out);
size_t      km_ui_theme_preset_count(void);
const char* km_ui_theme_preset_name(size_t index);

void      km_ui_init(KmUiContext* ui);
void      km_ui_bind_fonts(KmUiContext* ui, const KmFontStore* fonts);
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
void km_ui_row(KmUiContext* ui, float height, int cols);

void km_ui_label(KmUiContext* ui, const char* text);
bool km_ui_button(KmUiContext* ui, const char* id, const char* label);
bool km_ui_checkbox(KmUiContext* ui, const char* id, const char* label, bool* value);
bool km_ui_slider(KmUiContext* ui, const char* id, const char* label, float* value, float min_v, float max_v);
bool km_ui_swatch(KmUiContext* ui, const char* id, const char* label, KmColor color, bool selected);
bool km_ui_text_input(KmUiContext* ui, const char* id, char* buf, size_t cap);

bool km_ui_is_pointer_over_ui(const KmUiContext* ui);

#endif /* KOMODO_KM_UI_H */
