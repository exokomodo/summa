#include <komodo/km_ui.h>
#include <stdio.h>
#include <string.h>

static uint64_t km_ui_hash(const char* s) {
    uint64_t h = 14695981039346656037ULL;
    if (!s)
        return h;
    for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
        h ^= (uint64_t)*p;
        h *= 1099511628211ULL;
    }
    return h ? h : 1ULL;
}

static KmRect km_ui_next_rect(KmUiContext* ui) {
    float pad     = ui->theme.padding;
    float sp      = ui->theme.spacing;
    float base_x  = ui->panel_rect.x + pad;
    float avail_w = ui->panel_rect.w - 2.0f * pad;
    int   cols    = ui->row_cols > 0 ? ui->row_cols : 1;
    if (ui->row_col_idx >= cols) {
        ui->row_col_idx = 0;
        ui->cursor_x    = base_x;
        ui->cursor_y += ui->row_height + sp;
    }
    float cell_w = (avail_w - sp * (float)(cols - 1)) / (float)cols;
    if (cell_w < 8.0f)
        cell_w = 8.0f;
    KmRect r = {
        ui->panel_rect.x + pad + (float)ui->row_col_idx * (cell_w + sp),
        ui->cursor_y,
        cell_w,
        ui->row_height,
    };
    ui->row_col_idx++;
    return r;
}

static bool km_ui_widget_interact(KmUiContext* ui, uint64_t id, KmRect r, bool* out_hovered, bool* out_held) {
    bool hovered = km_rect_contains(r, ui->input->mouse_x, ui->input->mouse_y);
    if (hovered) {
        ui->hot_id           = id;
        ui->pointer_consumed = true;
    }
    bool clicked = false;
    if (hovered && ui->input->mouse_pressed[KM_MOUSE_LEFT]) {
        ui->active_id = id;
        ui->focus_id  = id;
    }
    if (ui->active_id == id && ui->input->mouse_released[KM_MOUSE_LEFT]) {
        if (hovered)
            clicked = true;
        ui->active_id = 0;
    }
    *out_hovered = hovered;
    *out_held    = (ui->active_id == id && ui->input->mouse_down[KM_MOUSE_LEFT]);
    return clicked;
}

KmUiTheme km_ui_default_theme(void) {
    return (KmUiTheme){
        .panel_bg      = km_color_rgba(24, 27, 34, 240),
        .panel_border  = km_color_rgb(66, 75, 92),
        .header_bg     = km_color_rgb(36, 42, 54),
        .widget_bg     = km_color_rgb(44, 50, 64),
        .widget_hover  = km_color_rgb(58, 67, 86),
        .widget_active = km_color_rgb(76, 92, 120),
        .accent        = km_color_rgb(92, 184, 255),
        .text          = km_color_rgb(235, 240, 246),
        .muted_text    = km_color_rgb(156, 166, 184),
        .font_scale    = 2.0f,
        .padding       = 10.0f,
        .spacing       = 6.0f,
    };
}

void km_ui_init(KmUiContext* ui) {
    if (!ui)
        return;
    memset(ui, 0, sizeof(*ui));
    ui->theme = km_ui_default_theme();
}

void km_ui_begin(KmUiContext* ui, KmDrawList* dl, const KmInputState* input) {
    if (!ui)
        return;
    ui->dl               = dl;
    ui->input            = input;
    ui->hot_id           = 0;
    ui->pointer_consumed = false;
    ui->in_panel         = false;
}

void km_ui_end(KmUiContext* ui) {
    if (!ui)
        return;
    if (ui->in_panel)
        km_ui_end_panel(ui);
    if (ui->input && !ui->input->mouse_down[KM_MOUSE_LEFT] && !ui->input->mouse_released[KM_MOUSE_LEFT]) {
        ui->active_id = 0;
    }
}

