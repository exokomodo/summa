#ifndef BRED_BRED_DBG_UI_H
#define BRED_BRED_DBG_UI_H

/*
 * bred/bred_dbg_ui.h — VS Code-style debug control toolbar, layout reservation,
 * and resizable interactive debugger sidebar API.
 * Zero external dependencies. C23.
 */

#include <bred/bred_syntax.h>
#include <komodo/km_draw.h>
#include <komodo/km_types.h>
#include <stdbool.h>

struct BredEditor;

typedef enum {
    BRED_DBG_BTN_CONTINUE_PAUSE = 0,
    BRED_DBG_BTN_STEP_OVER,
    BRED_DBG_BTN_STEP_INTO,
    BRED_DBG_BTN_STEP_OUT,
    BRED_DBG_BTN_RESTART,
    BRED_DBG_BTN_STOP,
    BRED_DBG_BTN_SIDEBAR,
    BRED_DBG_BTN_COUNT,
} BredDbgToolbarBtn;

void bred_dbg_ui_compute_layout(struct BredEditor* ed, KmRect bounds, float echo_h, KmRect* out_work_rect);

/* Toolbar */
void bred_dbg_toolbar_render(struct BredEditor* ed, KmDrawList* dl, const BredTheme* th);
bool bred_dbg_toolbar_handle_mouse(struct BredEditor* ed, const KmInputState* input);
int  bred_dbg_toolbar_button_count(void);
bool bred_dbg_toolbar_button_rect(const struct BredEditor* ed, int idx, KmRect* out_rect);
bool bred_dbg_toolbar_button_enabled(const struct BredEditor* ed, int idx);

/* Sidebar */
void bred_dbg_sidebar_render(struct BredEditor* ed, KmDrawList* dl, const BredTheme* th);
bool bred_dbg_sidebar_handle_mouse(struct BredEditor* ed, const KmInputState* input);
bool bred_dbg_sidebar_handle_key(struct BredEditor* ed, const KmInputState* input);

#endif /* BRED_BRED_DBG_UI_H */
