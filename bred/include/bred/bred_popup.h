#ifndef BRED_BRED_POPUP_H
#define BRED_BRED_POPUP_H

/*
 * bred/bred_popup.h — transient list popup opened with bred/popup: completion menus and hover text.
 */

#include <bred/bred_editor.h>

/* Replaces any open popup. `lines` is a list of strings; `on_select` is a procedure of the chosen index, or null for
 * plain text. Both are cloned. An empty list only closes. Returns whether a popup is open. */
bool bred_popup_open(
    BredEditor* ed, const KmHostValue* lines, const KmHostValue* on_select, size_t pane_id, bool at_point);
void bred_popup_close(BredEditor* ed);
bool bred_popup_active(const BredEditor* ed);
/* Screen rectangle of one line; false when it is scrolled out of view. */
bool bred_popup_item_rect(const BredEditor* ed, size_t index, KmRect* out);
/* True when the popup used the input. Input it has no use for closes it and goes on to the editor. */
bool bred_popup_handle_input(BredEditor* ed, const KmInputState* input);
void bred_popup_render(const BredEditor* ed, KmDrawList* dl, const BredTheme* th);

#endif /* BRED_BRED_POPUP_H */