bool km_ui_begin_panel(KmUiContext* ui, const char* title, KmRect rect) {
    if (!ui || !ui->dl || !ui->input)
        return false;
    if (km_rect_contains(rect, ui->input->mouse_x, ui->input->mouse_y)) {
        ui->pointer_consumed = true;
    }
    float header_h = 26.0f;
    km_draw_rect(ui->dl, rect, ui->theme.panel_bg);
    km_draw_rect(ui->dl, (KmRect){rect.x, rect.y, rect.w, header_h}, ui->theme.header_bg);
    km_draw_rect_lines(ui->dl, rect, 1.0f, ui->theme.panel_border);
    if (title && *title) {
        km_draw_text(ui->dl, title, rect.x + ui->theme.padding, rect.y + 6.0f, ui->theme.font_scale, ui->theme.text);
    }
    km_draw_push_clip(ui->dl, (KmRect){rect.x + 1.0f, rect.y + header_h, rect.w - 2.0f, rect.h - header_h - 1.0f});

    ui->in_panel    = true;
    ui->panel_rect  = rect;
    ui->cursor_x    = rect.x + ui->theme.padding;
    ui->cursor_y    = rect.y + header_h + ui->theme.padding;
    ui->row_height  = 24.0f;
    ui->row_cols    = 1;
    ui->row_col_idx = 0;
    return true;
}

void km_ui_end_panel(KmUiContext* ui) {
    if (!ui || !ui->in_panel)
        return;
    km_draw_pop_clip(ui->dl);
    ui->in_panel = false;
}

void km_ui_row(KmUiContext* ui, float height, int cols) {
    if (!ui)
        return;
    if (ui->row_col_idx > 0) {
        ui->cursor_y += ui->row_height + ui->theme.spacing;
    }
    ui->row_height  = height > 8.0f ? height : 8.0f;
    ui->row_cols    = cols > 0 ? cols : 1;
    ui->row_col_idx = 0;
    ui->cursor_x    = ui->panel_rect.x + ui->theme.padding;
}

void km_ui_label(KmUiContext* ui, const char* text) {
    if (!ui || !ui->dl || !text)
        return;
    KmRect r  = km_ui_next_rect(ui);
    float  ty = r.y + (r.h - 7.0f * ui->theme.font_scale) * 0.5f;
    km_draw_text(ui->dl, text, r.x, ty, ui->theme.font_scale, ui->theme.text);
}

bool km_ui_button(KmUiContext* ui, const char* id, const char* label) {
    if (!ui || !ui->dl || !ui->input)
        return false;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id ? id : label);
    bool     hovered = false;
    bool     held    = false;
    bool     clicked = km_ui_widget_interact(ui, wid, r, &hovered, &held);

    KmColor fill = held ? ui->theme.widget_active : (hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
    km_draw_rect(ui->dl, r, fill);
    km_draw_rect_lines(ui->dl, r, 1.0f, hovered ? ui->theme.accent : ui->theme.panel_border);
    if (label && *label) {
        KmVec2 m  = km_measure_text(label, ui->theme.font_scale);
        float  tx = r.x + (r.w - m.x) * 0.5f;
        float  ty = r.y + (r.h - m.y) * 0.5f;
        km_draw_text(ui->dl, label, tx, ty, ui->theme.font_scale, ui->theme.text);
    }
    return clicked;
}

bool km_ui_checkbox(KmUiContext* ui, const char* id, const char* label, bool* value) {
    if (!ui || !ui->dl || !ui->input || !value)
        return false;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id ? id : label);
    bool     hovered = false;
    bool     held    = false;
    bool     clicked = km_ui_widget_interact(ui, wid, r, &hovered, &held);
    if (clicked)
        *value = !*value;

    float box_s = r.h - 6.0f;
    if (box_s < 10.0f)
        box_s = 10.0f;
    KmRect box = {r.x, r.y + (r.h - box_s) * 0.5f, box_s, box_s};
    km_draw_rect(ui->dl, box, hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
    km_draw_rect_lines(ui->dl, box, 1.0f, hovered ? ui->theme.accent : ui->theme.panel_border);
    if (*value) {
        KmRect inner = {box.x + 3.0f, box.y + 3.0f, box.w - 6.0f, box.h - 6.0f};
        km_draw_rect(ui->dl, inner, ui->theme.accent);
    }
    if (label && *label) {
        float ty = r.y + (r.h - 7.0f * ui->theme.font_scale) * 0.5f;
        km_draw_text(ui->dl, label, box.x + box.w + 8.0f, ty, ui->theme.font_scale, ui->theme.text);
    }
    return clicked;
}

