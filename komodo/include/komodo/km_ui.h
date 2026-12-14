#ifndef KOMODO_KM_UI_H
#define KOMODO_KM_UI_H

/*
 * komodo/km_ui.h — native C23 immediate-mode UI over KmDrawList + KmInputState.
 */

#include <komodo/km_draw.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    KmColor panel_bg;
    KmColor panel_border;
    KmColor header_bg;
    KmColor widget_bg;
    KmColor widget_hover;
    KmColor widget_active;
    KmColor accent;
    KmColor text;
    KmColor muted_text;
    float   font_scale;
    float   padding;
    float   spacing;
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
} KmUiContext;

KmUiTheme km_ui_default_theme(void);
void      km_ui_init(KmUiContext* ui);
void      km_ui_begin(KmUiContext* ui, KmDrawList* dl, const KmInputState* input);
void      km_ui_end(KmUiContext* ui);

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
