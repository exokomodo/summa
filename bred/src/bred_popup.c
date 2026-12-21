#include <bred/bred_popup.h>
#include <bred/bred_scheme.h>
#include <stdio.h>
#include <string.h>

static const size_t BRED_POPUP_MAX_ROWS = 10u;
static const float  BRED_POPUP_PAD      = 8.0f;

typedef struct {
    KmRect rect;
    float  row_h;
    size_t rows;
    bool   ttf;
} BredPopupLayout;

static const BredPane* bred_popup_pane(const BredEditor* ed) {
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].id == ed->popup.pane_id)
            return &ed->panes[i];
    }
    return nullptr;
}

bool bred_popup_active(const BredEditor* ed) {
    return ed->popup.lines.kind == KM_HOST_LIST && ed->popup.lines.as.list.count > 0 && bred_popup_pane(ed);
}

static const char* bred_popup_line(const BredEditor* ed, size_t index) {
    const char* s = ed->popup.lines.as.list.items[index].as.string;
    return s ? s : "";
}

static float bred_clampf(float v, float lo, float hi) {
    return v > hi ? (hi > lo ? hi : lo) : (v < lo ? lo : v);
}

static bool bred_popup_layout(const BredEditor* ed, BredPopupLayout* out) {
    if (!bred_popup_active(ed) || !ed->split_root)
        return false;
    const BredPane*         pane  = bred_popup_pane(ed);
    const BredGutterMetrics gm    = bred_editor_gutter_metrics(ed, nullptr);
    const KmRect            frame = ed->split_root->rect;
    const size_t            count = ed->popup.lines.as.list.count;
    const float             row_h = gm.line_h + 2.0f;
    const bool              ttf   = ed->font_id != 0 && ed->engine;

    size_t rows = count < BRED_POPUP_MAX_ROWS ? count : BRED_POPUP_MAX_ROWS;
    while (rows > 1u && (float)rows * row_h > frame.h)
        rows--;
    float w = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const char* s = bred_popup_line(ed, i);
        const float lw =
            ttf ? km_font_measure_text(&ed->engine->fonts, ed->font_id, s).x : (float)strlen(s) * gm.char_w;
        w = lw > w ? lw : w;
    }
    w += 2.0f * BRED_POPUP_PAD;
    w = w < frame.w ? w : frame.w;

    const float h = (float)rows * row_h;
    float       x = pane->rect.x + (pane->rect.w - w) * 0.5f;
    float       y = pane->rect.y + (pane->rect.h - h) * 0.5f;
    if (ed->popup.at_point) {
        const KmRect pt = bred_pane_point_rect(ed, pane);
        x               = pt.x;
        y               = pt.y + pt.h;
        if (y + h > frame.y + frame.h)
            y = pt.y - h;
    }
    *out = (BredPopupLayout){
        .rect = {bred_clampf(x, frame.x, frame.x + frame.w - w), bred_clampf(y, frame.y, frame.y + frame.h - h), w, h},
        .row_h = row_h,
        .rows  = rows,
        .ttf   = ttf,
    };
    return true;
}

void bred_popup_close(BredEditor* ed) {
    km_host_value_free(&ed->popup.lines);
    km_host_value_free(&ed->popup.on_select);
    ed->popup = (BredPopup){0};
}

bool bred_popup_open(
    BredEditor* ed, const KmHostValue* lines, const KmHostValue* on_select, size_t pane_id, bool at_point) {
    bred_popup_close(ed);
    ed->popup = (BredPopup){
        .lines     = km_host_value_clone(lines),
        .on_select = on_select ? km_host_value_clone(on_select) : km_host_nil(),
        .pane_id   = pane_id,
        .at_point  = at_point,
    };
    if (bred_popup_active(ed))
        return true;
    bred_popup_close(ed);
    return false;
}

bool bred_popup_item_rect(const BredEditor* ed, size_t index, KmRect* out) {
    BredPopupLayout lay = {0};
    if (!bred_popup_layout(ed, &lay) || index < ed->popup.top || index >= ed->popup.top + lay.rows ||
        index >= ed->popup.lines.as.list.count)
        return false;
    *out = (KmRect){lay.rect.x, lay.rect.y + (float)(index - ed->popup.top) * lay.row_h, lay.rect.w, lay.row_h};
    return true;
}