bool km_ui_slider(KmUiContext* ui, const char* id, const char* label, float* value, float min_v, float max_v) {
    if (!ui || !ui->dl || !ui->input || !value)
        return false;
    if (max_v <= min_v)
        max_v = min_v + 1.0f;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id ? id : label);
    bool     hovered = false;
    bool     held    = false;
    km_ui_widget_interact(ui, wid, r, &hovered, &held);

    bool changed = false;
    if (held) {
        float t = (ui->input->mouse_x - r.x) / (r.w > 1.0f ? r.w : 1.0f);
        if (t < 0.0f)
            t = 0.0f;
        if (t > 1.0f)
            t = 1.0f;
        float nv = min_v + t * (max_v - min_v);
        if (nv != *value) {
            *value  = nv;
            changed = true;
        }
    }

    float norm = (*value - min_v) / (max_v - min_v);
    if (norm < 0.0f)
        norm = 0.0f;
    if (norm > 1.0f)
        norm = 1.0f;

    km_draw_rect(ui->dl, r, hovered ? ui->theme.widget_hover : ui->theme.widget_bg);
    km_draw_rect(ui->dl, (KmRect){r.x, r.y, r.w * norm, r.h}, km_color_rgba(92, 184, 255, 110));
    km_draw_rect_lines(ui->dl, r, 1.0f, held ? ui->theme.accent : ui->theme.panel_border);

    char txt[96];
    snprintf(txt, sizeof(txt), "%s: %.1f", label ? label : "", (double)*value);
    float ty = r.y + (r.h - 7.0f * ui->theme.font_scale) * 0.5f;
    km_draw_text(ui->dl, txt, r.x + 6.0f, ty, ui->theme.font_scale, ui->theme.text);
    return changed;
}

bool km_ui_swatch(KmUiContext* ui, const char* id, const char* label, KmColor color, bool selected) {
    if (!ui || !ui->dl || !ui->input)
        return false;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id ? id : label);
    bool     hovered = false;
    bool     held    = false;
    bool     clicked = km_ui_widget_interact(ui, wid, r, &hovered, &held);

    km_draw_rect(ui->dl, r, color);
    km_draw_rect_lines(ui->dl,
                       r,
                       selected ? 2.5f : 1.0f,
                       selected ? km_color_rgb(255, 255, 255) : (hovered ? ui->theme.accent : ui->theme.panel_border));
    if (label && *label) {
        KmColor lum = (color.r + color.g + color.b) > 380 ? km_color_rgb(16, 18, 24) : km_color_rgb(245, 248, 252);
        KmVec2  m   = km_measure_text(label, ui->theme.font_scale);
        km_draw_text(ui->dl, label, r.x + (r.w - m.x) * 0.5f, r.y + (r.h - m.y) * 0.5f, ui->theme.font_scale, lum);
    }
    return clicked;
}

bool km_ui_text_input(KmUiContext* ui, const char* id, char* buf, size_t cap) {
    if (!ui || !ui->dl || !ui->input || !buf || cap == 0)
        return false;
    KmRect   r       = km_ui_next_rect(ui);
    uint64_t wid     = km_ui_hash(id);
    bool     hovered = false;
    bool     held    = false;
    km_ui_widget_interact(ui, wid, r, &hovered, &held);

    bool modified = false;
    bool focused  = (ui->focus_id == wid);
    if (focused) {
        size_t cur = strlen(buf);
        if (ui->input->keys_pressed[KM_KEY_BACKSPACE] && cur > 0) {
            buf[--cur] = '\0';
            modified   = true;
        }
        for (size_t i = 0; i < ui->input->text_len; ++i) {
            unsigned char ch = (unsigned char)ui->input->text_input[i];
            if (ch >= 32 && ch < 127 && cur + 1 < cap) {
                buf[cur++] = (char)ch;
                buf[cur]   = '\0';
                modified   = true;
            }
        }
    }

    km_draw_rect(ui->dl, r, km_color_rgb(18, 20, 26));
    km_draw_rect_lines(ui->dl,
                       r,
                       focused ? 1.5f : 1.0f,
                       focused ? ui->theme.accent : (hovered ? ui->theme.widget_hover : ui->theme.panel_border));
    float ty = r.y + (r.h - 7.0f * ui->theme.font_scale) * 0.5f;
    km_draw_text(ui->dl, buf, r.x + 6.0f, ty, ui->theme.font_scale, ui->theme.text);
    if (focused) {
        KmVec2 m = km_measure_text(buf, ui->theme.font_scale);
        km_draw_rect(ui->dl, (KmRect){r.x + 7.0f + m.x, r.y + 4.0f, 2.0f, r.h - 8.0f}, ui->theme.accent);
    }
    return modified;
}

bool km_ui_is_pointer_over_ui(const KmUiContext* ui) {
    return ui ? ui->pointer_consumed : false;
}