static void bred_popup_scroll_to(BredEditor* ed, size_t index, size_t rows) {
    BredPopup* p = &ed->popup;
    p->index     = index;
    if (index < p->top)
        p->top = index;
    else if (index >= p->top + rows)
        p->top = index - rows + 1u;
}

static void bred_popup_select(BredEditor* ed, size_t index) {
    /* Closed first, so the procedure can open another. */
    KmHostValue       proc = ed->popup.on_select;
    const KmHostValue arg  = km_host_int((int64_t)index);
    ed->popup.on_select    = km_host_nil();
    bred_popup_close(ed);
    char err[256] = {0};
    if (!bred_scheme_call(ed, &proc, 1u, &arg, nullptr, err, sizeof(err))) {
        snprintf(ed->echo, sizeof(ed->echo), "Popup error: %.200s", err);
        bred_editor_log(ed, ed->echo);
        ed->bell_triggered = true;
    }
    km_host_value_free(&proc);
}

static bool bred_popup_contains(KmRect r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

bool bred_popup_handle_input(BredEditor* ed, const KmInputState* input) {
    BredPopupLayout lay = {0};
    if (!bred_popup_layout(ed, &lay)) {
        bred_popup_close(ed); /* its window may be gone */
        return false;
    }
    const size_t count  = ed->popup.lines.as.list.count;
    const size_t index  = ed->popup.index;
    const bool   menu   = ed->popup.on_select.kind == KM_HOST_PROC;
    const bool   ctrl   = input->mods == KM_MOD_CTRL;
    const bool   inside = bred_popup_contains(lay.rect, input->mouse_x, input->mouse_y);

    if (input->mouse_pressed[KM_MOUSE_LEFT] && inside) {
        const size_t hit = ed->popup.top + (size_t)((input->mouse_y - lay.rect.y) / lay.row_h);
        if (menu && hit < count)
            bred_popup_select(ed, hit);
        return true;
    }
    if (input->scroll_y != 0.0f && inside) {
        const size_t top = ed->popup.top;
        const size_t max = count - lay.rows;
        ed->popup.top    = input->scroll_y > 0.0f ? (top > 0 ? top - 1u : 0u) : (top < max ? top + 1u : max);
        return true;
    }

    bool pressed = input->text_len > 0 || input->mouse_pressed[KM_MOUSE_LEFT] ||
                   input->mouse_pressed[KM_MOUSE_RIGHT] || input->mouse_pressed[KM_MOUSE_MIDDLE];
    for (int k = 0; k < KM_KEY_COUNT && !pressed; ++k)
        pressed = input->keys_pressed[k];
    if (!pressed)
        return false;

    if (menu && (input->keys_pressed[KM_KEY_DOWN] || (ctrl && input->keys_pressed['n']))) {
        bred_popup_scroll_to(ed, (index + 1u) % count, lay.rows);
        return true;
    }
    if (menu && (input->keys_pressed[KM_KEY_UP] || (ctrl && input->keys_pressed['p']))) {
        bred_popup_scroll_to(ed, (index + count - 1u) % count, lay.rows);
        return true;
    }
    if (menu && input->keys_pressed[KM_KEY_ENTER]) {
        bred_popup_select(ed, index);
        return true;
    }
    bred_popup_close(ed);
    return input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g']);
}

void bred_popup_render(const BredEditor* ed, KmDrawList* dl, const BredTheme* th) {
    BredPopupLayout lay = {0};
    if (!bred_popup_layout(ed, &lay))
        return;
    const bool menu = ed->popup.on_select.kind == KM_HOST_PROC;
    km_draw_push_clip(dl, lay.rect);
    km_draw_rect(dl, lay.rect, th->modeline_inactive_bg);
    for (size_t i = ed->popup.top; i < ed->popup.top + lay.rows; ++i) {
        KmRect r = {0};
        if (!bred_popup_item_rect(ed, i, &r))
            break;
        if (menu && i == ed->popup.index)
            km_draw_rect(dl, r, th->search_cur_bg);
        const char* s = bred_popup_line(ed, i);
        if (lay.ttf)
            km_draw_text_font_n(dl, ed->font_id, s, strlen(s), r.x + BRED_POPUP_PAD, r.y + 3.0f, th->fg);
        else
            km_draw_text_n(dl, s, strlen(s), r.x + BRED_POPUP_PAD, r.y + 3.0f, ed->font_scale, th->fg);
    }
    km_draw_rect_lines(dl, lay.rect, 1.0f, th->border);
    km_draw_pop_clip(dl);
}
